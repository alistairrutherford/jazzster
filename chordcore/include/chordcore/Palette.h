#pragma once

#include "chordcore/Theory.h"
#include "chordcore/Voicings.h"

#include <array>
#include <string>

namespace chordcore {

constexpr int kNumSlots = 22;
constexpr int kSlotsPerRow = 11;

enum class SlotGroup { Diatonic, Borrowed, Colour, Secondary };

/**
 * What a palette slot plays: a degree of the key, a chord family, which four voicings of that family
 * are its variations, and how it is expressed. Plain value type (no pointers or heap memory).
 */
struct SlotDef {
    bool empty = false;
    std::array<char, 12> label{};  // UTF-8 Roman numeral shown on the pad, e.g. "ii", "bVII", "V7/V"
    Degree degree{};
    Quality quality = Quality::Maj7;
    SlotGroup group = SlotGroup::Diatonic;
    std::array<int, kVariationsPerChord> voicingIndex{0, 1, 2, 3};  // into the library family
    int octaveShift = 0;         // -1, 0 or +1: moves this chord's register
    int velocityPercent = 100;   // 50..150: plays this chord softer or louder

    std::string labelText() const { return label.data(); }
    /** Two empty slots are equal whatever they held before they were cleared. */
    bool operator==(const SlotDef& other) const {
        if (empty || other.empty) return empty == other.empty;
        return label == other.label && degree == other.degree && quality == other.quality && group == other.group &&
               voicingIndex == other.voicingIndex && octaveShift == other.octaveShift &&
               velocityPercent == other.velocityPercent;
    }
};

/** Makes a slot for a degree and family, with a generated Roman-numeral label and colour group. */
SlotDef makeSlot(Degree degree, Quality quality);

/** Roman numeral for a chord: case follows quality ("ii", "IV"), flats/sharps prefix ("bVII"), "ø" for m7b5. */
std::string romanLabel(Degree degree, Quality quality);

/** Colour group a chord belongs to in a major key: diatonic, borrowed (altered root), secondary dominant or colour. */
SlotGroup classifySlot(Degree degree, Quality quality);

/** The 22 slots of a palette. */
struct PaletteLayout {
    std::array<SlotDef, kNumSlots> slots{};

    /** Row 1 = 7 diatonic + 4 borrowed, row 2 = 7 colour + 4 secondary dominants. */
    static const PaletteLayout& standard();
    bool operator==(const PaletteLayout&) const = default;
};

/** One note ready to play: absolute MIDI pitch plus performance data. */
struct ResolvedNote {
    int pitch = 60;
    int velocity = 80;
    int onsetMs = 0;
};

/** A voicing placed at concrete MIDI pitches. Notes are ascending. Empty slots have no notes. */
struct ResolvedChord {
    int numNotes = 0;
    std::array<ResolvedNote, kMaxVoicingNotes> notes{};
    std::array<char, 24> name{};   // voicing name suffix, e.g. "Major 9"
    std::array<char, 40> style{};  // voicing description
};

/**
 * Places a voicing on the keyboard so its average pitch sits as close to `centrePitch` as possible.
 * Keeping every chord around the same centre is what lets palette chords follow each other in any order.
 */
ResolvedChord placeVoicing(int rootPitchClass, const Voicing& voicing, int centrePitch = 60);

/**
 * How far the hands move from chord `a` to chord `b`, in semitones per note: each note is matched to the
 * nearest note of the other chord, in both directions, and the distances averaged. 0 = identical.
 */
double voiceLeadingDistance(const ResolvedChord& a, const ResolvedChord& b);

/** All variations of one slot, resolved in the current key. */
struct ResolvedSlot {
    SpelledNote root;
    std::array<ResolvedChord, kVariationsPerChord> variations{};
};

/**
 * A palette layout resolved in one key with one voicing library. A value type: copying it never
 * allocates, and setKey() recomputes in place, so the audio thread can own a copy safely.
 * The library must outlive the palette.
 */
class Palette {
public:
    Palette() : Palette(0) {}
    explicit Palette(int keyIndex);
    Palette(const PaletteLayout& layout, const VoicingLibrary& library, int keyIndex);

    void setKey(int keyIndex);
    void setLayout(const PaletteLayout& layout);
    void setLibrary(const VoicingLibrary& library);

    int keyIndex() const { return keyIndex_; }
    const Key& key() const { return key_; }
    const PaletteLayout& layout() const { return layout_; }
    const VoicingLibrary& library() const { return *library_; }

    const SlotDef& slotDef(int slot) const;
    bool isEmpty(int slot) const { return slotDef(slot).empty; }
    const ResolvedSlot& slot(int slot) const;
    const ResolvedChord& chord(int slot, int variation) const;

    /** e.g. "Ab Major 9"; "" for an empty slot. Allocates: call from the UI, not the audio thread. */
    std::string chordName(int slot, int variation) const;

private:
    void resolveAll();
    void resolveSlot(int slot);

    int keyIndex_ = 0;
    Key key_{};
    PaletteLayout layout_{};
    const VoicingLibrary* library_ = nullptr;
    std::array<ResolvedSlot, kNumSlots> slots_{};
};

}  // namespace chordcore
