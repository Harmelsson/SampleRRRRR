# Ivory — lifelike microtonal piano synth

Instrument (VST3), manufacturer "Partial" (`Prtl`), plugin code `Ivry` (never change). Manual: `MANUAL.md`.
User request (2026-12-15): a piano synth as lifelike as possible ("each sound a little different, like a real one"),
the usual piano knobs (compression, hardness, reverb...), tuneable like Seed: tuning files + any frequency on any key.

## Files
- `Source/PianoEngine.h` — the modal string model, hammer, dampers/pedals, sympathetic strings, body, FX chain.
- `Source/Fx.h` — biquads, FDN room reverb, compressor.
- `Source/Models.h` — the 10 piano types. `Source/Board.h` — generated stereo soundboard IR + zero-latency convolver.
- `Source/Presets.h` — factory presets (sound only, never tuning).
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

## v0.2 research (2026-12-15, after "not yet impressive")
- Commercial modelled pianos (Pianoteq feature list) define the diversity bar: many instrument *types* from one model
  (grands, uprights, electric tines, mallet/bar instruments, cimbalom, toy), each with its own soundboard, unison,
  hammer and noise voicing. Ivory v0.2: 10 `ModelSpec`s in `Source/Models.h`.
- Soundboard: modal density ~ constant above ~200 Hz (one mode every ~15-25 Hz), loss factor ~1-3 %, left / right
  pickups decorrelate above a few hundred Hz (Ege, Boutillon & Rébillat, "Vibroacoustics of the piano soundboard",
  JSV 2013). Ivory generates such a stereo IR per type + PIANO # (`Source/Board.h`) and convolves it with a zero-latency
  partitioned convolver (direct 256-tap head + FFT tail).
- Bars: free-free beam ratios 1 : 2.756 : 5.404 : 8.933 (celesta / glass / toy-ish), clamped rod 1 : 6.267 : 17.547
  (tines, toy piano rods); tine pickup asymmetry = "bark" (Rhodes literature, Shear & Wright 2011 DAFx-style analyses).
- Prepared piano: Cage-style objects (bolts = added mass -> lowered, gong-like inharmonic partials; rubber = heavy damping
  of upper modes; screws = buzzing contact).
- Key-release noise in real pianos is 35-50 dB below the attack (measured here: default -44 dB).
- Timbre-matched tuning: Sethares, "Tuning, Timbre, Spectrum, Scale" — dissonance curve of the instrument's own partials,
  minima = scale notes (`computeTimbreScale` in `Source/Tuning.h`, uses `shared/xen/Dissonance.h`).
