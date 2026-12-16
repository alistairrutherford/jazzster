// Offline smoke test for the plugin: plays a ii-V-I-vi through the real processor, checks the
// audio and MIDI output, and writes render.wav, render.mid and editor.png to the output folder.
//
// Usage: jazzster_render [output-folder]

#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <iostream>
#include <set>

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;

struct Hit {
    double start, end;  // seconds; end < 0 means "still held"
    int note, velocity;
};

void setParam(JazzsterProcessor& p, const char* id, float value) {
    auto* param = p.parameters().getParameter(id);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

}  // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;

    const juce::File outDir = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1])
                                       : juce::File::getCurrentWorkingDirectory();
    outDir.createDirectory();

    JazzsterProcessor proc;
    proc.setPlayConfigDetails(0, 2, kRate, kBlock);
    setParam(proc, ParamIDs::cascade, 60.0f);
    proc.prepareToPlay(kRate, kBlock);

    using CE = chordcore::ChordEngine;
    const std::vector<Hit> hits{
        {0.0, 1.1, CE::kFirstSlotNote + 1, 90},   // ii
        {1.2, 2.3, CE::kFirstSlotNote + 4, 100},  // V
        {2.4, 3.5, CE::kFirstSlotNote + 0, 80},   // I
        {3.6, 4.7, CE::kFirstSlotNote + 5, 70},   // vi
        {3.6, 4.7, 76, 90},                       // melody note, passes straight through
        {5.0, -1.0, CE::kFirstSlotNote + 0, 100}, // I again, held for the editor snapshot
    };
    const double totalSeconds = 7.5;
    const int totalSamples = static_cast<int>(totalSeconds * kRate);

    juce::AudioBuffer<float> rendered(2, totalSamples);
    juce::MidiMessageSequence midiOut;
    juce::AudioBuffer<float> block(2, kBlock);
    juce::MidiBuffer midi;

    for (int start = 0; start < totalSamples; start += kBlock) {
        const int n = std::min(kBlock, totalSamples - start);
        midi.clear();
        for (const auto& h : hits) {
            const int on = static_cast<int>(h.start * kRate);
            const int off = h.end >= 0 ? static_cast<int>(h.end * kRate) : -1;
            if (on >= start && on < start + n)
                midi.addEvent(juce::MidiMessage::noteOn(1, h.note, static_cast<juce::uint8>(h.velocity)), on - start);
            if (off >= start && off < start + n) midi.addEvent(juce::MidiMessage::noteOff(1, h.note), off - start);
        }

        block.setSize(2, n, false, false, true);
        proc.processBlock(block, midi);

        for (int ch = 0; ch < 2; ++ch) rendered.copyFrom(ch, start, block, ch, 0, n);
        for (const auto meta : midi) {
            auto m = meta.getMessage();
            m.setTimeStamp((start + meta.samplePosition) / kRate);
            midiOut.addEvent(m);
        }
    }
    midiOut.updateMatchedPairs();

    // ---- Checks
    int failures = 0;
    auto check = [&](bool ok, const juce::String& what) {
        std::cout << (ok ? "  ok    " : "  FAIL  ") << what << "\n";
        if (!ok) ++failures;
    };

    bool finite = true;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < totalSamples; ++i) finite &= std::isfinite(rendered.getSample(ch, i));
    const float peak = rendered.getMagnitude(0, totalSamples);
    const float rms = rendered.getRMSLevel(0, 0, totalSamples);
    std::cout << "audio: peak " << peak << ", rms " << rms << "\n";
    check(finite, "audio has no NaN/inf");
    check(peak > 0.05f && peak < 1.0f, "audio is audible and does not clip");

    int noteOns = 0;
    for (int i = 0; i < midiOut.getNumEvents(); ++i)
        if (midiOut.getEventPointer(i)->message.isNoteOn()) ++noteOns;
    std::cout << "midi out: " << midiOut.getNumEvents() << " events, " << noteOns << " note-ons\n";

    // Each chord's note-ons, grouped by when the trigger was pressed.
    for (std::size_t h = 0; h < hits.size(); ++h) {
        const auto& hit = hits[h];
        std::set<int> pitches;
        for (int i = 0; i < midiOut.getNumEvents(); ++i) {
            const auto& m = midiOut.getEventPointer(i)->message;
            if (m.isNoteOn() && m.getTimeStamp() >= hit.start && m.getTimeStamp() < hit.start + 0.15) pitches.insert(m.getNoteNumber());
        }
        juce::String names;
        for (int p : pitches) names << juce::MidiMessage::getMidiNoteName(p, true, true, 4) << " ";
        std::cout << "  t=" << hit.start << "s trigger " << hit.note << " -> " << names << "\n";
    }

    check(noteOns > 20, "chords produced MIDI note-ons");
    check(proc.engine().currentSlot() == 0, "current slot is I after the last hit");
    check(proc.engine().isSlotHeld(0), "held chord is reported as held");

    // Every note that started must have ended, except the chord still held at the end.
    const auto heldNotes = proc.engine().palette().chord(0, proc.engine().variation(0)).numNotes;
    int unmatched = 0;
    for (int i = 0; i < midiOut.getNumEvents(); ++i) {
        const auto* e = midiOut.getEventPointer(i);
        if (e->message.isNoteOn() && e->noteOffObject == nullptr) ++unmatched;
    }
    check(unmatched == heldNotes, "no stuck notes (only the held chord is still on)");

    // State round trip: key map, variations and cascade settings must survive save + reload.
    {
        proc.engine().setVariation(7, 2);
        proc.engine().setSlotNote(4, 90);
        setParam(proc, ParamIDs::cascadeDirection, 2.0f);
        setParam(proc, ParamIDs::cascadeCurve, 0.5f);
        juce::MemoryBlock saved;
        proc.getStateInformation(saved);

        JazzsterProcessor restored;
        restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        auto value = [&](const char* id) {
            auto* param = restored.parameters().getParameter(id);
            return param->convertFrom0to1(param->getValue());
        };
        check(restored.engine().variation(7) == 2, "state keeps chosen variations");
        check(restored.engine().slotNote(4) == 90 && restored.engine().slotNote(0) == CE::kFirstSlotNote,
              "state keeps the key map");
        check(juce::approximatelyEqual(value(ParamIDs::cascadeDirection), 2.0f) &&
                  std::abs(value(ParamIDs::cascadeCurve) - 0.5f) < 0.01f,
              "state keeps cascade direction and curve");
    }

    // ---- Files
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(outDir.getChildFile("render.wav"));
        static_cast<juce::FileOutputStream&>(*stream).setPosition(0);
        static_cast<juce::FileOutputStream&>(*stream).truncate();
        auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}
                                                      .withSampleRate(kRate)
                                                      .withNumChannels(2)
                                                      .withBitsPerSample(24));
        check(writer != nullptr && writer->writeFromAudioSampleBuffer(rendered, 0, totalSamples), "wrote render.wav");
    }
    {
        juce::MidiFile file;
        file.setTicksPerQuarterNote(960);
        juce::MidiMessageSequence ticks;
        for (int i = 0; i < midiOut.getNumEvents(); ++i) {
            auto m = midiOut.getEventPointer(i)->message;
            m.setTimeStamp(m.getTimeStamp() * 1920.0);  // 120 bpm: 1 s = 2 beats
            ticks.addEvent(m);
        }
        file.addTrack(ticks);
        juce::FileOutputStream out(outDir.getChildFile("render.mid"));
        out.setPosition(0);
        out.truncate();
        check(file.writeTo(out), "wrote render.mid");
    }
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
        const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
        juce::PNGImageFormat png;
        juce::FileOutputStream out(outDir.getChildFile("editor.png"));
        out.setPosition(0);
        out.truncate();
        check(png.writeImageToStream(image, out), "wrote editor.png");
    }

    std::cout << (failures == 0 ? "ALL CHECKS PASSED" : "SOME CHECKS FAILED") << "\n";
    return failures == 0 ? 0 : 1;
}
