// Maya — headless checks (run by ctest on Linux in-session and on Windows CI).
//
//   MayaTests                              all CPU checks (exit code = number of failures)
//   MayaTests --gl                         + renderer checks (needs OpenGL 3.2: xvfb-run on Linux)
//   MayaTests --demo in.wav out.rgb W H    render a scripted demo video (raw RGB frames, 30 fps,
//                                          bottom-up rows) driven by the audio file; see tests/make_demo.sh
//   MayaTests --snapshot out.png [tab]     the editor as a PNG (tab 0-4; Linux, EGL for the picture)
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_opengl/juce_opengl.h>
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Renderer.h"
#include "VisualState.h"
#include <cstdio>
#include <iostream>

using namespace maya;
using namespace juce::gl;

static int failures = 0, checks = 0;
static void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok) { ++failures; std::cout << "FAIL: " << what << "\n"; }
    else std::cout << "ok:   " << what << "\n";
}

static void setParam (MayaProcessor& p, const juce::String& id, float plain)
{
    auto* prm = p.apvts.getParameter (id);
    jassert (prm != nullptr);
    prm->setValueNotifyingHost (prm->convertTo0to1 (plain));
}

static std::array<float, kBands> analyseSine (float hz, float amp, double sr = 48000.0, float seconds = 0.5f)
{
    BandAnalyzer an;
    an.prepare (sr);
    BandArray out {};
    const int n = (int) (sr * seconds);
    std::vector<float> x ((size_t) n);
    for (int i = 0; i < n; ++i)
        x[(size_t) i] = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / sr);
    an.process (x.data(), nullptr, n, out);
    std::array<float, kBands> r {};
    for (int k = 0; k < kBands; ++k) r[(size_t) k] = out[(size_t) k].load();
    return r;
}

static float toDb (float e) { return 10.0f * std::log10 (e + 1e-12f); }

// ---- CPU checks ------------------------------------------------------------------------------------
static void testParams()
{
    MayaProcessor p;
    int missing = 0;
    for (int t = 0; t < kNumTargets; ++t)
        if (p.apvts.getParameter (targetParamId (t)) == nullptr) ++missing;
    check (missing == 0, "every modulation target is a parameter (" + juce::String (kNumTargets) + " targets)");
    auto* dst = dynamic_cast<juce::AudioParameterChoice*> (p.apvts.getParameter ("M1_dst"));
    check (dst != nullptr && dst->choices.size() == kNumTargets + 1, "target list = (none) + every target");
    check (p.getParameters().size() > 150, "parameter count " + juce::String (p.getParameters().size()));
    check (targetName ((int) G_Count + (int) L_Count + (int) L_explode) == "Layer 2: Explode", "target names: " + targetName ((int) G_Count + (int) L_Count + (int) L_explode));
}

static void testAnalyzer()
{
    const auto b = analyseSine (100.0f, 1.0f);
    int peak = 0;
    for (int k = 0; k < kBands; ++k) if (b[(size_t) k] > b[(size_t) peak]) peak = k;
    check (std::abs (bandFreq (peak) - 100.0f) < 5.0f, "100 Hz sine peaks in the 100 Hz band (" + juce::String (bandFreq (peak)) + ")");
    check (std::abs (toDb (b[(size_t) peak])) < 1.5f, "full-scale sine reads ~0 dB in its band (" + juce::String (toDb (b[(size_t) peak]), 2) + " dB)");
    check (toDb (b[24]) < -40.0f, "100 Hz sine leaks < -40 dB into the 6.4 kHz band (" + juce::String (toDb (b[24]), 1) + " dB)");
    const auto h = analyseSine (8000.0f, 0.1f);
    check (std::abs (toDb (h[25]) + 20.0f) < 2.0f, "8 kHz sine at -20 dB reads -20 dB in the 8 kHz band (" + juce::String (toDb (h[25]), 1) + ")");
    const auto lo = analyseSine (25.0f, 1.0f, 44100.0, 1.0f);
    check (std::abs (toDb (lo[0])) < 1.5f, "25 Hz band at 44.1 kHz works (" + juce::String (toDb (lo[0]), 2) + " dB)");
    // NaN in, finite out.
    BandAnalyzer an;
    an.prepare (48000.0);
    BandArray out {};
    std::vector<float> x (4096, std::numeric_limits<float>::quiet_NaN());
    an.process (x.data(), nullptr, 4096, out);
    bool finite = true;
    for (auto& v : out) finite = finite && std::isfinite (v.load());
    check (finite, "NaN input leaves the analysis finite");
}

