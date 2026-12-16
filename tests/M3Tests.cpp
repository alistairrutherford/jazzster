// M3 core features: voicing library, editable palette, voice leading, key-change suggestions,
// triple-buffered palette hand-off and per-slot expression.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "EngineTestHelpers.h"
#include "chordcore/Modulation.h"

#include <cmath>
#include <string>

using namespace chordcore;
using namespace testhelpers;

namespace {

double meanPitch(const ResolvedChord& c) {
    double sum = 0;
    for (int i = 0; i < c.numNotes; ++i) sum += c.notes[static_cast<std::size_t>(i)].pitch;
    return c.numNotes > 0 ? sum / c.numNotes : 0.0;
}

Voicing makeVoicing(const char* name, std::initializer_list<int> intervals) {
    Voicing v;
    copyText(v.name, name);
    for (int interval : intervals) v.notes[static_cast<std::size_t>(v.numNotes++)] = {interval, 80, 0};
    return v;
}

}  // namespace

// ---------------------------------------------------------------------------------------------- Library

TEST_CASE("The built-in library is complete with four voicings per family") {
    const auto& lib = VoicingLibrary::builtIn();
    CHECK(lib.isComplete());
    CHECK(lib.totalVoicings() == numQualities * kVariationsPerChord);
    for (int q = 0; q < numQualities; ++q) CHECK(lib.family(static_cast<Quality>(q)).size() == 4);
}

TEST_CASE("Family keys round-trip") {
    for (int q = 0; q < numQualities; ++q) {
        Quality parsed{};
        REQUIRE(qualityFromKey(qualityKey(static_cast<Quality>(q)), parsed));
        CHECK(parsed == static_cast<Quality>(q));
        CHECK(std::string(qualityDisplayName(static_cast<Quality>(q))).size() > 3);
    }
    Quality unused{};
    CHECK_FALSE(qualityFromKey("dim9", unused));
}

TEST_CASE("Added voicings are sorted, de-duplicated and clamped") {
    VoicingLibrary lib;
    Voicing v = makeVoicing("Test", {16, 0, 7, 7, 200});
    v.notes[0].velocity = 300;
    lib.add(Quality::Maj7, v);
    const auto& added = lib.family(Quality::Maj7).front();
    REQUIRE(added.numNotes == 4);
    CHECK(added.notes[0].interval == 0);
    CHECK(added.notes[1].interval == 7);
    CHECK(added.notes[2].interval == 16);
    CHECK(added.notes[3].interval == 60);  // clamped from 200
    CHECK(added.notes[2].velocity == 127);  // the 16 that had velocity 300

    lib.add(Quality::Min7, Voicing{});  // empty voicings are ignored
    CHECK(lib.family(Quality::Min7).empty());
}

TEST_CASE("Voicing lookup wraps, and missing families fall back to the built-in set") {
    VoicingLibrary lib;
    lib.add(Quality::Maj7, makeVoicing("A", {0, 4, 11}));
    lib.add(Quality::Maj7, makeVoicing("B", {0, 11, 16}));
    CHECK(std::string(lib.voicing(Quality::Maj7, 2).name.data()) == "A");
    CHECK(std::string(lib.voicing(Quality::Maj7, 3).name.data()) == "B");
    CHECK(std::string(lib.voicing(Quality::Maj7, -1).name.data()) == "B");

    CHECK_FALSE(lib.isComplete());
    lib.fillMissingFromBuiltIn();
    CHECK(lib.isComplete());
    CHECK(lib.family(Quality::Maj7).size() == 2);  // existing families are kept
    CHECK(lib.family(Quality::Dom13).size() == 4);
}

// ---------------------------------------------------------------------------------------------- Labels

TEST_CASE("Generated labels follow chord quality and alteration") {
    CHECK(romanLabel({0, 0}, Quality::Maj7) == "I");
    CHECK(romanLabel({1, 0}, Quality::Min7) == "ii");
    CHECK(romanLabel({4, 0}, Quality::Dom13) == "V");
    CHECK(romanLabel({4, 0}, Quality::Sus) == "Vsus");
    CHECK(romanLabel({6, 0}, Quality::Min7b5) == "vii\xC3\xB8");
    CHECK(romanLabel({2, -1}, Quality::Maj7) == "bIII");
    CHECK(romanLabel({1, 0}, Quality::Dom9) == "II7");
    CHECK(romanLabel({3, 1}, Quality::Min7b5) == "#iv\xC3\xB8");
}

