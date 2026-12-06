#include "PbPlugin.h"
#include "DualDelayDsp.h"

using namespace juce;

namespace
{
    /** Anzeige (Schema 7a): wie FH Delay, zwei Spuren L und R. Zeitachse 0-2 s, Echos als senkrechte Balken 4 px
        in pc auf ihrer Spur, Höhe = Pegel (Crosstalk wechselt die Spur). Status oben rechts. */
    class PatternDisplay : public pb::Display, private Timer
    {
    public:
        PatternDisplay (pb::Processor& p, std::atomic<double>& bpmRef) : processor (p), bpm (bpmRef) { startTimerHz (20); }

        void paintBackground (Graphics& g, Rectangle<float> area, const ds::AluTheme& th, Colour) override
        {
            const auto plot = plotArea (area);
            g.setFont (ds::alu::scaleFont());
            for (int side = 0; side < 2; ++side)
            {
                const float y = std::round (laneY (plot, side));
                g.setColour (th.scale);
                g.drawText (side == 0 ? "L" : "R", Rectangle<float> (area.getX() + 14.0f, y - 7.0f, 20.0f, 14.0f), Justification::centredLeft);
                g.setColour (th.gridStrong);
                g.fillRect (Rectangle<float> (plot.getX(), y, plot.getWidth(), 1.0f));
            }
        }

        void paintContent (Graphics& g, Rectangle<float> area, const ds::AluTheme& th, Colour pc) override
        {
            const auto s = currentSettings();
            const float t[2] = { DualDelayDsp::effectiveTimeMs (s, 0), DualDelayDsp::effectiveTimeMs (s, 1) };
            const auto plot = plotArea (area);

            // Zeitachse: 2 s, bei längeren Echos so weit, dass das erste Echo jeder Seite sichtbar bleibt
            const float longest = jmax (t[0], t[1]);
            const float span = longest > 1800.0f ? std::ceil (longest * 1.25f / 1000.0f) * 1000.0f : 2000.0f;
            const float gridMs = span > 2000.0f ? 500.0f : 250.0f, labelMs = span > 2000.0f ? 1000.0f : 500.0f;
            auto xFor = [&] (float ms) { return plot.getX() + plot.getWidth() * ms / span; };

            g.setFont (ds::alu::scaleFont());
            g.setColour (th.grid);
            for (float ms = gridMs; ms < span - 1.0f; ms += gridMs)
                g.fillRect (Rectangle<float> (std::round (xFor (ms)), plot.getY(), 1.0f, plot.getHeight()));
            g.setColour (th.scale);
            for (float ms = 0.0f; ms < span - 1.0f; ms += labelMs)
                g.drawText (secondsText (ms), Rectangle<float> (xFor (ms) + 4.0f, plot.getBottom() + 6.0f, 60.0f, 14.0f),
                            Justification::centredLeft);

            // Status oben rechts in pc
            g.setFont (ds::alu::font (11.0f, ds::Weight::semiBold, true));
            g.setColour (pc);
            g.drawText ("L " + msText (t[0]) + String::fromUTF8 (" \xc2\xb7 ") + "R " + msText (t[1]),
                        area.reduced (12.0f, 8.0f).removeFromTop (14.0f), Justification::centredRight);

            // Echos ausrechnen: jedes Echo erzeugt das nächste auf derselben Seite (1 - Crosstalk)
            // und auf der anderen Seite (Crosstalk); Eingang mittig
            struct Tap { float time, gain; int side; };
            std::vector<Tap> taps { { t[0], 1.0f, 0 }, { t[1], 1.0f, 1 } };
            for (size_t k = 0; k < taps.size() && taps.size() < 160; ++k)
            {
                const auto tap = taps[k];
                const float same = tap.gain * s.feedback * (1.0f - s.crosstalk), cross = tap.gain * s.feedback * s.crosstalk;
                if (same > 0.02f && tap.time + t[tap.side] <= span)
                    taps.push_back ({ tap.time + t[tap.side], same, tap.side });
                if (cross > 0.02f && tap.time + t[1 - tap.side] <= span)
                    taps.push_back ({ tap.time + t[1 - tap.side], cross, 1 - tap.side });
            }

            const float half = plot.getHeight() * 0.25f - 4.0f;
            for (auto& tap : taps)
            {
                if (tap.time > span)
                    continue;
                const float h = jmax (4.0f, 2.0f * half * jmin (1.0f, tap.gain));
                Path bar;
                bar.addRoundedRectangle (Rectangle<float> (xFor (tap.time) - 2.0f, laneY (plot, tap.side) - h * 0.5f, 4.0f, h), 2.0f);
                ds::alu::fillGlow (g, bar, pc, 2.2f);
            }
        }

