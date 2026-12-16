#include "EngineTestHelpers.h"

#include <catch2/catch_test_macros.hpp>

using namespace chordcore;
using namespace testhelpers;

namespace {
std::vector<MidiEvent> both(std::vector<MidiEvent> a, const std::vector<MidiEvent>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}
std::vector<MidiEvent> events(const std::vector<Timed>& timed) {
    std::vector<MidiEvent> out;
    for (const auto& t : timed) out.push_back(t.event);
    return out;
}
}  // namespace

TEST_CASE("A passed-through note still ends if its key becomes a chord key while held") {
    ChordEngine engine;
    setup(engine);
    const int key = 70;  // a melody note in the default map
    REQUIRE(engine.slotForNote(key) < 0);

    const auto on = run(engine, {MidiEvent::noteOn(0, 0, key, 100)});
    CHECK(netSounding(on).count(key) == 1);

    engine.setSlotNote(3, key);  // remapped while held
    const auto off = run(engine, {MidiEvent::noteOff(0, 0, key)});
    CHECK(sounding(both(on, off)).empty());
}

TEST_CASE("A chord key that becomes a melody key while held releases its chord, not a stray note") {
    ChordEngine engine;
    setup(engine);
    const int key = ChordEngine::kFirstSlotNote;
    const auto on = events(runFor(engine, {MidiEvent::noteOn(0, 0, key, 100)}, 10));
    REQUIRE_FALSE(sounding(on).empty());
    engine.setLayout(60);  // the chords move away; this key now plays itself
    REQUIRE(engine.slotForNote(key) < 0);
    const auto off = events(runFor(engine, {MidiEvent::noteOff(0, 0, key)}, 10));
    CHECK(sounding(both(on, off)).empty());
}

TEST_CASE("A variation key released after it became a melody key sends nothing") {
    ChordEngine engine;
    setup(engine);
    const int key = ChordEngine::kFirstVariationNote;
    run(engine, {MidiEvent::noteOn(0, 0, key, 100)});
    engine.setVariationBaseNote(100);
    const auto off = run(engine, {MidiEvent::noteOff(0, 0, key)});
    CHECK(off.empty());
}

TEST_CASE("Pass-through notes are tracked per channel") {
    ChordEngine engine;
    setup(engine);
    const auto events = run(engine, {MidiEvent::noteOn(0, 0, 70, 100), MidiEvent::noteOn(1, 1, 70, 100),
                                     MidiEvent::noteOff(2, 1, 70), MidiEvent::noteOff(3, 1, 70)});
    // Channel 2's note ends once; the second note-off on channel 2 has nothing to end; channel 1's note keeps sounding.
    int offsOnCh1 = 0, offsOnCh2 = 0;
    for (const auto& e : events) {
        if (e.isNoteOff() && e.channel() == 0) ++offsOnCh1;
        if (e.isNoteOff() && e.channel() == 1) ++offsOnCh2;
    }
    CHECK(offsOnCh1 == 0);
    CHECK(offsOnCh2 == 1);
}

TEST_CASE("A key pressed twice ends its first role, so one note-off ends everything") {
    // The same key held from the UI (a chord), remapped, then pressed by the host (now a melody note).
    ChordEngine engine;
    setup(engine);
    const int key = ChordEngine::kFirstSlotNote;
    const auto chord = events(runFor(engine, {MidiEvent::noteOn(0, 0, key, 100)}, 10));
    engine.setLayout(60);
    const auto again = run(engine, {MidiEvent::noteOn(0, 0, key, 100)});
    const auto off = run(engine, {MidiEvent::noteOff(0, 0, key)});  // the other note-off never comes
    CHECK(sounding(both(both(chord, again), off)).empty());
}

TEST_CASE("A melody note pressed twice is retriggered, not stacked") {
    ChordEngine engine;
    setup(engine);
    const auto out = run(engine, {MidiEvent::noteOn(0, 0, 70, 100), MidiEvent::noteOn(1, 0, 70, 90), MidiEvent::noteOff(2, 0, 70)});
    CHECK(sounding(out).empty());
    CHECK(run(engine, {MidiEvent::noteOff(0, 0, 70)}).empty());
}
