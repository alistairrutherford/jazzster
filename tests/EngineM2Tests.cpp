// M2 engine features: cascade direction and curve, mod-wheel variations, UI re-voicing, key mapping and learn mode.

#include <catch2/catch_test_macros.hpp>

#include "EngineTestHelpers.h"

#include <cmath>

using namespace chordcore;
using namespace testhelpers;

namespace {

constexpr int kSlot0 = ChordEngine::kFirstSlotNote;

void setParams(ChordEngine& engine, double cascadeMs, CascadeDirection direction, double curve = 0.0) {
    EngineParams p;
    p.cascadeMs = cascadeMs;
    p.humanize = 0.0;
    p.cascadeDirection = direction;
    p.cascadeCurve = curve;
    engine.setParams(p);
}

std::vector<Timed> noteOns(const std::vector<Timed>& events) {
    std::vector<Timed> ons;
    for (const auto& t : events)
        if (t.event.isNoteOn()) ons.push_back(t);
    return ons;
}

std::vector<MidiEvent> eventsOf(const std::vector<Timed>& timed) {
    std::vector<MidiEvent> e;
    for (const auto& t : timed) e.push_back(t.event);
    return e;
}

long ms(double milliseconds) { return std::lround(milliseconds * kRate / 1000.0); }

}  // namespace

// ---------------------------------------------------------------------------------------------- Cascade

TEST_CASE("Cascade down rolls from the top note to the bass") {
    ChordEngine engine;
    setup(engine);
    setParams(engine, 100.0, CascadeDirection::Down);
    const auto& chord = engine.palette().chord(0, 0);
    const int n = chord.numNotes;

    const auto ons = noteOns(runFor(engine, {MidiEvent::noteOn(0, 0, kSlot0, 100)}, 40));
    REQUIRE(static_cast<int>(ons.size()) == n);
    for (int i = 0; i < n; ++i) {
        CHECK(ons[i].event.data1 == chord.notes[n - 1 - i].pitch);
        CHECK(ons[i].time == ms(100.0 * i / (n - 1)));
    }
}

TEST_CASE("Cascade alternate strums up, then down, then up") {
    ChordEngine engine;
    setup(engine);
    setParams(engine, 50.0, CascadeDirection::Alternate);
    const auto& chord = engine.palette().chord(0, 0);
    const int bass = chord.notes[0].pitch;
    const int top = chord.notes[chord.numNotes - 1].pitch;

    const int block = 256;
    const auto timed = runFor(engine,
                              {MidiEvent::noteOn(0, 0, kSlot0, 100), MidiEvent::noteOff(block * 20, 0, kSlot0),
                               MidiEvent::noteOn(block * 21, 0, kSlot0, 100), MidiEvent::noteOff(block * 40, 0, kSlot0),
                               MidiEvent::noteOn(block * 41, 0, kSlot0, 100)},
                              60, block);
    auto firstOnAt = [&](long time) {
        for (const auto& t : timed)
            if (t.event.isNoteOn() && t.time == time) return static_cast<int>(t.event.data1);
        return -1;
    };
    CHECK(firstOnAt(0) == bass);
    CHECK(firstOnAt(block * 21) == top);
    CHECK(firstOnAt(block * 41) == bass);
}

TEST_CASE("Cascade curve bends the roll without changing its length") {
    const auto& chordFor = [](ChordEngine& e) -> const ResolvedChord& { return e.palette().chord(0, 0); };

    for (double curve : {-1.0, 0.0, 1.0}) {
        ChordEngine engine;
        setup(engine);
        setParams(engine, 100.0, CascadeDirection::Up, curve);
        const int n = chordFor(engine).numNotes;
        const auto ons = noteOns(runFor(engine, {MidiEvent::noteOn(0, 0, kSlot0, 100)}, 40));
        REQUIRE(static_cast<int>(ons.size()) == n);

        INFO("curve " << curve);
        CHECK(ons.front().time == 0);
        CHECK(ons.back().time == ms(100.0));
        const long linearSecond = ms(100.0 / (n - 1));
        if (curve > 0) CHECK(ons[1].time < linearSecond);  // starts tight, then slows down
        if (curve < 0) CHECK(ons[1].time > linearSecond);  // starts wide, then speeds up
        if (curve == 0) CHECK(ons[1].time == linearSecond);
        for (std::size_t i = 1; i < ons.size(); ++i) CHECK(ons[i].time >= ons[i - 1].time);
    }
}

// ---------------------------------------------------------------------------------------------- Variations

TEST_CASE("Mod wheel zones pick the variation of the next chord") {
    ChordEngine engine;
    setup(engine);
    const auto out = run(engine, {MidiEvent::controller(0, 0, 1, 100), MidiEvent::noteOn(1, 0, kSlot0 + 1, 100)});
    CHECK(engine.variation(1) == 3);
    CHECK(sounding(out) == pitchesOf(engine.palette().chord(1, 3)));

    bool passedThrough = false;
    for (const auto& e : out) passedThrough |= e.type() == 0xB0 && e.data1 == 1 && e.data2 == 100;
    CHECK(passedThrough);
}

TEST_CASE("Moving the mod wheel into a new zone re-voices a held chord") {
    ChordEngine engine;
    setup(engine);
    auto all = run(engine, {MidiEvent::noteOn(0, 0, kSlot0 + 1, 100)});

    const auto toZone1 = run(engine, {MidiEvent::controller(0, 0, 1, 40)});
    all.insert(all.end(), toZone1.begin(), toZone1.end());
    CHECK(engine.variation(1) == 1);
    CHECK(sounding(all) == pitchesOf(engine.palette().chord(1, 1)));

    // Moving within the same zone does nothing but pass the controller on.
    const auto sameZone = run(engine, {MidiEvent::controller(0, 0, 1, 45)});
    CHECK(sameZone.size() == 1);
    CHECK(onPitches(sameZone).empty());
}

