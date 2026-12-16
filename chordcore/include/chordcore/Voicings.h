#pragma once

#include "chordcore/Theory.h"

#include <array>
#include <cstdint>

namespace chordcore {

constexpr int kMaxVoicingNotes = 8;
constexpr int kVariationsPerChord = 4;

/** One note of a voicing, relative to the chord root, with performance data. */
struct VoicingNote {
    int interval = 0;     // semitones above the root (the root itself is 0)
    int velocity = 80;    // 1..127, as performed
    int onsetMs = 0;      // how late this note lands after the chord's first note
};

/**
 * A chord voicing: the notes a pianist plays for one chord, stored relative to the root so it
 * can be transposed to any key.
 *
 * M1 ships a generated starter set (textbook jazz voicings with humanised velocity and timing).
 * Recorded voicings from a real performance replace these in a later phase, using the same struct.
 */
struct Voicing {
    const char* name = "";   // exact chord-symbol suffix for these notes, e.g. "Major 9", "13", "7 alt"
    const char* style = "";  // short description, e.g. "Rootless A", "So What"
    int numNotes = 0;
    std::array<VoicingNote, kMaxVoicingNotes> notes{};  // ascending by interval
};

using VoicingSet = std::array<Voicing, kVariationsPerChord>;

/** The voicing variations for a chord family. */
const VoicingSet& voicingsFor(Quality quality);

}  // namespace chordcore
