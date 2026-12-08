# Strand — overtone sampler

Load a recording (singing, speech, anything). Strand takes it apart into its **partials** (the single
sine waves a sound is made of: the overtones), draws them like a spectrogram, and plays the sound back
with one oscillator per partial. Because every overtone is its own oscillator, each one can be retuned
separately, live.

## First test (the 12-EDO snap)
1. Add Strand as an instrument in FL Studio. It starts with a built-in demo voice (a sung glide that
   sits *between* the piano keys on purpose).
2. Press **PLAY** (or play C5 in the piano roll): you hear the recording, rebuilt from its partials.
3. Press **SNAP TO 12-EDO**: every partial jumps onto the nearest piano note. Orange lines = where each
   partial sounds now, faint white = where it was recorded. Hold a note and toggle it to compare.
4. **How to snap**: *Every moment* = each overtone is hard-tuned at every instant (slides become
   stairs); *Whole partial* = each overtone is shifted as one piece and keeps its slides and vibrato.
5. **LOAD AUDIO** (or drop a file on the window) to use your own recording (WAV / AIFF / FLAC / OGG /
   MP3, first 60 s).

**Full manual (every control, how it works, recipes): [MANUAL.md](MANUAL.md).**

## New in v0.2.0
- **MELODY PEN** (header): draw the melody you want; the whole recording follows it (draw-it-yourself auto-tune).
  Right-drag erases. *Drawn melody %* fades between sung and drawn.
- **PARTIAL PEN**: draw new overtones anywhere; they behave like detected partials.
- **What snaps = The melody**: classic auto-tune (only the fundamental snaps, the overtones follow).
- **Melody %**: 0 = monotone, 200 = exaggerated, negative = melody upside down.
- **Scale**: Equal steps / **Scala file** (LOAD .SCL; Seed exports .scl) / **Harmonics of the voice** /
  **Harmonics of the key**. Sustain pedal works.

## Controls
- **Snap row**: SNAP button, Amount (0–100 %), Scale, Steps / octave (12 = piano, try 5, 7, 19, 31; the
  keyboard plays one step per key), LOAD .SCL, What snaps (every overtone / the melody).
- **Feel row**: How to snap, Glide (Every moment: how fast a partial slides to a new note), Keep motion
  (Whole partial: 0 = perfectly flat lines), Spread (squeeze / pull apart the overtones around the lowest
  tone), Melody %, Drawn melody %, CLEAR MELODY LINE, DELETE DRAWN.
- **Sampler row**: Start / End (also the two handles above the picture), Loop, Speed (never changes the
  pitch; 0 = frozen on Start, negative = backwards), Root key, Tune, Breath (everything that is not a
  partial: breath, consonants), Width (every other partial left / right), Attack, Release, Gain.
- **In the picture**: click a line = select, Shift+click = add, drag on empty space = select several,
  drag a selected line up / down = retune it (Shift = fine), Alt+drag = louder / quieter, double-click =
  mute, right-click = menu. Wheel = zoom pitch, Ctrl+wheel = zoom time, Shift+wheel = scroll,
  middle-button drag = move, double-click empty space = reset zoom.
- **Buttons under the picture**: Mute, Solo, Unmute all, Quieter, Louder, No snap (keep the selected
  partials out of the snap so they can sit between the notes), Reset, Select all, Reset zoom.

The FL project stores the file's *path*, all settings and all hand edits (not the audio itself): keep
the recording where it is.

## Code map
- `Source/StrandModel.h` – the analysed sound (partials, residual, hand edits, melody, drawn line, drawn
  partials) + the pitch pipeline (melody shift → offset → spread → key → snap onto a grid: EDO / Scala /
  harmonics) shared by engine and view.
- `Source/StrandAnalysis.h` – recording → partials (FFT peaks, tracking), melody (harmonic sieve), residual,
  spectrogram; demo voice.
- `Source/StrandEngine.h` – 8 voices × one oscillator per partial, residual grains, loop / speed.
- `Source/PluginProcessor.*` – background analysis thread, lock-free hand-over to the audio thread, state.
- `Source/PartialView.h`, `Source/PluginEditor.*` – picture, mouse editing, controls.
- `tests/StrandTests.cpp` – 121 headless checks (`--wav dir`, `--render file dir` (also writes f0.csv),
  `--snapshot png [--snapshot-pen]`, `--bench`).
