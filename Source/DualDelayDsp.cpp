#include "DualDelayDsp.h"

namespace
{
    // Notenwerte in Viertelnoten; T = Triole, . = punktiert
    struct Division { const char* name; double beats; };
    constexpr Division divisions[] = {
        { "choice.division.free", 0.0 },{ "1/32", 0.125 },      { "1/16T", 1.0 / 6.0 }, { "1/16", 0.25 },
        { "1/16.", 0.375 },     { "1/8T", 1.0 / 3.0 },  { "1/8", 0.5 },         { "1/8.", 0.75 },
        { "1/4T", 2.0 / 3.0 },  { "1/4", 1.0 },         { "1/4.", 1.5 },        { "1/2", 2.0 },
        { "1/2.", 3.0 },        { "1/1", 4.0 } };

    inline float readHermite (const std::vector<float>& b, int mask, double pos)
    {
        const int i = (int) std::floor (pos);
        const float f = (float) (pos - i);
        const float xm1 = b[(size_t) ((i - 1) & mask)], x0 = b[(size_t) (i & mask)];
        const float x1 = b[(size_t) ((i + 1) & mask)], x2 = b[(size_t) ((i + 2) & mask)];
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }
}

juce::StringArray DualDelayDsp::divisionNames()
{
    juce::StringArray names;
    for (auto& d : divisions)
        names.add (d.name);
    return names;
}

double DualDelayDsp::divisionBeats (int index)
{
    return index > 0 && index < (int) std::size (divisions) ? divisions[index].beats : 0.0;
}

float DualDelayDsp::effectiveTimeMs (const Settings& s, int side)
{
    // Ratio-Kopplung: rechts folgt links mal Ratio (auch im Songtempo)
    if (side == 1 && s.link)
        return juce::jlimit (1.0f, maxDelayMs, effectiveTimeMs (s, 0) * juce::jlimit (0.2f, 2.0f, s.ratio));

    const double beats = divisionBeats (s.division[side]);
    const double ms = beats > 0.0 ? beats * 60000.0 / juce::jlimit (20.0, 999.0, s.bpm) : (double) s.timeMs[side];
    return (float) juce::jlimit (1.0, (double) maxDelayMs, ms);
}

std::pair<float, float> DualDelayDsp::toneCutoffs (float t)
{
    t = juce::jlimit (-1.0f, 1.0f, t);
    // dunkler: Tiefpass 20 kHz -> 1 kHz; heller: Hochpass 20 Hz -> 1 kHz
    const float lowpassHz = 20000.0f * std::pow (1000.0f / 20000.0f, juce::jmax (0.0f, -t));
    const float highpassHz = 20.0f * std::pow (1000.0f / 20.0f, juce::jmax (0.0f, t));
    return { lowpassHz, highpassHz };
}

void DualDelayDsp::prepare (double sr, int, int)
{
    sampleRate = sr;
    const int size = juce::nextPowerOfTwo ((int) std::ceil (sr * maxDelayMs / 1000.0) + 8);
    mask = size - 1;
    for (auto& l : line)
        l.assign ((size_t) size, 0.0f);

    delayCoef = 1.0 - std::exp (-1.0 / (0.08 * sr));
    envAttack = 1.0f - std::exp (-1.0f / (0.005f * (float) sr));
    envRelease = 1.0f - std::exp (-1.0f / (0.25f * (float) sr));
    for (auto* v : { &feedback, &tone, &crosstalk, &dryGain, &wetGain, &spread, &duck })
        v->reset (sr, 0.02);

    reset();
}

void DualDelayDsp::reset()
{
    for (auto& l : line)
        std::fill (l.begin(), l.end(), 0.0f);
    for (auto& f : lp) f.s = 0.0f;
    for (auto& f : hpState) f.s = 0.0f;
    writePos = 0;
    envelope = 0.0f;
    firstBlock = true;
}

void DualDelayDsp::updateTone (float t)
{
    const auto [lowHz, highHz] = toneCutoffs (t);
    const float nyquistSafe = (float) sampleRate * 0.49f;
    const float gl = std::tan (juce::MathConstants<float>::pi * juce::jmin (lowHz, nyquistSafe) / (float) sampleRate);
    const float gh = std::tan (juce::MathConstants<float>::pi * juce::jmin (highHz, nyquistSafe) / (float) sampleRate);
    // um 0 herum blendet der Tiefpass auf "ganz offen" (G = 1 lässt das Signal exakt durch),
    // damit Tone 0 die Echos nicht dämpft; der Hochpass ist bei t <= 0 aus (G = 0)
    const float openness = juce::jmin (1.0f, juce::jmax (0.0f, -t) * 4.0f);
    lpG = 1.0f + (gl / (1.0f + gl) - 1.0f) * openness;
    hpG = t > 0.0f ? gh / (1.0f + gh) : 0.0f;
}

