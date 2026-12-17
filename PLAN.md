# Jazzster: feature-clone plan for a playable jazz-chord plugin

Reference: Misty Blue "Building Blocks" (https://www.mistyblue.co/buildingblocksplugin), read 2026-12-16.
Goal: build our own plugin with the same feature set. We do not reuse their name, branding, UI artwork, sounds or
MIDI/voicing files. The voicing library is ours: recorded by us, or generated and then humanised.

---

## 1. What the reference product does

From the product page text and the UI screenshot in its hero section (the screenshot is low resolution, so some labels are inferred):

| Area | What it does |
|---|---|
| Core idea | A playable chord generator. Each trigger key plays one full jazz voicing, so no theory is needed. |
| Voicings | "Over 1,056 unique jazz chord voicings", in the style of Bill Evans, Herbie Hancock and Robert Glasper. Each one was taken from a real performance, so per-note velocity, timing and small imperfections are kept. |
| Chord palette | A grid of chord slots per key. Row 1 has diatonic **I–VII**, plus a group of borrowed chords: **bIII, bVI, bVII, bVIIm**. Row 2 has another **I–VII** set plus 4 more slots (looks like secondary or alternate chords: II, V, V, VI). The voicings are chosen to sound good in any order. |
| Key selector | A key/scale dropdown in the header (e.g. "Ab Major"). The whole palette transposes with it. |
| Variations | Several voicing variations per chord. The "Current chord" panel has arrows to step through them. |
| Current chord panel | Chord name (e.g. "C Minor 7"), left/right variation arrows, knobs (Cascade plus 1–2 more, probably velocity/expression), and per-slot dropdowns. |
| Voicing preview | A small keyboard that shows the notes of the current voicing. |
| Touch reactive | Input velocity scales how hard the chord is played. |
| Cascade knob | Rolls or arpeggiates the chord (strum feel) instead of playing it as a block. |
| Suggested modulations | Cards such as "Key: Db Major / degree IV / chord name" with a button that moves the palette to that key. |
| Customisation | Delete, swap and move slots. Change each slot's voicing and expression. Rearrange the palette. Save as presets. |
| MIDI | Play from a MIDI keyboard, switch variations, build sequences, use the "Record the MIDI" button, and export MIDI for editing in the DAW. |
| Hosts | Logic, Ableton, FL Studio, Cubase, Reaper. The screenshot shows it loaded in Logic's instrument slot with a built-in piano sound. |
| Bonus | 50 tape-processed piano/synth loops (WAV + MIDI). This is content, not software. |

**Inference:** 1,056 = 12 keys × 22 slots × 4 variations. The 22 slots match the two rows of 11 in the screenshot. Treat this as
our target size for the library: **22 palette slots × 4 variations per key**.

---

## 2. Key architectural decisions

1. **Ship it as an instrument plugin with a built-in piano, plus MIDI output.**
   Ableton Live does not route MIDI out of third-party VST/AU plugins, and Logic's instrument slot is where users expect it.
   So the plugin must make sound itself, and also send MIDI out where the host allows it (FL Studio, Reaper, Cubase, Logic via
   the AU MIDI-FX variant). **Record + drag-to-DAW MIDI export** is how users get MIDI out in every DAW.
2. **Framework: JUCE 8 (C++)**, building VST3, AU, Standalone, and optionally CLAP (via clap-juce-extensions). AAX needs an Avid developer
   agreement, so leave it out of v1. Check the JUCE licence tier that fits (free Starter tier vs AGPL vs paid) before any commercial release.
3. **Built-in piano:** start with a freely licensed multisample set (e.g. Salamander Grand Piano, CC-BY) loaded into a small
   `juce::Synthesiser` sampler with velocity layers and sustain. Swap or add sounds later (Rhodes, Wurli, pads).
4. **Voicings are data, not code.** A versioned JSON (or binary) library, embedded with `BinaryData`. The engine transposes it at
   runtime, so we store voicings relative to the chord root and record "performance" data per note.
5. **Engine separate from UI:** keep a pure C++ `chordcore` library (theory, voicings, palette, modulation), unit-tested without JUCE's
   audio pipeline. The plugin and any future web or Max for Live version wrap it.

---

## 3. Data model

```
Voicing {
  id, chordQuality (maj7, m9, 13sus, 7alt…), styleTags [rootless-A, quartal, upper-structure, cluster…]
  notes: [{ interval (semitones from root, may be <0 for LH), velocity 1–127, onsetMs, lengthRatio }]
  register hint (low/mid/high), source (recorded | generated)
}
PaletteSlot {
  degree (I, bIII, V/V…), quality, variations: [voicingId × N], selectedVariation,
  expression { velocityScale, cascadeOverride?, octaveShift }, triggerNote
}
Palette { name, key (tonic + mode), slots[22], globalCascade, globalVelocityCurve }
Preset = Palette + UI state  (serialised via juce::ValueTree to plugin state + .xml/.json preset files)
```

---

## 4. Build phases

### Phase 0: Setup (≈1 day)
- CMake + JUCE project: `jazzster` plugin (Instrument, MIDI in/out), standalone target, `chordcore` static lib, Catch2 tests.
- Turn on pluginval in CI, plus a GitHub Actions matrix for macOS (universal) and Windows.

### Phase 1: Theory core (`chordcore`)
- Pitch class, note naming with correct enharmonics per key (Ab major gives Db, not C#), key/mode, Roman-numeral to root and quality.
- Chord naming ("C Minor 7", "Ab Major 7", "G7♭9").
- Voicing transposition into a target register. Pick the octave so the voicing stays in a comfortable range (about C3–C6).
- Default palette definition: 7 diatonic + 4 borrowed (bIII, bVI, bVII, bVIIm) + 7 alternate (e.g. 9ths/13ths/sus) + 4 secondaries.
- Tests: every slot in all 12 keys gives the expected notes and names.

### Phase 2: Voicing library and authoring tool
- **Recorded voicings (the main selling point):** a small CLI/Python tool that takes a MIDI recording of a pianist playing
  each voicing, separated by silence, and slices it into chords. It keeps each note's velocity and onset offset, normalises to
  interval-from-root, and writes JSON. Record in one or two keys and transpose. Re-record outliers that sound bad when transposed far.
- **Generated seed set:** for development before recording, generate textbook voicings: rootless A/B forms, shell voicings,
  quartal "So What" voicings, upper-structure triads, and Glasper-style add9/cluster voicings. Add humanised velocity and timing.
- **"Works in any order" check:** a script that plays all pairs of slot voicings and scores voice-leading distance
  (sum of semitone movement, common tones, top-note step size). Flag pairs that jump too far, so registers can be tuned.
- Target: 22 slots × 4 variations = 88 voicings per key, transposed to all 12 keys (1,056 total).

### Phase 3: Playback engine (in the plugin's `processBlock`)
- Trigger mapping: one octave-plus range of MIDI keys maps to the 22 slots (configurable, with a "learn" mode). Notes outside the trigger
  range pass through unchanged.
- Variation switching: a separate key range or the mod wheel picks the variation of the next chord, matching the arrows in the UI.
- **Velocity/touch:** final velocity = recorded velocity × input-velocity curve × slot `velocityScale`.
- **Cascade:** spread note onsets from 0 ms (block) up to about 400 ms (slow roll). Add the recorded onset offsets on top. Options: direction (up/down)
  and curve. Schedule with a sample-accurate event queue across block boundaries.
- Note-off: release every note of the chord when the trigger key is released. Pass the sustain pedal through. Handle overlapping chords.
- Output goes to the internal sampler and to MIDI out.

### Phase 4: Palette editing and presets
- Delete, swap, drag-to-move slots. Per-slot voicing picker (browse library filtered by quality/style). Per-slot expression controls.
- Key change transposes the whole palette.
- Presets: factory presets (e.g. "Evans Ballad", "Neo-Soul Glasper", "Modal Quartal") plus user presets saved to disk. Full plugin
  state saved and recalled by the DAW.

### Phase 5: Suggested modulations
- For the current chord, list the other keys where it fits diatonically (pivot chords), plus the usual jazz moves:
  ii–V into a new key, tritone sub, relative major/minor, ±a minor third, and the circle-of-fifths neighbours.
- Show 4 cards: target key, the degree of the current chord in that key, and a chord name. A button moves the palette to that key,
  instantly or on the next trigger.

### Phase 6: UI (our own visual design)
- Header: key/mode selector, preset browser, save, settings.
- Palette grid: rows of slots, grouped (Diatonic / Borrowed / Alternate / Secondary). Each slot shows the degree in large type and the chord name in small type,
  and highlights while it plays. Drag to rearrange.
- Current chord panel: name, ‹ › variation arrows, Cascade / Velocity / Octave knobs.
- Voicing preview keyboard plus a bottom trigger keyboard that shows which keys map to which slots. Both can be clicked to play.
- Modulations panel.
- Record button and draggable "MIDI clip" handle.
- Resizable vector UI, built with JUCE components (or a WebView UI with JUCE 8's WebBrowserComponent, if web tech is faster for us).

### Phase 7: Record and MIDI export
- "Record MIDI" captures the generated output with the host tempo and PPQ position (or free time in standalone).
- Write a Standard MIDI File (`juce::MidiFile`). Drag it from the UI into the DAW with `performExternalDragDropOfFiles`, or save it with a file dialog.
- Optional: a chord-sequence lane in the plugin to build a progression from slots and export it quantised (done in M6, Phase 9).

### Phase 8: Hardening and release
- Test in Logic (AU), Ableton (VST3/AU), FL Studio, Cubase and Reaper: MIDI out, state recall, drag export, offline bounce.
- pluginval at strictness 10. Check for CPU and allocations in the audio thread.
- macOS code-signing and notarisation, Windows installer (Inno Setup), and licence or activation if it is sold. (Parked: installers come back before a public release.)

### Phase 9: Chord-sequence lane (M6)
A row under the key-change cards where you build a progression from palette chords, hear it, and drag it into the
DAW as a quantised MIDI clip.
- **Model** (`chordcore/Sequence.h`): up to 64 steps. Each step is a palette slot and variation (or a rest) with a
  length in beats. Steps point at slots, not pitches, so a sequence follows the palette: change the key and the
  whole progression transposes. A step whose slot is later cleared plays as a rest. A plain value type, handed to
  the audio thread through a TripleBuffer like the palette.
- **Building it:** drag a pad onto the lane to insert its chord there, or turn on Capture and play pads or trigger
  keys to append each chord as you play it. Click a step to hear it. Drag a step to move it, drag its right edge to
  change its length (whole beats), and right-click for length, variation, rest, duplicate and delete.
- **Playback:** a Play toggle loops the sequence. While the host transport runs, it follows the song position from
  bar 1; while the host is stopped (or standalone), it runs from the start at the host tempo. Chords go through
  the chord engine on a dedicated voice, so cascade, humanize, the piano, MIDI out and recording all apply.
- **Export:** quantised block chords on the grid (each voicing's own note velocities, scaled by the slot's
  velocity), at the host tempo and time signature, rounded up to whole bars. Drag it into the DAW or save it as a
  .mid file, the same way as a recorded take.
- **Saved** with the project, not in presets: a preset is a palette, a sequence belongs to a song.

---

## 5. Suggested milestones

| Milestone | Contents | Result |
|---|---|---|
| M1 | Phases 0–1 + a minimal engine with generated voicings, block chords, internal piano | Playable in a DAW: one key, one chord. **Done** |
| M2 | Phase 3 complete (cascade, velocity, variations) + basic grid UI | Feels like an instrument. **Done** |
| M3 | Phases 2 (recorded library), 4, 5 | Feature parity on the core. **Done**, except the recording session itself: the import pipeline is built, the shipped voicings are still generated |
| M4 | Phases 6–7 polish | Full UI, record/export. **Done**: record button, drag-to-DAW take, resizable window. The optional chord-sequence lane followed in M6 |
| M5 | Phase 8 | Releasable build. **Done** on macOS: pluginval 10, allocation/race/stress checks, tested loading in Live 12 (AU + VST3), CI ran green once on macOS and Windows (pluginval 10 on both). **Parked:** CI, installers, signing and notarisation. **Needs you:** hands-on tests in Logic/Cubase/Reaper/FL, and the JUCE licence choice |
| M6 | Phase 9 | Chord-sequence lane: build a progression from the palette, play it in sync with the host, export it quantised. **Done**: tested here (unit, render, stress, pluginval, auval); not yet tried by hand in a DAW |
| — | Housekeeping | Listed under the Alistair Rutherford vendor, like the other plugins; VST3 and Standalone only (the AU is dropped for now); a help footer (Info View) replaces tooltips. **Done** |

## 6. Open questions
1. Will you record the voicings yourself, or should v1 use generated and humanised voicings only?
2. Do you want an internal piano sound, or a MIDI-only tool (simpler, but less useful in Ableton)?
3. Which formats and platforms: macOS only, or Windows too? Do you need AAX or CLAP?
4. Personal tool or commercial product? This decides the JUCE licence tier, copy protection and installers.
5. Should we add things the reference lacks, e.g. minor-key palettes, automatic voice-leading choice of variation, a chord-sequence lane?
