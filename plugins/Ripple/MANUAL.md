# Ripple — manual (v0.1.0)

**A bowl of water that holds the whole spectrum.** It is silent until something touches it. A MIDI note or a
click drops a pebble; soft rings spread out, bounce off the rim and run through each other, and **only what the
rings touch is heard**. Instrument (VST3, FL Studio first), code `Prtl` / `Rppl`.

## The bowl (left)

- **The pitch spiral.** Every frequency has its own place in the bowl: one turn per octave, so **every C sits on
  the same ray** (straight up, dashed line, labelled C1 to C9), pitch rises clockwise (C, C#, D... around the
  edge). Low notes are in the middle, high notes outside. So on the water a note's nearest neighbours are the
  **same note one octave up and down** (the next ring in / out), then the semitones next to it along the arm.
- **The dots on the spiral** are the semitones; they light up when the water there is moving (that is what you hear).
- **Colours:** cyan / white = crests, violet = troughs, dark = calm water (silent).
- **Glowing points** = keys being held (cyan) and your mouse finger (gold).

### Mouse
| Action | What happens |
|---|---|
| Click | Drops a pebble there (Shift + click = a soft pebble). Hover shows which note a spot is. |
| Hold | Keeps stirring the water there (as long as STIR is above 0), like holding a key. |
| Drag | Your finger moves through the water and leaves a wake. |
| Drag and let go while moving (a flick) | Sends a straight wave in that direction. Flick **outward along a ray** = one note ringing up through its octaves; flick **across** the arms = a sweep. |

### MIDI
Note on = a pebble at that note's place (velocity = how hard). Held key = STIR keeps rings coming. Sustain pedal
holds the stirring. Pitch bend (+-2 semitones) slides held notes along the spiral, live. 16 notes at once.

## Controls (all automatable; right-click any = FL's automation menu)

**THE WATER**
- **THICKNESS** (shown as ring time). Thin water (left, ~14 s): rings travel far and ring long. Honey (right,
  ~0.25 s): rings blur, don't travel far and die almost at once. Thicker also smooths the rings (softer).
- **SPEED** (shown as time to cross the bowl, 6 s .. 0.35 s). Slow = you hear a ring walk through the spectrum;
  fast = a quick whoosh and a shimmer of echoes.
- **WALLS**. 0 = the rim swallows the rings (**one single fading whoosh**). 100 = the rings bounce back and forth
  and interfere (**rippling bowl**). In a round bowl the rings come back together at the mirror point of where they
  started.

**THE BOWL** — ROUND / SQUARE / FLOWER / POND: the outline the rings bounce off (round focuses, square gives
straight hard echoes, flower scatters with five petals, pond is an irregular shore). Changing it while the bowl
rings morphs the outline over ~0.4 s (no click). High notes that would lie outside a smaller shape are moved
inward onto the shore.

**THE PEBBLES**
- **PEBBLE** size. Small = thin sharp rings (narrow, clearer pitches). Big = wide soft swells (broad, breathy).
- **STIR**. How strongly a held key / held mouse keeps tapping the water (= sustain). 0 = every note is only one pebble.

**THE SOUND**
- **TONE**. 0 = the water is made of white noise (breath, wind, surf). 100 = glass: one pure tone per semitone, the
  rings play them like a glass harmonica (left / right detuned 2.5 cents for a slow shimmer). Between = both.
- **BRIGHT**. 0 = soft (pink: every octave equally loud). Left = darker, right = brighter / airier.
- **SPACE**. How far away the **outer** part of the bowl sounds. The middle (low notes) stays close and dry; the
  further out (higher), the more it melts into a soft, long, slowly moving hall.
- **OUTPUT**. Final level (dB). The bar under the knobs is the output level.

**PRESETS** (top right): Still pond (defaults), Single whoosh, Glass bowl, Honey, Square tank, Flower fountain,
Night pond, Fast shimmer. Loading glides every control (OUTPUT stays).

## How it works (short)
- **Water:** a 128 x 128 damped wave simulation (2D wave equation). A pebble is a soft splash with zero net volume
  pushed in over 15 ms (soft attack). THICKNESS = loss per step + viscosity; WALLS = how much an absorbing band
  inside the rim damps the rings; the shape = which cells are wall.
- **Sound:** every ~5 ms the loudness of the water is read along the spiral. NOISE: each of 1024 frequency bins gets
  that loudness (with a pink tilt), a random phase, inverse FFT, overlap-add = white noise filtered by the water
  (left / right independent). GLASS: 112 sines (C1 .. ~C10), each as loud as the water at its note.
- **Space:** the outer part is sent into an 8-line modulated hall; a gentle leveller and a soft knee keep big splashes
  in check; the shared safety stage (NaN scrub, DC block, limiter, hard ceiling) is last and never bypassable.

## Ideas for later (not in v0.1)
Glass with other tunings (N-EDO, Seed's scales), samples in the water, RAIN (pebbles falling by themselves),
drawing your own bowl shape, per-note colours.
