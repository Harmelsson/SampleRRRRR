# Status

_Last updated: 2026-12-15 (Vortex v0.3.0: clean pull (no wobble / level loss) + FALL)_

**Downloads:** https://github.com/Harmelsson/samplerrrrr/releases/latest — one zip per plugin, only changed plugins rebuild.
**Manuals:** every plugin has `plugins/<Name>/MANUAL.md` (every control explained; basis for voice tutorials). Seed and
SampleRRRRR written 2026-12-09; Strand and Sane have one; Beef's manual is still `plugins/Beef/README.md` (rename later).

## Vortex v0.3.0 (review of v0.2 with fresh eyes) — waiting for the user's ears
`plugins/Vortex/` (effect, "Partial", `Vrtx`). **Manual: `plugins/Vortex/MANUAL.md`.** v0.2 (user's v0.1 wishes: holes really
pull + bent rays, center-line snap, presets, transparent at zero) checked again: all of that works. Found + fixed: a pulled tone
**wobbled in level by 15-30 dB and lost ~3 dB** (the bins of one tone were pulled by different amounts and beat against each
other) -> now moved by true frequency + phase-locked: wobble < 0.5 dB, level kept (also cleaner SPIN / WHIRL). **New: FALL**
(knob next to MASS 3, default 0 = v0.2 behaviour): each new note / hit starts at its own pitch and accelerates into the hole
(the user's original "200 Hz would become *slowly* 100 Hz"); with mass 100 it is heard, then vanishes. 2 new presets
("Gravity drop", "Event horizon"). 42 headless checks pass. Demos: project files `vortex/demos-v0.3/`.
### What to listen for (Vortex v0.3.0)
1. Kick through Vortex at defaults: identical to bypass (v0.2 fix; also after using DISSOLVE / WHIRL / holes and setting them back).
2. Preset "Bass collapse": the bass becomes one steady 100 Hz drone, no tremolo / flutter, no volume drop (MASS 0 -> 70).
3. Preset "Gravity drop" on drums / a bass line: every hit dives into 55 Hz. Turn FALL 0.1 -> 2 s.
4. Preset "Event horizon" on chords / vocals: each note is heard, then falls into 300 Hz and vanishes.
5. Drag a hole left / right (pitch) and up / down (channel); it snaps to the dashed line. SAVE / load a preset.

## Ivory v0.1.0 (NEW: lifelike microtonal piano) — waiting for the user's ears (2026-12-15)
`plugins/Ivory/` (instrument, "Partial", code `Ivry`). Manual: `plugins/Ivory/MANUAL.md`; research notes: `plugins/Ivory/README.md`.
Modal string model (no samples): inharmonic partials (B per register), prompt + aftersound with detuned unisons, felt hammer
(velocity = louder + brighter), strike point, phantom partials, ff pitch glide, dampers (none in the top 1.5 octaves),
sustain (half-pedal) / sostenuto / soft pedal, 128 sympathetic strings tuned to the current tuning, knock + mechanical noises,
soundboard, tone, compressor, reverb. LIFE = every strike different; AGE + PIANO # = fixed per-key unevenness.
Tuning: Equal steps (N per period, ref key/Hz), Scala .scl + .kbm, .tun, and a KEY EDITOR to type any Hz on any key
(follows the last MIDI key). Everything live on ringing notes. 44 headless checks (pitch exact to 0.2 c, 19-EDO, JI, .kbm
unmapped keys, live retune, dampers, Life 0 identical / Life 60 different, levels, state). CPU (Linux): 40 notes with pedal ~23 %.
Demos: project files `ivory/demos/` (piece default / 19-EDO / just / old upright / bells / soft felt, Life 0 vs 70, pedal bloom).
### What to listen for (Ivory v0.1.0)
1. Play a melody + chords: does it sound like a piano? What sounds fake first (attack, decay, bass, treble)?
2. Repeat one key: LIFE 0 = identical, LIFE 50 = alive. Too much / too little variation?
3. Sustain pedal (and half-pedal if your controller does it), RESONANCE up: bloom after staccato chords with pedal.
4. Release keys high up (above ~F6): they ring on (no dampers, like a real piano).
5. KEY EDITOR: play a key, type 300 + Enter while holding it: it glides there. Load a .scl (e.g. from Seed), a .tun.
6. STIFFNESS 300-1000 % (bells), AGE 100 (bar upright), HARDNESS / TONE extremes. Levels OK? (Ivory leaves headroom.)

## Sane v0.3.0 — merged 2026-12-10, waiting for the user's ears (2026-12-09)
Built from mockup 3 + the user's v0.1 wishes (the user never gave an explicit verdict on mockup 3; built per the plan).
**Manual (every control):** `plugins/Sane/MANUAL.md`. 71 headless checks pass (Linux); VST3 compiles.
**New:** exciter attack / hold / decay (drag handles), RANDOM vs LOCK noise + seed + dice, 3-band TONE on the noise
before the loop; DYN EQ slot type (5 bands; in loop gain = dB per 50 ms = ring time per band); OUTPUT EQ tab (5 dynamic
bands); MODULATION row above the keys (VEL, KEY, RAND, ENV 1-2, LFO 1-4, WHEEL, PRESSURE; drag onto any knob/bar, white
rings, link list); old velocity/key knobs become links when old projects load. CPU (Linux, 12 voices): default
24 % -> 20 %, extreme 75 % -> 57 % of one core.

### What to listen for (Sane v0.3.0)
1. Old FL project with Sane v0.2: loads and sounds the same (velocity / key behaviour now shows as links).
2. LOCK + dice: every hit identical; click dice until a hit you like. RANDOM: alive again.
3. Exciter attack up to 10 ms+: soft mallet; hold up: louder, denser ring. Decay long: brush.
4. TONE high -12: the RING turns dark (not only the click). Mid boost + sweep freq: the loop "rings" where the bell is.
5. Dyn EQ slot IN LOOP: drag a band up (+): that frequency rings longer, too far = howl (stays safe). Down: dies fast.
6. OUTPUT EQ tab: dynamic bars; threshold low + a band's dynamic -6: loud hits duck that band.
7. Drag VEL / ENV 1 / LFO onto knobs. ENV 1 -> filter cutoff (minus): ring closes as it decays. WHEEL -> feedback live.
8. CPU in FL compared with v0.2 (should be lower).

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

## Beef v0.1.0 (NEW: sample beefer effect) — waiting for the user's ears
`plugins/Beef/` (effect, manufacturer "Partial", code `Beef`). Any audio in -> heavy, bassy, analog. Manual (every knob explained):
`plugins/Beef/README.md`. Knobs: BEEF (comp + tube drive + low lift), SUB (octave divider, 1 then 2 octaves down),
GROWL (16-band vocoder, carrier = the sub-octave squares), TONE (dark <-> bite, also shifts vocoder formants),
MELT (wavefold, then a feedback comb tuned to the octave below the input), MIX, OUTPUT. 4x oversampled at 44.1/48 kHz.
393 headless checks pass (Linux). Demo renders (dry + 5 settings for drums / voice / speech / bass): project files `beef/demos/`.
**Could not be tested here:** how it sounds by ear, FL Studio itself. User flagged the UIs in general look bad (fix later).

### What to listen for (Beef v0.1.0)
1. Defaults on a drum loop: heavier, denser, more low end — but not much louder (level is compensated).
2. SUB 0 -> 50 on a kick or a sung line: an octave-down sub follows the pitch. Above 55 %: rumble 2 octaves down.
3. GROWL 100 on a vocal (TONE dark 50): bassy robot / monster voice, still understandable?
4. TONE full left / right: huge-and-soft vs. aggressive-mids.
5. MELT 30 (buzzy fold) and 85 (ringing, gliding comb): weird enough? Does the ring stop after the sample ends?
6. Twist every knob while audio plays: no clicks. Is any knob range useless (nothing happens in a big part)?

## Strand v0.2.0 — the user's "later" wishes built (2026-12-08) — waiting for the user's ears
`plugins/Strand/` (instrument, "Partial"). User 2026-12-08: "may be my favourite sound design tool yet", wants this
direction (fast sound design / workflow booster); flagged the UI as ugly (not to fix yet).
**Manual for every control (for the planned voice tutorial): `plugins/Strand/MANUAL.md`.**
**v0.1.0 had:** partials found + drawn over a spectrogram, SNAP to N-EDO (two modes), hand edits per partial, sampler
(keys, speed incl. freeze/reverse, loop), Spread, Breath, Width, demo voice.
**v0.2.0 adds (the user's 2026-11-13 "later" wishes):** MELODY PEN (draw the melody, the whole voice follows = drawn
auto-tune; Drawn melody %), PARTIAL PEN (draw new overtones, editable like detected ones, 64 per sound), melody
detection (harmonic sieve), What snaps = The melody (classic auto-tune), Melody % (0 monotone, -100 upside down),
Scale = Scala .scl (the Seed calculator link: Seed exports .scl) / Harmonics of the voice / Harmonics of the key,
sustain pedal. **Fixed:** a project saved while a file was still analysing lost the file + edits.
121 headless checks pass; melody tracker matched an independent tracker on espeak speech (137/137 frames < 50 c).
**Still open from the wishes:** none of the named ones; a direct live link to Seed's calculator (beyond .scl) is
possible later if the user wants it. UI redesign: user flagged, not started.

### What to listen for (Strand v0.2.0)
1. Version label bottom right says v0.2.0.
2. MELODY PEN on your own vocal: draw a new melody over the dotted line, PLAY. Same voice, new melody? Right-drag erases.
3. Drawn melody % 0 → 100 while holding a note: morph from sung to drawn.
4. What snaps = The melody + SNAP: natural auto-tune (compare with Every overtone = the weird timbre snap).
5. Melody % 0 (robot monotone), -100 (melody upside down), 200 (exaggerated).
6. PARTIAL PEN: draw a line, it plays at once; select it, Alt-drag level, RESET deletes.
7. Scale = Harmonics of the key on a drum loop, SNAP on, play bass notes. Harmonics of the voice on a rough sound.
8. LOAD .SCL (e.g. a .scl exported from Seed). Save the FL project, reopen: line, drawn partials, scale come back.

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
The per-note "velocity → X" bars are gone (replaced by modulation).
Superseded by v0.3.0 above.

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
- **Sane** after the user's v0.3 listen: kit drawer, link groups (★ leader wins), Seed scale keys, drawn LFO / env shapes.
- FX feedback (user announced it comes after this batch).
- Partial-based FX from IDEAS.md (R1–R7), a distortion primer + tuned distortion.
- More synths using the shared calculator once Seed is curated.

## Open questions for the user
- Magnet (keys pulled to the nearest note) went with the Key modes. Missed, or fine?
- Lock buttons don't take modulators (they carry a snapshot). Other controls do.
- Merge policy decided 2026-09-30: agent keeps `main` up to date after every task.
