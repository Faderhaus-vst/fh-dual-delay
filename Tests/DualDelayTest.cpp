// Messprogramm für FH Dual Delay - läuft im Release-CI, Release nur wenn alles grün ist.
#include "DualDelayDsp.h"
#include "PbTest.h"

using namespace pbtest;
using juce::String;

namespace
{
    constexpr double sr = 48000.0;

    void processRange (DualDelayDsp& dsp, Buffer& b, int start, int length, const DualDelayDsp::Settings& s)
    {
        for (int pos = start; pos < start + length; pos += 512)
        {
            Buffer view (b.getArrayOfWritePointers(), b.getNumChannels(), pos, juce::jmin (512, start + length - pos));
            dsp.process (view, s);
        }
    }

    void processAll (DualDelayDsp& dsp, Buffer& b, const DualDelayDsp::Settings& s) { processRange (dsp, b, 0, b.getNumSamples(), s); }

    DualDelayDsp::Settings wetOnly()
    {
        DualDelayDsp::Settings s;
        s.feedback = 0.0f;
        s.mix = 1.0f;
        return s;
    }

    /** Pegelverhältnis Echo/Eingang (dB) für einen Sinus, nur Echo, ohne Feedback. */
    float echoGainDb (double hz, float tone)
    {
        DualDelayDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto s = wetOnly();
        s.timeMs[0] = s.timeMs[1] = 50.0f;
        s.tone = tone;
        auto x = sine (hz, 1.0, sr, 0.5f);
        const auto input = x;
        processAll (dsp, x, s);
        return rmsDb (x, 24000, 24000) - rmsDb (input, 24000, 24000);
    }
}

