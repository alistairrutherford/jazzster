# Jazzster

A playable jazz-chord instrument plugin (VST3 / AU / Standalone). Each key plays a full, voiced jazz chord in the
key you choose. See [PLAN.md](PLAN.md) for the full roadmap.

## Status: milestone 2

- 22-pad chord palette per key: 7 diatonic, 4 borrowed, 7 colour and 4 secondary-dominant chords.
- 4 voicing variations per chord. That is 1,056 voicings across 12 keys, all placed around middle C so any
  chord can follow any other.
- **Cascade** (roll/strum) with **Direction** (up, down, or alternate like a strum) and **Curve** (the roll
  speeds up or slows down). **Humanize** (performed timing and velocity) and **Touch** (velocity sensitivity).
- **Variations:** click a pad's dots, right-click a pad for a menu, use the < > arrows, the variation keys, or
  the **mod wheel** (4 zones; moving it re-voices a held chord). Changing a held chord's variation re-voices it.
- **Key map:** the **Layout** menu puts the chords from C1, C2 or C3. **Learn keys** moves any chord to any key:
  click a pad, then press a key. The map and variations are saved with your project.
- A built-in synthesised piano with reverb, plus MIDI out for DAWs that can record a plugin's MIDI.
- The voicings are a **generated starter set**: textbook jazz shapes with humanised velocity and timing.
  Recorded performances replace them in milestone 3.

## Keyboard layout (default)

| Notes | What they do |
|---|---|
| C2 - A#2 (36-46) | Row 1 pads: I ii iii IV V vi viiø, then bIII bVI bVII bvii |
| B2 - A3 (47-57) | Row 2 pads: I6/9 ii11 iii11 IVmaj7#11 Vsus VI11 VII7b9, then V7/V V7/vi V7/ii subV |
| A#3 - C#4 (58-61) | Choose variation 1-4 of the current chord (re-voices it while held) |
| Mod wheel | 4 zones choose variation 1-4 (can be switched off) |
| Everything else | Plays the piano directly, e.g. a melody over the chords |

## Build (macOS)

Needs Xcode. CMake and Ninja live in a project-local virtualenv:

```bash
uv venv .venv && uv pip install --python .venv/bin/python cmake ninja
```

```bash
export PATH="$PWD/.venv/bin:$PATH"
```

Unit tests (chord engine only, builds fast):

```bash
cmake -S . -B build/tests -G Ninja -DJAZZSTER_BUILD_PLUGIN=OFF && cmake --build build/tests && ./build/tests/tests/chordcore_tests
```

Plugin (downloads JUCE on first configure; copies the AU and VST3 into `~/Library/Audio/Plug-Ins`):

```bash
cmake -S . -B build/plugin -G Ninja -DCMAKE_BUILD_TYPE=Release -DJAZZSTER_BUILD_TESTS=OFF && cmake --build build/plugin
```

The standalone app is at `build/plugin/plugin/Jazzster_artefacts/Release/Standalone/Jazzster.app`.

## Layout

- `chordcore/`: pure C++ music theory, voicing library, palette and real-time chord engine (no JUCE).
- `plugin/`: the JUCE plugin: processor, synthesised piano, editor.
- `tests/`: Catch2 tests for chordcore.
- `tools/render.cpp`: headless smoke test. It plays a ii-V-I-vi through the real processor, checks the audio and
  MIDI out, and writes `render.wav`, `render.mid` and `editor.png`. Run it with
  `build/plugin/tools/jazzster_render_artefacts/Release/jazzster_render build/render`.
# jazzster
