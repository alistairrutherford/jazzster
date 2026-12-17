#include "EngineTestHelpers.h"

#include "chordcore/Sequence.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <string>

using namespace chordcore;
using namespace testhelpers;

namespace {

/** ii-V-I-(rest): 4 + 4 + 8 + 4 beats. */
Sequence twoFiveOne() {
    Sequence s;
    s.append(SequenceStep::chord(1, 0, 4));  // ii
    s.append(SequenceStep::chord(4, 2, 4));  // V, variation 3
    s.append(SequenceStep::chord(0, 1, 8));  // I, variation 2, two bars
    s.append(SequenceStep::rest(4));
    return s;
}

struct AbsoluteCue {
    long time;
    int slot;
    int variation;
    bool operator==(const AbsoluteCue&) const = default;
};

/** Runs a player for `totalSamples`, in blocks from `blockSizes` (cycled), and returns every cue. */
std::vector<AbsoluteCue> play(SequencePlayer& player, const Sequence& seq, long totalSamples, std::vector<int> blockSizes,
                              bool hostPlaying = false, double startPpq = 0.0, double bpm = 120.0) {
    std::vector<AbsoluteCue> all;
    std::array<SequenceCue, SequencePlayer::kMaxCuesPerBlock> cues{};
    long done = 0;
    std::size_t b = 0;
    while (done < totalSamples) {
        const int block = static_cast<int>(std::min<long>(blockSizes[b++ % blockSizes.size()], totalSamples - done));
        HostTiming host;
        host.bpm = bpm;
        host.playing = hostPlaying;
        host.ppqPosition = startPpq + done * bpm / 60.0 / kRate;
        const int n = player.process(seq, true, host, block, cues);
        for (int i = 0; i < n; ++i) {
            const auto& c = cues[static_cast<std::size_t>(i)];
            CHECK(c.samplePos >= 0);
            CHECK(c.samplePos < block);
            all.push_back({done + c.samplePos, c.slot, c.variation});
        }
        done += block;
    }
    return all;
}

constexpr long kBeat = 24000;  // samples per beat at 120 bpm, 48 kHz

}  // namespace

template <>
struct Catch::StringMaker<AbsoluteCue> {
    static std::string convert(const AbsoluteCue& c) {
        return "{" + std::to_string(c.time) + ", slot " + std::to_string(c.slot) + ", var " + std::to_string(c.variation) + "}";
    }
};

// ------------------------------------------------------------------------------------------------ Model

TEST_CASE("A sequence's steps can be added, moved, changed and removed") {
    Sequence s = twoFiveOne();
    REQUIRE(s.size() == 4);
    CHECK(s.totalBeats() == 20);
    CHECK(s.startBeat(2) == 8);
    CHECK(s.startBeat(4) == 20);
    CHECK(s.stepAt(0.0) == 0);
    CHECK(s.stepAt(7.99) == 1);
    CHECK(s.stepAt(8.0) == 2);
    CHECK(s.stepAt(19.9) == 3);
    CHECK(s.stepAt(20.0) == -1);
    CHECK(s.stepAt(-0.1) == -1);

    s.move(0, 2);  // ii goes after I
    CHECK(s.step(0).slot == 4);
    CHECK(s.step(1).slot == 0);
    CHECK(s.step(2).slot == 1);
    s.move(2, 0);  // and back
    CHECK(s == twoFiveOne());

    s.insert(1, SequenceStep::chord(5, 0, 2));
    CHECK(s.size() == 5);
    CHECK(s.step(1).slot == 5);
    CHECK(s.totalBeats() == 22);
    s.remove(1);
    CHECK(s == twoFiveOne());

    s.setStep(3, SequenceStep::chord(9, 3, 1));
    CHECK(s.step(3) == SequenceStep::chord(9, 3, 1));
    CHECK(s.totalBeats() == 17);

    s.remove(99);  // out of range: ignored
    CHECK(s.size() == 4);
    s.clear();
    CHECK(s.empty());
    CHECK(s.totalBeats() == 0);
    CHECK(s.stepAt(0.0) == -1);
}

