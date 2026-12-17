// jazzster_stress: hardening checks for the real-time path.
//
//  1. Real-time safety: plays dense random MIDI through the processor at many sample rates and block
//     sizes (including 1 sample and sizes that change every block), on its own "audio" thread, while
//     another thread edits the palette, changes presets, parameters and key maps, loads voicing
//     libraries and starts/stops recording, as the UI would. Every heap allocation on the audio thread
//     is counted (via the allochook dylib) and must be zero. Afterwards no note may be left sounding.
//  2. CPU: times a dense performance and reports the load against the real-time budget.
//  3. Robustness: bypass in the middle of held chords, corrupt saved state, empty blocks.
//
// Usage: jazzster_stress [--quick]

#include "CheckReport.h"
#include "LibraryIO.h"
#include "PluginProcessor.h"
#include "Presets.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <dlfcn.h>
#include <execinfo.h>
#include <mach-o/dyld.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <random>
#include <thread>

namespace {

using CE = chordcore::ChordEngine;

// ---------------------------------------------------------------------------------------------- allocation hook

struct AllocHook {
    void (*begin)() = nullptr;
    void (*end)() = nullptr;
    long (*count)() = nullptr;
    int (*firstStack)(void**, int) = nullptr;

    bool loaded() const { return begin && end && count && firstStack; }

    static AllocHook find() {
        AllocHook h;
        h.begin = reinterpret_cast<void (*)()>(dlsym(RTLD_DEFAULT, "jazz_alloc_guard_begin"));
        h.end = reinterpret_cast<void (*)()>(dlsym(RTLD_DEFAULT, "jazz_alloc_guard_end"));
        h.count = reinterpret_cast<long (*)()>(dlsym(RTLD_DEFAULT, "jazz_alloc_count"));
        h.firstStack = reinterpret_cast<int (*)(void**, int)>(dlsym(RTLD_DEFAULT, "jazz_alloc_first_stack"));
        return h;
    }
};

/** Re-runs this program with the allocation hook preloaded (a dylib can only interpose at launch). */
void relaunchWithHook(char** argv) {
    if (std::getenv("JAZZSTER_STRESS_CHILD") != nullptr) return;
    char exe[4096];
    std::uint32_t size = sizeof(exe);
    if (_NSGetExecutablePath(exe, &size) != 0) return;
    setenv("DYLD_INSERT_LIBRARIES", JAZZSTER_ALLOCHOOK_PATH, 1);
    setenv("JAZZSTER_STRESS_CHILD", "1", 1);
    execv(exe, argv);
}

// ---------------------------------------------------------------------------------------------- checks

int failures = 0;
void check(bool ok, const juce::String& what) {
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
    if (!ok) {
        ++failures;
        checkreport::annotate("error", "jazzster_stress", what);
    }
}

void setParam(JazzsterProcessor& p, const char* id, float value) { p.setParameterValue(id, value); }

// ---------------------------------------------------------------------------------------------- random performance

struct TimedMessage {
    juce::int64 sample;
    juce::MidiMessage message;
};

/**
 * A dense, messy performance: overlapping chord triggers on every pad, variation keys, mod wheel sweeps,
 * pedal, pitch bend, aftertouch, melody notes, the occasional all-notes-off, and program changes.
 * Every note and the pedal are released before `lengthSeconds`.
 */
std::vector<TimedMessage> randomPerformance(std::mt19937& rng, double rate, double lengthSeconds, double eventsPerSecond) {
    std::vector<TimedMessage> out;
    auto at = [&](double seconds, juce::MidiMessage m) {
        out.push_back({static_cast<juce::int64>(seconds * rate), std::move(m)});
    };
    std::uniform_real_distribution<double> uni(0.0, 1.0);
    auto rnd = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };

