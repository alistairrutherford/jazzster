#pragma once

#include <chordcore/Palette.h>
#include <juce_core/juce_core.h>

#include <array>
#include <vector>

/**
 * A preset is a whole playing setup: the palette (chords, voicings, octave and velocity per pad), the
 * selected variation of each pad, the key and the playing controls. It does not change the sound
 * (room, volume) or the key map.
 *
 * User presets are .jazzster files (JSON) in:
 *   macOS:   ~/Library/Application Support/Jazzster/Presets
 *   Windows: %APPDATA%\Jazzster\Presets
 */
struct Preset {
    juce::String name = "Untitled";
    bool factory = false;

    chordcore::PaletteLayout layout = chordcore::PaletteLayout::standard();
    std::array<int, chordcore::kNumSlots> variations{};
    int key = 0;
    float cascadeMs = 0.0f;
    float cascadeCurve = 0.0f;
    int cascadeDirection = 0;  // 0 up, 1 down, 2 alternate
    float humanize = 1.0f;
    float touch = 0.8f;
};

namespace presets {

juce::var toVar(const Preset& preset);
juce::String toJson(const Preset& preset);
bool fromJson(const juce::String& json, Preset& out, juce::String& error);

/** Standard, Evans Ballad, Neo-Soul, Modal Quartal. */
const std::vector<Preset>& factory();

juce::File userFolder();
/** User presets in the user folder, sorted by name. Unreadable files are skipped. */
std::vector<Preset> loadUser(const juce::File& folder = userFolder());
/** Writes `<folder>/<name>.jazzster`, replacing a preset of the same name. */
bool saveUser(const Preset& preset, juce::String& error, const juce::File& folder = userFolder());

}  // namespace presets