TEST_CASE("Slots are coloured by their role in the key") {
    CHECK(classifySlot({1, 0}, Quality::Min7) == SlotGroup::Diatonic);
    CHECK(classifySlot({4, 0}, Quality::Dom13) == SlotGroup::Diatonic);
    CHECK(classifySlot({0, 0}, Quality::SixNine) == SlotGroup::Colour);
    CHECK(classifySlot({4, 0}, Quality::Sus) == SlotGroup::Colour);
    CHECK(classifySlot({3, 0}, Quality::Min7) == SlotGroup::Colour);  // minor iv
    CHECK(classifySlot({5, -1}, Quality::Maj7) == SlotGroup::Borrowed);
    CHECK(classifySlot({1, 0}, Quality::Dom9) == SlotGroup::Secondary);
    CHECK(classifySlot({1, -1}, Quality::Dom9) == SlotGroup::Secondary);  // tritone sub
}

TEST_CASE("The standard layout matches the M1/M2 palette") {
    const auto& layout = PaletteLayout::standard();
    CHECK(layout.slots[0].labelText() == "I");
    CHECK(layout.slots[9].labelText() == "bVII");
    CHECK(layout.slots[9].group == SlotGroup::Borrowed);
    CHECK(layout.slots[21].labelText() == "subV");
    for (const auto& s : layout.slots) {
        CHECK_FALSE(s.empty);
        CHECK(s.voicingIndex == std::array<int, 4>{0, 1, 2, 3});
        CHECK(s.octaveShift == 0);
    }
}

// ---------------------------------------------------------------------------------------------- Palette editing

TEST_CASE("Editing a slot changes what it plays") {
    PaletteLayout layout = PaletteLayout::standard();
    layout.slots[3] = makeSlot({5, -1}, Quality::Maj7);  // IV -> bVI
    Palette palette(layout, VoicingLibrary::builtIn(), 0);
    CHECK(palette.chordName(3, 0) == "Ab Major 9");
    CHECK(palette.slotDef(3).labelText() == "bVI");
    CHECK(palette.slotDef(3).group == SlotGroup::Borrowed);
}

TEST_CASE("Empty slots have no notes and no name") {
    PaletteLayout layout = PaletteLayout::standard();
    layout.slots[5].empty = true;
    Palette palette(layout, VoicingLibrary::builtIn(), 0);
    CHECK(palette.isEmpty(5));
    CHECK(palette.chord(5, 0).numNotes == 0);
    CHECK(palette.chordName(5, 0).empty());
}

TEST_CASE("Octave shift moves a slot's register by an octave") {
    PaletteLayout layout = PaletteLayout::standard();
    layout.slots[0].octaveShift = 1;
    const Palette shifted(layout, VoicingLibrary::builtIn(), 0);
    const Palette normal(0);
    for (int v = 0; v < kVariationsPerChord; ++v)
        CHECK_THAT(meanPitch(shifted.chord(0, v)) - meanPitch(normal.chord(0, v)), Catch::Matchers::WithinAbs(12.0, 0.01));
}

TEST_CASE("Voicing choice picks which library voicing each variation uses") {
    PaletteLayout layout = PaletteLayout::standard();
    layout.slots[0].voicingIndex = {3, 3, 0, 1};
    const Palette palette(layout, VoicingLibrary::builtIn(), 0);
    const auto& maj7 = VoicingLibrary::builtIn().family(Quality::Maj7);
    CHECK(std::string(palette.chord(0, 0).name.data()) == maj7[3].name.data());
    CHECK(std::string(palette.chord(0, 0).style.data()) == maj7[3].style.data());
    CHECK(pitchesOf(palette.chord(0, 0)) == pitchesOf(palette.chord(0, 1)));
}

TEST_CASE("A palette can use another voicing library") {
    VoicingLibrary lib;
    lib.add(Quality::Maj7, makeVoicing("Recorded", {0, 4, 11, 14}));
    lib.fillMissingFromBuiltIn();
    const Palette palette(PaletteLayout::standard(), lib, 0);
    CHECK(palette.chordName(0, 2) == "C Recorded");
    CHECK(pitchesOf(palette.chord(0, 0)) == pitchesOf(palette.chord(0, 3)));
}

