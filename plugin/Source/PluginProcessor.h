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

    // --- Chord sequence. Message thread only.
    const chordcore::Sequence& sequence() const { return sequenceModel; }
    /** Replaces the sequence; the audio thread picks it up at its next block. */
    void setSequence(const chordcore::Sequence& newSequence);
    /** The Play switch: loops the sequence (following the host's song position while it plays). */
    void setSequencePlaying(bool on) { sequencePlayOn.store(on); }
    bool isSequencePlaying() const { return sequencePlayOn.load(); }
    /** The step sounding now, or -1. */
    int sequenceStepPlaying() const { return sequenceStep.load(); }
    /** Where playback is, in beats from the sequence's start, or -1 when it isn't running. */
    double sequencePositionBeats() const { return sequenceBeat.load(); }
    /** Plays one chord on the sequence's voice until stopAudition() (ignored while the sequence plays). */
    void auditionChord(int slot, int variation) { auditionRequest.store(slot * chordcore::kVariationsPerChord + variation); }
    void stopAudition() { auditionRequest.store(kStopAudition); }
    /** The sequence as quantised MIDI, at the host's tempo and time signature. */
    chordcore::Take sequenceAsTake() const;
    /** Increases whenever the sequence changes (also from loading a project), so the UI knows to refresh. */
    int sequenceVersion() const { return seqVersion.load(); }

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

    chordcore::Sequence sequenceModel;                         // message thread
    chordcore::TripleBuffer<chordcore::Sequence> sequences;    // message thread -> audio thread
    chordcore::SequencePlayer sequencePlayer;                  // audio thread
    std::array<chordcore::SequenceCue, chordcore::SequencePlayer::kMaxCuesPerBlock> sequenceCues{};
    std::atomic<bool> sequencePlayOn{false};
    std::atomic<int> sequenceStep{-1};
    std::atomic<double> sequenceBeat{-1.0};
    std::atomic<int> seqVersion{0};
    static constexpr int kNoAudition = -2, kStopAudition = -1;
    std::atomic<int> auditionRequest{kNoAudition};  // slot * 4 + variation, or one of the above
    // The host's tempo and time signature at the last block, for exporting the sequence.
    std::atomic<double> lastBpm{120.0};
    std::atomic<int> lastTimeSigNumerator{4}, lastTimeSigDenominator{4};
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
