# Nebula — manual (v0.2.0)

An **instrument** (a sampler). Drop in a sample and it glows on a **pitch spiral** as it plays. You change the sound
by working on that picture: **paint** on the spiral (stretch / brighten / erase pitches), drop **gravity wells** that
pull pitches onto a note or push them away, draw a **speed curve** on the ring around it (e.g. 0.25x at the start,
rising to 2x at the end), pick the part of the sample that plays (START / END), grab the playhead to scrub, and press
**GROW** to breed variations. Every change is heard at once, also on notes you are
already holding.

Built from the user's wishes (2026-12-20): Paulstretch's endless stretching but intuitive and without its old flaws
(it was offline, one knob in a dialog, and washed every drum away), Harmor-like happy accidents, Synplant-like organic
breeding, a new way to see sound (the spiral) where the picture itself drives the sound, few settings, a core to grow
from.

**How it plays:** load it as an instrument in the channel rack. **C4 plays the sample at its own pitch**; other keys
transpose it (without changing its speed). PLAY in the panel holds C4 for you. Every note starts at START (the
beginning, unless you moved it). Up to 8 notes at once.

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
  sits on the spiral, brighter = louder, fading out slowly. Its **colour tells what acts on that pitch**: gold = BRIGHT
  paint, violet = STRETCH paint; plain blue-white = untouched. More CLOUD = bigger, softer, mistier dots. The faint blue dots underneath are the sample's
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
  smear softly (unchanged since v0.1). Wipe the paint and the band **rushes forward** to catch up with the rest (a fast-forward smear).
- **BRIGHT** (gold): painted pitches get louder (up to about +10 dB) and **sparkle**: a soft copy one octave up.
- **ERASE** (dark with a red edge): painted pitches fade out; full paint = gone.

Bright and erase act on the pitch you see (what comes out), so they stay put when you play other keys. Stretch acts on
the sample's own content at the pitch you see.

### Gravity wells (tools PULL / PUSH)
Pick PULL or PUSH and **click on the spiral** to drop a well there (up to 4). Wells always stay inside the spiral.
- A **PULL well** (cyan, dark core, rings moving inwards) bends every **tone** under its glow towards **the note on
  its ray** (the thin line from the centre through the well), in each octave it touches. At 100 % force, the tones
  under the glow **land on that note**, and that note **blooms** a little (up to +3.5 dB). Several pull wells together
  bend each tone to the **nearest** of their notes: put wells on C, E and G and any sound is pulled into a C major chord.
- A **PUSH well** (magenta, bright core, rings moving outwards) is a **lens**: tones near its note are bent **away**
  from it (up to 1.2 semitones for a big well, less for a small one), smoothly, without tearing anything apart, and the
  note itself is **dimmed** (up to -16 dB): a hole opens in the sound at that note.
- **What you see is what happens:** thin **streaks along the spiral** show where pitches are bent to (cyan = by a pull,
  magenta = by a push; the bright tip is where they land), and the spiral goes **dark** where a push dims its note.
- **New in v0.2, cleaner:** only clear **tones** are bent. Breath, noise and the hiss of drums stay where they are
  (a peak has to stand out of its neighbourhood to count as a tone), so wells no longer turn noise into chirping
  garbage. And notes **glide** into a well (~0.25 s) when you drop or move it, instead of jumping.
- **Drag** a well to move it (notes follow it, gliding). **Wheel** over a well = force. **Shift + wheel** = size (how
  far it reaches). **Double-click** = remove. **Right-click** = flip pull / push, remove, or FL automation for its
  position, force and size.
- Where the well sits matters twice: its **angle** picks the note, its **distance from the centre** picks the octaves
  it reaches (a well between two turns acts on both).
- **DRIFT** (knob) brings the wells to life: each one sways slowly around where you put it (up to a semitone around the
  circle and a little in and out), each at its own pace, so the tones it bends wander with it. You see the well move;
  a small ring marks its home.

