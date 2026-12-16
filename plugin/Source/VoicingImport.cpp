#include "VoicingImport.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace jazzimport {

namespace {

/** Parses a note name such as C, Db, F#, Bb into a pitch class; -1 if invalid. */
int parsePitchClass(const juce::String& text) {
    static const std::map<juce::juce_wchar, int> letters{{'C', 0}, {'D', 2}, {'E', 4}, {'F', 5},
                                                         {'G', 7}, {'A', 9}, {'B', 11}};
    if (text.isEmpty()) return -1;
    const auto it = letters.find(juce::CharacterFunctions::toUpperCase(text[0]));
    if (it == letters.end()) return -1;
    int pc = it->second;
    for (int i = 1; i < text.length(); ++i) {
        if (text[i] == 'b') --pc;
        else if (text[i] == '#') ++pc;
        else return -1;
    }
    return chordcore::wrapPitchClass(pc);
}

}  // namespace

bool parseTakeSheet(const juce::String& text, std::vector<Take>& out, juce::String& error) {
    std::vector<Take> takes;
    int lineNumber = 0;
    for (const auto& rawLine : juce::StringArray::fromLines(text)) {
        ++lineNumber;
        const auto line = rawLine.trim();
        if (line.isEmpty() || line.startsWithChar('#')) continue;

        const auto main = line.upToFirstOccurrenceOf("|", false, false).trim();
        const auto style = line.containsChar('|') ? line.fromFirstOccurrenceOf("|", false, false).trim() : juce::String();
        auto tokens = juce::StringArray::fromTokens(main, " \t", "");
        tokens.removeEmptyStrings();
        if (tokens.size() < 2) {
            error = "Line " + juce::String(lineNumber) + ": expected <family> <root> <name>";
            return false;
        }

        Take take;
        if (!chordcore::qualityFromKey(tokens[0].toStdString(), take.quality)) {
            error = "Line " + juce::String(lineNumber) + ": unknown family \"" + tokens[0] + "\"";
            return false;
        }
        take.rootPitchClass = parsePitchClass(tokens[1]);
        if (take.rootPitchClass < 0) {
            error = "Line " + juce::String(lineNumber) + ": \"" + tokens[1] + "\" is not a note name";
            return false;
        }
        tokens.removeRange(0, 2);
        take.name = tokens.joinIntoString(" ").toStdString();
        take.style = style.toStdString();
        takes.push_back(take);
    }
    if (takes.empty()) {
        error = "The take sheet lists no chords";
        return false;
    }
    out = std::move(takes);
    return true;
}

juce::String takeSheetTemplate() {
    juce::String text;
    text << "# Jazzster take sheet. Play the chords in this order, lifting every key between chords.\n"
         << "# Format: <family> <root> <name> [| <style>]. Edit the names and styles to match what you play.\n"
         << "# Recording everything in C is fine: voicings are stored relative to the root.\n\n";
    const auto& builtIn = chordcore::VoicingLibrary::builtIn();
    for (int q = 0; q < chordcore::numQualities; ++q) {
        const auto quality = static_cast<chordcore::Quality>(q);
        text << "# " << chordcore::qualityDisplayName(quality) << "\n";
        for (const auto& v : builtIn.family(quality))
            text << chordcore::qualityKey(quality) << " C " << v.name.data() << " | " << v.style.data() << "\n";
        text << "\n";
    }
    return text;
}

std::vector<RecordedChord> sliceRecording(const juce::MidiFile& file) {
    juce::MidiFile copy(file);
    copy.convertTimestampTicksToSeconds();

    // Merge every track's note events, in time order (offs before ons at the same instant).
    struct Event {
        double time;
        bool on;
        int pitch;
        int velocity;
    };
    std::vector<Event> events;
    for (int t = 0; t < copy.getNumTracks(); ++t)
        for (const auto* holder : *copy.getTrack(t)) {
            const auto& m = holder->message;
            if (m.isNoteOn()) events.push_back({m.getTimeStamp(), true, m.getNoteNumber(), m.getVelocity()});
            else if (m.isNoteOff()) events.push_back({m.getTimeStamp(), false, m.getNoteNumber(), 0});
        }
    std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) {
        if (a.time < b.time) return true;
        if (b.time < a.time) return false;
        return !a.on && b.on;  // same instant: release before press
    });

    std::vector<RecordedChord> chords;
    RecordedChord current;
    std::multiset<int> down;
    for (const auto& e : events) {
        if (e.on) {
            current.push_back({e.pitch, e.velocity, e.time});
            down.insert(e.pitch);
        } else if (const auto it = down.find(e.pitch); it != down.end()) {
            down.erase(it);
            if (down.empty() && !current.empty()) {
                chords.push_back(current);
                current.clear();
            }
        }
    }
    if (!current.empty()) chords.push_back(current);  // a final chord that was never released
    return chords;
}

chordcore::Voicing toVoicing(const RecordedChord& chord, const Take& take) {
    chordcore::Voicing v;
    chordcore::copyText(v.name, take.name);
    chordcore::copyText(v.style, take.style.empty() ? std::string("Recorded") : take.style);
    if (chord.empty()) return v;

    int lowest = 127;
    double first = chord.front().onsetSeconds;
    for (const auto& n : chord) {
        lowest = std::min(lowest, n.pitch);
        first = std::min(first, n.onsetSeconds);
    }
    // The root sits at or below the lowest note, so rootless voicings get positive intervals.
    const int rootPitch = lowest - chordcore::wrapPitchClass(lowest - take.rootPitchClass);

    for (const auto& n : chord) {
        if (v.numNotes == chordcore::kMaxVoicingNotes) break;
        v.notes[static_cast<std::size_t>(v.numNotes++)] = {
            n.pitch - rootPitch, n.velocity, static_cast<int>(std::lround((n.onsetSeconds - first) * 1000.0))};
    }
    v.normalise();
    return v;
}

bool importRecording(const juce::MidiFile& file, const std::vector<Take>& takes, chordcore::VoicingLibrary& library,
                     bool replaceFamilies, juce::String& report, juce::String& error) {
    const auto chords = sliceRecording(file);
    if (chords.size() != takes.size()) {
        error = "The recording has " + juce::String(static_cast<int>(chords.size())) + " chords but the take sheet lists " +
                juce::String(static_cast<int>(takes.size())) + ". Lift every key between chords, and check the sheet.";
        return false;
    }

    chordcore::VoicingLibrary result = library;
    if (replaceFamilies)
        for (const auto& take : takes) result.clearFamily(take.quality);

    report.clear();
    for (std::size_t i = 0; i < chords.size(); ++i) {
        const auto v = toVoicing(chords[i], takes[i]);
        juce::String notes;
        for (int n = 0; n < v.numNotes; ++n) notes << v.notes[static_cast<std::size_t>(n)].interval << " ";
        report << juce::String(static_cast<int>(i + 1)).paddedLeft(' ', 3) << "  " << chordcore::qualityKey(takes[i].quality)
               << "  " << takes[i].name << ": " << v.numNotes << " notes, intervals " << notes.trim();
        if (chords[i].size() > static_cast<std::size_t>(chordcore::kMaxVoicingNotes))
            report << "  (only the first " << chordcore::kMaxVoicingNotes << " notes kept)";
        report << "\n";
        result.add(takes[i].quality, v);
    }
    result.fillMissingFromBuiltIn();
    library = std::move(result);
    return true;
}

}  // namespace jazzimport