TEST_CASE("A sequence holds 64 steps and keeps every step valid") {
    Sequence s;
    for (int i = 0; i < kMaxSequenceSteps; ++i) REQUIRE(s.append(SequenceStep::chord(i % kNumSlots, 0, 1)));
    CHECK(s.full());
    CHECK_FALSE(s.append(SequenceStep::rest()));
    CHECK(s.size() == kMaxSequenceSteps);

    Sequence t;
    t.append({kNumSlots + 5, 9, 0});
    t.append({-7, 2, 99});
    CHECK(t.step(0) == SequenceStep::rest(1));  // unknown slot: a rest; length at least 1 beat
    CHECK(t.step(1) == SequenceStep::rest(kMaxStepBeats));
    t.setStep(0, {3, -4, 4});
    CHECK(t.step(0) == SequenceStep::chord(3, 0, 4));
}

// ------------------------------------------------------------------------------------------------ Export

TEST_CASE("A sequence exports as quantised block chords, rounded up to whole bars") {
    const Palette palette(0);  // C major
    const Take take = renderSequence(twoFiveOne(), palette, 96.0, 4, 4).finalised();
    CHECK(take.bpm == 96.0);
    CHECK(take.endBeat == 20.0);  // 5 bars

    auto onsAt = [&](double beat) {
        std::vector<int> pitches;
        for (const auto& e : take.events)
            if (e.isNoteOn() && e.beat == beat) pitches.push_back(e.data1);
        std::sort(pitches.begin(), pitches.end());
        return pitches;
    };
    CHECK(onsAt(0.0) == pitchesOf(palette.chord(1, 0)));
    CHECK(onsAt(4.0) == pitchesOf(palette.chord(4, 2)));
    CHECK(onsAt(8.0) == pitchesOf(palette.chord(0, 1)));
    CHECK(onsAt(16.0).empty());  // the rest

    // Every note lasts exactly its step, and nothing is left sounding.
    std::map<int, double> started;
    int notes = 0;
    for (const auto& e : take.events) {
        CHECK(e.beat == std::floor(e.beat));  // on the grid
        if (e.isNoteOn()) {
            CHECK_FALSE(started.contains(e.data1));
            started[e.data1] = e.beat;
            ++notes;
        } else if (e.isNoteOff()) {
            REQUIRE(started.contains(e.data1));
            const double length = e.beat - started[e.data1];
            CHECK((length == 4.0 || length == 8.0));
            started.erase(e.data1);
        }
    }
    CHECK(started.empty());
    CHECK(notes == palette.chord(1, 0).numNotes + palette.chord(4, 2).numNotes + palette.chord(0, 1).numNotes);

    // A length that isn't whole bars is rounded up: 6 beats of 3/4 is 2 bars; 5 beats of 4/4 is 2 bars.
    Sequence odd;
    odd.append(SequenceStep::chord(0, 0, 5));
    CHECK(renderSequence(odd, palette, 120.0, 4, 4).finalised().endBeat == 8.0);
    odd.setStep(0, SequenceStep::chord(0, 0, 6));
    CHECK(renderSequence(odd, palette, 120.0, 3, 4).finalised().endBeat == 6.0);
}

TEST_CASE("Exported chords follow the palette: key, empty slots and slot velocity") {
    Sequence s;
    s.append(SequenceStep::chord(0, 0, 4));
    s.append(SequenceStep::chord(10, 0, 4));  // a slot that gets cleared

    PaletteLayout layout = PaletteLayout::standard();
    layout.slots[10].empty = true;
    const Palette inC(layout, VoicingLibrary::builtIn(), 0);
    const Palette inF(layout, VoicingLibrary::builtIn(), 5);
    const Take c = renderSequence(s, inC);
    const Take f = renderSequence(s, inF);
    CHECK(c.numNotes() == inC.chord(0, 0).numNotes);  // the empty slot is silent
    CHECK(f.events.front().data1 != c.events.front().data1);  // a different key, different pitches

    layout.slots[0].velocityPercent = 50;
    const Palette soft(layout, VoicingLibrary::builtIn(), 0);
    const Take quiet = renderSequence(s, soft);
    REQUIRE(quiet.events.size() == c.events.size());
    for (std::size_t i = 0; i < c.events.size(); ++i)
        if (c.events[i].isNoteOn()) CHECK(quiet.events[i].data2 < c.events[i].data2);
}

// ------------------------------------------------------------------------------------------------ Playback timing

