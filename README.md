# Jazzster

A playable jazz-chord instrument plugin (VST3 / AU / Standalone). Each key plays a full, voiced jazz chord in the
key you choose. See [PLAN.md](PLAN.md) for the full roadmap.

## Status: 1.0 release candidate (milestone 5)

- 22-pad chord palette per key: 7 diatonic, 4 borrowed, 7 colour and 4 secondary-dominant chords.
- 4 voicing variations per chord, all placed around middle C so any chord can follow any other.
- **Cascade** (roll/strum) with **Direction** (up, down, or alternate like a strum) and **Curve** (the roll
  speeds up or slows down). **Humanize** (performed timing and velocity) and **Touch** (velocity sensitivity).
- **Variations:** click a pad's dots, use the < > arrows, the variation keys, or the **mod wheel** (4 zones;
  moving it re-voices a held chord). Changing a held chord's variation re-voices it.
- **Edit the palette:** right-click a pad to change its chord (any of 12 roots x 11 chord types), pick which
  voicing each variation uses, move it up or down an octave, make it softer or louder, restore it, or clear it.
  Click an empty pad to add a chord. Drag a pad onto another to swap them.
- **Presets:** 4 factory presets (Standard, Evans Ballad, Neo-Soul, Modal Quartal). **Save** stores the palette,
  voicing choices, key and playing controls as a `.jazzster` file in
  `~/Library/Application Support/Jazzster/Presets`. The preset name shows `*` once you change something.
- **Suggested key changes:** play a chord and up to 4 cards show keys it leads to (the chord is the V of the
  new key, a tritone sub into it, or a pivot chord it shares). Click a card to change key.
- **Settings menu:** put the chords from C1, C2 or C3, reset variations, restore the standard palette, and load,
  export or drop a **voicing library** (JSON). A loaded library is saved with your project.
- **Learn keys** moves any chord to any key: click a pad, then press a key. The map, palette and variations are
  saved with your project.
- **Record MIDI:** press **Record**, play, press **Stop**. The take appears as a small piano roll: **drag it into
  your DAW** to drop it in as a MIDI clip, or click it to save a `.mid` file or clear it. Recording captures
  exactly what Jazzster plays (chords, cascades, pass-through notes, pedal). While the host is playing, the take
  follows its tempo and keeps its place in the bar; otherwise it starts at the first note. Takes are rounded up
  to whole bars.
- **Resizable window:** drag the bottom-right corner (60% to 200%). The size is saved with your project.
- **Host-safe:** no memory allocation on the audio thread, and no stuck notes. That holds when keys are remapped
  mid-chord, when the same key arrives from the host and the UI at once, and when the plugin is bypassed while
  chords are held. Damaged saved state loads safely.
- A built-in synthesised piano with reverb, plus MIDI out for DAWs that can record a plugin's MIDI. In DAWs that
  can't (e.g. Ableton Live), use Record and drag the take into a MIDI track.
- The built-in voicings are still a **generated starter set**: textbook jazz shapes with humanised velocity and
  timing. Record your own with the voicing tool below and load them from the Settings menu.

## Recording your own voicings

`jazzster_voicings` turns a MIDI recording of a pianist into a voicing library:

```bash
V=build/plugin/tools/jazzster_voicings_artefacts/Release/jazzster_voicings
```

1. Write a take sheet, then edit the names and styles to match what you'll play:

   ```bash
   $V template takes.txt
   ```

   Each line is `<family> <root> <name> | <style>`, e.g. `13 G 13 | Shell + 3-13-9`. Families: maj7 6/9 maj7#11
   m7 m11 9 13 7b9 7alt sus m7b5. Any root works; voicings are stored relative to it.
2. Record the chords in the sheet's order into a MIDI file, lifting every key between chords. The pedal is
   ignored. Per-note velocity and timing spread are kept.
3. Import the recording. Recorded families replace the generated ones; add `--append` to keep both, or
   `--base lib.json` to build on an earlier library:

   ```bash
   $V import session.mid takes.txt my-voicings.json --name "My voicings"
   ```

