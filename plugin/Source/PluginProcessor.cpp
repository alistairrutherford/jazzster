#include "PluginProcessor.h"

#include "LibraryIO.h"
#include "PluginEditor.h"

namespace {
constexpr int kNumVoices = 48;
}

JazzsterProcessor::JazzsterProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "JazzsterState", createLayout()) {
    keyParam = apvts.getRawParameterValue(ParamIDs::key);
    cascadeParam = apvts.getRawParameterValue(ParamIDs::cascade);
    cascadeDirectionParam = apvts.getRawParameterValue(ParamIDs::cascadeDirection);
    cascadeCurveParam = apvts.getRawParameterValue(ParamIDs::cascadeCurve);
    modWheelParam = apvts.getRawParameterValue(ParamIDs::modWheel);
    humanizeParam = apvts.getRawParameterValue(ParamIDs::humanize);
    touchParam = apvts.getRawParameterValue(ParamIDs::touch);
    roomParam = apvts.getRawParameterValue(ParamIDs::room);
    volumeParam = apvts.getRawParameterValue(ParamIDs::volume);

    for (int i = 0; i < kNumVoices; ++i) synth.addVoice(new PianoVoice());
    synth.addSound(new PianoSound());

    chordEngine.setKey(currentKeyIndex());
    publishPalette();
    startTimerHz(10);  // keeps the recorder's queue drained while the editor is closed
}

const chordcore::Take& JazzsterProcessor::collectTake() {
    recorder.drainInto(take);
    return take;
}

void JazzsterProcessor::clearTake() {
    recorder.stop();
    recorder.drainInto(take);
    take = chordcore::Take{};
}

chordcore::HostTiming JazzsterProcessor::hostTiming() {
    chordcore::HostTiming timing;
    auto* playHead = getPlayHead();
    if (playHead == nullptr) return timing;
    const auto position = playHead->getPosition();
    if (!position.hasValue()) return timing;

    if (const auto bpm = position->getBpm(); bpm.hasValue() && *bpm > 0.0) timing.bpm = *bpm;
    if (const auto sig = position->getTimeSignature(); sig.hasValue() && sig->numerator > 0 && sig->denominator > 0) {
        timing.timeSigNumerator = sig->numerator;
        timing.timeSigDenominator = sig->denominator;
    }
    const auto ppq = position->getPpqPosition();
    if (position->getIsPlaying() && ppq.hasValue()) {
        timing.playing = true;
        timing.ppqPosition = *ppq;
        const double beatsPerBar = timing.timeSigNumerator * 4.0 / timing.timeSigDenominator;
        timing.barStartPpq = position->getPpqPositionOfLastBarStart().orFallback(std::floor(*ppq / beatsPerBar) * beatsPerBar);
        if (timing.barStartPpq > timing.ppqPosition) timing.barStartPpq = std::floor(*ppq / beatsPerBar) * beatsPerBar;
    }
    return timing;
}

void JazzsterProcessor::setSequence(const chordcore::Sequence& newSequence) {
    if (newSequence == sequenceModel) return;
    sequenceModel = newSequence;
    sequences.back() = sequenceModel;
    sequences.publish();
    ++seqVersion;
}

chordcore::Take JazzsterProcessor::sequenceAsTake() const {
    const chordcore::Palette palette(layout, *library, currentKeyIndex());
    return chordcore::renderSequence(sequenceModel, palette, lastBpm.load(), lastTimeSigNumerator.load(),
                                     lastTimeSigDenominator.load());
}

void JazzsterProcessor::setParameterValue(const char* id, float value) {
    if (auto* param = apvts.getParameter(id)) param->setValueNotifyingHost(param->convertTo0to1(value));
}

void JazzsterProcessor::publishPalette() {
    chordEngine.setPalette(chordcore::Palette(layout, *library, currentKeyIndex()));
    ++version;
}

void JazzsterProcessor::setPaletteLayout(const chordcore::PaletteLayout& newLayout) {
    if (newLayout == layout) return;
    layout = newLayout;
    presetModified = true;
    publishPalette();
}

