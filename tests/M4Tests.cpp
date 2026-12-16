#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chordcore/TakeRecorder.h>

#include <thread>

using namespace chordcore;
using Catch::Approx;

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 480;  // 10 ms

HostTiming freeTime(double bpm = 120.0) {
    HostTiming t;
    t.bpm = bpm;
    return t;
}

/** Runs `numBlocks` blocks, calling `inBlock(blockIndex)` to record events in each. */
template <typename F>
void runBlocks(TakeRecorder& rec, int numBlocks, const HostTiming& timing, F&& inBlock) {
    for (int b = 0; b < numBlocks; ++b) {
        rec.beginBlock(timing, kRate);
        inBlock(b);
        rec.endBlock(kBlock);
    }
}

void runBlocks(TakeRecorder& rec, int numBlocks, const HostTiming& timing) {
    runBlocks(rec, numBlocks, timing, [](int) {});
}

}  // namespace

TEST_CASE("Recorder ignores events until started, and times them in beats") {
    TakeRecorder rec;
    Take take;
    runBlocks(rec, 2, freeTime(), [&](int) { rec.record(0, 0x90, 60, 100); });
    rec.drainInto(take);
    CHECK(take.events.empty());

    rec.start();
    CHECK(rec.isRecording());
    // 120 bpm = 2 beats per second; block 50 starts at 0.5 s = 1 beat; sample 240 adds 5 ms = 0.01 beats.
    runBlocks(rec, 100, freeTime(), [&](int b) {
        if (b == 50) rec.record(240, 0x90, 60, 100);
        if (b == 75) rec.record(0, 0x80, 60, 0);
    });
    rec.stop();
    runBlocks(rec, 1, freeTime());
    rec.drainInto(take);

    REQUIRE(take.events.size() == 2);
    CHECK_FALSE(take.recording);
    CHECK_FALSE(take.hostSynced);
    CHECK(take.events[0].beat == Approx(1.01));
    CHECK(take.events[1].beat == Approx(1.5));
    CHECK(take.endBeat == Approx(2.0));
    CHECK(take.numNotes() == 1);
}

TEST_CASE("Recorder only keeps channel messages") {
    TakeRecorder rec;
    rec.start();
    runBlocks(rec, 1, freeTime(), [&](int) {
        rec.record(0, 0xF8, 0, 0);    // clock
        rec.record(0, 0x45, 0, 0);    // not a status byte
        rec.record(0, 0xB0, 64, 127); // sustain pedal
    });
    Take take;
    rec.drainInto(take);
    REQUIRE(take.events.size() == 1);
    CHECK(take.events[0].status == 0xB0);
}

TEST_CASE("Host-synced takes count from the start of the bar and follow tempo changes") {
    TakeRecorder rec;
    HostTiming t;
    t.playing = true;
    t.bpm = 90.0;
    t.ppqPosition = 9.5;  // bar 3 of 4/4, half way through beat 2
    t.barStartPpq = 8.0;
    t.timeSigNumerator = 3;
    t.timeSigDenominator = 4;

    rec.start();
    rec.beginBlock(t, kRate);
    rec.record(0, 0x90, 62, 90);
    rec.endBlock(kBlock);

    // Tempo doubles: the next block's events advance at the new tempo.
    t.bpm = 180.0;
    rec.beginBlock(t, kRate);
    rec.record(kBlock - 1, 0x80, 62, 0);
    rec.endBlock(kBlock);

    Take take;
    rec.drainInto(take);
    CHECK(take.hostSynced);
    CHECK(take.bpm == 90.0);
    CHECK(take.timeSigNumerator == 3);
    REQUIRE(take.events.size() == 2);
    CHECK(take.events[0].beat == Approx(1.5));
    const double afterFirstBlock = 1.5 + kBlock * 90.0 / 60.0 / kRate;
    CHECK(take.events[1].beat == Approx(afterFirstBlock + (kBlock - 1) * 180.0 / 60.0 / kRate));
}

TEST_CASE("Starting again replaces the previous take") {
    TakeRecorder rec;
    Take take;
    rec.start();
    runBlocks(rec, 1, freeTime(), [&](int) { rec.record(0, 0x90, 60, 100); });
    rec.stop();
    runBlocks(rec, 1, freeTime());
    rec.start();
    runBlocks(rec, 1, freeTime(), [&](int) { rec.record(0, 0x90, 64, 100); });
    rec.drainInto(take);
    REQUIRE(take.events.size() == 1);
    CHECK(take.events[0].data1 == 64);
    CHECK(take.recording);
}

