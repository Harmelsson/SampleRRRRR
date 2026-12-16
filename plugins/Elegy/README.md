# Elegy — modern concert grand + lush hall, microtonal

Instrument (VST3), manufacturer "Partial" (`Prtl`), plugin code `Elgy` (never change). Manual: `MANUAL.md`.
User request (2026-12-16): Ivory is liked as it is (old, church / retro, crackly), but a second piano should make
"soul twisting beautiful sounds, like a Steinway Classical and its brothers ... that'd instantly make anyone cry",
paired with a lush reverb. Ivory stays untouched; Elegy is a new plugin with a new, much heavier engine.
Tuning (Scala / .tun / per-key editor / export) is carried over from Ivory unchanged.

## Files
- `Source/Hammer.h` — string scaling of a concert grand (lengths, tension, inharmonicity, string count, strike point,
  hammer mass) and the real-time hammer–string collision (`simulateBlow`).
- `Source/GrandEngine.h` — voices (coupled unison strings as exact normal modes, SIMD complex-rotator oscillators),
  phantom partials, dampers / pedals / una corda, sympathetic "bloom" strings, noises, mic / lid / width, hall send.
- `Source/Board.h` — generated true-stereo soundboard (4 IRs) + per-key voicing table + zero-latency convolver.
- `Source/Hall.h` — the 16-line FDN concert hall (3-band decay, ER, diffusion, modulation, shimmer).
- `Source/Character.h` — the four grand characters. `Source/Presets.h` — factory presets (never tuning).
- `Source/Tuning.h` — copied from Ivory (timbre-fit tuning uses string partials only).
- `Source/PluginProcessor.*`, `Source/PluginEditor.*` — adapted from Ivory.
- `tests/ElegyTests.cpp` — headless checks; `--wav dir` demos, `--snapshot x.png`, `--bench`, `--diag`.

## Why this engine (research, 2026-12-16)
The "crying" grand sound comes from a handful of physical effects, each modelled explicitly instead of faked:
- **Hammer felt is a nonlinear spring with hysteresis** (Stulov; Hunt–Crossley form F = K·x^p·(1 + λ·ẋ)). Hitting
  harder compresses the felt more, so it gets stiffer: loud notes are brighter, soft notes round. Contact time
  ≈4 ms bass, ≈2 ms middle, <1 ms treble (Askenfelt & Jansson; Chaigne & Askenfelt 1994). Simulated per blow against
  the string's own modes (Bank, Zambon & Fontana 2010, "A modal-based real-time piano synthesizer", IEEE TASLP),
  with a one-sample delay in the coupling (no delay-free loop). K is chosen from a target contact time.
- **Coupled unison strings** (Weinreich 1977, "Coupled piano strings"): 2–3 slightly detuned strings on a common,
  lossy bridge give a fast "prompt" decay then a slow "aftersound" and the gentle beating that makes held notes sing.
  Solved exactly as the eigenmodes of D + c·11ᵀ (secular equation, Durand–Kerner), so it stays exact while knobs move.
  Horizontal polarisation adds a slower second component in the bass.
- **Inharmonicity + stretch tuning** (Fletcher 1964; Railsback curve; Conklin's string scaling notes).
- **Phantom partials / longitudinal modes** (Conklin 1999; Bank & Sujbert 2005): the square of the transverse motion
  drives sum-frequency components and a longitudinal resonance — the metallic "bite" of a forte concert bass.
- **Soundboard**: dense, damped modal body, true-stereo (Ege, Boutillon & Rébillat 2013 for modal density/loss;
  Chabassier & Chaigne's grand model for the overall picture). A technician voices the hammers to the board; here
  every key's level is compensated against the board's response at its partials (90 %, ±11 dB).
- **Hall**: feedback delay network with Hadamard mixing and per-band absorption (Jot & Chaigne 1991; Dattorro 1997
  for diffusers and modulation; Schlecht & Habets on modulated / time-varying FDNs), plus an octave shimmer.

## Calibration notes (see docs/LOG.md for the history)
- Hammer target contact at mf (rigid-wall estimate): 2.0 ms·(f0/27.5)^-0.30; total with string compliance:
  A0 3.4 ms, C4 1.8 ms, C7 0.65 ms. Velocity map: vmax 5.5 m/s, vmin = 5.5·10^-(0.6+1.2·DYNAMICS).
- Levels are calibrated per key from a reference blow (incl. string count), then voiced to the board.
- CPU: 40 notes + pedal + hall ≈ 20 % of one core (Linux build, 48 kHz).