TEST_CASE("Mod wheel can be turned off as a variation control") {
    ChordEngine engine;
    setup(engine);
    EngineParams p = engine.params();
    p.modWheelSelectsVariation = false;
    engine.setParams(p);

    const auto out = run(engine, {MidiEvent::controller(0, 0, 1, 127), MidiEvent::noteOn(1, 0, kSlot0 + 1, 100)});
    CHECK(engine.variation(1) == 0);
    CHECK(sounding(out) == pitchesOf(engine.palette().chord(1, 0)));
}

TEST_CASE("A variation key overrides the mod wheel until the wheel moves again") {
    ChordEngine engine;
    setup(engine);
    auto all = run(engine, {MidiEvent::controller(0, 0, 1, 127), MidiEvent::noteOn(1, 0, kSlot0 + 1, 100)});
    const auto pick = run(engine, {MidiEvent::noteOn(0, 0, ChordEngine::kFirstVariationNote + 0, 100)});
    all.insert(all.end(), pick.begin(), pick.end());
    CHECK(engine.variation(1) == 0);
    CHECK(sounding(all) == pitchesOf(engine.palette().chord(1, 0)));

    // Retriggering keeps the explicit pick.
    const auto again = run(engine, {MidiEvent::noteOff(0, 0, kSlot0 + 1), MidiEvent::noteOn(1, 0, kSlot0 + 1, 100)});
    all.insert(all.end(), again.begin(), again.end());
    CHECK(engine.variation(1) == 0);
}

TEST_CASE("A variation requested from the UI re-voices the held chord on the next block") {
    ChordEngine engine;
    setup(engine);
    auto all = run(engine, {MidiEvent::noteOn(0, 0, kSlot0 + 2, 100)});
    engine.requestVariation(2, 3);
    const auto next = run(engine, {});
    all.insert(all.end(), next.begin(), next.end());
    CHECK(sounding(all) == pitchesOf(engine.palette().chord(2, 3)));

    // A request for a slot that is not held only changes the stored variation.
    engine.requestVariation(5, 2);
    CHECK(run(engine, {}).empty());
    CHECK(engine.variation(5) == 2);
}

// ---------------------------------------------------------------------------------------------- Mapping

TEST_CASE("Learn mode assigns the next key to a slot, silently") {
    ChordEngine engine;
    setup(engine);
    const int oldNote = engine.slotNote(3);

    engine.armLearn(3);
    CHECK(engine.learnSlot() == 3);
    CHECK(run(engine, {MidiEvent::noteOn(0, 0, 72, 100)}).empty());
    CHECK(engine.learnSlot() == -1);
    CHECK(engine.slotNote(3) == 72);
    CHECK(engine.slotForNote(72) == 3);
    CHECK(engine.slotForNote(oldNote) == -1);

    // Releasing the learning key is silent too; the next press plays the chord.
    CHECK(run(engine, {MidiEvent::noteOff(0, 0, 72)}).empty());
    const auto play = run(engine, {MidiEvent::noteOn(0, 0, 72, 100)});
    CHECK(sounding(play) == pitchesOf(engine.palette().chord(3, 0)));

    // The freed key now plays the piano directly.
    const auto direct = run(engine, {MidiEvent::noteOn(0, 0, oldNote, 100)});
    CHECK(onPitches(direct) == std::vector<int>{oldNote});
}

TEST_CASE("Assigning a key that another slot uses swaps the two") {
    ChordEngine engine;
    setup(engine);
    engine.setSlotNote(0, kSlot0 + 1);
    CHECK(engine.slotNote(0) == kSlot0 + 1);
    CHECK(engine.slotNote(1) == kSlot0);
}

TEST_CASE("Layouts move all slot and variation keys") {
    ChordEngine engine;
    setup(engine);
    engine.setLayout(48);
    CHECK(engine.slotForNote(48) == 0);
    CHECK(engine.slotForNote(69) == 21);
    CHECK(engine.slotForNote(36) == -1);
    CHECK(engine.variationForNote(70) == 0);
    CHECK(engine.variationForNote(73) == 3);
    CHECK(engine.variationForNote(58) == -1);

    const auto direct = run(engine, {MidiEvent::noteOn(0, 0, 36, 100)});
    CHECK(onPitches(direct) == std::vector<int>{36});
}

TEST_CASE("A slot key always wins over a variation key") {
    ChordEngine engine;
    setup(engine);
    engine.setSlotNote(0, ChordEngine::kFirstVariationNote);
    CHECK(engine.variationForNote(ChordEngine::kFirstVariationNote) == -1);
    CHECK(engine.slotForNote(ChordEngine::kFirstVariationNote) == 0);
}

TEST_CASE("Remapping while a chord is held still releases it") {
    ChordEngine engine;
    setup(engine);
    auto all = run(engine, {MidiEvent::noteOn(0, 0, kSlot0, 100)});
    engine.setSlotNote(0, 80);
    const auto off = run(engine, {MidiEvent::noteOff(0, 0, kSlot0)});
    all.insert(all.end(), off.begin(), off.end());
    CHECK(netSounding(all).empty());
    CHECK_FALSE(engine.isSlotHeld(0));
}
