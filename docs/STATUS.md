# Status

_Last updated: 2026-12-20 (Nebula v0.2.0 after the first test; Ripple v0.2.0 clean + mystical)_

**Downloads:** https://github.com/Harmelsson/samplerrrrr/releases/latest — one zip per plugin, only changed plugins rebuild.
**Manuals:** every plugin has `plugins/<Name>/MANUAL.md` (every control explained; basis for voice tutorials). Seed and
SampleRRRRR written 2026-12-09; Strand and Sane have one; Beef's manual is still `plugins/Beef/README.md` (rename later).

## Nebula v0.2.0 (spiral sampler: rebuilt after the user's first test) — waiting for the user's ears + eyes
`plugins/Nebula/` (instrument, `Prtl` / `Nbla`). **Manual: `plugins/Nebula/MANUAL.md`.** User on v0.1 (2026-12-20): good
direction, funky sounds, likes the look; loves STRETCH paint and BRIGHT's shimmer; but CLOUD = "cheap reverb", push/pull
"too artificial, artifacts", GROW seeds not stable, wells outside the circle, no sample start/length, unclear what does
what, CPU heavy (2 instances ~15 % in FL). Then: "a blast of work, any direction". v0.2:
- **CLOUD rebuilt** = real Paulstretch layer (16384-pt windows, fresh random phases), cross-faded with the clear sound.
- **Wells**: only tonal peaks bend (noise stays), bends glide ~0.25 s; PUSH = smooth lens + dimmed note (a hole); PULL blooms.
- **START / END** handles on the time ring (loop inside them); **scrub** = grab a playhead (or Shift+drag the ring).
- **DRIFT** knob: wells sway around their home. **GROW** seeds A-D + ORIGIN are stable, remember your edits.
- **Shows what it does**: streaks where wells bend pitches, dark holes for push, glow tinted gold/violet by paint.
- **CPU**: own SSE inverse FFT, stereo in one FFT, per-hop tables: a plain note ~0.5 % (v0.1 ~1.5 %); field ~4-5 ms/frame,
  12 fps when idle. STRETCH paint and BRIGHT untouched (sound the same).
3 new params appended (start, end, drift); 83 headless checks. Demos + screenshot: project files `nebula/v0.2/`.
### What to listen / look for (Nebula v0.2.0)
1. CLOUD 100 + SPEED 0.1-0.3 (or 0) on a vocal / pad: smooth endless shimmer now, no "cheap reverb"? CLOUD 30-60: both.
2. PULL wells (C, E, G, big): cleaner than v0.1? Breath / drums should stay unbent. PUSH on a held chord: a hole, no tearing?
3. DRIFT 50-100 with a pull well: slow organic wobble? Watch the well sway.
4. START / END on the ring: cut a long sample, loop one bar. Grab a white playhead dot and scrub.
5. GROW, A -> change something -> C -> back to A: your change still there? ORIGIN works like a 5th slot?
6. CPU in FL: two instances with a few notes, compared with v0.1's ~15 %.

