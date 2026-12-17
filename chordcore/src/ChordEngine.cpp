#include "chordcore/ChordEngine.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace chordcore {

namespace {
std::size_t idx(int i) { return static_cast<std::size_t>(i); }
std::uint8_t byte(int v) { return static_cast<std::uint8_t>(std::clamp(v, 0, 127)); }

constexpr double kPerformedVelocityCentre = 75.0;
constexpr int kModWheel = 1;
}  // namespace

MidiEvent MidiEvent::noteOn(int pos, int channel, int note, int velocity) {
    return {pos, static_cast<std::uint8_t>(0x90 | (channel & 0x0F)), byte(note), byte(std::max(1, velocity))};
}

MidiEvent MidiEvent::noteOff(int pos, int channel, int note) {
    return {pos, static_cast<std::uint8_t>(0x80 | (channel & 0x0F)), byte(note), 0};
}

MidiEvent MidiEvent::controller(int pos, int channel, int cc, int value) {
    return {pos, static_cast<std::uint8_t>(0xB0 | (channel & 0x0F)), byte(cc), byte(value)};
}

bool EventList::push(const MidiEvent& e) {
    if (size_ >= capacity) return false;
    events_[idx(size_++)] = e;
    return true;
}

ChordEngine::ChordEngine() {
    for (auto& v : variations_) v.store(0, std::memory_order_relaxed);
    setLayout(kFirstSlotNote);
}

void ChordEngine::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    if (palettes_.consume()) palettes_.front().setKey(keyIndex_);
    reset();
}

void ChordEngine::setKey(int keyIndex) {
    keyIndex_ = wrapPitchClass(keyIndex);
    palettes_.front().setKey(keyIndex_);
}

void ChordEngine::setPalette(const Palette& palette) {
    palettes_.back() = palette;
    palettes_.publish();
}

void ChordEngine::reset(EventList* out) {
    if (out != nullptr) {
        for (int ch = 0; ch < 16; ++ch)
            for (int note = 0; note < 128; ++note)
                if (soundingCount_[idx(ch)][idx(note)] > 0) out->push(MidiEvent::noteOff(0, ch, note));
    }
    for (auto& ch : soundingCount_) ch.fill(0);
    for (auto& ch : passedThrough_) ch.fill(0);
    for (auto& h : held_) h = HeldChord{};
    numPending_ = 0;
    blockStart_ = 0;
    nextAlternateDown_ = false;
    revoiceRequest_.store(-1, std::memory_order_relaxed);
    heldMask_.store(0, std::memory_order_relaxed);
}

// ---------------------------------------------------------------------------------------------- Variations

void ChordEngine::setVariation(int slot, int variation) {
    if (slot < 0 || slot >= kNumSlots) return;
    variations_[idx(slot)].store(std::clamp(variation, 0, kVariationsPerChord - 1), std::memory_order_relaxed);
}

int ChordEngine::variation(int slot) const {
    if (slot < 0 || slot >= kNumSlots) return 0;
    return variations_[idx(slot)].load(std::memory_order_relaxed);
}

void ChordEngine::requestVariation(int slot, int variation) {
    if (slot < 0 || slot >= kNumSlots) return;
    setVariation(slot, variation);
    revoiceRequest_.store(slot, std::memory_order_relaxed);
}

// ---------------------------------------------------------------------------------------------- Mapping

void ChordEngine::setLayout(int firstSlotNote) {
    firstSlotNote = std::clamp(firstSlotNote, 0, 127 - kNumSlots - kVariationsPerChord + 1);
    for (int s = 0; s < kNumSlots; ++s) slotNotes_[idx(s)].store(firstSlotNote + s, std::memory_order_relaxed);
    variationBase_.store(firstSlotNote + kNumSlots, std::memory_order_relaxed);
}

void ChordEngine::setSlotNote(int slot, int note) {
    if (slot < 0 || slot >= kNumSlots || note < 0 || note > 127) return;
    const int previous = slotNote(slot);
    for (int s = 0; s < kNumSlots; ++s)
        if (s != slot && slotNote(s) == note) slotNotes_[idx(s)].store(previous, std::memory_order_relaxed);
    slotNotes_[idx(slot)].store(note, std::memory_order_relaxed);
}

int ChordEngine::slotNote(int slot) const {
    if (slot < 0 || slot >= kNumSlots) return -1;
    return slotNotes_[idx(slot)].load(std::memory_order_relaxed);
}

void ChordEngine::setVariationBaseNote(int note) {
    variationBase_.store(std::clamp(note, 0, 127 - kVariationsPerChord + 1), std::memory_order_relaxed);
}

