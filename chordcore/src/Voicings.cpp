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
    copyText(v.name, t.name);
    copyText(v.style, t.style);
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

struct QualityInfo {
    Quality quality;
    const char* key;
    const char* display;
};

constexpr std::array<QualityInfo, numQualities> kQualityInfo{{
    {Quality::Maj7, "maj7", "Major 7"},
    {Quality::SixNine, "6/9", "Major 6/9"},
    {Quality::Maj7Sharp11, "maj7#11", "Major 7 #11 (Lydian)"},
    {Quality::Min7, "m7", "Minor 7"},
    {Quality::Min11, "m11", "Minor 11"},
    {Quality::Dom9, "9", "Dominant 9"},
    {Quality::Dom13, "13", "Dominant 13"},
    {Quality::Dom7b9, "7b9", "Dominant 7 b9"},
    {Quality::Dom7Alt, "7alt", "Dominant 7 altered"},
    {Quality::Sus, "sus", "Suspended (9sus4)"},
    {Quality::Min7b5, "m7b5", "Half-diminished (m7b5)"},
}};

}  // namespace

void Voicing::normalise() {
    numNotes = std::clamp(numNotes, 0, kMaxVoicingNotes);
    std::sort(notes.begin(), notes.begin() + numNotes,
              [](const VoicingNote& a, const VoicingNote& b) { return a.interval < b.interval; });
    int kept = 0;
    for (int i = 0; i < numNotes; ++i) {
        VoicingNote n = notes[static_cast<std::size_t>(i)];
        if (kept > 0 && notes[static_cast<std::size_t>(kept - 1)].interval == n.interval) continue;
        n.interval = std::clamp(n.interval, -24, 60);
        n.velocity = std::clamp(n.velocity, 1, 127);
        n.onsetMs = std::clamp(n.onsetMs, 0, 100);
        notes[static_cast<std::size_t>(kept++)] = n;
    }
    numNotes = kept;
    name.back() = '\0';
    style.back() = '\0';
}

const char* qualityKey(Quality q) { return kQualityInfo[static_cast<std::size_t>(q)].key; }

const char* qualityDisplayName(Quality q) { return kQualityInfo[static_cast<std::size_t>(q)].display; }

bool qualityFromKey(std::string_view key, Quality& out) {
    for (const auto& info : kQualityInfo)
        if (key == info.key) {
            out = info.quality;
            return true;
        }
    return false;
}

const VoicingLibrary& VoicingLibrary::builtIn() {
    static const VoicingLibrary library = [] {
        VoicingLibrary lib;
        for (int f = 0; f < numQualities; ++f)
            for (int v = 0; v < kVariationsPerChord; ++v)
                lib.add(static_cast<Quality>(f),
                        humanise(kTemplates[static_cast<std::size_t>(f)][static_cast<std::size_t>(v)], f, v));
        return lib;
    }();
    return library;
}

const Voicing& VoicingLibrary::voicing(Quality q, int index) const {
    const auto& fam = family(q);
    const int size = static_cast<int>(fam.size());
    return fam[static_cast<std::size_t>(((index % size) + size) % size)];
}

void VoicingLibrary::add(Quality q, Voicing v) {
    v.normalise();
    if (v.numNotes > 0) families_[static_cast<std::size_t>(q)].push_back(v);
}

void VoicingLibrary::fillMissingFromBuiltIn() {
    for (int f = 0; f < numQualities; ++f) {
        auto& fam = families_[static_cast<std::size_t>(f)];
        if (fam.empty()) fam = builtIn().family(static_cast<Quality>(f));
    }
}

bool VoicingLibrary::isComplete() const {
    for (const auto& fam : families_)
        if (fam.empty()) return false;
    return true;
}

int VoicingLibrary::totalVoicings() const {
    int total = 0;
    for (const auto& fam : families_) total += static_cast<int>(fam.size());
    return total;
}

}  // namespace chordcore