TEST_CASE("A free-running sequence changes chord on exactly the right sample, whatever the block size") {
    const auto blocks = GENERATE(std::vector<int>{1, 7, 64}, std::vector<int>{512}, std::vector<int>{2048},
                                 std::vector<int>{13, 480, 1, 2000, 333});
    const Sequence seq = twoFiveOne();
    SequencePlayer player;
    player.prepare(kRate);
    // Run 1.5 loops (30 beats). Block size 1 takes a while, so keep that run shorter.
    const long length = blocks.front() == 1 ? 9 * kBeat : 30 * kBeat;
    const auto cues = play(player, seq, length, blocks);

    std::vector<AbsoluteCue> expected{{0, 1, 0}, {4 * kBeat, 4, 2}, {8 * kBeat, 0, 1}, {16 * kBeat, -1, 0},
                                      {20 * kBeat, 1, 0}, {24 * kBeat, 4, 2}, {28 * kBeat, 0, 1}};
    std::erase_if(expected, [&](const AbsoluteCue& c) { return c.time >= length; });
    CHECK(cues == expected);
}

TEST_CASE("A sequence follows the host's song position and loops from bar 1") {
    const Sequence seq = twoFiveOne();  // 20 beats
    SequencePlayer player;
    player.prepare(kRate);

    SECTION("starting part-way through a step") {
        // The host starts at beat 2.5: the first chord starts at once, the second at beat 4.
        const auto cues = play(player, seq, 3 * kBeat, {512}, true, 2.5);
        REQUIRE(cues.size() == 2);
        CHECK(cues[0] == AbsoluteCue{0, 1, 0});
        CHECK(cues[1] == AbsoluteCue{kBeat * 3 / 2, 4, 2});
    }
    SECTION("in a later loop") {
        // Beat 47 is beat 7 of the third time round: in the V; the I comes in 1 beat.
        const auto cues = play(player, seq, 2 * kBeat, {256}, true, 47.0);
        REQUIRE(cues.size() == 2);
        CHECK(cues[0] == AbsoluteCue{0, 4, 2});
        CHECK(cues[1] == AbsoluteCue{kBeat, 0, 1});
    }
    SECTION("when the host jumps") {
        play(player, seq, kBeat, {512}, true, 0.0);
        const auto cues = play(player, seq, 512, {512}, true, 9.0);  // jumped into the I
        REQUIRE(cues.size() == 1);
        CHECK(cues[0] == AbsoluteCue{0, 0, 1});
    }
}

TEST_CASE("Stopping the host or the switch ends the sequence chord once") {
    const Sequence seq = twoFiveOne();
    SequencePlayer player;
    player.prepare(kRate);
    std::array<SequenceCue, SequencePlayer::kMaxCuesPerBlock> cues{};
    HostTiming host;
    host.playing = true;
    host.ppqPosition = 1.0;

    REQUIRE(player.process(seq, true, host, 512, cues) == 1);
    CHECK(player.isRunning());
    CHECK(player.currentStep() == 0);

    host.playing = false;  // the song stops: the chord ends, and the sequence waits
    REQUIRE(player.process(seq, true, host, 512, cues) == 1);
    CHECK(cues[0].slot == -1);
    CHECK(player.process(seq, true, host, 512, cues) == 0);
    CHECK_FALSE(player.isRunning());

    // Switched off and on again with the host stopped: it auditions from the first step.
    CHECK(player.process(seq, false, host, 512, cues) == 0);
    REQUIRE(player.process(seq, true, host, 512, cues) == 1);
    CHECK(cues[0].slot == 1);
    CHECK(player.positionBeats() == 0.0);

    // Switched off while playing: one stop, then nothing.
    REQUIRE(player.process(seq, false, host, 512, cues) == 1);
    CHECK(cues[0].slot == -1);
    CHECK(player.process(seq, false, host, 512, cues) == 0);

    // An empty sequence plays nothing.
    CHECK(player.process(Sequence{}, true, host, 512, cues) == 0);
    // An empty block changes nothing.
    CHECK(player.process(seq, true, host, 0, cues) == 0);
}

// ------------------------------------------------------------------------------------------------ Engine

TEST_CASE("Sequence chords play their step's variation on their own voice") {
    ChordEngine engine;
    setup(engine);
    engine.setVariation(4, 0);

    const SequenceCue v3{0, 4, 2};
    EventList out;
    engine.process(nullptr, 0, &v3, 1, 512, out);
    const std::vector<MidiEvent> on(out.begin(), out.end());
    CHECK(sounding(on) == pitchesOf(engine.palette().chord(4, 2)));
    CHECK(engine.variation(4) == 0);  // the pad's own variation is untouched
    CHECK(engine.isSlotHeld(4));      // its pad lights up
    CHECK(engine.currentSlot() < 0);  // but the current chord is still the last one played by hand
    for (const auto& e : on) CHECK(e.channel() == ChordEngine::kSequenceChannel);

    // A rest ends it.
    const SequenceCue rest{100, -1, 0};
    out.clear();
    engine.process(nullptr, 0, &rest, 1, 512, out);
    std::vector<MidiEvent> all = on;
    all.insert(all.end(), out.begin(), out.end());
    CHECK(sounding(all).empty());
    CHECK_FALSE(engine.isSlotHeld(4));
}

