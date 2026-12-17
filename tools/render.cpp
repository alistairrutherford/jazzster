// Offline smoke test for the plugin: plays a ii-V-I-vi through the real processor, checks the
// audio and MIDI output, records it as a take, and writes render.wav, render.mid, take.mid,
// editor.png and editor-large.png to the output folder.
//
// Usage: jazzster_render [output-folder]

#include "CheckReport.h"
#include "LibraryIO.h"
#include "MidiExport.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Presets.h"
#include "VoicingImport.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <set>

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;

struct Hit {
    double start, end;  // seconds; end < 0 means "still held"
    int note, velocity;
};

/** A host transport playing at a fixed tempo, starting `startPpq` beats into the song. */
struct FakeHost : juce::AudioPlayHead {
    double bpm = 100.0;
    double startPpq = 6.0;  // half way through bar 2 of 4/4
    juce::int64 sample = 0;

    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        const double ppq = startPpq + static_cast<double>(sample) / kRate * bpm / 60.0;
        info.setBpm(bpm);
        info.setIsPlaying(true);
        info.setTimeInSamples(sample);
        info.setPpqPosition(ppq);
        info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
        info.setPpqPositionOfLastBarStart(std::floor(ppq / 4.0) * 4.0);
        return info;
    }
};

void setParam(JazzsterProcessor& p, const char* id, float value) {
    auto* param = p.parameters().getParameter(id);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

}  // namespace

