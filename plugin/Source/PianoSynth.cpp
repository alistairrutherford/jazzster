#include "PianoSynth.h"

#include <cmath>

namespace {
double decayCoeff(double seconds, double sampleRate) { return std::exp(-1.0 / (std::max(0.001, seconds) * sampleRate)); }
}  // namespace

void PianoVoice::startNote(int midiNote, float velocity, juce::SynthesiserSound*, int) {
    const double sr = getSampleRate();
    const double f0 = juce::MidiMessage::getMidiNoteInHertz(midiNote);
    const double vel = juce::jlimit(0.0, 1.0, static_cast<double>(velocity));

    // Low strings ring for longer than high ones.
    const double noteDecay = juce::jmap(juce::jlimit(21.0, 108.0, static_cast<double>(midiNote)), 21.0, 108.0, 9.0, 0.9);
    // Harder hits excite more upper partials.
    const double rolloff = 1.9 - 0.9 * vel;
    const double inharmonicity = 0.00012 + 0.0000035 * std::max(0, midiNote - 40);
    const double loudness = 0.10 * (0.25 + 0.75 * vel * vel);

    numActivePartials = 0;
    for (int k = 1; k <= kPartials; ++k) {
        const double fk = k * f0 * std::sqrt(1.0 + inharmonicity * k * k);
        if (fk > sr * 0.45) break;

        auto& p = partials[static_cast<std::size_t>(numActivePartials++)];
        const double w = juce::MathConstants<double>::twoPi * fk / sr;
        p.re = 0.0;
        p.im = 1.0;  // start at phase 0 of a sine via (im) channel below
        p.cosStep = std::cos(w);
        p.sinStep = std::sin(w);

        const double amp = loudness / std::pow(static_cast<double>(k), rolloff);
        p.fast = amp * 0.55;
        p.slow = amp * 0.45;
        const double partialDecay = noteDecay / (1.0 + 0.35 * (k - 1));
        p.fastCoeff = decayCoeff(partialDecay * 0.18, sr);
        p.slowCoeff = decayCoeff(partialDecay, sr);
    }

    hammerEnv = 0.03 * vel;
    hammerCoeff = decayCoeff(0.006, sr);
    hammerLp = 0.0;
    const double cutoff = 800.0 + 5000.0 * vel;
    hammerLpCoeff = 1.0 - std::exp(-juce::MathConstants<double>::twoPi * cutoff / sr);

    release = 1.0;
    releaseCoeff = 1.0;
    releasing = false;

    // Spread notes across the stereo field: low to the left, high to the right.
    const float pan = juce::jmap(static_cast<float>(juce::jlimit(28, 96, midiNote)), 28.0f, 96.0f, -0.35f, 0.35f);
    panLeft = std::cos((pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f);
    panRight = std::sin((pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f);
}

void PianoVoice::stopNote(float, bool allowTailOff) {
    if (!allowTailOff) {
        clearCurrentNote();
        numActivePartials = 0;
        return;
    }
    releasing = true;
    releaseCoeff = decayCoeff(0.12, getSampleRate());  // damper falls
}

void PianoVoice::renderNextBlock(juce::AudioBuffer<float>& output, int startSample, int numSamples) {
    if (numActivePartials == 0 || !isVoiceActive()) return;

    float* left = output.getWritePointer(0);
    float* right = output.getNumChannels() > 1 ? output.getWritePointer(1) : nullptr;

    for (int i = 0; i < numSamples; ++i) {
        double s = 0.0;
        for (int k = 0; k < numActivePartials; ++k) {
            auto& p = partials[static_cast<std::size_t>(k)];
            const double re = p.re * p.cosStep - p.im * p.sinStep;
            const double im = p.re * p.sinStep + p.im * p.cosStep;
            p.re = re;
            p.im = im;
            s += re * (p.fast + p.slow);
            p.fast *= p.fastCoeff;
            p.slow *= p.slowCoeff;
        }

        hammerLp += hammerLpCoeff * ((random.nextDouble() * 2.0 - 1.0) * hammerEnv - hammerLp);
        hammerEnv *= hammerCoeff;
        s += hammerLp;

        if (releasing) release *= releaseCoeff;
        s *= release;

        const auto sample = static_cast<float>(s);
        left[startSample + i] += sample * panLeft;
        if (right != nullptr) right[startSample + i] += sample * panRight;
    }

    // Keep the phasors on the unit circle, and free the voice once it is silent.
    double level = 0.0;
    for (int k = 0; k < numActivePartials; ++k) {
        auto& p = partials[static_cast<std::size_t>(k)];
        const double mag = std::sqrt(p.re * p.re + p.im * p.im);
        if (mag > 0.0) {
            p.re /= mag;
            p.im /= mag;
        }
        level += p.fast + p.slow;
    }
    if (level * release < 1.0e-5) {
        clearCurrentNote();
        numActivePartials = 0;
    }
}

// ---------------------------------------------------------------------------------------------- PianoSynthesiser

juce::SynthesiserVoice* PianoSynthesiser::findVoiceToSteal(juce::SynthesiserSound* sound, int, int midiNoteNumber) const {
    // The lowest and highest notes still held (by a key or the pedal) are protected.
    juce::SynthesiserVoice* low = nullptr;
    juce::SynthesiserVoice* top = nullptr;
    for (auto* voice : voices) {
        if (!voice->canPlaySound(sound) || voice->isPlayingButReleased()) continue;
        const int note = voice->getCurrentlyPlayingNote();
        if (low == nullptr || note < low->getCurrentlyPlayingNote()) low = voice;
        if (top == nullptr || note > top->getCurrentlyPlayingNote()) top = voice;
    }
    if (top == low) top = nullptr;

    auto oldestWhere = [&](auto&& accept) -> juce::SynthesiserVoice* {
        juce::SynthesiserVoice* oldest = nullptr;
        for (auto* voice : voices)
            if (voice->canPlaySound(sound) && accept(voice) && (oldest == nullptr || voice->wasStartedBefore(*oldest)))
                oldest = voice;
        return oldest;
    };
    auto unprotected = [&](const juce::SynthesiserVoice* v) { return v != low && v != top; };

    if (auto* v = oldestWhere([&](auto* voice) { return voice->getCurrentlyPlayingNote() == midiNoteNumber; })) return v;
    if (auto* v = oldestWhere([&](auto* voice) { return unprotected(voice) && voice->isPlayingButReleased(); })) return v;
    if (auto* v = oldestWhere([&](auto* voice) { return unprotected(voice) && !voice->isKeyDown(); })) return v;
    if (auto* v = oldestWhere(unprotected)) return v;
    return top != nullptr ? top : low;
}
