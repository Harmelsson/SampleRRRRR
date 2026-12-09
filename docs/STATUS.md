# Status

_Last updated: 2026-12-09 (Seed v0.8.0, SampleRRRRR v0.2.0, manuals)_

**Downloads:** https://github.com/Harmelsson/samplerrrrr/releases/latest — one zip per plugin, only changed plugins rebuild.
**Manuals:** every plugin has `plugins/<Name>/MANUAL.md` (every control explained; basis for voice tutorials). Seed and
SampleRRRRR written 2026-12-09; Strand / Sane / Beef manuals belong to their own threads.

## Seed v0.8.0 + SampleRRRRR v0.2.0 (2026-12-09, "move the other plugins forward") — waiting for the user's ears
Done without new user input (user: "anything to move forward with the other VSTs without need for my telling"):
- **Seed: keyboard strip** along the bottom (user backlog 2026-10-17): every piano key shows the scale note it plays (same
  number as the Scale table, cents under it), a bar where each new period starts, orange line on the Base key; keys light while
  played and fade; click = play, wheel = octave, double-click = default range. Window +84 px tall. Checked key by key against
  the engine (11 keys, seed 2.5 with hand edits: 0.0000 c apart).
- **Seed: a dropped modulator chip is heard at once**: if the modulator's depth is still 0 % (the default) it becomes 10 %.
- Seed tooltips no longer mention the removed key modes. 176 headless checks pass.
- **SampleRRRRR: version label** (bottom right) and the **NaN/Inf scrub** (not the limiter: it sits on the master; see CLAUDE.md).
  New `SampleRRRRRTests` (runs in CI): pass-through bit-identical incl. +6 dBFS peaks, NaN/Inf -> silence, recording clean.
  WAV writer moved to the JUCE 8 API (clip check: exact length, 24-bit, error 1.2e-7).
### What to listen for
1. Seed: the strip at the bottom. Scale method EDO 7 (or Dissonance): the numbers repeat every 7 keys, not every 12.
   Play from FL: keys light and fade. Move the seed while holding: the labels follow the scale.
2. Seed: drag modulator chip 1 onto Tilt: it moves right away (depth jumped to 10 %).
3. SampleRRRRR: works exactly as before; bottom right shows `v0.2.0 · build N`.

## Strand v0.1.0 (NEW: overtone sampler) — waiting for the user's ears
`plugins/Strand/` (instrument, manufacturer "Partial"). Loads a recording, finds its partials (sinusoidal
modelling), shows them spectrogram-style and plays the sound with one oscillator per partial, so every
overtone can be retuned. How to use: `plugins/Strand/README.md`. 77 headless checks pass (Linux).
**Done:** SNAP to N-EDO (12 default; two modes: every moment / whole partial; amount, glide, keep motion),
hand editing per partial (drag = retune, level, mute, solo, exclude from snap; saved in the project),
sampler (keys transpose without changing the timing, speed incl. freeze and reverse, loop, start / end),
Spread, Breath (residual noise layer), Width, built-in demo voice, safety stage, build label.
**Not built (user asked to wait or named as later):** linking to the Seed / Sane calculator, drawing
partials by hand, drawn auto-tune curves. Ideas: `docs/IDEAS.md` (Strand section).
**Could not be tested here:** how it sounds (numeric checks only), FL Studio itself, file drag from Windows.

### What to listen for (Strand v0.1.0)
1. PLAY with the demo voice, snap off: should sound like a (synthetic) voice glide, no clicks.
2. SNAP on while holding a note: the glide turns into steps, every overtone lands on a piano note.
3. How to snap = Whole partial: softer; overtones keep sliding but are centred on notes. Keep motion 0 = organ-like flat tones.
4. Steps / octave 5 or 7: obviously "wrong" scale; 19 / 31: subtle.
5. LOAD AUDIO: own singing / speech. Is the un-snapped playback close to the recording? (Breath = consonants.)
6. Speed 50 / 0 / -100: same pitch, different time. Speed 0 + move Start = scrubbing.
7. Click a line, drag it; double-click to mute; select a few + SOLO.

## Sane v0.2.0 (step 1 of the rework) — waiting for the user's ears
**Download:** Release `build-24` (CI green on Windows incl. all tests): https://github.com/Harmelsson/Partial-VSTs/releases/tag/build-24
Plan + diagnosis: `docs/SANE_V02_PLAN.md`. User decisions 2026-10-18: Seed-style drag-and-drop modulation; mockup 3 for the
exciter / EQ / modulation areas before building them; **modulation row goes on the bottom, above the keyboard**.
**Done in v0.2.0:** LOOP TIME (Keys / Hz / ms / BPM + key track; Delay core up to 2.1 s = echo-like), DIRECT (dry hit) knob,
output tapped after the loop processing (no raw noise unless DIRECT), every slot IN LOOP or AFTER LOOP, remove (×) + "off"
in the picker, per-type knob defaults, in-loop freq shift / chorus / ring mod always wet with C = spread (no thin tail),
loop level calibrated to ~1.0 (saturate / fold bite), velocity = loudness / position = timbre, hover help on every control,
middle-click = default, INIT button, bigger / darker text. Tests: all pass (`plugins/Sane/tests/SaneTests.cpp`, v0.2 section).
CPU (Linux): default 12 voices ~28 %; extreme (Partials, 5 slots incl. freq shift + chorus, 12 voices) ~83 % → optimise in v0.3.
**Mockup 3** (right board on the canvas, `docs/mockups/sane/V3.dc.html`): exciter envelope + lock/random + 3-band tone,
Dyn EQ slot + output EQ (tab next to HIT), modulation row above the keys (11 sources, editor, link list, white rings on knobs).
The per-note "velocity → X" bars are gone (replaced by modulation). **Next:** user verdict on mockup 3 → build v0.3.

