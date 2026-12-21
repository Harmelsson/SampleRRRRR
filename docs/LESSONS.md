# Lessons & Gotchas

Things that failed, surprised us, or cost time. Read before build/DSP/FL work.
Format: **topic** — what happened → what to do instead. (date)

## Environment
- **Agent container** (2026-09-26): Linux, cmake 3.28, g++ 13, clang, ninja, 4 cores available;
  github.com reachable (JUCE clonable). → Compile + headless tests locally; Windows builds via CI.

## Known-in-advance (not yet hit, but expected)
- FL Studio caches its plugin list: after installing a *new* plugin the user must run
  *Options → Manage plugins → Find installed plugins*. Replacing an existing `.vst3` with a
  newer build usually just needs FL restarted (or the plugin re-added).
- Each plugin needs a unique 4-char `PLUGIN_CODE` (and a shared `PLUGIN_MANUFACTURER_CODE`);
  collisions make hosts confuse plugins.
- Windows locks a loaded `.vst3`: FL must be closed before overwriting it.
- **Rust version** (2026-09-26): container ships rustc 1.94.1; arthar requires ≥ 1.95 →
  `rustup update` before running the Rust calculator as an oracle.
- **arthar repo moves under us** (2026-09-26): another session edits it concurrently. Always
  note the commit hash you read/ported from; never push there.

## Build / test
- **JUCE strict warnings** flag every float `==`; use `juce::exactlyEqual` / `<=` instead. (2026-09-26)
- **Testing the processor headlessly:** don't link the plugin target (JUCE modules get compiled
  twice). Compile the plugin's .cpp files straight into a `juce_add_console_app` instead — works
  because our sources don't use `JucePlugin_*` macros. Keep it that way. (2026-09-26)
- **UI check without a screen:** `xvfb-run -a SeedTests --snapshot x.png` (needs
  JUCE_MODAL_LOOPS_PERMITTED=1 in the test target to let animations settle). (2026-09-26)
- Linux deps for JUCE (apt): libasound2-dev libxrandr-dev libxinerama-dev libxcursor-dev libgl-dev
  libfontconfig1-dev libxcomposite-dev (+ xvfb). Configure with
  `-DFETCHCONTENT_BASE_DIR=/home/user/.cache/pvst-deps` so JUCE isn't re-cloned per build dir.
- Windows builds link the C++ runtime statically (`CMAKE_MSVC_RUNTIME_LIBRARY`) so the user never
  needs a VC++ redistributable.
- **User couldn't find the build** (2026-09-26): "Actions → Artifacts" is too hidden. Builds are now
  published as GitHub Releases (front page, right side). Windows CI timing: configure ~4.5 min
  (JUCE clone + juceaide), build with LTO ~10+ min.
- **Agent can't fetch CI artifacts** (2026-09-26): the container's egress proxy blocks
  `*.blob.core.windows.net`, so artifacts can't be downloaded here and re-sent to the user.
  Give the user the run URL (Artifacts at the bottom) or rely on the Release.
- **First Windows CI build: green on run #2** (~14 min: configure 4.5, build ~9). Docs-only pushes
  are now skipped (`paths-ignore`) and superseded runs cancelled (`concurrency`).
- **Cross-compiling Windows from Linux** was considered and rejected (unofficial toolchain, can't
  test the result here). CI on a real Windows runner stays the source of user builds. Possible
  speed-up later: Ninja + sccache in CI.

## JUCE 8 API gotchas
- `Font::getStringWidthFloat` no longer exists → `juce::GlyphArrangement::getStringWidth (font, text)`.
- Non-ASCII literals: `juce::String ("·")` reads bytes as Latin-1 → "Â·". Use `theme::u8 (...)`
  (String::fromUTF8). (2026-09-26)
- Don't name a Component method `hitTest(...)` with other args: hides `Component::hitTest(int,int)`
  (-Woverloaded-virtual).
## DSP
- One-pole smoothing never reaches its target exactly → anything testing `== 0` (sustain 0 ends a
  note) must snap when close. `smoothTowards` in SeedEngine does this now. (2026-09-26)
