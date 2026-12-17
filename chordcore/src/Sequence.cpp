#include "chordcore/Sequence.h"

#include <algorithm>
#include <cmath>

namespace chordcore {

namespace {

std::size_t idx(int i) { return static_cast<std::size_t>(i); }

// A step boundary this close after a block's start (in samples) counts as crossed at the start, so rounding in a
// host's song position can't make a boundary fire twice, at the end of one block and the start of the next.
constexpr double kSampleEpsilon = 1e-3;

}  // namespace

// --- Sequence

const SequenceStep& Sequence::step(int index) const {
    static const SequenceStep none = SequenceStep::rest();
    return index >= 0 && index < size_ ? steps_[idx(index)] : none;
}

SequenceStep Sequence::sanitised(SequenceStep s) {
    s.slot = s.slot < 0 || s.slot >= kNumSlots ? -1 : s.slot;
    s.variation = std::clamp(s.variation, 0, kVariationsPerChord - 1);
    s.beats = std::clamp(s.beats, 1, kMaxStepBeats);
    if (s.slot < 0) s.variation = 0;
    return s;
}

bool Sequence::insert(int index, SequenceStep s) {
    if (full()) return false;
    index = std::clamp(index, 0, size_);
    std::copy_backward(steps_.begin() + index, steps_.begin() + size_, steps_.begin() + size_ + 1);
    steps_[idx(index)] = sanitised(s);
    ++size_;
    return true;
}

void Sequence::remove(int index) {
    if (index < 0 || index >= size_) return;
    std::copy(steps_.begin() + index + 1, steps_.begin() + size_, steps_.begin() + index);
    --size_;
}

void Sequence::move(int from, int to) {
    if (size_ == 0) return;
    from = std::clamp(from, 0, size_ - 1);
    to = std::clamp(to, 0, size_ - 1);
    if (from < to)
        std::rotate(steps_.begin() + from, steps_.begin() + from + 1, steps_.begin() + to + 1);
    else if (from > to)
        std::rotate(steps_.begin() + to, steps_.begin() + from, steps_.begin() + from + 1);
}

void Sequence::setStep(int index, SequenceStep s) {
    if (index >= 0 && index < size_) steps_[idx(index)] = sanitised(s);
}

int Sequence::totalBeats() const { return startBeat(size_); }

int Sequence::startBeat(int index) const {
    int beat = 0;
    for (int i = 0; i < std::clamp(index, 0, size_); ++i) beat += steps_[idx(i)].beats;
    return beat;
}

int Sequence::stepAt(double beat) const {
    if (beat < 0.0) return -1;
    int start = 0;
    for (int i = 0; i < size_; ++i) {
        start += steps_[idx(i)].beats;
        if (beat < start) return i;
    }
    return -1;
}

bool Sequence::operator==(const Sequence& other) const {
    return size_ == other.size_ && std::equal(steps_.begin(), steps_.begin() + size_, other.steps_.begin());
}

// --- Export

Take renderSequence(const Sequence& sequence, const Palette& palette, double bpm, int timeSigNumerator,
                    int timeSigDenominator) {
    Take take;
    take.bpm = bpm > 0.0 ? bpm : 120.0;
    take.timeSigNumerator = std::max(1, timeSigNumerator);
    take.timeSigDenominator = std::max(1, timeSigDenominator);
    take.hostSynced = true;  // beat 0 is the start of bar 1
    take.endBeat = sequence.totalBeats();

    for (int i = 0; i < sequence.size(); ++i) {
        const SequenceStep& s = sequence.step(i);
        if (s.isRest() || palette.isEmpty(s.slot)) continue;
        const ResolvedChord& chord = palette.chord(s.slot, s.variation);
        const double start = sequence.startBeat(i);
        const double end = start + s.beats;
        const double velocityScale = std::clamp(palette.slotDef(s.slot).velocityPercent, 25, 200) / 100.0;
        // All the note-ons, then all the note-offs: the next step's note-ons come after these note-offs, so a
        // pitch shared by two chords is ended and struck again.
        for (int n = 0; n < chord.numNotes; ++n) {
            const ResolvedNote& note = chord.notes[idx(n)];
            const int velocity = std::clamp(static_cast<int>(std::lround(note.velocity * velocityScale)), 1, 127);
            take.events.push_back({start, 0x90, static_cast<std::uint8_t>(std::clamp(note.pitch, 0, 127)),
                                   static_cast<std::uint8_t>(velocity)});
        }
        for (int n = 0; n < chord.numNotes; ++n)
            take.events.push_back({end, 0x80, static_cast<std::uint8_t>(std::clamp(chord.notes[idx(n)].pitch, 0, 127)), 0});
    }
    return take;
}

// --- Playback

void SequencePlayer::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    reset();
    wasEnabled_ = false;
    hostWasPlaying_ = false;
    freeRunning_ = false;
    running_ = false;
    sounding_ = false;
}

