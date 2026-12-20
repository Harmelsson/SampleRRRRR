# Nebula

Spiral sound-mangling sampler (instrument, VST3, `Prtl` / `Nbla`). Every control: [MANUAL.md](MANUAL.md).

- `Source/Spiral.h` — the pitch spiral geometry + gravity-well maths (shared by sound and picture)
- `Source/Analysis.h` — loading a sample into STFT frames (magnitude, phase, transients) + the built-in sound
- `Source/NebulaEngine.h` — voices: phase vocoder with identity phase locking, transient phase reset, cloud,
  per-bin stretch lag, wells, bright / erase paint
- `Source/PluginProcessor.*` — loader thread, MIDI, GROW (mutation), state, safety stage
- `Source/PluginEditor.*` — the field (spiral, paint, wells, time ring, seeds) + panel
- `tests/NebulaTests.cpp` — headless checks; `--demos dir` renders the demo WAVs, `--snapshot x.png` the editor,
  `--bench` CPU, `--identity` per-segment identity error
