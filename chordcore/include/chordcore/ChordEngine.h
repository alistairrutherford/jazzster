#pragma once

#include "chordcore/Palette.h"
#include "chordcore/Sequence.h"
#include "chordcore/TripleBuffer.h"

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

enum class CascadeDirection { Up = 0, Down = 1, Alternate = 2 };

struct EngineParams {
    double cascadeMs = 0.0;            // 0 = block chord; larger = the notes roll in over this many ms
    double humanize = 1.0;             // 0 = tight timing and even velocity; 1 = as performed
    double velocitySensitivity = 1.0;  // 0 = ignore how hard you play; 1 = fully touch-reactive
    CascadeDirection cascadeDirection = CascadeDirection::Up;  // Alternate flips on every chord, like strumming
    double cascadeCurve = 0.0;         // -1 = roll speeds up, 0 = even, +1 = roll slows down
    bool modWheelSelectsVariation = true;  // the mod wheel's position (4 zones) picks the variation
};

/**
 * Turns trigger keys into chords.
 *
 * Default keyboard layout (MIDI note numbers), see setLayout():
 *   36..57  (C2..A3)   one key per palette slot: 11 for row 1, then 11 for row 2
 *   58..61  (A#3..C#4) pick variation 1-4 of the current chord (re-voices it if it is held)
 *   other notes        pass straight through, so you can play a melody over the chords
 * Any slot can be moved to any key with setSlotNote() or learn mode (armLearn()).
 *
 * Threading: process(), setKey(), setParams() and palette() belong to the audio thread. setPalette()
 * belongs to one other thread (the UI/message thread). The mapping, learn, variation and status
 * functions are safe from any thread.
 */
class ChordEngine {
public:
    static constexpr int kFirstSlotNote = 36;  // default layout
    static constexpr int kFirstVariationNote = kFirstSlotNote + kNumSlots;
    static constexpr int kMaxPending = 512;
    /** The held-chord voice the chord sequence plays on, after the 128 key voices. */
    static constexpr int kSequenceVoice = 128;
    /** MIDI channel (0-based) of the sequence's notes. */
    static constexpr int kSequenceChannel = 0;

    ChordEngine();

    void prepare(double sampleRate);
    /** Ends every sounding note (offs at sample 0 of `out`, if given) and clears all playing state. */
    void reset(EventList* out = nullptr);

    void setKey(int keyIndex);
    /** The palette the audio thread is playing. */
    const Palette& palette() const { return palettes_.front(); }
    /** Hands a new palette (layout, library) to the audio thread; it is adopted at the next block. */
    void setPalette(const Palette& palette);

    void setParams(const EngineParams& p) { params_ = p; }
    const EngineParams& params() const { return params_; }

    // --- Variations
    void setVariation(int slot, int variation);
    int variation(int slot) const;
    /** Sets a slot's variation and, if that chord is being held, re-voices it on the next block. */
    void requestVariation(int slot, int variation);

    // --- Key mapping
    /** Chromatic layout: 22 slot keys from `firstSlotNote`, then 4 variation keys. */
    void setLayout(int firstSlotNote);
    /** Moves a slot to a key. If another slot was on that key, the two swap keys. */
    void setSlotNote(int slot, int note);
    int slotNote(int slot) const;
    void setVariationBaseNote(int note);
    int variationBaseNote() const { return variationBase_.load(std::memory_order_relaxed); }
    int slotForNote(int note) const;       // -1 if the note does not trigger a slot
    int variationForNote(int note) const;  // -1 if the note is not a variation key

    /** Learn mode: the next note-on is assigned to `slot` (and makes no sound). -1 cancels. */
    void armLearn(int slot);
    int learnSlot() const { return learnSlot_.load(std::memory_order_relaxed); }

    // --- Status for the UI
    int currentSlot() const { return currentSlot_.load(std::memory_order_relaxed); }
    bool isSlotHeld(int slot) const;

    /** Processes one block. `input` must be sorted by samplePos. Output is appended to `out`. */
    void process(const MidiEvent* input, int numInput, int numSamples, EventList& out) {
        process(input, numInput, nullptr, 0, numSamples, out);
    }
    /**
     * Same, with the chord sequence's changes for this block (sorted by samplePos), which play on their own
     * voice: each cue ends the previous sequence chord and starts its own, with the step's variation.
     */
    void process(const MidiEvent* input, int numInput, const SequenceCue* cues, int numCues, int numSamples,
                 EventList& out);

    /** The last chord started from a key or pad (not by the sequence). `serial` goes up by one per chord. */
    struct PlayedChord {
        int serial = 0;
        int slot = -1;
        int variation = 0;
    };
    PlayedChord lastPlayedChord() const;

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
    /** `variation` < 0: the slot's current variation (or the mod wheel's). */
    void startChord(int triggerNote, int slot, int variation, int channel, int inputVelocity, int pos, EventList& out);
    void playCue(const SequenceCue& cue, int pos, EventList& out);
    void revoice(int triggerNote, int pos, EventList& out);
    void revoiceSlot(int slot, int pos, EventList& out);
    void releaseChord(int triggerNote, int pos, EventList& out);
    void releaseAll(int pos, EventList& out);
    void endKey(int channel, int note, int pos, EventList& out);
    void flushPendingBefore(std::int64_t time, EventList& out);
    void addPending(const Pending& p, int pos, EventList& out);
    void removePendingFor(int triggerNote);
    void outNoteOn(int channel, int pitch, int velocity, int pos, EventList& out);
    void outNoteOff(int channel, int pitch, int pos, EventList& out);
    void updateHeldMask();
    double rollPosition(int noteIndex, int numNotes, bool downwards) const;

    double sampleRate_ = 44100.0;
    std::int64_t blockStart_ = 0;

    TripleBuffer<Palette> palettes_;
    int keyIndex_ = 0;
    EngineParams params_;

    std::array<std::atomic<int>, kNumSlots> variations_{};
    std::array<std::atomic<int>, kNumSlots> slotNotes_{};
    std::atomic<int> variationBase_{kFirstVariationNote};
    std::atomic<int> learnSlot_{-1};
    std::atomic<int> revoiceRequest_{-1};
    std::atomic<int> currentSlot_{-1};
    std::atomic<std::uint32_t> heldMask_{0};
    std::atomic<std::uint32_t> lastPlayed_{0};  // serial << 16 | (slot + 1) << 8 | variation

    int wheelVariation_ = 0;
    bool wheelTouched_ = false;
    bool nextAlternateDown_ = false;

    std::array<HeldChord, 129> held_{};  // indexed by trigger note; the last one is the sequence's
    std::array<Pending, kMaxPending> pending_{};
    int numPending_ = 0;  // sorted by time

    // How many sources are holding each output note, per channel. Lets two chords share a pitch
    // without the first release cutting off the second.
    std::array<std::array<std::uint8_t, 128>, 16> soundingCount_{};
    // Notes passed straight through, by input channel and key: their note-offs pass through too,
    // even if the key became a chord or variation key while it was held.
    std::array<std::array<std::uint8_t, 128>, 16> passedThrough_{};
};

}  // namespace chordcore