int main()
{
    Report r ("FH Dual Delay");

    // eigene Zeiten links/rechts
    {
        DualDelayDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto s = wetOnly();
        s.timeMs[0] = 250.0f;
        s.timeMs[1] = 375.0f;
        auto x = impulse (30000, 0);
        processAll (dsp, x, s);
        r.check (indexOfPeak (x, 0) == 12000 && indexOfPeak (x, 1) == 18000,
                 "Zeit L 250 ms / R 375 ms: Echos bei Sample " + String (indexOfPeak (x, 0)) + " / " + String (indexOfPeak (x, 1)));
    }

    // Songtempo: 1/8. links, 1/4 rechts bei 100 BPM = 450 ms / 600 ms
    {
        DualDelayDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto s = wetOnly();
        s.division[0] = DualDelayDsp::divisionNames().indexOf ("1/8.");
        s.division[1] = DualDelayDsp::divisionNames().indexOf ("1/4");
        s.bpm = 100.0;
        auto x = impulse (40000, 0);
        processAll (dsp, x, s);
        r.check (indexOfPeak (x, 0) == 21600 && indexOfPeak (x, 1) == 28800,
                 "Tempo 100 BPM, 1/8. und 1/4: Echos bei " + String (indexOfPeak (x, 0)) + " / " + String (indexOfPeak (x, 1))
                     + " (soll 21600 / 28800)");
    }

    // Tone 0: neutral; Tone dunkel/hell: Höhen bzw. Tiefen deutlich leiser
    {
        const float flat1k = echoGainDb (1000.0, 0.0f), flat5k = echoGainDb (5000.0, 0.0f), flat100 = echoGainDb (100.0, 0.0f);
        r.check (std::abs (flat1k) < 0.1f && std::abs (flat5k) < 0.5f && std::abs (flat100) < 0.2f,
                 "Tone 0: Echo neutral (100 Hz " + fmt (flat100) + ", 1 kHz " + fmt (flat1k) + ", 5 kHz " + fmt (flat5k) + " dB)");

        const float dark5k = echoGainDb (5000.0, -1.0f), bright100 = echoGainDb (100.0, 1.0f);
        r.check (dark5k < -12.0f, "Tone -100: 5 kHz im Echo " + fmt (dark5k, 1) + " dB");
        r.check (bright100 < -12.0f, "Tone +100: 100 Hz im Echo " + fmt (bright100, 1) + " dB");
    }

    // Crosstalk 100 %: Feedback wechselt die Seite (Impuls nur links)
    {
        DualDelayDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto s = wetOnly();
        s.timeMs[0] = 100.0f;
        s.timeMs[1] = 150.0f;
        s.feedback = 0.5f;
        s.crosstalk = 1.0f;
        auto x = impulse (20000, 0);
        x.clear (1, 0, x.getNumSamples());
        processAll (dsp, x, s);
        const float sameSide = peak (x, 9000, 1500, 0), otherSide = peak (x, 11500, 1000, 1);
        r.check (indexOfPeak (x, 0) == 4800 && indexOfPeak (x, 1) == 12000 && sameSide < 0.01f && otherSide > 0.3f,
                 "Crosstalk 100 %: 2. Echo rechts bei 250 ms (Pegel " + fmt (otherSide, 3) + "), links keins");
    }

    // Mix 0: unverändert, Latenz 0
    {
        DualDelayDsp dsp;
        dsp.prepare (sr, 512, 2);
        DualDelayDsp::Settings s;
        s.mix = 0.0f;
        auto x = impulse (30000, 100);
        processAll (dsp, x, s);
        r.check (indexOfPeak (x) == 100 && near (x.getSample (0, 100), 1.0f, 1.0e-6f) && peak (x, 101) < 1.0e-6f,
                 "Mix 0 %: unverändert, Latenz 0 Samples");
    }

    // Zeitänderung beim Spielen ohne Sprung
    {
        DualDelayDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto s = wetOnly();
        s.feedback = 0.3f;
        auto x = sine (200.0, 2.0, sr, 0.5f);
        processRange (dsp, x, 0, 48000, s);
        s.timeMs[0] = 320.0f;
        s.timeMs[1] = 290.0f;
        s.tone = -0.8f;
        processRange (dsp, x, 48000, 48000, s);
        const float step = juce::jmax (maxStep (x, 0), maxStep (x, 1));
        r.check (step < 0.05f, "Zeit und Tone ändern beim Spielen: kein Knackser (größter Schritt " + fmt (step, 4) + ")");
    }

    // Feedback 95 % bei allen Tone-Stellungen und Crosstalk 50 %: stabil
    {
        bool ok = true;
        float worst = 0.0f;
        for (float tone : { -1.0f, 0.0f, 1.0f })
        {
            DualDelayDsp dsp;
            dsp.prepare (sr, 512, 2);
            auto s = wetOnly();
            s.timeMs[0] = 40.0f;
            s.timeMs[1] = 70.0f;
            s.feedback = 0.95f;
            s.crosstalk = 0.5f;
            s.tone = tone;
            auto x = noise (6.0, sr, 1.0f);
            x.clear (24000, x.getNumSamples() - 24000);
            processAll (dsp, x, s);
            worst = juce::jmax (worst, peak (x, x.getNumSamples() - 24000));
            ok = ok && allFinite (x) && peak (x) < 4.0f;
        }
        r.check (ok && worst < 0.2f, "Feedback 95 %: stabil, klingt ab (Spitze am Ende " + fmt (worst, 3) + ")");
    }

    // Mono und Stille
    {
        DualDelayDsp dsp;
        dsp.prepare (sr, 512, 1);
        auto s = wetOnly();
        s.timeMs[0] = 10.0f;
        auto x = impulse (2000, 0, 1);
        processAll (dsp, x, s);
        r.check (indexOfPeak (x) == 480, "Mono: Echo nach 10 ms (Sample " + String (indexOfPeak (x)) + ")");

        DualDelayDsp quietDsp;
        quietDsp.prepare (sr, 512, 2);
        auto quiet = silence (1.0, sr);
        processAll (quietDsp, quiet, {});
        r.check (peak (quiet) < 1.0e-6f, "Stille bleibt still");
    }

    // Pegel mit Standardwerten wie FH Inspect: 1 s Stille, dann 1 kHz in 6-dB-Stufen je 0,5 s bis -18 dBFS,
    // gemessen im letzten Viertel der -18-dB-Stufe. Referenz Dual Delay: -0,1 dB; PB 1.0.0 lag bei +5,2 dB.
    {
        DualDelayDsp dsp;
        dsp.prepare (sr, 512, 2);
        const int seg = (int) (sr * 0.5);
        Buffer x (2, (int) sr + 8 * seg);
        x.clear();
        for (int k = 0; k < 8; ++k)
            for (int i = 0; i < seg; ++i)
            {
                const float v = juce::Decibels::decibelsToGain (-60.0f + 6.0f * (float) k)
                              * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / sr);
                x.setSample (0, (int) sr + k * seg + i, v);
                x.setSample (1, (int) sr + k * seg + i, v);
            }
        processAll (dsp, x, {});
        const int from = x.getNumSamples() - seg / 2;
        const float gainL = rmsDb (x, from, seg / 2, 0) + 21.0103f, gainR = rmsDb (x, from, seg / 2, 1) + 21.0103f;
        r.check (gainL < 3.0f && gainR < 3.0f, "Standardwerte: Pegel L " + fmt (gainL, 1) + " / R " + fmt (gainR, 1) + " dB (vorher +5,2)");
    }

    // Ratio-Kopplung: R = L x Ratio, auch im Songtempo
    {
        DualDelayDsp::Settings s;
        s.timeMs[0] = 200.0f;
        s.timeMs[1] = 999.0f;
        s.link = true;
        s.ratio = 1.5f;
        r.check (near (DualDelayDsp::effectiveTimeMs (s, 1), 300.0f, 0.01f), "Kopplung: 200 ms x 1,5 = " + fmt (DualDelayDsp::effectiveTimeMs (s, 1), 1) + " ms");
        s.division[0] = DualDelayDsp::divisionNames().indexOf ("1/4");
        s.ratio = 0.5f;
        r.check (near (DualDelayDsp::effectiveTimeMs (s, 1), 250.0f, 0.01f), "Kopplung im Tempo: 1/4 bei 120 BPM x 0,5 = " + fmt (DualDelayDsp::effectiveTimeMs (s, 1), 1) + " ms");

        DualDelayDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto w = wetOnly();
        w.timeMs[0] = 100.0f;
        w.link = true;
        w.ratio = 2.0f;
        auto x = impulse (20000, 0);
        processAll (dsp, x, w);
        r.check (indexOfPeak (x, 0) == 4800 && indexOfPeak (x, 1) == 9600, "Kopplung: Echo R bei Sample " + String (indexOfPeak (x, 1)) + " (soll 9600)");
    }

    // Spread 0: beide Echos mittig, je halb auf beiden Seiten
    {
        DualDelayDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto s = wetOnly();
        s.timeMs[0] = 10.0f;
        s.timeMs[1] = 20.0f;
        s.spread = 0.0f;
        auto x = impulse (2000, 0);
        processAll (dsp, x, s);
        r.check (near (x.getSample (0, 480), 0.5f, 1.0e-4f) && near (x.getSample (1, 480), 0.5f, 1.0e-4f)
                 && near (x.getSample (0, 960), 0.5f, 1.0e-4f) && near (x.getSample (1, 960), 0.5f, 1.0e-4f),
                 "Spread 0: beide Echos mittig (L " + fmt (x.getSample (0, 480), 3) + ", R " + fmt (x.getSample (1, 480), 3) + ")");
    }

    // Duck 100 %: Echos leise, solange der Eingang spielt, danach wieder da
    {
        DualDelayDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto s = wetOnly();
        s.timeMs[0] = s.timeMs[1] = 600.0f;
        s.mix = 0.5f;
        s.duck = 1.0f;
        auto x = sine (500.0, 2.0, sr);
        x.clear (48000, 48000);
        Buffer ref (x);
        processAll (dsp, x, s);
        // Echo während des Spielens: Ausgang minus Eingang
        Buffer diff (2, 16000);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 16000; ++i)
                diff.setSample (c, i, x.getSample (c, 30000 + i) - ref.getSample (c, 30000 + i));
        const float during = rmsDb (diff) - rmsDb (ref, 30000, 16000);
        const float after = rmsDb (x, 48000 + 24000, 4800) - rmsDb (ref, 40000, 4800);
        r.check (during < -20.0f, "Duck 100 %: Echo beim Spielen " + fmt (during, 1) + " dB");
        r.check (after > -6.0f, "Duck 100 %: Echo danach wieder da (" + fmt (after, 1) + " dB)");
    }

    return r.finish();
}
