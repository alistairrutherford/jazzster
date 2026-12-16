#pragma once

#include "chordcore/Theory.h"

#include <array>
#include <string>

namespace chordcore {

constexpr int kMaxModulationSuggestions = 4;

enum class ModulationKind {
    Resolution,     // a dominant chord resolving to the key it is the V of
    TritoneSub,     // a dominant chord resolving down a semitone, as a tritone substitute
    Pivot,          // the chord belongs to both keys, so the new key can follow it smoothly
};

/** One suggested key change from the chord being played. */
struct ModulationSuggestion {
    int keyIndex = 0;      // target major key, 0..11 from C
    ModulationKind kind = ModulationKind::Pivot;
    Degree degree{};       // what the current chord is in the target key (for Pivot), or the target's I
    Quality quality = Quality::Maj7;

    std::string keyName() const;      // "F Major"
    std::string roleLabel() const;    // "vi" / "V" / "subV"
    std::string description() const;  // "This chord is vi in F Major"
};

/** Distance between two keys around the circle of fifths: 0 (same key) .. 6 (tritone away). */
int fifthsDistance(int keyA, int keyB);

/**
 * Keys that the chord with this root and family can lead to, best first:
 *   1. a dominant resolves to the key a fifth below (its I),
 *   2. pivots: keys where the same chord is diatonic (closest on the circle of fifths first),
 *   3. a dominant also resolves a semitone down as a tritone substitute.
 * Never suggests the current key. Returns how many suggestions were written (0..4).
 */
int suggestModulations(int currentKey, int rootPitchClass, Quality quality,
                       std::array<ModulationSuggestion, kMaxModulationSuggestions>& out);

}  // namespace chordcore
