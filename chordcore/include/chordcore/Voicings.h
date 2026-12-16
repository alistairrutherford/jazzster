#pragma once

#include "chordcore/Theory.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace chordcore {

constexpr int kMaxVoicingNotes = 8;
constexpr int kVariationsPerChord = 4;

/** Copies text into a fixed buffer, truncating and always NUL-terminating. */
template <std::size_t N>
void copyText(std::array<char, N>& dest, std::string_view text) {
    const std::size_t n = std::min(text.size(), N - 1);
    for (std::size_t i = 0; i < n; ++i) dest[i] = text[i];
    dest[n] = '\0';
}

/** One note of a voicing, relative to the chord root, with performance data. */
struct VoicingNote {
    int interval = 0;     // semitones above the chord root (the bass may be above the root for rootless voicings)
    int velocity = 80;    // 1..127, as performed
    int onsetMs = 0;      // how late this note lands after the chord's first note
};

/**
 * A chord voicing: the notes a pianist plays for one chord, stored relative to the root so it can be
 * transposed to any key. A plain value type (no pointers), so it is safe to copy between threads.
 */
struct Voicing {
    std::array<char, 24> name{};   // exact chord-symbol suffix for these notes, e.g. "Major 9", "13", "7 alt"
    std::array<char, 40> style{};  // short description, e.g. "Rootless A", "So What"
    int numNotes = 0;
    std::array<VoicingNote, kMaxVoicingNotes> notes{};  // ascending by interval

    /** Sorts notes, drops duplicates and clamps values so any loaded data is safe to play. */
    void normalise();
};

/** Short, stable key for a chord family, used in files: "maj7", "m7", "13", ... */
const char* qualityKey(Quality q);
/** Parses a family key; returns false if unknown. */
bool qualityFromKey(std::string_view key, Quality& out);
/** Human-readable family name for menus: "Major 7", "Minor 7", "Dominant 13", ... */
const char* qualityDisplayName(Quality q);

/**
 * All voicings, grouped by chord family. Each family has at least one voicing; palette slots pick
 * four of them as their variations.
 *
 * Built-in library: a generated starter set (textbook jazz voicings, humanised). Libraries loaded from
 * a file (e.g. imported from a recorded performance) replace or extend it.
 */
class VoicingLibrary {
public:
    /** The generated starter library: 4 voicings per family. */
    static const VoicingLibrary& builtIn();

    VoicingLibrary() = default;

    const std::vector<Voicing>& family(Quality q) const { return families_[static_cast<std::size_t>(q)]; }
    /** Voicing `index` of a family, wrapping if the family is shorter. The family must not be empty. */
    const Voicing& voicing(Quality q, int index) const;

    void add(Quality q, Voicing v);
    void clearFamily(Quality q) { families_[static_cast<std::size_t>(q)].clear(); }
    /** Gives every empty family the built-in voicings, so a partial library is still complete. */
    void fillMissingFromBuiltIn();
    bool isComplete() const;
    int totalVoicings() const;

    std::string name = "Built-in";

private:
    std::array<std::vector<Voicing>, numQualities> families_{};
};

}  // namespace chordcore
