# SampleRRRRR

> **Manual (every control explained): [MANUAL.md](MANUAL.md)**

A VST3 effect for FL Studio that works like Reaper's Global Sampler: drop it on a mixer track and it keeps recording whatever passes through, so you can grab the last few seconds or bars and drag them straight into the playlist.

## Install (Windows, FL Studio)

1. Download `SampleRRRRR-Windows.zip` from the [latest release](https://github.com/Harmelsson/samplerrrrr/releases/latest) (each plugin is its own zip there).
2. Unzip it and copy the `SampleRRRRR.vst3` folder from `VST3/` into `C:\Program Files\Common Files\VST3`.
3. In FL Studio: **Options > Manage plugins > Find more plugins** (or **Find installed plugins**), then tick **SampleRRRRR** so it shows up in the effects list.
4. Add it to any mixer insert (or the master) as an effect.

## Using it

- **It's always recording.** Audio passes through unchanged. Once the buffer is full, the oldest audio drops off the left; nothing ever resets.
- **Length:** choose *Seconds* (10 s to 5 min) or *Beats* (4 beats to 8 bars, follows the project tempo).
- **Select:** click and drag on the waveform. *Snap* sets the grid (Bar, Beat, 1/2 Beat, Step, or off). Hold **Alt** while dragging to flip snapping for that drag. Drag a selection's edges to adjust it. Double-click selects everything; a single click clears.
- **Drag out:** drag from inside the selection onto a playlist track, a channel, or any plugin that accepts dropped audio.
- **Zoom:** mouse wheel zooms around the cursor, Shift+wheel scrolls, **Zoom out** shows the whole recording again. Scrolling to the right edge keeps following new audio.
- **Freeze** pauses recording so you can pick a moment without it scrolling away. **Clear** forgets what's been recorded.
- **Right-click** for Select everything, Save selection without dragging, Zoom out, and Open saved clips folder.
- Hover over any button for a short explanation.

Dragged clips are saved as 24-bit WAV files in `Music\SampleRRRRR Captures` and kept there, because FL Studio references dropped audio by its file path. Delete old ones from that folder when you no longer need them (the **Saved clips** button opens it; the status line shows each file as it's saved).

The beat grid uses FL's song position while the transport is playing and extends it backwards at the current tempo, so loops recorded in earlier passes still line up with bars.

## Building from source

Requires CMake 3.22+ and a C++20 compiler (Visual Studio 2022 on Windows). JUCE is downloaded automatically.

From the repository's top folder:

```
cmake -B build -DFACTORY_PLUGINS=SampleRRRRR
cmake --build build --config Release
```

The plugin ends up in `build/plugins/SampleRRRRR/SampleRRRRR_artefacts/Release/VST3/`. When this plugin changes on `main`, GitHub Actions builds it and replaces its zip on the latest release.

## Layout

Paths are inside `plugins/SampleRRRRR/`.

- `Source/RollingBuffer.h` – lock-free circular recorder with a min/max peak summary for drawing.
- `Source/PluginProcessor.*` – pass-through effect, parameters, tempo grid.
- `Source/WaveformView.*` – waveform drawing, zoom, selection, drag-out.
- `Source/ClipExporter.h` – writes a selection to WAV.
- `tests/` – buffer unit test, processor test (bit-identical pass-through, NaN scrub; runs in CI), plus a local harness that renders the editor to PNG.