    const double end = lengthSeconds - 0.5;
    bool pedal = false;
    for (double t = 0.0; t < end; t += -std::log(1.0 - uni(rng)) / eventsPerSecond) {
        const int channel = rnd(1, 2);
        const double r = uni(rng);
        auto noteFor = [&](int note, double minLen, double maxLen) {
            at(t, juce::MidiMessage::noteOn(channel, note, static_cast<juce::uint8>(rnd(1, 127))));
            at(std::min(end, t + minLen + uni(rng) * (maxLen - minLen)), juce::MidiMessage::noteOff(channel, note));
        };
        if (r < 0.45) noteFor(rnd(CE::kFirstSlotNote, CE::kFirstSlotNote + chordcore::kNumSlots - 1), 0.03, 2.0);
        else if (r < 0.55) noteFor(rnd(CE::kFirstVariationNote, CE::kFirstVariationNote + 3), 0.01, 0.3);
        else if (r < 0.65) noteFor(rnd(62, 100), 0.02, 1.0);
        else if (r < 0.75) at(t, juce::MidiMessage::controllerEvent(channel, 1, rnd(0, 127)));
        else if (r < 0.80) {
            pedal = !pedal;
            at(t, juce::MidiMessage::controllerEvent(channel, 64, pedal ? 127 : 0));
        } else if (r < 0.86) at(t, juce::MidiMessage::pitchWheel(channel, rnd(0, 16383)));
        else if (r < 0.90) at(t, juce::MidiMessage::channelPressureChange(channel, rnd(0, 127)));
        else if (r < 0.93) at(t, juce::MidiMessage::aftertouchChange(channel, rnd(0, 127), rnd(0, 127)));
        else if (r < 0.95) at(t, juce::MidiMessage::allNotesOff(channel));
        else if (r < 0.97) at(t, juce::MidiMessage::programChange(channel, rnd(0, 127)));
        else noteFor(rnd(0, 127), 0.0, 0.05);  // anything, including zero-length notes
    }
    for (int ch = 1; ch <= 2; ++ch) at(end, juce::MidiMessage::controllerEvent(ch, 64, 0));
    std::stable_sort(out.begin(), out.end(), [](const TimedMessage& a, const TimedMessage& b) { return a.sample < b.sample; });
    return out;
}

// ---------------------------------------------------------------------------------------------- one scenario

struct ScenarioResult {
    long allocations = 0;
    bool finite = true;
    float peak = 0.0f;
    float tailPeak = 0.0f;
    int unbalancedNotes = 0;
    juce::int64 blocks = 0;
};

