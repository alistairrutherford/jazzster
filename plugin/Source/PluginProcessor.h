#pragma once

#include "PianoSynth.h"
#include "Presets.h"

#include <chordcore/ChordEngine.h>
#include <chordcore/TakeRecorder.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <memory>
#include <vector>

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
class JazzsterProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    /** Version of the saved-state format (1 = Jazzster 1.0). */
    static constexpr int kStateVersion = 1;

    JazzsterProcessor();
    ~JazzsterProcessor() override { stopTimer(); }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    /** Bypassed: silent, MIDI passes through, and anything Jazzster was playing is ended. */
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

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
    /** Sets a parameter by ID, telling the host (message thread). */
    void setParameterValue(const char* id, float value);

    // --- Palette editing, voicing libraries and presets. Message thread only.
    const chordcore::PaletteLayout& paletteLayout() const { return layout; }
    void setPaletteLayout(const chordcore::PaletteLayout& newLayout);
    const chordcore::VoicingLibrary& voicingLibrary() const { return *library; }
    bool hasCustomVoicingLibrary() const { return customLibraryJson.isNotEmpty(); }
    /** Loads a voicing library from JSON (see LibraryIO.h). On failure nothing changes. */
    bool loadVoicingLibrary(const juce::String& json, juce::String& error);
    void useBuiltInVoicings();

    Preset currentSettingsAsPreset(const juce::String& name) const;
    void applyPreset(const Preset& preset);
    const juce::String& presetName() const { return currentPresetName; }
    bool isPresetModified() const { return presetModified; }
    void markPresetSaved(const juce::String& name);

    // --- Recording the MIDI output. Message thread only.
    /** Starts a new take at the next audio block; it replaces the previous one. */
    void startRecording() { recorder.start(); }
    void stopRecording() { recorder.stop(); }
    bool isRecording() const { return recorder.isRecording(); }
    /** Collects what the audio thread has recorded so far and returns the take (raw, not finalised). */
    const chordcore::Take& collectTake();
    void clearTake();

    /** Editor size relative to its design size; saved with the project. */
    float editorScale() const { return uiScale; }
    void setEditorScale(float scale) { uiScale = juce::jlimit(0.5f, 2.5f, scale); }

    /** Increases whenever the palette (layout or library) changes, so the UI knows to refresh. */
    int paletteVersion() const { return version.load(); }

    /** Notes coming in (from the host and from clicks on the UI keyboards/pads). */
    juce::MidiKeyboardState inputKeyboard;
    /** Notes the plugin is playing, for the voicing preview. */
    juce::MidiKeyboardState outputKeyboard;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void updateEngineParams();
    void publishPalette();
    void timerCallback() override { collectTake(); }
    chordcore::HostTiming hostTiming();

    chordcore::PaletteLayout layout = chordcore::PaletteLayout::standard();
    // Every library ever loaded stays alive: palettes still held by the audio thread may point at one.
    std::vector<std::unique_ptr<chordcore::VoicingLibrary>> loadedLibraries;
    const chordcore::VoicingLibrary* library = &chordcore::VoicingLibrary::builtIn();
    juce::String customLibraryJson;
    juce::String currentPresetName = "Standard";
    bool presetModified = false;
    std::atomic<int> version{0};

    juce::AudioProcessorValueTreeState apvts;
    chordcore::ChordEngine chordEngine;

    std::array<chordcore::MidiEvent, chordcore::EventList::capacity> engineInput{};
    chordcore::EventList engineOutput;
    juce::MidiBuffer outMidi;

    bool wasBypassed = false;  // audio thread only

    chordcore::TakeRecorder recorder;
    chordcore::Take take;
    float uiScale = 1.0f;

    PianoSynthesiser synth;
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
