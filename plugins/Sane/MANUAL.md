# Sane — manual (v0.3.1)

Every control in Sane, in the order you see them on screen (top left to bottom right). Written to be read aloud
in a tutorial: each control says **what it does**, **what you hear**, and a **tip** where one helps.

General handling (everywhere):
- **Drag** a knob up/down (or a bar left/right). **Middle-click** or **double-click** = back to its default.
- **Hover** anything for a short description.
- **Right-click** a knob = list of the modulation on it (remove one or all) + FL's automation items (see below).
- Every change is heard **live**, also on notes that are already ringing.
- The version (`v0.3.1`) and build id are in the header, so you can check FL loaded the new build.
- **INIT** (header): a neutral starting patch: locked noise, no modulation, no slots, flat EQs, plain membrane,
  no randomness. Start here when you want to hear what one control does on its own.
- **− / +** (header, right): window size.

---

**Right-click = FL Studio automation** (new 2026-12-17): right-click any knob, bar or chip row, and the handles in the pictures (exciter, EQ nodes, strike pad, pitch-drop) and FL's own menu for that parameter opens: *Create automation clip*, *Link to controller...*, *Edit events* and so on, without going through "Multilink to controllers". Where the control already had its own right-click items (remove a modulator...), those come first and FL's items follow under the "FL Studio" header. Works in the VST3 version (other DAWs that offer a parameter menu show theirs); without one, right-click does what it did before.

## 1. How Sane makes sound (30-second version)

There are no oscillators. A short **noise burst** (the EXCITER, like a stick hitting) is fed into a set of
**delay loops** (the LOOP). A loop that is fed back into itself rings at a pitch, like a drum skin or a string.
**Slots** put effects *inside* the loops, so every pass around the loop changes the sound again: a filter
in the loop makes the ring darker on every pass, a frequency shifter makes it spiral up or down.

Signal path: exciter (envelope → noise → tone) → strike position → loops (with in-loop slots) → after-loop slots
→ output EQ → output level → safety stage (always on: removes NaN/DC and keeps the level below 0 dBFS).

---

## 2. EXCITER (top left) — the hit

### Noise: random / lock / dice
- **random**: new noise on every hit. Sounds alive, every hit a bit different.
- **lock**: exactly the same noise on every hit. Machine-like, repeatable (a drum machine sample).
- **dice**: picks a new locked noise (a new SEED) and switches to lock, so you hear it at once.
  Click until you like a hit, then keep it.

### The picture
Shows the burst. The dashed line is its envelope; drag the three handles to set **A**ttack, **H**old and
**D**ecay directly. In random mode faint "ghosts" show how much hits can differ.

### Knobs (first row)
| Knob | What it does | Tip |
|---|---|---|
| **attack** (0.05–20 ms) | How fast the burst fades in. | Short = sharp stick. Long = soft mallet, a swell into the loop. |
| **hold** (0–50 ms) | How long the burst stays at full level before decaying. | A longer push = the loop gets more energy, louder ring, saturators bite harder. |
| **decay** (0.3–120 ms) | How long the burst takes to fade out. | Short = click / stick. Long = brush, scrape, a hand rubbing the skin. |
| **colour** | Brightness of the noise: dark thud .. bright crack. | Bright noise excites the high modes, dark noise only the low ones. |
| **grain** | Random crackle spikes inside the burst. | Gritty, rattly hits; with long decay = sizzle. |
| **stereo** | 0 = same noise left and right, 100 % = different noise per side. | Wide hits; the loops keep the stereo as they ring. |

The burst's loudness is normalised: changing attack/hold/decay changes its *shape*, not suddenly the volume.

### Knobs (second row)
| Knob | What it does | Tip |
|---|---|---|
| **random amt** | In random mode: how different each hit's burst is (length, colour, grain, level). 0 = only the noise itself changes. | No effect in lock mode (lock means identical). |
| **seed** (1–9999) | Which noise lock plays. Every number = a different fixed noise. | Same as dice, but chosen by hand. |
| **→ loop** (−36..+12 dB) | How hard the burst drives *into* the loop. | More = louder ring; saturate / fold slots react more. |
| **direct** (off..0 dB) | The dry burst straight to the output, bypassing the loop. | Off = only the ring. Up = the stick attack on top. |