void DualDelayDsp::process (juce::AudioBuffer<float>& buffer, const Settings& s)
{
    double target[2];
    for (int side = 0; side < 2; ++side)
        target[side] = juce::jmax (3.0, effectiveTimeMs (s, side) * sampleRate / 1000.0);

    const float m = juce::jlimit (0.0f, 1.0f, s.mix);
    feedback.setTargetValue (juce::jlimit (0.0f, maxFeedback, s.feedback));
    tone.setTargetValue (juce::jlimit (-1.0f, 1.0f, s.tone));
    crosstalk.setTargetValue (juce::jlimit (0.0f, 1.0f, s.crosstalk));
    dryGain.setTargetValue (juce::jmin (1.0f, 2.0f * (1.0f - m)));
    wetGain.setTargetValue (juce::jmin (1.0f, 2.0f * m));
    spread.setTargetValue (juce::jlimit (0.0f, 1.0f, s.spread));
    duck.setTargetValue (juce::jlimit (0.0f, 1.0f, s.duck));

    if (firstBlock)
    {
        delaySamples[0] = target[0];
        delaySamples[1] = target[1];
        for (auto* v : { &feedback, &tone, &crosstalk, &dryGain, &wetGain, &spread, &duck })
            v->setCurrentAndTargetValue (v->getTargetValue());
        updateTone (tone.getTargetValue());
        firstBlock = false;
    }

    const int n = buffer.getNumSamples();
    const bool stereo = buffer.getNumChannels() > 1;
    auto* l = buffer.getWritePointer (0);
    auto* r = stereo ? buffer.getWritePointer (1) : nullptr;

    for (int i = 0; i < n; ++i)
    {
        if (tone.isSmoothing() && (i & 15) == 0)
            updateTone (tone.getCurrentValue());

        delaySamples[0] += (target[0] - delaySamples[0]) * delayCoef;
        delaySamples[1] += (target[1] - delaySamples[1]) * delayCoef;

        const float fb = feedback.getNextValue(), ct = crosstalk.getNextValue();
        const float dg = dryGain.getNextValue(), wg = wetGain.getNextValue();
        tone.skip (1);
        const float sp = spread.getNextValue(), dk = duck.getNextValue();

        // Ducking: Hüllkurve des Eingangs drückt die Echos
        const float level = stereo ? juce::jmax (std::abs (l[i]), std::abs (r[i])) : std::abs (l[i]);
        envelope += (level - envelope) * (level > envelope ? envAttack : envRelease);
        const float wgDuck = wg * (1.0f - dk * juce::jmin (1.0f, envelope * 2.0f));

        // Echo lesen und durch die Tone-Filter: jede Wiederholung wird ein Stück dunkler/heller
        float wet[2];
        for (int side = 0; side < (stereo ? 2 : 1); ++side)
        {
            const float raw = readHermite (line[side], mask, (double) writePos - delaySamples[side]);
            const float low = lp[side].lowpass (raw, lpG);
            wet[side] = low - hpState[side].lowpass (low, hpG);
        }

        if (stereo)
        {
            const float inL = l[i], inR = r[i];
            line[0][(size_t) writePos] = inL + fb * ((1.0f - ct) * wet[0] + ct * wet[1]);
            line[1][(size_t) writePos] = inR + fb * ((1.0f - ct) * wet[1] + ct * wet[0]);
            // Spread: 1 = Echo L ganz links, Echo R ganz rechts; 0 = beide mittig
            const float own = 0.5f * (1.0f + sp), other = 0.5f * (1.0f - sp);
            l[i] = dg * inL + wgDuck * (own * wet[0] + other * wet[1]);
            r[i] = dg * inR + wgDuck * (own * wet[1] + other * wet[0]);
        }
        else
        {
            const float in = l[i];
            line[0][(size_t) writePos] = in + fb * wet[0];
            l[i] = dg * in + wgDuck * wet[0];
        }

        writePos = (writePos + 1) & mask;
    }

    if (tone.isSmoothing() || ! juce::approximatelyEqual (tone.getCurrentValue(), tone.getTargetValue()))
        updateTone (tone.getCurrentValue());
}