TEST_CASE("Changing key keeps edits") {
    PaletteLayout layout = PaletteLayout::standard();
    layout.slots[3] = makeSlot({5, -1}, Quality::Maj7);
    Palette palette(layout, VoicingLibrary::builtIn(), 0);
    palette.setKey(7);  // G major
    CHECK(palette.chordName(3, 0) == "Eb Major 9");
}

// ---------------------------------------------------------------------------------------------- Voice leading

TEST_CASE("Voice-leading distance measures how far the hands move") {
    const Palette palette(0);
    const auto& c = palette.chord(0, 0);
    CHECK(voiceLeadingDistance(c, c) == 0.0);

    ResolvedChord up = c;
    for (int i = 0; i < up.numNotes; ++i) up.notes[static_cast<std::size_t>(i)].pitch += 1;
    CHECK_THAT(voiceLeadingDistance(c, up), Catch::Matchers::WithinAbs(1.0, 1e-9));
    CHECK(voiceLeadingDistance(c, ResolvedChord{}) == 0.0);
}

TEST_CASE("Palette chords stay close together, so any order sounds smooth") {
    for (int key = 0; key < Key::numKeys; ++key) {
        const Palette palette(key);
        double total = 0.0, worst = 0.0;
        int pairs = 0;
        for (int a = 0; a < kNumSlots; ++a)
            for (int b = 0; b < kNumSlots; ++b) {
                if (a == b) continue;
                for (int v = 0; v < kVariationsPerChord; ++v) {
                    const double d = voiceLeadingDistance(palette.chord(a, v), palette.chord(b, v));
                    total += d;
                    worst = std::max(worst, d);
                    ++pairs;
                }
            }
        INFO("key " << key << " mean " << total / pairs << " worst " << worst);
        CHECK(total / pairs < 3.0);
        CHECK(worst < 7.0);
    }
}

// ---------------------------------------------------------------------------------------------- Modulation

TEST_CASE("Circle-of-fifths distance") {
    CHECK(fifthsDistance(0, 0) == 0);
    CHECK(fifthsDistance(0, 7) == 1);
    CHECK(fifthsDistance(0, 5) == 1);
    CHECK(fifthsDistance(0, 2) == 2);
    CHECK(fifthsDistance(0, 6) == 6);
    CHECK(fifthsDistance(8, 3) == 1);
}

TEST_CASE("A minor 7 chord suggests the keys it pivots into") {
    std::array<ModulationSuggestion, kMaxModulationSuggestions> out{};
    const int n = suggestModulations(0, 2, Quality::Min7, out);  // Dm7 in C
    REQUIRE(n == 2);
    CHECK(out[0].keyName() == "F Major");
    CHECK(out[0].roleLabel() == "vi");
    CHECK(out[0].kind == ModulationKind::Pivot);
    CHECK(out[1].keyName() == "Bb Major");
    CHECK(out[1].roleLabel() == "iii");
    CHECK(out[0].description() == "Pivot: this chord is vi in F Major");
}

TEST_CASE("A secondary dominant suggests resolving to its key first") {
    std::array<ModulationSuggestion, kMaxModulationSuggestions> out{};
    const int n = suggestModulations(0, 4, Quality::Dom7Alt, out);  // E7alt in C
    REQUIRE(n == 2);
    CHECK(out[0].keyName() == "A Major");
    CHECK(out[0].kind == ModulationKind::Resolution);
    CHECK(out[0].roleLabel() == "V");
    CHECK(out[1].keyName() == "Eb Major");
    CHECK(out[1].kind == ModulationKind::TritoneSub);
}

TEST_CASE("A borrowed chord suggests the nearest keys it belongs to") {
    std::array<ModulationSuggestion, kMaxModulationSuggestions> out{};
    const int n = suggestModulations(0, 8, Quality::Maj7, out);  // Abmaj7 (bVI) in C
    REQUIRE(n == 2);
    CHECK(out[0].keyName() == "Eb Major");
    CHECK(out[0].roleLabel() == "IV");
    CHECK(out[1].keyName() == "Ab Major");
    CHECK(out[1].roleLabel() == "I");
}

TEST_CASE("Suggestions never include the current key and never repeat a key") {
    for (int key = 0; key < 12; ++key)
        for (int root = 0; root < 12; ++root)
            for (int q = 0; q < numQualities; ++q) {
                std::array<ModulationSuggestion, kMaxModulationSuggestions> out{};
                const int n = suggestModulations(key, root, static_cast<Quality>(q), out);
                for (int i = 0; i < n; ++i) {
                    CHECK(out[static_cast<std::size_t>(i)].keyIndex != key);
                    for (int j = 0; j < i; ++j)
                        CHECK(out[static_cast<std::size_t>(i)].keyIndex != out[static_cast<std::size_t>(j)].keyIndex);
                }
            }
}

