# Plugin Idea Backlog

Status: `idea` → `next` → `building` → `testing` → `shipped` / `killed` (keep killed ones + reason).
Weirdness: 🟢 mostly conventional · 🟡 odd · 🔴 genuinely strange.
Risk = how likely the DSP is to be hard / unstable / need many iterations.
User: add ideas anywhere, any format — the agent will tidy them.

Core math shared by many ideas (from the ArtHar Calculator, see ARTHAR_REFERENCE.md):
stretched partials `f_n = f0 · n^S`, with `S = log2(seed)` (seed 2.0 = normal harmonics);
arithmetic partials `F, M·F, (2M−1)·F, …`; Sethares roughness/dissonance curve;
cross-note consonance `R ≈ (m/n)^S`.

---

## Instruments (MIDI in → sound)

| # | Name (working) | What it does | Weird | Risk | Status |
|---|---|---|---|---|---|
| I1 | **Seed** | The ArtHar Calculator made playable: additive synth, partials at `n^log2(seed)`, rolloff, drone mode, per-partial mute. Later: keyboard mapped to the calculator's found scale (dissonance-curve dips) instead of 12-EDO. Seed 2.0 must sound like a plain saw-ish tone (built-in ear check). | 🟡 | low | **testing** — v0.3.1 playground (see PLAYGROUND.md); user curates what stays |
| I2 | **Bellmaker** | Arithmetic partial series (`F, M·F, (2M−1)·F…`) — every register sounds different, bell/metallophone-like. | 🟡 | low | idea |
| I3 | **Chameleon** | Timbre bends to the chord: when you hold several notes, each voice's partials drift toward positions that make them consonant with the *other* held notes (Sethares in real time). Any chord "resolves" by changing timbre, not pitch. | 🔴 | med | idea |
| I4 | **Magnets** | The opposite: held notes' *pitches* glide toward nearby roughness minima relative to each other — chords settle into place by themselves, like the dancing XP squares. | 🔴 | med | idea |
| I5 | **Swarm** | Partials are particles with physics: springs to their "home" position, repulsion from dissonant neighbors, damping. Sound evolves on its own; knobs set gravity/temperature. | 🔴 | med | idea |
| I7 | **Mitosis** | Voices split/fuse as dissonance valleys split/merge (from SEED_NOTE_LIFE.md; may become a Seed mode). | 🔴 | med | idea |
| I6 | **Seed Morph** | XY pad / single "Hand of God" slider sliding continuously between two seeds (or two EDOs) live — tuning *and* timbre morph together as a playable gesture. | 🔴 | low | idea (could be a mode of I1) |
| I8 | **Sane** (drums) | Feedback-synthesis drums, realistic + tribal + experimental: exciter → feedback loop (FDN membrane / partial loops / fine delay) with FX inserts inside the loop on the whole sound or on picked partials; energy→pitch drop; Seed tuning ecosystem. See DRUM_RESEARCH.md. | 🔴 | med | **testing** — v0.3.0 (3 cores, 10 slot types incl. Dyn EQ, output EQ, modulation row; manual in plugins/Sane/MANUAL.md) |
| I9 | **Ivory** (piano) | Lifelike modal piano (inharmonic strings, two-stage decay, felt hammer, dampers, pedals, sympathetic strings), every strike different (LIFE), instrument unevenness (AGE), any tuning (Equal / .scl+.kbm / .tun / per-key Hz). Weird levers: STIFFNESS up to 10x (bell piano), microtonal sympathetic resonance. Later ideas: MTS-ESP, resonance from a Seed scale, "prepared piano" objects on strings. v0.2: 10 piano types, generated stereo soundboard, presets, calculated tunings (timbre-matched, MOS, harmonic). v0.3: MOTION (tape wow/flutter, chorus, tempo tremolo), long lush hall, tuning EXPORT (.scl + .tun). Next ideas: layer two piano types, "freeze" pedal (infinite sustain), reverse-swell piano. | 🟢 | med | **testing** — v0.3.0 |
| I10 | **Elegy** (concert grand) | Modern concert grand + lush hall, for beautiful / emotional playing (user: "Steinway Classical and its brothers"); Ivory stays the old crackly one. Physical: hammer-felt collision per blow, exact coupled unison strings, phantom partials, true-stereo board voiced per key, bloom, 16-line FDN hall with LUSH + SHIMMER; Ivory's tuning. Next ideas: hall "freeze", reverse-swell, a second piano layered an octave away, per-key voicing editor, MTS-ESP. | 🟢 | med | **testing** — v0.1.0 |
| I11 | **Ripple** (water bowl) | User 2026-12-20 (voice call): a 2D circular field holding the whole spectrum, silent until touched; MIDI notes / clicks drop pebbles at their place on a pitch spiral (one turn per octave, all Cs on one ray, low centre, high outside); rings spread, bounce, interfere; only what they touch is heard (white noise or glass tones). THICKNESS (thin..honey), WALLS (single whoosh..rippling bowl), bowl shapes, STIR (held = sustain), drag / flick = directed waves (along a ray = a note through its octaves), SPACE = outer part far / reverberant. v0.2 (user: "artificial, not clean", liked the organ-like TONE and the bass: "magical organ… ambient, universal, mystical"): clean filter-bank sound, NOTES (held chord only), ORGAN, HALO, RAIN, SWIRL, FREEZE. Next ideas: glass in other tunings (N-EDO / Seed scales), samples as the water's sound, draw your own bowl, per-note colours, a moon / tides. | 🔴 | med | **testing** — v0.2.0 |