TEST_CASE("Draining while recording collects events incrementally") {
    TakeRecorder rec;
    Take take;
    rec.start();
    runBlocks(rec, 1, freeTime(), [&](int) { rec.record(0, 0x90, 60, 100); });
    rec.drainInto(take);
    runBlocks(rec, 1, freeTime(), [&](int) { rec.record(0, 0x80, 60, 0); });
    rec.drainInto(take);
    CHECK(take.events.size() == 2);
    CHECK(take.recording);
}

TEST_CASE("Recorder drops events and reports it when the buffer is full") {
    TakeRecorder rec;
    rec.start();
    runBlocks(rec, 1, freeTime(), [&](int) {
        for (int i = 0; i < TakeRecorder::kCapacity + 10; ++i) rec.record(0, 0x90, 60, 100);
    });
    Take take;
    rec.drainInto(take);
    CHECK(take.overflowed);
    CHECK(static_cast<int>(take.events.size()) == TakeRecorder::kCapacity - 2);  // one slot holds the start marker
}

TEST_CASE("Recorder hands events across threads without losing any") {
    TakeRecorder rec;
    rec.start();
    constexpr int kEvents = 50000;
    std::thread audio([&] {
        int sent = 0;
        while (sent < kEvents) {
            rec.beginBlock(freeTime(), kRate);
            for (int i = 0; i < 16 && sent < kEvents; ++i, ++sent)
                rec.record(i, 0x90, static_cast<std::uint8_t>(sent % 128), 100);
            rec.endBlock(kBlock);
            std::this_thread::yield();
        }
    });
    Take take;
    while (static_cast<int>(take.events.size()) < kEvents && !take.overflowed) {
        rec.drainInto(take);
        std::this_thread::yield();
    }
    audio.join();
    rec.drainInto(take);
    if (!take.overflowed) {
        REQUIRE(static_cast<int>(take.events.size()) == kEvents);
        bool inOrder = true;
        for (int i = 0; i < kEvents; ++i) inOrder &= take.events[static_cast<std::size_t>(i)].data1 == i % 128;
        CHECK(inOrder);
    }
}

TEST_CASE("Finalising closes held notes and drops orphan note-offs") {
    Take take;
    take.endBeat = 6.0;
    take.events = {{0.5, 0x80, 40, 0},  // released before the take: its note-on was never recorded
                   {1.0, 0x90, 60, 100},
                   {1.0, 0x91, 60, 100},  // same note on another channel
                   {2.0, 0x90, 60, 0},    // velocity-0 note-on is a note-off
                   {3.0, 0x90, 67, 80}};
    take.hostSynced = true;
    const auto done = take.finalised();

    int ons = 0, offs = 0;
    for (const auto& e : done.events) {
        ons += e.isNoteOn();
        offs += e.isNoteOff();
        CHECK(e.data1 != 40);
    }
    CHECK(ons == 3);
    CHECK(offs == 3);
    // Held notes end where recording stopped.
    CHECK(done.events.back().isNoteOff());
    CHECK(done.events.back().beat == Approx(6.0));
    CHECK(done.lengthBeats() == Approx(8.0));  // rounded up to 2 bars of 4/4
}

TEST_CASE("Free-running takes start at the first note and end at the bar after the last event") {
    Take take;
    take.endBeat = 30.0;  // the user waited before pressing stop
    take.events = {{2.0, 0xB0, 64, 127},  // pedal down before the first chord
                   {3.25, 0x90, 60, 100},
                   {5.0, 0x80, 60, 0},
                   {5.5, 0xB0, 64, 0}};
    const auto done = take.finalised();
    REQUIRE(done.events.size() == 4);
    CHECK(done.events[0].beat == 0.0);
    CHECK(done.events[1].beat == 0.0);
    CHECK(done.events[2].beat == Approx(1.75));
    CHECK(done.events[3].beat == Approx(2.25));
    CHECK(done.lengthBeats() == Approx(4.0));
}

TEST_CASE("Host-synced takes keep their position in the bar") {
    Take take;
    take.hostSynced = true;
    take.timeSigNumerator = 6;
    take.timeSigDenominator = 8;  // 3 beats per bar
    take.endBeat = 7.0;
    take.events = {{1.5, 0x90, 60, 100}, {2.5, 0x80, 60, 0}};
    const auto done = take.finalised();
    CHECK(done.beatsPerBar() == Approx(3.0));
    CHECK(done.events[0].beat == Approx(1.5));
    CHECK(done.lengthBeats() == Approx(9.0));
}

TEST_CASE("A take still recording finalises up to its last event") {
    Take take;
    take.recording = true;
    take.events = {{0.0, 0x90, 60, 100}, {5.0, 0x90, 64, 100}};
    const auto done = take.finalised();
    CHECK_FALSE(done.recording);
    CHECK(done.events.size() == 4);
    CHECK(done.lengthBeats() == Approx(8.0));
    CHECK(Take{}.finalised().lengthBeats() == Approx(4.0));
}
