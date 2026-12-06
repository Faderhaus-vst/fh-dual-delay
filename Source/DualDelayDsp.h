#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

/** DSP von FH Dual Delay: je ein Echo links und rechts mit eigener Zeit (frei oder im Songtempo),
    gemeinsames Feedback, Tone (dunkler/heller pro Wiederholung), Crosstalk (Feedback wechselt die Seite) und Mix.
    Ohne Latenz, alle Änderungen geglättet. */
class DualDelayDsp
{
public:
    struct Settings
    {
        float timeMs[2] = { 250.0f, 375.0f };   // freie Zeit links/rechts, gilt bei division == 0
        int division[2] = { 0, 0 };             // 0 = frei, sonst Notenwert aus divisionNames()
        double bpm = 120.0;
        float feedback = 0.4f;                  // 0 .. 0,95
        float tone = 0.0f;                      // -1 dunkel .. 0 neutral .. +1 hell
        float crosstalk = 0.0f;                 // 0 .. 1: Anteil des Feedbacks, der zur anderen Seite geht
        float mix = 0.15f;                      // 0..1, bei 50 % trocken und Echo voll
        bool link = false;                      // Ratio-Kopplung: Zeit R = Zeit L x ratio
        float ratio = 1.5f;                     // 0,2 .. 2
        float spread = 1.0f;                    // 0 = beide Echos mittig .. 1 = L ganz links, R ganz rechts
        float duck = 0.0f;                      // 0..1: Echos werden leiser, solange der Eingang spielt
    };

    static constexpr float maxDelayMs = 4000.0f;
    static constexpr float maxFeedback = 0.95f;

    static juce::StringArray divisionNames();
    static double divisionBeats (int index);
    static float effectiveTimeMs (const Settings&, int side);

    /** Eckfrequenzen der Tone-Filter (Tiefpass, Hochpass) für einen Tone-Wert. */
    static std::pair<float, float> toneCutoffs (float tone);

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();
    void process (juce::AudioBuffer<float>&, const Settings&);

private:
    struct OnePole
    {
        float s = 0.0f;
        float lowpass (float x, float G) { const float v = (x - s) * G, y = v + s; s = y + v; return y; }
    };

    void updateTone (float tone);

    double sampleRate = 44100.0;
    std::vector<float> line[2];
    int mask = 0, writePos = 0;
    double delaySamples[2] {}, delayCoef = 0.0;
    bool firstBlock = true;
    OnePole lp[2], hpState[2];
    float lpG = 1.0f, hpG = 0.0f;
    juce::SmoothedValue<float> feedback { 0.0f }, tone { 0.0f }, crosstalk { 0.0f }, dryGain { 1.0f }, wetGain { 0.0f },
                               spread { 1.0f }, duck { 0.0f };
    float envelope = 0.0f, envAttack = 0.0f, envRelease = 0.0f;
};
