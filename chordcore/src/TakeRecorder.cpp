#include "chordcore/TakeRecorder.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace chordcore {

// ---------------------------------------------------------------------------------------------- Take

int Take::numNotes() const {
    return static_cast<int>(std::count_if(events.begin(), events.end(), [](const TakeEvent& e) { return e.isNoteOn(); }));
}

double Take::beatsPerBar() const {
    const int den = timeSigDenominator > 0 ? timeSigDenominator : 4;
    return std::max(1, timeSigNumerator) * 4.0 / den;
}

Take Take::finalised() const {
    Take out = *this;
    out.recording = false;
    std::stable_sort(out.events.begin(), out.events.end(),
                     [](const TakeEvent& a, const TakeEvent& b) { return a.beat < b.beat; });

    double lastBeat = 0.0;
    for (const auto& e : out.events) lastBeat = std::max(lastBeat, e.beat);
    const double stopBeat = recording || endBeat <= 0.0 ? lastBeat : std::max(endBeat, lastBeat);

    // Close notes still held when recording stopped, and drop note-offs whose note-on came before the take.
    std::map<int, int> open;  // (channel << 8 | note) -> notes sounding
    std::vector<TakeEvent> kept;
    kept.reserve(out.events.size());
    for (const auto& e : out.events) {
        const int id = ((e.status & 0x0F) << 8) | e.data1;
        if (e.isNoteOn()) {
            ++open[id];
        } else if (e.isNoteOff()) {
            auto it = open.find(id);
            if (it == open.end() || it->second == 0) continue;
            --it->second;
        }
        kept.push_back(e);
    }
    for (const auto& [id, count] : open)
        for (int i = 0; i < count; ++i)
            kept.push_back({stopBeat, static_cast<std::uint8_t>(0x80 | (id >> 8)), static_cast<std::uint8_t>(id & 0xFF), 0});
    out.events = std::move(kept);

    // Free-running takes start at their first note; anything before it (e.g. a pedal press) moves up to 0.
    double shift = 0.0;
    if (!hostSynced) {
        const auto first = std::find_if(out.events.begin(), out.events.end(), [](const TakeEvent& e) { return e.isNoteOn(); });
        if (first != out.events.end()) shift = first->beat;
    }
    double last = 0.0;
    for (auto& e : out.events) {
        e.beat = std::max(0.0, e.beat - shift);
        last = std::max(last, e.beat);
    }

    // A synced take ends at the bar where recording stopped; a free one at the bar after its last event.
    const double end = hostSynced ? std::max(stopBeat - shift, last) : last;
    const double bar = beatsPerBar();
    out.endBeat = std::max(1.0, std::ceil(end / bar - 1e-6)) * bar;
    return out;
}

// ---------------------------------------------------------------------------------------------- TakeRecorder

void TakeRecorder::push(const Item& item) {
    const int write = writePos_.load(std::memory_order_relaxed);
    const int next = (write + 1) % kCapacity;
    if (next == readPos_.load(std::memory_order_acquire)) {
        overflowed_.store(true);
        return;
    }
    items_[static_cast<std::size_t>(write)] = item;
    writePos_.store(next, std::memory_order_release);
}

void TakeRecorder::beginBlock(const HostTiming& timing, double sampleRate) {
    const double bpm = timing.bpm > 0.0 ? timing.bpm : 120.0;
    beatsPerSample_ = sampleRate > 0.0 ? bpm / 60.0 / sampleRate : 0.0;

    const bool want = wantRecording_.load();
    if (want && !recording_) {
        recording_ = true;
        // With the host playing, beat 0 is the start of the current bar, so the take keeps its place in the bar.
        beat_ = timing.playing ? std::max(0.0, timing.ppqPosition - timing.barStartPpq) : 0.0;
        Item start;
        start.kind = Kind::Start;
        start.synced = timing.playing;
        start.bpm = bpm;
        start.sigNumerator = static_cast<std::uint8_t>(std::clamp(timing.timeSigNumerator, 1, 32));
        start.sigDenominator = static_cast<std::uint8_t>(std::clamp(timing.timeSigDenominator, 1, 32));
        start.event.beat = beat_;
        push(start);
    } else if (!want && recording_) {
        recording_ = false;
        Item end;
        end.kind = Kind::End;
        end.event.beat = beat_;
        push(end);
    }
}

void TakeRecorder::record(int samplePos, std::uint8_t status, std::uint8_t data1, std::uint8_t data2) {
    if (!recording_ || status < 0x80 || status >= 0xF0) return;
    Item item;
    item.event = {beat_ + std::max(0, samplePos) * beatsPerSample_, status, data1, data2};
    push(item);
}

void TakeRecorder::endBlock(int numSamples) {
    if (recording_) beat_ += numSamples * beatsPerSample_;
}

void TakeRecorder::drainInto(Take& take) {
    int read = readPos_.load(std::memory_order_relaxed);
    const int write = writePos_.load(std::memory_order_acquire);
    while (read != write) {
        const auto& item = items_[static_cast<std::size_t>(read)];
        switch (item.kind) {
            case Kind::Start:
                take = Take{};
                take.recording = true;
                take.hostSynced = item.synced;
                take.bpm = item.bpm;
                take.timeSigNumerator = item.sigNumerator;
                take.timeSigDenominator = item.sigDenominator;
                break;
            case Kind::End:
                take.recording = false;
                take.endBeat = item.event.beat;
                break;
            case Kind::Midi:
                if (take.recording) take.events.push_back(item.event);
                break;
        }
        read = (read + 1) % kCapacity;
    }
    readPos_.store(read, std::memory_order_release);
    if (overflowed_.exchange(false)) take.overflowed = true;
}

}  // namespace chordcore
