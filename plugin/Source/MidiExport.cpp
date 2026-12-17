#include "MidiExport.h"

#include <algorithm>
#include <cmath>

namespace midiexport {

namespace {

int toTicks(double beat) { return static_cast<int>(std::lround(beat * kTicksPerQuarterNote)); }

/** Time signature denominators must be powers of two in a MIDI file. */
int validDenominator(int den) {
    for (int d : {1, 2, 4, 8, 16, 32})
        if (den == d) return d;
    return 4;
}

}  // namespace

juce::MidiFile toMidiFile(const chordcore::Take& raw) {
    const auto take = raw.finalised();

    // Sort by tick; at the same tick, note-offs go first so a repeated note is not cut short.
    auto events = take.events;
    std::stable_sort(events.begin(), events.end(), [](const chordcore::TakeEvent& a, const chordcore::TakeEvent& b) {
        const int ta = toTicks(a.beat), tb = toTicks(b.beat);
        if (ta != tb) return ta < tb;
        return a.isNoteOff() && !b.isNoteOff();
    });

    juce::MidiMessageSequence track;
    auto name = juce::MidiMessage::textMetaEvent(3, "Jazzster");
    name.setTimeStamp(0);
    track.addEvent(name);
    auto tempo = juce::MidiMessage::tempoMetaEvent(static_cast<int>(std::lround(60000000.0 / take.bpm)));
    tempo.setTimeStamp(0);
    track.addEvent(tempo);
    auto signature = juce::MidiMessage::timeSignatureMetaEvent(take.timeSigNumerator, validDenominator(take.timeSigDenominator));
    signature.setTimeStamp(0);
    track.addEvent(signature);

    for (const auto& e : events) {
        const int length = juce::jlimit(1, 3, juce::MidiMessage::getMessageLengthFromFirstByte(e.status));
        const juce::uint8 bytes[3] = {e.status, e.data1, e.data2};
        juce::MidiMessage message(bytes, length, static_cast<double>(toTicks(e.beat)));
        track.addEvent(message);
    }
    auto end = juce::MidiMessage::endOfTrack();
    end.setTimeStamp(toTicks(take.lengthBeats()));
    track.addEvent(end);
    track.updateMatchedPairs();

    juce::MidiFile file;
    file.setTicksPerQuarterNote(kTicksPerQuarterNote);
    file.addTrack(track);
    return file;
}

bool write(const chordcore::Take& take, const juce::File& file, juce::String& error) {
    const auto midi = toMidiFile(take);
    juce::TemporaryFile temp(file);
    {
        juce::FileOutputStream out(temp.getFile());
        if (!out.openedOk() || !midi.writeTo(out, 0)) {
            error = "Couldn't write " + file.getFullPathName();
            return false;
        }
    }
    if (!temp.overwriteTargetFileWithTemporary()) {
        error = "Couldn't replace " + file.getFullPathName();
        return false;
    }
    return true;
}

juce::File writeForDrag(const chordcore::Take& take, juce::String& error, const juce::String& name) {
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Jazzster takes");
    if (!folder.createDirectory()) {
        error = "Couldn't create " + folder.getFullPathName();
        return {};
    }
    const auto file = folder.getNonexistentChildFile(
        name + " " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H.%M.%S"), ".mid", true);
    return write(take, file, error) ? file : juce::File();
}

juce::String describe(const chordcore::Take& take) {
    const int bars = juce::roundToInt(take.lengthBeats() / take.beatsPerBar());
    const int notes = take.numNotes();
    return juce::String(bars) + (bars == 1 ? " bar, " : " bars, ") + juce::String(notes) + (notes == 1 ? " note" : " notes");
}

}  // namespace midiexport
