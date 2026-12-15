# Ivory — manual (v0.1.0)

Ivory is a piano synth that tries to sound like a real, living piano: **no two notes are ever exactly the same**,
and it can be tuned to **any tuning** (equal divisions, Scala files, .tun files, or any frequency typed onto any key).
There are no samples: every string is calculated (a "modal" physical model), so everything is live: turn any knob
while notes ring and you hear the ringing notes change.

**MIDI:** notes + velocity, **sustain pedal CC64** (half-pedalling works: values in the middle damp partly),
**sostenuto CC66** (keeps only the keys held at that moment undamped), **soft pedal / una corda CC67** (softer,
darker, longer aftersound), **pitch wheel** (range = BEND), CC120 / 123 all notes off.

The window shows `v0.1.0 · build N · hash` top right (to check FL loaded the newest build), plus how many notes
are ringing and the pedal position. Hover anything: the help line at the bottom explains it.

## HAMMER
| Control | What it does |
|---|---|
| **HARDNESS** | The felt on the hammers. Low = soft, dark, round. High = hard, bright, "pop piano". Works on ringing notes too. |
| **DYNAMICS** | How far apart soft and hard key presses are: 12 dB (0 %) to 42 dB (100 %). Hard presses are also brighter (the felt squashes, so the hammer gets harder the faster it moves — like a real one). |
| **STRIKE** | Where the hammer hits the string. Low = near the end: thin, nasal. 50 = a real piano (~1/8 of the string; every 8th overtone is weak). High = towards the middle: hollow/round, missing overtones. |
| **KNOCK** | The thump of key and hammer through the wooden body, plus the tiny "tick" of felt on string. Louder on hard presses and in the treble. |

## STRINGS
| Control | What it does |
|---|---|
| **SUSTAIN** | How long notes ring while held (bass rings ~10x longer than treble, like a real piano). 50 = realistic. |
| **DAMPER** | How fast a released key stops. Low = slow soft release, high = quick stop. **The top ~1.5 octaves (above ~1400 Hz) have no dampers** — they always ring out, like on a real piano. |
| **UNISON** | Most keys have 2–3 strings tuned *almost* together. They beat slowly and give the piano its long "aftersound" (the note first fades fast, then rings on softly). 0 = perfectly in tune, 35 = concert grand, 100 = honky-tonk. The lowest keys have one string. |
| **STIFFNESS** | Piano strings are stiff, so their overtones are a bit sharp (more and more towards the top). 100 % = a real piano. 0 % = perfectly harmonic. 200–1000 % = metal, bells, gamelan-piano. |
| **STRETCH** | Tuners stretch octaves (treble sharp, bass flat) to fit the stiff strings. 0 = exactly the tuning's frequencies, 60 = typical concert tuning (C8 ~ +20 c, A0 ~ -20 c). Hand-set keys are never stretched. |
| **RESONANCE** | Sympathetic strings: the other strings ring along. Pedal down = all strings free: the sound blooms. Pedal up = only held keys and the damperless top. **The resonating strings follow your tuning** (microtonal resonance). |

## CHARACTER
| Control | What it does |
|---|---|
| **LIFE** | Every strike a little different: loudness, hammer contact time, strike point, overtone balance, how the strings couple, a tiny pitch glide on loud hits, and timing (up to ~3 ms late at 100). 0 = every repeat identical (machine). |
| **AGE** | The instrument's fixed unevenness, key by key: keys a few cents out of tune, uneven hammers (some brighter), uneven levels, wider unisons, shorter sustain. 0 = brand new, 100 = tired bar upright. |
| **PIANO #** | Which instrument (1–999): a different pattern of uneven keys and a different soundboard response. Heard with AGE / BODY above 0. |
| **BODY** | The soundboard: its uneven frequency response (each PIANO # has its own) and a short woody diffusion. 0 = bare strings. |
| **MECHANICS** | Other noises: dampers landing when you release keys, the sustain pedal's rush (all dampers lift and brush the strings) and thump. |

## OUTPUT
| Control | What it does |
|---|---|
| **TONE** | The lid: left = closed/dark, right = open/bright. |
| **WIDTH** | Stereo. + = player's view (bass left), – = audience view (flipped), 0 = mono. Each overtone also has its own place (like sound coming off a big soundboard). |
| **COMPRESS** | Glue compressor on the piano (before the reverb), with make-up gain. 0 = off. |
| **REVERB / ROOM** | Room sound level, and the room's size (studio .. hall). |
| **VOLUME** | Output level (-36..+12 dB). Ivory leaves headroom: a mf melody peaks around -20 dBFS. A safety limiter keeps everything below -1 dBFS. |

## TUNING (right panel)
| Control | What it does |
|---|---|
| **MODE** | **Equal steps** (N equal steps per period) · **Scala file** (a loaded .scl, optionally with a .kbm) · **.tun file** (one frequency per key). |
| **STEPS / PERIOD** | Equal mode: steps per period, and the period in cents. 12 / 1200 = normal. 19, 22, 24, 31, 53 / 1200 = popular EDOs. 13 / 1901.96 = Bohlen-Pierce. |
| **REF KEY / REF HZ** | The key that plays the reference frequency (69 / 440 = A4 = 440 Hz). In Scala mode **without** a .kbm the scale's first note sits on REF KEY. |
| **BEND** | Pitch wheel range in semitones (0 = off). |
| **LOAD** | Loads `.scl` (a scale — switches MODE to Scala), `.kbm` (keyboard mapping: which key plays which note, reference key + Hz; keys marked `x` play nothing), or `.tun` (AnaMark; switches MODE to .tun). Files are saved inside the FL project. **CLEAR FILES** forgets them. |

Every tuning change glides ringing notes to their new pitch (~20 ms).

## KEY EDITOR (bottom)
Give any single key any frequency. Click a key (you hear it), or just play it on your MIDI keyboard / piano roll
while **FOLLOW MIDI** is lit — the editor jumps to the key you played. Then type into the box and press Enter:
- `300` or `300 Hz` → exactly 300 Hz
- `+15c`, `-3.5c` → move it by cents
- `3/2` → a ratio of REF HZ
- `auto` (or empty) → back to what the tuning says

**-10 c / -1 c / +1 c / +10 c** nudge the key — tune by ear while it rings. **RESET KEY** / **RESET ALL KEYS**
remove hand-set frequencies. Hand-set keys are **orange** (a bar on the key + an orange dot), always win over the
tuning mode, and are never stretched. The dots above the keyboard show how far each key is from normal 12-tone
tuning (±100 c; dots pinned to the edge are further away). Mouse wheel over the keyboard scrolls (all 128 MIDI keys).
The hand-set frequencies are saved with the FL project.

## How it works (short)
Each key is a set of up to 64 overtones ("modes"), each a decaying sine, laid out like a stiff string
(f_n = n·f1·√(1+Bn²)/√(1+B), B from measured grand-piano data, times STIFFNESS). Each overtone exists 2–3 times:
a fast-decaying "prompt" copy and 1–2 slow, slightly detuned "aftersound" copies (the unison strings).
High overtones die faster. The hammer is a soft low-pass whose corner rises with velocity and HARDNESS, times the
strike-point comb. Bass keys add phantom partials (sums of overtones) when hit hard. Then: the body (resonances
for the knock, soundboard colour and diffusion), 128 sympathetic strings tuned to the current tuning, tone, compressor,
reverb, volume, safety stage.