### TONE (3-band EQ on the noise, before the loop)
Shapes what the loop gets hit with. The small picture shows the curve.
| Knob | What it does |
|---|---|
| **low** (±18 dB) | Low shelf at 250 Hz. + = more thump into the loop. |
| **mid** (±18 dB) | Bell at FREQ. Boost = the loop rings mostly around that frequency. |
| **freq** (200 Hz–8 kHz) | Where the mid bell sits. |
| **high** (±18 dB) | High shelf at 4 kHz. + = more click / snap. |

Tip: this is different from the output EQ. Cutting the highs here makes the loop *ring* dark; the output EQ only
filters what comes out.

---

## 3. LOOP (top middle) — what resonates

### core: membrane / partials / delay
- **membrane**: 8 coupled delay loops (a feedback delay network). Modes appear like on a real drum skin.
- **partials**: one clean loop per mode (16), each band-passed. Very pure, precisely tuned to the MODES targets.
- **delay**: one single loop. Short = string / tom; long (up to ~2 s in ms/BPM mode) = an echo that you hit.

### The ring
The loop drawn as a ring with the 7 **slots** on it. Click a slot tile to edit it below (see 6. SLOTS).

### Knobs
| Knob | What it does | Tip |
|---|---|---|
| **feedback** | How long the loop rings (shown as decay time, 30 ms .. 10 s). The top 5 % = self-oscillation: it rings as long as the key is held. | Self-osc + a saturate slot = an instrument that sustains. |
| **damp** | High overtones die faster than low ones (felt, a hand on the skin). 0 = bright, metallic. | |
| **tension** (0–12 st) | A hard hit starts sharp and glides down as the energy drains (real drum-head physics). | Big values = the 808-style pitch dive, but from physics. |
| **coupling** | How strongly the loops pass energy to each other (membrane / partials): beating, blooming. | 0 = separate pure tones; high = they smear into each other. |
| **width** | Stereo spread of the loops. | |

### LOOP TIME: keys / hz / ms / bpm
- **keys**: the played key sets the loop length, so the drum is tuned to the keyboard (12-EDO).
- **hz / ms**: a fixed loop length (like a delay time); every key rings the same loop.
- **bpm**: loop length as a tempo division (1/64 .. 2 bars, straight / triplet T / dotted .), follows FL's tempo.
- **time**: the value for hz / ms / bpm (the knob switches meaning with the mode).
- **key track**: how much the keys still bend a fixed loop time (0 = every key the same, 100 % = semitones).

Tip: delay core + bpm 1/8 + feedback ~60 % = a rhythmic echo drum.

---

## 4. MODES (top right) — where the overtones sit

Sane pulls the loop's modes (overtones) toward target ratios. Two endpoints, A and B, and a morph between them.
- **table**: the real instrument mode set used by the *physical* source: membrane, timpani, tabla, bar, plate.
- **A / B source**:
  - **physical** = the chosen table.
  - **calc** = Seed's math: partial n at n^log2(seed). Seed 2.0 = a plain harmonic series.
  - **file** = a built-in demo set (loading your own comes later).
  - **linked** = placeholder for linking with other instances (later); behaves like calc for now.
- **morph A → B** (bar): slides every mode from its A position to its B position. Live, also on ringing notes.
- **seed** (0.5–4): the calc source's seed. 2.0 = harmonic, below = squeezed, above = stretched.
- **rolloff**: how much quieter the higher modes are.
- **tune** (±24 st), **fine** (±100 cents), **bend** (pitch-bend range), **output** (level, −36..+6 dB).

---

## 5. STRIKE (middle left) — where the stick lands

- The pad: **click** it to set where the hit lands, centre to rim. Like a real drum, the centre gives a deep thump with few overtones, the rim a ringy
  sound with many. The small squares show the last hits. The **pp / ff** line shows where soft and hard hits land when
  velocity is linked to the position (the default patch does this: VEL → base position −35 %).
- **base position**: where the hit lands (0 = centre .. rim).
- **random pos**: random change of the position per hit (humanising).

---

## 6. SLOTS (middle) — effects inside the loop