- **Release step 403 "Resource not accessible by integration"** (2026-09-26): runs #3 and #4 failed
  creating their Release; run #5 with the identical workflow succeeded (Release `build-5` exists).
  Cause unknown (both started within seconds of each other, right after the workflow first got
  `permissions: contents: write`). If it recurs: check repo Settings → Actions → General →
  Workflow permissions = "Read and write" (user must click it; agent can't).
- **Double-click events come from ANY mouse button** (2026-09-26): two quick middle-clicks fired
  mouseDoubleClick and added custom notes. Record the button in mouseDown and only act on left.
- **User preferences can flip quickly** (2026-09-26): the 12-keys mode was requested and withdrawn
  within one turn. Build big features in separable pieces so they can be removed cleanly.
- **Slicing code by "from marker A to marker B" deletes whatever sits between them** (2026-09-26):
  removing the old FX params also removed the chord/wander/scramble params → null-pointer crash in
  tests. After any bulk edit of the parameter layout, grep that every expected ID still exists.
- **Smoothed parameters need settle time in tests** (picks glides ~30 ms): render a warm-up block
  after setting params before measuring.

## New sessions start from `main` (2026-09-30)
Work pushed only to a `claude/*` branch is invisible to the next session (it checks out `main`, and
without CLAUDE.md on main it doesn't even know to look at other branches). Always also push to `main`.

## Parameters + state (2026-09-30)
- **APVTS saves PLAIN values in the state XML** (`<PARAM id="method" value="2.0"/>`: a choice is its
  index, a float its real value). So appending choices to a list keeps old projects correct. Only the
  host's *automation data* is normalised (index / (n-1)) and shifts when a list grows. Presets use plain values too.
- **Modulation links are not parameters**: they live in an `apvts.state` property ("modLinks"), which
  survives `replaceState`, and are mirrored to the audio thread via a fixed table of atomics (write
  `param = -1` first, `param = index` last so the audio thread never sees a half-written slot).
- **`AudioProcessorParameter::getParameterIndex()` is O(1)**: use it to index per-parameter arrays on
  the audio thread instead of a hash map.
- **Release that "cuts off"**: an exponential tail switched off at −60 dB is an audible step on headphones.
  End voices at ≤ −100 dB. Check with `SeedTests --release` (prints the tail level every 25 ms).
- **UI "is the note lit?" must not sample held keys only**: a note shorter than a UI refresh is never
  seen. Latch note-ons on the audio thread (ring buffer + counter) and read them from the UI.
- **Drag and drop between our own components**: the editor derives from `juce::DragAndDropContainer`;
  sources call `findParentDragContainerFor(this)->startDragging("mod:N", ...)`; targets derive from
  `juce::DragAndDropTarget` and find the editor via `dynamic_cast<ModDropHandler*>(container)`.
- **`SettableTooltipClient::setTooltip` is not virtual**; give composite controls their own `setHelp`.
- **`juce::Component::isShowing()` is false for an un-windowed editor** (headless snapshots) — use
  `isVisible()` for timers that should also run in tests/snapshots.
- **Linux container needs the JUCE dev packages** again in a fresh session:
  `apt-get install -y libasound2-dev libxrandr-dev libxinerama-dev libxcursor-dev libgl-dev libfontconfig1-dev libxcomposite-dev xvfb libxext-dev`.

## Buses, focus, scaling (2026-10-13)
- **JUCE process buffer layout**: input buses are laid out one after another from channel 0, output buses too, and
  both share those channels (in-place). With the main input disabled, an aux (sidechain) INPUT is channels 0-1 — the
  same ones the output goes to. Read inputs before writing outputs. Aux buses added with `withInput(..., false)` start disabled.
- **Discrete parameters need the full range to be modulated**: ±half range from 0 never crosses 0.5 of a switch.
  `getNumSteps() < 100000` tells discrete from continuous.
- **Never trust the old key-mode tests after removing a mode**: with the scale not yet calculated the engine falls back
  to a stretched 12-key layout, which made tests pass/fail by timing. Tests that want "normal keys" must set the
  EDO-12 method and wait for the calculator (`Rig` does this now).
- **Ambiguous constructor**: passing `*this` to a mixin base taking `Component&` while it also has a copy constructor
  is "ambiguous" — take a `Component*` instead.
- **Windows keyboard focus in hosts**: a click inside a JUCE plugin window leaves Win32 focus on the plugin's own HWND,
  so the host's typing-keyboard shortcuts stop working. Hand focus back with `SetFocus(GetAncestor(h, GA_ROOT))` after
  the click (not while a TextEditor / popup / modal is active). Cannot be tested on Linux.


## Feedback loops (Sane, 2026-10-17)
- **A loop with gain > 1 latches onto DC** unless something inside the loop blocks DC. The output DC blocker then
  "removes" the oscillation and you hear silence. Always keep a (compensated) DC guard inside every feedback loop.
- **Any high-pass inside a loop creates a weak low "phantom" mode** (where the HP's phase lead matches the loop delay).
  Don't fight it inside the loop (a stronger HP rings louder, and compensating its gain boosts the harmonics → runaway).
  Remove sub-bass OUTSIDE the loop (per-voice output high-pass that follows the pitch).
- **`I - c·H` (partial Householder) is NOT lossless** for 0 < c < 1: the mean direction is scaled by (1-2c) each pass and
  the whole FDN drains fast. Use orthogonal mixing (Givens rotations, or full H) and set decay only with the loop gains.
- **Compensate the phase delay of every in-loop filter at the mode frequency** (LP, DC guard) or modes go flat by
  several cents; a zero-phase-at-centre band-pass needs none. With that + 3rd-order Lagrange, pitch is exact to 0.1 c.
- **Measure glides early**: an energy-driven pitch glide is mostly over after ~20 ms; analysis windows must start at ~5 ms.
- **Analyse rendered WAVs numerically** (peaks, sub-band energy, decay per window) — it caught 3 problems the pass/fail
  tests didn't (quiet cores, rumble, fast membrane decay). `SaneTests --wav dir` + numpy in the container.

## CI timing (2026-10-17)
- With Seed + Sane (both LTO, VST3 + Standalone, two test apps) the Windows Build step takes ~26 min. Pushing the same
  commit to the branch AND main starts two full runs. Plan check-ins ~30 min after a push. Possible speed-up: drop LTO
  for the test apps, or only build Releases from main.
- **A dry/wet mix INSIDE a feedback loop is a filter, not a mix**: for time-varying effects (freq shift, chorus) the dry and
  wet copies interfere on every pass and drain the loop (thin tail at 50 %). In loops: fully wet + an intensity knob.
- **Calibrate the loop-internal level** before judging nonlinear inserts: at 0.05 a tanh saturator is a straight wire.
  Measure it (probe) per core and normalise to ~1.0.
- **Separate "timbre" controls from "loudness"**: strike position and burst length must keep energy constant, otherwise
  they fight velocity. Measure loudness as energy over a window, never as peak, when the number of modes differs.
- **Order matters for "after" effects**: anything placed after a distortion (here a high-pass) reshapes it. Put user
  after-effects last in the voice chain.
- **Voice-end detection with long loops**: silence between repeats is not the end — wait longer than one loop pass.

## Per-plugin CI (2026-11-13)
- "What changed?" is answered by diffing against each plugin's newest `<Name>-build-N` tag, not against the previous push:
  a cancelled or failed run then retries by itself. `publish.sh` therefore creates that tag LAST.
- GitHub has one "Latest" release per repo, so per-plugin releases alone give no stable download page. The rolling
  `latest-builds` release (assets replaced with `--clobber`) is that page; `/releases/latest` always lands on it.
- Changing the workflow or the top-level CMakeLists.txt rebuilds every plugin (intended: the build itself changed).

## Partial analysis (Strand, 2026-11-13)
- **A Hann window's side lobes (-31 dB) look like real partials** to a peak picker: every loud sine got two phantom
  neighbours. Use a Blackman window (-58 dB) and a per-frame floor above that; verify with a "3 sines in -> 3 partials out" test.
- **Analysis windows must be sized in milliseconds, not samples**, or low-sample-rate files get smeared in time.
- **Don't name a test helper `near`** (or `far`): Windows headers define them as macros.
- **Handing a big object to the audio thread:** the audio thread only swaps `shared_ptr`s under a try-lock
  (`StrandProcessor::processBlock`); allocation and freeing happen on the analysis / UI threads.
- **Hosts ask for the state right after restoring it** (2026-12-08): if loading is asynchronous, `getStateInformation`
  must save what was REQUESTED while the load is pending, or a save straight after opening loses the file + edits.
- **Pitch detection from partials** (2026-12-08): a frame with ONE partial is "perfectly harmonic" → breaths/clicks
  become notes. Require a pitched run of >= ~25 ms. Pick the highest candidate close to the best score (lower octaves
  explain the same harmonics). Pivot anything "around the melody" on the median f0, not on the lowest partial.
- **Snapping onto non-uniform grids** (2026-12-08): map pitch to a continuous step number (linear in pitch between
  neighbouring notes); then rounding = nearest note and one hysteresis threshold works for EDO, Scala and harmonics.

## Beef (sample beefer, 2026-12-08)
- **Vocoder carrier must not contain much of the modulator itself**: a fuzz of the input as carrier vocodes back into the
  same voice (correlation 0.75). For a "different instrument talks" sound the carrier must be its own source.
- **Level compensation calibrated on a sine misleads for peaky material**: compressor without make-up + drive normalised
  for a -12 dB RMS sine made 0 dBFS drums 5 dB quieter. Check levels with drums, voice and bass, and with a bare-engine
  probe (no safety limiter) to tell engine level from limiter level.
- **A knob that jumps into the safety limiter makes click tests fail** for the wrong reason: test the knob's own range.

## 2026-12-09
- **A fresh container has no JUCE Linux deps** (configure fails on `X11/extensions/Xrandr.h`). Run the apt line above first;
  a full Seed + Sane + SampleRRRRR build then takes ~25 min on 4 cores (LTO).
- **Default modulator depth 0 % made new links silent** ("drag a chip, nothing happens"). Defaults must make the first
  gesture audible; Seed now sets 10 % on the first drop.
- **Editor snapshots with LFOs on calculator values are not consistent snapshots**: the worker keeps producing scales after
  the audio thread stops, so UI and engine can show different scales. Check UI-vs-engine agreement in a test without
  modulation, not from a picture.
- **Pass-through plugins and the safety rule**: the limiter/DC part of `pvst::SafetyStage` would colour a recorder on the
  master; SampleRRRRR keeps only the NaN/Inf scrub (documented in CLAUDE.md).
- **Sane: don't wipe big per-voice buffers on every note-on.** Line 0 of the Delay core holds ~2 s; clearing it on every hit
  cost more than the DSP. Track whether a buffer was used (`InsertState::used`) and grow / wipe only what the new note needs.
- **Per-voice modulation without per-sample cost:** copy the params per voice at control rate (32 samples) and add the links in
  NORMALISED space, then cache expensive maths (filter coefficients, pow) keyed by their inputs — most blocks hit the cache.
- **Linux build in a fresh container:** JUCE needs X11/ALSA/freetype dev packages (see LOG 2026-12-09); keep JUCE's source
  outside the build dir and pass `-DFETCHCONTENT_SOURCE_DIR_JUCE`, or a generator switch (Makefiles → Ninja) forces a re-clone.

## Ivory (piano, 2026-12-15)
- **Voice allocation with delayed (humanised) note-ons:** a voice whose strike is pending is NOT free, or two notes in the same
  sample share one voice and one of them vanishes. Count `pending` as taken.
- **Re-strikes must not inherit the damper state:** a real key lifts its damper before the hammer lands; smoothing the damper off
  over ~12 ms makes repeated notes start muffled. Lift it instantly on note-on, smooth only the fall.
- **Modal synth tuning check:** measure the fundamental with a 2^16 FFT + parabolic interpolation on log magnitude: exact to
  ~0.2 c at C4; partial ratios against `partialRatio(n, B)` catch any stiffness mistake.
## Spectral (phase vocoder) effects (Vortex, 2026-12-15)
- **Identity for free:** keep a phase OFFSET per source bin that accumulates (new freq - true freq) x hop. Neutral settings
  -> offset stays 0 -> output = input exactly; a bin that stops moving keeps its offset (no phase jump).
- **Test the engine without the safety stage** for exactness: the DC blocker changes anything with sub-5 Hz content.
- **Geometry tests:** "is X near the ray" must use the whole segment, not the tip: loud bins have tips near the center.

## Ivory v0.2 (2026-12-15)
- **Measure every knob's audible effect in a test** (dB difference / correlation) before shipping: v0.1 had WIDTH,
  RESONANCE and PIANO # technically working but inaudible, and the user's verdict was "does nothing".
- **Noise bursts through resonant body filters get MUCH louder** than their input level suggests: calibrate release /
  knock / pedal noises relative to the attack (dB) in a test, not by eye.
- **Adding a convolution body changes overall level a lot** (+9 dB here): normalise the IR to unit energy and re-check
  every level test after.
- **"Lush" is mostly what comes after the instrument** (Ivory v0.3): a clean physical model sounds simple however exact it is;
  tape wobble, chorus, tremolo and a long modulated hall are what people call lush / characterful.
- **Modulated delays: change the swing slowly.** Pitch deviation = delay change per sample, so a knob jump on the delay
  depth is a pitch blip. Slew-limit the depth (TAPE: 0.0025 samples/sample ≈ 4 c) and fade in/out of the delayed path
  instead of jumping to it; then "0 = bit-identical" can still hold (checked in a test).
- **Tremolo test:** compare L/R pan position per window ((R-L)/(R+L)), not envelope correlation: the note's own decay
  dominates the envelopes and hides the anti-correlation.
- **Tuning UX:** users think in systems ("just", "Pelog"), not in "period in cents". Show only the settings the chosen
  system uses and print the resulting scale.
- **Phase-vocoder phase offsets must decay** when a bin is back home: a leftover constant random phase per bin is inaudible on
  pads but smears every transient (user heard it on a kick at "zero" settings). (Vortex, 2026-12-15)
- **The -2 dBFS safety limiter colours pass-through effects** on loud material. For effects that are transparent at defaults,
  scale the safety stage to the input's own peak level (limit only what the plugin makes louder). (Vortex v0.2)
- **Move bins by their TRUE frequency, and phase-lock them to their peak** (Laroche & Dolson 1999). A sine lights ~3 bins
  (window main lobe). Mapping each bin by its own bin-centre frequency through a non-linear map (pull, warp) sends the 3 lobe
  bins to 3 different frequencies -> they beat: a steady pulled sine wobbled 15-30 dB and lost ~3 dB (Vortex v0.2, caught only
  by measuring 20 ms RMS ripple, every other test passed). Fix: map with the true (phase-derived) frequency, then give every
  bin of a peak's region the peak's shift, channel and phase rotation -> wobble < 0.5 dB, level kept. Keep scrambling
  effects (DISSOLVE) unlocked on purpose. Splitting the fractional shift over two bins made it worse (power-sum smear). (v0.3)
- **Onset detection in a spectral effect: don't use the FFT frames' energy** (Vortex v0.4 NOVA). Bass below ~60 Hz leaks
  into the DC bin depending on its phase, so per-frame energy wobbles on any bass line and spectral flux fires between the
  hits; frame-to-frame flux also misses hits because a hit slides into a 2048 window over 4 hops. What worked: time domain,
  energy of the newest hop after a first difference (+6 dB/oct) vs the mean of the 4 hops before, x3, 60 ms refractory.
  Test it on a loop with a bass line (count the triggers), not only on clean bursts.
- **Effects that "fade back to exact" need a finite envelope**: an exponential decay to a 1e-4 cutoff takes ~9 time
  constants, so the sound stays slightly changed for seconds. Use e.g. (1 - t/len)^3, which lands on 0. (Vortex v0.4)
- **Splitting energy into two destinations in a phase vocoder**: give each destination its own phase-offset accumulator and
  phase-lock both to the peak; split power (sqrt of the share) so the level stays. Clean two-tone split, no beating. (v0.4)
- **Add a level-steadiness check to every spectral effect test** (max-min of 20 ms RMS on a steady sine): peak-frequency and
  overall-level checks do not see tremolo / beating.

## Elegy (concert grand, 2026-12-16)
- **Don't Hann-window an impulse response to read its frequency response.** The window kills the IR's early part (where
  the highs are) and the board looked 20 dB too dark; a plain FFT of the whole (faded) IR showed it was nearly flat.
- **Modal body: scale each mode's amplitude by sqrt(decay rate x mode spacing)** or the energy response tilts (low,
  long-ringing modes dominate). And a dense modal board still gives per-key level swings of 10-17 dB: real technicians
  voice the hammers to the board, so the engine must too (per-key gain from the board's response at the note's partials).
  Measure that response at a resolution finer than one body mode (1/96 octave): 1/24-octave smoothing hid a notch that a
  fundamental sat in (7 dB hole).
- **Level calibration of multi-string notes must include the string count** (the bass was 9.5 dB too weak otherwise).
- **Live parameter changes on eigen-solved oscillators: keep each oscillator on "its" eigenvalue.** Recomputing
  eigenvalues and writing them back in sorted order swaps fast and slow modes between slots, so a ringing note jumps in
  level (SUSTAIN change made held notes louder). Assign new eigenvalues to existing slots by nearest match.
- **Measure stereo level as L^2 + R^2, not (L+R)^2**: decorrelated board paths comb-cancel in a mono sum and fake level dips.
- **Brightness of a felt-hammer model is set by the contact time, not the felt exponent p** (p 2.25..3.25 vs 2..3.8 gave
  near-identical spectra once K matches the same contact time). Calibrate K from measured contact times (Askenfelt &
  Jansson: ~4 ms A0, ~2 ms C4, <1 ms top) including the string's compliance, not the rigid-wall estimate.

## Maya (OpenGL visualizer, 2026-12-17)
- **Head-less OpenGL in the container: EGL "surfaceless" + Mesa llvmpipe**, not a JUCE window under Xvfb (a JUCE
  window on bare Xvfb dies with `BadAtom` in X_ChangeProperty: no window manager). `eglGetPlatformDisplayEXT
  (EGL_PLATFORM_SURFACELESS_MESA)`, core 3.2 context, then `juce::gl::loadFunctions()` (its glXGetProcAddress stubs work
  for an EGL context through glvnd). Needs `apt install libegl-dev`, link `EGL` on Linux only. Renders 1280x720 at ~12 fps.
- **Windows CI runners have no OpenGL 3.2** (Microsoft basic driver = GL 1.1): GL checks run only with `--gl`, in the container.
- **Feedback trails must combine with max(), not +**: adding the faded last frame to the new one makes a still picture
  1/(1-keep) times brighter (x5 at TRAILS 50 %) -> blown-out white blobs. max(prev * keep, now) keeps stills as they are.
- **Many additive dots + lines + bloom saturate fast**: render into half-float buffers, compensate dot gain by
  sqrt(40000 / count) so DENSITY doesn't change the brightness, and look at real frames (contact sheet via ffmpeg tile) —
  the first numbers-only check passed while the picture was a white blob.
- **2nd-order 1/3-octave band-passes leak ~-50 dB 7 octaves away**: with auto-levelled listeners that leakage becomes a
  full-scale "hats" signal on a kick-only track. Two cascaded stages (Q 3) = -100 dB, and the level reference is kept within
  18 dB of the whole input's peak.
- **A test burst that starts at a non-zero sample is a click** (broadband): the hats listener rightly heard it. Fade test
  bursts in (4 ms) before blaming the analyser.
- **Band power of low sines: average over >= 1.5 periods** (one-pole per band), not a 128-sample block peak (+2-3 dB ripple at 100 Hz).
- **Video frames -> dot clouds: don't sort per frame and keep the random seed fixed.** The stills' brightness-rank sort
  (for morph pairing) reshuffles which dot sits where every frame -> sparkling noise. Unsorted + same seed = dots stay put
  between similar frames. Pre-decode to small frames (384 px) and convert only visible layers' current frame (~9 ms, worker).
- **Media Foundation: ask the source reader for RGB32 with `MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING`**, read via
  IMF2DBuffer::Lock2D (pitch can be negative = bottom-up), fall back to Lock + MFGetStrideForBitmapInfoHeader. Link
  mfplat / mfreadwrite / mfuuid / ole32 with `#pragma comment`. Linux tests use the ffmpeg CLI instead (same interface).
- **Two plugins (two DLLs) don't share globals**: a `static`/`inline` global is per DLL. Maya <-> Maya Ear use a
  memory-mapped temp file. **juce::MemoryMappedFile clips the range to the file's current size**: a new empty file maps
  NOTHING (Windows CI caught it; Linux only worked because of an ftruncate). Write the file to full size first. Put only
  lock-free atomics / plain bytes in it; version the file name when the layout changes.
- **A plugin on the master can't separate tracks** (FL sums them first). Per-track analysis needs a plugin on each track.
- **A 2nd plugin in a plugin folder**: CI zips `<Name>_artefacts/Release/VST3/*.vst3`; copy the extra bundle there in a
  POST_BUILD step (`$<TARGET_BUNDLE_DIR>` doesn't work for VST3 on Windows/Linux: use `<target>_artefacts/$<CONFIG>/VST3/`).
- **OpenGL editor teardown**: detach the context in the *editor's* destructor before anything else (a child's own
  destructor is too late), and keep the look-and-feel alive until every child is gone (declare it first).
- **Settings that are not host parameters** (per-slot ADJUST) live in the state XML next to the images; new modulatable
  params get *appended* target indices so old projects' mod slots keep pointing at the same knob.
- **Append target indices per release block**: v0.2 put all post-v0.1 layer params in one block of size
  (L_Count - L_CountV1) per layer; adding a param in v0.4 would have grown that block and shifted layer 2/3's v0.2
  indices. Now `kBlocks` = one block per release that added layer params; never resize an old block (test checks it).
- **Morph pairing needs a spatial order, not a brightness order**: pairing dot i of picture A with dot i of B by brightness
  rank sends dots across the whole screen (a shuffle, not a transformation). Sorting by a Hilbert-curve key (still stored
  bit-reversed so DENSITY prefixes stay even) pairs dots in the same region: partners ~0.28 apart vs 0.98 random.
- **Keep a visualizer's running state (time, angles, smoothing) in the PROCESSOR, not the editor**: hosts destroy and
  re-create editors (closing the window, FL moving it to another screen); state in the editor restarts -> a SPIN-turned
  picture "flipped back".
- **JUCE GL child window vs screen scale (Windows)**: after moving to a screen with another scale, the GL HWND can keep the
  old scale (covers the panel; areas outside the drawn viewport show stale garbage). Clear the whole default framebuffer
  every frame (glClear ignores the viewport), re-create the context after scale changes, and compare the real HWND client
  size (WindowFromDC(wglGetCurrentDC())) with the expected one.
- **JUCE doesn't apply JPEG EXIF orientation**: phone photos load sideways / upside down. Parse APP1 tag 0x0112 yourself.
- **Media Foundation RGB32 row order**: a plain (non-2D) buffer has no pitch: take the sign of MF_MT_DEFAULT_STRIDE from the
  output type (negative = bottom-up); prefer MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING over the old flag.
- **Per-frame image passes: tables + caches before threads**: a pow() per channel per pixel and an fbm border mask per frame
  cost 30 ms on a 384x216 video frame; a 256-entry tone LUT + a cached mask made it ~4 ms.
- **Mouse wheel over a scrolling panel**: JUCE gives the wheel to whatever is under the pointer, so scrolling a page of
  knobs turns them. Gate it: a control takes the wheel only after the pointer rested on it (~350 ms) and the page has
  not scrolled in the last ~450 ms; otherwise pass the event up to the Viewport.


## Host parameter menu (right-click automation, 2026-12-17)
- JUCE: `editor.getHostContext()->getContextMenuForParameter (p)` (VST3 only; null in standalone / VST2 / tests).
  `getEquivalentPopupMenu()` items carry actions with item ID -1: in a merged menu only treat IDs > 0 as your own.
- A plain `juce::Slider` treats right-click as a DRAG (beginGesture) unless its popup menu is enabled: intercept
  right-clicks before the Slider sees them (pvst::WithHostMenu), or FL gets a gesture that may never end.
- A headless X server (xvfb) can't open PopupMenu windows (X error BadAtom, process dies): capture menus in tests.
- `for (auto* c : { &a, &b })` stops compiling when a and b become different types (HostComboBox vs ComboBox): spell
  out `std::initializer_list<juce::ComboBox*>`.

## Ripple (2D wave field as a sound source, 2026-12-20)
- **Absorbing border in a leapfrog wave sim: damp the VELOCITY, never the displacement.** Scaling u by (1 - s) in a band
  is a "spring to flat" (mass term) = a cut-off frequency: slow ripples can't enter and reflect off the band as off a
  wall (WALLS 0 vs 100 differed by 0.6 dB). Velocity damping with a quadratic ramp ~1 wavelength wide absorbs ~-20 dB per
  bounce. Prototype such things in a 20-line numpy 1D/2D model first: it found this in minutes.
- **Uniform loss for "thick water": scale the whole new state** (keep = exp(-2 a dt): the leapfrog keeps sqrt(keep) of the
  amplitude per step). Velocity damping alone overdamps long waves: a bump in "honey" creeps flat for seconds (audible).
- **Excite a 2D wave field with zero net volume** (Gaussian(s) - Gaussian(2s)/4). A plain bump leaves a 2D wake that
  hardly decays (the added water lingers), so tails hang on and the boundary settings barely matter.
- **Loudness map from a wave field: u^2 + (du/dt / omega)^2**, omega = the typical ripple frequency, smoothed ~40 ms. u^2
  alone drops to 0 at every zero crossing -> the sound flutters at twice the ripple rate.
- **Random-phase FFT noise normalisation:** with uniform re/im in [-1, 1] and Hann overlap-add at hop H, a flat magnitude
  1 gives RMS 1/(2 sqrt H) (if the inverse FFT scales by 1/N; measure that once in prepare). Each bin then carries 1/kBins
  of the power: a sine meant to match a noise band must include that factor (glass was +30 dB).
- **Check level by peak AND watch the leveller:** demo RMS that does not move when the output gain changes means the
  leveller / limiter is doing all the work: calibrate kOut on a single note with the leveller idle.
- **Narrow-band noise has a Rayleigh envelope** (~9 dB max-min of 20 ms RMS): test "steadiness" on the tonal (glass)
  path, not on noise.
- **Leapfrog + viscosity term is stable only while c^2 + 2*visc <= 0.5** (von Neumann, checkerboard mode). v0.1 sat at
  the edge; the bigger v0.2 grid pushed THICKNESS 70+ at SPEED ~45 over it -> NaN field -> silence forever. Both c and
  visc grow with dt: choose the step count so both fit, and scan the whole knob space in a test (now done).
- **v0.1 "artificial / not clean" (user, by ear) = three measurable things:** (1) FFT-bin noise has only ~4 bins in the
  lowest octaves (muddy, wobbly bass); (2) a soft-knee waveshaper on the sum distorted chords (demos peaked inside the
  knee); (3) output so hot every pebble hit the safety stage's zero-look-ahead limiter (crackle). Fixes: a constant-Q
  band-pass per semitone, no waveshaping, a 1.5 ms look-ahead limiter in front of the safety stage, kOut -26 dB.
  Run a per-preset peak / RMS / compression survey (`RippleTests --levels`) before calibrating by feel.
- **A level that depends on the physics (pebble size, wave speed) varies ~28 dB** across the knobs: measure it and
  compensate most of it, or the knob reads as a volume knob.
- **Separable Gaussians:** stamping a 2D Gaussian with exp() per cell (16 stirred notes x 5 substeps) was ~60 % of CPU;
  4 short rows of exp() + multiply-adds cut the worst case from 49 % to 19 %.
- **An envelope-modulation metric with a ~2 ms window just sees the waveform of harmonic sums** (110 Hz "modulation" on an
  A). Look at the sidebands of the actual partials instead when hunting tremolo / flutter.
## Nebula (phase-vocoder sampler, 2026-12-20)
- **Identity test the resynthesis first, per time segment**: a phase vocoder that drops the DC bin looks fine on tones but
  errs at every transient (-30 dB). Keep bins 0 and N/2.
- **Don't store quantised per-frame frequency estimates**: the rounding error repeats every frame and the phase drifts (a
  steady sine: -50 dB). Derive the true frequency from the stored (quantised) phases at playback: errors telescope (-92 dB).
- **Lookup tables across a discontinuity interpolate it away**: a push well (sign flip at its note) in a per-cell table gave
  0 shift right where it should be strongest. Evaluate such maps analytically.
- **Several attractors: don't add their displacements** (overshoot to a wrong note). Weight by exp(-distance / small width)
  so the nearest wins and ties blend smoothly.
- **Mixed float / double positions**: a float lag that should equal a double position exactly ends up a hair larger ->
  "before the start" -> silence. Clamp.
- **Synth test rigs: start every render from silence** (voices held in the previous render add up).
- **A spatial "reach" shouldn't be a plain gaussian when the user expects capture**: force 100 % only snapped 60 % a few
  semitones away. Flat-topped exp(-(d/R)^4) + strength x1.5 matches the drawn glow.

- **Paulstretch needs LONG windows.** v0.1's "cloud" = random phases on 4096-pt frames + magnitude smoothing = a
  grainy "cheap reverb" (user). The real thing: a separate 16384-pt magnitude analysis, fresh random phases per frame,
  Hann OLA at 4x; level scale 4/3 (power: mean(w^2) 0.375 x OLA 1.5). Pre-fill 4 frames at note-on or it fades in.
- **Bend only tonal peaks**: shifting every phase-vocoder peak (incl. noise peaks) by a pitch map = chirpy garbage.
  Weight by prominence over the +-8 bin mean (sine ~18 dB, noise 6-9 dB). A push = a smooth odd lens kept monotonic
  (amount < 0.8 x width) + a dip, not a sign-flipping jump.
- **juce::dsp::FFT's fallback (Windows without IPP) is slow**: ~54 us for a 4096 complex inverse. Own radix-2 SoA SSE FFT
  with bit-reversed `put` = 15 us. Pack two real channels into one complex FFT (L + iR; zero DC/Nyquist imag first).
  Vendoring PFFFT was blocked by the session's auto mode (third-party code): write small things yourself.
- **JUCE software renderer costs** (per frame, 764 px field): `drawImageAt(..., fillAlphaChannelWithCurrentBrush=true)`
  ~15 ms for 600 sprites (clipToImageAlpha!); 1500 `fillEllipse` ~3 ms; gradients per dot = slow. Batch many shapes into
  one Path per colour bucket and fill once; flatten static layers into one opaque image.
- **Glide region params only while voices sound**: a note-on right after moving START read the half-glided value.

- **Exporting video from a plugin = let the song be the clock.** Frame k's moment is sample ceil(k * rate / fps) since
  the start; cut the analysis there so the frame sees the sound exactly up to its instant. With the host's offline
  render, make the audio thread wait for the GL thread (with timeouts and a "window not drawing" give-up after 3 misses),
  never the other way round; draw several frames per GL callback or vsync caps the render at 60 frames/s.
  Live: count frames by audio samples, not by screen refreshes, and repeat a late picture: the file length stays exact.
- **A video is up to one frame longer than its audio** (frame k covers [k/fps, (k+1)/fps)). ffmpeg `-shortest` drops
  that last frame. Don't use it when muxing.
- **glReadPixels rows are bottom-up**; flip on the encoder thread, not the GL thread. Allocate big FIFOs (32 MB of audio)
  lazily when recording is armed, not per plugin instance.

