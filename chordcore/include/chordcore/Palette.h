#pragma once

#include "chordcore/Theory.h"
#include "chordcore/Voicings.h"

#include <array>
#include <string>

namespace chordcore {

constexpr int kNumSlots = 22;
constexpr int kSlotsPerRow = 11;

enum class SlotGroup { Diatonic, Borrowed, Colour, Secondary };

/** What a palette slot is: a degree of the key and a chord family. */
struct SlotDef {
    const char* label;  // Roman numeral shown on the pad, e.g. "ii", "bVII", "V7/V"
    Degree degree;
    Quality quality;
    SlotGroup group;
};

/** Default layout: row 1 = 7 diatonic + 4 borrowed, row 2 = 7 colour + 4 secondary dominants. */
const std::array<SlotDef, kNumSlots>& defaultSlots();

/** One note ready to play: absolute MIDI pitch plus performance data. */
struct ResolvedNote {
    int pitch = 60;
    int velocity = 80;
    int onsetMs = 0;
};

/** A voicing placed at concrete MIDI pitches. Notes are ascending. */
struct ResolvedChord {
    int numNotes = 0;
    std::array<ResolvedNote, kMaxVoicingNotes> notes{};
    const Voicing* voicing = nullptr;
};

/**
 * Places a voicing on the keyboard so its average pitch sits as close to `centrePitch` as possible.
 * Keeping every chord around the same centre is what lets palette chords follow each other in any order.
 */
ResolvedChord placeVoicing(int rootPitchClass, const Voicing& voicing, int centrePitch = 60);

/** All variations of one slot, resolved in the current key. */
struct ResolvedSlot {
    SpelledNote root;
    std::array<ResolvedChord, kVariationsPerChord> variations{};
};

/**
 * The chord palette for one key. Changing the key recomputes every slot in place, with no heap
 * allocation, so it is safe to call from the audio thread.
 */
class Palette {
public:
    explicit Palette(int keyIndex = 0);

    void setKey(int keyIndex);
    int keyIndex() const { return keyIndex_; }
    const Key& key() const { return key_; }

    const SlotDef& slotDef(int slot) const;
    const ResolvedSlot& slot(int slot) const;
    const ResolvedChord& chord(int slot, int variation) const;

    /** e.g. "Ab Major 9". Allocates: call from the UI, not the audio thread. */
    std::string chordName(int slot, int variation) const;

private:
    int keyIndex_ = -1;
    Key key_{};
    std::array<ResolvedSlot, kNumSlots> slots_{};
};

}  // namespace chordcore
