# Ivory — manual (v0.3.1)

Ivory is a piano synth that tries to sound like a real, living piano: **no two notes are ever exactly the same**,
and it can be tuned to **any tuning** (equal divisions, Scala files, .tun files, or any frequency typed onto any key).
There are no samples: every string is calculated (a "modal" physical model), so everything is live: turn any knob
while notes ring and you hear the ringing notes change.

**MIDI:** notes + velocity, **sustain pedal CC64** (half-pedalling works: values in the middle damp partly),
**sostenuto CC66** (keeps only the keys held at that moment undamped), **soft pedal / una corda CC67** (softer,
darker, longer aftersound), **pitch wheel** (range = BEND), CC120 / 123 all notes off.

The window shows `v0.3.1 · build N · hash` top right (to check FL loaded the newest build), plus how many notes
are ringing and the pedal position. Hover anything: the help line at the bottom explains it.

**Right-click = FL Studio automation** (new 2026-12-17): right-click any knob, number bar or parameter box (piano type, tuning mode, layout) and FL's own menu for that parameter opens: *Create automation clip*, *Link to controller...*, *Edit events* and so on, without going through "Multilink to controllers". Where the control already had its own right-click items (remove a modulator...), those come first and FL's items follow under the "FL Studio" header. Works in the VST3 version (other DAWs that offer a parameter menu show theirs); without one, right-click does what it did before.

## PIANO TYPE + PRESETS (top bar)
**PIANO TYPE** picks the instrument. Each one has its own string / bar physics, hammer, damping, noises and its own
generated soundboard (body). Switching while notes ring crossfades.

| Type | What it is |
|---|---|
| **Concert Grand** | Long strings, wide dynamics, big warm body, long aftersound. |
| **Studio Upright** | Shorter strings (more inharmonic bass), boxier, more "plink", shorter sustain. |
| **Felt Piano** | A felt strip between hammers and strings: very soft, intimate, lots of key / felt noise. |
| **Honky-Tonk** | A bar upright: wide out-of-tune unisons, bright, rattly, uneven. |
| **Tine Electric** | Struck metal tines + pickup (the classic electric piano): bell attack, round body, "bark" when hit hard. |
| **Toy Piano** | Hammers on short metal rods: thin, glassy, inharmonic, short. |
| **Celesta** | Felt hammers on metal bars over wooden resonators: sweet, bell-like, music-box. |
| **Prepared Piano** | Objects between the strings (after John Cage): every key is different — bolts (gong-like), rubber (dead thud), screws (buzz), some untouched. PIANO # rearranges them. |
| **Glass Piano** | Struck glass bars: pure, cold, inharmonic shimmer. |
| **Cimbalom** | Hammered dulcimer: bright, metallic, long ringing, few dampers. |

**PRESET**: complete sounds (piano type + every knob). `<` `>` step through them. **A preset never changes your tuning
or your hand-set keys.** **SAVE** stores the current sound as your own `.ivorypreset` file (in
`Documents/Partial/Ivory Presets`); your presets appear in the menu under "Your presets". 24 factory presets:
Concert Grand, Bright Pop Grand, Warm Ballad Grand, Dream Hall, Studio Upright, Felt Diary, Honky-Tonk Saloon,
Lo-Fi Tape Upright, Tine Electric, Tine Bark, Toy Box, Celesta, Prepared, Glass Piano, Cimbalom, Bell Piano,
Gamelan Glass, Harmonic Strings, and (v0.3, using MOTION) Cassette Felt, Suitcase Tines, Chorus Tines, Ensemble Upright,
Endless Hall Grand, Seasick Toy.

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
| **RESONANCE** | Sympathetic strings: the other strings ring along, a shimmering halo after every note. Pedal down = all strings free: the sound blooms. Pedal up = only held keys and the damperless top. **The resonating strings follow your tuning** (microtonal resonance). 40 = natural, 100 = a big ringing cloud. |

