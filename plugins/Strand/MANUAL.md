# Strand manual (v0.2.1)

Every control in Strand: what it does, how it works inside, and something to try. Written so it can
be read out as a tutorial. Hover any control in the plugin for a short version of the same text.

---

**Right-click = FL Studio automation** (new 2026-12-17): right-click any number box, switch or choice in the snap / feel / sampler rows (the partial picture keeps its own menu) and FL's own menu for that parameter opens: *Create automation clip*, *Link to controller...*, *Edit events* and so on, without going through "Multilink to controllers". Where the control already had its own right-click items (remove a modulator...), those come first and FL's items follow under the "FL Studio" header. Works in the VST3 version (other DAWs that offer a parameter menu show theirs); without one, right-click does what it did before.

## 1. The idea in one minute

Any sound can be described as a pile of **pure sine waves** ("partials" or "overtones"), each with its
own pitch and loudness that change over time. A sung note is a low sine (the **fundamental**, the note
you hear) plus many quieter ones above it at 2x, 3x, 4x... its frequency; their balance is the timbre.

Strand **takes a recording apart into those partials** (it finds up to 4096 of them), draws them as
lines, and plays the sound back by running **one sine oscillator per partial**. Because every
overtone is its own oscillator, each one can be moved, snapped to a scale, muted or redrawn, live,
even while a note is held. What sine waves cannot describe (breath, consonants, hiss) is kept as a
separate **Breath** layer and mixed back in.

Pitch and time are separate numbers inside Strand, so changing the speed never changes the pitch,
and retuning never changes the timing.

---

## 2. The header (top row)

| Control | What it does |
|---|---|
| **SELECT** | The normal mouse tool: select, move, make partials louder or quieter (section 4). |
| **MELODY PEN** | Draw the melody you want over the picture. The whole sound follows your line (section 5). |
| **PARTIAL PEN** | Draw brand-new overtones anywhere (section 6). |
| **LOAD AUDIO** | Load WAV, AIFF, FLAC, OGG or MP3 (first 60 s). You can also drop a file anywhere on the window. Analysis takes a fraction of a second per second of audio. |
| **DEMO VOICE** | Back to the built-in synthetic voice (a sung glide that sits *between* the piano keys on purpose, so snapping is easy to hear). |
| **PLAY** | Plays the sound at its recorded pitch (the ROOT KEY). FL's piano roll and your MIDI keyboard play it too. |

The text next to the title shows the file name, its length and how many partials were found.
The bottom-right corner shows the **version and build number**: check it after installing a new
build to be sure FL loaded the new one.

**Saved in your FL project:** every setting, the file's *path* (not the audio: keep the file where
it is), all hand edits, the drawn melody line, the drawn partials, and a loaded .scl scale. If the
file has moved, Strand shows the demo voice and says "File not found".

---

## 3. The picture

- **Left to right = time**, **bottom to top = pitch** (like a piano roll; the labels on the left are
  the notes of the current scale, FL naming: middle C = C5).
- **Grey cloud** in the background = a plain spectrogram of the recording.
- **White lines** = the partials where they were recorded. Brighter = louder.
- **Orange lines** = where a partial sounds **now** (after snap, spread, hand moves, melody changes).
  When something moved a partial, its white line stays as a faint ghost so you can compare.
- **Horizontal lines** = the notes of the scale (brighter = octaves). With *Harmonics of the voice*
  they become curves that follow the melody.
- **Strip on top** = the START and END handles (drag them).
- **White vertical line** = where the newest note is playing.
- **Dotted white line** (MELODY PEN) = the melody Strand detected. **Thick orange** = your drawn
  line. **Thin orange** = where the fundamental goes now.

Navigation (any tool): **mouse wheel** = zoom pitch, **Ctrl + wheel** = zoom time, **Shift + wheel**
= scroll up/down, **middle-button drag** = move around, **double-click empty space** or **RESET ZOOM** =
show everything.

---

## 4. SELECT tool: editing partials by hand

| Mouse | Effect |
|---|---|
| Click a line | Select that partial (the info line below the picture shows its pitch, note, move and level). |
| Shift + click | Add / remove from the selection. |
| Drag on empty space | Box-select everything inside. |
| Drag a selected line up / down | Retune it (all selected move together). **Shift** = 10x finer. |
| Alt + drag up / down | Louder / quieter (4 px per dB). |
| Double-click a line | Mute / unmute it. |
| Right-click | Menu with the actions below. |

Buttons under the picture (they act on the selection):

