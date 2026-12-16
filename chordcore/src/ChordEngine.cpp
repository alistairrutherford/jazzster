#include "chordcore/ChordEngine.h"

#include <algorithm>
#include <cmath>

namespace chordcore {

namespace {
std::size_t idx(int i) { return static_cast<std::size_t>(i); }
std::uint8_t byte(int v) { return static_cast<std::uint8_t>(std::clamp(v, 0, 127)); }

constexpr double kPerformedVelocityCentre = 75.0;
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
}

void ChordEngine::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    reset();
}

void ChordEngine::reset(EventList* out) {
    if (out != nullptr) {
        for (int ch = 0; ch < 16; ++ch)
            for (int note = 0; note < 128; ++note)
                if (soundingCount_[idx(ch)][idx(note)] > 0) out->push(MidiEvent::noteOff(0, ch, note));
    }
    for (auto& ch : soundingCount_) ch.fill(0);
    for (auto& h : held_) h = HeldChord{};
    numPending_ = 0;
    blockStart_ = 0;
    heldMask_.store(0, std::memory_order_relaxed);
}

void ChordEngine::setVariation(int slot, int variation) {
    if (slot < 0 || slot >= kNumSlots) return;
    variations_[idx(slot)].store(std::clamp(variation, 0, kVariationsPerChord - 1), std::memory_order_relaxed);
}

int ChordEngine::variation(int slot) const {
    if (slot < 0 || slot >= kNumSlots) return 0;
    return variations_[idx(slot)].load(std::memory_order_relaxed);
}

bool ChordEngine::isSlotHeld(int slot) const {
    if (slot < 0 || slot >= kNumSlots) return false;
    return (heldMask_.load(std::memory_order_relaxed) >> slot) & 1u;
}

int ChordEngine::slotForNote(int note) {
    const int s = note - kFirstSlotNote;
    return (s >= 0 && s < kNumSlots) ? s : -1;
}

int ChordEngine::variationForNote(int note) {
    const int v = note - kFirstVariationNote;
    return (v >= 0 && v < kVariationsPerChord) ? v : -1;
}

void ChordEngine::process(const MidiEvent* input, int numInput, int numSamples, EventList& out) {
    numSamples = std::max(0, numSamples);
    for (int i = 0; i < numInput; ++i) {
        const int pos = std::clamp(input[i].samplePos, 0, std::max(0, numSamples - 1));
        flushPendingBefore(blockStart_ + pos + 1, out);
        handle(input[i], pos, out);
    }
    flushPendingBefore(blockStart_ + numSamples, out);
    blockStart_ += numSamples;
}

void ChordEngine::handle(const MidiEvent& e, int pos, EventList& out) {
    const int note = e.data1;

    if (e.isNoteOn()) {
        if (const int slot = slotForNote(note); slot >= 0) {
            startChord(note, e.channel(), e.data2, pos, out);
            return;
        }
        if (const int v = variationForNote(note); v >= 0) {
            const int slot = currentSlot();
            if (slot < 0) return;
            setVariation(slot, v);
            const int trigger = kFirstSlotNote + slot;
            if (held_[idx(trigger)].active) {
                // Re-voice the held chord so the new variation is heard straight away.
                const HeldChord previous = held_[idx(trigger)];
                releaseChord(trigger, pos, out);
                startChord(trigger, previous.channel, previous.inputVelocity, pos, out);
            }
            return;
        }
        outNoteOn(e.channel(), note, e.data2, pos, out);
        return;
    }

    if (e.isNoteOff()) {
        if (slotForNote(note) >= 0) {
            releaseChord(note, pos, out);
            return;
        }
        if (variationForNote(note) >= 0) return;
        outNoteOff(e.channel(), note, pos, out);
        return;
    }

    // All Sound Off / All Notes Off: end our chords cleanly, then pass the message on.
    if (e.type() == 0xB0 && (e.data1 == 120 || e.data1 == 123)) releaseAll(pos, out);

    out.push(MidiEvent{pos, e.status, e.data1, e.data2});
}

void ChordEngine::startChord(int triggerNote, int channel, int inputVelocity, int pos, EventList& out) {
    if (held_[idx(triggerNote)].active) releaseChord(triggerNote, pos, out);

    const int slot = slotForNote(triggerNote);
    const ResolvedChord& chord = palette_.chord(slot, variation(slot));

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
    const double velocityScale = (1.0 - sensitivity) + sensitivity * (inputVelocity / 100.0);

    for (int i = 0; i < chord.numNotes; ++i) {
        const ResolvedNote& n = chord.notes[idx(i)];
        h.pitches[idx(i)] = n.pitch;

        const double performed = kPerformedVelocityCentre + humanize * (n.velocity - kPerformedVelocityCentre);
        const int velocity = std::clamp(static_cast<int>(std::lround(performed * velocityScale)), 1, 127);

        const double rollPosition = chord.numNotes > 1 ? static_cast<double>(i) / (chord.numNotes - 1) : 0.0;
        const double delayMs = cascade * rollPosition + humanize * n.onsetMs;
        const auto delaySamples = static_cast<std::int64_t>(std::lround(delayMs * sampleRate_ / 1000.0));

        if (delaySamples <= 0) {
            outNoteOn(channel, n.pitch, velocity, pos, out);
            h.sounding[idx(i)] = true;
        } else {
            addPending(Pending{blockStart_ + pos + delaySamples, triggerNote, i, velocity}, pos, out);
        }
    }

    currentSlot_.store(slot, std::memory_order_relaxed);
    updateHeldMask();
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

void ChordEngine::releaseAll(int pos, EventList& out) {
    for (int note = 0; note < 128; ++note) releaseChord(note, pos, out);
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
    for (int s = 0; s < kNumSlots; ++s)
        if (held_[idx(kFirstSlotNote + s)].active) mask |= (1u << s);
    heldMask_.store(mask, std::memory_order_relaxed);
}

}  // namespace chordcore