/** What the UI thread does while audio runs. Uses only message-thread API, as the editor would. */
void uiChaos(JazzsterProcessor& proc, std::atomic<bool>& stop, unsigned seed) {
    std::mt19937 rng(seed);
    auto rnd = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
    const auto factory = presets::factory();
    chordcore::VoicingLibrary custom = chordcore::VoicingLibrary::builtIn();
    custom.name = "Stress";
    const auto customJson = jazzio::libraryToJson(custom);

    // JAZZSTER_STRESS_UI_OPS="0,3,5" limits the UI thread to those actions (for narrowing down a failure).
    std::vector<int> ops;
    if (const char* only = std::getenv("JAZZSTER_STRESS_UI_OPS"))
        for (const auto& t : juce::StringArray::fromTokens(only, ",", "")) ops.push_back(t.getIntValue());
    else
        for (int i = 0; i <= 14; ++i) ops.push_back(i);
    if (ops.empty() || (ops.size() == 1 && ops[0] < 0)) return;

    while (!stop.load()) {
        auto& engine = proc.engine();
        switch (ops[static_cast<std::size_t>(rnd(0, static_cast<int>(ops.size()) - 1))]) {
            case 0: {
                auto layout = proc.paletteLayout();
                const auto slot = static_cast<std::size_t>(rnd(0, chordcore::kNumSlots - 1));
                layout.slots[slot] = chordcore::makeSlot({rnd(0, 6), rnd(-1, 1)}, static_cast<chordcore::Quality>(rnd(0, chordcore::numQualities - 1)));
                layout.slots[slot].octaveShift = rnd(-1, 1);
                layout.slots[slot].velocityPercent = rnd(50, 150);
                proc.setPaletteLayout(layout);
                break;
            }
            case 1: {
                auto layout = proc.paletteLayout();
                layout.slots[static_cast<std::size_t>(rnd(0, chordcore::kNumSlots - 1))].empty = true;
                proc.setPaletteLayout(layout);
                break;
            }
            case 2: proc.applyPreset(factory[static_cast<std::size_t>(rnd(0, static_cast<int>(factory.size()) - 1))]); break;
            case 3: setParam(proc, ParamIDs::key, static_cast<float>(rnd(0, 11))); break;
            case 4:
                setParam(proc, ParamIDs::cascade, static_cast<float>(rnd(0, 600)));
                setParam(proc, ParamIDs::cascadeCurve, rnd(-100, 100) / 100.0f);
                setParam(proc, ParamIDs::cascadeDirection, static_cast<float>(rnd(0, 2)));
                setParam(proc, ParamIDs::humanize, rnd(0, 100) / 100.0f);
                setParam(proc, ParamIDs::room, rnd(0, 100) / 100.0f);
                break;
            case 5: engine.requestVariation(rnd(0, chordcore::kNumSlots - 1), rnd(0, 3)); break;
            case 6: engine.setSlotNote(rnd(0, chordcore::kNumSlots - 1), rnd(0, 127)); break;
            case 7: engine.setLayout(rnd(0, 2) * 12 + 24); break;
            case 8: {
                juce::String error;
                if (rnd(0, 1) == 0) proc.loadVoicingLibrary(customJson, error);
                else proc.useBuiltInVoicings();
                break;
            }
            case 9:
                if (proc.isRecording()) proc.stopRecording();
                else proc.startRecording();
                break;
            case 10: proc.collectTake(); break;
            case 11: {
                // A click on a pad: press and release.
                const int note = engine.slotNote(rnd(0, chordcore::kNumSlots - 1));
                proc.inputKeyboard.noteOn(1, note, 0.8f);
                std::this_thread::sleep_for(std::chrono::microseconds(rnd(100, 3000)));
                proc.inputKeyboard.noteOff(1, note, 0.0f);
                break;
            }
            case 12: {
                // A new chord sequence: up to 64 steps of chords and rests, 1 to 16 beats each.
                chordcore::Sequence sequence;
                for (int i = rnd(0, chordcore::kMaxSequenceSteps); i > 0; --i)
                    sequence.append({rnd(-1, chordcore::kNumSlots - 1), rnd(0, 3), rnd(1, chordcore::kMaxStepBeats)});
                proc.setSequence(sequence);
                break;
            }
            case 13: proc.setSequencePlaying(!proc.isSequencePlaying()); break;
            case 14: {
                // A click on a step in the lane: hear it, then let go.
                proc.auditionChord(rnd(0, chordcore::kNumSlots - 1), rnd(0, 3));
                std::this_thread::sleep_for(std::chrono::microseconds(rnd(100, 3000)));
                proc.stopAudition();
                break;
            }
        }
        std::this_thread::sleep_for(std::chrono::microseconds(rnd(200, 2000)));
    }
    // The UI goes quiet for the tail: nothing may keep sounding after this.
    proc.setSequencePlaying(false);
    proc.stopAudition();
}

/** A host transport that the audio thread starts, stops and moves around now and then. */
struct StressHost : juce::AudioPlayHead {
    double rate = 48000.0, bpm = 120.0, ppq = 0.0;
    bool playing = false;

    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setBpm(bpm);
        info.setIsPlaying(playing);
        info.setPpqPosition(ppq);
        info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
        info.setPpqPositionOfLastBarStart(std::floor(ppq / 4.0) * 4.0);
        return info;
    }
};

