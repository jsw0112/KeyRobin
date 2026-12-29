# Zone Mapper v1.0

A sampled-instrument editor for Mac, in the spirit of the classic Keymap. Runs as a standalone app and as a VST3 / AU instrument.

## Build on your Mac

In Terminal:

```
curl -fsSL https://raw.githubusercontent.com/jsw0112/Zone-Mapper/main/build-on-mac.sh | bash
```

That builds everything and leaves `Zone Mapper v1.0 Installer.pkg` on your Desktop.

## Using it

**Getting samples in.** Drag audio files, or a whole folder, onto the map over the key where they should go. Or click **Add Samples...**. A menu asks how to lay them out:

- **Across keys:** one sample per key, starting where you dropped.
- **By note names in the file names:** `Piano_C3.wav`, `Bass-F#1.wav` and so on. Samples sharing a note become round robins. Key gaps between roots are filled automatically.
- **By detected pitch:** listens to each sample.
- **Stack as round robins:** all on one key, cycling each time you play it.
- **Stack as velocity layers:** softest file plays at low velocity, loudest at high.
- Dropping onto an existing zone also offers to add the files as more round robins or velocity layers of it.

**Editing.**

- Click a zone to select it. Shift-click or drag a box to select several.
- Drag a zone to move it across keys and velocity. Drag its edges to resize it.
- Arrow keys nudge the selection (Shift = octave). Delete removes it. Cmd+Z undoes.
- Double-click a zone to hear it. Click the keyboard strip to play (lower on a key = louder).
- The **inspector** on the right sets root key, key and velocity range, round-robin slot, tune, volume, pan, one-shot and loop. Drag the S/E markers on the waveform to trim and the L markers to set the loop.
- **Tools** works on the selection: root from file name or pitch, fill key gaps, spread across keys, split velocity evenly, make round robins.
- At the bottom: amp envelope, volume, velocity sensitivity, and round-robin mode (cycle or random, never repeating twice in a row).

**Saving.** **Save** writes a `.zmap` file that points to your samples. **Export** writes an SFZ or Decent Sampler instrument and copies the samples into a folder next to it, so it can be opened by other samplers and moved to other computers.

Note names use C3 = MIDI 60 (same as Cubase and Logic).

JUCE is used under the AGPLv3 / JUCE licence.
