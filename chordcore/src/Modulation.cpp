#include "chordcore/Modulation.h"

#include "chordcore/Palette.h"

#include <algorithm>
#include <vector>

namespace chordcore {

namespace {

constexpr std::array<int, 7> kMajorScale{0, 2, 4, 5, 7, 9, 11};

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

constexpr std::array<Role, 7> kDiatonicRoles{Role::Major, Role::Minor, Role::Minor, Role::Major,
                                             Role::Dominant, Role::Minor, Role::HalfDiminished};

struct Candidate {
    ModulationSuggestion suggestion;
    int rank;  // lower is better
};

}  // namespace

std::string ModulationSuggestion::keyName() const { return Key::nameForIndex(keyIndex); }

std::string ModulationSuggestion::roleLabel() const {
    switch (kind) {
        case ModulationKind::Resolution: return "V";
        case ModulationKind::TritoneSub: return "subV";
        case ModulationKind::Pivot: return romanLabel(degree, quality);
    }
    return {};
}

std::string ModulationSuggestion::description() const {
    switch (kind) {
        case ModulationKind::Resolution: return "Resolve: this chord is the V of " + keyName();
        case ModulationKind::TritoneSub: return "Tritone sub: slides down into " + keyName();
        case ModulationKind::Pivot: return "Pivot: this chord is " + roleLabel() + " in " + keyName();
    }
    return {};
}

int fifthsDistance(int keyA, int keyB) {
    const int steps = wrapPitchClass((keyB - keyA) * 7);
    return std::min(steps, 12 - steps);
}

int suggestModulations(int currentKey, int rootPitchClass, Quality quality,
                       std::array<ModulationSuggestion, kMaxModulationSuggestions>& out) {
    currentKey = wrapPitchClass(currentKey);
    rootPitchClass = wrapPitchClass(rootPitchClass);
    const Role role = roleOf(quality);

    std::vector<Candidate> candidates;
    auto add = [&](int key, ModulationKind kind, Degree degree, int rank) {
        key = wrapPitchClass(key);
        if (key == currentKey) return;
        ModulationSuggestion s;
        s.keyIndex = key;
        s.kind = kind;
        s.degree = degree;
        s.quality = quality;
        candidates.push_back({s, rank * 100 + fifthsDistance(currentKey, key)});
    };

    if (role == Role::Dominant) add(rootPitchClass + 5, ModulationKind::Resolution, {0, 0}, 0);

    // Pivots: every major key in which this chord is diatonic.
    for (int key = 0; key < Key::numKeys; ++key)
        for (int step = 0; step < 7; ++step)
            if (wrapPitchClass(key + kMajorScale[static_cast<std::size_t>(step)]) == rootPitchClass &&
                kDiatonicRoles[static_cast<std::size_t>(step)] == role)
                add(key, ModulationKind::Pivot, {step, 0}, 1);

    if (role == Role::Dominant) add(rootPitchClass - 1, ModulationKind::TritoneSub, {0, 0}, 2);

    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate& a, const Candidate& b) { return a.rank < b.rank; });

    int count = 0;
    for (const auto& c : candidates) {
        if (count == kMaxModulationSuggestions) break;
        const bool seen = std::any_of(out.begin(), out.begin() + count, [&](const ModulationSuggestion& s) {
            return s.keyIndex == c.suggestion.keyIndex;
        });
        if (!seen) out[static_cast<std::size_t>(count++)] = c.suggestion;
    }
    return count;
}

}  // namespace chordcore