int ChordEngine::slotForNote(int note) const {
    for (int s = 0; s < kNumSlots; ++s)
        if (slotNotes_[idx(s)].load(std::memory_order_relaxed) == note) return s;
    return -1;
}

int ChordEngine::variationForNote(int note) const {
    if (slotForNote(note) >= 0) return -1;  // a slot key always wins
    const int v = note - variationBaseNote();
    return (v >= 0 && v < kVariationsPerChord) ? v : -1;
}

void ChordEngine::armLearn(int slot) {
    learnSlot_.store((slot >= 0 && slot < kNumSlots) ? slot : -1, std::memory_order_relaxed);
}

bool ChordEngine::isSlotHeld(int slot) const {
    if (slot < 0 || slot >= kNumSlots) return false;
    return (heldMask_.load(std::memory_order_relaxed) >> slot) & 1u;
}

// ---------------------------------------------------------------------------------------------- Processing

ChordEngine::PlayedChord ChordEngine::lastPlayedChord() const {
    const std::uint32_t packed = lastPlayed_.load(std::memory_order_relaxed);
    return {static_cast<int>(packed >> 16), static_cast<int>((packed >> 8) & 0xFF) - 1, static_cast<int>(packed & 0xFF)};
}

void ChordEngine::process(const MidiEvent* input, int numInput, const SequenceCue* cues, int numCues, int numSamples,
                          EventList& out) {
    numSamples = std::max(0, numSamples);

    // Adopt a palette edited in the UI. Held chords keep their own pitches, so they still release cleanly.
    if (palettes_.consume()) palettes_.front().setKey(keyIndex_);

    // A variation picked in the UI re-voices the chord if it is being held.
    if (const int slot = revoiceRequest_.exchange(-1, std::memory_order_relaxed); slot >= 0) {
        wheelTouched_ = false;  // an explicit pick wins until the wheel moves again
        revoiceSlot(slot, 0, out);
    }

    // Input and sequence cues, merged in time order (a cue goes first when both fall on the same sample).
    const int lastSample = std::max(0, numSamples - 1);
    int i = 0, c = 0;
    while (i < numInput || c < numCues) {
        const int inputPos = i < numInput ? std::clamp(input[i].samplePos, 0, lastSample) : std::numeric_limits<int>::max();
        const int cuePos = c < numCues ? std::clamp(cues[c].samplePos, 0, lastSample) : std::numeric_limits<int>::max();
        const int pos = std::min(inputPos, cuePos);
        flushPendingBefore(blockStart_ + pos + 1, out);
        if (cuePos <= inputPos)
            playCue(cues[c++], pos, out);
        else
            handle(input[i++], pos, out);
    }
    flushPendingBefore(blockStart_ + numSamples, out);
    blockStart_ += numSamples;
}

void ChordEngine::handle(const MidiEvent& e, int pos, EventList& out) {
    const int note = e.data1;

    if (e.isNoteOn()) {
        // A key pressed again while already down (e.g. from the host and from a click on the UI at once)
        // first ends what it was doing, so each key does one thing at a time and one note-off ends it.
        endKey(e.channel(), note, pos, out);
        if (const int learn = learnSlot_.exchange(-1, std::memory_order_relaxed); learn >= 0) {
            setSlotNote(learn, note);  // the learning key press makes no sound
            return;
        }
        if (const int slot = slotForNote(note); slot >= 0) {
            if (!palette().isEmpty(slot)) startChord(note, slot, -1, e.channel(), e.data2, pos, out);
            return;  // an empty pad is silent
        }
        if (const int v = variationForNote(note); v >= 0) {
            const int slot = currentSlot();
            if (slot < 0) return;
            setVariation(slot, v);
            wheelTouched_ = false;  // an explicit pick wins until the wheel moves again
            revoiceSlot(slot, pos, out);
            return;
        }
        auto& passed = passedThrough_[idx(e.channel())][idx(note)];
        if (passed < 255) ++passed;
        outNoteOn(e.channel(), note, e.data2, pos, out);
        return;
    }

    if (e.isNoteOff()) {
        // Release by what the key started when it went down, even if the key map changed since.
        if (held_[idx(note)].active && held_[idx(note)].channel == e.channel()) {
            releaseChord(note, pos, out);
            return;
        }
        if (auto& passed = passedThrough_[idx(e.channel())][idx(note)]; passed > 0) {
            --passed;
            outNoteOff(e.channel(), note, pos, out);
            return;
        }
        if (held_[idx(note)].active) releaseChord(note, pos, out);  // note-off on another channel
        // Otherwise a variation key, a learning press or an empty pad: nothing to release.
        return;
    }

    if (e.type() == 0xB0) {
        // All Sound Off / All Notes Off: end our chords cleanly, then pass the message on.
        if (e.data1 == 120 || e.data1 == 123) releaseAll(pos, out);

        // Mod wheel: four zones pick variations 1-4. Moving into a new zone re-voices a held chord.
        if (e.data1 == kModWheel && params_.modWheelSelectsVariation) {
            const int v = std::min(kVariationsPerChord - 1, e.data2 * kVariationsPerChord / 128);
            const bool changed = !wheelTouched_ || v != wheelVariation_;
            wheelVariation_ = v;
            wheelTouched_ = true;
            if (changed && currentSlot() >= 0) {
                setVariation(currentSlot(), v);
                revoiceSlot(currentSlot(), pos, out);
            }
        }
    }

    out.push(MidiEvent{pos, e.status, e.data1, e.data2});
}