// The processor holds large fixed buffers so the audio thread never allocates. Hosts create it on the heap;
// do the same here, or six of them as locals overflow the 1 MB main-thread stack Windows gives a program.
std::unique_ptr<JazzsterProcessor> makeProcessor() { return std::make_unique<JazzsterProcessor>(); }

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;

    const juce::File outDir = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1])
                                       : juce::File::getCurrentWorkingDirectory();
    outDir.createDirectory();

    auto procOwner = makeProcessor();

    auto& proc = *procOwner;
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

    // Record the whole performance, as if the host were playing.
    FakeHost host;
    proc.setPlayHead(&host);
    proc.startRecording();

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
        host.sample += n;

        for (int ch = 0; ch < 2; ++ch) rendered.copyFrom(ch, start, block, ch, 0, n);
        for (const auto meta : midi) {
            auto m = meta.getMessage();
            m.setTimeStamp((start + meta.samplePosition) / kRate);
            midiOut.addEvent(m);
        }
    }
    midiOut.updateMatchedPairs();

    // Stop recording; the stop takes effect on the next block.
    proc.stopRecording();
    {
        juce::AudioBuffer<float> scratch(2, kBlock);
        juce::MidiBuffer none;
        proc.processBlock(scratch, none);
        host.sample += kBlock;
    }
    proc.setPlayHead(nullptr);

    // ---- Checks
    int failures = 0;
    auto check = [&](bool ok, const juce::String& what) {
        std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;  // flushed: survives a crash
        if (!ok) {
            ++failures;
            checkreport::annotate("error", "jazzster_render", what);
        }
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

        auto restoredOwner = makeProcessor();

        auto& restored = *restoredOwner;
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

    // ---- M4: recording and MIDI export
    {
        const auto& take = proc.collectTake();
        check(!proc.isRecording() && !take.recording, "recording stopped");
        check(take.hostSynced && juce::approximatelyEqual(take.bpm, 100.0), "take follows the host tempo");
        check(take.numNotes() == noteOns, "take has every note sent out (" + juce::String(take.numNotes()) + ")");
        const auto done = take.finalised();
        double firstOn = -1.0;
        for (const auto& e : done.events)
            if (e.isNoteOn()) {
                firstOn = e.beat;
                break;
            }
        // The host was 2 beats into bar 2 when recording started, so the first chord lands on beat 2 of the clip.
        check(firstOn >= 2.0 && firstOn < 2.1, "take keeps its place in the bar (first note at beat " + juce::String(firstOn, 3) + ")");
        // 7.5 s + one block at 100 bpm = 12.6 beats after beat 2 -> 14.6 beats -> 4 bars.
        check(juce::approximatelyEqual(done.lengthBeats(), 16.0), "take is rounded to whole bars (" + midiexport::describe(done) + ")");

        juce::String error;
        const auto takeFile = outDir.getChildFile("take.mid");
        check(midiexport::write(take, takeFile, error), "wrote take.mid " + error);
        juce::MidiFile parsed;
        juce::FileInputStream in(takeFile);
        const bool read = in.openedOk() && parsed.readFrom(in);
        int ons = 0, offs = 0, tempoMicros = 0;
        double lastTick = 0.0;
        if (read && parsed.getNumTracks() == 1) {
            const auto* track = parsed.getTrack(0);
            for (const auto* holder : *track) {
                const auto& m = holder->message;
                ons += m.isNoteOn();
                offs += m.isNoteOff();
                if (m.isTempoMetaEvent()) tempoMicros = juce::roundToInt(m.getTempoSecondsPerQuarterNote() * 1e6);
                lastTick = std::max(lastTick, m.getTimeStamp());
            }
        }
        check(read && parsed.getTimeFormat() == midiexport::kTicksPerQuarterNote, "take.mid reads back, 960 ticks per beat");
        check(ons == noteOns && offs == noteOns, "every note in take.mid has a note-off (" + juce::String(ons) + " on, " + juce::String(offs) + " off)");
        check(tempoMicros == 600000, "take.mid is at 100 bpm");
        check(juce::approximatelyEqual(lastTick, 16.0 * midiexport::kTicksPerQuarterNote), "take.mid lasts 4 bars");

        const auto dragFile = midiexport::writeForDrag(take, error);
        check(dragFile.existsAsFile() && dragFile.getSize() == takeFile.getSize(), "writes a temp file for dragging " + error);
        dragFile.deleteFile();

        // Free-running take (no host transport): starts at its first note.
        auto soloOwner = makeProcessor();
        auto& solo = *soloOwner;
        solo.setPlayConfigDetails(0, 2, kRate, kBlock);
        solo.prepareToPlay(kRate, kBlock);
        solo.startRecording();
        juce::AudioBuffer<float> scratch(2, kBlock);
        for (int b = 0; b < 40; ++b) {
            juce::MidiBuffer in2;
            if (b == 20) in2.addEvent(juce::MidiMessage::noteOn(1, CE::kFirstSlotNote, static_cast<juce::uint8>(100)), 0);
            if (b == 30) in2.addEvent(juce::MidiMessage::noteOff(1, CE::kFirstSlotNote), 0);
            solo.processBlock(scratch, in2);
        }
        solo.stopRecording();
        juce::MidiBuffer none;
        solo.processBlock(scratch, none);
        const auto soloTake = solo.collectTake().finalised();
        check(!soloTake.hostSynced && soloTake.hasNotes() && soloTake.events.front().beat < 0.01 &&
                  juce::approximatelyEqual(soloTake.lengthBeats(), 4.0),
              "free-running take starts at its first note (" + midiexport::describe(soloTake) + ")");
        solo.clearTake();
        check(!solo.collectTake().hasNotes(), "clearing the take empties it");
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

        auto otherOwner = makeProcessor();

        auto& other = *otherOwner;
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
        auto restoredOwner = makeProcessor();
        auto& restored = *restoredOwner;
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

    // ---- M6: chord sequence
    chordcore::Sequence sequence;
    sequence.append(chordcore::SequenceStep::chord(1, 0, 4));  // ii
    sequence.append(chordcore::SequenceStep::chord(4, 2, 4));  // V, variation 3
    sequence.append(chordcore::SequenceStep::chord(5, 1, 8));  // vi, variation 2, two bars
    sequence.append(chordcore::SequenceStep::rest(4));
    {
        auto seqOwner = makeProcessor();  // no host: plays at 120 bpm
        auto& seq = *seqOwner;
        seq.setPlayConfigDetails(0, 2, kRate, kBlock);
        setParam(seq, ParamIDs::humanize, 0.0f);  // exact timing, so chord changes can be checked to the sample
        seq.prepareToPlay(kRate, kBlock);
        seq.setSequence(sequence);
        const auto& palette = seq.engine().palette();

        // Saved with the project.
        juce::MemoryBlock saved;
        seq.getStateInformation(saved);
        auto restoredOwner = makeProcessor();
        restoredOwner->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        check(restoredOwner->sequence() == sequence, "state keeps the chord sequence");

        // Export: quantised block chords, 5 bars at the host tempo.
        const auto take = seq.sequenceAsTake().finalised();
        const int expectedNotes = palette.chord(1, 0).numNotes + palette.chord(4, 2).numNotes + palette.chord(5, 1).numNotes;
        check(juce::approximatelyEqual(take.lengthBeats(), 20.0) && take.numNotes() == expectedNotes,
              "the sequence exports as " + midiexport::describe(take));
        juce::String error;
        const auto seqFile = outDir.getChildFile("sequence.mid");
        check(midiexport::write(take, seqFile, error), "wrote sequence.mid " + error);

        // Playback: the Play switch loops it from the first step (no host transport here).
        seq.setSequencePlaying(true);
        constexpr int kBeat = 24000;  // samples per beat at 120 bpm
        std::vector<std::pair<juce::int64, int>> ons;  // (sample, pitch)
        int open = 0;
        float peak = 0.0f;
        juce::int64 time = 0;
        bool positionOk = true;
        auto runBlocks = [&](juce::int64 until) {
            for (; time < until; time += kBlock) {
                juce::AudioBuffer<float> buffer(2, kBlock);
                juce::MidiBuffer midi;
                seq.processBlock(buffer, midi);
                peak = juce::jmax(peak, buffer.getMagnitude(0, kBlock));
                for (const auto meta : midi) {
                    const auto m = meta.getMessage();
                    if (m.isNoteOn()) {
                        ons.push_back({time + meta.samplePosition, m.getNoteNumber()});
                        ++open;
                    } else if (m.isNoteOff()) {
                        --open;
                    }
                }
                const double pos = seq.sequencePositionBeats();
                if (seq.isSequencePlaying() && (pos < 0.0 || pos >= 20.0)) positionOk = false;
            }
        };
        runBlocks(22 * kBeat);  // once through, and into the second time round
        auto onsetsAt = [&](juce::int64 sample) {
            std::vector<int> pitches;
            for (const auto& [t, pitch] : ons)
                if (t == sample) pitches.push_back(pitch);
            std::sort(pitches.begin(), pitches.end());
            return pitches;
        };
        auto pitches = [&](int slot, int variation) {
            std::vector<int> p;
            const auto& chord = palette.chord(slot, variation);
            for (int i = 0; i < chord.numNotes; ++i) p.push_back(chord.notes[static_cast<std::size_t>(i)].pitch);
            std::sort(p.begin(), p.end());
            return p;
        };
        check(onsetsAt(0) == pitches(1, 0) && onsetsAt(4 * kBeat) == pitches(4, 2) && onsetsAt(8 * kBeat) == pitches(5, 1),
              "the sequence plays each chord on its beat, to the sample");
        check(onsetsAt(20 * kBeat) == pitches(1, 0), "the sequence loops");
        const auto between = std::count_if(ons.begin(), ons.end(), [&](const auto& on) {
            return on.first != 0 && on.first != 4 * kBeat && on.first != 8 * kBeat && on.first != 20 * kBeat;
        });
        check(between == 0, "the rest is silent and nothing else plays (" + juce::String(between) + " stray notes)");
        check(peak > 0.05f && peak < 1.0f, "the sequence is heard through the piano");
        check(positionOk, "the playback position stays inside the sequence");

        seq.setSequencePlaying(false);
        runBlocks(time + 4 * kBlock);
        check(open == 0 && seq.sequencePositionBeats() < 0.0, "stopping the sequence ends its chord");

        // A step clicked in the lane plays until the mouse is released.
        ons.clear();
        seq.auditionChord(4, 2);
        runBlocks(time + 2 * kBlock);
        const bool heard = !ons.empty() && open > 0;
        seq.stopAudition();
        runBlocks(time + 2 * kBlock);
        check(heard && open == 0, "a clicked step is heard, then ends");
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
    auto snapshot = [&](juce::AudioProcessorEditor& editor, const juce::String& name, float scale = 1.0f) {
        const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, scale);
        juce::PNGImageFormat png;
        juce::FileOutputStream out(outDir.getChildFile(name));
        out.setPosition(0);
        out.truncate();
        check(png.writeImageToStream(image, out), "wrote " + name + " (" + juce::String(image.getWidth()) + "x" +
                                                      juce::String(image.getHeight()) + ")");
    };
    {
        // Show the sequence playing in the snapshot.
        proc.setSequence(sequence);
        proc.setSequencePlaying(true);
        for (int b = 0; b < 200; ++b) {
            juce::AudioBuffer<float> scratch(2, kBlock);
            juce::MidiBuffer none;
            proc.processBlock(scratch, none);
        }
        std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
        snapshot(*editor, "editor.png");

        // Resizing keeps the aspect ratio, and the size is saved with the project.
        // The help footer: every entry belongs to a control on screen, and pointing at each one shows it. With
        // nothing pointed at, it shows where the chords are.
        if (auto* jazzEditor = dynamic_cast<JazzsterEditor*>(editor.get())) {
            std::vector<juce::Component*> all{jazzEditor};
            for (std::size_t i = 0; i < all.size(); ++i)
                for (auto* child : all[i]->getChildren()) all.push_back(child);
            juce::StringArray unreached = InfoView::keys(), wrong;
            for (auto* c : all) {
                const auto key = c->getComponentID();
                if (!InfoView::has(key) || !c->isVisible() || c->getWidth() < 4) continue;
                const auto at = jazzEditor->getLocalPoint(c, c->getLocalBounds().getCentre());
                if (jazzEditor->infoKeyAt(at) == key) unreached.removeString(key);
                else wrong.addIfNotAlreadyThere(key);
            }
            check(unreached.isEmpty(), "pointing at each control shows its help" +
                                           (unreached.isEmpty() ? juce::String()
                                                                : " (missing: " + unreached.joinIntoString(", ") +
                                                                      "; found something else for: " + wrong.joinIntoString(", ") + ")"));
            check(jazzEditor->infoKeyAt({2, 2}).isEmpty() && jazzEditor->infoView().shownText().startsWith("Chords: "),
                  "with nothing pointed at, the help footer shows where the chords are (" +
                      jazzEditor->infoView().shownText() + ")");
        } else {
            check(false, "the editor is a JazzsterEditor");
        }

        editor->setSize(1470, 1305);
        check(std::abs(editor->getWidth() * 870 - editor->getHeight() * 980) < 980, "resizing keeps the aspect ratio");
        check(std::abs(proc.editorScale() - 1.5f) < 0.01f, "the editor scale follows the window size");
        snapshot(*editor, "editor-large.png");

        juce::MemoryBlock saved;
        proc.getStateInformation(saved);
        auto restoredOwner = makeProcessor();
        auto& restored = *restoredOwner;
        restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        std::unique_ptr<juce::AudioProcessorEditor> reopened(restored.createEditor());
        check(reopened->getWidth() == editor->getWidth(), "the editor reopens at the saved size");
    }

    // ---- The README's screenshot: a clean session with a progression in the lane, a recorded take, and a chord
    // held by hand. Written at 2x for high-resolution screens.
    {
        auto shotOwner = makeProcessor();  // no host: 120 bpm
        auto& shot = *shotOwner;
        shot.setPlayConfigDetails(0, 2, kRate, kBlock);
        setParam(shot, ParamIDs::cascade, 90.0f);
        shot.prepareToPlay(kRate, kBlock);
        chordcore::Sequence progression;
        for (const int slot : {1, 4, 0, 5}) progression.append(chordcore::SequenceStep::chord(slot, 0, 4));  // ii V I vi
        shot.setSequence(progression);

        auto run = [&](int blocks, juce::MidiBuffer midi = {}) {
            for (int b = 0; b < blocks; ++b) {
                juce::AudioBuffer<float> buffer(2, kBlock);
                shot.processBlock(buffer, midi);
                midi.clear();
            }
        };
        shot.startRecording();
        shot.setSequencePlaying(true);
        run(16 * 24000 / kBlock);  // once through: 16 beats at 120 bpm
        shot.setSequencePlaying(false);
        shot.stopRecording();
        run(4);

        juce::MidiBuffer press;  // hold the V by hand
        press.addEvent(juce::MidiMessage::noteOn(1, shot.engine().slotNote(4), 0.8f), 0);
        run(60, press);
        std::unique_ptr<juce::AudioProcessorEditor> editor(shot.createEditor());
        if (auto* jazzEditor = dynamic_cast<JazzsterEditor*>(editor.get())) {
            // Point at the Cascade knob, so the help footer shows what it does.
            for (auto* c : editor->getChildComponent(0)->getChildren())
                if (c->getComponentID() == ParamIDs::cascade && dynamic_cast<juce::Slider*>(c) != nullptr)
                    jazzEditor->showInfoAt(editor->getLocalPoint(c, c->getLocalBounds().getCentre()));
            check(jazzEditor->infoView().shownTitle() == "Cascade", "pointing at Cascade shows its help");
        }
        snapshot(*editor, "screenshot.png", 2.0f);
    }

    std::cout << (failures == 0 ? "ALL CHECKS PASSED" : "SOME CHECKS FAILED") << "\n";
    return failures == 0 ? 0 : 1;
}
