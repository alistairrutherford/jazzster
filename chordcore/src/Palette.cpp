#include "chordcore/Palette.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace chordcore {

namespace {
constexpr int kLowestPitch = 28;   // E1
constexpr int kHighestPitch = 96;  // C7

std::size_t idx(int i) { return static_cast<std::size_t>(i); }

enum class Role { Major, Minor, Dominant, HalfDiminished };

Role roleOf(Quality q) {
    switch (q) {
        case Quality::Maj7:
        case Quality::SixNine:
        case Quality::Maj7Sharp11: return Role::Major;
        case Quality::Min7:
        case Quality::Min11: return Role::Minor;
        case Quality::Min7b5: return Role::HalfDiminished;
        default: return Role::Dominant;
    }
}

// The chord each step of a major scale naturally builds.
constexpr std::array<Role, 7> kDiatonicRoles{Role::Major, Role::Minor, Role::Minor, Role::Major,
                                             Role::Dominant, Role::Minor, Role::HalfDiminished};

bool isPlain(Quality q) {
    return q == Quality::Maj7 || q == Quality::Min7 || q == Quality::Dom9 || q == Quality::Dom13 ||
           q == Quality::Min7b5;
}

SlotDef fixedSlot(const char* label, Degree degree, Quality quality, SlotGroup group) {
    SlotDef s = makeSlot(degree, quality);
    copyText(s.label, label);
    s.group = group;
    return s;
}
}  // namespace

std::string romanLabel(Degree degree, Quality quality) {
    static const char* upper[] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    static const char* lower[] = {"i", "ii", "iii", "iv", "v", "vi", "vii"};
    const int step = ((degree.step % 7) + 7) % 7;
    const Role role = roleOf(quality);

    std::string label = degree.alteration < 0 ? "b" : (degree.alteration > 0 ? "#" : "");
    label += (role == Role::Minor || role == Role::HalfDiminished) ? lower[step] : upper[step];

    if (role == Role::HalfDiminished) label += "\xC3\xB8";  // ø
    else if (quality == Quality::Sus) label += "sus";
    else if (role == Role::Dominant && !(step == 4 && degree.alteration == 0)) label += "7";
    return label;
}

SlotGroup classifySlot(Degree degree, Quality quality) {
    const int step = ((degree.step % 7) + 7) % 7;
    const Role role = roleOf(quality);
    if (role == Role::Dominant && quality != Quality::Sus && !(step == 4 && degree.alteration == 0))
        return SlotGroup::Secondary;  // dominants on other degrees, including the tritone sub
    if (degree.alteration != 0) return SlotGroup::Borrowed;
    if (role == kDiatonicRoles[idx(step)] && isPlain(quality)) return SlotGroup::Diatonic;
    return SlotGroup::Colour;
}

SlotDef makeSlot(Degree degree, Quality quality) {
    SlotDef s;
    s.degree = degree;
    s.quality = quality;
    copyText(s.label, romanLabel(degree, quality));
    s.group = classifySlot(degree, quality);
    return s;
}

const PaletteLayout& PaletteLayout::standard() {
    using Q = Quality;
    using G = SlotGroup;
    static const PaletteLayout layout = [] {
        PaletteLayout l;
        l.slots = {{
            // Row 1: the diatonic chords of the key...
            fixedSlot("I", {0, 0}, Q::Maj7, G::Diatonic),
            fixedSlot("ii", {1, 0}, Q::Min7, G::Diatonic),
            fixedSlot("iii", {2, 0}, Q::Min7, G::Diatonic),
            fixedSlot("IV", {3, 0}, Q::Maj7, G::Diatonic),
            fixedSlot("V", {4, 0}, Q::Dom13, G::Diatonic),
            fixedSlot("vi", {5, 0}, Q::Min7, G::Diatonic),
            fixedSlot("vii\xC3\xB8", {6, 0}, Q::Min7b5, G::Diatonic),
            // ...plus chords borrowed from the parallel minor.
            fixedSlot("bIII", {2, -1}, Q::Maj7, G::Borrowed),
            fixedSlot("bVI", {5, -1}, Q::Maj7, G::Borrowed),
            fixedSlot("bVII", {6, -1}, Q::Dom9, G::Borrowed),
            fixedSlot("bvii", {6, -1}, Q::Min7, G::Borrowed),
            // Row 2: richer colours on each degree...
            fixedSlot("I", {0, 0}, Q::SixNine, G::Colour),
            fixedSlot("ii", {1, 0}, Q::Min11, G::Colour),
            fixedSlot("iii", {2, 0}, Q::Min11, G::Colour),
            fixedSlot("IV", {3, 0}, Q::Maj7Sharp11, G::Colour),
            fixedSlot("V", {4, 0}, Q::Sus, G::Colour),
            fixedSlot("vi", {5, 0}, Q::Min11, G::Colour),
            fixedSlot("VII", {6, 0}, Q::Dom7b9, G::Colour),
            // ...plus secondary dominants and the tritone substitute.
            fixedSlot("V7/V", {1, 0}, Q::Dom9, G::Secondary),
            fixedSlot("V7/vi", {2, 0}, Q::Dom7Alt, G::Secondary),
            fixedSlot("V7/ii", {5, 0}, Q::Dom7b9, G::Secondary),
            fixedSlot("subV", {1, -1}, Q::Dom9, G::Secondary),
        }};
        return l;
    }();
    return layout;
}