    private:
        /** Zeichenfläche in der Mulde: links Platz für L/R, unten für die Zeitskala, oben für den Status. */
        static Rectangle<float> plotArea (Rectangle<float> area)
        {
            return { area.getX() + 40.0f, area.getY() + 14.0f, area.getWidth() - 52.0f, area.getHeight() - 14.0f - 26.0f };
        }

        static float laneY (Rectangle<float> plot, int side)
        {
            return plot.getY() + plot.getHeight() * (side == 0 ? 0.25f : 0.75f);
        }

        static String msText (float ms)
        {
            return ms >= 1000.0f ? String (ms / 1000.0f, 2) + " s" : String (roundToInt (ms)) + " ms";
        }

        static String secondsText (float ms)
        {
            if (ms <= 0.0f)
                return "0";
            const bool whole = std::fmod (ms, 1000.0f) == 0.0f;
            return String (ms / 1000.0f, whole ? 0 : 1) + " s";
        }

        DualDelayDsp::Settings currentSettings() const
        {
            DualDelayDsp::Settings s;
            s.timeMs[0] = processor.param ("timeL");
            s.timeMs[1] = processor.param ("timeR");
            s.division[0] = (int) processor.param ("divisionL");
            s.division[1] = (int) processor.param ("divisionR");
            s.bpm = bpm.load();
            s.feedback = processor.param ("feedback") / 100.0f;
            s.crosstalk = processor.param ("crosstalk");
            s.mix = processor.param ("mix");
            s.link = processor.param ("link") > 0.5f;
            s.ratio = processor.param ("ratio");
            return s;
        }

        void timerCallback() override
        {
            const auto s = currentSettings();
            const String key = String (DualDelayDsp::effectiveTimeMs (s, 0)) + "|" + String (DualDelayDsp::effectiveTimeMs (s, 1))
                             + "|" + String (s.division[0]) + "|" + String (s.division[1]) + "|" + String (s.feedback)
                             + "|" + String (s.crosstalk) + "|" + String (s.mix) + "|" + String ((int) s.link) + "|" + String (s.ratio);
            if (key != lastKey)
            {
                lastKey = key;
                repaint();
            }
        }

        pb::Processor& processor;
        std::atomic<double>& bpm;
        String lastKey;
    };
}

/** FH Dual Delay: zwei Echos (links/rechts) mit eigener Zeit, Feedback, Tone, Crosstalk und Mix. */
class DualDelayProcessor : public pb::Processor
{
public:
    DualDelayProcessor() : pb::Processor (createLayout()) {}

    static pb::Layout createLayout()
    {
        pb::Layout layout;
        // Namen sind Schlüssel des Wörterbuchs (Source/Strings.cpp); IDs, Reihenfolge, Bereiche unverändert
        layout.add (pb::msParam ("timeL", "param.timeL", 1.0f, 2000.0f, 250.0f));
        layout.add (pb::choiceParam ("divisionL", "param.divisionL", DualDelayDsp::divisionNames(), 0));
        layout.add (pb::msParam ("timeR", "param.timeR", 1.0f, 2000.0f, 375.0f));
        layout.add (pb::choiceParam ("divisionR", "param.divisionR", DualDelayDsp::divisionNames(), 0));
        layout.add (pb::floatParam ("feedback", "param.feedback", 0.0f, 95.0f, 40.0f, "%", 0.0f, 0));
        layout.add (pb::floatParam ("tone", "param.tone", -100.0f, 100.0f, 0.0f, {}, 0.0f, 0));
        layout.add (pb::percentParam ("crosstalk", "param.crosstalk", 0.0f));
        layout.add (pb::percentParam ("mix", "param.mix", 0.15f));
        // ab 1.1.0 hinten angehängt; Standardwerte = Verhalten von 1.0.0, damit alte Projekte gleich klingen
        layout.add (pb::boolParam ("link", "param.link", false));
        layout.add (pb::floatParam ("ratio", "param.ratio", 0.2f, 2.0f, 1.5f, "x", 0.0f, 2));
        layout.add (pb::percentParam ("spread", "param.spread", 1.0f));
        layout.add (pb::percentParam ("duck", "param.duck", 0.0f));
        return layout;
    }

    StringArray getEditorParameters() const override
    {
        // Schema 7a: Reihe 1 Zeit + Takt je Seite (Gruppen), Reihe 2 der Rest; Mix rechts hinter der Naht
        return { "timeL", "divisionL", "timeR", "divisionR", "|",
                 "link", "ratio", "feedback", "crosstalk", "duck", "tone", "spread", "mix" };
    }
    Point<int> getEditorSize() const override { return { 900, 486 }; }