### The time ring (START / END, scrub, speed curve)
The band around the spiral is the **whole sample**: it starts at 12 o'clock and runs clockwise. The soft blue shape is
the sample's loudness; the **white dots** are the playing notes (their position in the sample, with short tails).

- **START / END** (the two mint bars across the ring, with little flags pointing into the played part): drag them along
  the ring to choose **which part of the sample plays**. The part outside is veiled. Notes begin at START; with LOOP on
  they wrap from END back to START, with LOOP off they fade out after END. Use it to cut a long sample down, to loop one
  bar or one word, or to skip silence at the end (a sample that "ends at a quarter turn" just has silence after that).
  Double-click a bar = back to 0 % / 100 %. Right-click = FL automation (both are automatable, also live).
- **Scrub:** **grab a playing dot** (or **Shift + drag** anywhere on the ring) and the notes follow your hand through the
  sample: time moves, pitch stays. Let go and playback goes on from there. If nothing is playing, grabbing the ring
  plays C4 while you hold it.
- **The mint line is the speed curve**: the dotted circle in the middle of the band = 1x, the outer edge = 4x
  (faster), the inner edge = 0.25x (slower). **Drag on the ring** to draw it. **Right-click** = ready-made shapes,
  fitted between START and END: *Flat*, *Slow -> fast* (0.25x at START rising to 2x at END), *Fast -> slow*, *Swell*,
  *Breathing* (3 waves), *Stutter* (steps), *Random*. **Double-click** the ring = flat again.

Speed never changes the pitch. The curve multiplies SPEED, and the CURVE knob sets how much of it applies.

### Variations (GROW)
- **GROW** breeds **4 variations** of what you hear now: the wells wander, change strength or appear / vanish (always
  inside the spiral), the paint slides in pitch and gains new blobs, CLOUD, SPEED and DRIFT move, the speed curve
  bends. They appear as **seeds A, B, C, D in the four corners** of the field (each shows its wells).
- **Click a seed** = switch to it. Everything **glides** there (play a note and click through the seeds to compare).
  The seed you are on is lit and ringed.
- **The seeds are stable, like presets** (new in v0.2): clicking the seed you are on does nothing, and whatever you
  change while on a seed **stays with that seed**: go A -> C -> A and you get your A back, with your changes.
- **ORIGIN** = back to the sound the seeds grew from (it remembers your changes too).
- **GROW again** = breed 4 new seeds from where you are now (the old seeds are replaced).
- **WILD** = how far the seeds wander (low = small variations, high = surprises). Each seed is a bit wilder than the
  one before (A closest, D furthest).

## The panel

| Control | Range | What it does |
|---|---|---|
| LOAD | | Pick a sample (wav, aiff, flac, ogg, mp3; up to 60 s, mono or stereo). Or drag a file onto Nebula. Until then a built-in sound plays. |
| PLAY | | Holds C4 (original pitch) without a keyboard; click again to let go. |
| LOOP | on / off | On: the sample wraps around and plays as long as you hold the key. Off: it plays once and fades (a frozen STRETCH band keeps sounding while held). |
| SPEED | 0 - 4x (1x) | Playback speed, pitch unchanged. **0 = frozen** on the spot (keeps sounding). |
| CURVE | 0 - 100 % (100) | How much of the drawn speed curve applies. |
| CLOUD | 0 - 100 % (0) | Fades from the **clear** sound (tones stay clean when slowed down, drums keep their punch) into a **Paulstretch cloud** (v0.2): the sample heard through long 1/3-second windows with brand-new random phases every 85 ms, so every tone becomes a smooth, wide, endless shimmer (and drums melt into it). 100 % with a slow SPEED, or SPEED 0 (frozen), = the classic endless-stretch texture. Paint and wells act on the cloud too. In between, both are heard together. |
| TUNE | -24 .. +24 st (0) | Transpose (on top of the key you play). Glides on held notes. |
| PAINT | 0 - 100 % (100) | How strongly all the paint acts (0 = as if nothing was painted). Automate it to fade the painting in and out. |
| RELEASE | 0.01 - 8 s (0.4) | Fade after you let go of a key. |
| DRIFT | 0 - 100 % (0) | The wells sway slowly around where you put them (up to a semitone around the circle), so what they bend wanders: a slow, organic wobble. 0 = still. |
| WILD | 0 - 100 % (40) | GROW: how different the seeds are. |
| START / END | 0 - 100 % (0 / 100) | On the time ring (no knob): the part of the sample that plays. Automatable. |
| VOLUME | -24 .. +12 dB (0) | Output level. |