ResolvedChord placeVoicing(int rootPitchClass, const Voicing& voicing, int centrePitch) {
    ResolvedChord chord;
    chord.name = voicing.name;
    chord.style = voicing.style;
    chord.numNotes = voicing.numNotes;
    if (voicing.numNotes == 0) return chord;

    double meanInterval = 0.0;
    for (int i = 0; i < voicing.numNotes; ++i) meanInterval += voicing.notes[idx(i)].interval;
    meanInterval /= voicing.numNotes;

    const int pc = wrapPitchClass(rootPitchClass);
    const int octave = static_cast<int>(std::lround((centrePitch - meanInterval - pc) / 12.0));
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

double voiceLeadingDistance(const ResolvedChord& a, const ResolvedChord& b) {
    if (a.numNotes == 0 || b.numNotes == 0) return 0.0;
    auto nearestSum = [](const ResolvedChord& from, const ResolvedChord& to) {
        int sum = 0;
        for (int i = 0; i < from.numNotes; ++i) {
            int best = 128;
            for (int j = 0; j < to.numNotes; ++j)
                best = std::min(best, std::abs(from.notes[idx(i)].pitch - to.notes[idx(j)].pitch));
            sum += best;
        }
        return sum;
    };
    return static_cast<double>(nearestSum(a, b) + nearestSum(b, a)) / (a.numNotes + b.numNotes);
}

// ---------------------------------------------------------------------------------------------- Palette

Palette::Palette(int keyIndex) : Palette(PaletteLayout::standard(), VoicingLibrary::builtIn(), keyIndex) {}

Palette::Palette(const PaletteLayout& layout, const VoicingLibrary& library, int keyIndex)
    : keyIndex_(wrapPitchClass(keyIndex)), key_(Key::fromIndex(keyIndex)), layout_(layout), library_(&library) {
    resolveAll();
}

void Palette::setKey(int keyIndex) {
    keyIndex = wrapPitchClass(keyIndex);
    if (keyIndex == keyIndex_) return;
    keyIndex_ = keyIndex;
    key_ = Key::fromIndex(keyIndex);
    resolveAll();
}

void Palette::setLayout(const PaletteLayout& layout) {
    layout_ = layout;
    resolveAll();
}

void Palette::setLibrary(const VoicingLibrary& library) {
    library_ = &library;
    resolveAll();
}

void Palette::resolveAll() {
    for (int s = 0; s < kNumSlots; ++s) resolveSlot(s);
}

void Palette::resolveSlot(int s) {
    const SlotDef& def = layout_.slots[idx(s)];
    ResolvedSlot& resolved = slots_[idx(s)];
    resolved = ResolvedSlot{};
    resolved.root = spellDegree(key_, def.degree);
    if (def.empty || library_->family(def.quality).empty()) return;

    const int centre = 60 + 12 * std::clamp(def.octaveShift, -1, 1);
    for (int v = 0; v < kVariationsPerChord; ++v)
        resolved.variations[idx(v)] =
            placeVoicing(resolved.root.pitchClass(), library_->voicing(def.quality, def.voicingIndex[idx(v)]), centre);
}

const SlotDef& Palette::slotDef(int slot) const { return layout_.slots[idx(std::clamp(slot, 0, kNumSlots - 1))]; }

const ResolvedSlot& Palette::slot(int slot) const { return slots_[idx(std::clamp(slot, 0, kNumSlots - 1))]; }

const ResolvedChord& Palette::chord(int slotIndex, int variation) const {
    return slot(slotIndex).variations[idx(std::clamp(variation, 0, kVariationsPerChord - 1))];
}

std::string Palette::chordName(int slotIndex, int variation) const {
    if (isEmpty(slotIndex)) return {};
    return chordcore::chordName(slot(slotIndex).root, chord(slotIndex, variation).name.data());
}

}  // namespace chordcore
