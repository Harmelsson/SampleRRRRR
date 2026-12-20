# Nebula — manual (v0.1.0)

An **instrument** (a sampler). Drop in a sample and it glows on a **pitch spiral** as it plays. You change the sound
by working on that picture: **paint** on the spiral (stretch / brighten / erase pitches), drop **gravity wells** that
pull pitches onto a note or push them away, draw a **speed curve** on the ring around it (e.g. 0.25x at the start,
rising to 2x at the end) and press **GROW** to breed variations. Every change is heard at once, also on notes you are
already holding.

Built from the user's wishes (2026-12-20): Paulstretch's endless stretching but intuitive and without its old flaws
(it was offline, one knob in a dialog, and washed every drum away), Harmor-like happy accidents, Synplant-like organic
breeding, a new way to see sound (the spiral) where the picture itself drives the sound, few settings, a core to grow
from.

**How it plays:** load it as an instrument in the channel rack. **C4 plays the sample at its own pitch**; other keys
transpose it (without changing its speed). PLAY in the panel holds C4 for you. The sample starts from the beginning on
every note. Up to 8 notes at once.

**Right-click = FL Studio automation**: right-click any knob, the LOOP box, or a well (then pick which of its
parameters) and FL's own menu opens (*Create automation clip*, *Link to controller...*). Everything that is a knob or a
well is automatable.

## The field

### The spiral (pitch)
- One turn of the spiral = **one octave**. Low notes are near the centre, high notes outside (C0 = 16 Hz in the
  middle, C10 = 16.7 kHz at the outer end).
- The **angle is the note**: every C sits at 12 o'clock, every F# at 6 o'clock. The note names are written around
  the spiral; the same note in every octave lies on one ray from the centre. The little "C1 ... C9" labels mark where
  each octave starts.
- **The glow** is the sound coming out of Nebula right now (after everything below): each pitch lights up where it
  sits on the spiral, brighter = louder, with short fading trails. The faint blue dots underneath are the sample's
  average spectrum (where there is something to paint on).
- The dust drifts along the spiral and gets sucked into / blown out of the wells (only a picture).

### Painting (tools STRETCH / BRIGHT / ERASE)
Pick a brush in the panel, then **left-drag on the spiral**. Painting builds up the longer you stay on a spot.
**Right-drag wipes paint** (of any kind). **Mouse wheel = brush size** (the circle around the pointer). The brush
paints whatever part of the spiral lies under it, so a big brush also covers the same notes on the neighbouring turns
(= in nearby octaves). Paint is drawn as glowing ribbons along the spiral. CLEAR PAINT removes all of it.

- **STRETCH** (violet): the painted pitches **lag behind** the rest of the sample. A little paint = that band trails
  behind like an echo of itself; full paint = the band is **frozen** at the moment it was painted while everything
  else moves on (and it keeps sounding while you hold the key, even after the sample ended). Stretched bands also
  smear into a cloud. Wipe the paint and the band **rushes forward** to catch up with the rest (a fast-forward smear).
- **BRIGHT** (gold): painted pitches get louder (up to about +10 dB) and **sparkle**: a soft copy one octave up.
- **ERASE** (dark with a red edge): painted pitches fade out; full paint = gone.

Bright and erase act on the pitch you see (what comes out), so they stay put when you play other keys. Stretch acts on
the sample's own content at the pitch you see.

### Gravity wells (tools PULL / PUSH)
Pick PULL or PUSH and **click on the spiral** to drop a well there (up to 4).
- A **PULL well** (cyan, dark core, rings moving inwards) pulls every pitch under its glow towards **the note on its
  ray** (the thin line from the centre through the well), in each octave it touches. At 100 % force, everything under
  the glow **snaps onto that note**. Several pull wells together snap each pitch to the **nearest** of their notes: put
  wells on C, E and G and any sound is pulled into a C major chord.
- A **PUSH well** (magenta, bright core, rings moving outwards) pushes pitches **away** from its note: a gap of up to
  2 semitones opens there; a tone right on it is thrown to one side.
- **Drag** a well to move it (it glides there, you hear it move). **Wheel** over a well = force. **Shift + wheel** =
  size (how far it reaches). **Double-click** = remove. **Right-click** = flip pull / push, remove, or FL automation
  for its position, force and size.
- Where the well sits matters twice: its **angle** picks the note, its **distance from the centre** picks the octaves
  it reaches (a well between two turns acts on both).

### The time ring (speed curve)
The band around the spiral is the **sample's timeline**: it starts at 12 o'clock (the little triangle) and runs
clockwise. The soft blue shape is the sample's loudness; the **white dots** are the playing notes (their position in
the sample, with short tails).

