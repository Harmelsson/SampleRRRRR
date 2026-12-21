# Log (append-only, newest at bottom)

Entry format:
`## YYYY-MM-DD — session N — short title` then Done / Worked / Failed / User feedback / Next.

---

## 2026-09-26 — session 1 — project kickoff & workflow
**Context:** Repo had ArtHar notes (`xenharmonic_software_notes.md`, `questions.md`) and ArtHar
concept art. User: ArtHar moves to a separate standalone project; this repo is for experimental
JUCE VSTs for FL Studio. User = tester/vision director, agent = coder. Wants weird, unconventional
plugins. Sessions may end without warning → document after every task.

**Done:**
- Created `CLAUDE.md` (session protocol, project rules, planned layout).
- Created `docs/STATUS.md`, `docs/LOG.md`, `docs/LESSONS.md`, `docs/IDEAS.md` (13 seed ideas).
- Checked container: cmake/g++/clang/ninja present, JUCE repo reachable → local compile + headless
  DSP tests are possible; Windows VST3 must come from GitHub Actions.

**Decisions:**
- JUCE + CMake, VST3 target, Windows via CI.
- Shared non-bypassable safety stage in every plugin (carried over from ArtHar's hearing-safety rule).
- ArtHar docs kept as math reference only; their tech/design decisions don't apply.

**Next:** user picks first plugin (Seed vs Stretch Resonator) → Task 0 pipeline + that plugin.

## 2026-09-26 — session 1 — ArtHar calculator discovered & reviewed
**Context:** User revealed the ArtHar calculator already exists (Rust, v1.0, "advanced and usable",
no sound) and should be the base. It lives in private repo `Harmelsson/arthar`, which another
cloud session is modifying right now.

**Done:**
- Attached `Harmelsson/arthar` read-only, cloned snapshot `8bf556f`, read ARCHITECTURE, GLOSSARY,
  PROJECT_LOG and the calculator's stretch/loudness/dissonance/scale code.
- Wrote `docs/ARTHAR_REFERENCE.md` (summary + how to attach + integration decision).
- Updated CLAUDE.md and IDEAS (Seed = the calculator made playable).

**Decision (reversible, flagged to user):** port needed math to C++ in `shared/xen/`, use the Rust
crate as a test oracle — not FFI-linking. Reasons in ARTHAR_REFERENCE.md.

**Failed / blocked:** `cargo test` on arthar here fails — container has rustc 1.94.1, arthar needs
1.95. Fix when needed: `rustup update`.

**Next:** user answers: first plugin, merge policy, artifact download, and OK on port-to-C++.

## 2026-09-26 — session 1 — relationship clarified, Seed chosen
**User:** ArtHar and the VSTs are *completely different things*: ArtHar will never run VSTs; the
link is shared idea-origins and overlapping mechanism logic, nothing else. If something should
exist in both, the user asks for a total rewrite for that system. Arthar files are for reference
only, read only when the user points at a plugin there. "Copy what you can, that's the first step."
**User on Seed:** loves it. Core concept rule: *everything is dynamic* — changing the seed while
holding a note must be heard live; since notes' positions change, notes may be created/terminated
while playing → wants ideas for that problem. Seed is a synth → smoother, less intimidating UI,
gentler scrubbing/scrolling.
**Done:** CLAUDE.md + ARTHAR_REFERENCE.md rewritten to match (no oracle/linking, dynamic rule).

## 2026-09-26 — session 1 — Seed v0.1.0 + build pipeline
**Done:**
- CMake/JUCE 8.0.15 scaffold, shared safety stage + stretch math + gentle UI widgets.
- Seed v0.1.0: additive synth with rotator oscillators, control-rate (32 samples) smoothing
  (~30 ms), power-normalised voices, Nyquist and sub-audio fades, 16-voice stealing, drone,
  pitch bend ±2 st, keys-follow-seed (blends 100 c/key ↔ period/12 per key, so toggling glides).
- `tools/SeedTests`: 22 checks — all PASS on Linux (spectrum 1/n exact to 3 decimals, seed-2.5
  partial 2 at 1100 Hz, glide max-step 0.099 vs steady 0.078, worst-case peak = 0.794, state).
- UI snapshot checked via xvfb (`SeedTests --snapshot`); first layout had overlaps → fixed.
- GitHub Actions Windows workflow + docs/TESTING.md (install guide for the user).
- docs/SEED_NOTE_LIFE.md: 6 ideas for notes born/dying while held (user asked for ideas).
**Worked first try:** compile (only -Wfloat-equal warnings, fixed with juce::exactlyEqual).
**Not verified yet:** the Windows CI build itself, and anything in real FL Studio.

## 2026-09-26 — session 1 — user can't find the build → Releases
**User:** looked at the repo front page (main branch), saw no "green" anything, didn't know where
builds live. Also: on note birth/death — "we will test out different ideas, there is no harm in
creating variety" → implement several as selectable modes.
**Done:** CI publishes every successful build as a GitHub Release (front page → Releases box);
TESTING.md rewritten accordingly. Windows CI run #1: configure OK (4.5 min), build in progress.

## 2026-09-26 — session 1 — first green Windows build
- CI run #2 succeeded (compile + SeedTests on Windows). Sent the user the run link (artifact).
- Tried to download the artifact to send it directly: blocked by the container's proxy.
- User asked whether the agent could build Windows itself faster → no (Linux container,
  cross-compile untestable). Instead: docs-only pushes skip CI, superseded runs are cancelled.

## 2026-09-26 — session 1 — user tested v0.1 → v0.2 requests
**User feedback (build #2):** "holy moly, really nice for a first build!!!" but "looks kinda shit" →
redesign in ArtHar's dark style (sent an ArtHar v1.0 screenshot: near-black, off-white, thin frames,
letter-spaced caps section titles, number boxes with arrows, square-dot plots, scale table right).
Requests: velocity-dependent note volume; decay + sustain with an envelope in ArtHar style; the
dissonance-curve calculator on top. Vision: every synth gets the same/similar calculator on top;
calculator decides where notes/partials go; per synth some rules stay default, some modifiable,
some heavily modified. Synths will serve different purposes (plucks, drums, bells, whack sound
design). Seed = exploration for now.
**Plan v0.2.0:** C++ copy of dissonance.rs (curve, dips, strength, golden-section refine) in a
background worker; ArtHar-style shared UI kit (two-colour theme, per-digit ScrubBox, segmented
toggles, square lattice plots with easing + afterglow, scale table); ADSR + velocity sensitivity;
Fundamental + Min dip strength params. Keyboard does NOT play the found scale yet (that's the
note-life work, next).

## 2026-09-26 — session 1 — Seed v0.2.0 (ArtHar redesign + calculator + ADSR)
**Done:** C++ copy of ArtHar dissonance.rs (`shared/xen/Dissonance.h`, differences documented in
its header: pruned negligible pairs, grid ≤2000 points, |period| for seeds < 1) + background
worker; ArtHar-style UI kit in `shared/ui/`; Seed editor rebuilt (1160×800); new params
fundamental, minDip, decay, sustain, velocity (version hint 2); engine ADSR + velocity curve
(vel^(2·sens)) + fundamental as key-60 anchor in Seed-keys mode.
**Verified:** 35/35 checks. Curve copy matches ArtHar's pinned seed-2 notes to 0.1 c and seed 2.5's
strongest dip (927.93 c). 64 partials: ~90 ms per curve.
**Failures along the way (fixed):** `Font::getStringWidthFloat` gone in JUCE 8; a member named
`hitTest` hid Component::hitTest; sustain 0 never ended notes (smoothed value never reached 0 →
smoothing now snaps); "·" rendered as "Â·" (JUCE reads const char* as Latin-1); scale table clipped.
**Found, not a bug:** seed 0.5 (undertones) has only shallow dips (fifth ≈1.5%) → with the default
2% cut-off its scale is empty. Musically real: loud partials in the bass = smooth roughness.

## 2026-09-26 — session 1 — CI check-in results
- Run #1 green (took ~20 min: first run, no JUCE cache). #2 green. #3/#4 failed only at the Release
  step (403, see LESSONS). #5 green and published Release `build-5` (Seed v0.1.0).
  With the JUCE cache warm, configure takes ~30 s and the build ~10 min.
- Run #6 = Seed v0.2.0, check-in scheduled for 08:01 UTC.
- 08:01 check-in: run #6 (Seed v0.2.0) green on Windows incl. all 35 tests; Release `build-6`
  published. Handed to user.

## 2026-09-26 — session 1 — user loved v0.2.0, playground brief
**User:** "Holy shit... amazing work!!!" Minor bugs will be reported later. Brief for the next few
hours (user away): turn Seed into an experimental playground, chaotic on purpose; wants pitch
shifting, full automation of anything modifiable, presets (reuse a tuning with another sound),
ArtHar-style custom/disabled notes, custom partials + loudness, consonance method,
additive/subtractive tools, random modifiers, marked calculator modifications that fall back to
the calculator value when removed, synth separate from calculator, creative FX (delay on specific
partials, uncomfortable reverb). "~1.5 h of experimentation". Design: docs/PLAYGROUND.md.
Read ArtHar v1.4 (commit 4185c4b) consonance.rs + scale.rs note switching, with user's permission.

## 2026-09-26 — session 1 — Seed v0.3.0 playground built (user away)
**Done (see docs/PLAYGROUND.md):** consonance copy (ArtHar v1.4) · CalcModel (partial/note edits as
offsets with neutral values, custom slots) · calculator worker moved into the processor (message-
thread pump, try-lock handoff to audio) · ~300 params in SeedParams (TUNING vs SOUND groups) ·
engine rewrite (72 oscillators/voice, stereo spread, 4 key modes, glide, life, pitch + freq
shift incl. through-zero, tilt/odd-even/formant/shimmer, noise, per-voice SVF + filter env, two
partial-selective sends) · PartialDelay (ping-pong, spiral pitch per repeat) · RoughReverb (combs
on the scale + twins detuned to max Plomp-Levelt roughness, twins on the other ear) · 4 modulators
(sine/tri/saw/square/S&H/smooth/drift) · Dice/Mutate · presets (All/Tuning/Sound) · editable plots
+ scale table with orange "modified" markers · tabbed synth UI (1200×820).
**Verified:** 55/55 checks incl. consonance = ArtHar's 4:5:6:7 (seed 2) and stretched version
(2.5); edits mark + reset; muted/shifted/custom partials in the spectrum; Scale & Magnet keys;
pitch/freq shift; worst-case FX + 12× Dice stay finite and under the ceiling; mod moves the
calculator's seed; preset scopes.
**Worked first try:** the whole plugin compiled without errors after the rewrite; all new tests
passed on the first run (numbers inspected, they're meaningful).
**UI fixes after snapshots:** Dice tuning button squeezed; modulator rows wrapped.
**Known/unknown:** CPU in FL not measured yet (72 osc × 16 voices worst case); FX worst case
drives the limiter hard (safe, but loud) — levels may want taming after the user listens.
- v0.3.1 (same session): chaos toys — Chord (size/step; in Scale mode steps are scale degrees),
  partial Wander (shared random walk per partial), loudness Scramble. `--bench` CPU check added.
  Timbre tab relaid into two rows (first version overflowed the page). 59/59 checks.
- 09:05 check-in: CI run #9 (Seed v0.3.1) green on Windows incl. all 59 tests; Release `build-9`
  published (run #8 for v0.3.0 was cancelled by the newer push, as designed).

## 2026-09-26 — session 1 — user tested v0.3.1 (build 9) → v0.4 requests
**User:** "pretty decent for a first try". Questions: what are Seed-12, Magnet, Bend range, Chord
size/step, Mutate? Feedback:
- notes on the curve barely visible;
- MIDI: only 11 differentiated keys (12 with the next octave) of the usable scale, so a 20-note
  scale doesn't mean relearning the piano — and those 12 keys must be SELECTABLE;
- attack must go to 0 ms (even if it clicks); envelope times with 2 decimals of ms;
- dissonance/consonance settings should only show for the selected method;
- middle-click in empty space on the note plot sometimes creates a custom note (bug);
- custom partials like ArtHar (v1.15): tick boxes; they affect the calculation only when ticked;
- likes Dice sound/tuning, but wants "Dice settings" per page affecting only that page.
Read ArtHar v1.16 (83e50a9) partial tick feature with the user's permission.
**Mid-turn additions from user:** "Reset edits doesn't reset everything, the modulators stay";
"I'd like a visual representation of which note I'm pressing (see ArtHar)"; and "I'd like to revoke
my 12 key thing, I can do it manually by disabling and enabling notes. Sorry :D".
**Done (v0.4.0):** 12-keys mode built then removed again (default key mode = Scale instead);
played-note emphasis (ArtHar-style, engine reports held keys' note cents → UI matches within
15 c, 0.18 s fade); notes drawn much more visibly; env times 0 ms + 2 decimals (0 ms stage = one
sample); method-specific boxes; middle double-click bug fixed (left-only double-click adds);
Scale tick params p{n}scl / cp{k}scl + PartialsTable; per-page Dice/Mutate/Reset + Init; Reset
edits clears ticks + calculator-aimed mods. Window 1200×880. 66/66 checks.
**Answered in chat:** Seed-12, Magnet, Bend range, Chord size/step, Mutate.
- 14:44 check-in: CI run #10 (Seed v0.4.0) green incl. 66 tests; Release `build-10` published.
  (Note: the GitHub MCP release list sorts by tag name, so build-10 appears after build-5.)

## 2026-09-26 — session 1 — user tested v0.4.0 (build 10) → v0.5 requests
**User:** "feels really good to my ears". Feedback: release doesn't fade, it cuts off instantly
("something is in bad mojo"); show every scale type on the curve + the 12-EDO octave when on
Seed-12 (to see the deviation); FX "Picks" should be scrollable/continuous (between Odd and Even
= 50/50); loves the FX, wants more settings (panning…), more partial-FX ideas, an FX RACK with a
top-to-bottom chain whose slots can be swapped; compressors + other reverb types (experimental,
characteristic, simple); later learn about distortion types; everything automatable; Hz AND BPM
for every time-based setting; mod depth 2 more decimals (seed mod at 1% is drastic); import /
export scales, and maybe derive fitting partials for an imported scale (consonance / beating).
**Phase 1–2 done (v0.5.0 WIP):** release: headless release measured clean (smooth −60 dB fade), but
re-pressing a key re-used its still-releasing voice and cut the tail instantly → releasing voices
are no longer re-used (most likely what the user heard; ask to confirm). FX RACK: 5 slots top to
bottom, per slot type (Off / Partial Delay / Rough Reverb / Chirp Reverb (new, dispersive
all-pass spring tank) / Squash Comp (new, slope past ∞:1 into over-compression)), on, input
(Chain / Partials = per-slot partial bus from the engine), Picks = continuous morph between pick
rules (smoothed), mix, pan, width; ▲▼ swap slots (swaps parameter values). Delay gained
ping-pong, tone, BPM sync. BPM (host tempo) sync for modulators, shimmer, wander, delay.
Mod depth 3 decimals. Mod targets re-pointed to rack params (+ picks). Old sendA/ruleA/… params
removed (only in the user's test projects). 76/76 checks.
**Failure along the way:** a python replace that cut the old FX block also deleted the chaos-toys
params sitting after it → test crash (null param). Restored from git. Lesson added.

## Seed v0.5 WIP — Scala module (shared/xen/Scala.h)
- parseScl / writeScl / writeKbm + fitSeedToScale ("which seed makes these notes sit in dissonance valleys").
- Fit measure attempts: (1) note roughness vs timbre average → 12-EDO fitted seed 3.5 (wrong, FAILED);
  (2) valley depth at ±15/±35 c → 12-EDO 2.96 (still wrong, FAILED); (3) valley depth with the PERIOD
  weighted ×4 → 12-EDO 2.0000, Bohlen-Pierce 13 → 3.0000, JI major → 2.0000 (works). ~80 ms per fit.

## Seed v0.5.0 — Scala integration (Imported method, Import/Export/Fit buttons)
- Method "Imported" (3rd choice of Scale method): the worker draws the curve over the imported
  period and uses the file's notes; strength = valley depth (±25 c) of each note. Note edits apply.
- Import/Export via async FileChooser (export also writes .kbm). Fit seed searches 1.2–4.5 with up
  to 24 partials. The .scl text lives in apvts.state ("importedScl") and in presets (Tuning scope).
- Dice can pick "Imported" only when a scale was imported. Adding the 3rd choice shifts the
  normalised value of "Consonance" (old FL automation of Scale method would now point elsewhere).
- Tests: parse, reject garbage, BP import plays exactly (key 61 = degree 1), export round trip
  with a disabled note, .kbm, fit BP → 3.0000, 12-EDO → 2.0000, state restore. 86/86 pass.
- CI run #14 green on Windows (build + all tests) → Release `build-14` = Seed v0.5.0.

## 2026-09-30 — main was empty → new sessions saw no code
- User opened a fresh session for feedback; its agent reported the plugin "isn't in the repo". Cause:
  all work lived on `claude/amazing-planck-vf3au0`, `main` (where new sessions start) still had only
  the first upload (no CLAUDE.md either). User chose: agent updates `main` itself. Main fast-forwarded
  to this branch; CLAUDE.md now says to push to main after every task.

## 2026-09-30 — session 2 — user feedback batch 1 on v0.5.0 → v0.6.0
**User (first real try, verbatim-ish):** note lighting "not consistently showing, only when it feels
like it"; wants to **lock the scale** even when the seed changes (+ a popup warning before unlocking,
"the scale will change"); a **base key** (DAW's first MIDI note isn't the plugin's first when playing
on anything but C); **modulators** as a separate column on the right, 8 of them, listed top to bottom;
target chosen by **dragging the modulator onto a field**; one modulator → many fields; **Rate and
Division united** (only one shows when switching Hz/BPM; scrollable division, each with three versions
4/16, 4/16t, 4/16.). **FX**: more than 5 slots, scrollable rack (more FX feedback comes later).
**Filter & Noise tab can go**; instead a small dynamic visual **5-band EQ in the FX tab** (EQ at the
right, settings at the left: Q, steepness, band type; **key-trackable**). **Timbre**: same Rate/Division;
unsure what Chaos / Formant are; explain Shimmer (small reverb?). **Envelope**: "release is still just a
cutoff, it goes down and then instantly cuts at the selected length, I can even hear it clipping".
**Keys & Pitch**: what are Bend range and Life for? "12-EDO and 12-SEED should also show up on the
dissonance curve and the scale window, number scrollable 1–120 so it gives us a lot of notes."
(Session started with an empty `main`; the agent was pointed at CLAUDE.md + docs/STATUS.md.)

**Root causes found (measured, not guessed):**
- *Release*: `--release` probe showed −78 dB RMS then an instant drop to −120 dB at the set time: the
  voice was switched off when its envelope crossed 0.001 (−60 dB). Now it runs on to −100 dB (1e-5),
  i.e. −112 dBFS at a −12 dB gain: inaudible. Test: last audible block before the end < −94 dBFS.
- *Note lighting*: the UI only looked at the keys held at the instant of each 60 Hz refresh (notes
  shorter than a refresh never showed) and in 12-EDO / Seed-12 / Magnet a key's pitch is rarely
  within 15 c of a scale note (never lit). Fix: the engine latches every note-on into a ring
  (`uiHitCents`/`uiHitSeq`), the UI keeps a struck note lit ≥ 140 ms and always lights the nearest note.

**Done (v0.6.0):** see PLAYGROUND.md "v0.6.0 changes". Key design decisions:
- Modulation = LINKS (mod, parameter id, amount) kept in `apvts.state` ("modLinks" property, NOT
  parameters) and mirrored into a fixed lock-free table for the audio thread (`linkSlots`). Any float
  parameter can be a target (`ScrubBox` is a `DragAndDropTarget`; the editor is the drop handler).
  Modulators can modulate each other (one block delay). Old single `modNtarget` params are kept as
  legacy and converted to links on load (`absorbLegacyTargets`).
- New division parameters (`*beat`, 108 choices) instead of growing the old lists: old IDs keep their
  meaning. Old `*Div` params are unused legacy.
- The per-voice Filter + Noise were removed from the UI AND the processor stopped driving them (the
  engine code is dormant); their parameters stay (legacy IDs).
- EQ = Cytomic SVF sections (`shared/dsp/Eq.h`), per voice, before the FX rack; cut steepness = 1–4
  Butterworth sections; key track per band. Display response uses the same maths.
- Scale lock: snapshot of the raw scale (`lockedRaw`) saved in state ("lockedScale") and presets
  (Tuning part); the live curve keeps updating. Unlock asks first (`AlertWindow::showAsync`).
- EDO / Seed-EDO are calculator methods (notes placed at k·P/N, strength = valley depth like Imported).
  `kEditableDegrees` 32 → 120, `kMaxRawNotes` 64 → 128 (≈ 240 note-edit parameters).
- FX rack 5 → 12 slots; engine partial buses are now generic (only active buses are computed).
**Worked first try:** everything compiled without changes after the big rewrite; 126/126 checks.
**Failed / corrected on the way:** I first "migrated" the Scale-method parameter for old projects
assuming normalised values — but the state XML stores PLAIN values (a choice is its index), so
appending to the list needed no migration and my migration would have broken Imported. Removed;
lesson added. The drop-target test caught nothing; the UI itself (drag with a real mouse) is untested
headless — only the drop wiring and a screenshot were checked.

## 2026-10-13 — session 2 (cont.) — user tested v0.6.0 (build 16) → v0.7.0
**User (verbatim-ish):** "really good work so far". Feedback: draggable modulators should work on EVERYTHING that can be
edited with the mouse. "What I wanted with the 12-EDO / Seed-12 thing: if I change to those I still only see the
scale's notes on the curve window, not the selected ones — the visual should be totally dynamic. Now I notice the
'Scale method' does that, but it also overwrites the selectables in Keys&Pitch which isn't logical. Only the scale
method should remain, remove those selectables from Keys&Pitch." Modulators "exactly like PhasePlant or Serum": LFOs
drawable, fine-editable, selectable grid with Shift+drag snapping; trigger options MIDI / Audio (settable threshold) /
never; audio trigger on input, output or external sidechain. Clicking a listed modulator item (screenshot: "FX 4 squash
makeup") should highlight the setting, open its tab and give a slight orange glow. A "lock partials" like "lock scale".
Window can get too big: scale 25–200 %. "Instantly reactive even if my last click was inside the window? Now I have to click
the upper border or out to FL to play sound from my laptop's keyboard." FX feedback comes later.

**Done (v0.7.0):** see PLAYGROUND.md "v0.7.0 changes". Decisions / mechanisms:
- Any `RangedAudioParameter` (not the two locks) is a link target; `ModAware` mixin gives every control kind drop
  highlight + badge; plots/tables are DragAndDropTargets with callbacks that call `chooseAndLink` when an element has
  several parameters. `effUI()` (atomic per-parameter offsets published by the audio thread, explicitly zeroed when a
  link goes away) lets the message thread (calculator, note/partial edits) see modulated values.
- Key mode forced to Scale in the processor; Rig in tests now uses EDO 12 (+ settle) for "normal keys".
- LFO shape = `pvst::LfoShape` (≤ 64 points, per-segment bend), saved in state ("lfoShapes") and presets (lfoN attrs),
  copied to the audio thread through a try-lock; `Modulator::restart()` + one-shot. Triggers are evaluated per audio
  block (≈ 10 ms resolution). Audio sources: input / sidechain peaks of THIS block, output = previous block.
- New optional buses "Input" and "Sidechain" (disabled by default). JUCE lays input and output buses over the SAME
  channels, so with the main input off the sidechain is channels 0-1 (read before the output overwrites them).
- Lock partials = snapshot of (seed, rolloff, count) only; `CalculatorSettings::partialSeed()/…` and
  `EngineParams::partialSeed/partialRolloff` use it, everything else (period, Seed-EDO) keeps using the live seed.
- Window scale = `AudioProcessorEditor::setScaleFactor` + remembered percent in a text file. UNTESTED inside FL.
- Focus: Windows-only `SetFocus(GetAncestor(hwnd, GA_ROOT))` 120 ms after every mouse-up (skipped for text editors,
  modal windows, popup menus named "menu"). UNTESTED in FL — if keys still don't reach FL, next idea is to forward
  WM_KEYDOWN/UP to the root window or to map the typing keyboard to notes inside the editor.
**Worked first try:** the whole rewrite compiled; 5 old tests needed updating for the key-mode removal (Rig default).
**Failed on the way:** my sidechain test put the signal on channels 2-3 — JUCE shares channels between input and output
buses (see above); a first version of the link-chip click ran `onLocate` after a right-click removal (guard `ignoreUp`).


## 2026-10-17 — session 3 — drum plugin research (no code)
**Start:** branch `claude/vst-feedback-features-8keomg` held Seed v0.6.0 + v0.7.0, which were never pushed to
`main`. Fast-forwarded this session's branch to it; `main` gets it with this task's push.
**User (verbatim-ish):** new plugin idea while Seed isn't finished: drum sounds, "realistic and tribal-like ones
mainly, but an experimental project". Core = **feedback synthesis** ("the closest process to achieving realistic
drums that I know of"); the whole loop must run inside the one VST ("FL has some bad mojo against this"). Insert
"really fine delays and other types of FX that affect the whole sound or only partials within the feedback loop".
Research feedback synthesis (mainly for drums) and what makes drums drums (what resonates, pitch behaviour,
partials, harmonics?). Must be compatible with Seed and future plugins: scale and partial properties behave the
same and tuning is exchangeable ("coherent ecosystem"). Give multiple approaches to choose from. New visual design
to try: desaturated brown-desert yellow background, sharp blacks and whites for the important parts; every
changeable parameter also changeable in a graphical window (dynamic EQ, sound length, waveform in the background…).
After the concept, show a mockup first. "Don't build anything yet."
**Done:** web research → `docs/DRUM_RESEARCH.md`. Key findings: membranes are inharmonic (Bessel ratios
1, 1.59, 2.14, 2.30…); harmonic drums exist only by design (timpani via kettle and air, tabla via loaded head);
pitch drops with energy (tension modulation, ≈ proportional to energy → cheap model); two heads give mode pairs
and beating; Helmholtz bass in goblet drums; snare wires = nonlinear contact. A single feedback loop is harmonic
(string-like), so drum feedback needs dispersion, FDN coupling, per-partial loops, or nonlinearity. FFT inside
the loop rejected (latency per pass too long for drum pitches). Proposed architectures A (FDN membrane), B (partial
loops), C (loop rack), D (hybrid, recommended); exciters E1–E5; key modes K1–K3; mode sources M1–M3;
tuning exchange T1 .scl (exists), T2 copy/paste tuning, T3 live link, T4 MTS-ESP.
**Failed / limits:** WebFetch couldn't resolve several hosts (wikipedia, polarity.me, cornell), so some details
(e.g. the exact Avanzini equations) come from search summaries + prior knowledge, not full papers.
**Next:** user decisions → mockup in the desert palette.

## 2026-10-17 — session 3 — Sane decisions + mockup v1
**User decisions:** 1 D hybrid · 2 per choice 1 · 3 kit AND tuned ("both super useful") · 4 morph knob · 5 copy/paste
AND live link, links configurable ("maybe I want 2 synths linked, another not, or 2 together and 2 others together")
· 6 randomisable noise first, later audio as exciter ("me hitting my desk") · 7 the listed drums ok; future: full
drum kits and cinematic drums · 8 name **Sane** ("Insane in the membrane"). Visual direction "seems appealing,
but I can only say 'that's it' when I see it".
**Done:** interactive mockup on a design canvas (https://claude.ai/artifact/MbhbEy59oop9ECwuRGzZau), copy in
`docs/mockups/sane/`. Main window: exciter (noise burst display, dice), strike pad (click the head; mode levels
follow real Bessel J_m(j·r) for the membrane table), loop ring (Σ junction in/out, 7 insert slots on the ring,
core switch membrane/partials/delay, energy dots running round), modes display (level up, decay down, morph
slider moves modes between ◇ physical and ▲ seed positions, scale ticks from the linked tuning), hit timeline
(waveform, amplitude, pitch-drop curve, draggable length), selected-slot editor (dyn EQ over spectrum etc.),
keys strip (tuned = scale degrees on keys, kit = 16 pads). Second screen: 4×4 kit, pad "one key / key range",
link-group table (per instance OFF/A/B/C/D), what a group shares (seed / partials / scale / base key /
fundamental), group overview. Palette: ground #BDAE8B (+3 alternatives as tweaks), ink #121110, paper #F6F3EA;
Archivo condensed + IBM Plex Mono.

## 2026-10-17 — session 3 — user feedback on Sane mockup v1 → v2
**User (verbatim-ish):** "Overall look is great!" Displays: not black ("a little intimidating") → a little darker
desaturated brown than the base yellow. Exciter: re-randomise the noise burst on EVERY MIDI note, amount tunable and
modulated by velocity / keytrack. Strike: "great thing" → velocity sets position (quiet = rim, loud = centre); in
tuned mode keytrack too (higher = rim); amounts tweakable. Loop: the IN/OUT arrows overlap the ring arrows → remove.
Questions: does Strike only matter for Membrane? exact differences membrane/partials/delay? FX must be
interchangeable. "+ Slot" button confusing (no bigger editor). Modes: why morph physical↔seed? Wants morph between
"calculated (same as Seed's calculator) or inserted (tuning file)" and "linked (the common tuning)". Hit: two hit
boxes (title + play button) — play button not needed, unsure about the box; pitch-drop curve must be editable by
moving the curve. Link sharing options were only visible in the kit screen. No Tweaks button found. Kit = a menu that
extends the window on the right, drums listed and scrolled, clicking one edits it in the main window. Link conflicts:
what if two linked synths' parameters are automated at the same time? Design: "above and below each other, the
borders' corners should touch together" (aligned grid). Keyboard showing the tuned scale: loved — should light up on
press and release; **put that in Seed later too**. Wants another mockup before building.
**Done (mockup 2, same artifact URL, Kit artboard removed):** all of the above. Answers given in chat: Strike matters for
all three cores (membrane = where energy enters the FDN, partials = Bessel mode shapes, delay = comb on the hit);
core differences; slots are interchangeable (drag to swap, Type ▾); Modes morph endpoints are now selectable sources
(user's idea; Physical kept as an option because it is what makes drums sound like drums); link conflict options
(leader / last write / automation unlinks — recommended leader). Interpretation to confirm: "corners touch" = one
aligned grid where every border runs through.

## 2026-10-17 — session 3 — Sane v0.1.0 built ("let's hear it")
**User:** "I like the new layout more! I pick 1 [★ leader wins]… some things I'm unsure of I can only feedback once I
hear what they do. Great work so far, let's hear it. ^^"
**Done:** Sane v0.1.0 (`plugins/Sane/`): engine (3 cores as delay-loop banks, 9 insert types inside every loop, per-note
noise, strike vel/key, drawn pitch drop + energy tension, length, governor) + desert UI from mockup 2 + SaneTests.
**Worked first try:** pitch accuracy (LP phase compensation + Lagrange delay): every core within 0.1 cent.
**Failed / fixed on the way (all found by headless tests or WAV analysis, not by ear):**
1. Self-oscillation died: the loop locked onto DC (gain > 1 at 0 Hz); the output DC blocker then removed it → silence.
   → DC guard inside the loop (gain/phase compensated).
2. Governor too aggressive (min gain 0.2) killed self-oscillating loops → gentle, floor 0.6.
3. Default Membrane/Partials too quiet (-36/-45 dBFS) → per-core injection makeup + N^0.25 output normalisation.
4. Sub-bass rumble (8–26 Hz): any high-pass INSIDE a loop creates a "phantom" low mode. A stronger in-loop HP made it
   worse (and boosted harmonics when compensated). → gentle in-loop guard only + per-voice output high-pass outside the loop.
5. Membrane died far too fast: coupling `I - c·Householder` is lossy for 0 < c < 1 (mean direction × (1-2c) per pass).
   → lossless Givens rotations between neighbouring lines.
6. Bar table formula approximated mode 2 as 2.778 (should be 2.756) → exact beta values for the first modes.
Decisions: v0.1 leaves out kit drawer, link groups (rule ★ leader wins recorded), Seed scale keys, Pick/Dyn EQ/Air slots.
- 12:00 check-in: CI run #21 (main, Sane v0.1.0) green on Windows incl. SaneTests + SeedTests; Release `build-21` published.
  Build step took 26 min (was ~9 with Seed alone): two plugins with LTO, and a parallel branch run sharing the runner pool.

## 2026-10-18 — session 3 — user tested Sane v0.1.0 (build 21) → v0.2 plan
**User (verbatim-ish):** unsure how the feedback loop works; can't find basic settings of the main delay ("a fine tuneable
delay, both Hz and BPM"); unsure where each setting changes the sound → short description on hover. Noise is always random:
wants to choose constant vs random noise, an envelope for it and a 3-band filter on the noise before the loop. An INIT stage
(nothing randomised / velocity / keytrack) and middle click = back to base value. Filter may stay, but wants the dynamic
5-band EQ from the mockup. FX settings should connect to keytrack / velocity / random — "maybe an LFO modulator mechanism
like Seed? Don't build yet, just give opinions." Visually hard to read → maybe a temporary "skin maker" (own colours and
contrasts). Can't remove FX from the chain. Freq shift "works great on 100 % and 0 % but in between the sound has a very thin
tail". Base noise seems always audible unaffected → wants control. FX "feel flat… don't make the changes I'd expect".
"Overall, good direction, but needs some serious rework" — make every setting based on best knowledge of drums, feedback
synthesis, intuitive / practical / clean synth design.
**Diagnosis (verified in code):** no loop-time control (loop = 1/pitch only); output tapped the raw delay line (dry burst
audible); dry/wet mix INSIDE a loop interferes on every pass (thin tail); saturate/fold normalised to unity small-signal gain
with a low loop level (flat); picker had no Off. Plan + modulation opinion: `docs/SANE_V02_PLAN.md`.

## 2026-10-18 — session 3 — Sane v0.2.0 (rework step 1)
**User:** modulation = Seed-style; agrees: engine fixes now, mockup 3 for exciter / EQ / modulation; "modulations should go on the
bottom row above the keyboard". "Enjoy the task! ^^"
**Done:** see STATUS (loop time, direct, in/after-loop slots, remove, spread, calibration, help, init, middle-click, text).
**Found on the way (tests / probes, not by ear):**
1. Long BPM loops died between repeats: the "voice is quiet" check fired during the silence → wait > 1.5 loop lengths.
2. Calibration probe: loop-internal level was 0.05 (Partials) .. 0.6 (Membrane) → saturators did nothing. Now ~1.0 per core.
3. Partials: injecting the raw burst x 434 before the slots crushed every saturator → each line's share of the hit is
   band-passed first.
4. Switching a slot's type kept the old knob values (filter resonance became saturator asymmetry → pumping DC) → per-type defaults.
5. After-loop saturator then ran through the per-voice high-pass → spiky → after-loop slots are now last in the voice chain.
6. Strike position changed LOUDNESS by 6–7 dB (pluck comb mapped string-style; weights not energy-normalised) and cancelled
   velocity → RMS-normalised weights, burst energy independent of its length, drum-logic comb (Delay core only),
   default velocity → position -35 %. Partials keeps ~5 dB "rim is bigger" (constant-Q resonators) — accepted as character.
7. Soft-hit test measured the soft hit on top of the loud hit's tail, and used peak (misleading with many modes) → fresh
   instance + energy over 300 ms.
8. CPU: per-sample sin/cos in freq shift / ring mod / chorus → phasor + polynomial sine (small gain). Extreme patch ~83 %.
- Mockup 3 published (same canvas, right board): new exciter (drawn A/H/D envelope, Lock/Random, 3-band tone), Dyn EQ as a slot +
  output EQ tab, modulation row above the keyboard (VEL, KEY, RANDOM, ENV 1-2, LFO 1-4, MOD WHEEL, PRESSURE; editor; link list),
  knobs show white modulation rings. Row heights: 392 / 246 / 122 + keys 46 (fits 880 px).
- CI run #24 (main, Sane v0.2.0) green on Windows; Release `build-24` published (build step ~22 min).

## 2026-11-13 — VST Factory — repositories merged, per-plugin downloads
**User:** renamed the cloud project to "VST Factory"; wants every plugin in one repository, but must not have to download all
plugins when one changes.
**Done:** `Harmelsson/Partial-VSTs` (main at `ceb3155`) merged into `Harmelsson/samplerrrrr` with full history (old repo left
untouched). SampleRRRRR moved to `plugins/SampleRRRRR/`; tests moved from `tools/` into `plugins/<Name>/tests/`; top-level
CMake finds every `plugins/*/` folder by itself (`-DFACTORY_PLUGINS=` builds a subset). SampleRRRRR now builds with the shared
JUCE 8.0.15 / C++20 (was 8.0.4 / C++17), no code change needed. CI: one Windows job per CHANGED plugin, each published as its
own zip on the rolling `latest-builds` release plus a `<Name>-build-N` release (details: CLAUDE.md "Downloads").
**Verified here (Linux):** all three plugins compile, all tests pass; the change detection was tried with fake tags.
**Not verifiable here:** the publish step (needs a run on `main`). Build numbers restart in this repo.

## 2026-11-13 — Strand v0.1.0 (new plugin: overtone sampler)
**User request (voice note, summarised):** a sampler for recorded audio (singing / speech) that shows where the
overtones are, spectrogram-style, with full control over them. First proof: a button that detects the partials and
puts each one on 12-EDO. Later: other scales, link to the Seed / Sane calculator (told to wait), drawing overtones,
a draw-it-yourself microtonal auto-tune. Free to add sampler ideas (stretching etc.); "weird" welcome.
**Built:** sinusoidal model (FFT peaks -> tracked partials -> oscillator bank) + residual noise layer; N-EDO snap in
two modes; per-partial hand edits; pitch-independent speed (freeze, reverse), loop; Spread; Width; demo voice.
**Worked first time:** the whole chain compiled and 64 of 67 checks passed on the first run.
**Failed / fixed:** (1) three test sines gave six partials: Hann side lobes (-31 dB) were tracked as partials ->
Blackman window (-58 dB) + the existing -48 dB per-frame floor. (2) window length was fixed in samples, so a 22 kHz
file got a 93 ms window (smeared speech) -> window now ~46 ms at any sample rate.
**Numbers:** resynthesis vs source, 1/3-octave bands: within 0.8 dB (demo voice), 2.6 dB rms (espeak speech).
Analysis of 7.4 s speech: 0.18 s. CPU: 8 voices, ~290 oscillators: ~6 % of one core (Linux).
**Not verified:** by ear (no audio in the container), in FL Studio.

## 2026-12-08 — Strand v0.2.0 (draw the melody, draw partials, more scales)
**User feedback (2026-12-08, first by-ear verdict on Strand):** "holy fuck it may be my favourite sound design tool as of
yet... how easily i can get completely new sounds". Wants this direction ("make up sounds on the fly, a workflow
booster"). UI: "shitty", flagged but not to fix yet. Asked whether Strand is finished per his wishes, and for a manual
for a later voice tutorial.
**Audit against the 2026-11-13 wishes:** done in v0.1.0 = spectrogram view of overtones, full control, auto 12-EDO snap,
other scales (EDO only), sampler extras. Not done = draw overtones, drawn micro auto-tune, calculator link (user had said
wait), non-EDO scales.
**Built:** melody detection (harmonic sieve over the partials, highest candidate within 85 % of the best score to avoid
octave-down errors, median-5, runs < 25 ms dropped, gaps held); MELODY PEN (absolute target line, every recorded partial
shifted by line - f0); Drawn melody %; Melody % (around the median f0); What snaps = The melody; grids generalised
(`gridPos` continuous step number → same hysteresis on every grid): EDO, Scala (.scl, also Seed's export), harmonics of
the voice (root = moved melody per update), harmonics of the key; keyboard = 1 scale note per key for Scala, semitones
for harmonic grids; PARTIAL PEN (64 fixed atomic slots per model, slot = kMaxTracks + d so edits / engine / view treat
them like detected partials, heard live while drawing); sustain pedal; MANUAL.md.
**Bugs found + fixed:** (1) getStateInformation during a pending analysis saved the OLD model's file/edits (FL asks for
state right after restoring a project) → saves the requested file/edits now. (2) Edits of drawn partials were not saved.
(3) A breath at the demo's start was taken as a 13-frame "melody" at 826 Hz (one partial alone = perfectly harmonic) →
min run length. (4) Melody % first pivoted on the lowest partial: on a sound with a missing fundamental that shifted it
an octave at 0 % → pivot = median f0.
**Numbers:** 121 checks pass (was 74). Demo voice f0 within 35 c on > 95 % of frames. espeak speech: 137/137 compared frames
within 50 c of an independent autocorrelation tracker. CPU unchanged (8 voices ~4 %).
**Not verified:** by ear, in FL, Scala files from the wild (parser shared with Seed).
## 2026-12-08 — Beef v0.1.0 (new plugin: sample beefer)
**User (summarised):** Strand "may be my favourite sound design tool yet" — wants more workflow / sound-design boosters.
Flags the UIs as bad (fix later). New idea: "just a sample beefer, nothing else" — a few knobs, makes any sample
"BEEEEEF": analog, bassy, heavy, strong. A vocal should become "an extreme vocal beefer, sorta like heavy bassy vocoding",
drums "heavy af", bass "melt my brain if I tweak it right". Mainly for samples. Wants a manual for a later voice tutorial.
**Built:** `plugins/Beef/` — octave divider (analog-pedal style flip-flops on zero crossings of the low band) -> SUB;
16-band channel vocoder with whitened carrier made of the divider squares -> GROWL; TONE (shelf / bell / LP + formant shift);
MELT (level-normalised sine folder, then a comb with delay = 2x the detected period, tanh-bounded feedback);
glue compressor with make-up + asymmetric tanh drive with a level-compensation table -> BEEF; MIX; OUTPUT; safety stage;
4x / 2x oversampling (JUCE polyphase IIR, latency reported). Manual: `plugins/Beef/README.md`.
**Worked first time:** compiled and 391 / 393 checks passed on the first run.
**Failed / fixed:**
1. GROWL sounded too much like the dry voice (correlation 0.75 with the input): the carrier was 40 % fuzz of the input,
   which vocoded back into the same voice. -> 15 % fuzz, 85 % sub-octave stair.
2. Hot drum loop (peaks -0.3 dBFS) came out 5 dB QUIETER at the defaults: 11 dB of compression with no make-up, and the
   drive compensation was calibrated so a -12 dB RMS sine stays the same, so squashed drums sank below it. Not the limiter
   (checked with a probe on the bare engine). -> make-up = 60 % of a full-scale peak's squash + up to +4 dB at BEEF 100.
   Now drums / voice / bass change by -1 .. +4 dB across all settings (quiet inputs get lifted more).
3. Click test for OUTPUT -24 -> +12 dB "failed" because the jump drove the safety limiter; the knob itself is smooth
   (tested -24 -> 0 dB instead).
**Numbers:** CPU (Linux, stereo 48 kHz, 4x oversampling): everything at 100 % ~8 %, defaults ~4 % of one core.
**Not verified:** by ear, in FL Studio.
## 2026-12-09 — VST Factory — Seed v0.8.0, SampleRRRRR v0.2.0, manuals (thread "Advance the other plugins")
**User (verbatim-ish, 2026-12-08):** Strand "may be my favourite sound design tool as of yet"; wants that direction (sounds on
the fly, workflow booster). UI is "shitty" but doesn't need fixing yet (flagged). Asked whether logs are kept, because later
he wants a voice call where the agent explains every setting ("tutorial"). New plugin idea "Beef" (sample beefer). "Anything to
move forward with the other VSTs without need for my telling? If so, proceed, use multiple threads." Model: Opus, high effort.
**Split:** Strand, Beef and Sane v0.3 each got their own thread; this one did Seed, SampleRRRRR, build check, manuals.
**Done:**
- Seed v0.8.0: `KeyStrip.h` (bottom keyboard strip from the 2026-10-17 backlog: scale note per key with the Scale table's
  numbering, cents, period bars, Base key marker, lights from `uiKeyBits` / `uiKeyHits`, click to play via `uiKeys`
  MidiKeyboardState merged into the MIDI at block start). Engine reports held keys (`heldKeyBits`); note-ons go through
  `keyOn` to count hits. `addModLinkFromDrop`: a chip dropped while its modulator's depth is 0 % sets depth 10 % (default
  depth 0 made the first link silent). Tooltips: removed "Not used in 12-EDO key mode" (key modes gone since v0.7).
- SampleRRRRR v0.2.0: build label, NaN/Inf scrub (output + recording), JUCE 8 WAV writer API, `SampleRRRRRTests` in CI.
- Manuals: `plugins/Seed/MANUAL.md`, `plugins/SampleRRRRR/MANUAL.md`; CLAUDE.md rule "every plugin has a MANUAL.md".
**Decision:** SampleRRRRR gets the NaN/Inf scrub only, not the full SafetyStage: it is a recorder on the master, and a
limiter at -2 dBFS / DC blocker there would change the user's mix. Flagged to the user.
**Verified (Linux):** all four test suites pass (Seed 176 checks incl. 13 new; SampleRRRRR 12 new). Strip vs engine agree on
11 keys of a seed-2.5 dissonance scale with a note off, a moved note and a custom note (0.0000 c). Snapshots checked.
**Failed / fixed on the way:** fresh container had no X11/ALSA headers (JUCE configure failed) -> apt line from LESSONS.
First strip layout (46 px) was unreadable: labels collided with black keys and octave names -> 66 px strip, black keys 52 %,
labels below them, octave names in the C key's free corner. In the editor snapshot the lit curve note and the strip seemed to
disagree: the snapshot has an LFO on the seed and the calculator keeps running after audio stops; the direct engine test agrees.
**Not verified:** FL Studio itself (window height +84 px with window scale; clicking the strip while FL's keyboard is in use).
## 2026-12-09 — Sane v0.3.0 (exciter, Dyn EQ + output EQ, modulation row, CPU, manual)
**Request (via coordinator, user 2026-12-08):** "anything to move forward with the other VSTs without need for my telling…
please proceed". Scope taken from mockup 3 + the user's v0.1 wishes (constant vs random noise, envelope + 3-band filter on the
noise before the loop, 5-band dynamic EQ, Seed-like modulation in a row above the keyboard, CPU). The user never gave an
explicit verdict on mockup 3; it was built as drawn. Also asked: is everything logged for a later voice tutorial (yes: this
log + new `plugins/Sane/MANUAL.md`, every control explained). User called the UI "shitty" but said it needn't be fixed yet.
**Built:** exciter attack / hold / decay (energy-normalised), Random / Lock noise + seed + dice, 3-band tone before the loop;
Dyn EQ slot type (shared `pvst::eq`; in loop gain = dB per 50 ms so it sets ring time per band; dynamic part from the voice's
level); output EQ (5 bands, each band's dynamics from its own band-pass detector); per-voice modulation engine: 11 sources,
up to 64 links saved in the state (`modLinks`), applied in normalised space at control rate, live on ringing notes; UI:
exciter picture with A/H/D handles, tone curve, EQ editor (drag nodes, wheel = Q), output EQ tab, modulation row (chips with
meters, env / LFO editor, link list), white rings + live dots on knobs. Old states: legacy stVel / stKey / exKeyColor /
exVelRandom / exVelLength turned into equivalent links (test: v0.2 hit lands at 0.394 vs 0.393).
**CPU (Linux, 12 voices, % of one core):** v0.2 23.6 default / 69.3 extreme; after features 24.6 / 75.0; after optimisation
19.6 / 56.8 (per-type slot passes over live lines only, control-rate caches, smaller note-on buffer wipes).
**Tests:** 71 checks pass (22 new in testV03). VST3 target compiles on Linux. Not verifiable here: sound by ear, FL Studio.
**Failed / fixed:** -Wfloat-equal on cache keys (→ `dsp::sameValue`); UI overlaps found on headless snapshots (ring tiles,
exciter labels, truncated "MID FREQ") fixed before handover.

## 2026-12-10 — Merged the open plugin PRs into main
User: "do the merges yourself, why would I need to do them?" Merged PR #3 (Beef v0.1.0), #5 (Seed v0.8.0 + SampleRRRRR
v0.2.0 + manuals) and #6 (Sane v0.3.0). CI had passed on every PR. All three conflicted with main only in the shared docs
(STATUS, LOG, LESSONS, IDEAS, CLAUDE.md): LOG / LESSONS kept both sides, STATUS rebuilt with one section per plugin
(stale Strand v0.1.0 section dropped), CLAUDE.md took the MANUAL.md rule and added Beef to the `Prtl` list. No code files
overlapped (no PR touched `shared/` or the top-level build), so each plugin builds as on its PR.

## 2026-12-15 — Ivory v0.1.0: lifelike microtonal piano (new plugin, thread "Build lifelike microtonal piano synth")
**User (verbatim-ish):** "a piano synth, but as lifelike as possible, so each sound it produces should be a little different,
just like in a real one. All the typical piano synth knobs: compression, hardness, reverb, etc... do your best to get the most out
of it based on research. It should also be microtonally tuneable, like Seed: tuning files, and manually attach different
frequencies to different keys on MIDI."
**Research used:** Fletcher inharmonicity; Weinreich coupled strings (two-stage decay, beating); Bank et al. 2003 overview (hammer
p / K per register, loss filter c1 + c3 f^2, soundboard options); Wogram decay times; piano feature lists (half-pedal, damperless
treble, key-off / damper noises, sympathetic resonance). Notes in `plugins/Ivory/README.md`.
**Built:** modal engine (complex rotators, 8-lane groups, dead groups skipped), up to 64 partials x (prompt + 1-2 detuned
aftersound) + phantoms; re-strike adds to the ringing string; per-strike LIFE randoms (velocity, contact time, strike point,
partial levels, coupling, timing <= 3 ms); per-key AGE (detune, voicing, level, decay) from PIANO #; soundboard (radiation
high-pass, per-instrument uneven response, 10 body resonances for knock/noises, tiny FDN); 128 comb "strings" for sympathetic
resonance tuned from the live tuning table; tilt EQ, compressor, 8-line FDN room. Tuning: Equal / .scl (+.kbm incl. 'x') / .tun
([Tuning] + [Exact Tuning]) / per-key overrides (state property `keyHz`), handed to the audio thread by try-lock copy.
Editor: 4 knob groups, tuning panel, key editor (keyboard over 128 keys, cents curve vs 12-TET, Hz box: Hz / +c / ratio / auto,
nudge buttons, follow MIDI). Manual `plugins/Ivory/MANUAL.md`.
**Failed / fixed on the way:** (1) two note-ons in the same sample got the same voice (allocation ignored voices whose strike was
still pending from the timing jitter) -> pending counts as taken. (2) A re-strike right after a release started damped: the
damper smoothing took 12 ms to lift -> the key lifts its damper instantly on note-on (as in a real action). (3) Half pedal damped
almost like no pedal (linear) -> damping ~ (1-lift)^2.5. (4) Levels were low (mf piece -35 dB RMS) -> +2 dB and DYNAMICS range
12..42 dB (was 14..50); ff 5-note chord at -2 dBFS.
**Verified (Linux):** 44 checks pass, VST3 target compiles, editor snapshot checked. **Not verified:** by ear, FL Studio.
## 2026-12-15 — Vortex v0.1.0 (NEW: circular frequency field) (thread "Build circular frequency field plugin")
**User (verbatim-ish, voice + a Paint sketch):** a circle like a clock, frequency range on the edge (sketch: 0 Hz at 9 o'clock,
20 kHz at 3 o'clock, ticks at 12 and 6), lines inside moving like a dynamic EQ, "their loudness would go towards the middle
point". Idea 1: move the middle point visually -> changes volume and adds distortion to certain frequencies ("where is the
point where nothing exists"). Idea 2: whirlpool / frequency puller / black hole placed anywhere inside, pulls frequencies
around it into itself (hole at 100 Hz cranked up: 50 Hz and 200 Hz slowly become 100 Hz), automatable. "Go free", "no crazy
UI, simplest thing, see if it even works"; keep what he likes, kill the rest. Follow-up: black hole at max should put sounds
into "an inaudible void"; whirlpool = jumble the frequencies from the middle in a circular motion like a tornado.
**Interpretation (flagged to the user):** sketch has 0 Hz left and 20 kHz right with both halves -> top half = left channel,
bottom half = right channel (mirrored). Lets the whirlpool carry sound between channels.
**Built:** `plugins/Vortex/` (effect, `Prtl` / `Vrtx`). Phase vocoder (2048 / hop 512, Hann, latency reported). Rays = bins;
ray length = smoothed level. Center: gain d^1.5 (max +6 dB), CRUSH (spectral clip + dB stairs + 2nd/3rd harmonics), DISSOLVE
(phase scramble). 3 black holes: pull = rays passing through the reach (point-to-segment distance), log-frequency pull to the
hole's angle, swallow mass^3, SPIN wobble. Whirlpool: per-bin angle offset, speed x closeness of the ray tip to the center,
spring-back = 1 - WHIRL; crossing 9/3 o'clock changes channel. Per-source-bin phase offset accumulator = identity is exact.
**Verified (Linux):** 22 checks: engine neutral = exact delayed copy (err 0), hole pulls 200 Hz down, mass 100 swallows
(< -30 dB), far hole leaves tone alone, spin wobbles, center gain / crush harmonics / dissolve, whirl moves L-only tone into R and
springs back, random param jumps + extremes: no NaN, below ceiling, silence stays silent, mono, state. CPU 2.4 % (defaults) /
5.9 % (everything on) of one core. Demo renders: project files `vortex/demos/`. VST3 compiles.
**Failed / fixed:** (1) first pull used the ray TIP: a loud 200 Hz tone's tip sits near the center, so a hole near the rim at
100 Hz missed it -> pull by distance to the whole ray (rim..tip). (2) Swallow at 100 % was only -3 dB / -16 dB -> scaled by
closeness (1.6 x weight) so the inner ~60 % of the reach goes silent. (3) Plugin-level "exact copy" test failed by 0.048: the
safety DC blocker ate a chirp starting at 0 Hz (engine alone was exact). (4) Demo song clipped (peak 1.0) -> halved.
**Not verified:** by ear; in FL. Pulling / whirling loses some level (phase incoherence when bins collapse); OUTPUT compensates.

## 2026-12-15 — Ivory v0.2.0 (after user feedback on v0.1)
User (by ear, v0.1): "Ivory is okay, but not yet impressive. The sound is really simple, can't create anything lush or
characteristic. The release hitback is loud as hell and can't find any settings to change it. ... spend some more time on
research and on implementation ... i'd like multiple types of pianos inside, the piano # knob seems to do kind of nothing?
Width also does nothing. Resonance also does nothing. Tuning isn't really user-friendly, i don't get the need for the cent
period thing? ... i also will want some different calculations to find new tunings that may sound good. Make it marvelous
like an Italian's carbonara."
- Causes found: v0.1 release burst went through the body resonators at near note level (measured) -> new RELEASE knob,
  calibrated -44 dB default. WIDTH only panned partials slightly (corr 0.98) -> M/S side gain + key panning + stereo body.
  RESONANCE was ~-30 dB -> 0.25*res^1.3 gain (+4 dB default). PIANO # only changed AGE-scaled detail -> per-partial per-key
  irregularity independent of AGE + per-seed soundboard IR.
- New: `Models.h` (10 types; string / free-bar / clamped-bar / tine laws, prepared-key objects), `Board.h` (stereo IR
  generator + zero-latency partitioned convolver, crossfade on change), `Presets.h` (18), WARMTH, tuning systems incl.
  Sethares timbre-matched scale (`computeTimbreScale`), MOS, harmonic/subharmonic, world + historical, ROOT KEY anchoring,
  white-keys layout; editor: PIANO TYPE + preset bar, grouped SYSTEM menu showing only the needed fields + the resulting
  scale in cents.
- Calibration dead ends: first board made everything +9 dB (voice level 0.163 -> 0.065); release / knock first far too
  quiet (-66 / -51 dB) then scaled; resonance first +14.7 dB (too loud) -> 0.25 factor. Prepared-vs-grand difference test
  threshold relaxed (C4 is an untouched key for PIANO #1).
- 144 headless checks pass, CPU 22 % (40 notes, Linux). Demos `ivory/demos-v0.2/`.
## 2026-12-15 — Vortex v0.2.0 (user feedback on v0.1)
**User (verbatim-ish):** "HOLY SHIT, Vortex is amazing, I love it!!!" Sideways: "a black hole just makes things quiet and that's
it, it doesn't really pull them towards the black hole's center; the individual frequencies that appear as lines should bend into
the black hole". Wants presets (save), and "a center horizontal line in the circle so I could snap to it so I affect both right
and left equally when I don't need panning". "Vortex also changes the sound without any of the settings turned up, I noticed it
first on a kick, there it really is apparent."
**Causes found:** (1) Zero-settings colouring = the shared safety limiter at -2 dBFS squashing loud kicks (engine alone was
bit-exact), plus per-bin phase offsets left over after DISSOLVE / WHIRL / holes were used once (constant random phase per bin =
smeared transients until the plugin reloads). (2) Holes: the pull only reached rays passing near the hole (mostly its own
neighbourhood, small shifts), while the swallow (mass^3) already removed level at medium mass -> heard as "quieter".
**Changes:** hole pitch = x only (rim frequency straight above / below), height = channel weight (center line = both; left only
from y > 0.45); pull by log-frequency distance with an "event horizon" (strength 2.2 m^0.8 x Gaussian, width 0.02 + 0.22 m):
inside it bins land exactly on the pitch; swallow only above 70 % mass ((m-0.7)/0.3)^2. Editor draws INPUT rays bent into
holes by the same `Engine::holePull`, turned by the whirl. Center line (dashed) + snap within 8 px (Alt = free). Presets: 10
built in, user .xml files (Documents/Partial/Vortex Presets), SAVE / FOLDER, name kept in the state. Safety: stage runs on a copy
scaled so the input's own peak (held latency + 0.4 s, +0.5 dB) sits at its threshold -> nothing passes louder than the input
(or -2 dBFS), hard ceiling -0.1 dBFS after. Phase offsets of unmoved bins relax to 0 (x0.8 per hop); whirl spring-back gets a
fast extra near WHIRL 0. Hole defaults moved onto the center line (100 Hz / 1 kHz / 5 kHz). v0.1 projects: hole x/y now mean
something else (pitch by x), so old hole positions sound different.
**Verified:** 31 checks (new: 200 Hz -> ~100 Hz in both channels at mass 60, level kept, mass 30 partial bend, left-only hole
leaves right alone, kick at -0.2 dBFS = input through the 4 Hz DC blocker within 1e-3, exact again after using everything and
returning to 0, boosted output still limited, all presets load, preset file round trip). CPU unchanged (2.6 / 5.9 %).
**Failed on the way:** whirl spring-back at WHIRL 0 took ~3 s (test caught it) -> faster spring near 0. Kick test first "failed"
by 0.053: that is the safety DC blocker removing the kick's DC offset, not limiting (reference now includes it).

## 2026-12-15 — Vortex v0.3.0 (review of v0.2 with fresh eyes) (thread "Review and polish Vortex v0.2")
**Ask (user):** "when they finish, Opus High should have a look at it, if he finds things to improve he should do it, if not I
trust his opinion". Checked against the user's v0.1 feedback (holes must really pull / bend, presets, center snap, transparent
at zero): all present and working in v0.2 (31 checks green).
**Found:** a new measurement (max-min of 20 ms RMS on a steady 200 Hz sine) showed every pulled tone **wobbling 15-30 dB in level
and ~3 dB quieter** (mass 15..60), SPIN 21 dB. Cause: the pull was computed from each bin's centre frequency; the ~3 bins of
one sine got different pulls = 3 tones a few Hz apart beating. Likely part of what the user heard as "it just gets quiet".
**Fixed:** bins are mapped by their true (phase-derived) frequency, and every bin follows its spectral peak (identity phase
locking, Laroche & Dolson: same shift, channel and phase rotation per peak region; DISSOLVE stays unlocked on purpose).
Result: wobble 0.08-0.3 dB, level -0.02..-0.16 dB, SPIN 4.4 dB, 55 Hz saw collapsing into 100 Hz -0.46 dB (was -3.5).
Pulled pitch error at 100 Hz: 104 Hz (was 106.9; 23 Hz bins at 48 kHz). **Tried and dropped:** splitting a fractional shift
over two bins (power-sum smear: level -0.7..-1.9 dB, no pitch gain).
**Added FALL** (param `fall`, 0-4 s, added last in the layout, default 0 = v0.2 sound): per-bin "fallen" state; new energy in a
bin (above its 0.25 s held level) enters un-fallen (energy-weighted), then falls with constant acceleration (in after FALL s).
Swallow also scales with it (mass 100: note heard, then vanishes). Rays in the editor bend in as they fall (displayFall).
From the user's first description: "200 Hz would become *slowly* 100 Hz". Presets "Gravity drop (hits dive to 55 Hz)" and
"Event horizon (notes fall in and vanish)". Window 960 -> 1080 px wide (FALL in a 4th column next to MASS 3).
**Verified (Linux):** 42 checks (new: pulled sine steady at mass 15/30/60, spin level, saw collapse level, FALL bursts start at
~294 Hz and land at 200 Hz, FALL 0 = instant, mass 100 + FALL heard then -102 dBFS, FALL switched off mid-note). CPU 3.0 % /
6.3 % of one core (was 2.6 / 5.9). Editor snapshot checked. Demos: project files `vortex/demos-v0.3/`. **Not verified:** by ear, FL.

## 2026-12-15 — Ivory v0.3.0 (fresh-eyes review of v0.2, thread "Review and polish Ivory v0.2")
User asked (via the project chat) for Opus High to review Ivory v0.2 against the v0.1 feedback ("not yet impressive ... can't
create anything lush or characteristic", piano types, release hitback, PIANO # / width / resonance, tuning UX, "find new
tunings") and improve what it finds.
- **Review:** built + ran v0.2 (144 checks pass), rendered single notes and spectrograms. Release noise measured ~-40 dB
  under the attack (fixed in v0.2), WIDTH / RESONANCE / PIANO # audible (tests). Real gap: everything after the strings was
  static: no tape, no chorus, no tremolo (the "Lo-Fi Tape" preset had no tape; the tine EP had no tremolo), the room reverb
  topped out ~4 s with only 2 of 8 lines modulated. Also: PIANO # help text still said "only audible with AGE / BODY".
- **New (v0.3.0):** MOTION section (TAPE wow + drift + flutter + head loss, ~±25 c at 100; CHORUS 2+2-voice stereo BBD-style;
  TREMOLO stereo auto-pan in eighth notes of the host tempo, 4.5 Hz fallback). Order: comp -> tremolo -> chorus -> room ->
  tape -> volume. Room: all 8 FDN lines modulated, mod depth grows with ROOM, T60 gets +4*room^4 s (default 45 ~unchanged,
  100 = ~8 s hall). Tuning EXPORT button (.scl of the current system or loaded .scl, .tun with every key incl. hand-set).
  6 presets (Cassette Felt, Suitcase Tines, Chorus Tines, Ensemble Upright, Endless Hall Grand, Seasick Toy); Lo-Fi Tape
  Upright gets TAPE 40. New params `tape`, `chorus`, `tremolo` default 0: old projects sound the same (except ROOM > ~70,
  now longer).
- **Verified:** 175 checks (new: motion at 0 after use = bit-identical output; tape pitch swing 0 / 30 / 100 % = 0.03 / 3.5 /
  51 c p-p; knob jumps 0->100->0 on ringing notes without clicks; tremolo pans -1..+1 at 4.47 Hz; chorus L/R corr 1.0 -> 0.33;
  room 100 tail at 3.5 s -32 dB vs -115 dB at 45; export round trip .tun and .scl exact). Preset RMS levels all -27..-34 dBFS.
  CPU 21 % (40 notes, unchanged). Demos: project files `ivory/demos-v0.3/`.
- **Failed on the way:** first tremolo test used L/R envelope correlation (-0.03, "failed"): the note's decay dominated; the
  pan-position measure shows the full swing. First tape drift draft would have jumped pitch (one-pole on a stepped target):
  replaced by a two-stage smoothed drift before testing.

## 2026-12-16 — Vortex v0.4.0: white holes, wormholes, orbit, nova (thread "Add push-away hole and new ideas to Vortex")
**User (verbatim-ish):** "Vortex is just... madness, i love it 😃 I think we can put in some more stuff, like something that
pushes away frequencies from itself and i'm also open for your creativity to bring in some changes that could sound cool and
fit to this style."
**Built:** (all new params added LAST in the layout; all 0 = v0.3 sound, checked bit-exact)
- **White holes** (3, `w1x/w1y/w1force`..): push frequencies away from their pitch. Each bin is mapped twice (up branch u + P,
  down branch u - P, P = force-scaled Gaussian push, strength <= 1 keeps both maps monotone) and its energy split between them
  by a soft side-of-hole share (tanh): above -> up, below -> down, on top -> 50/50 = a tone splits in two. Each branch has its
  own phase-offset accumulator and is phase-locked to the peak (as in v0.3), so both halves stay clean tones.
- **Wormhole** (`worm`, `transit`): black hole n's deep core (worm x core x fall) plus whatever it swallows (> 70 % mass)
  leaves through white hole n, transposed by the black->white pitch ratio, on the exit's channel. Energy split, not copied.
  Transit = ring of FFT frames (up to 1.5 s): a transposed spectral echo.
- **Orbit** (`orbit`): every hole circles around its own spot (radius 0.3 x orbit, 0.05..0.65 turns/s, per-hole rate/direction);
  engine publishes the real positions, the editor draws and hit-tests them there.
- **Nova** (`nova`): hit detector -> blast: each bin gets a random direction, shift = (1 - t/len)^3 x depth (len 0.1..1.5 s,
  depth up to 0.24 u ≈ 2.4 oct), phase-locked per peak = every partial slides back home; then exact again.
- Editor 1180 x 820 (bigger circle, row FORCE 1-3 / WORMHOLE / TRANSIT, ORBIT + NOVA in column 4), white holes drawn bright with
  spikes, rays part around them, tunnels with travelling dots, nova shock ring. 8 presets. Manual updated.
**Verified (Linux):** 64 checks (22 new: push up / down, split two halves -3 dB each with -126 dB left in the middle, level kept,
far / one-channel white hole, force 100 gap on a saw, wormhole 200 -> 800 Hz with level kept, mass 100 + wormhole re-emits,
exit on the other channel, transit echo 0.5 s, orbit moves + returns, nova flings + settles, steady tone untouched, nova fires
on all 24 hits of the loop and nowhere else, exact after everything returns to 0, all-max: no NaN / ceiling). CPU 3.2 % / 8.9 %.
VST3 compiles. Demos `vortex/demos-v0.4/` (dry + 10). **Not verified:** by ear, in FL.
**Failed on the way:** (1) NOVA's hit detector, 3 tries: peak-hold on hop energy missed repeated notes (the hold never decayed
below 1/3 in a 0.1 s gap); spectral flux vs last frame missed kicks (a hit slides into the window over 4 frames, each step
small); flux vs one window ago fired every ~70 ms on the demo loop: bass below ~60 Hz leaks into the DC bin by phase, so the
frame energy wobbles. Fixed: time domain, first-difference (high-passed) energy of the newest 10 ms vs the 43 ms before, x3.
(2) Blast envelope first exponential: took ~9 time constants to reach 0, held tones stayed shifted -> finite (1 - t/len)^3.
(3) A test-edit comment swallowed a loop body (`for (...) // comment` + body on the same line) -> printed 5 MB; caught at once.

## 2026-12-16 — Elegy v0.1.0: NEW concert grand + lush hall (thread "Build a beautiful concert grand piano")
**User (verbatim-ish):** "I like the updates on Ivory's tuning and I honestly like the sound, but i find it lacking in
diversity ... it sounds like those oldschool, like really oldschool pianos that they used in churches or the ones in retro
tracks. It also sounds old, like crackly and all that, which i like with this one tbh ... i'm thinking about a second version
that could create these... Soul twisting beautiful sounds, like a Steinway Classical and it's brothers, something that'd just
instantly make anyone cry once they hear it, and that paired with a nice lush reverb engine would be beautiful. So yeah, keep
this and try to create that one."
**Decision:** Ivory untouched; new plugin `plugins/Elegy/` (`Prtl` / `Elgy`) with a new engine; tuning code copied from Ivory.
**Built:** hammer-string collision simulated per blow (Hunt-Crossley felt, up to 256 modes, one-step delay, K from a target
contact time), up to 128 partials x 1-3 strings, strings coupled through the bridge solved exactly (Weinreich; eigenmodes of
D + c 11^T by Durand-Kerner, gains sum to 1), horizontal polarisation in the bass, phantom partials (square of the bridge
signal + longitudinal band), dampers (none above ~1400 Hz), half pedal, sostenuto, una corda, sympathetic bloom (128 combs on
the current tuning), noises; true-stereo generated soundboard (4 IRs, 3 mic setups, zero-latency convolution) with per-key
voicing; 16-line FDN hall (3-band decay, ER, diffusers, LUSH modulation, octave SHIMMER, live size / pre-delay). 4 grands,
14 presets, Ivory's tuning panel / key editor / export. Manual + README (sources).
**Verified (Linux):** 95 checks (board convolver exact; contact A0 3.4 / C4 1.8 / C7 0.65 ms; C4 pitch -0.03 c; inharmonic
partials match; two-stage decay 9.4 then 2.2 dB/s; phantoms grow with force; live VOICING / SUSTAIN on held notes; dampers;
half pedal; hall T60 1.32 s for 1.5 s and 3.72 s for 4 s; extreme hall stable; shimmer; preset levels; state). CPU 40 notes +
pedal + hall 20 % of one core. Demos `elegy/demos/` (14 presets, dynamics ppp-fff, keyboard, 22-EDO chords).
**Not verified:** by ear, in FL.
**Failed / fixed on the way:** board looked 20 dB dark (Hann window artifact, see LESSONS); bass 9.5 dB weak (calibration
ignored string count); per-key level swings 10-17 dB from board peaks (-> direct part, sqrt(sigma x spacing) amplitudes,
voicing per key at 1/96 octave); live SUSTAIN made held notes louder (eigenvalue slots shuffled -> nearest-match assignment);
first hammer calibration too dark (pp partial 8 at -64 dB) -> target contact 3.0 -> 2.0 ms base; dynamics only 22 dB ->
vmin exponent 0.6 + 1.2 x DYNAMICS.

## 2026-12-17 — Maya v0.1.0: NEW audio-reactive image visualizer (thread "Build audio-reactive image visualizer")
**User (verbatim-ish):** "a visual audio connected plugin ... if I put in an image ... it would get converted instantly into
something liquidy ... really glitchy psychedelic ... the base of the image would stay pretty much coherent ... I would see
the contours of it ... sort of a 3D looking shape, maybe built up with dots or connected lines ... could flow out, come into a
3D space ... dissolve into nothingness, come together again ... multiple images which would transform into each other ...
different tracks ... modulate the settings in a way that I set ... certain frequencies ... really CPU efficient ... fluid ...
psytrance and techno, dark red light ... colorful psychedelic and sometimes whitish ... from dark kicks to something light and
sacred ... layers: a forest in the background, Shiva in the front ... go crazy with glitches." End goal: a full software to
make videos for tracks. "Just start building."
**Built:** `plugins/Maya/` (effect, `Prtl` / `Maya`, VST3 + Standalone), audio passes through bit-identical (NaN scrub only,
like SampleRRRRR). OpenGL 3.2 renderer (all per-dot work in the vertex shader): per image a 131k-dot cloud importance-sampled
on brightness + edges, stored brightness-rank sorted under a bit-reversal permutation (morph pairs dots by rank; DENSITY = a
prefix); scan lines + mesh sampled from the image texture. 3 layers x 4 image slots (IMAGE morph, FLY, empty = scatter),
DEPTH relief, DARK CUT, FLOW/LIQUID, SWIRL, WAVE, EXPLODE, DISSOLVE, GLITCH, MIRROR (instanced kaleidoscope, 2-12 segments),
transform, colour (10 moods, JOURNEY A->B). Post: feedback trails (max-combined; TUNNEL, TWIST, MELT, RAINBOW), bloom,
chroma, flash, vignette, grain, quality scale. Audio: 30 third-octave bands per instance (4th-order), 4 listeners (input
this track / sidechain / send A-D from other Maya instances via a process-wide global; level or hits; auto-levelled),
12 mod slots (+ slow wave, drift), smoothing 50 ms (IMAGE 120 ms), integrated time/flow/spin/orbit. Images saved in the
project (PNG if transparent, else JPEG, max 512 px). 5 generated built-ins (Mandala, Eye, Light being, Nebula, Tunnel).
**Verified (Linux):** 43 checks (bands within 0.3 dB, leakage -91 dB, kick hits 13/14 at 140 BPM, hats stay 0 on a kick
track, rank order + prefix brightness, transparency, state round trip, bit-identical pass-through, sends, smooth
modulation; GL via EGL/llvmpipe: shaders link, picture renders, all-off = black, all-90 % no GL error, DISSOLVE 1 = gone).
Demo video (32 s scripted journey on a synthesised 140 BPM track): project files `maya/maya-v0.1.0-demo.mp4`; screenshot
`maya/maya-v0.1.0.png`. VST3 compiles. **Not verified:** on a real GPU / Windows / in FL (performance, DPI, focus).
**Failed on the way:** (1) first demo frames were white blobs: additive trails (x5 brightness) + strong default kick
explode -> max-combined trails, lower gains, kick routing 30 -> 10 %. (2) JUCE GL window under Xvfb: BadAtom -> EGL
surfaceless. (3) listener: 2nd-order bands leaked (hats = 1.0 on a kick track); band ripple +2 dB at 100 Hz; hits test
counted 7/16 (spacing too tight for the release, and a floor that followed the average) -> 4th-order bands, per-band power
smoothing, hit floor fast-down / slow-up, test at 140 BPM.


## 2026-12-17 — Maya v0.2.0: videos + per-slot ADJUST (same thread)
**User (verbatim-ish), on v0.1:** "Holy fuck bro, this is... amazing ... i didn't expect it to be this cool ... next phase is to
be able to put in videos with the same purpose. Also ... set some things about how the image/video conversion happens, like i
have some that i don't want the background to be seen ... exposure or contrast tricks could make it disappear ... options where
i can tweak the base conversion itself for each image until i like it ... it's magneficient"
- **Media bank** (`Media.h/.cpp`): owns the 3x4 slots (still or video), their `Adjust` settings and a worker thread that
  re-converts a slot when its settings change, and for videos converts the frame the layer is at (only visible layers).
- **Adjust** (`ImageCloud`): exposure, contrast, levels, midtones, saturation, key (dark / light / border-median colour) with
  amount + softness, edge fade, contours (edge weight in the dot importance), invert. Applied to pixels before the cloud is
  built; saved per slot in the project (`<ADJUST>`). Panel under the slot strip with a checkerboard preview.
- **Video**: `VideoDecoderWin.cpp` (Media Foundation source reader, RGB32 via its video processor), `VideoDecoderPosix.cpp`
  (ffmpeg CLI, tests only). Pre-decoded to 384 px, 240 MB budget (frames thinned beyond). Per-frame cloud: 65k dots,
  unsorted, fixed seed, so consecutive frames keep dots in similar places (no shimmer from reshuffling); ~9 ms per frame.
- VID SPEED (append-only target index for modulation, v0.1 projects still load) and VID CLOCK (Free integrates speed,
  Song = FL song seconds x speed). Videos stored by path only (projects would become huge).
- 62/62 checks (new: adjust maths, ffmpeg decode, budget thinning, frame lookup, media bank frame at 1.5 s, missing file).
  Video demo: fractal clip with KEY Dark behind the light being as a line drawing (CONTOURS 200 %).
- Not tested: the Media Foundation path at runtime (CI only compiles it), real GPU, FL.

## 2026-12-17 — Maya v0.3.0: Maya Ear, drag-to-knob modulation, plain start (same thread)
v0.2 (PR #16) merged after a green Windows build. User feedback while testing v0.1 (verbatim-ish):
- "the listener is listening to everything ... this plugin would be on the master track, and I should be able to just select
  each track ... the kick would make like a pumping motion, the bass would make dark and light come to action, the hi-hats
  would maybe put some weird imagery on top"
- "it's a pop-up menu ... I have to click 3 or 4 times ... put all of these audio modulators on a side view that could be
  collapsed ... like Faceplant or Serum, where I can just put different audio input to a knob with one drag ... a scrolling
  view, so if I just scroll with my mouse, I could instantly see what each action changes"
- "please don't have any basically set modulations inside of the initial preset ... just empty"
- "As i deleted Maya from the master FL just crashed"
Done:
- **Maya Ear** (2nd plugin target in `plugins/Maya/CMakeLists.txt`, bundle copied into Maya's artefacts so CI zips both).
  **EarBus**: memory-mapped temp file, 32 slots (owner id CAS, audio stamp, heartbeat, "heard" stamp, seqlock name, 30
  bands). Separate DLLs can't share a global, a mapped file can (also across processes). Ear name = FL track name
  (updateTrackProperties) unless typed / role button. Maya's SEND now also goes through the bus ("Send A-D").
- Listener input is now a **name** in the state (not a param; `A<n>_input` removed, old values migrated on load).
- **Side panel** ModRail: SourceCards (drag handle -> DragAndDropContainer; input menu; spectrum with drag/wheel window;
  LEVEL/HITS; RNG/ATK/REL bars; route chips: drag/wheel amount, click = go to knob, double/right-click = remove).
  Knobs: coloured arcs per route, ring drag/wheel = amount, right-click menu. ModRow combos: mouse wheel steps.
  Mod slots 12 -> 16 (append-only). AUTO-ROUTE by name keywords (kick/bass/hat/snare/vox/lead/pad).
- Plain defaults (trails/bloom/chroma/vignette/grain/depth/cut/flow/colour 0, neutral listeners, no routes, one picture).
  Demos/snapshots use `classicScene()` in the tests to recreate v0.1's scene.
- Crash on removal: not reproducible here (no FL). Hardened: ~MayaEditor detaches the GL context first, then timers,
  rail, pages; look-and-feel declared first = destroyed last. Lifecycle test: 3x editor+processor with an Ear and a
  video decoding, plus an AddressSanitizer build of the tests.
- 89/89 checks (new: bus, Ear naming / pass-through / heard, sends via bus, add/remove routes, AUTO-ROUTE, fresh start,
  lifecycle).
- Windows CI crashed in the tests: the Ear bus didn't open on Windows (MemoryMappedFile clips the range to the file size;
  the Linux code pre-sized the file, Windows didn't) and a test then used a null slot. Fixed: the file is written to full
  size on every platform before mapping; tests stop instead of crashing if the bus is missing. Tests now print unbuffered
  and dump a stack on a crash (found it in one CI round).

## 2026-12-17 — Maya v0.4.0: border shapes, morph styles, wheel gate
User feedback (verbatim-ish):
- "Many images are square because of the borders and it gives a bad view, maybe there could also be border settings, that
  would dissolve the border of an image or video in certain ways to make it look less squarey."
- "Transition between images could also have different options, like now they just get exchanged, one gets transparent,
  another appears, but there could be modes where they really transform into each other in ways and we could see the
  little dots and lines crawling to their new form"
- "now scrolling up n down can stop because the scroll starts to mess with knobs as the mouse hovers over them"
- (Right-click = FL automation on every knob of every plugin: separate thread, shared `HostMenu.h`; Maya joins after.)
Done:
- ADJUST **BORDER / SHAPE / ROUGH** (EDGE FADE renamed BORDER; `Adjust::shape`, `rough` in the state XML; shape 0 Oval =
  the old fade exactly). Torn / Smoke / Dust use the existing value-noise fbm; Dust is per-pixel hash grains.
- **MORPH** choice per layer (`L<n>_morph`, default Crawl) + **MORPH TIME** (`L_morphTime`, new target block): IMAGE moves at
  one picture per MORPH TIME (slew limiter in VisualState). Dot shader styles: Fade, Fly (old), Crawl (sweep front +
  wriggling path), Swarm (bezier via a swirling point), Melt (drip / grow), Burst (out / implode). Lines morph per vertex
  behind the same front and wriggle as it passes.
- Still pictures' dots sorted by **Hilbert key** instead of brightness (stored bit-reversed as before): morph partners now
  sit in the same region (test: 0.28 vs 0.98 random).
- **Wheel gate** (`WheelGate`, `PageViewport`, `GatedCombo`): knob rings, combos, scope and route chips only take the wheel
  after a 350 ms rest and 450 ms after the last page scroll; plain sliders never.
- Smoke border at BORDER 1 + ROUGH 1 ate the centre (found by the new check); inner edge now stops at r = 0.15.
- Old projects (no MORPH params in the state) load as MORPH Fly + MORPH TIME 0 = exactly as before.
- 107/107 checks (new: pre-v0.4 project migration, target blocks unchanged + round trip, spatial path + pairing, every border shape, Torn ragged,
  shape/rough saved, MORPH TIME pace, every morph style renders + all 15 pairs differ). Demo `--morphdemo`
  (project files `maya/maya-v0.4.0-morph-styles.mp4`), snapshot scene `borders`.
## 2026-12-17 — Right-click = host (FL) automation menu in all plugins (thread "Add right-click automation")
User (verbatim-ish): "is it possible to have each knob and setting that is automatable to be just activated with right
click? Without needing to click on 'Multilink to controllers' in FL? If its possible, i'd like that change on all other
plugins that you made."
- New `shared/ui/HostMenu.h`: `showParamMenu` (own items + host items under a host-name header), `showMultiParamMenu`
  (one host submenu per parameter), `WithHostMenu<Base>` mixin (`HostSlider`, `HostComboBox`, ...: right-click is
  swallowed down/drag/up so a Slider never starts a right-button drag = no stray automation gesture in FL).
  Uses JUCE's `getContextMenuForParameter()->getEquivalentPopupMenu()` (like JUCE's DSPModulePluginDemo), native menu
  only if the host gives no items. FabFilter's VST3s show FL's menu this way, so FL implements IComponentHandler3.
- Wired: Beef/Vortex/Elegy/Ivory/SampleRRRRR knobs + parameter combos (HostSlider/HostComboBox); Vortex holes + center
  (submenus pitch/channel/mass/force/spin); shared Controls.h (ScrubBox keeps "Remove modulator", toggles, choices,
  RateControl), EnvelopeView corners, Seed EQ nodes (band on/off item + submenus; no host = old toggle) and pick boxes;
  Sane knobs/bars (link menu + host), chips, exciter handles, EQ nodes, strike pad, pitch-drop handles.
- Not wired: Maya (Maya thread does it in v0.4 with the same helper, to avoid file conflicts); non-parameter things
  (tuning key strips, partial pictures, calculator plots: their right-click keeps its own meaning).
- Test: BeefTests `testHostMenu` with a fake host context: right-click asks the host for that knob's parameter, the menu
  shows the host's items, the knob doesn't move and no gesture opens, left-drag still works, no host = nothing.
  Popups can't open on a headless X server (BadAtom), so menus go to `menuHookForTests()` in tests.
- All 9 test executables pass on Linux. FL itself not tested (needs the user).

## 2026-12-17 — Maya v0.4.1: right-click = FL's automation menu
User: "is it possible to have each knob and setting that is automatable to be just activated with right click? Without
needing to click on 'Multilink to controllers' in FL?" (all plugins; the shared helper `shared/ui/HostMenu.h` came from
the right-click thread, PR #19). Maya: knobs call `pvst::showParamMenu` with their routing menu as the own items; choice
boxes, LEVEL/HITS, RNG/ATK/REL, AUDIO-tab src/dst/amt use `WithHostMenu`; the listener scope shows a Frequency / Width
submenu (`showMultiParamMenu`) and no longer starts a drag gesture on right-click. Maya Ear has no parameters.
Check (fake host): a right-click on every control reaches all 192 of 192 parameters; routing items stay; no host = none.

## 2026-12-17 — Maya v0.4.2: upside-down media, exact rotate, second screen, video lag, code check
User (testing v0.4, verbatim-ish): "when i add a video or image, many times it loads in upside down??? And i have to use
the spin to turn it around and stop the spin exactly at a point"; "some settings in the Adjust Image tab introduced some
lag spikes with the video"; "i put Maya on my second screen ... it just introduces some ugly bugs" (screenshot: picture
covering half the panel, smeared stale window copies to the right); "it flipped the video back to the original position
before spin"; "i'd appreciate if you'd check on stuff and oversee some things on the inside". Wish for later: video
trim / start-end / speed / tempo sync ("land the punches clean on the kick").
Done:
- ADJUST ROTATE 90 (quarter turns) + FLIP <> / UP/DN, applied to the pixels first (`orientPixels`), saved per slot.
- Photos: EXIF orientation (tag 0x0112, both byte orders) read from the file bytes and applied at load (JUCE ignores it).
- Windows video: source reader opened with ADVANCED video processing first (old converter only as fallback), and the plain-
  buffer path uses the output type's MF_MT_DEFAULT_STRIDE sign (bottom-up rows) instead of assuming top-down. Not testable
  here (no Windows); ROTATE / FLIP is the exact fallback.
- VisualState + Frame moved into MayaProcessor: SPIN angle, time, orbit, smoothing survive the window being closed or
  re-created (FL re-creates editors; the user's "flipped back" was the spin angle restarting at 0).
- Second screen: NativeScaleFactorNotifier + setScaleFactor -> 300 ms later re-create the GL window (detach/attach) and
  nudge the host to re-fit its window (1-px resize). Windows: the GL thread compares the GL window's real client size
  (WindowFromDC/GetClientRect) with screen size x display scale; 30 frames off by >10 % -> re-create (max 3x). The final
  pass clears the whole GL window, so an oversize window shows black, not stale frames. Editor opaque.
- Video frame cost (384x216): default 11 -> 3.3 ms; tone 16 -> ~4; Smoke border 29 -> ~5 (mask cached per size/settings,
  tone via 256-entry LUT, Sobel on a padded copy, CDF walked instead of binary-searched, no Hilbert keys for video).
- Audit: header comment still described brightness-rank pairing (fixed). ASAN run of all checks clean. 123/123 checks
  (new: orientation exact / 4 turns / flips, picture rotate + flip on dots, EXIF Intel + Motorola + none, phone photo
  loads upright, ROTATE/FLIP saved, SPIN state survives the editor).

## 2026-12-20 — Ripple v0.1.0: the water-bowl synth (thread "Build Ripple bowl synth")
User (voice call, via the project chat; verbatim-ish): a 2D circular field that holds the whole spectrum (like white
noise) but is silent until you interact; clicking or a MIDI note drops a "pebble" that sends soft rings outward, only what
the rings touch is audible; like water in a bowl: ripples bounce and interfere, soft, never rough; selectable behaviours
(single fading whoosh vs rippling bowl); water thickness (thin = long, honey = fast fade); bowl shape (round / square /
odd) changes reflections; pitch-spiral layout (one turn per octave, all Cs on one ray, low centre, high outward);
centre = deep / dry, outer = higher, softer, more distant / reverberant; noise first, tonal / glassy option, maybe
samples later; click-and-drag a line to make ripples stronger in that direction, producing harmonic tones; sci-fi /
galaxy look like Vortex, soft and magical; a refined core rather than many settings. Name: "Ripple".
Done:
- `RippleField.h`: spiral geometry (C1 at r 0.07 .. C10 at r 0.93, 9 turns) + 128x128 leapfrog wave sim (keep / viscosity /
  sponge band / 4 shapes morphing / loudness map u^2 + (v/omega)^2 smoothed 40 ms).
- `RippleEngine.h`: 256-sample hops; noise = random-phase 2048 FFT overlap-add with bin magnitudes = sqrt(loudness) on the
  spiral (L/R independent); glass = 112 semitone sines; equal-power TONE; outer part -> 8-line modulated hall (SPACE);
  leveller + soft knee; pebbles / STIR sources / finger wake / flick (d'Alembert directed front); MIDI incl. pedal + bend.
- Editor: galaxy background, water image (crest cyan / trough violet, auto exposure), glowing spiral semitones, rim glow,
  held-note points, drag trail; knobs + shape buttons + presets + help line; right-click = FL's automation menu.
- 38 checks (geometry, silence, pebble pitch-first then spread, octave neighbours, every control audibly does its job,
  live sweeps + shape flips click-free, stress bounded, pedal / bend / mono / sample rates, mouse flick along the C ray,
  state, presets). Demos `ripple/demos/` (9), screenshot `ripple/ripple-v0.1.0.png`.
Failures on the way (see LESSONS): velocity-only damping made honey overdamped (bumps creep for seconds); a plain Gaussian
pebble left a never-ending 2D wake; a multiplicative sponge reflected like a wall (WALLS did nothing: 0.6 dB); glass was
30 dB louder than the noise (forgot the per-bin 1/kBins); the first output gain sat everything in the limiter.
## 2026-12-20 — Nebula v0.1.0: spiral sound-mangling sampler (new plugin)
User (voice call, verbatim-ish, via the project chat): loves Paulstretch's unique stretching "but intuitive, without
old-school flaws", Harmor's hybridize / randomize happy accidents, Synplant's organic tweaking; wants "a new way to
visualise sound beyond a 2D waveform", ideally on the spiral (pitch-class spiral showing pitch and how it travels in time),
"where the visual itself can drive the sound", organic / flowy / sci-fi, fun to draw on; pull / push points in the 2D field
"like Vortex but more refined"; minimal UI, few settings, a core to evolve from. Core confirmed: drop a sample and see it
glow on the spiral; paint to stretch / brighten / erase; a few gravity wells; a grow / randomize button. Plus: "a time
controller ... not just set the samples general speed ... I want the sample to go with 0.25 speed in the beginning, and
then slowly start going up twice as much towards the end". Name left to us -> "Nebula" (separate from the planned "Ripple").
Done:
- Engine: STFT analysis once at load (4096 / hop 1024, magnitude + int16 phase, onset frames); per note a phase vocoder
  reading at its own position: identity phase locking, phase reset on transients, CLOUD = random phases + per-bin level
  smoothing, pitch per peak region (integer bin shift + exact frequency in the phase), per-bin STRETCH lag, BRIGHT / ERASE
  at the output pitch, OLA. 8 voices, sample-accurate MIDI, latency kN/2 reported.
- Spiral (Spiral.h): s = octaves above C0, angle = 2 pi s, radius linear in s; wells act through a flat-topped bump of the
  field distance; pulls combine by "nearest note wins" (softmax with a 10-cent width), pushes add.
- Time: SPEED (0..4x) x 2^(CURVE x speed curve at the play position); 7 curve shapes; drawn on the ring.
- GROW: mutation of wells / paint (slide + blobs) / cloud / speed / curve; 4 children (increasing wildness), adopt glides
  (params via the host, paint via the engine's smoothing), BACK.
- UI: software-rendered field (fading trail image for the glow, dust particles, wells with moving rings, paint ribbons,
  time ring with envelope + curve + playheads, seeds in the corners), panel with 8 knobs + tools + help box.
What failed / surprised (see LESSONS):
- First identity test -30 dB: errors only at transients = the DC bin was dropped (j >= 1). Fixed -> -80 dB.
- Stored per-bin true frequency (int16) drifted on a steady sine (-50 dB): the quantisation error repeats every frame.
  Computing it on the fly from the quantised phases telescopes -> -92 dB (and saves 2 bytes per bin).
- Push well on a tone exactly on it did nothing: a per-cell warp TABLE interpolated across the push's sign flip (-> 0).
  Wells are now evaluated analytically per peak.
- Three overlapping pull wells overshot (A pulled towards C, E, G at once landed on G#): summed displacements. Now the
  nearest note wins.
- A band frozen from the very first frame went silent: float lag vs double position dipped below 0 -> "before the start".
- Tests reused voices between renders (a held note from the last render doubled the level): renders now start silent.
- Numbers-only first: the snapshot showed no glow because the test killed the notes each 40 ms render.
Demos (normalised to -3 dBFS peak, a synthetic 4 s song): project files `nebula/demos/`; screenshot `nebula/nebula-v0.1.0.png`.

## 2026-12-20 — Ripple v0.2.0: clean, pleasant, mystical (+ RAIN / SWIRL / FREEZE / NOTES / ORGAN / HALO)
**User feedback on v0.1 (FL, by ear, voice call):** likes the look and feel, but "very basic". Best sound: TONE turned up,
"organ-like, very harmonic". Most other settings unpleasant: "artificial… lots of artifacts in the sound, and it's not
being clean", "dry, no post-processing". Guessed the ripple calculation isn't detailed enough / sounding points too far
apart. Later: "I just really liked the bass sound of it… it really felt like a magical organ… ambient, universal,
mystical feeling… I found multiple settings that give this feeling, and that's a really nice direction." Then: free hand,
"do a blast of work… really think it through".
**Diagnosis (measured on the v0.1 demos):** FFT-bin noise (only ~4 bins per low octave: muddy, wobbly bass), a soft-knee
waveshaper distorting chords, output so hot that every pebble hit the safety stage's zero-look-ahead limiter (crackle),
little hall.
**Done:** sound engine rewritten. NOISE = one RBJ band-pass per semitone (108, C1..B9) on white noise, TONE = Q 4..150
(overlap-compensated). GLASS = one detuned L/R sine per semitone + ORGAN overtones (2..5, organ-stop weights); HALO sends
octave + double octave to the hall only. Each semitone listens to 5 points along its arc (smoother); panned by bowl x.
Hall on everything (outer part more), 30 ms pre-delay, 2.5..8.5 s. Gentle RMS compressor (no waveshaper), 30 Hz HP,
1.5 ms look-ahead limiter (reported latency), kOut -26 dB. Loudness makeup for SPEED / PEBBLE / THICKNESS (was ~28 dB
spread). Grid 128 -> 160. New controls: NOTES (All / Held / Held + fifths; chord remembered until a new chord after
silence; ~90 ms crossfade), RAIN, SWIRL, FREEZE, ORGAN, HALO. 14 presets (default "Mystic organ"). Editor: 4 columns,
FREEZE ice overlay, spiral turns with SWIRL, masked notes dimmed.
**Failures / surprises:** the bigger grid made THICKNESS 70+ at SPEED ~45 blow up (NaN field, silence) — leapfrog +
viscosity needs c^2 + 2 visc <= 0.5; step count now chosen for both; NaN guard clears the field; whole-knob-space test.
First calibration: every preset hit the safety limiter (kOut 1.0 was ~25 dB hot). CPU at 49 % worst case: 2D Gaussian
stamping with exp() per cell; made separable -> 19 %.
**Checks:** 51/51 (13 new: stability scan, clean dense chord under the safety limiter, C2 at 65.4 Hz, NOTES mask -91 dB,
RAIN, SWIRL, FREEZE steady 0.9 dB, ORGAN, HALO). 13 demos in project files `ripple/demos-v0.2/`.

## 2026-12-20 — Nebula v0.2.0 (after the user's first test)
User feedback on v0.1 (voice call, via the coordinator): good direction, made funky cool sounds, likes look and feel, "not
there yet". Liked: STRETCH paint ("really like how it modifies the sound"), BRIGHT ("a really nice shimmer, if I use it in
the right amount"). Problems: randomize (GROW) puts wells outside the circle; GROW doesn't behave like stable A/B/C/D
presets (going back to a seed moves things); not clear what each control does to the frequencies; no way to set sample
length / how it maps onto the circle; CPU heavy (two instances ~15 % in FL); CLOUD "sounds like a cheap reverb"; push/pull
"way too artificial ... a lot of artifacts in the sound, not clean". Then: "big changes in whatever direction ... a blast
of work ... think it through".
Done:
- Engine rewritten (NebulaEngine.h): CLEAR layer (phase vocoder as before, STRETCH / BRIGHT kept identical in sound) +
  new CLOUD layer (Paulstretch: 16384-pt magnitudes, random phases, pre-filled at note-on, level-matched to 0.2 dB, a
  440 Hz tone stays 100 % within 15 Hz); CLOUD = equal-power cross-fade.
- Wells: tonality-weighted bends (noise unbent), bend map glides 0.25 s, push = monotonic lens + dip (-16 dB), pull
  blooms +3.5 dB; DRIFT sways wells (+-1 st). Tables per hop (not per block).
- START / END (appended params), loop inside the region, one-shots fade after END; scrub (grab playhead / Shift+drag).
- GROW: seeds A-D + ORIGIN remember edits, clicking the current seed is a no-op, wells kept within r 0.16..0.78.
- Editor: region handles + veil, scrub, DRIFT knob, well streaks / push holes, glow tinted by paint, cached layers,
  batched glow paths; 30 / 12 fps (busy / idle). Field frame 8.5 ms -> 4.1 ms during this work.
- CPU: phases as uint32 turns + cos table, stereo packed into one complex inverse FFT, own SSE radix-2 FFT (3.6x JUCE's
  fallback at 4096). Bench (Linux, 10 s): 1 plain note 0.5 %, 8 plain 2.4 %, 8 at CLOUD 100 3.6 %, 8 with CLOUD 40 +
  stretch + well 9.6 % (v0.1: 12.4 %).
Failed / dropped: vendoring PFFFT (auto mode blocked adding downloaded third-party code; wrote an own FFT instead);
alpha-masked glow sprites (slower than anything: 15 ms/frame); first push lens was fixed-width, so small wells did
nothing a semitone away (width now follows the well's reach).
83 headless checks pass (identity -97.6 dB). Demos (16) + screenshot: project files `nebula/v0.2/`.

## 2026-12-21 — Maya v0.5.0: video export + RESET POSITION
User (via the coordinator): "I would like you to continue working on the video making software ... make it more of a real
video making software. So something that I could export as a video file. So it should have the possibility to have some
aspect ratio or pixel size ... I'm not sure how it could work ... because it's connected to the automation, so those decide
what things pop up when and where. But yeah, I would really like an export option ... I still would like some reset
positions or something similar for the images ... I'm open to hear your ideas" (new effects / manual control = brainstorm
in a voice session, not built).
Done:
- **VIDEO tab** (6th tab): FRAME (7 shapes incl. 9:16 / 1:1 / 4:5 / 4K), FPS, QUALITY (bits per pixel, capped 100 Mbit/s),
  AUDIO, SHOW FRAME (letterbox preview), folder, REC ARM / STOP / SHOW FILE, status line. Settings in the state XML.
- Recording follows FL: armed + playing starts, not playing / STOP / 2 s without processBlock ends. **Live**: the GL thread
  draws a frame whenever the song passed a frame's moment (late ones repeat; file length exact). **Offline** (FL export,
  isNonRealtime): processBlock cuts the analysis at each frame's sample, then waits (<= 3 s, 8 s for frame 0) until the
  window drew that frame with dt = 1/fps (video slots waited for too); several frames per screen refresh.
- Encoder thread: frames (bottom-up RGBA, flipped) + audio FIFO -> Media Foundation SinkWriter (H.264 High from our NV12
  BT.709, AAC 192k; GPU encoder first, software fallback; 88.2/96 kHz resampled to 48k). Linux: ffmpeg (tests only).
- `PictureDriver` = the window's per-refresh code (state update, letterbox, export FBO, readback), shared with the tests.
- **RESET POSITION** per layer (7 position knobs to default via gestures + a flag that zeroes the SPIN angle).
Checks: 139/139 (+16), ASAN clean. Offline export of 2 s at 1280x720/24: 49/49 frames, AAC 2.00 s, brightness jumps on
the frame right after each kick (frames 13/25/37; frame 12 = the hit itself still dark). Live 1.5 s: 37/37 frames.
Windows CI round-trips the MF encoder through the MF decoder (red top / blue bottom, 30 frames) unless MF is missing.
Failed / fixed on the way: ffmpeg `-shortest` cut the last frame (a frame lasts 1/fps past its start, so the picture is
up to one frame longer than the sound): dropped. First sync check was too strict (the envelope rises over 2 frames).
Not verifiable here: whether FL draws plugin windows during File > Export and reports offline processing.
Demo: project files `maya/maya-v0.5-export-9x16.mp4`.