ScenarioResult runScenario(const AllocHook& hook, double rate, int blockSize, double seconds, unsigned seed) {
    ScenarioResult result;
    std::mt19937 rng(seed);
    const int maxBlock = blockSize > 0 ? blockSize : 2048;
    const double tailSeconds = 8.0;

    JazzsterProcessor proc;
    proc.setPlayConfigDetails(0, 2, rate, maxBlock);
    proc.prepareToPlay(rate, maxBlock);
    setParam(proc, ParamIDs::room, 1.0f);
    setParam(proc, ParamIDs::humanize, 1.0f);
    setParam(proc, ParamIDs::cascade, 600.0f);
    proc.startRecording();
    StressHost host;
    host.rate = rate;
    proc.setPlayHead(&host);

    const auto performance = randomPerformance(rng, rate, seconds, 25.0);
    const juce::int64 total = static_cast<juce::int64>((seconds + tailSeconds) * rate);
    const juce::int64 tailStart = total - static_cast<juce::int64>(0.5 * rate);

    std::atomic<bool> stopUi{false};
    std::thread ui([&] { uiChaos(proc, stopUi, seed * 7u + 1u); });

    // The "host": one audio buffer and one MIDI buffer, reused, as plugin wrappers do.
    juce::AudioBuffer<float> buffer(2, maxBlock);
    juce::MidiBuffer midi;
    midi.ensureSize(8192);
    std::array<std::array<int, 128>, 16> sounding{};
    std::size_t next = 0;
    std::uniform_int_distribution<int> variable(0, 1024);

    std::thread audio([&] {
        for (juce::int64 pos = 0; pos < total;) {
            const int n = static_cast<int>(std::min<juce::int64>(blockSize > 0 ? blockSize : variable(rng), total - pos));
            midi.clear();
            while (next < performance.size() && performance[next].sample < pos + n) {
                const auto& m = performance[next++];
                midi.addEvent(m.message, static_cast<int>(std::max<juce::int64>(0, m.sample - pos)));
            }
            if (pos >= static_cast<juce::int64>(seconds * rate)) stopUi.store(true);  // quiet for the tail

            // The transport: now and then it starts, stops, jumps (loop braces, locating) or changes tempo.
            if (std::uniform_int_distribution<int>(0, 400)(rng) == 0) host.playing = !host.playing;
            if (std::uniform_int_distribution<int>(0, 300)(rng) == 0) host.ppq = std::uniform_real_distribution<double>(-2.0, 200.0)(rng);
            if (std::uniform_int_distribution<int>(0, 500)(rng) == 0) host.bpm = std::uniform_real_distribution<double>(40.0, 300.0)(rng);

            buffer.setSize(2, n, false, false, true);
            if (hook.loaded()) hook.begin();
            proc.processBlock(buffer, midi);
            if (hook.loaded()) hook.end();
            if (host.playing) host.ppq += n * host.bpm / 60.0 / rate;
            ++result.blocks;

            for (const auto meta : midi) {
                const auto m = meta.getMessage();
                auto& count = sounding[static_cast<std::size_t>(m.getChannel() - 1)];
                if (m.isNoteOn()) ++count[static_cast<std::size_t>(m.getNoteNumber())];
                else if (m.isNoteOff()) --count[static_cast<std::size_t>(m.getNoteNumber())];
            }
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i) {
                    const float x = buffer.getSample(ch, i);
                    result.finite &= std::isfinite(x);
                    result.peak = std::max(result.peak, std::abs(x));
                    if (pos + i >= tailStart) result.tailPeak = std::max(result.tailPeak, std::abs(x));
                }
            pos += n;
        }
    });
    audio.join();
    stopUi.store(true);
    ui.join();
    proc.setPlayHead(nullptr);

    for (const auto& channel : sounding)
        for (int c : channel) result.unbalancedNotes += c != 0;
    return result;
}

// ---------------------------------------------------------------------------------------------- CPU