### What to listen for (v0.2.0) — the "FX feel flat" checklist
1. **INIT** first. One Membrane hit = the plain loop. Now add one slot at a time and compare with INIT.
2. **Saturate IN LOOP**, drive 50 %+: the ring gets denser and brighter the harder you hit, and decays "compressed".
   Same slot **AFTER LOOP**: classic distortion on the output (the ring itself stays clean). Compare to any distortion plugin.
3. **Freq Shift IN LOOP**: shift ±, range small (2–10 Hz): every pass moves the overtones → a rising / falling "laser" swirl;
   SPREAD detunes each loop line differently. The tail should NOT get thin anymore at any setting.
4. **Disperse**: amount up, colour bright → overtones stretch apart (metallic, bell); colour dark → they squeeze together.
5. **Filter IN LOOP**: low-pass lower = the ring gets darker on every pass (felt / hand damping). Resonance up = a whistling mode.
6. **Loop TIME**: switch to Hz / ms: all keys ring the same loop (classic delay); KEY TRACK brings the keys back.
   Delay core + BPM + 1/8 + feedback ~60 %: a rhythmic echo drum that follows FL's tempo.
7. **DIRECT**: off = only the loop; up = the stick / noise attack on top.
8. Hover any control for its description; middle-click resets it.

## Seed v0.7.0 (v0.8.0 adds the keyboard strip, see top) — feedback batch 2 (drawn LFOs, modulate everything, locks, window scale)
Design: `docs/PLAYGROUND.md` ("v0.7.0 changes"); every control: `plugins/Seed/MANUAL.md`. Not yet tested in FL by the
user. First to check (could not be tested here): the keyboard-focus fix (Windows) and the window scale inside FL.

## What exists
- **Seed playground** (`plugins/Seed/`): calculator (Dissonance / Consonance / Imported .scl /
  **EDO / Seed-EDO** 1–120 steps; hand edits; **scale lock + partials lock**) strictly separate from the
  synth (the keyboard always plays the scale from the **base key**; life, glide, chords, pitch + freq shift,
  additive tools, **5-band key-tracked EQ**, **12-slot FX rack**, presets All/Tuning/Sound). Every
  setting is a host parameter (≈ 800). Tabs: Keys & pitch · Envelope · Timbre · FX.
  Right column: 8 modulators, drag a chip onto any control. Bottom: keyboard strip (v0.8).
- **Shared kit** (`shared/`): `xen/` Stretch, Dissonance, Consonance, CalcModel, CalculatorWorker,
  Scala; `ui/` Theme, Controls (ScrubBox, RateControl…), SquareLattice, CalculatorViews,
  EnvelopeView; `dsp/` SafetyStage, Modulator, **Eq**, PartialDelay, RoughReverb, ChirpReverb.
- **SampleRRRRR** (`plugins/SampleRRRRR/`): rolling-buffer sampler effect (always recording, drag the last bars out).
  Plain pass-through with its own look; links `shared/` only for the build label.
- Pipeline: GitHub Actions builds only the changed plugins (Windows), runs their tests, and on `main` publishes
  one zip per plugin (see `docs/TESTING.md`).

## User should test (v0.7.0)
1. **Keyboard focus** (Windows): click inside the plugin, then play FL's typing keyboard — does it sound without
   clicking the window border? (After a click the plugin hands the focus back to FL's window.)
2. **Window scale** (header, under the version): − / 100 % / + , 25–200 %. Does FL's window follow?
3. **Modulate everything**: drag a number chip (right column) onto a switch, a choice (Scale method!), an
   envelope corner, an EQ node, a scale note on the curve, a partial in the plot, a tick box, a rack row.
4. **Click a link chip** (e.g. "FX 4 squash makeup"): tab opens, control glows orange. Drag the chip = amount.
5. **LFO editor**: click a modulator row; Presets, drag squares/dots, double-click = point, right-click = delete,
   Shift+drag = grid snap (X / Y grid buttons). Trigger Never / MIDI / Audio (source Input / Output / Sidechain +
   threshold), Loop / One-shot. (Input / Sidechain only carry audio if FL connects them — tell me what FL does.)
6. **Lock partials** (calculator row): lock, move the seed — timbre stays, notes still follow the seed. Unlock asks.
7. **No more Key mode / Magnet**: Scale method EDO 12 = normal piano, Seed-EDO 12 = old Seed-12. The curve always shows
   the real notes. Fundamental + Base key decide where the first note is.

## Next (user chooses)
- **Sane v0.2** after the user's first listen: kit drawer, link groups (★ leader wins), Seed scale keys, CPU work.
- FX feedback (user announced it comes after this batch).
- Partial-based FX from IDEAS.md (R1–R7), a distortion primer + tuned distortion.
- More synths using the shared calculator once Seed is curated.

## Open questions for the user
- Magnet (keys pulled to the nearest note) went with the Key modes. Missed, or fine?
- Lock buttons don't take modulators (they carry a snapshot). Other controls do.
- Merge policy decided 2026-09-30: agent keeps `main` up to date after every task.
