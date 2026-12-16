#pragma once

#include "chordcore/ChordEngine.h"

#include <map>
#include <vector>

namespace testhelpers {

using namespace chordcore;

inline constexpr double kRate = 48000.0;

inline void setup(ChordEngine& engine, double cascadeMs = 0.0, double humanize = 0.0, double sensitivity = 1.0) {
    engine.prepare(kRate);
    engine.setKey(0);
    engine.setParams({cascadeMs, humanize, sensitivity});
}

inline std::vector<MidiEvent> run(ChordEngine& engine, std::vector<MidiEvent> input, int numSamples = 512) {
    EventList out;
    engine.process(input.data(), static_cast<int>(input.size()), numSamples, out);
    return {out.begin(), out.end()};
}

/** An output event with its absolute sample time. */
struct Timed {
    long time;
    MidiEvent event;
};

/** Runs `numBlocks` blocks, feeding `input` (positions relative to the first block) and collecting timed output. */
inline std::vector<Timed> runFor(ChordEngine& engine, std::vector<MidiEvent> input, int numBlocks, int block = 256) {
    std::vector<Timed> all;
    for (int b = 0; b < numBlocks; ++b) {
        std::vector<MidiEvent> in;
        for (const auto& e : input)
            if (e.samplePos >= b * block && e.samplePos < (b + 1) * block) {
                MidiEvent local = e;
                local.samplePos -= b * block;
                in.push_back(local);
            }
        for (const auto& e : run(engine, in, block)) all.push_back({static_cast<long>(b) * block + e.samplePos, e});
    }
    return all;
}

inline std::vector<int> onPitches(const std::vector<MidiEvent>& events) {
    std::vector<int> p;
    for (const auto& e : events)
        if (e.isNoteOn()) p.push_back(e.data1);
    return p;
}

/** Net sounding notes after a stream of events: +1 per on, -1 per off. */
inline std::map<int, int> netSounding(const std::vector<MidiEvent>& events) {
    std::map<int, int> net;
    for (const auto& e : events) {
        if (e.isNoteOn()) ++net[e.data1];
        if (e.isNoteOff()) --net[e.data1];
    }
    std::erase_if(net, [](const auto& kv) { return kv.second == 0; });
    return net;
}

/** The pitches of a resolved chord, ascending. */
inline std::vector<int> pitchesOf(const ResolvedChord& c) {
    std::vector<int> p;
    for (int i = 0; i < c.numNotes; ++i) p.push_back(c.notes[static_cast<std::size_t>(i)].pitch);
    return p;
}

/** The pitches currently sounding after a stream of events, ascending. */
inline std::vector<int> sounding(const std::vector<MidiEvent>& events) {
    std::vector<int> p;
    for (const auto& [pitch, count] : netSounding(events))
        if (count > 0) p.push_back(pitch);
    return p;
}

}  // namespace testhelpers