## Ripple v0.2.0 (water-bowl synth: clean + mystical, 2026-12-20) — waiting for the user's ears
`plugins/Ripple/` (instrument, `Prtl` / `Rppl`). **Manual: `plugins/Ripple/MANUAL.md`.** A bowl of water holding the
spectrum on a pitch spiral; notes / clicks drop pebbles, rings spread and bounce, only what they touch sounds.
v0.1 feedback: "artificial, lots of artifacts, not clean", dry; loved TONE up = "magical organ… ambient, universal,
mystical", and the bass. v0.2 rebuilt the sound: one band-pass per semitone (clean low notes), glass + ORGAN overtones,
HALO (octaves into the hall), lush hall on everything, no distortion (look-ahead limiter, -26 dB lower gain, 30 Hz HP),
loudness evened out across SPEED / PEBBLE. New: NOTES (All / Held notes = only your chord sounds / Held + fifths;
default Held), RAIN (drops fall on held notes), SWIRL (spiral turns, rings glide in pitch), FREEZE (water stops = endless
chord). 14 presets, default "Mystic organ". Fixed a thick-water blow-up. 51 headless checks; CPU ~7 % (4 notes) / ~19 %
(16 stirred notes, fastest). Demos + screenshot: project files `ripple/demos-v0.2/`, `ripple/ripple-v0.2.0.png`.
### What to listen for (Ripple v0.2.0)
1. Default "Mystic organ": hold chords. Only the chord's notes sound, through all octaves, organ-like, with a hall. Clean?
2. Is anything still harsh / crackly / "artificial"? Which preset or knob? (Breathing air = the noise side.)
3. Deep bass organ: low notes clear and deep, not muddy?
4. RAIN on a held chord, SWIRL (glides), FREEZE (press while it rings, drop pebbles into the ice, press again).
5. ORGAN and HALO: more / less magic? NOTES All vs Held vs Held + fifths: which feels best as a default?

