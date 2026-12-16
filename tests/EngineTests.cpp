#include <catch2/catch_test_macros.hpp>

#include "chordcore/ChordEngine.h"

#include <cmath>
#include <map>
#include <vector>

using namespace chordcore;

namespace {

constexpr double kRate = 48000.0;

void setup(ChordEngine& engine, double cascadeMs = 0.0, double humanize = 0.0, double sensitivity = 1.0) {
    engine.prepare(kRate);
    engine.setKey(0);
    engine.setParams({cascadeMs, humanize, sensitivity});
}

std::vector<MidiEvent> run(ChordEngine& engine, std::vector<MidiEvent> input, int numSamples = 512) {
    EventList out;
    engine.process(input.data(), static_cast<int>(input.size()), numSamples, out);
    return {out.begin(), out.end()};
}

std::vector<int> onPitches(const std::vector<MidiEvent>& events) {
    std::vector<int> p;
    for (const auto& e : events)
        if (e.isNoteOn()) p.push_back(e.data1);
    return p;
}

/** Net sounding notes after a stream of events: +1 per on, -1 per off. */
std::map<int, int> netSounding(const std::vector<MidiEvent>& events) {
    std::map<int, int> net;
    for (const auto& e : events) {
        if (e.isNoteOn()) ++net[e.data1];
        if (e.isNoteOff()) --net[e.data1];
    }
    std::erase_if(net, [](const auto& kv) { return kv.second == 0; });
    return net;
}

}  // namespace

TEST_CASE("One key plays the whole chord as a block") {
    ChordEngine engine; setup(engine, 0.0);
    const auto out = run(engine, {MidiEvent::noteOn(10, 0, ChordEngine::kFirstSlotNote, 100)});

    const auto& expected = engine.palette().chord(0, 0);
    REQUIRE(static_cast<int>(out.size()) == expected.numNotes);
    for (int i = 0; i < expected.numNotes; ++i) {
        CHECK(out[i].isNoteOn());
        CHECK(out[i].samplePos == 10);
        CHECK(out[i].data1 == expected.notes[i].pitch);
    }
    CHECK(engine.currentSlot() == 0);
    CHECK(engine.isSlotHeld(0));
}

TEST_CASE("Releasing the key ends exactly the chord's notes") {
    ChordEngine engine; setup(engine, 0.0);
    auto all = run(engine, {MidiEvent::noteOn(0, 0, 40, 90)});
    const auto off = run(engine, {MidiEvent::noteOff(5, 0, 40)});
    all.insert(all.end(), off.begin(), off.end());

    CHECK(netSounding(all).empty());
    for (const auto& e : off) CHECK(e.samplePos == 5);
    CHECK_FALSE(engine.isSlotHeld(40 - ChordEngine::kFirstSlotNote));
}

TEST_CASE("Note-on with velocity 0 counts as a release") {
    ChordEngine engine; setup(engine, 0.0);
    auto all = run(engine, {MidiEvent::noteOn(0, 0, 40, 90)});
    const auto off = run(engine, {MidiEvent{0, 0x90, 40, 0}});
    all.insert(all.end(), off.begin(), off.end());
    CHECK(netSounding(all).empty());
}

TEST_CASE("Cascade rolls the notes from low to high across blocks") {
    const double cascadeMs = 100.0;
    ChordEngine engine; setup(engine, cascadeMs);
    const auto& chord = engine.palette().chord(0, 0);
    const int n = chord.numNotes;

    std::vector<MidiEvent> all;
    std::vector<long> absoluteTimes;
    const int block = 256;
    long blockStart = 0;
    for (int b = 0; b < 40; ++b) {
        std::vector<MidiEvent> in;
        if (b == 0) in.push_back(MidiEvent::noteOn(0, 0, ChordEngine::kFirstSlotNote, 100));
        for (const auto& e : run(engine, in, block)) {
            all.push_back(e);
            absoluteTimes.push_back(blockStart + e.samplePos);
        }
        blockStart += block;
    }

    REQUIRE(static_cast<int>(all.size()) == n);
    for (int i = 0; i < n; ++i) {
        CHECK(all[i].data1 == chord.notes[i].pitch);
        const long expected = std::lround(cascadeMs * i / (n - 1) * kRate / 1000.0);
        CHECK(absoluteTimes[i] == expected);
    }
}

TEST_CASE("Releasing during a cascade cancels notes that have not started") {
    ChordEngine engine; setup(engine, 500.0);
    auto all = run(engine, {MidiEvent::noteOn(0, 0, ChordEngine::kFirstSlotNote, 100)}, 128);
    CHECK(onPitches(all).size() == 1);  // only the bass so far

    const auto release = run(engine, {MidiEvent::noteOff(0, 0, ChordEngine::kFirstSlotNote)}, 128);
    all.insert(all.end(), release.begin(), release.end());
    for (int b = 0; b < 400; ++b) {
        const auto later = run(engine, {}, 512);
        all.insert(all.end(), later.begin(), later.end());
    }
    CHECK(onPitches(all).size() == 1);
    CHECK(netSounding(all).empty());
}

TEST_CASE("Velocity follows how hard the key is played") {
    ChordEngine engine; setup(engine, 0.0, 0.0, 1.0);
    const auto soft = run(engine, {MidiEvent::noteOn(0, 0, 36, 40)});
    run(engine, {MidiEvent::noteOff(0, 0, 36)});
    const auto hard = run(engine, {MidiEvent::noteOn(0, 0, 36, 127)});
    REQUIRE(!soft.empty());
    REQUIRE(soft.size() == hard.size());
    for (std::size_t i = 0; i < soft.size(); ++i) CHECK(soft[i].data2 < hard[i].data2);

    ChordEngine flat; setup(flat, 0.0, 0.0, 0.0);
    const auto a = run(flat, {MidiEvent::noteOn(0, 0, 36, 10)});
    run(flat, {MidiEvent::noteOff(0, 0, 36)});
    const auto b = run(flat, {MidiEvent::noteOn(0, 0, 36, 127)});
    for (std::size_t i = 0; i < a.size(); ++i) CHECK(a[i].data2 == b[i].data2);
}