4. Check how smoothly the voicings lead into the rest of the palette (the furthest ones are listed):

   ```bash
   $V check my-voicings.json
   ```

5. In the plugin, open **Settings > Load voicing library...** and choose the file.

`$V export-builtin builtin.json` writes the generated set in the same format, to edit by hand.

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

## Checks

Run these before a release. All of them pass on the current code.

| Check | How |
|---|---|
| Unit tests (78) | `./build/tests/tests/chordcore_tests` |
| Render + round trips | `build/plugin/tools/jazzster_render_artefacts/Release/jazzster_render build/render` |
| Real-time safety, CPU, robustness | `build/plugin/tools/jazzster_stress_artefacts/Release/jazzster_stress` (add `--quick` for a short run) |
| pluginval, strictness 10 | `pluginval --strictness-level 10 --validate ~/Library/Audio/Plug-Ins/VST3/Jazzster.vst3` (and the `.component`) |
| Apple's AU validation | `auval -v aumu Jzcp Jzst` |

`jazzster_stress` plays dense random MIDI at 44.1 to 192 kHz with block sizes from 1 to 2048 samples, some of them
changing every block. While it plays, a second thread edits the palette, presets, key map, voicing library and
recording, as the UI would. It fails on any heap allocation on the audio thread, any note left sounding, or bad
audio. It also measures CPU and checks bypass, 300 corrupt saved states and odd block layouts.
For data races, build it with `-fsanitize=thread` in a separate build folder and run it with
`JAZZSTER_STRESS_CHILD=1` (the allocation counter can't run under ThreadSanitizer).

Measured on an M3: about 3.4% of one core at 48 kHz / 512 samples, and 6.7% at 96 kHz / 64 samples.

## Release

```bash
scripts/package-macos.sh
```

This builds a universal (Apple silicon + Intel) release, then writes `dist/Jazzster-<version>-macOS.pkg` (installs
the AU, VST3 and app for all users) and a `.zip` of the same bundles. Without signing identities the bundles are
ad-hoc signed, which is fine on your own Mac but blocked by Gatekeeper on others. To sign and notarise, you need an
Apple Developer account:

```bash
xcrun notarytool store-credentials jazzster-notary --apple-id <you@example.com> --team-id <TEAMID>
```

```bash
DEVELOPER_ID_APP="Developer ID Application: <Name> (<TEAMID>)" DEVELOPER_ID_INSTALLER="Developer ID Installer: <Name> (<TEAMID>)" NOTARY_PROFILE=jazzster-notary scripts/package-macos.sh
```

**Windows:** `installer/windows/Jazzster.iss` (Inno Setup) installs the VST3 and the standalone app. The GitHub
Actions workflow (`.github/workflows/build.yml`) builds and tests on macOS and Windows, runs pluginval at
strictness 10, and uploads both installers. The Windows build hasn't been run yet: the first CI run will be its
first compile.

**Licensing:** JUCE 9 is dual-licensed (AGPLv3 or a commercial JUCE licence). Releasing Jazzster as closed-source
needs a commercial JUCE licence; open-source under the AGPL does not.

## Layout

- `chordcore/`: pure C++ music theory, voicing library, palette, key-change suggestions, real-time chord engine and
  take recorder (no JUCE).
- `plugin/`: the JUCE plugin: processor, synthesised piano, editor, presets, library files, recording import and
  MIDI export.
- `tests/`: Catch2 tests for chordcore.
- `tools/render.cpp`: headless smoke test. It plays a ii-V-I-vi through the real processor, checks the audio and
  MIDI out, the state, preset and voicing-library round trips, the recording import, and a take recorded against
  a simulated host transport. It writes `render.wav`, `render.mid`, `take.mid`, `editor.png` and `editor-large.png`
  (the window at 150%). Run it with
  `build/plugin/tools/jazzster_render_artefacts/Release/jazzster_render build/render`.
- `tools/voicings.cpp`: the voicing-library tool described above.
- `tools/stress.cpp`, `tools/allochook.c`: the real-time and robustness checks (macOS only).
- `scripts/package-macos.sh`, `installer/windows/`, `.github/workflows/`: release packaging and CI.
# jazzster