The **mint line is the speed curve**: the dotted circle in the middle of the band = 1x, the outer edge = 4x (faster),
the inner edge = 0.25x (slower). **Drag on the ring** to draw it. **Right-click** = ready-made shapes:
- *Flat* (1x everywhere), *Slow -> fast* (0.25x at the start rising to 2x at the end), *Fast -> slow*, *Swell*
  (slow - fast - slow), *Breathing* (3 waves), *Stutter* (steps), *Random*.
- **Double-click** the ring = flat again.

Speed never changes the pitch. The curve multiplies SPEED, and the CURVE knob sets how much of it applies.

### Variations (GROW)
- **GROW** breeds **4 children** of what you hear now: the wells drift, change strength or appear / vanish, the
  paint slides in pitch and gains new blobs, CLOUD and SPEED move, the speed curve bends. They appear as **glowing
  seeds in the four corners** of the field (each shows its wells).
- **Click a seed** = switch to that child. Everything **glides** there (play a note and click through the seeds to
  compare). The seed you are on is lit.
- **GROW again** = breed from the child you picked (a family tree, one generation at a time).
- **BACK** = return to the parent (the sound before the last GROW).
- **WILD** = how far the children wander (low = small variations, high = surprises). Each of the 4 children is a bit
  wilder than the one before (seed 1 closest, seed 4 furthest).

## The panel

| Control | Range | What it does |
|---|---|---|
| LOAD | | Pick a sample (wav, aiff, flac, ogg, mp3; up to 60 s, mono or stereo). Or drag a file onto Nebula. Until then a built-in sound plays. |
| PLAY | | Holds C4 (original pitch) without a keyboard; click again to let go. |
| LOOP | on / off | On: the sample wraps around and plays as long as you hold the key. Off: it plays once and fades (a frozen STRETCH band keeps sounding while held). |
| SPEED | 0 - 4x (1x) | Playback speed, pitch unchanged. **0 = frozen** on the spot (keeps sounding). |
| CURVE | 0 - 100 % (100) | How much of the drawn speed curve applies. |
| CLOUD | 0 - 100 % (0) | 0 = **clear**: tones stay clean when slowed down, drums keep their punch. Up = the sound dissolves into a shimmering, wide **cloud** (phases scrambled, spectrum smoothed over up to ~2.5 s). 100 % with a slow SPEED = the classic endless-stretch texture. |
| TUNE | -24 .. +24 st (0) | Transpose (on top of the key you play). Glides on held notes. |
| PAINT | 0 - 100 % (100) | How strongly all the paint acts (0 = as if nothing was painted). Automate it to fade the painting in and out. |
| RELEASE | 0.01 - 8 s (0.4) | Fade after you let go of a key. |
| WILD | 0 - 100 % (40) | GROW: how different the children are. |
| VOLUME | -24 .. +12 dB (0) | Output level. |

The help box at the bottom explains whatever the mouse is over (including the note and frequency under the pointer).

## How it works (for the curious)

- **Loading** analyses the sample once into a short-time spectrum: frames of 4096 samples every 1024 samples (Hann
  window), magnitude + phase per frequency bin, and the moments where transients start.
- **Playback** is a **phase vocoder** per note that reads those frames at its own moving position and resynthesises
  them. Tones stay clean when slowed down because each spectral peak's phase advances by its true frequency and the
  bins around it stay locked to it ("identity phase locking", Laroche & Dolson). At transients the phases are reset
  to the original ones, so drums stay sharp at slow speeds. At speed 1 with nothing painted, Nebula outputs the
  sample exactly (checked to -90 dB), only 2048 samples (43 ms at 48 kHz) later; that delay is reported to FL, which
  compensates it for notes from the piano roll.
- **CLOUD** randomises the phases (fully random at 100 % = Paulstretch's trick) and smooths each bin's level over time.
- **Pitch** (keys, TUNE, wells) moves each peak with its whole neighbourhood to the new frequency, keeping the exact
  frequency in the phase. Wells act on the pitch that comes out (absolute positions on the spiral).
- **STRETCH paint** gives every frequency bin its own delay behind the play position; painted bins fall behind
  (100 % = stop), unpainted ones spring back.
- Output passes the shared **safety stage** (NaN guard, DC filter, limiter at -2 dBFS, ceiling -1 dBFS), always.
- CPU: 8 notes with cloud, stretch paint and a well ~12 % of one core (Linux test machine).

## Known limits (v0.1.0)
- The first 21 ms of each note reach 83-100 % of full level (the frame "before the start" can't exist). Inaudible on
  most material.
- The sample file is remembered by its path (like Strand): moving / renaming it loses it (the built-in sound plays
  and the panel says so).
- Children from GROW are not saved with the project (the sound you picked is).
