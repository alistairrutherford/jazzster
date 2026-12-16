#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>

/**
 * A lightweight synthesised piano, so the plugin makes sound in every DAW (including ones that
 * cannot route MIDI out of a plugin, such as Ableton Live).
 *
 * Each voice sums inharmonic partials (like a stretched piano string) with a fast-then-slow decay,
 * plus a short filtered-noise "hammer" at the attack. Higher velocities are brighter.
 * This is a placeholder until a multisampled piano replaces it.
 */
struct PianoSound : juce::SynthesiserSound {
    bool appliesToNote(int) override { return true; }
    bool appliesToChannel(int) override { return true; }
};

class PianoVoice : public juce::SynthesiserVoice {
public:
    bool canPlaySound(juce::SynthesiserSound* s) override { return dynamic_cast<PianoSound*>(s) != nullptr; }

    void startNote(int midiNote, float velocity, juce::SynthesiserSound*, int pitchWheel) override;
    void stopNote(float velocity, bool allowTailOff) override;
    void pitchWheelMoved(int) override {}
    void controllerMoved(int, int) override {}
    void renderNextBlock(juce::AudioBuffer<float>& output, int startSample, int numSamples) override;

private:
    static constexpr int kPartials = 10;

    struct Partial {
        double re = 0, im = 0;          // rotating phasor (cheap sine oscillator)
        double cosStep = 1, sinStep = 0;
        double fast = 0, slow = 0;      // two decay stages
        double fastCoeff = 1, slowCoeff = 1;
    };

    std::array<Partial, kPartials> partials{};
    int numActivePartials = 0;

    double hammerEnv = 0, hammerCoeff = 0, hammerLp = 0, hammerLpCoeff = 0;
    juce::Random random;

    double release = 1.0, releaseCoeff = 1.0;
    bool releasing = false;
    float panLeft = 0.7f, panRight = 0.7f;
};

/**
 * juce::Synthesiser with voice stealing that never allocates. (JUCE's own rebuilds a list of voices
 * on every steal, which allocates on the audio thread.) Same rules: steal the oldest voice playing
 * the same pitch, then the oldest released voice, then the oldest with no key down, then the oldest,
 * always protecting the lowest and highest held notes where possible.
 */
class PianoSynthesiser : public juce::Synthesiser {
protected:
    juce::SynthesiserVoice* findVoiceToSteal(juce::SynthesiserSound* sound, int midiChannel, int midiNoteNumber) const override;
};
