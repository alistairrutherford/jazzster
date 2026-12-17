# Jazzster

**A jazz-chord instrument plugin.** Every key plays a full, voiced jazz chord in the key you choose: rich
voicings, rolled like a pianist's hands, with chord substitutions and key changes one pad away. Build
progressions, hear them through the built-in piano, and drag them into your DAW as MIDI.

VST3 and a standalone app, for macOS.

<p align="center">
  <img src="docs/screenshot.png" alt="Jazzster: a palette of 22 chord pads, playing controls, suggested key changes, a recorded take and a ii-V-I-vi chord sequence" width="900">
</p>

## Features

### Play
- **22 chord pads per key:** 7 diatonic chords, 4 borrowed chords, 7 colour chords (6/9, 11ths, #11, sus) and
  4 secondary dominants, including the tritone sub. Choose any of the 12 major keys.
- **4 voicings per chord:** shells, rootless voicings, open spreads, fourths and upper structures, all placed
  around middle C so any chord leads smoothly into any other. Choose one with the pad's dots, the < > arrows, the
  variation keys or the mod wheel.
- **Cascade:** roll each chord like a strum, up, down or alternating, over up to 600 ms. A curve makes the roll
  speed up or slow down.
- **Humanize and Touch:** performed timing and velocity in every voicing, and as much or as little velocity
  sensitivity as you like.
- **Melody over chords:** keys outside the chord zone play the piano directly.
- **Built-in piano** with room reverb, plus MIDI out for DAWs that record a plugin's MIDI.

### Shape your palette
- **Edit any pad:** right-click it to choose its chord (12 roots × 11 chord types), choose which voicing each
  variation uses, move it up or down an octave, or make it softer or louder. Drag one pad onto another to swap them.
- **Learn keys:** click a pad, press any key, and that chord moves there.
- **Presets:** 4 factory palettes (Standard, Evans Ballad, Neo-Soul, Modal Quartal), and your own.
- **Your own voicings:** record yourself playing, turn the recording into a voicing library with the included
  tool, and load it from the Settings menu (see [docs/voicings.md](docs/voicings.md)).

### Write
- **Suggested key changes:** play a chord and Jazzster shows the keys it can lead to: as the V of a new key, as a
  tritone sub, or as a pivot chord. Click one to change key.
- **Chord sequence:** drag pads onto the lane to build a progression, or turn on **Capture** and just play. Click
  a step to hear it, drag to reorder, drag an edge to change its length, right-click for more. **Play** loops it,
  following your DAW's song position while it plays. Change the key and the whole progression transposes.
- **Record MIDI:** press **Record** and play. The take follows your DAW's tempo and bars.
- **Drag to your DAW:** the take and the sequence both appear as small piano rolls. Drag either into an arrangement
  to drop it in as a MIDI clip, or click it to save a `.mid` file. This works in Ableton Live too, which doesn't
  record MIDI from plugins.

### Built for the studio
- **Help footer:** point at any control and the strip along the bottom says what it does and what its settings
  mean. With nothing pointed at, it shows which keys play chords and pick voicings.
- **Resizable window**, 60% to 200%. The window size, palette, key map, sequence and voicing library are all saved
  with your project.
- **Real-time safe:** no memory allocation on the audio thread, no stuck notes (even when keys are remapped
  mid-chord or the plugin is bypassed while chords are held), and damaged saved state loads safely.
- **Light on CPU:** about 3.4% of one core at 48 kHz on an Apple M3.
- **Validated** with pluginval at its strictest level (10).

## Quick start

1. Build and install the plugin (below), then rescan plugins in your DAW.
2. Put **Jazzster** on an instrument track and pick a key.
3. Play C2 to A3: each key is a chord. A#3 to C#4 pick the voicing of the chord you're holding.
4. Drag a few pads onto the chord sequence, press **Play**, then drag the clip on the right into your arrangement.

## Default keyboard layout

| Notes | What they do |
|---|---|
| C2 to A#2 (36-46) | Top row of pads: I ii iii IV V vi viiø, then bIII bVI bVII bvii |
| B2 to A3 (47-57) | Bottom row: the colour chords, then V7/V V7/vi V7/ii subV |
| A#3 to C#4 (58-61) | Voicing 1 to 4 of the current chord (re-voices it while held) |
| Mod wheel | 4 zones pick voicing 1 to 4 (can be switched off) |
| Everything else | Plays the piano directly |

The chords can start at C1, C2 or C3 (Settings menu), and Learn keys moves any chord to any key.

## Build and install (macOS)

You need Xcode and [uv](https://docs.astral.sh/uv/). CMake and Ninja go in a virtualenv inside the project:

```bash
uv venv .venv && uv pip install --python .venv/bin/python cmake ninja
```

```bash
export PATH="$PWD/.venv/bin:$PATH"
```

Build the plugin. The first configure downloads JUCE. The build copies the VST3 into
`~/Library/Audio/Plug-Ins/VST3`, where your DAWs find it:

```bash
cmake -S . -B build/plugin -G Ninja -DCMAKE_BUILD_TYPE=Release -DJAZZSTER_BUILD_TESTS=OFF && cmake --build build/plugin
```

The standalone app is at `build/plugin/plugin/Jazzster_artefacts/Release/Standalone/Jazzster.app`.

**Ableton Live:** open **Settings > Plug-Ins**. Under Plug-In Sources, turn on the VST3 system folders, then press
**Rescan**. Jazzster appears in the browser under **Plug-Ins > VST3 > Alistair Rutherford**. After rebuilding,
rescan again, or restart Live, to load the new build.

## Development

The chord engine (`chordcore/`) is plain C++20 with no JUCE, and has its own fast-building tests:

```bash
cmake -S . -B build/tests -G Ninja -DJAZZSTER_BUILD_PLUGIN=OFF && cmake --build build/tests && ./build/tests/tests/chordcore_tests
```

Checks to run before a release:

| Check | How |
|---|---|
| Unit tests | `./build/tests/tests/chordcore_tests` |
| Render and round trips | `build/plugin/tools/jazzster_render_artefacts/Release/jazzster_render build/render` |
| Real-time safety, CPU, robustness | `build/plugin/tools/jazzster_stress_artefacts/Release/jazzster_stress` (`--quick` for a short run) |
| pluginval, strictness 10 | `pluginval --strictness-level 10 --validate ~/Library/Audio/Plug-Ins/VST3/Jazzster.vst3` |

- `jazzster_render` plays the real processor offline. It checks the audio, MIDI, saved state, presets, voicing
  libraries, recording, chord sequence and help footer, and writes WAV, MIDI and PNG files, including the screenshot above.
- `jazzster_stress` plays dense random MIDI at 44.1 to 192 kHz with block sizes from 1 to 2048 samples, while a
  host transport starts, stops and jumps and a second thread does everything the UI can. It fails on any heap
  allocation on the audio thread, any stuck note or any bad audio.

### Layout

| Folder | What's in it |
|---|---|
| `chordcore/` | Music theory, voicing library, palette, key-change suggestions, real-time chord engine, take recorder and chord sequence |
| `plugin/` | The JUCE plugin: processor, piano, editor, presets, library files, recording import and MIDI export |
| `tests/` | Catch2 tests for `chordcore` |
| `tools/` | The render, stress and voicing-library tools |
| `docs/` | The voicing-library guide and the screenshot |

[PLAN.md](PLAN.md) has the design and roadmap.

## Status

Milestone 6 of the roadmap is done, and the plugin is fully playable. Still to come:
- A recorded voicing library. The built-in voicings are a generated starter set: textbook shapes with humanised
  timing and velocity.
- Signed, notarised installers.
- A Windows release. The code builds and passes pluginval on Windows, but there's no installer yet.

## Licence

Jazzster is built on [JUCE](https://juce.com), which is dual-licensed: AGPLv3, or a commercial JUCE licence. Releasing
Jazzster as closed-source needs a commercial JUCE licence; releasing it as open source under the AGPL doesn't.
