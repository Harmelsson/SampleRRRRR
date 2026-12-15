# Vortex — manual (v0.1.0)

An audio effect. Your sound's spectrum is drawn around a circle, and you change the sound by changing
the picture: move the circle's center, drop black holes that suck frequencies in, stir a whirlpool.
A play-around experiment (user's idea 2026-12-15, from a Paint sketch): keep what sounds good, kill the rest.

## The field (the circle)

- **The rim is the frequency range**, on a log scale: **20 Hz at 9 o'clock, 20 kHz at 3 o'clock**.
  - The **top half is the LEFT channel** (20 Hz → over 12 o'clock → 20 kHz).
  - The **bottom half is the RIGHT channel**, mirrored (20 Hz → under 6 o'clock → 20 kHz).
  - On a mono track only the top half is used.
- **The rays** (lines from the rim inwards) are the live spectrum, like a dynamic EQ display: each ray
  starts at its frequency on the rim and points at the center. The louder that frequency, the longer the
  ray (full level reaches the center). The rays show the sound *after* Vortex, so you can see
  frequencies being pulled into a hole or swirled around.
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

## Black holes (numbered circles 1, 2, 3)

Drag a hole anywhere. **Its angle is the frequency it pulls towards** (top half and bottom half work the
same way here; a hole pulls in both channels if rays of both pass near it). The coloured disc around it is
its reach.

- **MASS 1–3** (0–100 %): 0 = the hole does nothing (default). Up = it pulls every ray that passes
  through its reach towards its own frequency (a 200 Hz tone bends down towards a 100 Hz hole; pitches
  slide, chords collapse into one note). Bigger mass = stronger pull and a bigger reach.
  Frequencies that fall in also lose level; **at 100 % everything inside most of its reach is swallowed
  into silence** (the void).
  Also: wheel over a hole = mass; double-click a hole = on (50 %) / off.
- **Why the position inside matters:** near the rim, a hole only touches the rays of its neighbouring
  frequencies (precise). Deeper inside, it touches only the *long* rays = the LOUD frequencies of a wide
  range. So a hole near the middle grabs whatever is loudest at the moment: it moves with the music.
- **SPIN 1–3** (0–10 Hz): the frequencies a hole holds orbit around it: they wobble up and down in pitch
  this many times per second (a whirling, warbling capture). 0 = still.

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
- **OUTPUT** (-24 … +12 dB): final level. Pulling and swirling can make the sound quieter (frequencies
  collapse into fewer, and phases scramble): compensate here.
- After that the shared safety stage (NaN scrub, DC blocker, limiter at -2 dBFS, ceiling -1 dBFS).
  Always on.

## How it works (for the curious)

A phase vocoder: the sound is cut into overlapping 2048-sample frames (43 ms at 48 kHz), each frame
is FFT'd into 1024 frequency bins, every bin is moved / re-levelled / re-phased according to the picture,
and the frames are put back together. **Latency: 2048 samples** (4096 at 88.2 / 96 kHz), reported to FL,
whose delay compensation keeps it in time. With every control neutral the output is a sample-exact copy of
the input. Every control glides (~50 ms), so dragging and automating are smooth, also on held sounds.

All 20 controls are automatable host parameters (center X / Y and each hole's X / Y included, so FL can
draw a hole's path).