    /** Takte zeigen bei Sync aus 1/8 (L) und 1/8 punktiert (R), wie im Soll-Bild. */
    pb::ControlStyle getControlStyle (const String& id) const override
    {
        pb::ControlStyle s;
        if (id == "divisionL") s.beatShownWhenFree = DualDelayDsp::divisionNames().indexOf ("1/8");
        if (id == "divisionR") s.beatShownWhenFree = DualDelayDsp::divisionNames().indexOf ("1/8.");
        return s;
    }

    /** Kopplung: R folgt L x Ratio - Zeit/Takt R inaktiv, Ratio nur mit Kopplung. */
    bool isControlActive (const String& id) const override
    {
        const bool linked = param ("link") > 0.5f;
        if (id == "ratio") return linked;
        if (id == "timeR" || id == "divisionR") return ! linked;
        return true;
    }

    // Takt (Index): 0 frei, 3 1/16, 4 1/16., 5 1/8T, 6 1/8, 7 1/8., 9 1/4
    std::vector<pb::Preset> getFactoryPresets() const override
    {

        return {
            { "Gesang", "Breiter Slapback",       { { "timeL", 80 },  { "timeR", 120 }, { "feedback", 5 },  { "tone", -20 }, { "mix", 20 } } },
            { "Gesang", "Achtel/Punktiert",     { { "divisionL", 6 }, { "divisionR", 7 }, { "feedback", 30 }, { "tone", -30 }, { "duck", 50 }, { "mix", 20 } } },

            { "Raum", "Haas-Echo",                { { "timeL", 10 },  { "timeR", 25 },  { "feedback", 40 }, { "crosstalk", 50 }, { "mix", 25 } } },
            { "Raum", "Reflexionen",              { { "timeL", 37 },  { "timeR", 53 },  { "feedback", 55 }, { "crosstalk", 60 }, { "tone", -40 }, { "mix", 25 } } },

            { "Synth", "Sechzehntel versetzt",    { { "divisionL", 3 }, { "divisionR", 4 }, { "feedback", 45 }, { "crosstalk", 20 }, { "mix", 25 } } },
            { "Synth", "Triolen gegen Achtel",    { { "divisionL", 5 }, { "divisionR", 6 }, { "feedback", 40 }, { "crosstalk", 30 }, { "mix", 25 } } },
            { "Synth", "Fünf gegen Vier",         { { "divisionL", 9 }, { "link", 1 }, { "ratio", 1.25f }, { "feedback", 50 }, { "crosstalk", 40 }, { "mix", 25 } } },

            { "Kreativ", "Mittig gestapelt",      { { "divisionL", 6 }, { "divisionR", 7 }, { "feedback", 45 }, { "spread", 0 }, { "mix", 25 } } },
            { "Kreativ", "Dub-Kreuz",             { { "divisionL", 7 }, { "divisionR", 9 }, { "feedback", 75 }, { "crosstalk", 70 }, { "tone", -60 }, { "mix", 35 } } },
            { "Kreativ", "Taumeln",               { { "timeL", 300 }, { "link", 1 }, { "ratio", 1.03f }, { "feedback", 85 }, { "crosstalk", 50 }, { "tone", -30 }, { "mix", 35 } } },
        };
    }
    Colour getPluginColour() const override { return Colour (0xFF2FD0C0); }
    std::unique_ptr<Component> createDisplay() override { return std::make_unique<PatternDisplay> (*this, bpm); }

    double getTailLengthSeconds() const override
    {
        const double fb = jlimit (0.0, 0.95, (double) param ("feedback") / 100.0);
        const double time = DualDelayDsp::maxDelayMs / 1000.0;
        return fb <= 0.001 ? time : jmin (60.0, time * (1.0 + std::log (0.001) / std::log (fb)));
    }

    void prepareDsp (double newSampleRate, int maxBlockSize, int numChannels) override
    {
        dsp.prepare (newSampleRate, maxBlockSize, numChannels);
    }

    void resetDsp() override { dsp.reset(); }

    void processDsp (AudioBuffer<float>& buffer) override
    {
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto b = pos->getBpm())
                    bpm.store (*b);

        DualDelayDsp::Settings s;
        s.timeMs[0] = param ("timeL");
        s.timeMs[1] = param ("timeR");
        s.division[0] = (int) param ("divisionL");
        s.division[1] = (int) param ("divisionR");
        s.bpm = bpm.load();
        s.feedback = param ("feedback") / 100.0f;
        s.tone = param ("tone") / 100.0f;
        s.crosstalk = param ("crosstalk");
        s.mix = param ("mix");
        s.link = param ("link") > 0.5f;
        s.ratio = param ("ratio");
        s.spread = param ("spread");
        s.duck = param ("duck");
        dsp.process (buffer, s);
    }

private:
    DualDelayDsp dsp;
    std::atomic<double> bpm { 120.0 };
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DualDelayProcessor(); }