// ---------------------------------------------------------------------------------------------- Triple buffer

TEST_CASE("Triple buffer hands over the newest value only") {
    TripleBuffer<int> tb;
    CHECK_FALSE(tb.consume());

    tb.back() = 1;
    tb.publish();
    tb.back() = 2;
    tb.publish();
    REQUIRE(tb.consume());
    CHECK(tb.front() == 2);
    CHECK_FALSE(tb.consume());

    tb.front() = 99;  // the reader may change its copy
    tb.back() = 3;
    tb.publish();
    REQUIRE(tb.consume());
    CHECK(tb.front() == 3);
}

// ---------------------------------------------------------------------------------------------- Engine

TEST_CASE("A new palette is adopted at the next block, in the engine's key") {
    ChordEngine engine;
    setup(engine);
    engine.setKey(7);

    PaletteLayout layout = PaletteLayout::standard();
    layout.slots[0] = makeSlot({5, -1}, Quality::Maj7);
    engine.setPalette(Palette(layout, VoicingLibrary::builtIn(), 0));  // built in C, engine is in G

    const auto out = run(engine, {MidiEvent::noteOn(0, 0, ChordEngine::kFirstSlotNote, 100)});
    CHECK(engine.palette().keyIndex() == 7);
    CHECK(engine.palette().chordName(0, 0) == "Eb Major 9");
    CHECK(sounding(out) == pitchesOf(engine.palette().chord(0, 0)));
}

TEST_CASE("Empty pads are silent") {
    ChordEngine engine;
    setup(engine);
    PaletteLayout layout = PaletteLayout::standard();
    layout.slots[2].empty = true;
    engine.setPalette(Palette(layout, VoicingLibrary::builtIn(), 0));
    CHECK(run(engine, {MidiEvent::noteOn(0, 0, ChordEngine::kFirstSlotNote + 2, 100)}).empty());
    CHECK(run(engine, {MidiEvent::noteOff(0, 0, ChordEngine::kFirstSlotNote + 2)}).empty());
    CHECK_FALSE(engine.isSlotHeld(2));
}

TEST_CASE("Per-slot velocity scales how loud a chord plays") {
    ChordEngine engine;
    setup(engine);
    const auto normal = run(engine, {MidiEvent::noteOn(0, 0, ChordEngine::kFirstSlotNote, 100)});
    run(engine, {MidiEvent::noteOff(0, 0, ChordEngine::kFirstSlotNote)});

    PaletteLayout layout = PaletteLayout::standard();
    layout.slots[0].velocityPercent = 50;
    engine.setPalette(Palette(layout, VoicingLibrary::builtIn(), 0));
    const auto soft = run(engine, {MidiEvent::noteOn(0, 0, ChordEngine::kFirstSlotNote, 100)});

    REQUIRE(soft.size() == normal.size());
    for (std::size_t i = 0; i < soft.size(); ++i)
        CHECK(std::abs(soft[i].data2 - normal[i].data2 / 2.0) <= 1.0);
}

TEST_CASE("Replacing the palette while a chord is held still releases it") {
    ChordEngine engine;
    setup(engine);
    auto all = run(engine, {MidiEvent::noteOn(0, 0, ChordEngine::kFirstSlotNote, 100)});
    PaletteLayout layout = PaletteLayout::standard();
    layout.slots[0].empty = true;
    engine.setPalette(Palette(layout, VoicingLibrary::builtIn(), 0));
    const auto off = run(engine, {MidiEvent::noteOff(0, 0, ChordEngine::kFirstSlotNote)});
    all.insert(all.end(), off.begin(), off.end());
    CHECK(netSounding(all).empty());
}

TEST_CASE("Empty slots compare equal whatever they held before") {
    SlotDef a = PaletteLayout::standard().slots[0];
    SlotDef b = PaletteLayout::standard().slots[5];
    a.empty = true;
    b.empty = true;
    CHECK(a == b);
    CHECK_FALSE(a == PaletteLayout::standard().slots[0]);
    CHECK(PaletteLayout::standard().slots[0] == PaletteLayout::standard().slots[0]);
    CHECK_FALSE(PaletteLayout::standard().slots[0] == PaletteLayout::standard().slots[11]);
}
