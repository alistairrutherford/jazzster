// Offline smoke test for the plugin: plays a ii-V-I-vi through the real processor, checks the
// audio and MIDI output, and writes render.wav, render.mid and editor.png to the output folder.
//
// Usage: jazzster_render [output-folder]

#include "LibraryIO.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Presets.h"
#include "VoicingImport.h"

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
        {5.0, -1.0, CE::kFirstSlotNote + 1, 100}, // ii again, held for the editor snapshot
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
    check(proc.engine().currentSlot() == 1, "current slot is ii after the last hit");
    check(proc.engine().isSlotHeld(1), "held chord is reported as held");

    // Every note that started must have ended, except the chord still held at the end.
    const auto heldNotes = proc.engine().palette().chord(1, proc.engine().variation(1)).numNotes;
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

    // ---- M3: presets
    for (const auto& factory : presets::factory()) {
        Preset parsed;
        juce::String error;
        const bool ok = presets::fromJson(presets::toJson(factory), parsed, error);
        check(ok && parsed.layout == factory.layout && parsed.variations == factory.variations && parsed.key == factory.key &&
                  juce::approximatelyEqual(parsed.cascadeMs, factory.cascadeMs) && parsed.cascadeDirection == factory.cascadeDirection,
              "preset \"" + factory.name + "\" survives JSON " + error);
    }
    {
        const auto presetDir = outDir.getChildFile("presets");
        presetDir.deleteRecursively();
        Preset mine = presets::factory()[2];
        mine.name = "My Neo/Soul: take 2";  // characters that are not legal in file names
        mine.layout.slots[4].empty = true;
        juce::String error;
        check(presets::saveUser(mine, error, presetDir), "saves a user preset " + error);
        const auto loaded = presets::loadUser(presetDir);
        check(loaded.size() == 1 && loaded[0].name == mine.name && loaded[0].layout == mine.layout && !loaded[0].factory,
              "loads the user preset back");

        JazzsterProcessor other;
        other.setPlayConfigDetails(0, 2, kRate, kBlock);
        other.prepareToPlay(kRate, kBlock);
        other.applyPreset(presets::factory()[1]);  // Evans Ballad
        juce::AudioBuffer<float> scratch(2, kBlock);
        juce::MidiBuffer none;
        other.processBlock(scratch, none);
        check(other.engine().palette().layout() == presets::factory()[1].layout && other.currentKeyIndex() == 5 &&
                  other.presetName() == "Evans Ballad" && !other.isPresetModified(),
              "applying a preset sets the palette, key and name");
        auto edited = other.paletteLayout();
        edited.slots[0].octaveShift = 1;
        other.setPaletteLayout(edited);
        check(other.isPresetModified(), "editing the palette marks the preset as modified");
    }

    // ---- M3: voicing library files and recording import
    {
        chordcore::VoicingLibrary parsed;
        juce::String error;
        const bool ok = jazzio::libraryFromJson(jazzio::libraryToJson(chordcore::VoicingLibrary::builtIn()), parsed, error);
        bool same = ok;
        for (int q = 0; ok && q < chordcore::numQualities; ++q) {
            const auto quality = static_cast<chordcore::Quality>(q);
            const auto& a = chordcore::VoicingLibrary::builtIn().family(quality);
            const auto& b = parsed.family(quality);
            same &= a.size() == b.size();
            for (std::size_t i = 0; same && i < a.size(); ++i) {
                same &= a[i].numNotes == b[i].numNotes && juce::String(a[i].name.data()) == juce::String(b[i].name.data());
                for (int n = 0; same && n < a[i].numNotes; ++n)
                    same &= a[i].notes[static_cast<std::size_t>(n)].interval == b[i].notes[static_cast<std::size_t>(n)].interval &&
                            a[i].notes[static_cast<std::size_t>(n)].velocity == b[i].notes[static_cast<std::size_t>(n)].velocity &&
                            a[i].notes[static_cast<std::size_t>(n)].onsetMs == b[i].notes[static_cast<std::size_t>(n)].onsetMs;
            }
        }
        check(same, "voicing library survives JSON " + error);
        chordcore::VoicingLibrary rejected;
        check(!jazzio::libraryFromJson("{\"format\": \"something-else\"}", rejected, error), "rejects a file that is not a library");

        // A fake "recording": the built-in minor 7 voicings played in Eb, one after another, then imported.
        const auto& source = chordcore::VoicingLibrary::builtIn().family(chordcore::Quality::Min7);
        juce::MidiMessageSequence seq;
        juce::String sheet = "# test\n";
        double t = 0.5;
        for (const auto& v : source) {
            const auto placed = chordcore::placeVoicing(3, v);
            for (int n = 0; n < placed.numNotes; ++n) {
                const auto& note = placed.notes[static_cast<std::size_t>(n)];
                const double on = t + note.onsetMs / 1000.0;
                seq.addEvent(juce::MidiMessage::noteOn(1, note.pitch, static_cast<juce::uint8>(note.velocity)), on * 1920.0);
                seq.addEvent(juce::MidiMessage::noteOff(1, note.pitch), (t + 0.8) * 1920.0);
            }
            sheet << "m7 Eb " << v.name.data() << " | recorded " << v.style.data() << "\n";
            t += 1.2;
        }
        seq.updateMatchedPairs();
        juce::MidiFile midi;
        midi.setTicksPerQuarterNote(960);  // 120 bpm: 1920 ticks per second
        midi.addTrack(seq);
        {
            juce::FileOutputStream midiOut(outDir.getChildFile("fake_recording.mid"));
            midiOut.setPosition(0);
            midiOut.truncate();
            midi.writeTo(midiOut);
            outDir.getChildFile("fake_takes.txt").replaceWithText(sheet);
        }

        error.clear();
        std::vector<jazzimport::Take> takes;
        chordcore::VoicingLibrary imported = chordcore::VoicingLibrary::builtIn();
        juce::String report;
        const bool parsedSheet = jazzimport::parseTakeSheet(sheet, takes, error);
        const bool importedOk = parsedSheet && jazzimport::importRecording(midi, takes, imported, true, report, error);
        bool matches = importedOk && imported.family(chordcore::Quality::Min7).size() == source.size();
        for (std::size_t i = 0; matches && i < source.size(); ++i) {
            const auto& a = source[i];
            const auto& b = imported.family(chordcore::Quality::Min7)[i];
            matches &= a.numNotes == b.numNotes && juce::String(b.style.data()).startsWith("recorded");
            for (int n = 0; matches && n < a.numNotes; ++n) {
                const auto& x = a.notes[static_cast<std::size_t>(n)];
                const auto& y = b.notes[static_cast<std::size_t>(n)];
                matches &= x.interval == y.interval && x.velocity == y.velocity && std::abs(x.onsetMs - y.onsetMs) <= 1;
            }
        }
        check(matches, "imports a recording back into the same voicings " + error);
        check(imported.family(chordcore::Quality::Dom13).size() == 4, "import leaves other families alone");

        takes.pop_back();
        check(!jazzimport::importRecording(midi, takes, imported, true, report, error), "import refuses a take sheet that does not match");
    }

    // ---- M3: palette and library survive a save + reload
    {
        auto layout = proc.paletteLayout();
        layout.slots[3] = chordcore::makeSlot({5, -1}, chordcore::Quality::Maj7);  // IV -> bVI
        layout.slots[10].empty = true;
        layout.slots[0].octaveShift = 1;
        layout.slots[0].velocityPercent = 70;
        layout.slots[1].voicingIndex = {2, 1, 0, 3};
        proc.setPaletteLayout(layout);
        juce::String error;
        chordcore::VoicingLibrary custom = chordcore::VoicingLibrary::builtIn();
        custom.name = "Test library";
        const bool loaded = proc.loadVoicingLibrary(jazzio::libraryToJson(custom), error);
        check(loaded && proc.hasCustomVoicingLibrary(), "loads a voicing library into the plugin " + error);

        juce::MemoryBlock saved;
        proc.getStateInformation(saved);
        JazzsterProcessor restored;
        restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        check(restored.paletteLayout() == layout, "state keeps the edited palette");
        check(restored.hasCustomVoicingLibrary() && restored.voicingLibrary().name == "Test library",
              "state keeps the loaded voicing library");

        // Let the audio side adopt the edited palette before the editor snapshot.
        juce::AudioBuffer<float> scratch(2, kBlock);
        juce::MidiBuffer none;
        proc.processBlock(scratch, none);
        check(proc.engine().palette().layout() == layout, "the audio thread adopts the edited palette");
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
