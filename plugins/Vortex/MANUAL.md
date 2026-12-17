# Vortex — manual (v0.4.1)

An audio effect. Your sound's spectrum is drawn around a circle, and you change the sound by changing
the picture: move the circle's center, drop black holes that suck frequencies in and white holes that push
them away, link them with wormholes, let everything orbit, make every hit explode, stir a whirlpool.
A play-around experiment (user's idea 2026-12-15, from a Paint sketch): keep what sounds good, kill the rest.
All controls at their defaults = Vortex changes nothing (bit-exact apart from an inaudible DC filter).

**Right-click = FL Studio automation** (new 2026-12-17): right-click any knob, or a hole / the center in the circle (then pick which of its parameters: pitch, channel, mass / force, spin) and FL's own menu for that parameter opens: *Create automation clip*, *Link to controller...*, *Edit events* and so on, without going through "Multilink to controllers". Where the control already had its own right-click items (remove a modulator...), those come first and FL's items follow under the "FL Studio" header. Works in the VST3 version (other DAWs that offer a parameter menu show theirs); without one, right-click does what it did before.

## The field (the circle)

- **The rim is the frequency range**, on a log scale: **20 Hz at 9 o'clock, 20 kHz at 3 o'clock**.
  - The **top half is the LEFT channel** (20 Hz → over 12 o'clock → 20 kHz).
  - The **bottom half is the RIGHT channel**, mirrored (20 Hz → under 6 o'clock → 20 kHz).
  - On a mono track only the top half is used.
- **The rays** (lines from the rim inwards) are the live spectrum, like a dynamic EQ display: each ray
  starts at its frequency on the rim and points at the center. The louder that frequency, the longer the
  ray (full level reaches the center). The rays show the incoming sound, moved the way Vortex moves it, so you can see
  frequencies bending into a hole or being swirled around (a caught line curves into its hole; a
  swallowed one fades).
- The sound uses exactly these positions. Nothing is decorative.

## The center (white cross)

"The point where nothing exists." Drag it anywhere inside the circle. Double-click = back to the middle.

- **Volume:** every frequency's loudness depends on how far its rim point is from the center. Center in
  the middle = all the same = no change. Drag it towards 1 kHz (top) and the left channel around
  1 kHz gets quieter (down to silence right at the rim), while the far side (bass of the right channel,
  for example) gets louder (max +6 dB). A moving tilt / notch EQ shaped by geometry.
- **CRUSH** (0–100 %): distorts the frequencies whose rim point is *close* to the center: flattens their
  level, steps it in dB stairs (glitchy, bit-crush-like steps as the sound moves) and adds 2nd + 3rd
  harmonics. With the center in the middle it does a little to everything; drag the center towards a
  region to crush that region hard.
- **DISSOLVE** (0–100 %): scrambles the phase of the frequencies close to the center: tones turn into
  breath / noise / smear. 100 % with the center near the rim = that region becomes pure noise.

## The center line (dashed)

The horizontal line from 20 Hz to 20 kHz. The center cross and the black holes **snap to it** while you drag
(hold **Alt** to place them freely). On the line they act on the left and right channel equally: use it
when you don't want any panning effect.

## Black holes (numbered circles 1, 2, 3)

Drag a hole anywhere.
- **Left / right = its pitch:** a hole pulls towards **the rim frequency straight above / below it**
  (the dotted guide line shows which). Far left = deep bass, far right = top end.
- **Up / down = which channel:** on the dashed center line it works on both channels. Moving it up fades
  it out of the right channel (left only from about halfway to the rim); moving it down = right only.
- **MASS 1–3** (0–100 %): 0 = the hole does nothing (default). Up = every frequency near the hole's pitch
  **slides towards it**, and you see its line bend into the hole. Bigger mass = it pulls harder and from
  further away. Inside its "event horizon" frequencies land exactly on its pitch: at ~60 % a 100 Hz hole
  turns everything from about 50 to 200 Hz into 100 Hz (chords collapse into one note, bass lines become one
  drone). **Up to 70 % nothing gets quieter** (the caught energy is kept). From 70 % the hole starts eating
  what it caught, and **at 100 % it is a void: silence there.**
  Also: wheel over a hole = mass; double-click a hole = on (50 %) / off.
- **SPIN 1–3** (0–10 Hz): the frequencies a hole holds orbit around its pitch: they wobble up and down
  this many times per second (a whirling, warbling capture). 0 = still.
- **FALL** (0–4 s, next to MASS 3; one knob for all holes): how long sound takes to fall into the holes.
  **0 = "at once"** (default): a hole is a fixed pitch bend, everything near it sits in it all the time.
  Turn it up and every **new** note / hit starts at its **own** pitch, then accelerates into the hole like
  something falling under gravity, arriving after this many seconds (the lines start straight and bend in).
  Sustained sound stays in; the next note starts outside again. With MASS above 70 % a note is heard first
  and then disappears as it falls in ("Event horizon" preset). Short FALL (0.2–0.5 s) on drums with a low
  hole = every hit dives in pitch ("Gravity drop" preset).
- Holes add up: two holes close together fight over the frequencies between them.

## White holes (bright circles 1, 2, 3, with spikes) — new in v0.4

The opposite of a black hole: it **pushes frequencies away** from its pitch. Placed exactly like a black hole:
**left / right = its pitch** (the rim frequency straight above / below it), **up / down = which channel** (on the
dashed line: both). Wheel over it = force; double-click = on (50 %) / off.
- **FORCE 1–3** (0–100 %, bottom row): 0 = does nothing (default). Up = every frequency near its pitch is pushed
  away: **above it goes up, below it goes down**, so a gap opens at its pitch (watch the lines part around it).
  A tone sitting **right on** a white hole is **torn in two**: half its energy goes up, half goes down (two tones
  instead of one). Nothing gets quieter: the energy just moves. Higher force = pushes harder and from further
  away; at 100 % a tone right next to it jumps almost two octaves.
- Put a white hole in the middle of a chord to tear it apart, on a bass note to split it into a low rumble +
  a high growl, or sweep it slowly across a mix (automate its X).
- A black hole and a white hole close together = push-pull: one gathers, the other scatters.

## Wormholes — new in v0.4

Black hole 1 and white hole 1 are the two ends of a tunnel (2 with 2, 3 with 3), drawn as a dotted curve
with dots travelling to the exit.
- **WORMHOLE** (0–100 %): what a black hole catches (the sound deep inside it, and everything it swallows
  above 70 % MASS) **comes out of its white hole instead**, moved to the white hole's pitch and channel
  (a 100 Hz bass caught by a 100 Hz hole, white hole at 1.6 kHz = the bass comes out 4 octaves up, same rhythm).
  100 % = all of it goes through. The white hole's FORCE doesn't matter (the exit is always open); only the
  black hole needs MASS. Mass 100 + wormhole 100 = the void spits everything out the other side.
- **TRANSIT** (0–1.5 s): how long the trip takes. 0 = at once. Longer = the caught sound comes out later,
  like an **echo at another pitch** (0.375 s at 120 BPM = a dotted eighth). A white hole on the other half of
  the circle sends it to the other channel: a transposed ping-pong.

## Orbit — new in v0.4

- **ORBIT** (0–100 %): every hole (black and white) starts **circling around the spot you put it on**, each at
  its own speed and direction. Its pitch drifts up and down and it wanders between left and right on its own:
  the sound moves without automation. Higher = wider circles and faster. Back to 0 = they return to their spot.
  The holes are drawn (and grabbed) where they are right now; dragging moves the spot they circle around.

## Nova — new in v0.4

- **NOVA** (0–100 %): **every hit explodes.** On each new hit (drums, plucks, note starts) every partial is flung
  up or down to a random pitch, then glides back home as the blast fades ("debris falling back"); a shock ring
  flies out of the center. Higher = flung further (up to ~2 octaves) and longer (0.1 → 1.5 s). A steady sound
  without new hits is left alone. Hits are found by a click / transient detector, so a bass line alone doesn't
  trigger it; kicks, snares, hats and plucky notes do.

## Whirlpool

- **WHIRL** (0–100 %): every frequency starts travelling around the circle. The LOUD ones (rays reaching
  the center) turn fastest; the quiet edge barely moves. Turning past 9 or 3 o'clock carries a sound
  into **the other channel** (and flips it from low to high). Below 100 % the swirl springs back: a
  bounded wobble / jumble. **At 100 % nothing springs back: full tornado**, the spectrum keeps
  scrambling. Turn WHIRL back down and everything returns to where it was within about a second.
- **SPEED** (-2 … +2 turns per second): how fast the whirlpool turns. Minus = the other direction.
  Does nothing while WHIRL is 0.

## Output

- **MIX** (0–100 %): dry / Vortex.
- **OUTPUT** (-24 … +12 dB): final level. Pulling keeps the level (v0.3); swirling and DISSOLVE can make
  the sound a bit quieter (phases scramble): compensate here.
- After that the safety stage, always on: NaN scrub, DC blocker (4 Hz, inaudible) and a limiter that
  only stops Vortex from making anything **louder than what came in** (or than -2 dBFS for quiet input);
  hard ceiling -0.1 dBFS. So a loud kick passing through untouched stays exactly as it was.

## Presets (top bar)

- The list: **built-in** starting points first, then **yours**. Picking one glides every control to it.
  New in v0.4: White hole: tear the chords apart · Repel the bass · Wormhole: bass reborn as air · Wormhole echo ·
  Ping-pong wormholes (L -> R) · Orbiting holes · Binary star · Supernova drums.
- **SAVE**: asks for a name, stores the current settings as your own preset in
  `Documents / Partial / Vortex Presets` (one small .xml file each; copy them to share).
- **FOLDER**: opens that folder. FL's own preset menu (the plugin's top-left arrow) works too.

## How it works (for the curious)

A phase vocoder: the sound is cut into overlapping 2048-sample frames (43 ms at 48 kHz), each frame
is FFT'd into 1024 frequency bins, every bin is moved / re-levelled / re-phased according to the picture,
and the frames are put back together. Since v0.3 each bin is moved by its *true* frequency and the bins of one
tone move together, locked to their loudest bin ("phase locking"), so a bent tone stays one clean tone
(before, a pulled sine wobbled in level by up to 30 dB and lost ~3 dB). **Latency: 2048 samples** (4096 at 88.2 / 96 kHz), reported to FL,
whose delay compensation keeps it in time. With every control neutral the output is a sample-exact copy of
the input. Every control glides (~50 ms), so dragging and automating are smooth, also on held sounds.

All 34 controls are automatable host parameters (center X / Y and each black / white hole's X / Y included,
so FL can draw a hole's path). With every v0.4 control at 0 Vortex sounds exactly like v0.3, so old projects
and presets are unchanged.

v0.4 under the hood: a white hole maps every frequency twice, once pushed up and once pushed down, and splits
its energy between the two by which side of the hole it is on (so tones never cross over, and a tone on top of
it splits cleanly). Each branch keeps its own phase so both stay clean tones. The wormhole hands the caught
energy to a third branch moved by the black-to-white pitch ratio; TRANSIT delays that branch in a ring of FFT
frames. NOVA's hit detector looks at the newest 10 ms of input (high-passed) against the 43 ms before it.