TEST_CASE("A sequence chord and a chord played by hand can share notes") {
    ChordEngine engine;
    setup(engine);
    // The same chord twice: by hand on the I key, and from the sequence.
    const SequenceCue cue{10, 0, engine.variation(0)};
    const MidiEvent key = MidiEvent::noteOn(0, ChordEngine::kSequenceChannel, ChordEngine::kFirstSlotNote, 100);
    EventList out;
    engine.process(&key, 1, &cue, 1, 512, out);
    std::vector<MidiEvent> all(out.begin(), out.end());

    // The sequence moves on to a rest: the hand-held chord keeps sounding.
    const SequenceCue rest{0, -1, 0};
    out.clear();
    engine.process(nullptr, 0, &rest, 1, 512, out);
    all.insert(all.end(), out.begin(), out.end());
    CHECK(sounding(all) == pitchesOf(engine.palette().chord(0, engine.variation(0))));

    // Releasing the key ends everything.
    const MidiEvent up = MidiEvent::noteOff(0, ChordEngine::kSequenceChannel, ChordEngine::kFirstSlotNote);
    all.clear();
    for (const auto& e : run(engine, {up})) all.push_back(e);
    CHECK_FALSE(all.empty());
}

TEST_CASE("Reset and all-notes-off end the sequence chord") {
    ChordEngine engine;
    setup(engine);
    const SequenceCue cue{0, 2, 0};
    EventList out;
    engine.process(nullptr, 0, &cue, 1, 512, out);
    REQUIRE_FALSE(out.empty());
    std::vector<MidiEvent> all(out.begin(), out.end());

    SECTION("reset") {
        out.clear();
        engine.reset(&out);
        all.insert(all.end(), out.begin(), out.end());
        CHECK(sounding(all).empty());
    }
    SECTION("CC 123") {
        for (const auto& e : run(engine, {MidiEvent::controller(0, 0, 123, 0)})) all.push_back(e);
        CHECK(sounding(all).empty());
    }
}

TEST_CASE("Chords played by hand are reported for capture; sequence chords are not") {
    ChordEngine engine;
    setup(engine);
    const int before = engine.lastPlayedChord().serial;

    engine.setVariation(6, 3);
    run(engine, {MidiEvent::noteOn(0, 0, ChordEngine::kFirstSlotNote + 6, 100)});
    auto played = engine.lastPlayedChord();
    CHECK(played.serial == before + 1);
    CHECK(played.slot == 6);
    CHECK(played.variation == 3);
    run(engine, {MidiEvent::noteOff(0, 0, ChordEngine::kFirstSlotNote + 6)});

    const SequenceCue cue{0, 2, 1};
    EventList out;
    engine.process(nullptr, 0, &cue, 1, 512, out);
    CHECK(engine.lastPlayedChord().serial == before + 1);
}

TEST_CASE("A sequence played through the engine leaves nothing sounding when switched off") {
    const auto blockSize = GENERATE(1, 64, 512, 2048);
    ChordEngine engine;
    setup(engine, 80.0, 1.0);  // cascade and humanize on: notes start after their chord does
    SequencePlayer player;
    player.prepare(kRate);
    const Sequence seq = twoFiveOne();

    std::array<SequenceCue, SequencePlayer::kMaxCuesPerBlock> cues{};
    std::vector<MidiEvent> all;
    HostTiming host;  // stopped: free-running
    const long length = blockSize == 1 ? 5 * kBeat : 45 * kBeat;
    for (long done = 0; done < length; done += blockSize) {
        const int n = player.process(seq, true, host, blockSize, cues);
        EventList out;
        engine.process(nullptr, 0, cues.data(), n, blockSize, out);
        all.insert(all.end(), out.begin(), out.end());
    }
    CHECK_FALSE(sounding(all).empty());
    for (int i = 0; i < 3; ++i) {
        const int n = player.process(seq, false, host, blockSize, cues);
        EventList out;
        engine.process(nullptr, 0, cues.data(), n, blockSize, out);
        all.insert(all.end(), out.begin(), out.end());
    }
    CHECK(sounding(all).empty());
    for (const auto& [pitch, count] : netSounding(all)) CHECK(count == 0);
}