## MOTION (v0.3)
What happens *after* the piano: the lush, moving, characterful sounds. All three are exactly "off" at 0.
| Control | What it does |
|---|---|
| **TAPE** | The whole piano (with its room) as if played from a worn tape: slow wow, a random drift and fast flutter, highs a little softer. 20–40 = a gentle lo-fi drift (a few cents), 60+ = clearly wobbly, 100 = a seasick, warped cassette (about ±25 cents). The wobble fades in over ~2 s when you turn it up (like a tape getting up to speed; no pitch jumps). |
| **CHORUS** | Stereo chorus / ensemble: moving copies of the sound, left and right moving in opposite directions. Shimmer and width: the 80s electric piano, the dreamy "pad piano". More = deeper and wider. |
| **TREMOLO** | The electric piano's stereo tremolo: the sound swings left ↔ right in **eighth notes of your song's tempo** (4.5 Hz if the host sends no tempo). 100 = full swing. Classic on Tine Electric. |

## CHARACTER
| Control | What it does |
|---|---|
| **LIFE** | Every strike a little different: loudness, hammer contact time, strike point, overtone balance, how the strings couple, a tiny pitch glide on loud hits, and timing (up to ~3 ms late at 100). 0 = every repeat identical (machine). |
| **AGE** | The instrument's fixed unevenness, key by key: keys a few cents out of tune, uneven hammers (some brighter), uneven levels, wider unisons, shorter sustain. 0 = brand new, 100 = tired bar upright. |
| **PIANO #** | Which instrument of this type (1–999): each number has its own overtone balance per key, its own tuning / voicing irregularities and its own soundboard (a different body sound and stereo picture). Clearly audible even at AGE 0; AGE makes the differences bigger. With Prepared Piano it also re-places the objects. |
| **BODY** | How much you hear through the soundboard / box: a real stereo body response (hundreds of wooden resonances, generated for each piano type and PIANO #). 0 = bare strings (thin, direct, mono-ish). |
| **MECHANICS** | The sustain pedal's noises: the rush of all dampers lifting (strings brushed into a quiet halo), the pedal thump, dampers landing again. |
| **RELEASE** | The key-release noise (damper felt landing, key returning). **20 = natural (very quiet)**, 0 = silent, 100 = clearly audible like a close-miked felt piano. (v0.1 had this too loud and fixed — this is the "hitback".) |

## OUTPUT
| Control | What it does |
|---|---|
| **TONE** | The lid: left = closed/dark, right = open/bright. |
| **WIDTH** | Stereo. + = player's view (bass left, treble right), – = audience view (flipped), 0 = mono. Spreads the keys across the stereo field and widens the soundboard (100 = very wide). |
| **WARMTH** | Soft tube-style saturation: rounder, thicker, a little grit on hard notes. Great on the tine electric and lo-fi sounds. 0 = clean. |
| **COMPRESS** | Glue compressor on the piano (before the reverb), with make-up gain. 0 = off. |
| **REVERB / ROOM** | Room sound level, and the room's size: studio (0) .. hall. Above ~80 the hall gets long and lush (ROOM 100 ≈ 8 s tail); every reverb line moves slowly so the tail shimmers instead of ringing metallic. |
| **VOLUME** | Output level (-36..+12 dB). Ivory leaves headroom: a mf melody peaks around -20 dBFS. A safety limiter keeps everything below -1 dBFS. |

## TUNING (right panel)
Pick a **SYSTEM** from one menu; only the settings that system needs are shown under it. Below them, Ivory writes the
scale it makes (in cents, 1200 = an octave) so you can see what you get.

| System | What it is | Settings |
|---|---|---|
| **Equal steps (EDO)** | N equal steps per octave. 12 = normal piano; try 19, 22, 24, 31, 53. | STEPS, OCTAVE (1200 = normal; 1210 = stretched, shimmering; 1901.96 with 13 steps = Bohlen-Pierce) |
| **Just intonation** | Pure 5-limit ratios (5/4 thirds, 3/2 fifths): chords on ROOT KEY ring beatless. | ROOT KEY |
| **Pythagorean / Meantone / Werckmeister III / Vallotti** | Historical tunings: pure fifths / sweet thirds / well-temperaments where every key has its own colour. | ROOT KEY |
| **Fits the piano's timbre** | **Calculated:** Ivory computes how rough every interval sounds *with this piano type's own overtones* (Sethares' dissonance curve) and puts the notes in the smoothest valleys. A normal grand gives something close to just intonation; Glass, Toy, Celesta, Prepared or high STIFFNESS give strange new scales where those instruments sound sweetest (often with a stretched or shrunk "octave"). Re-calculated whenever you change PIANO TYPE or STIFFNESS. | MAX NOTES |
| **Generator stack (MOS)** | **Calculated:** stack one interval (GENERATOR) again and again, fold it into the PERIOD, keep NOTES of them. 701.96 c = Pythagorean, 696.58 = meantone, 720 = 5-equal-like, 740, 680 ... sweep it while holding a chord. | NOTES, GENERATOR, PERIOD |
| **Harmonic / Subharmonic series** | Nature's scale: harmonics HARMONIC .. 2×HARMONIC (8 → 8/8, 9/8 ... 15/8). Subharmonic = the mirror (minor-ish). Set STIFFNESS 0 for perfectly fusing chords. | HARMONIC |
| **Slendro / Pelog / Bohlen-Pierce / Maqam Rast** | World scales (gamelan 5 and 7 notes, the 3/1-based BP scale, Arabic neutral thirds). | ROOT KEY |
| **Scala file / .tun file** | Your own files: **LOAD** a `.scl` (+ optional `.kbm` mapping) or a `.tun` (a frequency per key). Thousands of free scales: the Scala archive. **CLEAR FILES** forgets them. Files are saved in the FL project. | ROOT KEY (scale start when no .kbm) |

**EXPORT** (top right of the panel): saves the tuning you hear now as two files, `<name>.scl` (the scale: load it in Seed,
Strand or any microtonal synth) and `<name>.tun` (every key's exact frequency, your hand-set keys included). Default folder:
`Documents/Partial/Ivory Tunings`. Use it to keep a calculated tuning you found here.

Always there: **ROOT KEY** (the scale starts here and this key keeps its normal pitch, so you stay in tune with other
instruments — C4 by default), **A4 =** (concert pitch, 440), **BEND** (pitch-wheel range in semitones), **KEYS**:
"every key" (the scale goes up key by key) or "white keys only" (the scale walks up the white keys, black keys are silent —
easiest for 5–8-note scales). Every tuning change glides ringing notes to their new pitch (~20 ms). Keys set by hand in
the KEY EDITOR always win.

## KEY EDITOR (bottom)
Give any single key any frequency. Click a key (you hear it), or just play it on your MIDI keyboard / piano roll
while **FOLLOW MIDI** is lit — the editor jumps to the key you played. Then type into the box and press Enter:
- `300` or `300 Hz` → exactly 300 Hz
- `+15c`, `-3.5c` → move it by cents
- `3/2` → a ratio of the A4 frequency
- `auto` (or empty) → back to what the tuning says

**-10 c / -1 c / +1 c / +10 c** nudge the key — tune by ear while it rings. **RESET KEY** / **RESET ALL KEYS**
remove hand-set frequencies. Hand-set keys are **orange** (a bar on the key + an orange dot), always win over the
tuning mode, and are never stretched. The dots above the keyboard show how far each key is from normal 12-tone
tuning (±100 c; dots pinned to the edge are further away). Mouse wheel over the keyboard scrolls (all 128 MIDI keys).
The hand-set frequencies are saved with the FL project.

## How it works (short)
Each key is a set of up to 64 overtones ("modes"), each a decaying sine. Strings: f_n = n·f1·√(1+Bn²)/√(1+B)
(B from measured piano data, times STIFFNESS and the piano type). Bars / tines / rods: their own (non-harmonic) ratios
(free bar 1 : 2.76 : 5.40 : 8.93, clamped rod 1 : 6.27 : 17.5). Each overtone exists 2–3 times: a fast "prompt" copy
and slow, slightly detuned "aftersound" copies (the unison strings). Every key of every PIANO # gets its own small
overtone irregularities. The hammer is a soft low-pass whose corner rises with velocity and HARDNESS, times the
strike-point comb. Then: the soundboard (a generated stereo impulse response — hundreds of decaying wood resonances,
different left / right — run through a zero-latency convolution), sympathetic strings tuned to your tuning, tone,
warmth, compressor, tremolo, chorus, reverb, tape, volume, safety stage.