TEST_CASE("Humanize adds the performed timing offsets") {
    ChordEngine engine; setup(engine, 0.0, 1.0);
    std::vector<MidiEvent> all;
    for (int b = 0; b < 10; ++b) {
        std::vector<MidiEvent> in;
        if (b == 0) in.push_back(MidiEvent::noteOn(0, 0, 36, 100));
        const auto out = run(engine, in, 512);
        all.insert(all.end(), out.begin(), out.end());
    }
    const auto& chord = engine.palette().chord(0, 0);
    REQUIRE(static_cast<int>(all.size()) == chord.numNotes);
    CHECK(all[0].samplePos == 0);  // bass on the beat
    bool anyLate = false;
    for (int i = 1; i < chord.numNotes; ++i) anyLate |= chord.notes[i].onsetMs > 0;
    CHECK(anyLate);
}

TEST_CASE("Variation keys choose and re-voice the current chord") {
    ChordEngine engine; setup(engine, 0.0);
    auto all = run(engine, {MidiEvent::noteOn(0, 0, 37, 100)});  // slot 1 (ii)
    CHECK(engine.variation(1) == 0);

    const auto revoice = run(engine, {MidiEvent::noteOn(4, 0, ChordEngine::kFirstVariationNote + 2, 100)});
    all.insert(all.end(), revoice.begin(), revoice.end());
    CHECK(engine.variation(1) == 2);

    std::vector<int> expected;
    const auto& v2 = engine.palette().chord(1, 2);
    for (int i = 0; i < v2.numNotes; ++i) expected.push_back(v2.notes[i].pitch);
    std::vector<int> sounding;
    for (const auto& [pitch, count] : netSounding(all)) {
        CHECK(count == 1);
        sounding.push_back(pitch);
    }
    CHECK(sounding == expected);

    // Releasing the variation key does nothing; releasing the chord key ends the new voicing.
    const auto end = run(engine, {MidiEvent::noteOff(0, 0, ChordEngine::kFirstVariationNote + 2),
                                  MidiEvent::noteOff(1, 0, 37)});
    all.insert(all.end(), end.begin(), end.end());
    CHECK(netSounding(all).empty());
}

TEST_CASE("Overlapping chords that share a pitch keep it until both are released") {
    ChordEngine engine; setup(engine, 0.0);
    const auto& c1 = engine.palette().chord(0, 0);
    // Find a slot that shares at least one pitch with slot 0.
    int other = -1;
    int shared = -1;
    for (int s = 1; s < kNumSlots && other < 0; ++s) {
        const auto& c = engine.palette().chord(s, 0);
        for (int i = 0; i < c1.numNotes && other < 0; ++i)
            for (int j = 0; j < c.numNotes; ++j)
                if (c1.notes[i].pitch == c.notes[j].pitch) {
                    other = s;
                    shared = c.notes[j].pitch;
                }
    }
    REQUIRE(other > 0);

    auto all = run(engine, {MidiEvent::noteOn(0, 0, 36, 100), MidiEvent::noteOn(1, 0, 36 + other, 100)});
    const auto release1 = run(engine, {MidiEvent::noteOff(0, 0, 36)});
    for (const auto& e : release1) CHECK_FALSE((e.isNoteOff() && e.data1 == shared));
    all.insert(all.end(), release1.begin(), release1.end());

    const auto release2 = run(engine, {MidiEvent::noteOff(0, 0, 36 + other)});
    all.insert(all.end(), release2.begin(), release2.end());
    // Retriggers send an extra off+on pair, so balance per pitch must end at zero.
    CHECK(netSounding(all).empty());
}

TEST_CASE("Notes outside the trigger zones pass straight through") {
    ChordEngine engine; setup(engine, 0.0);
    const auto out = run(engine, {MidiEvent::noteOn(3, 2, 72, 64), MidiEvent::controller(4, 2, 64, 127),
                                  MidiEvent::noteOff(9, 2, 72)});
    REQUIRE(out.size() == 3);
    CHECK((out[0].isNoteOn() && out[0].data1 == 72 && out[0].channel() == 2 && out[0].samplePos == 3));
    CHECK((out[1].type() == 0xB0 && out[1].data1 == 64));
    CHECK((out[2].isNoteOff() && out[2].data1 == 72 && out[2].samplePos == 9));
}

TEST_CASE("All Notes Off ends held chords") {
    ChordEngine engine; setup(engine, 300.0);
    auto all = run(engine, {MidiEvent::noteOn(0, 0, 36, 100), MidiEvent::noteOn(0, 0, 40, 100)});
    const auto panic = run(engine, {MidiEvent::controller(0, 0, 123, 0)});
    all.insert(all.end(), panic.begin(), panic.end());
    for (int b = 0; b < 100; ++b) {
        const auto later = run(engine, {}, 512);
        all.insert(all.end(), later.begin(), later.end());
    }
    CHECK(netSounding(all).empty());
    CHECK_FALSE(engine.isSlotHeld(0));
}

TEST_CASE("Changing key while a chord is held still releases the original notes") {
    ChordEngine engine; setup(engine, 0.0);
    auto all = run(engine, {MidiEvent::noteOn(0, 0, 36, 100)});
    engine.setKey(5);
    const auto off = run(engine, {MidiEvent::noteOff(0, 0, 36)});
    all.insert(all.end(), off.begin(), off.end());
    CHECK(netSounding(all).empty());
}