bool JazzsterProcessor::loadVoicingLibrary(const juce::String& json, juce::String& error) {
    auto lib = std::make_unique<chordcore::VoicingLibrary>();
    if (!jazzio::libraryFromJson(json, *lib, error)) return false;
    library = lib.get();
    loadedLibraries.push_back(std::move(lib));
    customLibraryJson = json;
    publishPalette();
    return true;
}

void JazzsterProcessor::useBuiltInVoicings() {
    library = &chordcore::VoicingLibrary::builtIn();
    customLibraryJson.clear();
    publishPalette();
}

Preset JazzsterProcessor::currentSettingsAsPreset(const juce::String& name) const {
    Preset p;
    p.name = name;
    p.layout = layout;
    for (int s = 0; s < chordcore::kNumSlots; ++s) p.variations[static_cast<std::size_t>(s)] = chordEngine.variation(s);
    p.key = currentKeyIndex();
    p.cascadeMs = cascadeParam->load();
    p.cascadeCurve = cascadeCurveParam->load();
    p.cascadeDirection = juce::roundToInt(cascadeDirectionParam->load());
    p.humanize = humanizeParam->load();
    p.touch = touchParam->load();
    return p;
}

void JazzsterProcessor::applyPreset(const Preset& preset) {
    layout = preset.layout;
    for (int s = 0; s < chordcore::kNumSlots; ++s) chordEngine.setVariation(s, preset.variations[static_cast<std::size_t>(s)]);
    setParameterValue(ParamIDs::key, static_cast<float>(preset.key));
    setParameterValue(ParamIDs::cascade, preset.cascadeMs);
    setParameterValue(ParamIDs::cascadeCurve, preset.cascadeCurve);
    setParameterValue(ParamIDs::cascadeDirection, static_cast<float>(preset.cascadeDirection));
    setParameterValue(ParamIDs::humanize, preset.humanize);
    setParameterValue(ParamIDs::touch, preset.touch);
    currentPresetName = preset.name;
    presetModified = false;
    publishPalette();
}

void JazzsterProcessor::markPresetSaved(const juce::String& name) {
    currentPresetName = name;
    presetModified = false;
    ++version;
}

juce::AudioProcessorValueTreeState::ParameterLayout JazzsterProcessor::createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray keys;
    for (int k = 0; k < chordcore::Key::numKeys; ++k) keys.add(chordcore::Key::nameForIndex(k));
    layout.add(std::make_unique<AudioParameterChoice>(ParameterID{ParamIDs::key, 1}, "Key", keys, 0));

    NormalisableRange<float> cascadeRange(0.0f, 600.0f, 1.0f);
    cascadeRange.setSkewForCentre(120.0f);
    layout.add(std::make_unique<AudioParameterFloat>(
        ParameterID{ParamIDs::cascade, 1}, "Cascade", cascadeRange, 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction(  // units are in the text: no label
            [](float v, int) { return v < 0.5f ? String("Block") : String(roundToInt(v)) + " ms"; })));

    layout.add(std::make_unique<AudioParameterChoice>(ParameterID{ParamIDs::cascadeDirection, 1}, "Cascade Direction",
                                                      StringArray{"Up", "Down", "Alternate"}, 0));
    layout.add(std::make_unique<AudioParameterFloat>(
        ParameterID{ParamIDs::cascadeCurve, 1}, "Cascade Curve", NormalisableRange<float>(-1.0f, 1.0f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
            if (std::abs(v) < 0.005f) return String("Even");
            return String(roundToInt(std::abs(v) * 100.0f)) + (v < 0 ? "% faster" : "% slower");
        })));
    layout.add(std::make_unique<AudioParameterBool>(ParameterID{ParamIDs::modWheel, 1}, "Mod Wheel Picks Variation", true));

    auto percent = AudioParameterFloatAttributes().withStringFromValueFunction(
        [](float v, int) { return String(roundToInt(v * 100.0f)) + "%"; });
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID{ParamIDs::humanize, 1}, "Humanize",
                                                     NormalisableRange<float>(0.0f, 1.0f), 1.0f, percent));
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID{ParamIDs::touch, 1}, "Touch",
                                                     NormalisableRange<float>(0.0f, 1.0f), 0.8f, percent));
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID{ParamIDs::room, 1}, "Room",
                                                     NormalisableRange<float>(0.0f, 1.0f), 0.25f, percent));
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID{ParamIDs::volume, 1}, "Volume",
                                                     NormalisableRange<float>(-24.0f, 6.0f, 0.1f), 0.0f,
                                                     AudioParameterFloatAttributes().withStringFromValueFunction(
                                                         [](float v, int) { return String(v, 1) + " dB"; })));
    return layout;
}

