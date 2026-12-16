#pragma once

#include <cstdint>
#include <string>

namespace chordcore {

/** Pitch class of a natural letter: C=0, D=2, E=4, F=5, G=7, A=9, B=11. Letter index 0..6 = C..B. */
int letterPitchClass(int letter);

/** Wraps any integer into 0..11. */
constexpr int wrapPitchClass(int pc) { return ((pc % 12) + 12) % 12; }

/** A note name with explicit spelling, so Ab and G# stay distinct. */
struct SpelledNote {
    int letter = 0;      // 0..6 = C D E F G A B
    int accidental = 0;  // -2..+2, negative = flats

    int pitchClass() const;
    std::string name() const;  // "Ab", "F#", "Bbb"

    bool operator==(const SpelledNote&) const = default;
};

/** A major key. M1 supports major keys only; the tonic uses conventional key-signature spelling. */
struct Key {
    static constexpr int numKeys = 12;

    SpelledNote tonic;

    /** 0..11 chromatic from C: C Db D Eb E F F# G Ab A Bb B. */
    static Key fromIndex(int index);
    static std::string nameForIndex(int index);  // "Ab Major"

    std::string name() const;
};

/** Scale step (0..6) of the major scale plus a chromatic alteration (-1 = flat, +1 = sharp). */
struct Degree {
    int step = 0;
    int alteration = 0;

    bool operator==(const Degree&) const = default;
};

/** Spells the root of a degree in a key, e.g. bVII of Ab major -> Gb (not F#). */
SpelledNote spellDegree(const Key& key, Degree degree);

/** Chord families. Each family has several voicings; each voicing carries its own exact name ("Major 9", "13", ...). */
enum class Quality : std::uint8_t {
    Maj7,
    SixNine,
    Maj7Sharp11,
    Min7,
    Min11,
    Dom9,
    Dom13,
    Dom7b9,
    Dom7Alt,
    Sus,
    Min7b5,
    NumQualities
};

constexpr int numQualities = static_cast<int>(Quality::NumQualities);

/**
 * Full chord name from a root and a voicing name suffix.
 * Suffixes that start with a digit attach directly ("G" + "13" -> "G13"); words get a space ("Ab Major 9").
 */
std::string chordName(const SpelledNote& root, const char* voicingName);

}  // namespace chordcore