static void testListeners()
{
    // A kick-like pulse train: 50 Hz bursts at 140 BPM (0.43 s), 60 ms long.
    const double sr = 48000.0;
    BandAnalyzer an;
    an.prepare (sr);
    BandArray bands {};
    ListenerSettings kick;
    kick.freq = 55.0f; kick.width = 1.0f; kick.mode = 1; kick.releaseMs = 120.0f; kick.attackMs = 0.0f;
    ListenerSettings hats = kick;
    hats.freq = 9000.0f; hats.width = 3.0f; hats.mode = 0;
    Listener lk, lh;
    const int hop = (int) (sr / 60.0);
    std::vector<float> buf ((size_t) hop);
    float kMax = 0.0f, kMinAfterHit = 1.0f, hMax = 0.0f;
    int hitsSeen = 0;
    bool above = false;
    for (int f = 0; f < 60 * 6; ++f)
    {
        for (int i = 0; i < hop; ++i)
        {
            const double t = (f * hop + i) / sr;
            const double ph = std::fmod (t, 60.0 / 140.0);
            buf[(size_t) i] = ph < 0.06 ? (float) (0.8 * std::sin (2.0 * juce::MathConstants<double>::pi * 50.0 * ph) * std::min (1.0, ph / 0.004) * (1.0 - ph / 0.06)) : 0.0f; // 4 ms fade-in: no click
        }
        an.process (buf.data(), nullptr, hop, bands);
        float e[kBands];
        for (int k = 0; k < kBands; ++k) e[k] = bands[(size_t) k].load();
        const float v = lk.update (e, kick, 1.0f / 60.0f);
        const float vh = lh.update (e, hats, 1.0f / 60.0f);
        if (std::getenv ("MAYA_DEBUG") != nullptr && f > 60 && f < 100)
            std::cout << f << " kick " << v << " db " << lk.levelDb() << "  hats " << vh << " db " << lh.levelDb() << "\n";
        if (f > 60)
        {
            kMax = std::max (kMax, v);
            hMax = std::max (hMax, vh);
            if (std::fmod ((f / 60.0), 60.0 / 140.0) > 0.38) kMinAfterHit = std::min (kMinAfterHit, v);
        }
        if (v > 0.5f && ! above) ++hitsSeen;
        above = v > 0.5f;
    }
    check (kMax > 0.8f, "kick listener (Hits) reaches > 0.8 on a hit (" + juce::String (kMax, 2) + ")");
    check (kMinAfterHit < 0.3f, "kick listener falls back between hits (" + juce::String (kMinAfterHit, 2) + ")");
 check (hitsSeen >= 13 && hitsSeen <= 15, "one listener hit per kick (14 kicks, saw " + juce::String (hitsSeen) + ")");
    check (hMax < 0.25f, "hats listener stays low on a kick-only track (" + juce::String (hMax, 2) + ")");

    // Level mode on a steady tone in the window: ~1; silence: 0.
    Listener l;
    ListenerSettings s; s.freq = 1000.0f; s.width = 1.0f; s.mode = 0; s.attackMs = 0.0f; s.releaseMs = 50.0f;
    const auto tone = analyseSine (1000.0f, 0.3f);
    float v = 0.0f;
    for (int i = 0; i < 30; ++i) v = l.update (tone.data(), s, 1.0f / 60.0f);
    check (v > 0.95f, "level listener on a steady tone in its window ~1 (" + juce::String (v, 2) + ")");
    const float zero[kBands] {};
    for (int i = 0; i < 60; ++i) v = l.update (zero, s, 1.0f / 60.0f);
    check (v < 0.01f, "level listener on silence -> 0 (" + juce::String (v, 3) + ")");
}

