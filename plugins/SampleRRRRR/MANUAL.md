# SampleRRRRR manual (v0.2.1)

Every control, what it does and how it works under the hood. Written so it can be walked through in a
voice tutorial. Short version: **put it on a mixer track, play, then drag the bit you liked into the playlist.**

---

**Right-click = FL Studio automation** (new 2026-12-17): right-click the length mode / length / snap controls (the waveform keeps its own right-click menu) and FL's own menu for that parameter opens: *Create automation clip*, *Link to controller...*, *Edit events* and so on, without going through "Multilink to controllers". Where the control already had its own right-click items (remove a modulator...), those come first and FL's items follow under the "FL Studio" header. Works in the VST3 version (other DAWs that offer a parameter menu show theirs); without one, right-click does what it did before.

## What it is

An effect for FL Studio's mixer that works like Reaper's Global Sampler. From the moment it is loaded, it
records everything that passes through its mixer track into a rolling buffer, and it never stops. When you
hear something you like (a happy accident, a jam, a resampled bounce), you scroll back, select it and drag it
straight onto a playlist track or into a sampler.

It does not change the sound. What comes out is exactly what went in, bit for bit (checked by its tests).

## How it works under the hood

- **The rolling buffer.** It always keeps the **last 5 minutes** of audio (plus a few seconds of slack), at the
  project's sample rate, in stereo. When the buffer is full the oldest audio falls off the left edge: it never
  resets or restarts. The buffer lives in memory only; it is empty again when FL reloads the plugin.
- **The beat grid.** While FL's transport plays, the plugin notes which song position belongs to which recorded
  sample, and extends that grid backwards at the current tempo. That is why selections snap to real bars even
  for audio recorded several loops ago.
- **Dragging out.** When you drag a selection out, it is written to a 24-bit WAV file in
  `Music\SampleRRRRR Captures`, and FL receives that file (the same as dragging a file from Windows Explorer).
  The files are kept on purpose: FL loads dropped audio from its file path, so deleting a file would make that
  clip go missing from your project.
- **Safety.** If a plugin before it on the track outputs a broken sample (NaN or infinity, which can sound like
  a full-scale blast or silence everything after it), SampleRRRRR turns that sample into silence, both in what
  it passes on and in what it records. Nothing else is touched. (The other plugins in this repository have a
  full limiter; this one doesn't, because it usually sits on the master and a limiter there would change your mix.)

---

## The controls (top row, left to right)

| Control | Values | What it does |
|---|---|---|
| **Length** mode | Seconds / Beats | How you set the visible window: in seconds, or in beats at the project tempo. |
| **Length** slider (Seconds) | 10 s to 5:00 min | How much of the recording you see and can select. |
| **Length** slider (Beats) | 4 beats to 32 beats (8 bars) | Same, in beats. Follows FL's tempo and time signature. |
| **Snap** | Snap off / Bar / Beat / 1/2 Beat / Step | The grid a selection snaps to. Step = a sixteenth note (FL's step). |
| **Freeze** | on / off | Pauses recording, so the waveform stops scrolling while you look for a moment. The audio still passes through. Turn it off to continue recording (the gap is simply not recorded). |
| **Clear** | button | Forgets everything recorded so far (starts the view empty). |
| **Zoom out** | button | Back to the full view after zooming in with the mouse wheel. |
| **Saved clips** | button | Opens the `Music\SampleRRRRR Captures` folder with every clip you dragged out. |

**Length never deletes anything.** The buffer always keeps 5 minutes; Length only decides how much of it you
see. Going from 5 min down to 30 s and back up loses nothing. (Marc asked this in October; it is on purpose.)

## The waveform (mouse)

| Action | Result |
|---|---|
| Click + drag | Select a range (snaps to the grid if Snap is on) |
| **Alt** while dragging | Flips snapping for this one drag (snap off -> on, or on -> off) |
| Drag a selection's edge | Adjust the selection |
| Drag from inside the selection | Drag the audio out into FL (playlist, channel rack, a sampler, a plugin that accepts files) |
| Double-click | Select everything visible |
| Single click | Clear the selection |
| Mouse wheel | Zoom in / out around the mouse |
| Shift + wheel | Scroll left / right. Scrolled all the way right = it follows new audio again |
| Right-click | Menu: Select everything, Save selection without dragging, Zoom out, Open saved clips folder |

## The bottom line

- **Left:** `REC` (red) or `FROZEN` (blue), the window length (with the tempo in Beats mode) and the time
  signature. After a drag-out it shows the file name for a few seconds.
- **Right:** a reminder of the mouse actions, and under it the version label `v0.2.1 · build N · abc1234`.
  **N must match the build number in `BUILD.txt`** of the zip you installed; otherwise FL is still using an old copy.

---

## Tips

- Put one SampleRRRRR on the **master** to catch everything, or on a single mixer track to catch only that
  instrument (for example a synth you are jamming on, before any effects or after them, depending on the slot).
- Jam with the transport running: the bar grid then lines up and snapped clips loop perfectly.
- Drag a clip into **Strand** (the overtone sampler) to take it apart into its partials, or into FL's sampler
  channel to play it on the keyboard.
- Clean up `Music\SampleRRRRR Captures` now and then, but only delete clips your projects no longer use.
