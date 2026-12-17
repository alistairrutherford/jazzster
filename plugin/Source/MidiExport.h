#pragma once

#include <chordcore/TakeRecorder.h>
#include <juce_audio_basics/juce_audio_basics.h>

/** Turns recorded takes into Standard MIDI Files. */
namespace midiexport {

inline constexpr int kTicksPerQuarterNote = 960;

/** A one-track MIDI file of a take (finalised first), with its tempo and time signature. */
juce::MidiFile toMidiFile(const chordcore::Take& take);

/** Writes the take as a type-0 MIDI file, replacing `file`. */
bool write(const chordcore::Take& take, const juce::File& file, juce::String& error);

/**
 * Writes the take to a new file in the temp folder, for dragging into a DAW. `name` starts the file name
 * (the time is added). Returns {} on failure.
 */
juce::File writeForDrag(const chordcore::Take& take, juce::String& error, const juce::String& name = "Jazzster take");

/** e.g. "4 bars, 23 notes". */
juce::String describe(const chordcore::Take& finalisedTake);

}  // namespace midiexport