void SequencePlayer::reset() { step_ = -1; }

int SequencePlayer::stop(std::array<SequenceCue, kMaxCuesPerBlock>& cues) {
    running_ = false;
    step_ = -1;
    if (!sounding_) return 0;
    sounding_ = false;
    cues[0] = SequenceCue{0, -1, 0};
    return 1;
}

int SequencePlayer::process(const Sequence& sequence, bool enabled, const HostTiming& host, int numSamples,
                            std::array<SequenceCue, kMaxCuesPerBlock>& cues) {
    if (numSamples <= 0) return 0;  // some hosts send empty blocks: nothing happens in them
    const bool switchedOn = enabled && !wasEnabled_;
    const bool hostStarted = host.playing && !hostWasPlaying_;
    const bool hostStopped = !host.playing && hostWasPlaying_;
    wasEnabled_ = enabled;
    hostWasPlaying_ = host.playing;

    const int total = sequence.totalBeats();
    if (!enabled || total <= 0) {
        freeRunning_ = false;
        return stop(cues);
    }

    if (host.playing) {
        freeRunning_ = false;
    } else if (switchedOn) {
        freeRunning_ = true;  // audition from the start
        freeBeat_ = 0.0;
        step_ = -1;
    } else if (hostStopped) {
        freeRunning_ = false;  // the song stopped: stay quiet until switched on again or the host restarts
    }
    if (hostStarted) step_ = -1;
    if (!host.playing && !freeRunning_) return stop(cues);

    const double beatsPerSample = std::max(1.0, host.bpm) / 60.0 / sampleRate_;
    const double blockBeats = numSamples * beatsPerSample;

    // Where the block starts in the sequence: the song position (looping), or the free-running position.
    double start = host.playing ? std::fmod(host.ppqPosition, static_cast<double>(total)) : freeBeat_;
    if (start < 0.0) start += total;  // pre-roll before bar 1
    if (start >= total - kSampleEpsilon * beatsPerSample) start = 0.0;
    if (!host.playing) freeBeat_ = std::fmod(freeBeat_ + blockBeats, static_cast<double>(total));
    position_ = start;
    running_ = true;

    int numCues = 0;
    auto cue = [&](int pos, int stepIndex) {
        step_ = stepIndex;
        if (numCues >= kMaxCuesPerBlock) return;
        const SequenceStep& s = sequence.step(stepIndex);
        cues[idx(numCues++)] = SequenceCue{std::clamp(pos, 0, numSamples - 1), s.isRest() ? -1 : s.slot, s.variation};
        sounding_ = !s.isRest();
    };

    // A new position (just started, the host jumped, or a boundary fell exactly on the block start).
    int current = sequence.stepAt(start + kSampleEpsilon * beatsPerSample);
    if (current < 0) current = 0;
    if (current != step_) cue(0, current);

    // Step boundaries inside this block. A boundary belongs to the first sample at or past it.
    double boundary = sequence.startBeat(current) + sequence.step(current).beats;  // may be past `total`
    for (int guard = 0; guard < kMaxCuesPerBlock * 4; ++guard) {
        const double offset = std::ceil((boundary - start) / beatsPerSample - kSampleEpsilon);
        if (offset >= numSamples) break;
        current = (current + 1) % sequence.size();
        cue(static_cast<int>(std::max(0.0, offset)), current);
        boundary += sequence.step(current).beats;
    }
    return numCues;
}

}  // namespace chordcore
