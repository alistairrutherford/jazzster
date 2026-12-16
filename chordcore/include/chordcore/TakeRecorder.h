#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace chordcore {

/** One recorded MIDI channel message, timed in quarter-note beats from the start of the take. */
struct TakeEvent {
    double beat = 0.0;
    std::uint8_t status = 0;
    std::uint8_t data1 = 0;
    std::uint8_t data2 = 0;

    bool isNoteOn() const { return (status & 0xF0) == 0x90 && data2 > 0; }
    bool isNoteOff() const { return (status & 0xF0) == 0x80 || ((status & 0xF0) == 0x90 && data2 == 0); }
};

/** The host's transport at the first sample of an audio block. */
struct HostTiming {
    double bpm = 120.0;
    bool playing = false;       // transport running and its position known
    double ppqPosition = 0.0;   // quarter notes since the song start
    double barStartPpq = 0.0;   // ppqPosition of the start of the current bar
    int timeSigNumerator = 4;
    int timeSigDenominator = 4;
};

/** A recorded take, as the message thread sees it. */
struct Take {
    std::vector<TakeEvent> events;
    double bpm = 120.0;
    int timeSigNumerator = 4;
    int timeSigDenominator = 4;
    /** True if the take started with the host playing: beat 0 is then the start of that bar. */
    bool hostSynced = false;
    /** Where recording stopped, in beats (0 while still recording). */
    double endBeat = 0.0;
    bool recording = false;
    /** Events were lost because the message thread fell behind (very unlikely). */
    bool overflowed = false;

    int numNotes() const;
    bool hasNotes() const { return numNotes() > 0; }
    double beatsPerBar() const;

    /**
     * A copy ready to export: events in time order, every note closed (notes still held when recording
     * stopped end there), and the length rounded up to whole bars. A take recorded without the host
     * playing starts at its first note; a host-synced take keeps its position in the bar.
     */
    Take finalised() const;
    /** Length of the finalised take, in beats (a whole number of bars). */
    double lengthBeats() const { return endBeat; }
};

/**
 * Records the plugin's MIDI output for export. Lock-free: the audio thread writes events into a
 * fixed ring buffer, never allocating or blocking; the message thread drains them into a Take.
 *
 * Time is counted in beats from the moment recording starts, advancing with the host tempo block by
 * block, so a take stays continuous if the host loops or stops, and stays in step if the tempo changes.
 */
class TakeRecorder {
public:
    static constexpr int kCapacity = 1 << 13;

    // --- Message thread
    /** Starts a new take at the next audio block (discarding the previous take on drain). */
    void start() { wantRecording_.store(true); }
    /** Stops the take at the next audio block. */
    void stop() { wantRecording_.store(false); }
    bool isRecording() const { return wantRecording_.load(); }
    /** Moves everything the audio thread has recorded since the last call into `take`. */
    void drainInto(Take& take);

    // --- Audio thread
    void beginBlock(const HostTiming& timing, double sampleRate);
    /** Records a channel message at `samplePos` within the current block (ignored when not recording). */
    void record(int samplePos, std::uint8_t status, std::uint8_t data1, std::uint8_t data2);
    void endBlock(int numSamples);

private:
    enum class Kind : std::uint8_t { Midi, Start, End };
    struct Item {
        Kind kind = Kind::Midi;
        bool synced = false;
        std::uint8_t sigNumerator = 4;
        std::uint8_t sigDenominator = 4;
        TakeEvent event;
        double bpm = 120.0;
    };

    void push(const Item& item);

    std::array<Item, kCapacity> items_{};
    std::atomic<int> writePos_{0};
    std::atomic<int> readPos_{0};
    std::atomic<bool> overflowed_{false};
    std::atomic<bool> wantRecording_{false};

    // Audio thread only.
    bool recording_ = false;
    double beat_ = 0.0;
    double beatsPerSample_ = 0.0;
};

}  // namespace chordcore
