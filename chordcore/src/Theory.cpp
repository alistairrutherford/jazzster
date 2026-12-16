#include "chordcore/Theory.h"

#include <array>

namespace chordcore {

namespace {
constexpr std::array<int, 7> kLetterPcs{0, 2, 4, 5, 7, 9, 11};
constexpr std::array<char, 7> kLetterNames{'C', 'D', 'E', 'F', 'G', 'A', 'B'};
constexpr std::array<int, 7> kMajorScale{0, 2, 4, 5, 7, 9, 11};

// Conventional major-key spellings, chromatic from C.
constexpr std::array<SpelledNote, 12> kKeyTonics{{
    {0, 0},   // C
    {1, -1},  // Db
    {1, 0},   // D
    {2, -1},  // Eb
    {2, 0},   // E
    {3, 0},   // F
    {3, 1},   // F#
    {4, 0},   // G
    {5, -1},  // Ab
    {5, 0},   // A
    {6, -1},  // Bb
    {6, 0},   // B
}};
}  // namespace

int letterPitchClass(int letter) { return kLetterPcs[static_cast<std::size_t>(((letter % 7) + 7) % 7)]; }

int SpelledNote::pitchClass() const { return wrapPitchClass(letterPitchClass(letter) + accidental); }

std::string SpelledNote::name() const {
    std::string s(1, kLetterNames[static_cast<std::size_t>(((letter % 7) + 7) % 7)]);
    for (int i = 0; i < accidental; ++i) s += '#';
    for (int i = 0; i > accidental; --i) s += 'b';
    return s;
}

Key Key::fromIndex(int index) { return Key{kKeyTonics[static_cast<std::size_t>(wrapPitchClass(index))]}; }

std::string Key::nameForIndex(int index) { return fromIndex(index).name(); }

std::string Key::name() const { return tonic.name() + " Major"; }

SpelledNote spellDegree(const Key& key, Degree degree) {
    const int step = ((degree.step % 7) + 7) % 7;
    const int letter = (key.tonic.letter + step) % 7;
    const int pc = wrapPitchClass(key.tonic.pitchClass() + kMajorScale[static_cast<std::size_t>(step)] + degree.alteration);

    // Accidental needed to turn the natural letter into the target pitch class, kept in -6..+5.
    int accidental = wrapPitchClass(pc - letterPitchClass(letter));
    if (accidental > 5) accidental -= 12;
    return SpelledNote{letter, accidental};
}

std::string chordName(const SpelledNote& root, const char* voicingName) {
    std::string suffix = voicingName != nullptr ? voicingName : "";
    if (suffix.empty()) return root.name();
    const bool attaches = suffix[0] >= '0' && suffix[0] <= '9';
    return root.name() + (attaches ? "" : " ") + suffix;
}

}  // namespace chordcore