double ChordEngine::rollPosition(int noteIndex, int numNotes, bool downwards) const {
    if (numNotes <= 1) return 0.0;
    const int order = downwards ? numNotes - 1 - noteIndex : noteIndex;
    const double p = static_cast<double>(order) / (numNotes - 1);
    const double curve = std::clamp(params_.cascadeCurve, -1.0, 1.0);
    // curve > 0: notes start close together and spread out (the roll slows down); curve < 0: the reverse.
    if (curve >= 0.0) return std::pow(p, 1.0 + 2.0 * curve);
    return 1.0 - std::pow(1.0 - p, 1.0 - 2.0 * curve);
}

void ChordEngine::playCue(const SequenceCue& cue, int pos, EventList& out) {
    releaseChord(kSequenceVoice, pos, out);
    if (cue.slot >= 0 && cue.slot < kNumSlots && !palette().isEmpty(cue.slot))
        startChord(kSequenceVoice, cue.slot, std::clamp(cue.variation, 0, kVariationsPerChord - 1), kSequenceChannel,
                   100, pos, out);
}

void ChordEngine::startChord(int triggerNote, int slot, int variationIndex, int channel, int inputVelocity, int pos,
                             EventList& out) {
    if (held_[idx(triggerNote)].active) releaseChord(triggerNote, pos, out);

    if (variationIndex < 0) {
        if (params_.modWheelSelectsVariation && wheelTouched_) setVariation(slot, wheelVariation_);
        variationIndex = variation(slot);
        // Report chords played by hand (for capturing them into the sequence).
        const std::uint32_t serial = (lastPlayed_.load(std::memory_order_relaxed) >> 16) + 1;
        lastPlayed_.store((serial & 0xFFFF) << 16 | static_cast<std::uint32_t>(slot + 1) << 8 |
                              static_cast<std::uint32_t>(variationIndex),
                          std::memory_order_relaxed);
    }
    const ResolvedChord& chord = palette().chord(slot, variationIndex);

    HeldChord& h = held_[idx(triggerNote)];
    h = HeldChord{};
    h.active = true;
    h.slot = slot;
    h.channel = channel;
    h.inputVelocity = inputVelocity;
    h.numNotes = chord.numNotes;

    const double sensitivity = std::clamp(params_.velocitySensitivity, 0.0, 1.0);
    const double humanize = std::clamp(params_.humanize, 0.0, 1.0);
    const double cascade = std::max(0.0, params_.cascadeMs);
    const double velocityScale = ((1.0 - sensitivity) + sensitivity * (inputVelocity / 100.0)) *
                                 std::clamp(palette().slotDef(slot).velocityPercent, 25, 200) / 100.0;

    bool downwards = params_.cascadeDirection == CascadeDirection::Down;
    if (params_.cascadeDirection == CascadeDirection::Alternate) {
        downwards = nextAlternateDown_;
        nextAlternateDown_ = !nextAlternateDown_;
    }

    for (int i = 0; i < chord.numNotes; ++i) {
        const ResolvedNote& n = chord.notes[idx(i)];
        h.pitches[idx(i)] = n.pitch;

        const double performed = kPerformedVelocityCentre + humanize * (n.velocity - kPerformedVelocityCentre);
        const int velocity = std::clamp(static_cast<int>(std::lround(performed * velocityScale)), 1, 127);

        const double delayMs = cascade * rollPosition(i, chord.numNotes, downwards) + humanize * n.onsetMs;
        const auto delaySamples = static_cast<std::int64_t>(std::lround(delayMs * sampleRate_ / 1000.0));

        if (delaySamples <= 0) {
            outNoteOn(channel, n.pitch, velocity, pos, out);
            h.sounding[idx(i)] = true;
        } else {
            addPending(Pending{blockStart_ + pos + delaySamples, triggerNote, i, velocity}, pos, out);
        }
    }

    // The UI's "current chord" follows what is played by hand; sequence chords only light their pad.
    if (triggerNote != kSequenceVoice) currentSlot_.store(slot, std::memory_order_relaxed);
    updateHeldMask();
}

