# Maya — manual (v0.5.0)

Maya turns pictures into living light that the music moves. Load an image (a face, a figure, a forest, a
god), and Maya rebuilds it out of **glowing dots and lines** in 3D space. Untouched, you see the picture's
shapes and contours; turn the knobs, or let the audio turn them, and it flows, swirls, explodes, glitches,
mirrors into a kaleidoscope, dissolves into smoke and comes back, or morphs into the next picture.

It is an **effect**: put it on any mixer track (or the master). The audio passes through **untouched**
(bit-identical); Maya only listens. The picture lives in the plugin window: make the window big, press
**HIDE** (or double-click the picture) to see only the picture. To make a **video file** of it (with the
song), use the **VIDEO** tab (since v0.5).

Everything is a knob FL can automate, and every knob can also be driven by the music (AUDIO tab), so a
track's journey (dark kicks -> sacred light) can be a picture's journey too.

Why it is light on the computer: all the moving happens on the graphics card. The processor only does a
small band analysis of the audio (about 1 % of one core) and sets ~40 numbers per frame. If the picture is
not smooth, lower **QUALITY** (LOOK tab) or **DENSITY** on the layers.

## The window
- **Picture** (left): the live output, at your screen's refresh rate. Double-click = hide / show the panels.
- **MODULATORS** (middle, the side panel): the 4 listeners and the 2 slow sources, each with a coloured
  **handle** (the dot) and the list of knobs it moves. **MOD** (top right) shows / hides it.
- **Header**: version + build (check that FL loaded the newest one) and the frames per second right now.
- **Tabs**: LAYER 1 (back), LAYER 2 (middle), LAYER 3 (front), LOOK (the whole picture), AUDIO (the full routing list),
  VIDEO (make a video file).
- **Black bars** around the picture = the shape of the video you would export (VIDEO tab, FRAME). Turn SHOW FRAME off
  there to fill the window again.
- Every knob: drag up / down, **double-click = default**, hover = help text.
- **Scrolling the page** with the mouse wheel never turns a knob the pointer passes over: a knob, menu or
  scope only takes the wheel when the pointer has rested on it for a moment (about 1/3 s) and the page
  was not just scrolled. To scroll a knob's ring or a menu on purpose, hold still on it, then scroll.
- **Modulation on the knob**: each source that moves a knob draws a **coloured arc** around it (in the source's
  colour) from the knob's position to as far as that source can push it. The **white dot** = where the music
  has pushed it right now. **Drag the coloured ring** up / down = how much (Shift = fine; mouse wheel on the
  ring works too). **Right-click** a knob = what moves it: pick which route the ring edits, invert, remove,
  or add a source; below that, **FL's own menu for the knob** (Create automation clip, Link to controller...),
  so no "Multilink to controllers" is needed.
- **Right-click** on any menu (MORPH, MOOD, ...), a listener's window (frequency / width), LEVEL / HITS, RNG / ATK /
  REL, and the AUDIO tab's source / target / amount = FL's menu for that setting. (Maya Ear has nothing to automate.)

## Layers (LAYER 1 / 2 / 3)
Three layers are drawn on top of each other: 1 at the back, 3 in front. Each has its own 4 images and its
own knobs, so a forest at the back can melt into a mirror while a figure in front stays still and only pulses.
At start Maya is **plain**: one picture (Light being) on layer 1, every other slot empty, every effect knob at
0 and **nothing modulated**. Load pictures, turn knobs, drag listeners onto knobs.

### Images and videos
- **4 slots**, each holds a picture or a **video**. **Click** a slot = select it (its ADJUST panel opens below).
  **Click it again, or right-click** (or click an empty slot) = menu: *Load image file...* (png, jpg, gif, bmp),
  *Load video file...* (mp4, mov, m4v, wmv, avi, mkv, webm, mpg), a **Built-in** picture (Mandala, Eye,
  Light being, Nebula, Tunnel), or *Empty*. You can also **drag a file from Explorer onto a slot**.
  A red frame = the slot showing now; a white frame = the slot selected for ADJUST; a small red dot = that
  slot's conversion was changed. **PNG cut-outs with a transparent background work best for figures**:
  transparent parts get no dots at all. Pictures are shrunk to 512 px and **saved inside the FL project**.
