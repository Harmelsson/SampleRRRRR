# Ripple — manual (v0.2.0)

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
With NOTES = Held notes (the default) the chord you play also decides which pitches the water may sound (below).

## Controls (all automatable; right-click any = FL's automation menu)

**THE WATER**
- **THICKNESS** (shown as ring time). Thin water (left, ~14 s): rings travel far and ring long. Honey (right,
  ~0.25 s): rings blur, don't travel far and die almost at once. Thicker also smooths the rings (softer).
- **SPEED** (shown as time to cross the bowl, 6 s .. 0.35 s). Slow = you hear a ring walk through the spectrum;
  fast = a quick whoosh and a shimmer of echoes. (Loudness is compensated: fast water is not quieter.)
- **WALLS**. 0 = the rim swallows the rings (**one single fading whoosh**). 100 = the rings bounce back and forth
  and interfere (**rippling bowl**). In a round bowl the rings come back together at the mirror point of where they
  started.
- **SWIRL** (new in 0.2). The spiral of notes slowly turns under the water (right = clockwise, left = the other
  way, up to a quarter turn per second). The rings stay where they are, so every ring slowly changes pitch: a
  sound that glides and drifts like a galaxy turning. Held keys and their pebbles turn with the spiral.

**THE BOWL** — ROUND / SQUARE / FLOWER / POND: the outline the rings bounce off (round focuses, square gives
straight hard echoes, flower scatters with five petals, pond is an irregular shore). Changing it while the bowl
rings morphs the outline over ~0.4 s (no click). High notes that would lie outside a smaller shape are moved
inward onto the shore.
- **FREEZE** (new in 0.2, button). Time stands still: the water stops exactly as it is and keeps sounding that
  chord forever (an icy sheet covers the bowl). Pebbles dropped into frozen water become still, bright spots
  (= notes added to the frozen chord). Press again: the water thaws, moves on and fades as usual.

**THE NOTES** (new in 0.2) — which pitches the water may sound:
- **ALL NOTES**: every semitone (the whole spectrum, like v0.1).
- **HELD NOTES** (default): only the pitch classes of the chord you play (in every octave). The rings still run
  through the whole bowl, but only the chord's notes light up: an organ / choir of your chord, never a cluster.
  The chord is remembered after you let go, until you play a new chord after silence. Changing chord crossfades
  in ~0.1 s. A mouse click "plays" the note under it; dragging adds the notes you cross.
- **HELD + FIFTHS**: the same, plus the fifth above every held note (open, organ-like).

**THE PEBBLES**
- **PEBBLE** size. Small = thin sharp rings (narrow, clearer pitches). Big = wide soft swells (broad, breathy).
- **STIR**. How strongly a held key / held mouse keeps tapping the water (= sustain). 0 = every note is only one pebble.
- **RAIN** (new in 0.2). Pebbles fall by themselves on the notes you hold (same notes, random octaves two down to
  two up, random strength), up to ~14 drops a second. Nothing held = no rain. Holding the mouse: drops fall around it.
- **BRIGHT**. 0 = soft (pink: every octave equally loud). Left = darker, right = brighter / airier (shimmer).

**THE SOUND**
- **TONE**. 0 = the water is made of white noise (breath, wind, surf). 100 = glass: one pure tone per semitone, the
  rings play them like a glass harmonica (left / right detuned 2.5 cents for a slow shimmer). Between = the noise
  narrows into whistling bands that turn into tones.
- **ORGAN** (new in 0.2). Gives the glass tones overtones like organ stops (octave, fifth above it, two octaves,
  third): 0 = pure glass, 100 = full organ. Only affects the tonal part (TONE above ~30).
- **HALO** (new in 0.2). Every sounding note also sends its octave and double octave into the hall only: a
  shimmering halo above the sound, far away, never in the dry sound.
- **SPACE**. How far away the sound is. Everything gets some hall; the **outer** part of the bowl (higher notes)
  much more, so the middle stays close and the edge melts into a soft, long, slowly moving hall (2.5 .. 8.5 s).
- **OUTPUT**. Final level (dB). The bar next to it is the output level.

**PRESETS** (top right): Mystic organ (defaults), Deep bass organ, Cathedral glass, Rain on the chord, Swirling
galaxy, Breathing air (noise), Whistling wind, Single whoosh, Honey, Square tank, Flower fountain, Night pond,
Fast shimmer, The whole spectrum (v0.1 style). Loading glides every control (OUTPUT stays).

## How it works (short)
- **Water:** a 160 x 160 damped wave simulation (2D wave equation). A pebble is a soft splash with zero net volume
  pushed in over 15 ms (soft attack). THICKNESS = loss per step + viscosity; WALLS = how much an absorbing band
  inside the rim damps the rings; the shape = which cells are wall. More, smaller steps are taken whenever thick or
  fast water would otherwise become unstable.
- **Sound:** every ~5 ms the loudness of the water is read along the spiral (5 points around each semitone).
  NOISE: one band-pass filter per semitone (108 of them, C1 .. B9) on white noise, as loud as the water there;
  TONE narrows the bands (Q 4 .. 150). GLASS: one tone per semitone (+ ORGAN overtones), left / right detuned.
  Each note is panned by where it sits in the bowl (left half = left).
- **Space and level:** an 8-line slowly modulated hall with 30 ms pre-delay; a 30 Hz high-pass; a gentle
  compressor; a 1.5 ms look-ahead limiter (so peaks never hit the safety stage's hard limiter = no crackle; the
  host compensates the 1.5 ms); the shared safety stage (NaN scrub, DC block, limiter, hard ceiling) is last and
  never bypassable.

## Ideas for later
Glass with other tunings (N-EDO, Seed's scales), samples in the water, drawing your own bowl shape, per-note
colours, a "moon" that pulls the water (tides).
