# Elegy — manual (v0.1.1)

Elegy is a **modern concert grand in a lush hall**, built for beautiful, emotional, "make someone cry" playing.
It is Ivory's sibling: Ivory is the old, crackly, characterful upright-world piano; Elegy is the clean, deep,
singing modern grand. Like Ivory it uses **no samples**: every string, the soundboard and the hall are calculated
live, so every knob is heard immediately, also on notes that are already ringing. And like Ivory it can be tuned
to **anything** (equal divisions, Scala, .tun, historical, or any frequency typed onto any key).

**MIDI:** notes + velocity, **sustain pedal CC64** (half-pedalling works), **sostenuto CC66** (keeps the keys held at
that moment undamped), **soft pedal / una corda CC67** (the hammers shift so they hit 2 of 3 strings with less-used
felt: softer, darker, with a longer singing aftersound), **pitch wheel** (range = BEND), CC120 / 123 all notes off.

The window shows `v0.1.1 · build N · hash` top right (to check FL loaded the newest build), plus how many notes
are ringing and the pedal position. Hover anything: the help line at the bottom explains it.

**Right-click = FL Studio automation** (new 2026-12-17): right-click any knob, number bar or parameter box (piano, mics, tuning mode, layout) and FL's own menu for that parameter opens: *Create automation clip*, *Link to controller...*, *Edit events* and so on, without going through "Multilink to controllers". Where the control already had its own right-click items (remove a modulator...), those come first and FL's items follow under the "FL Studio" header. Works in the VST3 version (other DAWs that offer a parameter menu show theirs); without one, right-click does what it did before.

## Top bar
**GRAND** picks the instrument's character. All four are the same physical engine with different string, hammer and
soundboard scalings (no brands, no samples). Switching while notes ring crossfades the soundboard.

| Grand | What it is |
|---|---|
| **Concert** | The reference ~2.7 m concert grand: long bass strings (deep, clean fundamental with "bite" at forte), singing tenor, clear treble. Balanced. |
| **Romantic** | The warm, sung ideal: softer and heavier hammers, longer sustain, darker and warmer body, lots of bloom, never hard. Best for slow, sad music. |
| **Brilliant** | Harder voicing, bright and even, clear treble, strong projection. For pop, film, cutting through a mix. |
| **Salon** | A smaller ~2.1 m grand: shorter bass strings (more inharmonic, less low fundamental), shorter sustain, closer and more intimate. |