| I11 | **Nebula** (spiral sampler) | Sample glows on a pitch spiral (turn = octave); paint stretch / bright / erase on it, gravity wells pull / push pitches (several pulls = snap to a chord), time ring = speed curve (0.25x..4x), CLOUD = clear phase vocoder -> Paulstretch cloud, GROW breeds 4 variations (Synplant-ish). v0.2: Paulstretch cloud layer, tonal-only well bends + push lens, START/END, scrub, DRIFT, stable seeds. Next ideas: HYBRIDIZE (a 2nd sample: magnitudes of one, phases / timing of the other, morph on the spiral), paint in TIME too (a 2D time x pitch canvas), wells that follow the playhead, CLOUD window size (grain .. glacier), audio-reactive (sidechain) later, MIDI velocity -> cloud, sample library browser, saving GROW families. | 🔴 | med | **testing** — v0.2.0 |

## Effects (audio in → audio out)

| # | Name (working) | What it does | Weird | Risk | Status |
|---|---|---|---|---|---|
| F9 | **Beef** | Sample beefer: octave-down sub, vocoder "growl", saturator + glue comp, wavefold / pitch-tracking comb. Few knobs. | 🟡 | low | **shipped v0.1.0** (own plugin) |
| F7 | **Rough Reverb** | Combs on the scale + twins detuned to max roughness (built into Seed v0.3). Could become its own FX plugin. | 🔴 | low | in Seed |
| F8 | **Partial Delay** | Delay fed only by picked partials, spiral pitch per repeat (in Seed v0.3). | 🔴 | low | in Seed |
| F1 | **Stretch Resonator** | Bank of resonators tuned to a stretched partial series; MIDI or knob sets f0. Put it on drums/noise/voice → it rings like a bell that shouldn't exist. | 🟡 | low | idea — strong 2nd candidate |
| F2 | **Spectral Stretcher** | FFT, remap every frequency `f → f0·(f/f0)^S`. Stretches the harmonic series of *any* sample (vocals!). Artifacts welcome. | 🔴 | high | idea |
| F3 | **Partial Gate** | FFT; pass only energy that is consonant (or only dissonant) with a reference seed spectrum. | 🔴 | med | idea |
| F4 | **Roughness Amplifier** | Finds beating partial pairs in the input and exaggerates the beating (or cancels it). | 🔴 | high | idea |
| F5 | **Partial Delay** | Spectral delay: each partial band gets its own delay/feedback, set by its partial number or its dissonance score. Chords smear apart in time. | 🔴 | med | idea |
| F6 | **Dissonance Scope** | Analysis-only: live roughness curve / partial display of whatever is playing. Eye candy + teaching tool. | 🟡 | low | idea |

## Partial-based FX for Seed's rack (v0.5 proposals, not built yet — user to choose)
| # | Name | What it does | Weird | Status |
|---|---|---|---|---|
| R1 | **Partial Chorus** | each picked partial gets its own slow detune wobble (not the whole sound) | 🟡 | idea |
| R2 | **Partial Gate Sequencer** | BPM-synced steps switch picked partials on/off → rhythm made of timbre | 🔴 | idea |
| R3 | **Partial Auto-pan** | every partial circles the stereo field at its own rate | 🟡 | idea |
| R4 | **Spectral Phaser** | a notch sweeps over the partial INDEX (1 → N), not over Hz | 🔴 | idea |
| R5 | **Beat Maker** | detunes partial pairs so they beat exactly at 1/4, 1/8… of the host tempo | 🔴 | idea |
| R6 | **Partial Freeze** | hold/sustain chosen partials after the note ends | 🟡 | idea |
| R7 | **Tuned Distortion** | "distortion" built additively: new partials placed at stretched positions (intermodulation that respects the seed) | 🔴 | idea (user wants to learn distortion types first) |

## Notes / constraints
- FL Studio handles MIDI-effect plugins awkwardly → put scale/keyboard mapping *inside* each
  instrument rather than as a separate MIDI-FX plugin.
