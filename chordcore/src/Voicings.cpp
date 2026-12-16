#include "chordcore/Voicings.h"

#include <algorithm>
#include <initializer_list>

namespace chordcore {

namespace {

struct Template {
    const char* name;
    const char* style;
    std::initializer_list<int> intervals;
};

// Interval cheat-sheet: R=0 b9=1 9=2 #9/b3=3 3=4 11=5 #11/b5=6 5=7 #5/b13=8 13/6=9 b7=10 7=11 (+12 per octave).
// Each family lists kVariationsPerChord voicings. The left hand is the low root (+ shell), the right hand is the rest.
const std::array<std::array<Template, kVariationsPerChord>, numQualities> kTemplates{{
    // Maj7
    {{{"Major 9", "Root-fifth + rootless A", {0, 7, 16, 19, 23, 26}},
      {"Major 9", "Shell + cluster", {0, 11, 14, 16, 19}},
      {"Major 9", "Rootless B, high", {0, 12, 23, 26, 28, 31}},
      {"Major 7", "Open spread", {0, 7, 16, 23, 28}}}},
    // SixNine
    {{{"6/9", "Root-fifth + 9-3-6", {0, 7, 14, 16, 21}},
      {"6/9", "Root-fifth + 3-6-9", {0, 7, 16, 21, 26}},
      {"6/9", "Rootless, high", {0, 12, 21, 26, 28, 31}},
      {"6/9", "Fourths stack", {0, 7, 16, 21, 26, 31}}}},
    // Maj7Sharp11
    {{{"Major 9 #11", "Root-fifth + 9-#11-7", {0, 7, 14, 18, 23}},
      {"Major 13 #11", "Shell + 3-#11-13", {0, 11, 16, 18, 21}},
      {"Major 9 #11", "Wide spread", {0, 7, 16, 23, 26, 30}},
      {"Major 13 #11", "Upper-structure II triad", {0, 12, 23, 26, 30, 33}}}},
    // Min7
    {{{"Minor 9", "Root-fifth + rootless A", {0, 7, 15, 19, 22, 26}},
      {"Minor 9", "Shell + cluster", {0, 10, 14, 15, 19}},
      {"Minor 7", "Open spread", {0, 7, 15, 22, 27}},
      {"Minor 11", "So What", {0, 5, 10, 15, 19}}}},
    // Min11
    {{{"Minor 11", "Root-fifth + b3-11-b7-9", {0, 7, 15, 17, 22, 26}},
      {"Minor 11", "Shell + b3-5-9-11", {0, 10, 15, 19, 26, 29}},
      {"Minor 11", "Fourths in the left hand", {0, 7, 10, 15, 17, 22}},
      {"Minor 11", "Shell + b3-11-b7-9", {0, 10, 15, 17, 22, 26}}}},
    // Dom9
    {{{"9", "Root-fifth + 3-b7-9", {0, 7, 16, 22, 26}},
      {"9", "Shell + 9-3-5", {0, 10, 14, 16, 19}},
      {"9", "Rootless, high", {0, 12, 22, 26, 28, 31}},
      {"9", "Shell + 3-5-9", {0, 10, 16, 19, 26}}}},
    // Dom13
    {{{"13", "Shell + 3-13-9", {0, 10, 16, 21, 26}},
      {"13", "Shell + 9-3-13", {0, 10, 14, 16, 21}},
      {"13", "Rootless, high", {0, 12, 22, 26, 28, 33}},
      {"13", "Root-fifth + 3-13-b7-9", {0, 7, 16, 21, 22, 26}}}},
    // Dom7b9
    {{{"13 b9", "Shell + b9-3-13", {0, 10, 13, 16, 21}},
      {"7 b9", "Shell + 3-5-b9", {0, 10, 16, 19, 25}},
      {"13 b9", "Rootless, high", {0, 12, 22, 25, 28, 33}},
      {"7 b9", "Root-fifth-b7 + 3-b9", {0, 7, 10, 16, 25}}}},
    // Dom7Alt
    {{{"7 alt", "Shell + 3-#5-#9", {0, 10, 16, 20, 27}},
      {"7 #9", "Shell + 3-b7-#9", {0, 10, 16, 22, 27}},
      {"7 alt", "Rootless, high", {0, 12, 22, 27, 28, 32}},
      {"7 alt", "Root-3-b7 + #9-b13", {0, 4, 10, 15, 20}}}},
    // Sus
    {{{"13 sus4", "Shell + 9-11-13", {0, 10, 14, 17, 21}},
      {"9 sus4", "Root-fifth + 9-11-b7", {0, 7, 14, 17, 22}},
      {"13 sus4", "Rootless, high", {0, 12, 22, 26, 29, 33}},
      {"9 sus4", "Fourths", {0, 5, 10, 14, 19}}}},
    // Min7b5
    {{{"Minor 9 b5", "Shell + 9-b3-b5", {0, 10, 14, 15, 18}},
      {"Minor 11 b5", "Root-b5 + b7-b3-11", {0, 6, 10, 15, 17}},
      {"Minor 7 b5", "Rootless, high", {0, 12, 22, 27, 30, 34}},
      {"Minor 7 b5", "Shell + b3-b5-b13", {0, 10, 15, 18, 20}}}},
}};

/** Small deterministic hash -> 0..1, so the "humanised" data is identical on every run. */
double jitter(int a, int b, int c) {
    unsigned h = 2166136261u;
    for (int v : {a, b, c}) {
        h ^= static_cast<unsigned>(v + 0x9e37);
        h *= 16777619u;
        h ^= h >> 13;
    }
    return static_cast<double>(h % 10007u) / 10006.0;
}

Voicing humanise(const Template& t, int family, int variation) {
    Voicing v;
    v.name = t.name;
    v.style = t.style;
    v.numNotes = static_cast<int>(std::min<std::size_t>(t.intervals.size(), kMaxVoicingNotes));

    int i = 0;
    for (int interval : t.intervals) {
        if (i >= v.numNotes) break;
        const bool isBass = i == 0;
        const bool isTop = i == v.numNotes - 1;

        // A pianist voices the top note out, keeps inner voices soft and the bass solid.
        int velocity = isTop ? 86 : (isBass ? 76 : 66);
        velocity += static_cast<int>(jitter(family, variation, i) * 10.0) - 5;

        // Bass lands first; the right hand spreads by a few milliseconds.
        int onset = isBass ? 0 : 3 + static_cast<int>(jitter(variation, family, i * 7) * 14.0);

        v.notes[static_cast<std::size_t>(i)] = VoicingNote{interval, std::clamp(velocity, 1, 127), onset};
        ++i;
    }
    return v;
}

std::array<VoicingSet, numQualities> buildLibrary() {
    std::array<VoicingSet, numQualities> lib{};
    for (int f = 0; f < numQualities; ++f)
        for (int v = 0; v < kVariationsPerChord; ++v)
            lib[static_cast<std::size_t>(f)][static_cast<std::size_t>(v)] =
                humanise(kTemplates[static_cast<std::size_t>(f)][static_cast<std::size_t>(v)], f, v);
    return lib;
}

}  // namespace

const VoicingSet& voicingsFor(Quality quality) {
    static const std::array<VoicingSet, numQualities> library = buildLibrary();
    return library[static_cast<std::size_t>(quality)];
}

}  // namespace chordcore
