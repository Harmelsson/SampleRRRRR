# Ivory — lifelike microtonal piano synth

Instrument (VST3), manufacturer "Partial" (`Prtl`), plugin code `Ivry` (never change). Manual: `MANUAL.md`.
User request (2026-12-15): a piano synth as lifelike as possible ("each sound a little different, like a real one"),
the usual piano knobs (compression, hardness, reverb...), tuneable like Seed: tuning files + any frequency on any key.

## Files
- `Source/PianoEngine.h` — the modal string model, hammer, dampers/pedals, sympathetic strings, body, FX chain.
- `Source/Fx.h` — biquads, FDN (soundboard + room), compressor.
- `Source/Tuning.h` — Equal / .scl (+ .kbm) / .tun / per-key overrides -> 128-key Hz table.
- `Source/PluginProcessor.*` — MIDI, tuning hand-over to the audio thread (try-lock), state (files + `keyHz` in the state tree).
- `Source/PluginEditor.*` — knobs, tuning panel, key editor.
- `tests/IvoryTests.cpp` — headless checks (`--wav dir` demos, `--snapshot x.png`, `--bench`).

## Research the model is based on
- Inharmonicity f_n = n f1 sqrt(1+Bn^2): Fletcher (1964); B per register from Rigaud et al. 2013 / piano-acoustics data
  (fit in `realB`: 2.8e-4 at A0, min ~1.2e-4 low tenor, 3.5e-4 C4, 1e-2 C7, 2.5e-2 C8).
- Two-stage decay and beating of detuned unisons: Weinreich, "Coupled piano strings" (JASA 1977).
- Frequency-dependent loss 1/tau = c1 + c3 f^2, hammer felt F = K x^p (p 2.3..3), contact ~2 ms at C5: Bank, Avanzini,
  Borin, De Poli, Fontana, Rocchesso, "Physically informed signal processing methods for piano sound synthesis: a
  research overview" (EURASIP JASP 2003), Chaigne & Askenfelt (1994).
- Decay times per note (T20 of upright: 0.7..3.8 s mid register): Wogram, KTH piano lectures.
- Dampers absent in the top ~1.5 octaves; half-pedal; sympathetic resonance; key-release noise: piano-acoustics literature
  and digital-piano feature descriptions (Yamaha "damper resonance", "key-off").