void measureCpu(double rate, int blockSize, double seconds) {
    std::mt19937 rng(99);
    JazzsterProcessor proc;
    proc.setPlayConfigDetails(0, 2, rate, blockSize);
    proc.prepareToPlay(rate, blockSize);
    setParam(proc, ParamIDs::room, 0.6f);
    setParam(proc, ParamIDs::cascade, 120.0f);
    const auto performance = randomPerformance(rng, rate, seconds, 12.0);

    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    midi.ensureSize(8192);
    std::size_t next = 0;
    double totalCpu = 0.0;
    const juce::int64 total = static_cast<juce::int64>(seconds * rate);
    std::vector<double> times;
    times.reserve(static_cast<std::size_t>(total / blockSize + 1));
    for (juce::int64 pos = 0; pos < total; pos += blockSize) {
        midi.clear();
        while (next < performance.size() && performance[next].sample < pos + blockSize) {
            const auto& m = performance[next++];
            midi.addEvent(m.message, static_cast<int>(m.sample - pos));
        }
        const auto t0 = std::chrono::steady_clock::now();
        proc.processBlock(buffer, midi);
        const double cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        totalCpu += cpu;
        times.push_back(cpu);
    }
    std::sort(times.begin(), times.end());
    const double budget = blockSize / rate;
    auto percentile = [&](double p) {
        return times[std::min(times.size() - 1, static_cast<std::size_t>(p * static_cast<double>(times.size())))] / budget * 100.0;
    };
    const double load = totalCpu / seconds * 100.0;
    std::cout << "  cpu   " << rate / 1000.0 << " kHz, " << blockSize << "-sample blocks: average " << juce::String(load, 2)
              << "% of one core; blocks use " << juce::String(percentile(0.99), 1) << "% (99th percentile), "
              << juce::String(percentile(0.999), 1) << "% (99.9th), " << juce::String(times.back() / budget * 100.0, 1)
              << "% (worst) of their time budget\n";
    // The worst single block is measured on a normal (not real-time) thread, so the OS can pre-empt it:
    // judge by the 99.9th percentile.
    const juce::String summary = juce::String(rate / 1000.0) + " kHz, " + juce::String(blockSize) + "-sample blocks: " +
                                 juce::String(load, 2) + "% average, " + juce::String(percentile(0.999), 1) +
                                 "% of the block budget at the 99.9th percentile";
    const bool fast = load < 15.0 && percentile(0.999) < 50.0;
    if (checkreport::onGitHubActions()) {
        // Shared CI machines are too noisy to fail a build on timing: report it instead.
        std::cout << (fast ? "  ok    " : "  WARN  ") << "CPU load is comfortably real-time\n";
        checkreport::annotate(fast ? "notice" : "warning", "jazzster_stress CPU", summary);
    } else {
        check(fast, "CPU load is comfortably real-time");
    }
}

// ---------------------------------------------------------------------------------------------- robustness

void checkBypass() {
    constexpr double rate = 48000.0;
    constexpr int block = 256;
    JazzsterProcessor proc;
    proc.setPlayConfigDetails(0, 2, rate, block);
    proc.prepareToPlay(rate, block);
    juce::AudioBuffer<float> buffer(2, block);
    std::array<int, 128> sounding{};
    auto count = [&](const juce::MidiBuffer& m) {
        for (const auto meta : m) {
            const auto msg = meta.getMessage();
            if (msg.isNoteOn()) ++sounding[static_cast<std::size_t>(msg.getNoteNumber())];
            else if (msg.isNoteOff()) --sounding[static_cast<std::size_t>(msg.getNoteNumber())];
        }
    };

    // Hold a chord, bypass, release the key while bypassed, then un-bypass.
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, CE::kFirstSlotNote, static_cast<juce::uint8>(100)), 0);
    proc.processBlock(buffer, midi);
    count(midi);
    for (int b = 0; b < 40; ++b) {  // let the cascade finish
        midi.clear();
        proc.processBlock(buffer, midi);
        count(midi);
    }
    const bool chordPlaying = std::any_of(sounding.begin(), sounding.end(), [](int c) { return c > 0; });

    midi.clear();
    proc.processBlockBypassed(buffer, midi);
    count(midi);
    midi.clear();
    midi.addEvent(juce::MidiMessage::noteOff(1, CE::kFirstSlotNote), 0);
    proc.processBlockBypassed(buffer, midi);
    count(midi);
    const bool silentWhileBypassed = buffer.getMagnitude(0, block) == 0.0f;

    float after = 0.0f;
    for (int b = 0; b < 200; ++b) {  // 1 s
        midi.clear();
        proc.processBlock(buffer, midi);
        count(midi);
        if (b > 150) after = std::max(after, buffer.getMagnitude(0, block));
    }
    sounding[CE::kFirstSlotNote] = 0;  // the trigger key's own note-off passes through while bypassed
    const bool balanced = std::all_of(sounding.begin(), sounding.end(), [](int c) { return c == 0; });
    check(chordPlaying, "bypass test: chord was sounding before bypass");
    check(silentWhileBypassed, "bypassed output is silent");
    check(balanced, "bypassing releases held chords (MIDI out has a note-off for every note-on)");
    check(after < 1e-3f, "no notes ring on after un-bypassing (peak " + juce::String(after, 5) + ")");
}