int JazzsterProcessor::currentKeyIndex() const { return juce::roundToInt(keyParam->load()); }

bool JazzsterProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void JazzsterProcessor::prepareToPlay(double sampleRate, int) {
    chordEngine.prepare(sampleRate);
    chordEngine.setKey(currentKeyIndex());
    synth.setCurrentPlaybackSampleRate(sampleRate);
    synth.allNotesOff(0, false);
    reverb.setSampleRate(sampleRate);
    reverb.reset();
    gain.reset(sampleRate, 0.05);
    gain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(volumeParam->load()));
    outMidi.ensureSize(8192);
    sequencePlayer.prepare(sampleRate);
    wasBypassed = false;
    inputKeyboard.reset();
    outputKeyboard.reset();
}

void JazzsterProcessor::updateEngineParams() {
    chordEngine.setKey(currentKeyIndex());
    chordcore::EngineParams ep;
    ep.cascadeMs = cascadeParam->load();
    ep.humanize = humanizeParam->load();
    ep.velocitySensitivity = touchParam->load();
    ep.cascadeDirection = static_cast<chordcore::CascadeDirection>(juce::jlimit(0, 2, juce::roundToInt(cascadeDirectionParam->load())));
    ep.cascadeCurve = cascadeCurveParam->load();
    ep.modWheelSelectsVariation = modWheelParam->load() > 0.5f;
    chordEngine.setParams(ep);

    juce::Reverb::Parameters rp;
    const float room = roomParam->load();
    rp.roomSize = 0.55f + 0.3f * room;
    rp.damping = 0.5f;
    rp.wetLevel = 0.35f * room;
    rp.dryLevel = 1.0f - 0.25f * room;
    rp.width = 0.9f;
    reverb.setParameters(rp);

    gain.setTargetValue(juce::Decibels::decibelsToGain(volumeParam->load()));
}

void JazzsterProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    buffer.clear();
    recorder.beginBlock(hostTiming(), getSampleRate());
    if (!wasBypassed) {
        // Keys released while bypassed never reach the engine, so end everything now rather than
        // leave chords hanging when the bypass is lifted.
        wasBypassed = true;
        engineOutput.clear();
        chordEngine.reset(&engineOutput);
        for (const auto& e : engineOutput) {
            midi.addEvent(juce::MidiMessage::noteOff((e.status & 0x0F) + 1, e.data1), 0);
            recorder.record(0, e.status, e.data1, 0);
        }
        synth.allNotesOff(0, false);
        outputKeyboard.reset();
        reverb.reset();
        sequencePlayer.reset();  // when the bypass is lifted, the current step starts again
        sequenceStep.store(-1);
        sequenceBeat.store(-1.0);
    }
    recorder.endBlock(buffer.getNumSamples());
}

void JazzsterProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    wasBypassed = false;
    const int numSamples = buffer.getNumSamples();
    buffer.clear();

    const auto timing = hostTiming();
    recorder.beginBlock(timing, getSampleRate());
    lastBpm.store(timing.bpm);
    lastTimeSigNumerator.store(timing.timeSigNumerator);
    lastTimeSigDenominator.store(timing.timeSigDenominator);

    // Mix in notes clicked on the UI, and track what is being played in.
    inputKeyboard.processNextMidiBuffer(midi, 0, numSamples, true);
    updateEngineParams();

    // Short channel messages go through the chord engine; anything else (e.g. SysEx) passes straight out.
    outMidi.clear();
    int numInput = 0;
    for (const auto meta : midi) {
        const auto* data = meta.data;
        if (meta.numBytes >= 1 && meta.numBytes <= 3 && data[0] >= 0x80 && data[0] < 0xF0 &&
            numInput < static_cast<int>(engineInput.size())) {
            engineInput[static_cast<std::size_t>(numInput++)] = chordcore::MidiEvent{
                meta.samplePosition, data[0], static_cast<std::uint8_t>(meta.numBytes > 1 ? data[1] : 0),
                static_cast<std::uint8_t>(meta.numBytes > 2 ? data[2] : 0)};
        } else {
            outMidi.addEvent(data, meta.numBytes, meta.samplePosition);
        }
    }

    // The chord sequence: which steps start in this block.
    sequences.consume();
    int numCues = sequencePlayer.process(sequences.front(), sequencePlayOn.load(), timing, numSamples, sequenceCues);
    // A step clicked in the lane plays on the same voice, when the sequence isn't playing.
    if (const int request = auditionRequest.exchange(kNoAudition); request != kNoAudition && !sequencePlayer.isRunning() &&
                                                                    numCues < static_cast<int>(sequenceCues.size())) {
        std::move_backward(sequenceCues.begin(), sequenceCues.begin() + numCues, sequenceCues.begin() + numCues + 1);
        sequenceCues[0] = request < 0 ? chordcore::SequenceCue{0, -1, 0}
                                      : chordcore::SequenceCue{0, request / chordcore::kVariationsPerChord,
                                                               request % chordcore::kVariationsPerChord};
        ++numCues;
    }
    sequenceStep.store(sequencePlayer.currentStep());
    sequenceBeat.store(sequencePlayer.positionBeats());

    engineOutput.clear();
    chordEngine.process(engineInput.data(), numInput, sequenceCues.data(), numCues, numSamples, engineOutput);

    for (const auto& e : engineOutput) {
        const juce::uint8 bytes[3] = {e.status, e.data1, e.data2};
        const int length = juce::jlimit(1, 3, juce::MidiMessage::getMessageLengthFromFirstByte(e.status));
        outMidi.addEvent(bytes, length, e.samplePos);
    }
    midi.swapWith(outMidi);

    // Record what the plugin sends out: generated chords, pass-through notes and controllers.
    for (const auto meta : midi)
        if (meta.numBytes >= 1 && meta.numBytes <= 3)
            recorder.record(meta.samplePosition, meta.data[0], meta.numBytes > 1 ? meta.data[1] : 0,
                            meta.numBytes > 2 ? meta.data[2] : 0);
    recorder.endBlock(numSamples);

    outputKeyboard.processNextMidiBuffer(midi, 0, numSamples, false);
    synth.renderNextBlock(buffer, midi, 0, numSamples);

    if (buffer.getNumChannels() >= 2)
        reverb.processStereo(buffer.getWritePointer(0), buffer.getWritePointer(1), numSamples);
    else
        reverb.processMono(buffer.getWritePointer(0), numSamples);

    gain.applyGain(buffer, numSamples);

    // Gentle safety clip so dense chords never hard-clip.
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch) {
        auto* d = buffer.getWritePointer(ch);
        for (int i = 0; i < numSamples; ++i) d[i] = std::tanh(d[i]);
    }
    // `midi` now holds the generated chords, which the host receives as MIDI out.
}

void JazzsterProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts.copyState();
    juce::StringArray variations;
    for (int s = 0; s < chordcore::kNumSlots; ++s) variations.add(juce::String(chordEngine.variation(s)));
    state.setProperty("variations", variations.joinIntoString(","), nullptr);
    state.setProperty("uiScale", uiScale, nullptr);
    // Bump when the format changes in a way older versions can't read; loading is best-effort either way.
    state.setProperty("stateVersion", kStateVersion, nullptr);

    juce::StringArray slotNotes;
    for (int s = 0; s < chordcore::kNumSlots; ++s) slotNotes.add(juce::String(chordEngine.slotNote(s)));
    state.setProperty("slotNotes", slotNotes.joinIntoString(","), nullptr);
    state.setProperty("variationBaseNote", chordEngine.variationBaseNote(), nullptr);

    state.setProperty("palette", juce::JSON::toString(jazzio::layoutToVar(layout), true), nullptr);
    state.setProperty("presetName", currentPresetName, nullptr);
    state.setProperty("presetModified", presetModified, nullptr);
    if (customLibraryJson.isNotEmpty()) state.setProperty("voicingLibrary", customLibraryJson, nullptr);

    // The chord sequence: "slot:variation:beats" per step (slot -1 = rest).
    juce::StringArray steps;
    for (int i = 0; i < sequenceModel.size(); ++i) {
        const auto& s = sequenceModel.step(i);
        steps.add(juce::String(s.slot) + ":" + juce::String(s.variation) + ":" + juce::String(s.beats));
    }
    if (!steps.isEmpty()) state.setProperty("sequence", steps.joinIntoString(","), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void JazzsterProcessor::setStateInformation(const void* data, int sizeInBytes) {
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName(apvts.state.getType())) return;

    auto state = juce::ValueTree::fromXml(*xml);
    // Version 1 is the only format so far. Anything unknown (e.g. from a newer version) is ignored.
    state.removeProperty("stateVersion", nullptr);
    const auto variations = juce::StringArray::fromTokens(state.getProperty("variations").toString(), ",", "");
    for (int s = 0; s < juce::jmin(variations.size(), chordcore::kNumSlots); ++s)
        chordEngine.setVariation(s, variations[s].getIntValue());
    state.removeProperty("variations", nullptr);

    // Key map: only restore a complete one, so older or damaged state falls back to the default layout.
    const auto slotNotes = juce::StringArray::fromTokens(state.getProperty("slotNotes").toString(), ",", "");
    if (slotNotes.size() == chordcore::kNumSlots) {
        chordEngine.setLayout(chordcore::ChordEngine::kFirstSlotNote);
        for (int s = 0; s < chordcore::kNumSlots; ++s) chordEngine.setSlotNote(s, slotNotes[s].getIntValue());
    }
    if (state.hasProperty("variationBaseNote"))
        chordEngine.setVariationBaseNote(static_cast<int>(state.getProperty("variationBaseNote")));
    state.removeProperty("slotNotes", nullptr);
    state.removeProperty("variationBaseNote", nullptr);

    // Palette, voicing library and preset name. Projects saved before M3 have none and keep the defaults.
    layout = chordcore::PaletteLayout::standard();
    if (state.hasProperty("palette")) jazzio::layoutFromVar(juce::JSON::parse(state.getProperty("palette").toString()), layout);
    juce::String libraryError;
    if (state.hasProperty("voicingLibrary")) {
        if (!loadVoicingLibrary(state.getProperty("voicingLibrary").toString(), libraryError)) useBuiltInVoicings();
    } else {
        library = &chordcore::VoicingLibrary::builtIn();
        customLibraryJson.clear();
    }
    currentPresetName = state.getProperty("presetName", "Standard").toString();
    setEditorScale(static_cast<float>(state.getProperty("uiScale", 1.0f)));
    presetModified = static_cast<bool>(state.getProperty("presetModified", false));
    chordcore::Sequence loaded;
    for (const auto& token : juce::StringArray::fromTokens(state.getProperty("sequence").toString(), ",", "")) {
        const auto parts = juce::StringArray::fromTokens(token, ":", "");
        if (parts.size() == 3)
            loaded.append({parts[0].getIntValue(), parts[1].getIntValue(), parts[2].getIntValue()});  // sanitised
    }
    setSequence(loaded);

    for (const char* prop : {"palette", "voicingLibrary", "presetName", "presetModified", "uiScale", "sequence"})
        state.removeProperty(prop, nullptr);

    apvts.replaceState(state);
    publishPalette();
}

juce::AudioProcessorEditor* JazzsterProcessor::createEditor() { return new JazzsterEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new JazzsterProcessor(); }