## Right-click = FL's automation menu, all plugins (2026-12-17) — waiting for the user's test
User: "each knob and setting that is automatable to be just activated with right click? Without needing to click on
'Multilink to controllers'". Shared helper `shared/ui/HostMenu.h` asks the host for its VST3 per-parameter menu
(`getHostContext()->getContextMenuForParameter`); in FL it holds Create automation clip / Link to controller / Edit events.
Controls with their own right-click items (remove modulator, Sane links, Seed EQ band on/off) keep them on top, FL's
below. Multi-parameter handles (Vortex holes, EQ nodes, envelope corners) get one submenu per parameter. Versions:
Beef 0.1.1, Elegy 0.1.1, Ivory 0.3.1, SampleRRRRR 0.2.1, Sane 0.3.1, Seed 0.8.1, Strand 0.2.1, Vortex 0.4.1.
**Maya** has it since v0.4.1 (every knob, menu, listener window and AUDIO-tab row; knobs keep Maya's routing items on top). Maya Ear has no parameters. Headless checks in BeefTests + MayaTests (fake host); FL itself untested.
### What to check (any plugin, VST3 in FL)
1. Right-click a knob: FL's menu appears? "Create automation clip" makes a clip for THAT knob? "Link to controller" works?
2. Right-click must not move the knob. Left-drag / double-click as before.
3. Vortex: right-click a hole -> Pitch / Channel / Mass / Spin submenus. Sane / Seed: modulation items still there on top.

## Maya v0.4.2 (audio-reactive image + video visualizer, OpenGL) — waiting for the user's eyes
`plugins/Maya/` (effect, `Prtl` / `Maya`) + **MAYA EAR** (`Prtl` / `MyEr`, `plugins/Maya/Ear/`, same zip).
**Manual: `plugins/Maya/MANUAL.md`.** Images/videos -> GPU dot clouds / lines / mesh in 3D (3 layers x 4 slots, per-slot
ADJUST conversion, morph, flow, glitch, kaleidoscope, trails, moods); Maya Ear per track + MODULATORS side panel (v0.3).
User on v0.1: "magnificent". v0.2: videos + ADJUST. v0.3: Ears, drag-to-knob, plain start. **v0.4** (user 2026-12-17):
- **BORDER / SHAPE / ROUGH** in ADJUST (replaces EDGE FADE): Oval (= old fade), Soft square, Circle, Torn, Smoke, Dust.
- **MORPH** style per layer (Fade, Fly = old, Crawl default, Swarm, Melt, Burst) + **MORPH TIME** (0-10 s, 1.5 s): an IMAGE
  jump now travels at one picture per MORPH TIME. Dots pair with dots in the same region (Hilbert-curve order), so the
  old form visibly crawls into the new one. Lines morph behind the same front.
- **Mouse wheel**: knobs / menus / scopes only take the wheel after the pointer rested ~1/3 s and the page wasn't just scrolled.
- **v0.4.1: right-click** any knob / menu / listener window / AUDIO row = FL's menu for it (Create automation clip, Link to controller), below Maya's own routing items.
- **v0.4.2 fixes** (user test 2026-12-17): ADJUST **ROTATE 90 / FLIP** (exact); phone photos upright (EXIF); Windows video
  row order (advanced MF converter + the type's stride sign); SPIN angle / time kept in the processor (window close or
  screen move no longer resets it); second screen: GL window re-created after a scale change + checked against its real
  size, whole GL window cleared; video frames 3-10 ms (were 11-40 ms with ADJUST: tone LUT, cached BORDER mask, faster dots).
123 headless checks (GL ones via EGL). Windows video decoding (Media Foundation) still only compiled by CI, never run.
Demo: project files `maya/maya-v0.4.0-morph-styles.mp4` (6 styles, 6 s each).
### What to look for (Maya v0.4.2)
0. v0.4.2: a video / photo that came in upside down: right way up now? If not, ROTATE 90 / FLIP fix it exactly.
   Move Maya to the second screen: no smeared copies, panel complete? SPIN a picture, close + reopen: same angle?
   A video with ADJUST settings (KEY, BORDER Smoke): still lag spikes?
1. A photo / video slot: SHAPE Torn or Smoke, BORDER 30-60 %, ROUGH: does the square card disappear nicely?
2. Two pictures on a layer, IMAGE 1 -> 2 with each MORPH style; MORPH TIME 4 s+: do the dots visibly crawl into the new form?
3. Scroll the panel up and down over the knobs: no knob changes any more? (Hold still on a knob, then scroll = still works.)
4. Old project from v0.3: same look (EDGE FADE -> Oval, MORPH Fly, MORPH TIME 0 = as before). New Mayas: Crawl, 1.5 s.
5. Right-click a knob: Maya's routing items, then FL's items (Create automation clip...). Do FL's items work?
6. From v0.3: Maya Ear names show up? Delete Maya from the master: still a crash?

## Elegy v0.1.0 (NEW: modern concert grand + lush hall, microtonal) — waiting for the user's ears
`plugins/Elegy/` (instrument, `Prtl` / `Elgy`). **Manual: `plugins/Elegy/MANUAL.md`; research: `plugins/Elegy/README.md`.**
User 2026-12-16: keep Ivory (old / church / crackly) as it is; a second piano for "soul twisting beautiful" Steinway-class
sounds + a lush reverb. New, heavier engine (nothing shared with Ivory except the tuning code): real-time hammer-felt
collision per blow (contact 3.4 ms A0 / 1.8 ms C4 / 0.65 ms C7), coupled unison strings solved exactly (two-stage decay +
beating), phantom partials (forte bass bite), true-stereo generated soundboard with per-key voicing, sympathetic bloom,
una corda / sostenuto / half pedal, 16-line FDN hall (3-band decay, LUSH modulation, SHIMMER). 4 grands (Concert, Romantic,
Brilliant, Salon), 3 mic setups, 14 presets, Ivory's full tuning panel + key editor. 95 headless checks pass; CPU 40 notes +
pedal + hall ≈ 20 % of one core. Demos (normalised to -3 dBFS peak): project files `elegy/demos/`.
### What to listen for (Elegy v0.1.0)
1. Presets Concert Grand, Nocturne, Film Score Hall, Velvet Pianissimo: does it move you? Too dark / too bright?
2. Play pp to ff on one key: soft = round and warm, loud = opens up and rings (DYNAMICS widens / narrows the range).
3. Hold a chord ~10 s: fast first fade, then a long singing tail with slow shimmer (UNISON 0 vs 60 to compare).
4. Sustain pedal down, play, then wait: the halo (BLOOM). Soft pedal (CC67): softer, darker, longer tail.
5. HALL knobs while notes ring: no clicks; DECAY 8 s + LUSH 70 + SHIMMER 50 = "Angel Shimmer".
6. Any key much louder / quieter than its neighbours (the board voicing should keep them even)?

## Vortex v0.4.0 (user: "pushes away frequencies" + "your creativity") — waiting for the user's ears
`plugins/Vortex/` (effect, `Vrtx`). **Manual: `plugins/Vortex/MANUAL.md`.** v0.3 (clean pull, FALL) kept as is; all new
controls at 0 = v0.3 sound. New: **3 WHITE HOLES** (bright, spiky; FORCE 1-3): push frequencies away from their pitch (above
goes up, below goes down, a gap opens; a tone right on one is torn into two tones, level kept). **WORMHOLE**: what black hole
n catches comes out of white hole n at the white hole's pitch / channel; **TRANSIT** 0-1.5 s turns it into a transposed echo
(dotted tunnels with travelling dots). **ORBIT**: all holes circle around their spot on their own. **NOVA**: every hit flings
each partial to a random pitch and it glides back (shock ring). 8 new presets. Window 1180 x 820 (bigger circle, new knob row).
64 headless checks pass; CPU 3.2 % defaults / 8.9 % everything on. Demos: project files `vortex/demos-v0.4/`.
### What to listen for (Vortex v0.4.0)
1. An old project / preset with Vortex v0.3: sounds the same (new knobs all 0).
2. Preset "White hole: tear the chords apart" on chords; drag the white hole slowly through a held chord.
3. Preset "Wormhole: bass reborn as air" on a bass line / drums; then "Wormhole echo" and "Ping-pong wormholes".
4. Preset "Orbiting holes" on a pad: the sound should move on its own. ORBIT back to 0: holes go home.
5. Preset "Supernova drums" on a drum loop: every hit explodes and falls back; a held pad alone stays untouched.
6. Is anything too extreme / useless in a big part of its range (FORCE, NOVA)?

## Ivory v0.3.0 — lush: MOTION section, long hall, tuning export (2026-12-15)
`plugins/Ivory/` (instrument, code `Ivry`). Manual: `plugins/Ivory/MANUAL.md`; research: `plugins/Ivory/README.md`.
v0.2 (piano types, stereo soundboard, presets, RELEASE / WARMTH, calculated tunings, working WIDTH / RESONANCE / PIANO #)
reviewed with fresh eyes: it held up; the missing piece for "lush / characteristic" was everything after the strings.
New: **MOTION** (TAPE wow / drift / flutter up to a seasick cassette, CHORUS stereo ensemble, TREMOLO stereo auto-pan in
eighth notes of FL's tempo); ROOM 100 now a long shimmering hall (~8 s, all reverb lines move); **EXPORT** in the tuning
panel saves the current tuning as .scl + .tun (keep calculated tunings, use them in Seed / Strand); 6 new presets.
All three motion knobs are bit-exact "off" at 0, so old projects sound the same (except ROOM > ~70: longer now).
175 headless checks pass; CPU 40 notes ≈ 21 %. Demos: project files `ivory/demos-v0.3/` (new presets).
### What to listen for (Ivory v0.3.0)
1. Presets Cassette Felt, Suitcase Tines, Chorus Tines, Ensemble Upright, Endless Hall Grand, Seasick Toy: lush enough now?
2. TAPE 30 (gentle drift) vs 100 (seasick) while holding a chord; turning it up fades the wobble in (~2 s), no jumps.
3. Tine Electric + TREMOLO 60: does it swing in time with FL's tempo? Change the tempo.
4. ROOM 100 + REVERB 70: long hall without metallic ringing?
5. Tuning: pick "Fits the piano's timbre" or a Generator stack, EXPORT, then load the .scl in Seed / Strand.
6. Still open from v0.2's list: which piano types are keepers, RELEASE default 20 OK?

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

## Sane v0.2.0 — superseded by v0.3.0 above (plan: `docs/SANE_V02_PLAN.md`, mockups `docs/mockups/sane/`).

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