void checkCorruptState() {
    std::mt19937 rng(1234);
    JazzsterProcessor good;
    juce::MemoryBlock valid;
    good.getStateInformation(valid);

    int survived = 0;
    constexpr int kTrials = 300;
    for (int trial = 0; trial < kTrials; ++trial) {
        juce::MemoryBlock data(valid);
        auto* bytes = static_cast<juce::uint8*>(data.getData());
        switch (trial % 4) {
            case 0:  // random bytes
                for (std::size_t i = 0; i < data.getSize(); ++i) bytes[i] = static_cast<juce::uint8>(rng());
                break;
            case 1:  // truncated
                data.setSize(static_cast<std::size_t>(rng()) % data.getSize());
                break;
            case 2:  // a few bit flips
                for (int i = 0; i < 8; ++i) bytes[static_cast<std::size_t>(rng()) % data.getSize()] ^= static_cast<juce::uint8>(1u << (rng() % 8));
                break;
            case 3: {  // well-formed state full of nonsense values
                juce::ValueTree state("JazzsterState");
                state.setProperty("variations", "9,-4,x,,,,,,,,,,,,,,,,,,,,,,,,,,99", nullptr);
                state.setProperty("slotNotes", "999,-1,abc", nullptr);
                state.setProperty("variationBaseNote", 5000, nullptr);
                state.setProperty("palette", "{\"slots\": [{\"quality\": \"nope\", \"step\": 99, \"octave\": 50}]}", nullptr);
                state.setProperty("voicingLibrary",
                                  "{\"format\": \"jazzster-voicings\", \"families\": {\"maj7\": [{\"notes\": [[999, -5, 1e9]]}]}}",
                                  nullptr);
                state.setProperty("uiScale", -3.0, nullptr);
                state.setProperty("key", 400, nullptr);
                data.reset();
                juce::AudioProcessor::copyXmlToBinary(*state.createXml(), data);
                break;
            }
        }
        JazzsterProcessor proc;
        proc.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        proc.setPlayConfigDetails(0, 2, 48000.0, 128);
        proc.prepareToPlay(48000.0, 128);
        juce::AudioBuffer<float> buffer(2, 128);
        juce::MidiBuffer midi;
        for (int s = 0; s < chordcore::kNumSlots; ++s)
            midi.addEvent(juce::MidiMessage::noteOn(1, proc.engine().slotNote(s), static_cast<juce::uint8>(90)), s);
        proc.processBlock(buffer, midi);
        bool finite = true;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 128; ++i) finite &= std::isfinite(buffer.getSample(ch, i));
        bool sane = finite && proc.editorScale() >= 0.5f && proc.editorScale() <= 2.5f;
        for (int s = 0; s < chordcore::kNumSlots; ++s) {
            sane &= proc.engine().slotNote(s) >= 0 && proc.engine().slotNote(s) <= 127;
            sane &= proc.engine().variation(s) >= 0 && proc.engine().variation(s) < chordcore::kVariationsPerChord;
        }
        survived += sane;
    }
    check(survived == kTrials, "loads " + juce::String(kTrials) + " corrupt saved states without crashing, and stays sane (" +
                                   juce::String(survived) + ")");
}

