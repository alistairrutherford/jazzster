#pragma once

#include <chordcore/Palette.h>
#include <juce_core/juce_core.h>

/**
 * JSON formats for voicing libraries and palette layouts.
 *
 * Voicing library (a .json file the import tool writes and the plugin loads):
 *   { "format": "jazzster-voicings", "version": 1, "name": "My recordings",
 *     "families": { "maj7": [ { "name": "Major 9", "style": "Rootless A",
 *                               "notes": [[0, 76, 0], [16, 64, 8], ...] } ] } }
 *   Each note is [interval above the root, velocity 1-127, onset in ms]. Family keys are
 *   chordcore::qualityKey() values. Families a file leaves out fall back to the built-in voicings.
 */
namespace jazzio {

juce::var libraryToVar(const chordcore::VoicingLibrary& library);
juce::String libraryToJson(const chordcore::VoicingLibrary& library);
/** Parses a library; missing families are filled from the built-in set. Returns false with a reason. */
bool libraryFromJson(const juce::String& json, chordcore::VoicingLibrary& out, juce::String& error);

juce::var slotToVar(const chordcore::SlotDef& slot);
bool slotFromVar(const juce::var& v, chordcore::SlotDef& out);
juce::var layoutToVar(const chordcore::PaletteLayout& layout);
/** Reads a layout. Slots that are missing or invalid keep their standard-layout value. */
bool layoutFromVar(const juce::var& v, chordcore::PaletteLayout& out);

}  // namespace jazzio