static void testImages()
{
    const auto img = makeBuiltin (2);
    check (img != nullptr && (int) img->points.size() == kMaxPoints, "built-in image -> 131072 dots");
    bool inside = true;
    for (const auto& p : img->points)
        inside = inside && std::abs (p.x) <= img->aspect + 1e-3f && std::abs (p.y) <= 1.0f + 1e-3f && p.rnd >= 0.0f && p.rnd <= 1.0f;
    check (inside, "every dot inside the image rectangle");

    // Dots are sorted by brightness rank under a bit-reversal permutation: the first 1/8 must have the
    // same average brightness as all of them (even spread of ranks), and un-permuting gives sorted order.
    auto lum = [] (const CloudPoint& p) { return 0.2126f * p.r + 0.7152f * p.g + 0.0722f * p.b; };
    double all = 0.0, pre = 0.0;
    for (int i = 0; i < kMaxPoints; ++i) { all += lum (img->points[(size_t) i]); if (i < kMaxPoints / 8) pre += lum (img->points[(size_t) i]); }
    all /= kMaxPoints; pre /= (kMaxPoints / 8);
    check (std::abs (all - pre) < 0.03 * std::max (1.0, all), "DENSITY prefix keeps the average brightness (" + juce::String (pre, 1) + " vs " + juce::String (all, 1) + ")");
    auto rev = [] (uint32_t v) { uint32_t r = 0; for (int i = 0; i < kPointBits; ++i) { r = (r << 1) | (v & 1u); v >>= 1; } return r; };
    int unsortedPairs = 0;
    for (uint32_t s = 1; s < (uint32_t) kMaxPoints; ++s)
        if (lum (img->points[rev (s)]) + 1.0f < lum (img->points[rev (s - 1)])) ++unsortedPairs;
    check (unsortedPairs == 0, "rank order holds (dot i of image A and B have the same brightness rank)");

    // Transparent half: no dots there.
    juce::Image cut (juce::Image::ARGB, 200, 100, true);
    {
        juce::Graphics g (cut);
        g.setColour (juce::Colours::white);
        g.fillRect (100, 0, 100, 100); // right half opaque, left transparent
    }
    const auto c = makeFromImage (cut, "cut.png");
    int left = 0;
    for (const auto& p : c->points) if (p.x < -0.02f) ++left;
    check (c != nullptr && left == 0, "transparent pixels get no dots (" + juce::String (left) + " on the transparent half)");
    check (c->encoded.getSize() > 0 && juce::String ((const char*) c->encoded.getData() + 1, 3) == "PNG", "cut-out kept as PNG in the project");

    // Big photo-like image is downscaled to 512 and stored as JPEG.
    juce::Image big (juce::Image::RGB, 1600, 900, true);
    {
        juce::Graphics g (big);
        g.setGradientFill (juce::ColourGradient (juce::Colours::red, 0, 0, juce::Colours::blue, 1600, 900, false));
        g.fillAll();
    }
    const auto b = makeFromImage (big, "photo.jpg");
    check (b->width == 512 && b->height == 288, "large image downscaled to 512 px (" + juce::String (b->width) + "x" + juce::String (b->height) + ")");
    check (b->encoded.getSize() > 0 && b->encoded.getSize() < 200000 && (uint8_t) b->encoded[0] == 0xff, "photo kept as JPEG, " + juce::String ((int) b->encoded.getSize() / 1024) + " KB");
}