- **MUTE** / **UNMUTE ALL**: silence partials / bring all back.
- **SOLO**: hear only the selected partials (mutes all others). Great for finding "the" overtone.
- **QUIETER / LOUDER**: 3 dB steps.
- **NO SNAP**: keeps the selected partials out of the snap, so they can sit between the notes while
  everything else is snapped (one "wrong" overtone in a perfectly tuned sound).
- **RESET**: back to as recorded (position, level, mute). A *drawn* partial is deleted instead.
- **SELECT ALL**, **RESET ZOOM**.

Try: SOLO the 3 lowest lines of a vocal, then drag the 2nd one a semitone up: the vowel turns into a
strange chord.

---

## 5. MELODY PEN: draw-it-yourself auto-tune (new in v0.2.0)

**What it does:** you draw where the voice's melody should go, and the whole recording follows. The
dotted line is the melody Strand found; draw your own line over or near it. Every overtone is moved
by the same amount as the fundamental, so the voice keeps its timbre (it sounds like the same singer
singing your melody, not like each overtone sliding around separately).

- **Left-drag** draws (fast strokes are joined with straight lines, so no holes).
- **Right-drag** (or Alt-drag) **erases** that part of the line: there the voice goes back to its own melody.
- **CLEAR MELODY LINE** (Feel row) erases everything.
- Only where you drew is affected. The line is saved with the project.

**How it works:** while analysing, Strand estimates the fundamental at every moment from the
partials (a "harmonic sieve": it looks for the pitch whose whole-number multiples explain the most
loudness). Your line says where that fundamental should be; the difference is added to every partial
of the recording at that moment.

**Drawn melody %** (Feel row): 100 = exactly your line, 0 = the sung melody, 50 = half way (in
pitch). Changes are heard live on held notes, so automating it morphs between sung and drawn.

**Combine with the snap:** set *What snaps* to **The melody** and switch SNAP on: draw roughly and
the snap makes it land exactly on notes (with GLIDE deciding how robotic the steps are).

---

## 6. PARTIAL PEN: draw new overtones (new in v0.2.0)

**What it does:** draws a brand-new pure sine anywhere in the picture, as long and as curvy as you
draw it. It sounds at once (also on a held note) and afterwards it is a normal partial: select it,
move it, change its level, mute it, snap it. It starts at about 9 dB below the loudest partial of the
sound and fades in and out over a few milliseconds so it never clicks.

- Up to **64** drawn partials per sound (the info line shows how many are used).
- **RESET** on a selected drawn partial deletes it; **DELETE DRAWN** (Feel row) deletes all of them.
- Drawn partials have no melody of their own, so the MELODY PEN and Melody % do not move them, and
  with *What snaps = The melody* they are still snapped one by one.

Try: on a drum loop, draw one long line at a low note: an instant tuned sub under the drums. Or draw
a line that slowly rises across a whole vocal phrase: a "ghost" whistle that you can snap to a scale.

---

## 7. Snap row

**SNAP TO ...** (the big button): THE main switch. Pulls every partial onto the nearest note of the
**Scale**. The button names the target ("SNAP TO 12-EDO", "SNAP TO HARMONICS", the .scl name).

**Amount %**: how far the partials are pulled. 100 = exactly on the notes, 50 = half way (in pitch),
0 = as recorded. Smoothed, so sweeping it is click-free.

**Scale**: what the snap pulls onto.
- **Equal steps**: STEPS / OCTAVE equal notes per octave, anchored on C. 12 = piano.
- **Scala file**: any scale from a .scl file (LOAD .SCL). Thousands of scales exist (the Scala
  archive at huygens-fokker.org). **Seed's EXPORT .SCL** writes one, so this is how a Seed / Sane
  calculator scale gets into Strand. The keyboard plays one scale note per key.
- **Harmonics of the voice**: every overtone is pulled onto an exact whole-number multiple of the
  sound's own melody, moment by moment. Rough, noisy or slightly out-of-tune sounds become pure and
  organ-like, while keeping their melody. Grid lines become curves that follow the melody.
- **Harmonics of the key**: every overtone is pulled onto the overtones of the key you are playing
  (A3 = 110, 220, 330, 440 Hz...). Any sound, even drums or noise-like material, turns into that note.
  Play chords for chords of re-pitched sound.

**Steps / octave** (1-72): for *Equal steps*. 12 = piano; 24 = quarter tones; 5 and 7 = obviously
"wrong"; 19, 31 = subtle. The keyboard then plays one step per key, so 24-EDO needs two keys per
semitone.

