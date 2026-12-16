#pragma once

#include <chordcore/Voicings.h>
#include <juce_audio_basics/juce_audio_basics.h>

#include <string>
#include <vector>

/**
 * Turns a MIDI recording of a pianist into voicings.
 *
 * Recording: play each voicing once, lifting every key before the next one (the sustain pedal is
 * ignored). Take sheet: one line per voicing, in the order played:
 *
 *     <family> <root> <name> [| <style>]
 *     maj7 C Major 9 | Evans rootless A
 *     13   G 13      | Shell + 3-13-9
 *
 * Lines that are blank or start with # are ignored. Family keys: maj7 6/9 maj7#11 m7 m11 9 13 7b9 7alt sus m7b5.
 * Each chord keeps its notes relative to the root, its per-note velocities and its timing spread.
 */
namespace jazzimport {

struct Take {
    chordcore::Quality quality = chordcore::Quality::Maj7;
    int rootPitchClass = 0;
    std::string name;
    std::string style;
};

struct RecordedNote {
    int pitch = 0;
    int velocity = 0;
    double onsetSeconds = 0.0;
};

/** The notes of one chord as played. */
using RecordedChord = std::vector<RecordedNote>;

bool parseTakeSheet(const juce::String& text, std::vector<Take>& out, juce::String& error);

/** A take sheet listing 4 voicings of every family in C, to fill in before recording. */
juce::String takeSheetTemplate();

/** Splits a recording into chords: a chord ends when every key is up. */
std::vector<RecordedChord> sliceRecording(const juce::MidiFile& file);

/** Converts one played chord into a voicing relative to `take`'s root. */
chordcore::Voicing toVoicing(const RecordedChord& chord, const Take& take);

/**
 * Imports a recording into `library`. With `replaceFamilies`, every family the take sheet covers is
 * emptied first, so recorded voicings replace the generated ones; otherwise they are added after them.
 * Fails (changing nothing) if the number of chords played does not match the take sheet.
 */
bool importRecording(const juce::MidiFile& file, const std::vector<Take>& takes, chordcore::VoicingLibrary& library,
                     bool replaceFamilies, juce::String& report, juce::String& error);

}  // namespace jazzimport