static void testStateAndAudio()
{
    MayaProcessor a;
    juce::Image pic (juce::Image::ARGB, 64, 48, true);
    { juce::Graphics g (pic); g.setColour (juce::Colours::orange); g.fillEllipse (8, 8, 40, 30); }
    a.setImage (2, 3, makeFromImage (pic, "orb.png"));
    a.setImage (1, 3, nullptr);
    setParam (a, "L2_explode", 0.7f);
    setParam (a, "M3_amt", -0.5f);
    juce::MemoryBlock mb;
    a.getStateInformation (mb);
    MayaProcessor b;
    b.setImage (1, 0, nullptr);
    b.setStateInformation (mb.getData(), (int) mb.getSize());
    const auto img = b.getImage (2, 3);
    check (img != nullptr && img->name == "orb.png" && img->width == 64, "loaded image survives save / load (name, size)");
    check (b.getImage (1, 0) != nullptr && b.getImage (1, 0)->builtin == 2, "built-in slot restored by index");
    check (b.getImage (1, 3) == nullptr, "empty slot stays empty");
    check (std::abs (b.apvts.getRawParameterValue ("L2_explode")->load() - 0.7f) < 1e-4f
           && std::abs (b.apvts.getRawParameterValue ("M3_amt")->load() + 0.5f) < 1e-4f, "parameters survive save / load");
    check (mb.getSize() < 300000, "project state size " + juce::String ((int) mb.getSize() / 1024) + " KB");

    // Pass-through: bit-identical, NaN -> 0.
    MayaProcessor p;
    p.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buf (2, 512);
    juce::Random r (5);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 512; ++i) buf.setSample (ch, i, (r.nextFloat() * 2.0f - 1.0f) * 1.8f);
    juce::AudioBuffer<float> ref (buf);
    buf.setSample (1, 100, std::numeric_limits<float>::infinity());
    ref.setSample (1, 100, 0.0f);
    juce::MidiBuffer midi;
    p.processBlock (buf, midi);
    bool same = true;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 512; ++i) same = same && juce::exactlyEqual (buf.getSample (ch, i), ref.getSample (ch, i));
    check (same, "audio passes through bit-identical (incl. peaks above 0 dBFS); Inf -> silence");

    // Sends: an instance on another track sends to B, the viewer reads it.
    MayaProcessor sender, viewer;
    sender.prepareToPlay (48000.0, 480);
    viewer.prepareToPlay (48000.0, 480);
    setParam (sender, "G_send", 2.0f); // B
    juce::AudioBuffer<float> tone (2, 480);
    for (int blk = 0; blk < 50; ++blk)
    {
        for (int i = 0; i < 480; ++i)
        {
            const float v = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 60.0 * (blk * 480 + i) / 48000.0);
            tone.setSample (0, i, v); tone.setSample (1, i, v);
        }
        sender.processBlock (tone, midi);
    }
    std::array<std::array<float, kBands>, 6> store {};
    ListenerInputs in;
    viewer.readBands (store, in);
    check (toDb (in.bands[3][4]) > -12.0f && toDb (in.bands[2][4]) < -100.0f, "send B carries the other track's 63 Hz band (" + juce::String (toDb (in.bands[3][4]), 1) + " dB), send A silent");
}

static void testVisualState()
{
    MayaProcessor p;
    VisualState vs;
    vs.bind (p.apvts);
    Frame f;
    std::array<float, kBands> loud {};
    for (auto& e : loud) e = 0.0f;
    loud[4] = 0.5f; // 63 Hz
    const float silence[kBands] {};
    ListenerInputs quiet; quiet.bands[0] = silence;
    // Clear the default routing, then: listener 1 (kick, hits) -> layer 2 explode +100 %.
    for (int s = 0; s < kSlots; ++s) setParam (p, slotId (s, "src"), 0.0f);
    setParam (p, "M1_src", (float) S_L1);
    setParam (p, "M1_dst", (float) ((int) G_Count + (int) L_Count + (int) L_explode + 1));
    setParam (p, "M1_amt", 1.0f);
    setParam (p, "L2_explode", 0.0f);
    for (int i = 0; i < 60; ++i) vs.update (1.0f / 60.0f, quiet, f);
    check (f.l[1][L_explode] < 0.01f, "no audio -> explode stays at its knob (0)");
    ListenerInputs hit; hit.bands[0] = loud.data();
    float maxJump = 0.0f, prev = f.l[1][L_explode], peak = 0.0f;
    for (int i = 0; i < 30; ++i)
    {
        vs.update (1.0f / 60.0f, i < 3 ? hit : quiet, f);
        maxJump = std::max (maxJump, std::abs (f.l[1][L_explode] - prev));
        prev = f.l[1][L_explode];
        peak = std::max (peak, f.l[1][L_explode]);
    }
    check (peak > 0.4f, "a kick hit drives layer 2 explode up (" + juce::String (peak, 2) + ")");
    check (maxJump < 0.4f, "and smoothly: biggest step per frame " + juce::String (maxJump, 2));
    // Speed integrates: changing SPEED changes the rate, not the position.
    const double t0 = f.time;
    setParam (p, "G_speed", 3.0f);
    vs.update (1.0f / 60.0f, quiet, f);
    check (f.time - t0 < 3.0 / 60.0 + 1e-6 && f.time > t0, "time advances by speed x dt (no jump)");
    // Image knob changes glide (slower smoothing).
    setParam (p, "L1_image", 2.0f);
    vs.update (1.0f / 60.0f, quiet, f);
    check (f.l[0][L_image] > 0.0f && f.l[0][L_image] < 1.0f, "IMAGE glides between images (" + juce::String (f.l[0][L_image], 3) + " after one frame)");
}