**LOAD .SCL**: choose a .scl file; Strand switches the Scale to it.

**What snaps**:
- **Every overtone**: each partial is snapped on its own. This is the weird one: the timbre itself is
  tuned, voices turn into chords, organs or bells, because the overtones land on scale notes instead of
  on the voice's own harmonics.
- **The melody**: only the fundamental is snapped and all overtones move with it. That is a classic
  auto-tune that keeps the voice natural.

---

## 8. Feel row

**How to snap** (for *Every overtone*):
- **Whole partial**: each partial is shifted as one piece so its average lands on a note; its own
  slides and vibrato stay (see KEEP MOTION). Soft, natural.
- **Every moment**: each partial is forced onto the nearest note at every instant, so slides become
  stairs (hard auto-tune, for every overtone separately). *The melody* always works this way.

**Glide ms**: *Every moment* and *The melody*: how fast a partial moves when it changes note.
0 = hard robotic steps, 50-150 = singer-like slides, 500 = lazy portamento.

**Keep motion %**: *Whole partial*: how much of each partial's own movement survives. 100 = all of
it, 0 = every partial becomes a perfectly flat line (organ / synth pad from a voice).

**Spread %**: distance between the partials, around the sound's lowest tone. 100 = as recorded.
Below 100 squeezes the overtones together (darker, bell-like, inharmonic); above 100 pulls them apart
(metallic, alien). With SNAP on the result still lands on the scale.

**Melody %** (new): size of the melody's moves, around the melody's centre. 100 = as sung, 0 = one
flat pitch (monotone robot), 50 = half the intervals, 200 = every interval twice as big, **negative
= the melody upside down** (where the singer went up, the sound goes down). The timbre stays.

**Drawn melody %** (new): see section 5.

**CLEAR MELODY LINE** / **DELETE DRAWN**: erase the drawn melody / all drawn partials.

---

## 9. Sampler row

**Start % / End %**: the part of the sound that plays (also the two handles above the picture).

**Loop**: repeat START..END while the key is held.

**Speed %**: playback speed **without changing the pitch**. 100 = as recorded, 50 = half speed,
**0 = frozen** on START (move START to scrub through the sound), negative = backwards. Because the
oscillators are separate from time, even extreme slow-downs stay smooth; the Breath layer uses
scattered grains when slowed.

**Root key**: the key that plays the sound at its recorded pitch. Other keys transpose it (by scale
steps: see Steps / octave and Scala) without changing the timing.

**Tune st**: transposes everything in semitones (before the snap).

**Breath %**: level of everything that is NOT a partial: breath, consonants, "s" sounds, hiss. It is
never retuned. 0 = only the pure partials (very synthetic), 200 = extra breathy.

**Width %**: stereo. Every other partial goes left / right. 0 = mono, 100 = fully split.

**Attack ms / Release ms**: fade-in when a key goes down, fade-out after it is released.

**Gain dB**: output level. A safety limiter (just below 0 dBFS, with NaN and DC protection) is always
on and cannot be switched off: it protects your ears when experiments go wrong.

MIDI: notes, velocity (louder), pitch bend (+-2 semitones) and the **sustain pedal** (CC 64) work.
8 notes at once.

---

## 10. Recipes

1. **Instant vocal chord pad**: load a sung note, SNAP on, Every overtone, Whole partial, Keep motion
   0, Speed 0 + Loop, then play chords.
2. **Natural auto-tune**: What snaps = The melody, Glide 40 ms, SNAP on. Use the MELODY PEN to fix
   single notes by hand.
3. **Robot**: Melody 0 %, Breath 30 %, then play a melody on the keyboard: the voice speaks on your notes.
4. **Upside-down singer**: Melody -100 %.
5. **Pure-ify any sound**: Scale = Harmonics of the voice, SNAP on, Amount 100.
6. **Turn drums into notes**: load a drum loop, Scale = Harmonics of the key, SNAP on, play bass notes.
7. **Alien choir**: Spread 160 %, Width 100 %, Steps 7, SNAP on, Every moment, Glide 120 ms.
8. **Ghost line**: PARTIAL PEN, draw a long curvy line high above a vocal, SNAP on.

---

## 11. Limits and honest notes

- The melody is detected from the partials; on chords, heavy reverb or noisy drums it can be unclear.
  Unclear moments hold the last clear pitch (those parts are not shown as dotted).
- Only the first 60 s of a file are used. Only mono analysis (stereo files are mixed down).
- Up to 128 partials sound at the same moment per note (the quietest are dropped beyond that).
- The FL project stores the file path, not the audio.