- Tuning ideas (N-note scales from a seed) can live inside instruments as a "keyboard map" mode.
- **Sane after v0.3 (not built yet):** drawn LFO / envelope shapes (like Seed's editor); a "hardness" macro (attack + colour +
  position together); modulating the HIT handles (pitch drop, length) and choice controls (core, slot type); per-slot sidechain
  from the exciter; kit drawer + link groups (★ leader wins) from the v0.2 plan.
- **Seed backlog (user 2026-10-17):** bottom keyboard strip like Sane's mockup — keys show the tuned scale degrees and light up on press / fade on release. **Shipped in Seed v0.8.0.**

## Strand (overtone sampler) — next steps / ideas (2026-11-13)
| # | Idea | Status |
|---|---|---|
| S1 | Snap partials to N-EDO, per-partial hand edits | **shipped v0.1.0** |
| S2 | Scales from the Seed / Sane calculator (dissonance curve, .scl import) as the snap grid | **shipped v0.2.0** as .scl import (Seed exports .scl); live link = later if wanted |
| S3 | Draw partials / draw a pitch curve the partials follow ("draw-it-yourself auto-tune") | **shipped v0.2.0** (PARTIAL PEN, MELODY PEN) |
| S4 | Snap to the harmonic series of a chosen root (pull a voice INTO pure overtones, or onto another sound's partials) | **shipped v0.2.0** (harmonics of the voice / of the key); "onto another sound's partials" still idea |
| S10 | Melody snap (classic auto-tune), Melody % (monotone / upside down) | **shipped v0.2.0** |
| S5 | Keep formants when transposing (loudness taken from the spectral envelope at the new frequency) | idea |
| S6 | Per-partial time: each partial with its own speed / delay (the sound "unravels") | idea 🔴 |
| S7 | Record straight into Strand from the mixer (now: load a file; SampleRRRRR clips work) | idea |
| S8 | Store the audio inside the FL project (now: file path only) | idea |
| S9 | Partial threshold / count knob (fewer, louder partials = more abstract) | idea |

## Beef (sample beefer) — next steps / ideas (2026-12-08)
| # | Idea | Status |
|---|---|---|
| B1 | 5 macro knobs (BEEF, SUB, GROWL, TONE, MELT) + MIX / OUTPUT | **shipped v0.1.0** |
| B2 | Sidechain carrier for GROWL (vocode the voice onto another track, e.g. a bass line) | idea |
| B3 | GROWL carrier choices: saw / chord (sub + fifth) / noise, or tuned to a fixed note via MIDI | idea |
| B4 | SUB "glide" knob: smooth the octave switch so the sub slides instead of stepping | idea |
| B5 | MELT pitch ratio: comb at the 5th / octave above instead of the octave below (metallic) | idea 🔴 |
| B6 | Transient knob (punch vs. body) if drums need more snap after squashing | idea |
| B7 | Presets ("Drum bus", "Vocal monster", ...) | idea |

## Vortex (circular frequency field) — ideas (2026-12-15)
User idea from a Paint sketch: spectrum around a circle, change the sound by changing the picture.
| # | Idea | Status |
|---|---|---|
| V1 | Movable center = "point where nothing exists" (level by distance, CRUSH, DISSOLVE) | **shipped v0.1.0** |
| V2 | Black holes pull rays towards their frequency; 100 % mass swallows into silence; SPIN | **shipped v0.1.0**, real pull + bent rays v0.2.0 |
| V9 | Center line snap (L+R alike) and presets | **shipped v0.2.0** |
| V10 | FALL: new notes start at their own pitch and accelerate into the holes (user's "200 Hz becomes *slowly* 100 Hz") | **shipped v0.3.0** |
| V3 | Whirlpool: frequencies rotate around the circle (loud = fast), crossing into the other channel | **shipped v0.1.0** |
| V4 | White holes (the opposite: push frequencies away; a tone on top splits in two) | **shipped v0.4.0** (user asked) |
| V11 | Wormholes: black hole n re-emits through white hole n at its pitch, TRANSIT = transposed echo | **shipped v0.4.0** |
| V12 | NOVA: every hit flings partials to random pitches, they glide back | **shipped v0.4.0** |
| V5 | Freeze ring: click the rim to hold that region's spectrum while the rest moves on | idea |
| V6 | Rays bounce / reflect off the rim instead of pointing at the center (feedback-ish spectral echo) | idea |
| V7 | More / fewer holes (add with a click); holes that drift on their own | orbits **shipped v0.4.0** (ORBIT); add-with-click still idea |
| V13 | Wormhole feedback (the exit feeds back into the field: spiralling echoes up / down in pitch) | idea |
| V14 | Accretion: a black hole stores what it swallows and releases it as a burst when "full" | idea |
| V8 | Full-circle mode (one channel, 20 Hz -> 20 kHz all the way round, the ends meeting at 9 o'clock) | idea |

## Visuals (audio in -> picture)
| # | Name | What it does | Weird | Risk | Status |
|---|---|---|---|---|---|
| V1 | **Maya** | Audio-reactive image visualizer (user 2026-12-17: "images converted into something liquidy, glitchy, psychedelic", layers, morphs, audio drives the settings; end goal = full software to make videos for tracks). Images -> GPU dot clouds (importance-sampled on brightness + edges) + scan lines / mesh; 3 layers x 4 images (morph between them, empty = scatter into nothing); depth relief, flow, swirl, wave, explode, dissolve, glitch, kaleidoscope; feedback trails (tunnel, twist, melt, rainbow); moods + JOURNEY; 4 listeners (any input incl. sends from other Maya instances) -> 12 mod slots. | 🔴 | med | **testing** — v0.5.0 (VIDEO export: mp4 at 7 frame shapes, live or frame-exact with FL's song export; RESET POSITION. v0.4 borders + morph styles; v0.3 Ears; v0.2 videos + ADJUST) |

### Maya — next ideas
- **Video editing per slot (user 2026-12-17)**: START / END points, speed, and tempo sync, e.g. "land the punches clean
  on the kick". Ideas: VID START / VID END knobs (automatable), loop region, BEAT SYNC = stretch the clip region to N
  bars of FL's tempo, and "hit points": mark frames in the clip that jump to the next kick (a listener's HITS).
- Shipped v0.4.2: ADJUST ROTATE / FLIP, EXIF photos, video speed-ups, second-screen repair, state kept in the processor.
- Shipped v0.4: BORDER shapes (oval / soft square / circle / torn / smoke / dust), MORPH styles (fade / fly / crawl /
  swarm / melt / burst) + MORPH TIME, spatial (Hilbert) dot pairing, wheel gate. Next: per-layer border animation
  (edge breathing with audio), morph "via" a third shape (dots spell a word / form a sphere mid-way), FL host menu on right-click.
- Shipped v0.3: Maya Ear (per-track listening by name), MODULATORS side panel with drag-to-knob, AUTO-ROUTE by role.
  Next: per-route curve / smoothing, envelope-follower shapes, MIDI notes from FL as sources, presets/scenes.
- Shipped v0.2: video slots (VID SPEED, VID CLOCK Song), per-slot conversion ADJUST. Next for video: optical-flow dot
  motion between frames, frame blending, keyframe-able ADJUST (now not automatable: it's per picture, not a knob).
- Shipped v0.5: **video export** (VIDEO tab; FL play = live, FL song export = every frame exact), RESET POSITION.
  Next for export: a pop-out window that also records, PBO async readback (4K live), render range markers.

### Maya brainstorm (sent to the user 2026-12-21 for a voice session; nothing built yet)
New ways to turn a picture into something:
- **Plexus / constellation**: near dots joined by thin lines that flicker (hats) and snap (kick).
- **Contour map**: only the picture's outlines, as stacked topographic lines that crawl / breathe.
- **Glyphs**: the picture built from letters / symbols (sacred glyphs, numbers, the track title).
- **Shards / voxels**: the picture as glass shards or cubes that blow apart on hits and re-assemble.
- **Edge flow**: particles streaming along the picture's edges like iron filings in a magnetic field.
- **Slit-scan / time smear**, **pixel-sort / datamosh** glitches (best on video slots).
- **Real depth**: a depth estimate so faces / bodies come out of the screen in 3D (now depth = brightness).
Manual control over what becomes dots:
- **Paint mask**: brush where dots go / don't go (keep the face, drop the background), soft edges.
- **Hot spots**: click points on the picture (eyes, heart, fists) that react on their own (explode / glow on a listener).
- **Regions -> listeners**: draw a region, give it a listener (only the halo pulses with the hats).
- **Density brush**: more dots in the important parts, fewer elsewhere.
Time / video:
- Video slots: **START / END, SPEED, tempo sync, hit points** ("land the punches on the kick").
- **Scenes**: snapshot every knob as a scene, switch by automation / MIDI note with a morph.
- **MIDI notes as sources** (drum pattern triggers flashes, scene jumps).
Output: **pop-out full-screen window** (second monitor, live visuals, OBS), **text layer** (title out of dots).
- **Pop-out / full-screen window** (second monitor, OBS capture), presets (scenes), "plexus" lines between near dots,
  shards / ASCII / voxel styles, per-layer masks (show layer 2 only inside layer 1's shape), MIDI notes -> scene changes,
  depth from a real depth estimate (faces look 3D from brightness only now), beat-synced (BPM) LFOs, text layers.