Click a tile on the ring to edit that slot. The slot editor shows the effect, three knobs (A, B, C) whose meaning
depends on the type, and:
- **in loop / after loop**: *in loop* = runs on every pass, it shapes the ring itself (the interesting part).
  *after loop* = runs once on the output, a normal effect.
- **type picker**: click a type; **off** (or × on the tile) removes it. Switching type resets its knobs to good
  starting values.

| Type | A | B | C | What you hear in the loop |
|---|---|---|---|---|
| **Filter** | cutoff (20 Hz–20 kHz) | resonance | mode: low-pass / band-pass / high-pass | Filters again on every pass: low-pass = ring gets darker and darker; resonance = a whistling mode. |
| **Fine Delay** | time (0–5 ms) | follow pitch (off .. 2× period) | wobble | Extra delay in the loop: lowers the modes and adds a comb (flanged, hollow). |
| **Disperse** | amount | stages (1–12) | colour: dark .. bright | All-pass chain: overtones stretch apart (bright = metallic, bell) or squeeze together (dark). |
| **Saturate** | drive (1–40×) | asymmetry | mix | Louder = brighter, decay sounds "compressed"; also holds a self-oscillating loop in place. |
| **Freq Shift** | shift (− .. +, × range) | range (1–200 Hz) | mix (after loop) / **spread** (in loop) | Every pass shifts all frequencies a few Hz: a rising / falling "laser" spiral. |
| **Chorus** | depth (0–1 ms) | rate (0.05–10 Hz) | mix / **spread** (in loop) | A tiny moving delay: two heads beating against each other. |
| **Fold** | drive (1–20×) | bias | mix | Wave folding inside the loop: metallic, wild. |
| **Ring Mod** | ratio (0.25–8×) | fixed 110 Hz / follows pitch | mix / **spread** (in loop) | Multiplies the loop by a tone: bell-like sidebands that pile up on every pass. |
| **Flip** | chance (0–50 %) | – | mix | Flips the sign of random samples (Karplus-Strong drum). 50 % = a noise drum. |
| **Dyn EQ** | threshold (−60..0 dB) | speed (1–500 ms) | depth | A 5-band dynamic EQ (see below). |

*Spread*: inside the loop, freq shift / chorus / ring mod are always fully wet (a dry/wet mix would cancel itself
over many passes and the tail would go thin), so knob C becomes **spread**: how differently each loop line is
treated (wider, more swirl).

### Dyn EQ (new in v0.3)
The slot editor shows a 5-band EQ curve: band 1 low shelf, bands 2–4 bells, band 5 high shelf.
- **Drag a node** = frequency + gain. **Mouse wheel** on a node = width (Q). **Double-click** a node = 0 dB.
  The four knobs below edit the selected band: **freq**, **gain**, **Q**, **dynamic**.
- **In loop** the gain is a *rate*: dB per 50 ms. + = this band rings longer (too much = it howls),
  − = this band dies fast. So the EQ shapes *how long each frequency rings*, not only how loud it is.
- **After loop** the gain is a normal EQ gain in dB.
- **dynamic** (per band, ±18 dB): how far the band's gain moves when the hit is loud (above the threshold).
  + = loud hits open the band, − = loud hits duck it. The bars on the curve show it.
- **threshold**: the level where the dynamic part starts to move.
- **speed**: how fast it follows the level (short = grabs the attack, long = smooth).
- **depth**: scales all dynamic moves (0 = a static EQ).

Tip: in loop, bell +3 at 200 Hz with dynamic −6 = soft hits bloom in the low end, hard hits stay tight.

---

## 7. HIT / OUTPUT EQ (middle right, two tabs)

### hit
The last hit's waveform, plus three drag handles:
- **pitch** (−12..+24 st): the pitch at the start of the hit, gliding back to the note (below 0 = rising).
- **τ** (pitch drop time, 2–1000 ms): how fast that pitch drop glides back.
- **length** (20 ms .. off): the note is muted (a hand on the skin) after this time. Far right = off (rings out).