// ---- OpenGL harness ------------------------------------------------------------------------------
// Linux only: a head-less EGL context (Mesa "surfaceless", software llvmpipe), no X server or window
// needed. (A JUCE window under bare Xvfb dies with BadAtom: no window manager.) The GL checks run in the
// container, not in Windows CI (its runner has no OpenGL 3.2 driver).
#if JUCE_LINUX
 #include <EGL/egl.h>
 #include <EGL/eglext.h>
struct GLHarness
{
    EGLDisplay dpy = EGL_NO_DISPLAY;
    EGLContext ctx = EGL_NO_CONTEXT;
    bool open()
    {
        auto getPlatformDisplay = (PFNEGLGETPLATFORMDISPLAYEXTPROC) eglGetProcAddress ("eglGetPlatformDisplayEXT");
        if (getPlatformDisplay == nullptr) return false;
        dpy = getPlatformDisplay (EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
        if (dpy == EGL_NO_DISPLAY || ! eglInitialize (dpy, nullptr, nullptr)) return false;
        if (! eglBindAPI (EGL_OPENGL_API)) return false;
        const EGLint cfgAttr[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE };
        EGLConfig cfg {};
        EGLint n = 0;
        if (! eglChooseConfig (dpy, cfgAttr, &cfg, 1, &n) || n < 1)
        {
            // Surfaceless displays may expose no configs: a context without one works too.
            cfg = nullptr;
        }
        const EGLint ctxAttr[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2,
                                   EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE };
        ctx = eglCreateContext (dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
        if (ctx == EGL_NO_CONTEXT) return false;
        if (! eglMakeCurrent (dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) return false;
        juce::gl::loadFunctions();
        return glGetString (GL_VERSION) != nullptr;
    }
    void close()
    {
        eglMakeCurrent (dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroyContext (dpy, ctx);
        eglTerminate (dpy);
    }
    template <typename F> void run (F&& f) { f(); }
};
#else
struct GLHarness
{
    bool open() { return false; }
    void close() {}
    template <typename F> void run (F&&) {}
};
#endif

struct Offscreen
{
    GLuint fbo = 0, tex = 0;
    int w = 0, h = 0;
    void create (int width, int height)
    {
        w = width; h = height;
        glGenTextures (1, &tex);
        glBindTexture (GL_TEXTURE_2D, tex);
        glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffers (1, &fbo);
        glBindFramebuffer (GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    }
    std::vector<uint8_t> read()
    {
        std::vector<uint8_t> px ((size_t) (w * h * 3));
        glBindFramebuffer (GL_FRAMEBUFFER, fbo);
        glPixelStorei (GL_PACK_ALIGNMENT, 1);
        glReadPixels (0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
        return px;
    }
    void destroy() { glDeleteFramebuffers (1, &fbo); glDeleteTextures (1, &tex); }
};

static double meanLevel (const std::vector<uint8_t>& px)
{
    double s = 0.0;
    for (auto v : px) s += v;
    return s / (double) px.size();
}

static void testRenderer()
{
    GLHarness gl;
    if (! gl.open()) { check (false, "OpenGL 3.2 context (run under xvfb-run)"); return; }
    MayaProcessor p;
    VisualState vs;
    vs.bind (p.apvts);
    Frame f;
    const float silence[kBands] {};
    ListenerInputs in; in.bands[0] = silence;
    Renderer r;
    Offscreen off;
    std::vector<uint8_t> px;
    bool ok = false;
    gl.run ([&] { ok = r.init(); off.create (320, 180); });
    check (ok, "shaders compile and link" + (ok ? juce::String() : ": " + r.error));
    if (! ok) { gl.close(); return; }

    auto renderFrames = [&] (int n)
    {
        for (int i = 0; i < n; ++i)
        {
            vs.update (1.0f / 30.0f, in, f);
            gl.run ([&] { r.render (f, p.getImages(), off.w, off.h, off.fbo); });
        }
        gl.run ([&] { px = off.read(); });
        return meanLevel (px);
    };
    const double base = renderFrames (10);
    check (base > 3.0 && base < 200.0, "default scene renders a picture (mean level " + juce::String (base, 1) + " / 255)");
    check (r.lastPointsDrawn > 10000, "dots drawn: " + juce::String (r.lastPointsDrawn));
    GLenum err = GL_NO_ERROR;
    gl.run ([&] { err = glGetError(); });
    check (err == GL_NO_ERROR, "no GL error (" + juce::String ((int) err) + ")");

    // LIGHT 0 everywhere -> black.
    for (int l = 0; l < kLayers; ++l) setParam (p, layerId (l, L_light), 0.0f);
    setParam (p, "G_grain", 0.0f);
    setParam (p, "G_trails", 0.0f);
    const double dark = renderFrames (12);
    check (dark < 0.5, "all layers off -> black (" + juce::String (dark, 2) + ")");
    for (int l = 0; l < 2; ++l) setParam (p, layerId (l, L_light), 1.0f);

    // Every effect at once: stays finite / not blown out, and no GL errors.
    for (int l = 0; l < kLayers; ++l)
        for (int i : { L_flow, L_swirl, L_wave, L_explode, L_glitch, L_mirror, L_lines, L_mesh, L_dots, L_light })
            setParam (p, layerId (l, i), p.apvts.getParameter (layerId (l, i))->convertFrom0to1 (0.9f));
    for (int i : { G_trails, G_tunnel, G_twist, G_melt, G_rainbow, G_bloom, G_chroma, G_flash, G_shake, G_orbit })
        setParam (p, globalId (i), p.apvts.getParameter (globalId (i))->convertFrom0to1 (0.9f));
    const double wild = renderFrames (20);
    gl.run ([&] { err = glGetError(); });
    check (err == GL_NO_ERROR && wild > 1.0 && wild < 250.0, "everything at 90 %: renders, no GL error (mean " + juce::String (wild, 1) + ")");

    // DISSOLVE 1 on every layer, no trails -> the picture is gone.
    for (int l = 0; l < kLayers; ++l) setParam (p, layerId (l, L_dissolve), 1.0f);
    for (int i : { G_trails, G_flash, G_bloom, G_grain }) setParam (p, globalId (i), 0.0f);
    const double gone = renderFrames (20);
    check (gone < 0.5, "DISSOLVE 1 -> nothing left (" + juce::String (gone, 2) + ")");

    gl.run ([&] { r.release(); off.destroy(); });
    gl.close();
}

// ---- Demo video ---------------------------------------------------------------------------------------
// A scripted "journey" (dark kick intro -> glitch -> breakdown into light -> drop -> dissolve), the way
// the user described a track; every change is a parameter move, exactly what FL automation would do.
struct Key { float t; const char* id; float v; };
static const Key kScript[] = {
    // Intro: a light being appears out of the dark (DARK CUT falls), red, scan lines + dots.
    { 0.0f, "G_journey", 0.0f }, { 0.0f, "L2_cut", 0.75f }, { 7.0f, "L2_cut", 0.06f },
    { 0.0f, "L2_lines", 0.8f }, { 0.0f, "L2_dots", 0.7f }, { 0.0f, "L2_depth", 0.6f },
    { 0.0f, "L2_tilt", 0.25f }, { 7.5f, "L2_tilt", -0.1f },
    { 0.0f, "L1_light", 0.6f }, { 0.0f, "G_trails", 0.55f },
    { 0.0f, "L2_color", 0.9f }, { 14.0f, "L2_color", 0.9f }, { 18.0f, "L2_color", 0.5f },
    // 8-16 s: hats arrive: glitch + kaleidoscope + tunnel.
    { 8.0f, "L2_mirror", 0.0f }, { 11.0f, "L2_mirror", 0.85f }, { 15.0f, "L2_mirror", 0.85f }, { 16.5f, "L2_mirror", 0.0f },
    { 8.0f, "G_tunnel", 0.0f }, { 10.0f, "G_tunnel", 0.5f }, { 15.5f, "G_tunnel", 0.5f }, { 16.5f, "G_tunnel", 0.0f },
    { 8.0f, "L2_lines", 0.8f }, { 12.0f, "L2_lines", 0.2f },
    // 16-24 s: breakdown: colours journey to Holy, morph into the mandala, dissolve breath, camera orbit.
    { 16.0f, "G_journey", 0.0f }, { 23.0f, "G_journey", 1.0f },
    { 16.0f, "L2_image", 0.0f }, { 21.0f, "L2_image", 1.0f },
    { 16.0f, "L2_dissolve", 0.0f }, { 18.0f, "L2_dissolve", 0.5f }, { 21.0f, "L2_dissolve", 0.0f },
    { 16.0f, "G_orbit", 0.0f }, { 18.0f, "G_orbit", 0.35f }, { 23.5f, "G_orbit", 0.0f },
    { 16.0f, "G_rainbow", 0.0f }, { 22.0f, "G_rainbow", 0.25f },
    { 16.0f, "L1_light", 0.6f }, { 22.0f, "L1_light", 1.2f },
    // 24-32 s: drop in the light: morph to the eye, wave, then everything dissolves at the end.
    { 24.0f, "L2_image", 1.0f }, { 26.0f, "L2_image", 2.0f },
    { 24.0f, "L2_wave", 0.0f }, { 25.0f, "L2_wave", 0.4f },
    { 24.0f, "G_twist", 0.0f }, { 26.0f, "G_twist", 0.3f },
    // The front layer (tunnel, scan lines) opens behind the eye at the drop, the eye mirrors once.
    { 0.0f, "L3_lines", 1.0f }, { 0.0f, "L3_dots", 0.3f }, { 0.0f, "L3_z", -2.5f }, { 0.0f, "L3_scale", 2.6f },
    { 0.0f, "L3_depth", -0.8f }, { 0.0f, "L3_spin", 0.15f },
    { 24.0f, "L3_light", 0.0f }, { 25.0f, "L3_light", 0.9f }, { 30.0f, "L3_light", 0.9f }, { 32.0f, "L3_light", 0.0f },
    { 26.5f, "L2_mirror", 0.0f }, { 27.5f, "L2_mirror", 0.8f }, { 28.8f, "L2_mirror", 0.8f }, { 29.5f, "L2_mirror", 0.0f },
    { 29.5f, "L2_dissolve", 0.0f }, { 32.0f, "L2_dissolve", 1.0f },
    { 29.5f, "L1_dissolve", 0.0f }, { 32.0f, "L1_dissolve", 1.0f },
};

static void applyScript (MayaProcessor& p, float t)
{
    // For each parameter: linear between its surrounding keys (held before the first / after the last).
    std::map<juce::String, std::vector<const Key*>> byId;
    for (const auto& k : kScript) byId[k.id].push_back (&k);
    for (auto& [id, keys] : byId)
    {
        float v = keys.front()->v;
        for (size_t i = 0; i < keys.size(); ++i)
        {
            if (t >= keys[i]->t) v = keys[i]->v;
            if (i + 1 < keys.size() && t >= keys[i]->t && t < keys[i + 1]->t)
            {
                const float a = (t - keys[i]->t) / std::max (1e-4f, keys[i + 1]->t - keys[i]->t);
                v = keys[i]->v + (keys[i + 1]->v - keys[i]->v) * a;
            }
        }
        setParam (p, id, v);
    }
}

static int renderDemo (const juce::File& wav, const juce::File& out, int W, int H)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (wav));
    if (reader == nullptr) { std::cerr << "can't read " << wav.getFullPathName() << "\n"; return 1; }
    const int total = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> audio ((int) reader->numChannels, total);
    reader->read (&audio, 0, total, 0, true, true);
    const double sr = reader->sampleRate;

    GLHarness gl;
    if (! gl.open()) { std::cerr << "no GL\n"; return 1; }
    MayaProcessor p;
    VisualState vs;
    vs.bind (p.apvts);
    Frame f;
    BandAnalyzer an;
    an.prepare (sr);
    BandArray bands {};
    std::array<float, kBands> arr {};
    ListenerInputs in; in.bands[0] = arr.data();
    Renderer r;
    Offscreen off;
    bool ok = false;
    gl.run ([&] { ok = r.init(); off.create (W, H); });
    if (! ok) { std::cerr << r.error << "\n"; return 1; }

    std::unique_ptr<juce::FileOutputStream> os (out.createOutputStream());
    os->setPosition (0);
    os->truncate();
    const double fps = 30.0;
    const int frames = (int) (total / sr * fps);
    int fed = 0;
    for (int i = 0; i < frames; ++i)
    {
        const int upto = std::min (total, (int) ((i + 1) / fps * sr));
        if (upto > fed)
        {
            an.process (audio.getReadPointer (0) + fed, audio.getNumChannels() > 1 ? audio.getReadPointer (1) + fed : nullptr, upto - fed, bands);
            fed = upto;
        }
        for (int k = 0; k < kBands; ++k) arr[(size_t) k] = bands[(size_t) k].load();
        applyScript (p, (float) (i / fps));
        vs.update ((float) (1.0 / fps), in, f);
        std::vector<uint8_t> px;
        gl.run ([&] { r.render (f, p.getImages(), W, H, off.fbo); px = off.read(); });
        os->write (px.data(), px.size());
        if (i % 30 == 0) std::cerr << "frame " << i << " / " << frames << "\r";
    }
    os->flush();
    gl.run ([&] { r.release(); off.destroy(); });
    gl.close();
    std::cerr << "\ndone\n";
    return 0;
}

// The editor as a PNG: the panel via a component snapshot, the picture area filled with a frame from
// the real renderer (head-less EGL; the GL view itself can't be captured without a window).
static int snapshot (const juce::File& out, int layerTab)
{
    MayaProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    auto* me = dynamic_cast<MayaEditor*> (ed.get());
    if (layerTab >= 0)
        if (auto* tabs = me->findChildWithID ("tab" + juce::String (layerTab)))
            if (auto* b = dynamic_cast<juce::Button*> (tabs)) b->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    const auto area = me->view.getBounds();

    GLHarness gl;
    if (gl.open())
    {
        VisualState vs;
        vs.bind (p.apvts);
        Frame f;
        const float silence[kBands] {};
        ListenerInputs in; in.bands[0] = silence;
        Renderer r;
        Offscreen off;
        std::vector<uint8_t> px;
        if (r.init())
        {
            off.create (area.getWidth(), area.getHeight());
            for (int i = 0; i < 90; ++i)
            {
                vs.update (1.0f / 30.0f, in, f);
                r.render (f, p.getImages(), off.w, off.h, off.fbo);
            }
            px = off.read();
            juce::Image pic (juce::Image::RGB, off.w, off.h, false);
            for (int y = 0; y < off.h; ++y)
                for (int x = 0; x < off.w; ++x)
                {
                    const auto* c = &px[(size_t) (((off.h - 1 - y) * off.w + x) * 3)];
                    pic.setPixelAt (x, y, juce::Colour (c[0], c[1], c[2]));
                }
            juce::Graphics g (img);
            g.drawImageAt (pic, area.getX(), area.getY());
            r.release();
            off.destroy();
        }
        gl.close();
    }
    juce::FileOutputStream fos (out);
    fos.setPosition (0);
    fos.truncate();
    juce::PNGImageFormat().writeImageToStream (img, fos);
    return 0;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add (argv[i]);

    if (args[0] == "--demo" && args.size() >= 5)
        return renderDemo (juce::File (args[1]), juce::File (args[2]), args[3].getIntValue(), args[4].getIntValue());
    if (args[0] == "--snapshot" && args.size() >= 2)
        return snapshot (juce::File (args[1]), args.size() >= 3 ? args[2].getIntValue() : -1);

    testParams();
    testAnalyzer();
    testListeners();
    testImages();
    testStateAndAudio();
    testVisualState();
    if (args.contains ("--gl"))
        testRenderer();
    std::cout << "\n" << (checks - failures) << " / " << checks << " checks passed\n";
    return failures;
}
