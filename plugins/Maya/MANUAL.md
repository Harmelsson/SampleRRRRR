# Maya — manual (v0.2.0)

Maya turns pictures into living light that the music moves. Load an image (a face, a figure, a forest, a
god), and Maya rebuilds it out of **glowing dots and lines** in 3D space. Untouched, you see the picture's
shapes and contours; turn the knobs, or let the audio turn them, and it flows, swirls, explodes, glitches,
mirrors into a kaleidoscope, dissolves into smoke and comes back, or morphs into the next picture.

It is an **effect**: put it on any mixer track (or the master). The audio passes through **untouched**
(bit-identical); Maya only listens. The picture lives in the plugin window: make the window big, press
**HIDE** (or double-click the picture) to see only the picture, and screen-record it for a video.

Everything is a knob FL can automate, and every knob can also be driven by the music (AUDIO tab), so a
track's journey (dark kicks -> sacred light) can be a picture's journey too.

Why it is light on the computer: all the moving happens on the graphics card. The processor only does a
small band analysis of the audio (about 1 % of one core) and sets ~40 numbers per frame. If the picture is
not smooth, lower **QUALITY** (LOOK tab) or **DENSITY** on the layers.

## The window
- **Picture** (left): the live output, at your screen's refresh rate. Double-click = hide / show the panel.
- **Header**: version + build (check that FL loaded the newest one) and the frames per second right now.
- **Tabs**: LAYER 1 (back), LAYER 2 (middle), LAYER 3 (front), LOOK (the whole picture), AUDIO (listening + modulation).
- Every knob: drag up / down, **double-click = default**, hover = help text. A **red arc + dot** next to a knob
  = where the music is pushing it right now (the knob itself shows your setting).

## Layers (LAYER 1 / 2 / 3)
Three layers are drawn on top of each other: 1 at the back, 3 in front. Each has its own 4 images and its
own knobs, so a forest at the back can melt into a mirror while a figure in front stays still and only pulses.
At start: layer 1 = Nebula (background), layer 2 = Light being -> Mandala -> Eye, layer 3 = Tunnel (switched off, LIGHT 0).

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
- **IMAGE** (1 .. 4): which slot is shown. In between = the dots **fly from one picture to the next** (each dot
  leaves at its own moment; dark dots go to dark places, bright to bright). An **empty** slot = the dots
  scatter out into nothing, so you can morph a picture into the void and back. Automate it for a story.
  Morphing to or from a video works too.
- **FLY**: how far the dots swing out into 3D while they morph.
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
- **EDGE FADE**: fades the borders of the picture to nothing, keeping a centred subject.
- **KEY**: removes the background. *Dark* = dark areas disappear, *Light* = light areas disappear (white studio
  backgrounds), *Background colour* = the colour found around the picture's border disappears (a green screen,
  a blue sky, a flat wall). **KEY AMOUNT** = how much counts as background, **KEY SOFT** = how soft its edge is.
- **INVERT**: negative picture (dark becomes bright, so it gets the dots).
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
- **SPIN**: keeps rotating the layer (speed, direction).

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
### Listeners (4)
A listener hears one input in one frequency window and turns it into a 0..1 value. It **levels itself**
against the recent peak of its window, so quiet and loud tracks both move the picture.
- **Spectrum strip**: the input's 30 bands live (25 Hz left .. 20 kHz right); the red area = the window
  this listener hears. The bar on the right = its output right now.
- **INPUT**: *This track* (the audio going through this Maya), *Sidechain* (a track routed to Maya's
  sidechain input), or *Send A-D* (another Maya, see below).
- **MODE**: *Level* follows the loudness in the window. *Hits* reacts only to sudden jumps (kicks, snares, hats).
- **FREQ** / **WIDTH**: centre and width (octaves; 10 = everything) of the window.
- **RANGE**: contrast: how many dB below the recent peak count as 0. Small = only the loudest moments move things.
- **ATTACK** / **RELEASE**: how fast it rises / falls back (Hits: RELEASE = how long one hit lasts).
Defaults: 1 = kick (55 Hz, hits), 2 = bass (160 Hz, level), 3 = mids (1.5 kHz, level), 4 = hats (9 kHz, hits).

### Several tracks: SEND
Put another Maya on the kick track (or bass, vocal...) and set its **SEND TO** to A (B, C, D). In the Maya you
watch, set a listener's INPUT to *Send A*. No routing needed: all Maya instances in FL talk to each other.
(Only if FL runs Maya "bridged" / in a separate process the sends can't reach. Not the case normally.)
Or: route a mixer track to Maya's sidechain input (FL: the mixer track's send arrow to Maya's track as
sidechain; then in the plugin's wrapper, Processing tab, map the input) and use INPUT = *Sidechain*.

### Modulation (12 slots)
Each row: **source** -> **target**, **amount**. Sources: Listener 1-4, *Slow wave* (one smooth cycle per 12 s),
*Drift* (slow random wandering). Target: any knob of LOOK or of a layer (menu sorted by Look / Layer 1-3).
Amount: -100 % .. +100 % of the target's whole range, added to where the knob is (double-click = 0). The
small bar at the right of the row = how much it pushes right now. Several slots can move the same knob.
Defaults: kick -> layer 2 EXPLODE (+10 %), FLASH (+12 %), layer 2 SIZE (+10 %); bass -> layer 1 FLOW (+45 %);
mids -> layer 2 SWIRL (+15 %); hats -> layer 2 GLITCH (+30 %), CHROMA (+30 %); slow wave -> layer 1 HUE (+15 %).

## Tips
- Figure out of the dark: layer 2 DARK CUT 70 % -> 5 % over 8 bars, MOOD Blood.
- Dark to light: automate JOURNEY 0 -> 100 % and IMAGE 1 -> 2 across the breakdown.
- Psychedelic tunnel: TRAILS 80 %, TUNNEL 40 %, RAINBOW 30 %, a listener on the kick -> EXPLODE.
- Background gone: select the slot, KEY Dark or Background colour, raise KEY AMOUNT until only the subject
  is left (preview), then BLACK up a little to clean the rest.
- Video in time with the track: VID CLOCK Song, record while FL plays from the start.
- Forest in a mirror behind a still figure: layer 1 = forest, MIRROR 100 %, SEGMENTS 6, FLOW from the bass;
  layer 2 = the figure (PNG cut-out), BLEND Solid, nothing modulated but SIZE from the kick.

## Not yet (ideas for next versions)
Rendering a video file straight out of Maya, a pop-out full-screen window, presets, more image styles (connected
"plexus" lines, shards, ASCII), per-layer masks, MIDI-triggered scene changes.
