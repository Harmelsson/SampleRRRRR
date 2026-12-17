# Beef — sample beefer (manual)

An audio **effect** (put it on a mixer insert in FL Studio, or on any channel in another DAW).
Feed it anything — a vocal, a drum loop, a bass, a synth — and it comes out heavy, bassy, dense and
analog-sounding. Five big knobs do the work, two small ones finish it. Everything reacts live while
audio plays (no clicks, no "takes effect on the next note").

Quick start: load it, it already sounds beefy (BEEF 50, SUB 35). Then turn **SUB** for weight,
**BEEF** for density, **GROWL** to make it talk, **TONE** for dark ↔ aggressive, **MELT** for weird.
Hover any knob in the plugin: the line at the bottom explains it. Double-click a knob = back to default.

**Right-click = FL Studio automation** (new 2026-12-17): right-click any knob and FL's own menu for that parameter opens: *Create automation clip*, *Link to controller...*, *Edit events* and so on, without going through "Multilink to controllers". Where the control already had its own right-click items (remove a modulator...), those come first and FL's items follow under the "FL Studio" header. Works in the VST3 version (other DAWs that offer a parameter menu show theirs); without one, right-click does what it did before.

## The knobs

### BEEF (default 50 %) — density
What it does: three things at once, all getting stronger together:
1. a **glue compressor** squashes the loud parts down (so the quiet details come up),
2. a **warm saturator** (tube-style: slightly lopsided, which adds even harmonics = warmth) drives
   the squashed sound — up to +30 dB of drive at 100 %,
3. a **low shelf** lifts the lows a little more.

The level is compensated, so turning BEEF changes the *character* more than the volume (it does get
a bit louder, up to ~+4 dB, because denser should feel bigger). Quiet samples get lifted more than loud ones.
- 0 % = clean (no saturation, no compression).
- 20–50 % = thick, "expensive analog" weight.
- 70–100 % = smashed, crunchy, wall-of-sound.
The **SQUASH** meter shows how hard the compressor is working.

### SUB (default 35 %) — weight
What it does: generates a **sub-bass one octave below** the input, like an analog octave pedal:
the sound is low-passed, every time its waveform crosses zero a switch flips, and that switch is
a square wave at exactly half the pitch. The square is rounded off into a sub tone and follows
the loudness of the input's low end.
- 0–55 %: one octave down, getting louder.
- 55–100 %: a second sub **two octaves down** fades in (rumble, earthquake).
- It follows the input's pitch by itself — sing a melody and the sub follows it.
- Hats and cymbals get almost no sub (they have no low end to follow). Kicks, bass, voices: lots.
- Because the sub also goes through BEEF's saturator, it gets harmonics → you hear it even on laptop speakers.
- On very complex material (full mixes, chords) the octave switch can stutter — that glitchy
  "broken analog pedal" sound is part of the character.

### GROWL (default 0 %) — make it talk
What it does: a **16-band vocoder**. The input is the "voice"; the instrument it speaks through is a
fat buzzing synth built from the octave switches (one and two octaves below the input) plus a touch
of fuzz of the input itself (so consonants and hats still come through).
- On vocals: heavy, bassy robot / monster voice — the "heavy bassy vocoding" sound.
- On drums: each hit becomes a pitched, buzzy, gnarly hit.
- On bass: a growling, talking bass.
- At 100 % you hear mostly the vocoder (20 % of the original stays in for grit).
- The vocoder bands are spread a little left / right → it's wider than the input.
- TONE moves its formants (see below).

### TONE (default neutral) — dark ↔ bite
One knob for where the beef sits:
- **Left (DARK)**: big low shelf, the mids dipped, the top end rolled off (down to ~4.8 kHz), and the
  GROWL formants shifted **down** → bigger, deeper monster.
- **Middle**: balanced (top rolled off at 9 kHz, slight low lift).
- **Right (BITE)**: mids around 1.1 kHz pushed **into** the saturator (aggressive, cuts through a mix),
  open top (up to ~17 kHz), GROWL formants shifted **up**.

### MELT (default 0 %) — the weird one
Two stages:
- **0–50 %: wavefolder.** The waveform is folded back on itself when it gets loud → buzzy, metallic,
  "neuro-bass" overtones that move with the dynamics (transients fold more than the body).
  The fold depth is measured against the sound's own level, so quiet and loud samples melt equally.
- **50–100 %: + pitch-tracking feedback comb.** A short echo whose length is exactly two periods of
  the input's pitch (= the octave below) feeds back on itself: the sound **rings** at the sub octave
  and its harmonics, glides when the input's pitch changes, and smears hits into each other.
  The ringing dies out after the input stops (about a second at 100 %); it can never run away.

### MIX (default 100 %)
Blend between the original (0 %) and the beefed sound (100 %). Parallel beef: 40–70 % on a drum bus
keeps the original punch with the weight underneath. The original is delayed exactly like the beefed
signal, so mixing never smears the timing.

### OUTPUT (default 0 dB)
Final level trim (−24 … +12 dB). After it, the factory safety stage (always on): it removes broken
samples and DC, and a limiter keeps everything below −1 dBFS so nothing can blast your headphones.

## Recipes (starting points)
| Goal | BEEF | SUB | GROWL | TONE | MELT |
|---|---|---|---|---|---|
| Heavier drum loop | 60 | 50 | 0 | dark 30 | 0 |
| Vocal → bass monster | 50 | 40 | 100 | dark 50 | 0 |
| Talking bass | 70 | 30 | 60 | 0 | 30 |
| Melted, ringing weirdness | 60 | 50 | 0 | bite 20 | 85 |
| Aggressive, cuts through | 90 | 20 | 0 | bite 80 | 0 |

Rendered examples of these (synthetic drums, a synthetic vowel voice, a robot-voice speech sample,
a bass line — dry and five settings each) were posted with the first version (`beef/demos/` in the
project files; re-render with `BeefTests --wav dir`).

## Under the hood (for later sessions)
- `Source/BeefEngine.h` — all the DSP (flow diagram at the top). Runs at 4x the host rate at 44.1 /
  48 kHz (2x at 88.2 / 96, 1x above), so the saturator / folder / square waves don't alias.
  The oversampling adds a few samples of latency, reported to the host (FL compensates it).
- `Source/PluginProcessor.cpp` — oversampling, output trim, safety stage, state.
- `Source/PluginEditor.cpp` — the knobs, help line, meters.
- `tests/BeefTests.cpp` — 393 headless checks: no NaN / runaway level at any knob setting, silence
  stays silent, SUB lands exactly an octave (and two) down, GROWL follows the voice and is not just
  the dry voice, no clicks when any knob jumps, latency reported correctly, MELT's tail dies,
  44.1–192 kHz, mono, state saving. CPU (Linux, everything at 100 %): ~8 % of one core.
