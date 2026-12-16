#pragma once

#include "PianoSynth.h"

#include <chordcore/ChordEngine.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <array>

namespace ParamIDs {
inline constexpr const char* key = "key";
inline constexpr const char* cascade = "cascade";
inline constexpr const char* cascadeDirection = "cascadeDirection";
inline constexpr const char* cascadeCurve = "cascadeCurve";
inline constexpr const char* modWheel = "modWheelVariation";
inline constexpr const char* humanize = "humanize";
inline constexpr const char* touch = "touch";
inline constexpr const char* room = "room";
inline constexpr const char* volume = "volume";
}  // namespace ParamIDs

/**
 * Instrument plugin: MIDI in -> chord engine -> (built-in piano + MIDI out).
 */
class JazzsterProcessor : public juce::AudioProcessor {
public:
    JazzsterProcessor();
    ~JazzsterProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& parameters() { return apvts; }
    chordcore::ChordEngine& engine() { return chordEngine; }
    int currentKeyIndex() const;

    /** Notes coming in (from the host and from clicks on the UI keyboards/pads). */
    juce::MidiKeyboardState inputKeyboard;
    /** Notes the plugin is playing, for the voicing preview. */
    juce::MidiKeyboardState outputKeyboard;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void updateEngineParams();

    juce::AudioProcessorValueTreeState apvts;
    chordcore::ChordEngine chordEngine;

    std::array<chordcore::MidiEvent, chordcore::EventList::capacity> engineInput{};
    chordcore::EventList engineOutput;
    juce::MidiBuffer outMidi;

    juce::Synthesiser synth;
    juce::Reverb reverb;
    juce::SmoothedValue<float> gain;

    std::atomic<float>* keyParam = nullptr;
    std::atomic<float>* cascadeParam = nullptr;
    std::atomic<float>* cascadeDirectionParam = nullptr;
    std::atomic<float>* cascadeCurveParam = nullptr;
    std::atomic<float>* modWheelParam = nullptr;
    std::atomic<float>* humanizeParam = nullptr;
    std::atomic<float>* touchParam = nullptr;
    std::atomic<float>* roomParam = nullptr;
    std::atomic<float>* volumeParam = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(JazzsterProcessor)
};