**MICS** is where the microphones stand: **Player** (the pianist's ears: bass left, treble right), **Inside the lid**
(close, wide, bright, detailed), **Audience** (from the hall: mirrored so the bass is on the right, narrower, darker).

**PRESET**: complete sounds. `<` `>` step through them. **A preset never changes your tuning or your hand-set keys.**
**SAVE** stores your sound as a `.elegypreset` file in `Documents/Partial/Elegy Presets`; your presets appear in the
menu under "Your presets". 14 factory presets: Concert Grand, Nocturne (Romantic, hall), Brilliant Stage, Salon Evening,
Close & Intimate, From the 10th Row, Film Score Hall, Velvet Pianissimo, Cathedral, Angel Shimmer, Endless Bloom,
Pure Strings (no beating), Bell Grand, Dry Studio.

## PIANO
| Control | What it does |
|---|---|
| **VOICING** | The hammer felt, as a technician voices it. Low = velvet (soft, round, warm). High = brilliant (hard, bright). The hammer is simulated hitting the strings, so loud notes always open up more than soft ones. Changes ringing notes too. |
| **DYNAMICS** | How far apart your softest and loudest notes are (the hammer speed range: at 60 % about 0.25 to 5.5 m/s, roughly 30 dB plus a big change in colour). High = whisper-quiet pianissimo to thundering fortissimo. Low = even, easy to mix. |
| **LID** | 0 = closed (veiled, intimate), 80 = open on the long stick (concert), 100 = wide open and brilliant. |
| **SUSTAIN** | How long the strings sing (bass ~a minute, middle ~20 s, top a second or two at 50 = real). Higher = endless; lower = shorter, drier. |
| **UNISON** | Most keys have 2–3 strings tuned *almost* together, coupled through the bridge. Their tiny differences make the slow shimmer and the long "aftersound" (a note first fades fast, then sings on softly). 0 = perfectly in tune (pure, static), 30 = freshly tuned concert grand, 100 = wide chorus. The lowest keys have 1–2 strings. |
| **STIFFNESS** | Stiff strings put the overtones a little sharp (inharmonic): that is the piano sound. 100 % = real. 0 % = perfectly harmonic. 200–1000 % = metallic, bell-like. |
| **STRETCH** | Concert tuners stretch the octaves (treble sharp, bass flat) to fit the stiff strings. 0 = exactly the tuning's frequencies, 60 = typical concert tuning. Hand-set keys are never stretched. |

## RESONANCE & TOUCH
| Control | What it does |
|---|---|
| **BLOOM** | Sympathetic resonance: the other strings ring along. With the sustain pedal down every string is free and the sound blooms into a halo; the top strings (no dampers) always ring along. The resonating strings follow your tuning. |
| **DAMPER** | How fast the felt dampers stop a note when you let go. Low = slow, soft release (the bass dies slowest); high = fast stop. The top ~1.5 octaves (above ~1400 Hz) have no dampers, like a real grand. |
| **HAMMER** | Hammer and key noise: the key hitting the keybed and the action's thump through the soundboard. 0 = pure strings, 30 = natural, higher = close-miked studio piano. |
| **PEDAL** | Pedal and damper noise: the rush of all dampers lifting, the pedal mechanism, felt landing on the strings when a key is released. 0 = silent mechanics. |
| **LIFE** | No two blows the same: each note's hammer speed, felt contact, strike point and timing (up to ~2 ms) vary a little, like a human on a real instrument. 0 = machine-identical repeats. |
| **INSTRUMENT** | Which grand (1–999): every number is a different instrument of the same character, with its own per-key voicing, unison pattern and soundboard. |

## MICROPHONES
| Control | What it does |
|---|---|
| **DISTANCE** | How far the mics are from the piano: close = present and detailed, far = softer highs and more hall, as heard from the seats. |
| **WIDTH** | Stereo width of the piano itself (the hall stays wide). 0 = mono, 70 = natural, 100 = extra wide. |

## HALL
A high-quality algorithmic concert hall (16 delay lines that mix into each other, with separate decay times for
lows, mids and highs, early reflections and dense diffusion). Every hall knob glides live, no clicks.

| Control | What it does |
|---|---|
| **HALL** | How much of the hall you hear. 0 = dry (a studio). |
| **SIZE** | Chamber (0) .. large concert hall (65) .. cathedral (100): spacing of the first reflections and density of the tail. |
| **DECAY** | How long the hall rings, in seconds until -60 dB at mid frequencies (0.4–20 s). Concert halls: 1.8–2.8 s. The lows ring ~1.3x longer, like a real hall. |
| **PRE-DELAY** | The gap before the hall answers (0–150 ms). More = the piano stays clear in front of a big space. |
| **TONE** | Dark (velvet seats, wood) .. bright (stone, glass): how fast the hall's highs fade. |
| **LUSH** | Slow movement inside the tail: every reflection path drifts gently, so the tail blooms like a chorus of the room instead of ringing still. 0 = still, 35 = natural air, 100 = dreamy. |
| **SHIMMER** | An octave-up glow grows out of the tail (each echo climbs an octave and fades): cinematic, angelic. 0 = off. |

## OUT
**VOLUME** (-36..+12 dB). Elegy leaves headroom: a mezzo-forte note peaks around -25 dBFS, a fortissimo chord around
-3 dBFS. The safety stage (NaN scrub, DC block, ceiling below 0 dBFS) is always on.

## TUNING (right panel)
Exactly as in Ivory. Pick a **SYSTEM**; only the settings that system needs are shown, and the scale it makes is
written below (in cents).

| System | What it is | Settings |
|---|---|---|
| **Equal steps (EDO)** | N equal steps per octave. 12 = normal; try 19, 22, 24, 31, 53. | STEPS, OCTAVE (1200 = normal; 1210 = stretched, shimmering; 1901.96 with 13 steps = Bohlen-Pierce) |
| **Just intonation** | Pure 5-limit ratios: chords on ROOT KEY ring beatless. | ROOT KEY |
| **Pythagorean / Meantone / Werckmeister III / Vallotti** | Historical tunings, every key with its own colour. | ROOT KEY |
| **Fits the piano's timbre** | Calculated from this grand's own overtones (STIFFNESS): the notes sit where intervals sound smoothest. High STIFFNESS gives strange, bell-like scales. | STEPS (max notes) |
| **Generator stack (MOS)** | Stack one interval (GENERATOR), fold into the OCTAVE. 701.96 c = Pythagorean, 696.58 = meantone; sweep it while holding a chord. | STEPS, GENERATOR, OCTAVE |
| **Harmonic / Subharmonic series** | Harmonics HARMONIC .. 2×HARMONIC. Set STIFFNESS 0 for perfectly fusing chords. | HARMONIC |
| **Slendro / Pelog / Bohlen-Pierce / Maqam Rast** | World scales. | ROOT KEY |
| **Scala file / .tun file** | **LOAD** a `.scl` (+ optional `.kbm`) or a `.tun`. **CLEAR FILES** forgets them. Saved in the FL project. | ROOT KEY |

**EXPORT** saves the tuning you hear as `<name>.scl` + `<name>.tun` (default folder `Documents/Partial/Elegy Tunings`).
Always there: **ROOT KEY** (keeps its normal pitch), **A4 =** (concert pitch), **BEND** (pitch-wheel range in
semitones), **KEYS** ("every key" or "white keys only"). Every tuning change glides ringing notes to their new pitch;
the sympathetic strings and soundboard voicing follow.

## KEY EDITOR (bottom)
Give any key any frequency. Click a key (you hear it), or play it with **FOLLOW MIDI** lit. Type into the box and press
Enter: `300` / `300 Hz` (exact), `+15c` / `-3.5c` (move by cents), `3/2` (ratio of A4), `auto` or empty (back to the
tuning). **-10 c / -1 c / +1 c / +10 c** nudge it by ear while it rings. **RESET KEY** / **RESET ALL KEYS** remove
hand-set frequencies. Hand-set keys are orange and always win. The dots above the keyboard show each key's offset
from 12-tone tuning (±100 c). Saved with the FL project.

## How it works (short)
- **Hammer:** at every key press the hammer's flight into the strings is simulated (a nonlinear felt spring
  F = K·x^p with hysteresis, against up to 256 string modes), so the force pulse, its length (≈4 ms in the bass,
  ≈2 ms at C4, <1 ms at the top) and the resulting overtone balance come out of physics, per velocity and per key.
- **Strings:** up to 128 inharmonic partials per key (f_n = n·f1·√(1+Bn²)), each partial exists once per string
  (1, 2 or 3). The strings are coupled through the bridge, solved exactly (Weinreich): this gives the fast-then-slow
  two-stage decay and the gentle beating. The bass also has "phantom partials" (the string's tension wobble), the
  growl of a real concert bass at forte.
- **Soundboard:** a generated, true-stereo body response (bass end and treble end of the bridge, to two mics),
  hundreds of wooden resonances, run through a zero-latency convolution; every key is voiced to it.
- **Hall:** 16-line feedback delay network with 3-band decay, slow modulation (LUSH) and octave shimmer.
- **Everything live:** voicing, sustain, unison, stiffness, tuning, hall: all glide on ringing notes.
