# Seed manual (v0.8.1)

Every control in Seed, what it does, and how it works underneath. Written so it can be walked through
in a voice tutorial, top of the window to the bottom. Hover any control in the plugin for a short version
of the same text; middle-click (or Alt+click) any control to put it back to its default.

---

**Right-click = FL Studio automation** (new 2026-12-17): right-click any number box, switch or choice, an envelope corner, an EQ node or an FX pick box and FL's own menu for that parameter opens: *Create automation clip*, *Link to controller...*, *Edit events* and so on, without going through "Multilink to controllers". Where the control already had its own right-click items (remove a modulator...), those come first and FL's items follow under the "FL Studio" header. Works in the VST3 version (other DAWs that offer a parameter menu show theirs); without one, right-click does what it did before.

## 1. The idea in one paragraph

A normal synth tone is built from **partials** (overtones) at 1, 2, 3, 4... times the played frequency.
Seed bends that series with one number, the **seed**: partial *n* sits at *n^log2(seed)* times the
fundamental. Seed 2 = the ordinary series (a soft saw). Seed 2.5 stretches every partial wider and makes
the "octave" (where partial 2 lands) a 2.5:1 interval. Then Seed's **calculator** works out which notes
sound smooth with that timbre (the dips of a *dissonance curve*, Sethares' method, copied from ArtHar),
and the keyboard plays **those notes**. So one number changes the timbre and the scale together, and
everything stays live: move the seed while you hold a chord and the chord slides with it.

The window has two halves that never mix: the **Calculator** decides *where* partials and notes are;
the **Synth** decides *how it sounds*. Presets can load either half on its own.

## 2. Window map

```
 header      Seed · presets (< name > Save as..., Load: All/Tuning/Sound, Init) · window size · version
 CALCULATOR  fundamental, seed, partials, rolloff, scale method (+ its settings), locks, Reset edits, Dice tuning,
             Import / Export .scl, Fit seed, info line
 plots       dissonance curve (left top), partials (left bottom), Scale table (right top), Partials table (right bottom)
 SYNTH       tabs: Keys & pitch | Envelope | Timbre | FX      + Dice page / Mutate page / Reset page
 KEYS        piano strip: which scale note each key plays, lights while played (new in v0.8)
 MODULATORS  right column: the selected modulator's curve editor, then 8 modulator rows with their links
```

## 3. How to change numbers (every number box)

- **Drag a digit** up/down: that digit changes (drag the hundreds digit for big moves, a decimal for fine ones).
  Shift = slower.
- **Mouse wheel** over a digit: one step of that digit.
- **Double-click**: type a value. **Middle-click** or **Alt+click**: back to the default.
- A box with a modulator on it shows the modulator numbers (`~1 3`) and an orange bar for where the
  modulation pushes it right now. Right-click it to remove a modulator, or for FL's automation menu (automation clip, link to controller).

---

## 4. Header

| Control | What it does |
|---|---|
| **<  name  >** | Step through your presets; click the name for the full list (and "open folder"). |
| **Save as...** | Type a name, Enter. Saves to `Documents/Partial-VSTs/Seed Presets/*.seedpreset`. |
| **Load: All / Tuning / Sound** | Click to cycle. Decides what loading a preset replaces. *Tuning* = only the calculator half (seed, partials, scale, edits, locks, imported scale). *Sound* = only the synth half. So: keep a tuning, flip through sounds, or the other way round. |
| **Init** | Everything back to a fresh Seed (also unlocks the locks and removes all modulator links). |
| **-  100%  +** | Window size, 25-200 %. Click the percentage for a list. Remembered between sessions. |
| version line | `v0.8.1 · build N · abc1234`. N must match `BUILD.txt` from the zip, otherwise FL loaded an old copy. |

---

## 5. Calculator

| Control | Range | What it does / how it works |
|---|---|---|
| **Fundamental (Hz)** | 20-2000, default 261.63 (C4) | The pitch of the unison (what the Base key plays). The curve is calculated at this real pitch because roughness depends on Hz: the same intervals are rougher low down. |
| **Seed** | 0.5-4, default 2 | The stretch. 2 = normal harmonics and a 2:1 octave. Above 2: wider partials, bigger "octave", bell-like. Below 2: squeezed. 1 = every partial on one pitch. Below 1 = undertones (partials go *down*). |
| **Partials** | 1-64, default 16 | How many partials make up the tone (also how many the curve uses). |
| **Rolloff** | 0-3, default 1 | Loudness of partial *n* = 1/n^rolloff. 1 = saw-like, 0 = all equal (harsh), 3 = dull, almost a sine. |
| **Scale method** | see below | How the notes are found. |
| **Min dip (%)** | 0-50 (Dissonance only) | Curve dips shallower than this are not kept as notes. Lower = more notes. |
| **Tolerance (c)** | 0.5-30 (Consonance only) | How close two partials must be (cents) to count as the same pitch. |
| **Min shared** | 1-8 (Consonance only) | How many partials two notes must share to be kept. |
| **Steps** | 1-120 (EDO / Seed-EDO only) | How many equal steps the period is cut into. |

**Scale methods**
- **Dissonance**: draws the roughness curve of your timbre against itself across one period; every dip is a
  note. The curve picture shows it; the deeper the dip, the stronger the note.
- **Consonance**: keeps intervals where the two notes share partials (ArtHar's consonance search). Good for
  chord-machine scales where every pair fuses.
- **Imported**: the notes of a Scala `.scl` file (use *Import .scl*). Your partials stay yours; the curve
  shows how rough your timbre is on those notes.
- **EDO**: N equal steps of 1200 cents. EDO 12 with Fundamental C4 and Base key C4 = a normal piano.
- **Seed-EDO**: N equal steps of the seed's own "octave" (seed 2.5, 12 steps = a stretched 12-tone scale).

**Buttons**
| Button | What it does |
|---|---|
| **Lock partials** | Freezes the partial series (seed stretch, rolloff, count) as it is now. The seed then only moves the scale/period; the timbre stays. Hand edits still work. Unlocking asks first. |
| **Lock scale** | Freezes the scale's notes. Change seed, partials or method: the notes stay, the curve keeps updating so you can see them against the new timbre. Unlocking asks first (the notes will change). |
| **Reset edits** | Removes every hand edit on notes and partials, the Scale ticks, and modulators aimed at calculator values. The main settings stay. |
| **Dice tuning** | Random calculator settings (never touches the locks). |
| **Import .scl** | Load any Scala scale (switches the method to Imported). Saved with the project and presets. |
| **Export .scl** | Saves what the keyboard plays now (edits included, switched-off notes left out) plus a `.kbm` keyboard map (key 60 = unison at the Fundamental), for other synths. |
| **Fit seed** | Searches the seed whose partials put the current scale's notes into dissonance valleys ("which timbre fits this scale?"). 12-EDO gives 2.000, Bohlen-Pierce gives 3.000. |

The **info line** under the row shows the stretch factor, the "octave" in cents, how many notes were found and
how many voices play (or the imported scale's name, or the EDO step size). Messages from the Scala buttons show
there for a few seconds.

### Plots and tables (all editable; orange = changed by hand)

| Where | Mouse |
|---|---|
| **Dissonance curve** (notes = squares with guide lines; triangles = where keys sit) | Drag a note sideways = move it. Double-click empty space = add a custom note (8 slots). Right-click = switch a note off/on. Middle-click = back home. Played notes light up. |
| **Partials plot** | Drag up/down = loudness, sideways = move in pitch (the axis locks after a few pixels). Double-click = add a custom partial (8 slots). Right-click = mute/unmute. Middle-click = remove the edit. |
| **Scale table** | Click the square = note on/off. Middle-click = reset. Columns: note (degree number), cents above the unison, ratio, Hz, strength (dip depth). Wheel scrolls. |
| **Partials table** | The *Scale* tick: ticked partials shape the scale (the curve), unticked ones are sound only (drawn dotted). Seed partials start ticked, hand-added ones unticked. |

Every one of these edits is a host parameter (FL can automate them): `Note N on`, `Note N move`,
`Custom note K cents`, `Partial N level edit`, `Partial N shift edit`, `Partial N in scale`, ...

---

## 6. Synth tabs

The buttons right of the tabs act on the **open tab only**: **Dice page** (random), **Mutate page** (a nudge),
**Reset page** (defaults).

### Keys & pitch
| Control | What it does |
|---|---|
| **Base key** | The MIDI key that plays the unison (default C4). Keys above climb through the scale's notes in order, keys below go down, wrapping every period. The keyboard strip shows the result. |
| **Life (%)** | Loudness follows each note's strength (how deep its dip is). 0 % = all notes equal. While you hold keys and move the seed, notes fade in and out as their valleys appear and vanish. |
| **Glide (ms)** | How long a held note takes to slide to its new pitch when the scale or seed changes under it. |
| **Velocity (%)** | How much key velocity changes loudness (100 % = velocity squared, 0 % = all equal). |
| **Gain (dB)** | Output level (before the always-on safety limiter). |
| **Pitch shift (c)** | Transposes everything, in cents (100 c = a semitone), ±2400. |
| **Freq shift (Hz)** | Adds the same number of Hz to every partial, ±1000. Breaks the harmonic relationship: metallic, ring-mod-like. |
| **Bend range (st)** | How far the pitch wheel bends, in semitones (0 = off). |
| **Chord size / Chord step** | One key plays this many notes, *step* keys apart. Keys are scale notes, so this stacks the scale's own notes. |
| **Drone / Drone note** | Holds a note without MIDI (handy while tweaking). |

### Envelope
Drag the hollow corners in the picture or use the boxes. **Attack**, **Decay**, **Release** go down to 0 ms
with two decimals; **Sustain** in %. Sustain 0 = plucks that end by themselves. Release fades all the way to
silence (never cut off). Everything is live on held notes.

### Timbre
| Control | What it does |
|---|---|
| **Tilt (dB/oct)** | Brighter (+) or darker (-): each octave up gets this much louder/quieter. |
| **Odd/Even (%)** | + keeps odd partials (hollow, clarinet-like), - keeps even ones. |
| **Stereo spread (%)** | Spreads the partials across left/right, each at a fixed place. |
| **Shimmer (%) / rate** | Each partial pulses in loudness on its own (a per-partial tremolo, not a reverb). Rate in Hz or synced to the tempo. |
| **Formant (Hz / dB / oct)** | A fixed vowel-like bump: partials near that frequency get louder (or quieter), whatever note plays. |
| **Wander (c) / rate** | CHAOS: every partial drifts in pitch on its own random path, up to this many cents. |
| **Scramble (%)** | CHAOS: partials swap loudness with each other. |

**Hz or BPM** (Shimmer, Wander, delay time, modulator rates): the Hz|BPM switch swaps the box for a scrollable
division: 1/64 ... 64/16, each straight (`4/16`), triplet (`4/16t`) or dotted (`4/16.`). Uses FL's tempo.

### FX
Left: the **rack**, 12 slots, sound flows top to bottom. Click a slot to edit it below; ▲▼ swap slots; the
square switches a slot on/off. Right: the **5-band EQ**.

Every slot has:
| Control | What it does |
|---|---|
| **Type** | Off / Partial Delay / Rough Reverb / Chirp Reverb / Squash Comp. |
| **On** | Bypass. |
| **Input** | *Chain* = the sound so far (a normal effect). *Partials* = only the partials picked below, taken straight from the synth. |
| **Picks** | Which partials feed the slot when Input = Partials: All, Odd, Even, Low half, High half, Every 3rd, Fundamental, All but fundamental, Custom only, Random pick. Scroll to morph continuously between neighbours (halfway Odd/Even = half each). |
| **Mix / Pan / Width** | Wet amount; pan of the wet signal; stereo width of the wet signal (0 = mono, 200 = extra wide). |

Effect types:
- **Partial Delay**: Time (ms or synced), Feedback, **Spiral** (each repeat transposed by this many cents: echoes
  climb or fall), Ping-pong, Tone (darkens repeats). With Input = Partials only the picked partials echo.
- **Rough Reverb**: comb resonators tuned to the scale's own notes, each with a detuned twin on the other ear.
  **Roughness** = how far the twins beat against each other (100 % = maximally uncomfortable, 0 % = eerily pure).
  Decay, Damping.
- **Chirp Reverb**: a spring tank made of all-pass filters. **Chirp** 0 = plain spring, 100 = every click becomes a
  falling "pew". Decay, Size, Damping.
- **Squash Comp**: Threshold, **Slope** (1 = off, 0.25 = 4:1, 0 = limiter, **below 0 = over-compression**: the louder
  you play, the quieter it gets, tails swell back), Attack, Release, Makeup.

**5-band EQ** (per voice, before the rack). Pick a band, then: On, Type (Bell, Low shelf, High shelf, Low cut,
High cut, Notch, Band-pass), Freq, Gain, Q, Steepness (cuts: 12-48 dB/oct), **Key track** (0 % = fixed
frequency, 100 % = the band follows the played note; it sits at Freq on the Base key). In the display: drag a
node = frequency/gain (Q for cuts/notch/band-pass), wheel = Q, double-click/right-click = on/off. It draws the
curve for the note you hold.

---

## 7. Keyboard strip (bottom, new in v0.8)

Seed's keys do not play piano pitches: each key plays the next note of the scale. The strip shows it:

- The **number** on a key is the scale note it plays, the same number as in the Scale table (0 = unison,
  `c1`-`c8` = custom notes). The small number under it (white keys) = cents above the unison.
- A **bright bar on a key's left edge** = a new period starts there (that key plays the unison again, one
  period up). A 7-note scale shows a bar every 7 keys.
- The **orange line on top** marks the **Base key**.
- Keys **light up** while they play (from FL, the drone, chords or a click) and fade out when released.
- **Click / drag** = play (lower on the key = louder). **Wheel** = shift the strip by an octave. **Double-click** =
  back to the normal range. Hover a key for its details ("C5 plays scale note 0, +1 period").

---

## 8. Modulators (right column)

Eight modulators. Each row: the **number chip**, a picture of its shape, its **rate** (Hz or BPM), its
**depth** (%), and a live meter. Under each row: chips for every control it drives.

- **Link**: drag a number chip onto any control: number boxes, switches, choices (Scale method too), the
  envelope (asks A/D/S/R), EQ nodes, notes on the curve, partials in the plot, Scale-table squares, Partials-table
  ticks, rack rows. One modulator can drive many controls; one control can take several modulators.
  If the modulator's depth was still 0 %, dropping it sets the depth to 10 % so you hear it right away (v0.8).
- **Link chips** under a row: drag up/down = this link's amount (-100...+100 % of the depth), wheel = fine,
  right-/middle-click = remove. **Click** a link chip = the plugin opens that control's tab and makes it glow.
- **Depth**: floats swing up to ± half their range at 100 %; switches, choices and whole numbers use their full range.
  Modulators can modulate other modulators' rate/depth.
- **Dice / Mutate / Clear links** (top): randomise or nudge all modulator settings; remove every link.

**Editor** (top of the column, for the selected modulator; click a row to select it):
- **Shape**: Sine, Triangle, Saw, Square, S&H (new random value each cycle), Smooth rnd (gliding random), Drift
  (slow random walk), Drawn (your curve). Touching the curve of Sine/Triangle/Saw/Square turns it into Drawn.
- **Drawing**: drag squares = move points, double-click = add, right-click = delete, drag the small dots = bend a
  segment, **Shift+drag** = snap to the grid (X / Y buttons set the grid). **Presets**: Sine, Triangle, Saw up/down,
  Square, Pulse, Ramp, Steps, Bounce, Invert, Reverse.
- **Trigger**: *Never* (free-running), *MIDI* (restarts on every note-on), *Audio* (restarts when the **source**
  rises through the **threshold**; re-arms 6 dB lower). Source: Input, Output (Seed's own sound), Sidechain.
  Input/Sidechain only work if FL routes audio into Seed (untested in FL).
- **Loop / One-shot**: one-shot plays one cycle per trigger, then holds.

---

## 9. Safety and things you may see in FL's automation list

- The output always passes the safety stage: broken samples are muted, DC removed, a limiter from -2 dBFS and a
  hard ceiling at -1 dBFS. It cannot be switched off.
- FL lists about 800 parameters. A few are **legacy** (kept so old projects load): "(old) Keys follow seed",
  Key mode, Magnet, Noise, Filter, Cutoff, Resonance, Key track, Filter env, Filter decay, "Mod N target (old)",
  the "(old)" divisions. They do nothing now.

## 10. Places to start

See `docs/PLAYGROUND.md` ("Recipes"): consonant chord machine, uncomfortable room, barber-pole partials, living
swarm, inharmonic bell pluck, a tuning that breathes, a timbre for a foreign scale, backwards breathing.
