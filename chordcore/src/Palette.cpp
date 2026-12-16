#include "chordcore/Palette.h"

#include <algorithm>
#include <cmath>

namespace chordcore {

namespace {
constexpr int kLowestPitch = 28;   // E1
constexpr int kHighestPitch = 96;  // C7

std::size_t idx(int i) { return static_cast<std::size_t>(i); }
}  // namespace

const std::array<SlotDef, kNumSlots>& defaultSlots() {
    using Q = Quality;
    using G = SlotGroup;
    static const std::array<SlotDef, kNumSlots> slots{{
        // Row 1: the diatonic chords of the key...
        {"I", {0, 0}, Q::Maj7, G::Diatonic},
        {"ii", {1, 0}, Q::Min7, G::Diatonic},
        {"iii", {2, 0}, Q::Min7, G::Diatonic},
        {"IV", {3, 0}, Q::Maj7, G::Diatonic},
        {"V", {4, 0}, Q::Dom13, G::Diatonic},
        {"vi", {5, 0}, Q::Min7, G::Diatonic},
        {"viiø", {6, 0}, Q::Min7b5, G::Diatonic},
        // ...plus chords borrowed from the parallel minor.
        {"bIII", {2, -1}, Q::Maj7, G::Borrowed},
        {"bVI", {5, -1}, Q::Maj7, G::Borrowed},
        {"bVII", {6, -1}, Q::Dom9, G::Borrowed},
        {"bvii", {6, -1}, Q::Min7, G::Borrowed},
        // Row 2: richer colours on each degree...
        {"I", {0, 0}, Q::SixNine, G::Colour},
        {"ii", {1, 0}, Q::Min11, G::Colour},
        {"iii", {2, 0}, Q::Min11, G::Colour},
        {"IV", {3, 0}, Q::Maj7Sharp11, G::Colour},
        {"V", {4, 0}, Q::Sus, G::Colour},
        {"vi", {5, 0}, Q::Min11, G::Colour},
        {"VII", {6, 0}, Q::Dom7b9, G::Colour},
        // ...plus secondary dominants and the tritone substitute.
        {"V7/V", {1, 0}, Q::Dom9, G::Secondary},
        {"V7/vi", {2, 0}, Q::Dom7Alt, G::Secondary},
        {"V7/ii", {5, 0}, Q::Dom7b9, G::Secondary},
        {"subV", {1, -1}, Q::Dom9, G::Secondary},
    }};
    return slots;
}

ResolvedChord placeVoicing(int rootPitchClass, const Voicing& voicing, int centrePitch) {
    ResolvedChord chord;
    chord.voicing = &voicing;
    chord.numNotes = voicing.numNotes;
    if (voicing.numNotes == 0) return chord;

    double meanInterval = 0.0;
    for (int i = 0; i < voicing.numNotes; ++i) meanInterval += voicing.notes[idx(i)].interval;
    meanInterval /= voicing.numNotes;

    const int pc = wrapPitchClass(rootPitchClass);
    int octave = static_cast<int>(std::lround((centrePitch - meanInterval - pc) / 12.0));
    int root = pc + 12 * octave;

    // Keep the whole voicing on a piano keyboard.
    const int lowest = voicing.notes[0].interval;
    const int highest = voicing.notes[idx(voicing.numNotes - 1)].interval;
    while (root + lowest < kLowestPitch) root += 12;
    while (root + highest > kHighestPitch && root + lowest - 12 >= kLowestPitch) root -= 12;

    for (int i = 0; i < voicing.numNotes; ++i) {
        const auto& n = voicing.notes[idx(i)];
        chord.notes[idx(i)] = ResolvedNote{std::clamp(root + n.interval, 0, 127), n.velocity, n.onsetMs};
    }
    return chord;
}

Palette::Palette(int keyIndex) { setKey(keyIndex); }

void Palette::setKey(int keyIndex) {
    keyIndex = wrapPitchClass(keyIndex);
    if (keyIndex == keyIndex_) return;
    keyIndex_ = keyIndex;
    key_ = Key::fromIndex(keyIndex);

    const auto& defs = defaultSlots();
    for (int s = 0; s < kNumSlots; ++s) {
        auto& slot = slots_[idx(s)];
        slot.root = spellDegree(key_, defs[idx(s)].degree);
        const auto& voicings = voicingsFor(defs[idx(s)].quality);
        for (int v = 0; v < kVariationsPerChord; ++v)
            slot.variations[idx(v)] = placeVoicing(slot.root.pitchClass(), voicings[idx(v)]);
    }
}

const SlotDef& Palette::slotDef(int slot) const { return defaultSlots()[idx(std::clamp(slot, 0, kNumSlots - 1))]; }

const ResolvedSlot& Palette::slot(int slot) const { return slots_[idx(std::clamp(slot, 0, kNumSlots - 1))]; }

const ResolvedChord& Palette::chord(int slotIndex, int variation) const {
    return slot(slotIndex).variations[idx(std::clamp(variation, 0, kVariationsPerChord - 1))];
}

std::string Palette::chordName(int slotIndex, int variation) const {
    const auto& c = chord(slotIndex, variation);
    return chordcore::chordName(slot(slotIndex).root, c.voicing != nullptr ? c.voicing->name : "");
}

}  // namespace chordcore