- **Videos**: every frame becomes its own dot cloud, so the moving picture is rebuilt from dots the same way
  (65 000 dots per frame). While a video loads, the slot shows a progress bar; it is shrunk to 384 px and held
  in memory (about 240 MB at most: very long videos keep fewer frames per second). No sound is used.
  Videos are **not** copied into the project, only their path: if you move the file, load it again.
  Windows reads the formats Windows itself can play (mp4/mov with H.264 always work; mkv/webm need the
  free Windows video extensions). A red message in the slot says if a file could not be read.
- **IMAGE** (1 .. 4): which slot is shown. In between = the dots **travel from one picture to the next**. Each
  dot goes to a dot in the **same region** of the next picture (top-left dots go to the top-left, ...), so you
  can watch the old form crawl into the new one instead of everything swapping across the screen. An
  **empty** slot = the dots scatter out into nothing, so you can morph a picture into the void and back.
  Automate it for a story. Morphing to or from a video works too.
- **MORPH** (how the dots travel when IMAGE changes; lines follow the same way):
  - *Fade*: the old picture fades out, the new one fades in (no travel).
  - *Fly*: each dot leaves at its own moment and swings out into 3D on the way (v0.1-v0.3's morph).
  - *Crawl* (default): a wave front sweeps across the picture; behind it the dots crawl along wriggling
    paths to their new place and the lines wriggle and lift as the front passes.
  - *Swarm*: the dots swirl around in a flock on curved paths, then settle into the new form.
  - *Melt*: the old picture drips down like wax, the new one grows up out of the drips.
  - *Burst*: the old picture blows outward, then everything implodes into the new form.
- **MORPH TIME** (0 .. 10 s, default 1.5 s): how long one step of IMAGE takes. Turn IMAGE from 1 to 2 (a click,
  an automation jump, a hit from a listener) and the dots take this long to get there, at a steady pace, so the
  journey can be seen. 0 = IMAGE follows the knob almost at once (as before v0.4): then turning IMAGE slowly
  by hand or with automation is the journey.
  Projects saved before v0.4 open with MORPH Fly and MORPH TIME 0, so they look exactly as they did.
- **FLY**: how far the dots swing out on their way, in every MORPH style.
- **LIGHT**: brightness of the whole layer. 0 = layer off (costs nothing; hidden videos are not converted).
- **VID SPEED** (-2 .. 2): playback speed of this layer's videos. 1 = normal, 0 = frozen, negative = backwards.
  Changing it while playing never jumps. Can be driven by the music (AUDIO tab).
- **VID CLOCK**: *Free* = the video runs all the time, looping. *Song* = the video follows **FL's song position**
  (times VID SPEED): press play from the same spot and you get the same frames, so it can be screen-recorded
  in sync with the track; stopped = frozen.

### Adjust (the conversion of the selected slot)
How a picture or video is turned into dots, per slot. Change it until you like it; the small preview shows the
result (checkerboard = gone, no dots there) and the main picture updates within a moment. Saved with the project.
- **EXPOSURE** (stops): brighter / darker before anything else.
- **CONTRAST**: around mid grey. High contrast + a dark background = the background sinks into black.
- **BLACK / WHITE** (levels): everything darker than BLACK becomes black (= no dots), everything brighter than
  WHITE becomes full white. Raising BLACK is the quickest way to clean up a murky background.
- **MIDTONES**: brighter or darker middle greys without touching black and white.
- **SATURATION**: 0 = grey, 100 % = as loaded, 200 % = extra colourful.
- **CONTOURS**: where the dots go. 0 = only by brightness (filled areas), 100 % = normal, 200 % = mostly on
  edges (a line drawing).
- **BORDER / SHAPE / ROUGH**: dissolves the edges of the picture so it doesn't look like a square card
  (great for photos and videos that fill their whole rectangle). **BORDER** = how much of the edge goes
  (0 = the whole rectangle). **SHAPE**:
  - *Oval*: a soft oval vignette (v0.2-v0.3's EDGE FADE; old projects keep their setting).
  - *Soft square*: the same distance faded in from every edge, corners stay square-ish.
  - *Circle*: a round window, round on screen even on a wide picture.
  - *Torn*: a ragged, torn-paper edge.
  - *Smoke*: an oval whose edge is warped into wisps with a long soft falloff.
  - *Dust*: towards the edge the picture breaks into scattered grains.
  **ROUGH** = how ragged / wispy / grainy the edge is (Torn, Smoke, Dust).
- **KEY**: removes the background. *Dark* = dark areas disappear, *Light* = light areas disappear (white studio
  backgrounds), *Background colour* = the colour found around the picture's border disappears (a green screen,
  a blue sky, a flat wall). **KEY AMOUNT** = how much counts as background, **KEY SOFT** = how soft its edge is.
- **INVERT**: negative picture (dark becomes bright, so it gets the dots).
- **ROTATE 90**: turns the picture exactly a quarter turn clockwise per click (90, 180, 270, back to 0; the angle
  shows below). **FLIP <>** mirrors it left-right, **FLIP UP/DN** upside down. Use these, not SPIN, when a
  picture or video comes in sideways or upside down. (Phone photos are turned upright by themselves since
  v0.4.2: Maya reads the photo's orientation tag.)
- **RESET**: back to how the slot was loaded.

### Draw
- **DOTS**: the dot cloud. The picture is rebuilt from up to 131 000 dots, placed where it is bright and,
  even more, on its **edges**, so contours read clearly. Dots on edges are a little bigger and brighter.
- **LINES**: scan lines: horizontal lines across the picture, lifted towards you by its brightness. Together
  with TILT this is the classic "3D face made of lines" look.
- **MESH**: adds vertical lines to the scan lines = a wire mesh.
- **DENSITY**: number of dots (2 000 .. 131 000) and of lines (24 .. 200 rows). Lower = lighter on the computer
  and more abstract. The picture stays whole, only sparser.
- **SIZE**: dot size.
- **BLEND**: *Glow* = light adds up (bright, psychedelic, best on black). *Solid* = the layer covers what is behind it.

### Form
- **DEPTH**: the 3D relief: bright parts come towards you (right) or sink in (left). Turn the layer (TILT /
  TURN) or the camera (ORBIT) to see it.
- **DARK CUT**: hides the dark parts: only brighter shapes remain. Turn it up and slowly down = a figure
  **appears out of the dark**.
- **SIZE ALL**, **MOVE X / Y**, **DISTANCE**: size and place of the layer (DISTANCE left = further away).
- **TILT** / **TURN**: tilts forward / back and turns left / right, up to 90 degrees.
- **SPIN**: keeps rotating the layer (speed, direction). Where it stopped is kept when the window closes or
  moves to another screen (since v0.4.2). For an exact upright picture use ADJUST ROTATE / FLIP instead.
- **RESET POSITION** (button): this layer back to the middle: SIZE ALL, MOVE X / Y, DISTANCE, TILT, TURN and SPIN to
  their defaults, and a SPIN-turned picture glides back upright. (Each knob alone: double-click it.)

### Motion
- **FLOW**: the dots drift on a slowly moving liquid current. **LIQUID**: the current's size: left = big slow
  waves, right = fine turbulent detail.
- **SWIRL**: twists the picture around its centre (strongest in the middle). Left / right = direction.
- **WAVE**: rings run out from the centre through the depth.
- **EXPLODE**: every dot is pushed outwards in 3D (some much further than others). Driven by a kick = the
  picture bursts on every hit and falls back.
- **DISSOLVE**: dots break away one by one and drift off like smoke. 1 = gone. Turn back = they come home.
- **GLITCH**: horizontal slices jump sideways, blocks snap to a coarse grid, the depth jitters. A new pattern
  about 11 times per second (follows SPEED).
- **MIRROR**: kaleidoscope. The picture is folded into SEGMENTS mirrored pairs; in between, the copies fade in.
- **SEGMENTS** (2 .. 12): how many mirrored pairs. More segments = more dots to draw (x2 per segment).

### Colour
- **COLOUR**: 0 = the picture's own colours, 1 = painted with the **mood** colours by brightness (dark parts
  get the mood's dark colour, bright parts its brightest).
- **HUE**: turns all colours around the colour wheel.

## LOOK (the whole picture)
### Mood
- **MOOD A / MOOD B**: two colour palettes (Blood, Ember, Acid, Holy, Void, Toxic, Ultraviolet, Mono, Sunrise, Rave).
- **JOURNEY**: blends from mood A (0) to mood B (1). Default Blood -> Holy: automate JOURNEY across a track
  to travel from dark red into white-gold light. The strip under it shows the colours right now.
### Trails (the picture's memory)
- **TRAILS**: every frame keeps a fading copy of the last one: light trails, smears, smoke. A still picture
  does not get brighter, only what moves leaves trails. The four knobs below only work with TRAILS up:
- **TUNNEL**: the trails zoom: right = they fly towards you (tunnel), left = they fall into the centre.
- **TWIST**: the trails rotate every frame: spirals.
- **MELT**: the trails ripple like liquid / heat haze.
- **RAINBOW**: the trails change colour every frame: rainbow echoes.
### Camera
- **ZOOM**, **ORBIT** (the camera circles around the scene on its own: shows the 3D depth), **CAM TILT**
  (look from above / below), **SHAKE** (best driven by a kick), **SPEED** (how fast everything that moves by
  itself moves: flow, spin, orbit, glitch steps; 0 = frozen time).
### Lens
- **BLOOM**: glow around bright things. **CHROMA**: red / green / blue drift apart towards the edges.
  **FLASH**: lights everything up in the mood's brightest colour (best driven by a kick).
  **EXPOSURE**: overall brightness. **VIGNETTE**: dark corners. **GRAIN**: film grain.
- **QUALITY**: render resolution: Full, 3/4, 1/2. Lower = much lighter on the graphics card.

## AUDIO (how the music moves the picture)
### Single tracks: MAYA EAR
A plugin on the master only ever gets the finished mix: FL has already added all tracks together, so no plugin
can pick the kick back out of it. That's what **MAYA EAR** is for (it comes in the same download, next to
Maya.vst3). Put a Maya Ear on every track that should move the picture: the kick, the bass, the hats...
- It passes the sound through untouched and costs almost nothing.
- Its **name** is what Maya shows. It takes FL's mixer track name by itself if FL passes it on; otherwise type one
  (Enter) or click a role: **KICK, SNARE, HATS, BASS, LEAD, PAD, VOCAL, FX**. Two Ears with the same name are
  heard as one (e.g. "Drums" on three drum tracks).
- The line at the bottom says whether a Maya is open and whether one of its listeners hears this Ear.
- Maya and the Ears talk through a tiny shared file in Windows' temp folder (no routing, no sidechain).

### MODULATORS (the side panel)
- **AUTO-ROUTE EARS**: one click: listeners 1-4 go onto the Ears found (kick first, then bass, hats, snare,
  vocal, lead, pad, others), each with a starting routing for its role: **kick** pumps the picture (layer 2 SIZE,
  ZOOM, a little FLASH and EXPLODE; HITS), **bass** brings light and dark (EXPOSURE, BLOOM, layer 1 FLOW and
  LIGHT; LEVEL), **hats** throw layer 3 in on top plus layer 2 GLITCH and CHROMA (HITS), **snare** explodes and
  shakes, **vocal** swirls and colours, **lead** liquid + rainbow, **pad** trails + journey. It replaces what the
  listeners moved before (Slow wave / Drift routes stay). Then change anything.
- **A listener card** (1-4, each its own colour):
  - **handle** (the coloured dot): drag it onto any knob = that knob now moves with this listener (+30 %
    to start). Drop it on the same knob again = nothing new (change the amount on the ring).
  - **input** (button at the top right): *This track* (what Maya sits on), *Sidechain*, or any **Maya Ear** by
    name. An Ear that is missing right now (track not loaded yet) is kept and heard again when it comes back.
    Choosing an Ear opens the window to the whole spectrum (its track is already just that sound).
  - **spectrum**: what it hears (30 bands, 25 Hz left .. 20 kHz right); the tinted part = its window.
    **Drag left / right** = which frequencies, **up / down** = how wide; **mouse wheel** = width. The bar on the
    right = its output right now.
  - **LEVEL / HITS**: *Level* follows the loudness (swells, bass lines). *Hits* only reacts to sudden jumps
    (kicks, snares, hats): one pulse per hit.
  - **RNG** (range): contrast, how many dB below the recent peak count as 0. Small = only the loudest moments.
    **ATK / REL**: how fast it rises / falls back (Hits: REL = how long one hit lasts). Drag sideways, double-click = default.
  - **route list**: every knob it moves, with the amount. **Drag sideways or scroll** = amount, **click** = show that
    knob's tab, **double-click or right-click** = remove.
  - A listener levels itself against its own recent peak, so quiet and loud tracks both move the picture.
- **SLOW WAVE** (one smooth cycle per 12 s) and **DRIFT** (slow random wandering): no audio, same handle + routes.

### AUDIO tab: every route in one list (16 slots)
Each row: **source** -> **target**, **amount** (-100 % .. +100 % of the target's whole range, added to where the knob
is; double-click = 0); the bar on the right = how much it pushes right now. **Scroll the mouse wheel over a
TARGET** = step through every knob, live: the fastest way to see what each one does. Same on SOURCE.
Below: **SEND TO** (only for a Maya on another track; it then appears as "Send A-D" in the input menus. Maya
Ear does this job and is much lighter). Old projects (v0.1/v0.2) keep their sends and their routing.

## VIDEO (make a video file)
Maya records exactly what it shows into an **.mp4** (H.264 picture + AAC sound: plays everywhere, uploads to YouTube,
Instagram, TikTok). There is no timeline to edit: **the song is the timeline**. Your FL automation, the music and the
listeners decide what happens when, exactly as you see it while the song plays. Maya on the **master** = the video
gets the whole mix as its sound.

**Video file**
- **FRAME**: shape and size. 16:9 1920x1080 (YouTube HD), 16:9 1280x720 (fast, small), 16:9 3840x2160 (4K, heavy),
  9:16 1080x1920 (phone: Reels / TikTok / Shorts), 1:1 1080x1080 (square post), 4:5 1080x1350 (Instagram feed),
  21:9 2560x1080 (cinema wide). The picture window shows this shape with black bars, so you see what goes in.
  The picture is re-drawn for the shape (a 9:16 video is not a cut-out of a wide one): place layers with
  MOVE X / Y, SIZE ALL, ZOOM to fit it.
- **FPS**: frames per second. 30 = standard, 60 = extra smooth (twice the work), 24 / 25 = film.
- **QUALITY**: how much data per second. Maya's thousands of fine dots need a lot: Good (small file),
  High (good for uploading; 1080p30 = about 12 Mbit/s, 90 MB per minute), Max (archive quality).
- **AUDIO**: on = the song is in the video. Off = picture only (to put under the audio in a video editor).
- **SHOW FRAME**: the black bars in the window when not recording (while armed / recording they are always on).
- **SAVED IN**: the folder (default: your Videos folder, subfolder Maya). **CHOOSE...** another, **OPEN** shows it.
  Files are named "Maya <date> <time>.mp4", never overwritten.

These settings are saved with the FL project. They are not automatable (they're not knobs).

**Record** (REC ARM, STOP, SHOW FILE)
1. Press **REC ARM** (it lights up). Nothing records yet.
2. Then either:
   - **Live**: press **play** in FL. Maya records while the song plays; **stop** FL (or press STOP) = the file is saved.
     You can twist knobs, switch pictures, record automation while it records: it all goes in. If the computer
     can't draw the picture fast enough at that size, a frame is shown twice (the status line counts them). The
     sound and timing stay exact either way.
   - **Perfect**: **export the song in FL** (File > Export > WAV / MP3, as usual). FL then renders the song
     slower or faster than real time, and Maya draws **every single frame at exactly its moment** of the song:
     any size, 4K at 60 fps on a slow laptop, no frame missing, the kick lands on the frame. **Keep Maya's
     window open** (not minimised) while FL exports: the drawing happens there. When FL is done, the video is saved.
3. The status line says what is happening ("REC 0:42 ...", "Saving the video...", "Saved: Maya ... .mp4 (3:12)").
   **SHOW FILE** opens the folder with the last video selected.

Good to know:
- Recording starts where the song starts playing / exporting: export the whole song (or play from the start) for
  a full video. A looped pattern keeps recording until you stop.
- Effects that move by themselves (SLOW WAVE, DRIFT, video slots on VID CLOCK Free, SPIN) start from wherever they
  are when you press play. For two identical renders: VID CLOCK Song for videos, and press RESET POSITION first.
- The video's picture is always full resolution (QUALITY on the LOOK tab only lightens the live window).
- 4K and 60 fps live can be too much for a laptop: use FL's export for those (perfect at any speed).
- If FL's export finishes but the status says the window stopped drawing: the Maya window was closed or hidden
  during the export; open it and export again.

## Tips
- First minute: MAYA EAR on kick, bass, hats (click the role buttons), Maya on the master, AUTO-ROUTE EARS, play.
- Figure out of the dark: layer 2 DARK CUT 70 % -> 5 % over 8 bars, MOOD Blood.
- Dark to light: automate JOURNEY 0 -> 100 % and IMAGE 1 -> 2 across the breakdown.
- Psychedelic tunnel: TRAILS 80 %, TUNNEL 40 %, RAINBOW 30 %, a listener on the kick -> EXPLODE.
- Background gone: select the slot, KEY Dark or Background colour, raise KEY AMOUNT until only the subject
  is left (preview), then BLACK up a little to clean the rest.
- No more square cards: select the slot, SHAPE Smoke or Torn, BORDER 30-60 %, ROUGH up for more raggedness.
- A watched transformation: MORPH Crawl or Swarm, MORPH TIME 4-8 s, then jump IMAGE 1 -> 2 on the drop.
- Video in time with the track: VID CLOCK Song, then VIDEO tab: REC ARM and export the song in FL.
- Phone video: VIDEO tab, FRAME 9:16; the window shows the tall frame; SIZE ALL / ZOOM until the figure fills it.
- Forest in a mirror behind a still figure: layer 1 = forest, MIRROR 100 %, SEGMENTS 6, FLOW from the bass;
  layer 2 = the figure (PNG cut-out), BLEND Solid, nothing modulated but SIZE from the kick.

## Good to know
- **Second screen / different display scaling**: when the window moves to a screen with another scale (e.g. laptop
  125 %, monitor 100 %), Maya re-creates its picture window after a moment so it fits again. If something still
  looks off, resize the plugin window by its corner once.
- **Video cost**: each visible video slot rebuilds its dots for every video frame (about 3-10 ms per frame on a
  laptop core since v0.4.2, whatever the ADJUST settings). Many videos at once: lower DENSITY or QUALITY.

## Not yet (ideas for next versions)
Video slots: start / end points, speed, tempo sync (land the punches on the kick); a pop-out full-screen window,
presets, more image styles (connected "plexus" lines, shards, ASCII), painted masks (choose which parts become dots),
MIDI-triggered scene changes.