The help box at the bottom explains whatever the mouse is over (including the note and frequency under the pointer).

## How it works (for the curious)

- **Loading** analyses the sample twice. (1) Frames of 4096 samples every 1024 (Hann window): magnitude + phase per
  frequency bin, and the moments where transients start. (2) For the cloud: frames of 16384 samples (~1/3 s) every
  4096, magnitudes only. Frames hanging over the start or end of the sample are levelled up for the silence they
  cover, so the cloud starts and loops at full level.
- **The clear sound** is a **phase vocoder** per note that reads those frames at its own moving position and
  resynthesises them. Tones stay clean when slowed down because each spectral peak's phase advances by its true
  frequency and the bins around it stay locked to it ("identity phase locking", Laroche & Dolson). At transients the
  phases are reset to the original ones, so drums stay sharp at slow speeds. At speed 1 with nothing painted, Nebula
  outputs the sample exactly (checked to -97 dB), only 2048 samples (43 ms at 48 kHz) later; that delay is reported to
  FL, which compensates it for notes from the piano roll.
- **The cloud** is Paulstretch: long frames, magnitudes only, fresh random phases each frame. The long window is
  what makes it smooth: every partial stays a narrow line (checked: a 440 Hz tone keeps 100 % of its energy within
  15 Hz) instead of smearing into noise. CLOUD cross-fades the two (equal power: the level stays the same).
- **Pitch** (keys, TUNE, wells) moves each peak with its whole neighbourhood to the new frequency, keeping the exact
  frequency in the phase; in the cloud each bin's energy moves to its new place. Wells act on the pitch that comes out
  (absolute positions on the spiral) and bend a peak only as much as it is a tone (how far it stands above its
  neighbours: ~18 dB for a pure tone, 6-9 dB for noise). Their bend glides (~0.25 s).
- **STRETCH paint** gives every frequency bin its own delay behind the play position; painted bins fall behind
  (100 % = stop), unpainted ones spring back.
- Output passes the shared **safety stage** (NaN guard, DC filter, limiter at -2 dBFS, ceiling -1 dBFS), always.
- **CPU (v0.2):** Nebula now has its own fast FFT (SSE) and does both channels in one transform. On the Linux test
  machine: one plain note ~0.5 % of one core, 8 notes ~2.5-4.5 %, 8 notes at CLOUD 100 ~3.6 %, 8 notes with CLOUD 40
  + stretch paint + a well ~9.5 % (v0.1: ~12 % for that, ~1.5 % per plain note). The field is drawn at 30 frames per
  second while something moves and 12 when idle, ~4-5 ms per frame (v0.1 redrew far more every frame).

## Known limits (v0.2.0)
- The first 21 ms of each note reach 83-100 % of full level (the frame "before the start" can't exist). Inaudible on
  most material. The cloud's first ~100 ms are a little softer when a LOOP starts (it fades in from the loop's end).
- A single pure tone in a frozen cloud wavers a little in level (that is how Paulstretch works; on real material it
  averages out to a steady shimmer: checked within 5 dB over quarter seconds).
- The sample file is remembered by its path (like Strand): moving / renaming it loses it (the built-in sound plays
  and the panel says so).
- Seeds from GROW are not saved with the project (the sound you picked is).