void ChordEngine::revoice(int triggerNote, int pos, EventList& out) {
    const HeldChord previous = held_[idx(triggerNote)];
    if (!previous.active) return;
    releaseChord(triggerNote, pos, out);
    startChord(triggerNote, previous.slot, -1, previous.channel, previous.inputVelocity, pos, out);
}

void ChordEngine::revoiceSlot(int slot, int pos, EventList& out) {
    for (int note = 0; note < 128; ++note)
        if (held_[idx(note)].active && held_[idx(note)].slot == slot) revoice(note, pos, out);
}

void ChordEngine::releaseChord(int triggerNote, int pos, EventList& out) {
    HeldChord& h = held_[idx(triggerNote)];
    if (!h.active) return;

    removePendingFor(triggerNote);
    for (int i = 0; i < h.numNotes; ++i)
        if (h.sounding[idx(i)]) outNoteOff(h.channel, h.pitches[idx(i)], pos, out);

    h = HeldChord{};
    updateHeldMask();
}

void ChordEngine::endKey(int channel, int note, int pos, EventList& out) {
    if (held_[idx(note)].active && held_[idx(note)].channel == channel) releaseChord(note, pos, out);
    for (auto& passed = passedThrough_[idx(channel)][idx(note)]; passed > 0; --passed) outNoteOff(channel, note, pos, out);
}

void ChordEngine::releaseAll(int pos, EventList& out) {
    for (int voice = 0; voice < static_cast<int>(held_.size()); ++voice) releaseChord(voice, pos, out);
}

void ChordEngine::flushPendingBefore(std::int64_t time, EventList& out) {
    int fired = 0;
    while (fired < numPending_ && pending_[idx(fired)].time < time) {
        const Pending& p = pending_[idx(fired)];
        HeldChord& h = held_[idx(p.triggerNote)];
        if (h.active && p.noteIndex < h.numNotes && !h.sounding[idx(p.noteIndex)]) {
            const int pos = static_cast<int>(std::max<std::int64_t>(0, p.time - blockStart_));
            outNoteOn(h.channel, h.pitches[idx(p.noteIndex)], p.velocity, pos, out);
            h.sounding[idx(p.noteIndex)] = true;
        }
        ++fired;
    }
    if (fired > 0) {
        std::copy(pending_.begin() + fired, pending_.begin() + numPending_, pending_.begin());
        numPending_ -= fired;
    }
}

void ChordEngine::addPending(const Pending& p, int pos, EventList& out) {
    if (numPending_ >= kMaxPending) {
        // Queue full: play the note now rather than drop it.
        HeldChord& h = held_[idx(p.triggerNote)];
        outNoteOn(h.channel, h.pitches[idx(p.noteIndex)], p.velocity, pos, out);
        h.sounding[idx(p.noteIndex)] = true;
        return;
    }
    int at = numPending_;
    while (at > 0 && pending_[idx(at - 1)].time > p.time) {
        pending_[idx(at)] = pending_[idx(at - 1)];
        --at;
    }
    pending_[idx(at)] = p;
    ++numPending_;
}

void ChordEngine::removePendingFor(int triggerNote) {
    int kept = 0;
    for (int i = 0; i < numPending_; ++i)
        if (pending_[idx(i)].triggerNote != triggerNote) pending_[idx(kept++)] = pending_[idx(i)];
    numPending_ = kept;
}

void ChordEngine::outNoteOn(int channel, int pitch, int velocity, int pos, EventList& out) {
    auto& count = soundingCount_[idx(channel & 0x0F)][idx(pitch & 0x7F)];
    if (count > 0) out.push(MidiEvent::noteOff(pos, channel, pitch));  // retrigger the shared note
    out.push(MidiEvent::noteOn(pos, channel, pitch, velocity));
    if (count < 255) ++count;
}

void ChordEngine::outNoteOff(int channel, int pitch, int pos, EventList& out) {
    auto& count = soundingCount_[idx(channel & 0x0F)][idx(pitch & 0x7F)];
    if (count == 0) return;
    if (--count == 0) out.push(MidiEvent::noteOff(pos, channel, pitch));
}

void ChordEngine::updateHeldMask() {
    std::uint32_t mask = 0;
    for (const auto& h : held_)
        if (h.active) mask |= (1u << h.slot);
    heldMask_.store(mask, std::memory_order_relaxed);
}

}  // namespace chordcore