void checkEmptyAndOddBlocks() {
    JazzsterProcessor proc;
    proc.setPlayConfigDetails(0, 2, 44100.0, 512);
    proc.prepareToPlay(44100.0, 512);
    juce::AudioBuffer<float> empty(2, 0);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, CE::kFirstSlotNote, static_cast<juce::uint8>(100)), 0);
    proc.processBlock(empty, midi);  // a zero-length block that still carries MIDI
    juce::AudioBuffer<float> mono(1, 512);
    midi.clear();
    proc.processBlock(mono, midi);
    // Re-preparing at a new rate while a chord is held must not leave it ringing.
    proc.prepareToPlay(96000.0, 64);
    juce::AudioBuffer<float> buffer(2, 64);
    float peak = 0.0f;
    for (int b = 0; b < 20; ++b) {
        midi.clear();
        proc.processBlock(buffer, midi);
        peak = std::max(peak, buffer.getMagnitude(0, 64));
    }
    check(peak == 0.0f, "zero-length and mono blocks are handled; re-preparing silences held chords");
}

}  // namespace

int main(int argc, char** argv) {
    relaunchWithHook(argv);
    juce::ScopedJuceInitialiser_GUI gui;
    const bool quick = argc > 1 && juce::String(argv[1]) == "--quick";

    const auto hook = AllocHook::find();
    check(hook.loaded(), "allocation hook is loaded");

    std::cout << "Real-time safety (audio thread + a thread editing everything, as the UI does):\n";
    const std::vector<double> rates = quick ? std::vector<double>{48000.0} : std::vector<double>{44100.0, 48000.0, 96000.0, 192000.0};
    const std::vector<int> blocks{1, 7, 64, 512, 2048, 0};
    unsigned seed = 1;
    for (double rate : rates)
        for (int block : blocks) {
            const double seconds = block > 0 && block < 64 ? 2.0 : (quick ? 4.0 : 12.0);
            const auto r = runScenario(hook, rate, block, seconds, seed++);
            const auto name = juce::String(rate / 1000.0) + " kHz, " + (block > 0 ? juce::String(block) + "-sample" : juce::String("variable")) +
                              " blocks (" + juce::String(r.blocks) + " blocks)";
            const bool ok = r.allocations == 0 && r.finite && r.peak <= 1.0f && r.unbalancedNotes == 0 && r.tailPeak < 1e-3f;
            check(ok, name + ": peak " + juce::String(r.peak, 2) + ", tail " + juce::String(r.tailPeak, 5) +
                          (r.unbalancedNotes ? ", " + juce::String(r.unbalancedNotes) + " stuck notes" : juce::String()) +
                          (r.finite ? juce::String() : ", NaN/inf"));
        }
    const long allocations = hook.loaded() ? hook.count() : -1;
    check(allocations == 0, "no heap allocations on the audio thread (" + juce::String(allocations) + ")");
    if (allocations > 0) {
        void* frames[48];
        const int n = hook.firstStack(frames, 48);
        char** symbols = backtrace_symbols(frames, n);
        std::cout << "  first allocation:\n";
        for (int i = 0; i < n; ++i) std::cout << "    " << symbols[i] << "\n";
        free(symbols);
    }

    std::cout << "CPU:\n";
    measureCpu(48000.0, 512, quick ? 10.0 : 60.0);
    measureCpu(96000.0, 64, quick ? 5.0 : 20.0);

    std::cout << "Robustness:\n";
    checkBypass();
    checkCorruptState();
    checkEmptyAndOddBlocks();

    std::cout << (failures == 0 ? "ALL CHECKS PASSED" : "SOME CHECKS FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