### output eq (new in v0.3)
Five dynamic bands after everything, before the output level (same handling as the Dyn EQ slot).
Default band centres: 80 Hz, 250 Hz, 800 Hz, 2.5 kHz, 8 kHz.
- **on / off**.
- **freq, gain, Q, dynamic**: the selected band (click a node).
- **threshold** (−60..0 dB): where the dynamic part starts. Each band listens to *its own* frequency range, not
  the whole sound (so a loud kick doesn't duck the hi-hat band).
- **speed** (1–500 ms): how fast the bands follow.
- The **dashed curve** shows the EQ right now, including the dynamic moves and any modulation.

---

## 8. MODULATION (bottom row, above the keyboard) — new in v0.3

Any knob or bar can be moved by a **source**. Drag a source chip onto a knob to link it (starts at +50 %).
One source can drive many knobs, and one knob can take several sources.

### The 11 sources
| Chip | Range | When it is measured |
|---|---|---|
| **VEL** (velocity) | 0 .. 1 | at the hit. Classic: harder = brighter, more drive, centre strike. |
| **KEY** | −1 (C1) .. 0 (C4) .. +1 (C7) | at the hit. Makes high and low keys sound different. |
| **RAND** (random) | −1 .. +1 | a new value on every hit. Humanise. |
| **ENV 1**, **ENV 2** | 0 .. 1 | per hit, over time: rises after the hit, falls back to 0. |
| **LFO 1–4** | −1 .. +1 | continuous: a repeating wave. |
| **WHEEL** (mod wheel, CC 1) | 0 .. 1 | live, also on ringing notes. |
| **PRESS** (aftertouch, channel or per key) | 0 .. 1 | live. Squeeze the head while holding, like a talking drum. |

Each chip shows its current value as a small meter and how many knobs it drives.

### Linking and editing
- **Drag a chip onto a knob/bar** = new link (+50 %). The knob gets a **white ring** showing the range the source
  can move it, and a **dot** showing where it is right now.
- **Click a chip** = its settings and its link list (to the right):
  - **amount**: drag left/right (−100 .. +100 % of the knob's full range). **Shift** = fine.
    **Double-click** = flip the sign. **×** = remove the link.
  - Unipolar sources (VEL, ENV, WHEEL, PRESS) move the knob from where it is *up* (or down, with a − amount).
    Bipolar sources (KEY, RAND, LFO) move it both ways around where it is.
- **Right-click a knob** = see / remove the links on it.
- Links are saved with the FL project and presets.

### Source settings (in the editor after clicking a chip)
- **ENV 1 / 2**: **attack** (0.1–2000 ms), **decay** (1–8000 ms), **curve** (−1 .. +1: − = slow start of the fall,
  + = fast drop then a long tail). Each hit gets its own envelope.
- **LFO 1–4**: **shape** (sine, triangle, saw up, saw down, square, S&H = random steps, smooth = smooth random,
  drift = slow wandering), **rate** in **hz** (0.02–40 Hz) or **sync** to the tempo (a division like 1/4),
  **free** (one wave for all hits) or **every hit** (each hit restarts its own wave from the start, so every hit
  wobbles the same way).

### The default patch's links
VEL → strike position −35 % (hard hits land nearer the centre: deeper, punchier),
KEY → strike position +42 %, KEY → colour +20 % (high keys brighter). INIT removes them all.

Tips:
- ENV 1 → filter-slot cutoff with a negative amount: a ring that closes while it decays.
- LFO (every hit, S&H) → freq-shift slot shift: each hit spirals in a different direction.
- WHEEL → feedback: hold notes and push the wheel into self-oscillation.
- RAND → morph: every hit gets slightly different overtones.

### Old projects
Before v0.3, Sane had fixed "velocity → position", "key → position", "key → colour", "velocity → random" and
"velocity → length" knobs. When an old project loads, they become modulation links with the same effect
(the knobs themselves are now unused and hidden; in FL's parameter list they are called "Legacy (unused)").

---

## 9. Keyboard (bottom) and header buttons
The keyboard shows the played notes. **tuned · 12-edo**: the keys play the loop at piano pitches (in LOOP TIME = keys).
In the header, **kit · later** and **link · later** are greyed out: planned for later (kit drawer, link groups).

---

## 10. Things to know
- Sane is always protected by the safety stage: whatever you do (feedback at max, folds, howling Dyn EQ), the output
  never goes above the ceiling below 0 dBFS. It can still be loud: turn the output down when experimenting.
- CPU: about 20 % of one core with the default patch and 12 notes ringing; much more with partials core + many
  slots (Linux measurement; Windows may differ).
