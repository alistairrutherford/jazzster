#pragma once

#include "chordcore/Palette.h"
#include "chordcore/TakeRecorder.h"

#include <array>

namespace chordcore {

constexpr int kMaxSequenceSteps = 64;
constexpr int kMaxStepBeats = 16;

/** One step of a chord sequence: a palette slot and variation, or a rest, lasting a whole number of beats. */
struct SequenceStep {
    int slot = -1;  // -1 = rest
    int variation = 0;
    int beats = 4;  // quarter-note beats, 1..kMaxStepBeats

    bool isRest() const { return slot < 0; }
    bool operator==(const SequenceStep&) const = default;

    static SequenceStep chord(int slot, int variation, int beats = 4) { return {slot, variation, beats}; }
    static SequenceStep rest(int beats = 4) { return {-1, 0, beats}; }
};

/**
 * A chord progression built from palette slots. Steps point at slots, not pitches, so the sequence follows the
 * palette: change the key and it transposes; clear a slot and its steps play as rests.
 * A plain value type with no heap memory, so it can be handed to the audio thread through a TripleBuffer.
 */
class Sequence {
public:
    int size() const { return size_; }
    bool empty() const { return size_ == 0; }
    bool full() const { return size_ >= kMaxSequenceSteps; }
    const SequenceStep& step(int index) const;

    /** Inserts before `index` (clamped to 0..size()). The step is made valid first. False if full. */
    bool insert(int index, SequenceStep step);
    bool append(SequenceStep step) { return insert(size_, step); }
    void remove(int index);
    /** Moves the step at `from` so it ends up at index `to` (both clamped). */
    void move(int from, int to);
    void setStep(int index, SequenceStep step);
    void clear() { size_ = 0; }

    /** Total length, in beats. */
    int totalBeats() const;
    /** Beat at which a step starts (size() gives the end of the sequence). */
    int startBeat(int index) const;
    /** The step sounding at `beat`, or -1 if `beat` is outside 0..totalBeats(). */
    int stepAt(double beat) const;

    /** Compares the steps only. */
    bool operator==(const Sequence& other) const;

    /** Clamps a step to valid values: slot -1..kNumSlots-1, variation 0..3, beats 1..kMaxStepBeats. */
    static SequenceStep sanitised(SequenceStep step);

private:
    std::array<SequenceStep, kMaxSequenceSteps> steps_{};
    int size_ = 0;
};

/**
 * The sequence as quantised block chords, ready for MIDI export: every note of a step starts on the step's beat
 * and ends on the next step's, with the voicing's own velocities scaled by the slot's velocity setting.
 * Rests and steps on empty slots are silent. The take starts at beat 0 of bar 1 and lasts totalBeats().
 */
Take renderSequence(const Sequence& sequence, const Palette& palette, double bpm = 120.0, int timeSigNumerator = 4,
                    int timeSigDenominator = 4);

/** A chord change at a sample offset in the current block. slot < 0 ends the sequence chord (a rest). */
struct SequenceCue {
    int samplePos = 0;
    int slot = -1;
    int variation = 0;
};

/**
 * Plays a sequence in time: works out, block by block, where its steps start. Audio thread only.
 *
 * - While the host transport runs, the sequence follows the song position, looping from bar 1.
 * - Turned on while the host is stopped (or with no host), it loops from its first step at the host tempo.
 * - If the host stops while the sequence is following it, the sequence falls silent until it is turned off and
 *   on again, or the host starts.
 */
class SequencePlayer {
public:
    static constexpr int kMaxCuesPerBlock = 64;

    void prepare(double sampleRate);
    /** Forgets the position: the next block starts the current step again. */
    void reset();

    /**
     * Fills `cues` (at most kMaxCuesPerBlock, in time order) with the chord changes in this block and returns
     * how many there are. `enabled` is the Play switch.
     */
    int process(const Sequence& sequence, bool enabled, const HostTiming& host, int numSamples,
                std::array<SequenceCue, kMaxCuesPerBlock>& cues);

    bool isRunning() const { return running_; }
    /** Where the sequence is, in beats from its start, at the start of the last block. -1 when not running. */
    double positionBeats() const { return running_ ? position_ : -1.0; }
    /** The step sounding, or -1. */
    int currentStep() const { return running_ ? step_ : -1; }

private:
    int stop(std::array<SequenceCue, kMaxCuesPerBlock>& cues);

    double sampleRate_ = 44100.0;
    bool wasEnabled_ = false;
    bool hostWasPlaying_ = false;
    bool freeRunning_ = false;
    bool running_ = false;
    bool sounding_ = false;  // a sequence chord may be sounding
    int step_ = -1;
    double freeBeat_ = 0.0;
    double position_ = 0.0;
};

}  // namespace chordcore
