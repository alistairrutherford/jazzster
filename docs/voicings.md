# Recording your own voicings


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
