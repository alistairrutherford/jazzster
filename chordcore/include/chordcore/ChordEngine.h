#pragma once

#include "chordcore/Palette.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace chordcore {

/** A raw 3-byte MIDI message at a sample offset within the current block. */
struct MidiEvent {
    int samplePos = 0;
    std::uint8_t status = 0;
    std::uint8_t data1 = 0;
    std::uint8_t data2 = 0;

    int type() const { return status & 0xF0; }
    int channel() const { return status & 0x0F; }
    bool isNoteOn() const { return type() == 0x90 && data2 > 0; }
    bool isNoteOff() const { return type() == 0x80 || (type() == 0x90 && data2 == 0); }

    static MidiEvent noteOn(int pos, int channel, int note, int velocity);
    static MidiEvent noteOff(int pos, int channel, int note);
    static MidiEvent controller(int pos, int channel, int cc, int value);
};

/** Fixed-capacity event list, so the audio thread never allocates. */
class EventList {
public:
    static constexpr int capacity = 4096;

    void clear() { size_ = 0; }
    bool push(const MidiEvent& e);
    int size() const { return size_; }
    bool empty() const { return size_ == 0; }
    const MidiEvent& operator[](int i) const { return events_[static_cast<std::size_t>(i)]; }
    const MidiEvent* begin() const { return events_.data(); }
    const MidiEvent* end() const { return events_.data() + size_; }

private:
    std::array<MidiEvent, capacity> events_{};
    int size_ = 0;
};

struct EngineParams {
    double cascadeMs = 0.0;            // 0 = block chord; larger = notes roll in low to high over this many ms
    double humanize = 1.0;             // 0 = tight timing and even velocity; 1 = as performed
    double velocitySensitivity = 1.0;  // 0 = ignore how hard you play; 1 = fully touch-reactive
};

/**
 * Turns trigger keys into chords.
 *
 * Keyboard layout (MIDI note numbers):
 *   36..57  (C2..A3)   one key per palette slot: 11 for row 1, then 11 for row 2
 *   58..61  (A#3..C#4) pick variation 1-4 of the current chord (re-voices it if it is held)
 *   other notes        pass straight through, so you can play a melody over the chords
 *
 * Threading: process(), setKey() and setParams() run on the audio thread. setVariation(),
 * variation(), currentSlot() and isSlotHeld() are safe from any thread.
 */
class ChordEngine {
public:
    static constexpr int kFirstSlotNote = 36;
    static constexpr int kFirstVariationNote = kFirstSlotNote + kNumSlots;
    static constexpr int kMaxPending = 512;

    ChordEngine();

    void prepare(double sampleRate);
    /** Ends every sounding note (offs at sample 0 of `out`, if given) and clears all state. */
    void reset(EventList* out = nullptr);

    void setKey(int keyIndex) { palette_.setKey(keyIndex); }
    const Palette& palette() const { return palette_; }

    void setParams(const EngineParams& p) { params_ = p; }
    const EngineParams& params() const { return params_; }

    void setVariation(int slot, int variation);
    int variation(int slot) const;
    int currentSlot() const { return currentSlot_.load(std::memory_order_relaxed); }
    bool isSlotHeld(int slot) const;

    /** Processes one block. `input` must be sorted by samplePos. Output is appended to `out`. */
    void process(const MidiEvent* input, int numInput, int numSamples, EventList& out);

    static int slotForNote(int note);
    static int variationForNote(int note);

private:
    struct HeldChord {
        bool active = false;
        int slot = 0;
        int channel = 0;
        int inputVelocity = 0;
        int numNotes = 0;
        std::array<int, kMaxVoicingNotes> pitches{};
        std::array<bool, kMaxVoicingNotes> sounding{};
    };

    struct Pending {
        std::int64_t time = 0;
        int triggerNote = 0;
        int noteIndex = 0;
        int velocity = 0;
    };

    void handle(const MidiEvent& e, int pos, EventList& out);
    void startChord(int triggerNote, int channel, int inputVelocity, int pos, EventList& out);
    void releaseChord(int triggerNote, int pos, EventList& out);
    void releaseAll(int pos, EventList& out);
    void flushPendingBefore(std::int64_t time, EventList& out);
    void addPending(const Pending& p, int pos, EventList& out);
    void removePendingFor(int triggerNote);
    void outNoteOn(int channel, int pitch, int velocity, int pos, EventList& out);
    void outNoteOff(int channel, int pitch, int pos, EventList& out);
    void updateHeldMask();

    double sampleRate_ = 44100.0;
    std::int64_t blockStart_ = 0;

    Palette palette_;
    EngineParams params_;

    std::array<std::atomic<int>, kNumSlots> variations_{};
    std::atomic<int> currentSlot_{-1};
    std::atomic<std::uint32_t> heldMask_{0};

    std::array<HeldChord, 128> held_{};  // indexed by trigger note
    std::array<Pending, kMaxPending> pending_{};
    int numPending_ = 0;  // sorted by time

    // How many sources are holding each output note, per channel. Lets two chords share a pitch
    // without the first release cutting off the second.
    std::array<std::array<std::uint8_t, 128>, 16> soundingCount_{};
};

}  // namespace chordcore
