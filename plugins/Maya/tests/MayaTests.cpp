// Maya — headless checks (run by ctest on Linux in-session and on Windows CI).
//
//   MayaTests                              all CPU checks (exit code = number of failures)
//   MayaTests --gl                         + renderer checks (needs OpenGL 3.2: xvfb-run on Linux)
//   MayaTests --demo in.wav out.rgb W H [video]  render a scripted demo video (with a video: the v0.2 video demo) (raw RGB frames, 30 fps,
//                                          bottom-up rows) driven by the audio file; see tests/make_demo.sh
//   MayaTests --morphdemo out.rgb W H      the v0.4 MORPH styles, 6 s each (raw RGB frames, 30 fps)
//   MayaTests --snapshot out.png [tab] [plain|classic|ears|borders]  the editor as a PNG (tab 0-4; Linux, EGL for the picture)
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_opengl/juce_opengl.h>
#include "PluginEditor.h"
#include "ui/HostMenu.h"
#include "EarProcessor.h"
#include "PluginProcessor.h"
#include "Renderer.h"
#include "VisualState.h"
#include "VideoEncoder.h"
#include "VideoExport.h"
#include "PictureDriver.h"
#include <thread>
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
    check (targetName (targetIndex (1, L_explode)) == "Layer 2: Explode", "target names: " + targetName (targetIndex (1, L_explode)));
    // Saved routes store target indices: v0.1/v0.2 indices must never move when a release adds layer params.
    bool same = true;
    for (int l = 0; l < kLayers; ++l)
        same = same && targetIndex (l, L_explode) == (int) G_Count + l * (int) L_CountV1 + (int) L_explode
                    && targetIndex (l, L_vspeed) == (int) G_Count + kLayers * (int) L_CountV1 + l;
    check (same, "v0.1-v0.3 target indices unchanged (old projects keep their routes)");
    bool roundTrip = true;
    for (int t = 0; t < kNumTargets; ++t)
    {
        int l, i;
        if (decodeTarget (t, l, i)) roundTrip = roundTrip && targetIndex (l, i) == t;
    }
    check (roundTrip && targetName (targetIndex (2, L_morphTime)) == "Layer 3: Morph time",
           "every target decodes back to itself; new: " + targetName (targetIndex (2, L_morphTime)));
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

    // Dots are sorted along a Hilbert curve (v0.4) under a bit-reversal permutation: the first 1/8 is an
    // even spread over the picture, so it has the same average brightness as all of them.
    auto lum = [] (const CloudPoint& p) { return 0.2126f * p.r + 0.7152f * p.g + 0.0722f * p.b; };
    double all = 0.0, pre = 0.0;
    for (int i = 0; i < kMaxPoints; ++i) { all += lum (img->points[(size_t) i]); if (i < kMaxPoints / 8) pre += lum (img->points[(size_t) i]); }
    all /= kMaxPoints; pre /= (kMaxPoints / 8);
    check (std::abs (all - pre) < 0.03 * std::max (1.0, all), "DENSITY prefix keeps the average brightness (" + juce::String (pre, 1) + " vs " + juce::String (all, 1) + ")");
    auto rev = [] (uint32_t v) { uint32_t r = 0; for (int i = 0; i < kPointBits; ++i) { r = (r << 1) | (v & 1u); v >>= 1; } return r; };
    // Un-permuting gives the curve order: neighbours in it are neighbours on the picture.
    auto pos = [] (const ImageData& d, uint32_t i) { const auto& q = d.points[i]; return juce::Point<float> (q.x / d.aspect, q.y); };
    double stepSum = 0.0, randSum = 0.0;
    for (uint32_t s = 1; s < (uint32_t) kMaxPoints; ++s)
    {
        stepSum += pos (*img, rev (s)).getDistanceFrom (pos (*img, rev (s - 1)));
        randSum += pos (*img, s).getDistanceFrom (pos (*img, (s * 7919u + 12345u) % (uint32_t) kMaxPoints));
    }
    check (stepSum < 0.05 * randSum, "dots follow a path over the picture (next dot " + juce::String (stepSum / kMaxPoints, 4)
                                      + " away vs random " + juce::String (randSum / kMaxPoints, 3) + ")");
    // Morph pairing (v0.4): dot i of picture A flies to the dot i of picture B, which sits in the same
    // region, so a morph is a local crawl rather than a cross-screen shuffle.
    const auto other = makeBuiltin (0);
    double pairSum = 0.0;
    for (uint32_t i = 0; i < (uint32_t) kMaxPoints; ++i)
        pairSum += pos (*img, i).getDistanceFrom (pos (*other, i));
    check (pairSum < 0.4 * randSum, "morph partners sit in the same region (" + juce::String (pairSum / kMaxPoints, 3)
                                    + " vs random " + juce::String (randSum / kMaxPoints, 3) + ")");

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
    Adjust adj;
    adj.key = 1; adj.exposure = 0.5f; adj.fade = 0.3f;
    a.media.setStill (2, 3, stillFromImage (pic, "orb.png"), adj);
    a.media.clear (1, 3);
    setParam (a, "L2_explode", 0.7f);
    setParam (a, "M3_amt", -0.5f);
    check (a.media.waitUntilIdle (5000), "media worker finishes the default pictures + a new one");
    juce::MemoryBlock mb;
    a.getStateInformation (mb);
    a.setListenerSource (2, "Kick");
    a.getStateInformation (mb);
    MayaProcessor b;
    b.media.clear (0, 0);
    b.setStateInformation (mb.getData(), (int) mb.getSize());
    b.media.waitUntilIdle (5000);
    const auto img = b.getImage (2, 3);
    check (img != nullptr && img->name == "orb.png" && img->width == 64, "loaded image survives save / load (name, size)");
    const auto ra = b.media.getAdjust (2, 3);
    check (ra.key == 1 && std::abs (ra.exposure - 0.5f) < 1e-4f && std::abs (ra.fade - 0.3f) < 1e-4f, "its ADJUST settings survive save / load");
    check (b.getImage (0, 0) != nullptr && b.getImage (0, 0)->builtin == 2, "built-in slot restored by index");
    check (b.listenerSource (2) == "Kick" && b.listenerSource (0).isEmpty(), "listener inputs (by name) survive save / load");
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

    // Old projects: v0.2 stored the listener input as a parameter (A<n>_input, 3 = Send B).
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        if (auto* ls = xml->getChildByName ("LISTENERS")) xml->removeChildElement (ls, true);
        auto* prm = xml->createNewChildElement ("PARAM");
        prm->setAttribute ("id", "A2_input");
        prm->setAttribute ("value", 3.0);
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary (*xml, old);
        MayaProcessor c;
        c.setStateInformation (old.getData(), (int) old.getSize());
        check (c.listenerSource (1) == "Send B" && c.listenerSource (0).isEmpty(), "v0.2 project: listener INPUT Send B becomes the input named \"Send B\"");
    }
    // Projects from before v0.4 (no MORPH params) keep the old morph: Fly, MORPH TIME 0. New ones keep theirs.
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        juce::Array<juce::XmlElement*> drop;
        for (auto* e : xml->getChildIterator())
            if (e->getStringAttribute ("id").contains ("_morph")) drop.add (e);
        for (auto* e : drop) xml->removeChildElement (e, true);
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary (*xml, old);
        MayaProcessor c;
        c.setStateInformation (old.getData(), (int) old.getSize());
        check (! drop.isEmpty() && c.apvts.getRawParameterValue ("L2_morphTime")->load() < 1e-4f
               && juce::roundToInt (c.apvts.getRawParameterValue ("L3_morph")->load()) == 1,
               "v0.3 project: MORPH Fly + MORPH TIME 0 (looks as before)");
        check (std::abs (b.apvts.getRawParameterValue ("L2_morphTime")->load() - 1.5f) < 1e-4f
               && juce::roundToInt (b.apvts.getRawParameterValue ("L3_morph")->load()) == 2, "v0.4 project keeps MORPH Crawl / 1.5 s");
    }
}

static void feedTone (juce::AudioProcessor& p, float hz, int blocks = 50)
{
    juce::AudioBuffer<float> tone (2, 480);
    juce::MidiBuffer midi;
    static int64_t phase = 0;
    for (int blk = 0; blk < blocks; ++blk)
    {
        for (int i = 0; i < 480; ++i)
        {
            const float v = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * (double) phase++ / 48000.0);
            tone.setSample (0, i, v); tone.setSample (1, i, v);
        }
        p.processBlock (tone, midi);
    }
}

static bool hasEar (MayaProcessor& p, const juce::String& n)
{
    for (auto& e : p.availableEars()) if (e.name == n) return true;
    return false;
}

static void testEars()
{
    // The bus itself, on its own file (two objects = two plugins / DLLs mapping the same pages).
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("MayaEarBus-test.bin");
    file.deleteFile();
    {
        EarBus one (file), two (file);
        check (one.isOpen() && two.isOpen(), "Ear bus: two mappings of one file open");
        if (! one.isOpen() || ! two.isOpen())
            return;
        const auto idA = EarBus::newOwnerId(), idB = EarBus::newOwnerId();
        const int sa = one.claim (idA), sb = one.claim (idB);
        check (sa >= 0 && sb >= 0 && sa != sb && one.claim (idA) == sa, "claim: own slot each, claiming again keeps it");
        one.setName (idA, "Drums"); one.setName (idB, "Drums");
        one.heartbeat (idA); one.heartbeat (idB);
        (*one.bandsFor (idA))[5].store (0.25f); (*one.bandsFor (idB))[5].store (0.5f);
        one.touch (idA, nowMs()); one.touch (idB, nowMs());
        float bands[kBands];
        const bool got = two.read ("drums", bands);
        check (got && std::abs (bands[5] - 0.75f) < 1e-6f, "the other mapping reads them; two Ears with one name add up (case-insensitive)");
        const auto l = two.list();
        check (l.size() == 1 && l[0].name == "Drums" && l[0].live, "list: one entry per name, live");
        check (one.isHeard (idA), "the writer sees that a Maya read it (\"heard\")");
        one.release (idA);
        check (two.read ("Drums", bands) && std::abs (bands[5] - 0.5f) < 1e-6f, "released slot no longer counts");
        int claimed = 0;
        std::vector<uint64_t> ids;
        for (int i = 0; i < kBusSlots + 3; ++i) { ids.push_back (EarBus::newOwnerId()); if (one.claim (ids.back()) >= 0) { one.heartbeat (ids.back()); ++claimed; } }
        check (claimed == kBusSlots - 1, "bus full: " + juce::String (claimed) + " more Ears fit (32 slots), the rest fail cleanly");
    }
    file.deleteFile();

    // Real plugins on the default bus: an Ear on the "kick track", Maya on the "master".
    MayaProcessor maya;
    maya.prepareToPlay (48000.0, 480);
    {
        EarProcessor ear;
        ear.prepareToPlay (48000.0, 480);
        check (ear.isOnBus(), "Maya Ear claims a place on the bus");
        if (! ear.isOnBus())
            return;
        juce::AudioProcessor::TrackProperties tp;
        tp.name = juce::String ("Kick 909");
        ear.updateTrackProperties (tp);
        ear.tick();
        check (ear.getEarName() == "Kick 909" && hasEar (maya, "Kick 909"), "Ear takes FL's track name; Maya lists it");
        ear.setEarName ("Kick", true);
        tp.name = juce::String ("Insert 5");
        ear.updateTrackProperties (tp);
        check (ear.getEarName() == "Kick" && hasEar (maya, "Kick") && ! hasEar (maya, "Kick 909"), "a typed name wins over the track name");

        // Pass-through of the Ear.
        juce::AudioBuffer<float> buf (2, 256), ref;
        juce::Random r (3);
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 256; ++i) buf.setSample (ch, i, r.nextFloat() * 2.0f - 1.0f);
        ref.makeCopyOf (buf);
        juce::MidiBuffer midi;
        ear.processBlock (buf, midi);
        bool same = true;
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 256; ++i) same = same && juce::exactlyEqual (buf.getSample (ch, i), ref.getSample (ch, i));
        check (same, "Maya Ear passes audio through bit-identical");

        feedTone (ear, 60.0f);
        maya.setListenerSource (0, "Kick");
        std::array<std::array<float, kBands>, kListeners> store {};
        ListenerInputs in;
        maya.readBands (store, in);
        check (toDb (in.bands[0][4]) > -12.0f, "listener 1 (input Kick) hears the Ear's 63 Hz band (" + juce::String (toDb (in.bands[0][4]), 1) + " dB)");
        check (toDb (in.bands[1][4]) < -100.0f, "listener 2 (this track, silent) hears nothing of it");
        check (ear.isHeard(), "the Ear shows that Maya is listening");

        // Maya's own SEND (Maya on another track) uses the same bus, as "Send B".
        MayaProcessor sender;
        sender.prepareToPlay (48000.0, 480);
        setParam (sender, "G_send", 2.0f);
        sender.tickBus();
        feedTone (sender, 1000.0f);
        maya.setListenerSource (1, "Send B");
        maya.readBands (store, in);
        check (toDb (in.bands[1][16]) > -12.0f && hasEar (maya, "Send B"), "a Maya with SEND TO B is heard as \"Send B\"");

        // Modulation editing (what drag-and-drop does).
        const int s1 = maya.addModulation (S_L1, targetIndex (1, L_size), 0.3f);
        const int s2 = maya.addModulation (S_L1, targetIndex (1, L_size), 0.5f);
        check (s1 >= 0 && s1 == s2 && std::abs (maya.slotAmount (s1) - 0.5f) < 1e-4f, "dropping the same source on the same knob again changes the amount, no second slot");
        const int s3 = maya.addModulation (S_L2, targetIndex (1, L_size), -0.2f);
        check (maya.modulationsOf (targetIndex (1, L_size)).size() == 2 && s3 != s1, "two sources on one knob");
        maya.removeModulation (s1);
        check (maya.modulationsOf (targetIndex (1, L_size)).size() == 1, "remove one route");

        // AUTO-ROUTE by role.
        EarProcessor bass, hats;
        bass.setEarName ("Sub Bass", true);
        hats.setEarName ("HiHats", true);
        feedTone (bass, 50.0f, 5);
        feedTone (hats, 9000.0f, 5);
        const auto msg = maya.autoRouteEars();
        check (maya.listenerSource (0) == "Kick" && maya.listenerSource (1) == "Sub Bass" && maya.listenerSource (2) == "HiHats",
               "AUTO-ROUTE: listeners 1-3 = Kick, Sub Bass, HiHats (" + msg + ")");
        check ((int) maya.apvts.getRawParameterValue ("A1_mode")->load() == 1 && (int) maya.apvts.getRawParameterValue ("A2_mode")->load() == 0,
               "kick listens for HITS, bass follows the LEVEL");
        check (! maya.modulationsOf (targetIndex (1, L_size)).empty() && ! maya.modulationsOf (targetIndex (2, L_light)).empty()
               && ! maya.modulationsOf (G_exposure).empty(), "kick pumps (L2 size), bass brings light (exposure), hats bring the front layer");
    }
    // The Ears are gone (plugins removed): they drop out of the list.
    check (! hasEar (maya, "Kick") && ! hasEar (maya, "Sub Bass"), "removed Ears disappear from Maya's list");
}

static void testFreshStart()
{
    MayaProcessor p;
    bool none = true;
    for (int s = 0; s < kSlots; ++s) none = none && p.slotSource (s) == S_Off && p.slotTarget (s) < 0;
    check (none, "a fresh Maya has no modulation routes");
    bool neutral = true;
    for (int l = 0; l < kLayers; ++l)
        for (int i : { L_flow, L_swirl, L_wave, L_explode, L_dissolve, L_glitch, L_mirror, L_depth, L_cut, L_color, L_spin })
            neutral = neutral && std::abs (p.apvts.getRawParameterValue (layerId (l, i))->load()) < 1e-6f;
    for (int i : { G_trails, G_tunnel, G_twist, G_melt, G_rainbow, G_bloom, G_chroma, G_flash, G_shake, G_orbit, G_vignette, G_grain })
        neutral = neutral && std::abs (p.apvts.getRawParameterValue (globalId (i))->load()) < 1e-6f;
    check (neutral, "a fresh Maya: every effect knob at its plain position");
    p.media.waitUntilIdle (5000);
    int pics = 0;
    for (int l = 0; l < kLayers; ++l) for (int s = 0; s < kImages; ++s) pics += p.getImage (l, s) != nullptr ? 1 : 0;
    check (pics == 1 && p.getImage (0, 0) != nullptr, "a fresh Maya: one picture (layer 1), every other slot empty");
}

static void testEditorLifecycle()
{
    // Open and close the window while things are happening (FL crashed when Maya was removed, v0.1).
    for (int round = 0; round < 3; ++round)
    {
        auto p = std::make_unique<MayaProcessor>();
        p->prepareToPlay (48000.0, 480);
        EarProcessor ear;
        ear.setEarName ("Kick", true);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        ed->setSize (1440, 860);
        p->media.loadVideo (1, 0, juce::File (juce::String (MAYA_TEST_DATA) + "/red_blue_2s.mp4"));   // decoding while we close
        feedTone (*p, 60.0f, 5);
        ed.reset();
        p.reset();
    }
    check (true, "editor + processor created and destroyed 3x (with an Ear and a video loading) without a crash");
}

// ---- Right-click = the host's automation menu (v0.4.1, shared/ui/HostMenu.h) ----------------------------
namespace hostmenu_test
{
struct FakeMenu : juce::HostProvidedContextMenu
{
    explicit FakeMenu (juce::String n) : name (std::move (n)) {}
    juce::PopupMenu getEquivalentPopupMenu() const override
    {
        juce::PopupMenu m;
        m.addItem ("Create automation clip for " + name, [] {});
        return m;
    }
    void showNativeMenu (juce::Point<int>) const override {}
    juce::String name;
};
struct FakeHost : juce::AudioProcessorEditorHostContext
{
    std::unique_ptr<juce::HostProvidedContextMenu> getContextMenuForParameter (const juce::AudioProcessorParameter* p) const override
    {
        return std::make_unique<FakeMenu> (p != nullptr ? p->getName (100) : juce::String ("?"));
    }
};
static juce::MouseEvent mouse (juce::Component& c, juce::ModifierKeys mods)
{
    const auto now = juce::Time::getCurrentTime();
    const auto pos = c.getLocalBounds().getCentre().toFloat();
    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, mods, juce::MouseInputSource::defaultPressure,
                             0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, pos, now, 1, false);
}
static void collect (juce::Component& c, std::vector<juce::Component*>& out)
{
    for (auto* ch : c.getChildren()) { out.push_back (ch); collect (*ch, out); }
}
}

static void testHostMenu()
{
    using namespace hostmenu_test;
    MayaProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ed->setSize (1440, 860);
    FakeHost host;
    ed->setHostContext (&host);
    juce::StringArray shown;          // every host item a right-click showed
    juce::StringArray own;            // Maya's own items seen next to them (knob routing menu)
    pvst::menuHookForTests() = [&] (const juce::PopupMenu& m) {
        std::function<void (const juce::PopupMenu&)> walk = [&] (const juce::PopupMenu& menu) {
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
            {
                const auto& item = it.getItem();
                if (item.text.startsWith ("Create automation clip for ")) shown.addIfNotAlreadyThere (item.text.fromFirstOccurrenceOf ("for ", false, false));
                else if (item.text.isNotEmpty()) own.addIfNotAlreadyThere (item.text);
                if (item.subMenu != nullptr) walk (*item.subMenu);
            }
        };
        walk (m);
    };
    std::vector<juce::Component*> all;
    collect (*ed, all);
    const juce::ModifierKeys right (juce::ModifierKeys::rightButtonModifier);
    int clicked = 0;
    for (auto* c : all)
    {
        auto* tip = dynamic_cast<juce::SettableTooltipClient*> (c);
        const bool scope = tip != nullptr && tip->getTooltip().startsWith ("What this listener hears");
        if (dynamic_cast<juce::Slider*> (c) != nullptr || dynamic_cast<pvst::HostComboBox*> (c) != nullptr
            || dynamic_cast<pvst::HostTextButton*> (c) != nullptr || scope)
        {
            c->mouseDown (mouse (*c, right));
            c->mouseUp (mouse (*c, {}));
            ++clicked;
        }
    }
    // ModRow combos are WithHostMenu<GatedCombo> (a type local to the editor): reach them as ComboBoxes
    // that are not the ADJUST panel's plain ones (those have no parameter and would open a real popup).
    for (auto* c : all)
        if (auto* cb = dynamic_cast<juce::ComboBox*> (c))
            if (dynamic_cast<pvst::HostComboBox*> (c) == nullptr && cb->getTooltip().startsWith ("What "))
            {
                cb->mouseDown (mouse (*cb, right));
                cb->mouseUp (mouse (*cb, {}));
            }
    juce::StringArray missing;
    for (auto* prm : p.getParameters())
        if (! shown.contains (prm->getName (100))) missing.add (prm->getName (100));
    check (missing.isEmpty(), "right-click shows FL's automation menu for every parameter (" + juce::String (shown.size()) + " of "
                              + juce::String (p.getParameters().size()) + (missing.isEmpty() ? juce::String() : "; missing: " + missing.joinIntoString (", ").substring (0, 300)) + ")");
    check (own.contains ("Add a source"), "a knob's own routing items stay above the host's");
    // Without a host (VST2 / tests): the knob menu is Maya's alone, as before.
    ed->setHostContext (nullptr);
    shown.clear(); own.clear();
    for (auto* c : all)
        if (auto* tip = dynamic_cast<juce::Slider*> (c))
            if (tip->getTooltip().isNotEmpty()) { c->mouseDown (mouse (*c, right)); c->mouseUp (mouse (*c, {})); break; }
    check (shown.isEmpty(), "no host = no host items");
    pvst::menuHookForTests() = nullptr;
    ed.reset();
}

static float meanAlpha (const ImageData& d, int x0, int y0, int x1, int y1)
{
    double sum = 0; int n = 0;
    for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) { sum += d.rgba[((size_t) y * (size_t) d.width + (size_t) x) * 4 + 3]; ++n; }
    return (float) (sum / std::max (1, n) / 255.0);
}

static void testAdjust()
{
    // Green "screen" with a red disc: Background colour key removes the green, keeps the disc.
    juce::Image pic (juce::Image::RGB, 120, 80, true);
    { juce::Graphics g (pic); g.fillAll (juce::Colour (40, 200, 60)); g.setColour (juce::Colours::red); g.fillEllipse (40, 20, 40, 40); }
    auto src = stillFromImage (pic, "green.png");
    Adjust k; k.key = 3; k.keyAmount = 0.3f; k.keySoft = 0.1f;
    auto keyed = processStill (*src, k);
    check (meanAlpha (*keyed, 0, 0, 20, 80) < 0.02f && meanAlpha (*keyed, 55, 35, 65, 45) > 0.98f,
           "KEY Background colour: green screen gone (" + juce::String (meanAlpha (*keyed, 0, 0, 20, 80), 3) + "), red subject kept");
    int onGreen = 0;
    for (const auto& p : keyed->points) if (std::hypot (p.x * 40.0f, p.y * 40.0f) > 23.0f) ++onGreen; // pixels from the disc centre (disc radius 20)
    check (onGreen == 0, "no dots on the removed background (" + juce::String (onGreen) + ")");

    // Dark key on a left-to-right gradient: left (dark) half transparent, right kept.
    juce::Image grad (juce::Image::RGB, 100, 20, true);
    { juce::Graphics g (grad); g.setGradientFill (juce::ColourGradient (juce::Colours::black, 0, 0, juce::Colours::white, 100, 0, false)); g.fillAll(); }
    auto gs = stillFromImage (grad, "grad.png");
    Adjust dk; dk.key = 1; dk.keyAmount = 0.4f; dk.keySoft = 0.05f;
    auto dark = processStill (*gs, dk);
    check (meanAlpha (*dark, 0, 0, 30, 20) < 0.01f && meanAlpha (*dark, 60, 0, 100, 20) > 0.99f, "KEY Dark: dark part removed, bright kept");
    // BLACK point: brightness at 25 % becomes black.
    Adjust bp; bp.black = 0.5f;
    auto lv = processStill (*gs, bp);
    check (lv->rgba[((size_t) 10 * 100 + 25) * 4] == 0 && lv->rgba[((size_t) 10 * 100 + 99) * 4] > 240, "BLACK 50 %: lower half -> black, top stays bright");
    // INVERT, EXPOSURE.
    Adjust inv; inv.invert = true;
    auto iv = processStill (*gs, inv);
    check (iv->rgba[((size_t) 10 * 100 + 2) * 4] > 240, "INVERT: black -> white");
    Adjust ex; ex.exposure = 1.0f;
    auto e1 = processStill (*gs, ex);
    const int mid = gs->rgba[((size_t) 10 * 100 + 40) * 4];
    check (std::abs (e1->rgba[((size_t) 10 * 100 + 40) * 4] - std::min (255, mid * 2)) <= 2, "EXPOSURE +1 stop doubles brightness");
    // EDGE FADE: corners gone, centre kept.
    Adjust fd; fd.fade = 0.6f;
    auto fa = processStill (*src, fd);
    check (meanAlpha (*fa, 0, 0, 8, 8) < 0.01f && meanAlpha (*fa, 55, 35, 65, 45) > 0.98f, "EDGE FADE: corners gone, centre kept");
    // BORDER shapes (v0.4): every shape keeps the centre, clears the corners at full BORDER, and BORDER 0
    // changes nothing. Oval at the same amount is exactly v0.2's EDGE FADE.
    for (int shape = 0; shape < borderChoices().size(); ++shape)
    {
        Adjust b; b.shape = shape; b.fade = 1.0f; b.rough = 0.7f;
        const float centre = borderMask (0.0f, 0.0f, 1.5f, b, 50, 50), corner = borderMask (0.98f, 0.98f, 1.5f, b, 99, 99);
        int bad = 0;
        for (int y = 0; y <= 20; ++y)
            for (int x = 0; x <= 20; ++x)
            {
                const float m = borderMask (x / 10.0f - 1.0f, y / 10.0f - 1.0f, 1.5f, b, x, y);
                if (! (m >= 0.0f && m <= 1.0f)) ++bad;
            }
        Adjust off = b; off.fade = 0.0f;
        check (centre > 0.99f && corner < 0.01f && bad == 0 && juce::exactlyEqual (borderMask (0.98f, 0.98f, 1.5f, off, 99, 99), 1.0f),
               "BORDER " + borderChoices()[shape] + ": centre kept, corner gone, mask in 0..1, BORDER 0 = no change");
    }
    {
        Adjust t; t.shape = 3; t.fade = 0.5f; t.rough = 1.0f;
        float lo = 1.0f, hi = 0.0f;   // along one side at a fixed depth: torn edge is ragged (some in, some out)
        for (int i = 0; i < 200; ++i) { const float m = borderMask (i / 100.0f - 1.0f, 0.75f, 1.0f, t, i, 0); lo = std::min (lo, m); hi = std::max (hi, m); }
        check (lo < 0.1f && hi > 0.9f, "TORN with ROUGH 1: the edge is ragged along a side");
        auto torn = processStill (*src, t);
        juce::XmlElement x ("A"); t.toXml (x);
        const auto back = Adjust::fromXml (x);
        check (back.shape == 3 && std::abs (back.rough - 1.0f) < 1e-4f && ! back.isDefault() && torn->points.size() == (size_t) kMaxPoints,
               "SHAPE + ROUGH saved with the project");
    }
    // CONTOURS 2 puts more dots on edges than CONTOURS 0.
    Adjust e0; e0.edges = 0.0f;
    Adjust e2; e2.edges = 2.0f;
    auto c0 = processStill (*src, e0), c2 = processStill (*src, e2);
    auto edgeShare = [] (const ImageData& d) { int n = 0; for (const auto& p : d.points) if (p.edge > 128) ++n; return (float) n / (float) d.points.size(); };
    check (edgeShare (*c2) > edgeShare (*c0) * 2.0f, "CONTOURS: dots move onto edges (" + juce::String (edgeShare (*c0), 3) + " -> " + juce::String (edgeShare (*c2), 3) + ")");
    check (Adjust().isDefault() && ! k.isDefault(), "default settings detected (no processing cost)");
}

// v0.4.2: exact ROTATE / FLIP, phone photos' EXIF orientation.
static juce::MemoryBlock jpegWithOrientation (const juce::Image& img, int orientation, bool bigEndian)
{
    juce::MemoryBlock jpg;
    {
        juce::MemoryOutputStream out (jpg, false);
        juce::JPEGImageFormat().writeImageToStream (img, out);
    }
    // APP1: "Exif\0\0" + TIFF header + IFD0 with one entry (0x0112 orientation, SHORT, 1 value).
    std::vector<uint8_t> t;
    auto u16 = [&] (uint32_t v) { if (bigEndian) { t.push_back ((uint8_t) (v >> 8)); t.push_back ((uint8_t) v); } else { t.push_back ((uint8_t) v); t.push_back ((uint8_t) (v >> 8)); } };
    auto u32 = [&] (uint32_t v) { if (bigEndian) { u16 (v >> 16); u16 (v & 0xffff); } else { u16 (v & 0xffff); u16 (v >> 16); } };
    t.push_back (bigEndian ? 'M' : 'I'); t.push_back (bigEndian ? 'M' : 'I'); u16 (42); u32 (8);
    u16 (1); u16 (0x0112); u16 (3); u32 (1); u16 ((uint32_t) orientation); u16 (0); u32 (0);
    std::vector<uint8_t> app { 0xff, 0xe1, 0, 0, 'E', 'x', 'i', 'f', 0, 0 };
    app.insert (app.end(), t.begin(), t.end());
    const size_t len = app.size() - 2;
    app[2] = (uint8_t) (len >> 8); app[3] = (uint8_t) len;
    juce::MemoryBlock out;
    out.append (jpg.getData(), 2);                       // SOI
    out.append (app.data(), app.size());
    out.append ((const char*) jpg.getData() + 2, jpg.getSize() - 2);
    return out;
}

static void testOrientation()
{
    // orientPixels on a 3 x 2 picture with numbered pixels.
    std::vector<uint8_t> px { 1, 2, 3, 4, 5, 6 };   // row 0: 1 2 3, row 1: 4 5 6 (1 byte per pixel)
    int w = 3, h = 2;
    orientPixels (px, w, h, 1, 1, false, false);    // 90 deg clockwise: rows 4 1 / 5 2 / 6 3
    check (w == 2 && h == 3 && px == std::vector<uint8_t> { 4, 1, 5, 2, 6, 3 }, "ROTATE 90: a quarter turn clockwise, exact");
    for (int i = 0; i < 3; ++i) orientPixels (px, w, h, 1, 1, false, false);
    check (w == 3 && h == 2 && px == std::vector<uint8_t> { 1, 2, 3, 4, 5, 6 }, "four quarter turns = the original");
    orientPixels (px, w, h, 1, 0, true, false);
    check (px == std::vector<uint8_t> { 3, 2, 1, 6, 5, 4 }, "FLIP left-right");
    orientPixels (px, w, h, 1, 0, true, true);
    check (px == std::vector<uint8_t> { 4, 5, 6, 1, 2, 3 }, "FLIP up-down");

    // A picture red on top, blue below: ROTATE 90 puts red on the right (dots' x > 0 are red).
    juce::Image pic (juce::Image::RGB, 80, 40, true);
    { juce::Graphics g (pic); g.setColour (juce::Colours::red); g.fillRect (0, 0, 80, 20); g.setColour (juce::Colours::blue); g.fillRect (0, 20, 80, 20); }
    auto src = stillFromImage (pic, "rb.png");
    Adjust r; r.rotate = 1;
    auto rot = processStill (*src, r);
    int redRight = 0, redLeft = 0;
    for (const auto& p : rot->points) if (p.r > 200 && p.b < 60) { if (p.x > 0.05f) ++redRight; else if (p.x < -0.05f) ++redLeft; }
    check (rot->width == 40 && rot->height == 80 && redRight > 1000 && redLeft == 0, "ROTATE 90 on a picture: red top -> right side, size 40x80");
    Adjust fv; fv.flipV = true;
    auto fl = processStill (*src, fv);
    int redBelow = 0;
    for (const auto& p : fl->points) if (p.r > 200 && p.b < 60 && p.y > 0.05f) ++redBelow;
    check (redBelow == 0, "FLIP UP/DN: red goes to the bottom");
    juce::XmlElement x ("A"); Adjust all; all.rotate = 3; all.flipH = true; all.flipV = true; all.toXml (x);
    const auto back = Adjust::fromXml (x);
    check (back.rotate == 3 && back.flipH && back.flipV && ! back.isDefault() && back.toneIsDefault(), "ROTATE / FLIP saved with the project");

    // EXIF: phone photo stored sideways with orientation 6 (= turn 90 clockwise to view).
    for (bool be : { false, true })
    {
        const auto bytes = jpegWithOrientation (pic, 6, be);
        check (jpegExifOrientation (bytes.getData(), bytes.getSize()) == 6, juce::String ("EXIF orientation read (") + (be ? "Motorola" : "Intel") + " byte order)");
        auto f = juce::File::createTempFile (".jpg");
        f.replaceWithData (bytes.getData(), bytes.getSize());
        const auto st = stillFromFile (f);
        f.deleteFile();
        check (st != nullptr && st->width == 40 && st->height == 80, "phone photo (EXIF 6) loads upright: 80x40 stored -> 40x80");
    }
    juce::MemoryBlock plain;
    { juce::MemoryOutputStream out (plain, false); juce::JPEGImageFormat().writeImageToStream (pic, out); }
    const char junk[] = "not a jpeg at all";
    check (jpegExifOrientation (plain.getData(), plain.getSize()) == 1 && jpegExifOrientation (junk, sizeof (junk)) == 1, "no EXIF / not a JPEG -> as stored");
}

static void testStatePersists()
{
    // SPIN angle, time etc. live in the processor: closing / reopening the window (or FL re-creating it on
    // another screen) must not reset a picture that was turned with SPIN.
    MayaProcessor p;
    setParam (p, "L1_spin", 0.5f);
    const float silence[kBands] {};
    ListenerInputs in; in.bands[0] = silence;
    for (int i = 0; i < 40; ++i) p.visual.update (1.0f / 30.0f, in, p.visualFrame);
    const float angle = p.visualFrame.spinAngle[0];
    const double t = p.visualFrame.time;
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        ed.reset();
    }
    check (angle > 0.1f && juce::exactlyEqual (p.visualFrame.spinAngle[0], angle) && juce::exactlyEqual (p.visualFrame.time, t),
           "SPIN angle + time survive closing the window (" + juce::String (angle, 2) + " rad)");
}

static void testVideo()
{
    check (MediaBank::frameAt (0.0, 10.0, 20) == 0 && MediaBank::frameAt (2.05, 10.0, 20) == 0 && MediaBank::frameAt (-0.05, 10.0, 20) == 19
           && MediaBank::frameAt (1.55, 10.0, 20) == 15, "video frame index: loops, plays backwards");
    const juce::File clip (juce::String (MAYA_TEST_DATA) + "/red_blue_2s.mp4");
    std::atomic<bool> cancel { false };
    std::atomic<float> progress { 0.0f };
    DecodedVideo dv;
    const bool ok = decodeVideo (clip.getFullPathName().toStdString(), 384, (size_t) 64 << 20, cancel, progress, dv);
    if (! ok)
    {
        std::cout << "SKIP: video decoding not available here (" << dv.error << ")\n";
        return;
    }
    check (dv.frames.size() >= 18 && dv.frames.size() <= 21 && std::abs (dv.fps - 10.0) < 0.6 && dv.width == 64 && dv.height == 48,
           "decodes the test clip: " + juce::String ((int) dv.frames.size()) + " frames, " + juce::String (dv.fps, 1) + " fps, "
           + juce::String (dv.width) + "x" + juce::String (dv.height));
    const auto& f0 = dv.frames.front();
    const auto& fl = dv.frames.back();
    check (f0[0] > 200 && f0[2] < 60 && fl[2] > 200 && fl[0] < 60, "colours right: first frame red, last blue (RGB order)");
    // Memory budget: a budget for 5 frames keeps ~5 evenly spread frames (lower frame rate).
    DecodedVideo small;
    decodeVideo (clip.getFullPathName().toStdString(), 384, (size_t) 64 * 48 * 3 * 5, cancel, progress, small);
    check (small.frames.size() >= 4 && small.frames.size() <= 6 && small.fps < 4.0, "long clip over budget: frames thinned out ("
           + juce::String ((int) small.frames.size()) + " frames at " + juce::String (small.fps, 2) + " fps)");

    // Through the media bank: playback time picks the frame.
    MediaBank bank;
    bank.loadVideo (0, 1, clip);
    check (bank.waitUntilIdle (10000), "media bank decodes the video in the background");
    const auto info = bank.info (0, 1);
    check (info.kind == SlotInfo::Video && info.frames >= 18 && info.processed != nullptr, "video slot ready, first frame built");
    bank.setPlayback (0, 1.5, 0b10);
    juce::Thread::sleep (200);
    bank.waitUntilIdle (2000);
    const auto later = bank.info (0, 1).processed;
    check (later != nullptr && later->rgba[2] > 200 && later->rgba[0] < 60 && (int) later->points.size() == (1 << kVideoPointBits),
           "at 1.5 s the slot shows a blue frame with 65 536 dots");
    bank.loadVideo (0, 2, juce::File ("/nonexistent/clip.mp4"));
    check (bank.info (0, 2).error == "file not found", "missing video file -> error shown, no crash");
}

static void testExport()
{
    // RGB -> NV12 (BT.709, video range): white 235, black 16, neutral chroma 128; red has V high, U low.
    {
        std::vector<uint8_t> px (4 * 2 * 4), nv ((size_t) 4 * 2 * 3 / 2);
        for (int i = 0; i < 8; ++i) { const uint8_t v = i < 2 || (i >= 4 && i < 6) ? 255 : 0; px[(size_t) i * 4] = px[(size_t) i * 4 + 1] = px[(size_t) i * 4 + 2] = v; px[(size_t) i * 4 + 3] = 255; }
        rgbaToNV12 (px.data(), 4, 2, nv.data());
        std::vector<uint8_t> red (4 * 2 * 4), nr ((size_t) 4 * 2 * 3 / 2);
        for (int i = 0; i < 8; ++i) { red[(size_t) i * 4] = 255; red[(size_t) i * 4 + 3] = 255; }
        rgbaToNV12 (red.data(), 4, 2, nr.data());
        check (nv[0] == 235 && nv[2] == 16 && nv[8] == 128 && nv[9] == 128 && nr[0] > 55 && nr[0] < 70 && nr[9] > 225 && nr[8] < 110,
               "RGB -> NV12 (BT.709): white Y " + juce::String (nv[0]) + ", black Y " + juce::String (nv[2]) + ", red Y "
               + juce::String (nr[0]) + " U " + juce::String (nr[8]) + " V " + juce::String (nr[9]));
    }
    // Settings: every size even (H.264), sensible data rates, saved in the project.
    bool even = true;
    for (auto& f : exportFormats()) even = even && f.width % 2 == 0 && f.height % 2 == 0;
    ExportSettings hd;
    ExportSettings huge; huge.format = 2; huge.fps = 60; huge.quality = 2;
    check (even && exportFormats().size() == 7 && hd.width() == 1920 && hd.height() == 1080 && hd.bitrate() > 8000000 && hd.bitrate() < 16000000
           && huge.bitrate() == 100000000, "export formats even-sized; 1080p30 High = " + juce::String (hd.bitrate() / 1.0e6, 1)
           + " Mbit/s, 4K60 Max capped at 100");
    {
        ExportSettings s; s.format = 3; s.fps = 60; s.quality = 2; s.audio = false; s.showFrame = false; s.folder = "/tmp/maya videos";
        MayaProcessor a;
        a.exporter.setSettings (s);
        juce::MemoryBlock mb;
        a.getStateInformation (mb);
        MayaProcessor b;
        b.setStateInformation (mb.getData(), (int) mb.getSize());
        const auto r = b.exporter.getSettings();
        check (r.format == 3 && r.fps == 60 && r.quality == 2 && ! r.audio && ! r.showFrame && r.folder == s.folder && r.width() == 1080 && r.height() == 1920,
               "VIDEO settings travel with the project (9:16, 60 fps, Max, no audio, folder)");
        check (b.apvts.getRawParameterValue ("L1_light") != nullptr, "...and the parameters still load next to them");
    }
    // RESET POSITION: the 7 position knobs back to default, SPIN angle back to 0.
    {
        MayaProcessor p;
        for (auto id : { "L2_x", "L2_y", "L2_z", "L2_tilt", "L2_turn" }) setParam (p, id, 0.6f);
        setParam (p, "L2_scale", 1.7f);
        setParam (p, "L2_spin", 0.8f);
        const float silence[kBands] {};
        ListenerInputs in; in.bands[0] = silence;
        for (int i = 0; i < 30; ++i) p.visual.update (1.0f / 30.0f, in, p.visualFrame);
        const float before = p.visualFrame.spinAngle[1];
        p.resetPosition (1);
        p.visual.update (1.0f / 30.0f, in, p.visualFrame);
        bool defaults = true;
        for (int i : { L_x, L_y, L_z, L_scale, L_tilt, L_turn, L_spin })
        {
            auto* prm = p.apvts.getParameter (layerId (1, i));
            defaults = defaults && std::abs (prm->getValue() - prm->getDefaultValue()) < 1e-6f;
        }
        // (One frame after the reset the smoothed SPIN speed is still gliding down: the angle is a hair above 0.)
        check (before > 0.3f && defaults && std::abs (p.visualFrame.spinAngle[1]) < 0.05f,
               "RESET POSITION: X Y Z SCALE TILT TURN SPIN at default, SPIN angle " + juce::String (before, 2) + " -> 0 rad");
    }
    // Letterbox: a 9:16 video in a wide window = centred, full height.
    {
        int x, y, w, h;
        PictureDriver::fitAspect (1600, 900, 1080, 1920, x, y, w, h);
        int x2, y2, w2, h2;
        PictureDriver::fitAspect (800, 900, 1920, 1080, x2, y2, w2, h2);
        check (h == 900 && w == 506 && x == 547 && y == 0 && w2 == 800 && h2 == 450 && y2 == 225, "frame shape in the window: 9:16 pillarbox, 16:9 letterbox");
    }
    // The encoder itself (Windows: Media Foundation, Linux: ffmpeg): 1 s, colour bars moving, a tone.
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("maya-encoder-test");
        dir.deleteRecursively();
        dir.createDirectory();
        const auto file = dir.getChildFile ("enc test.mp4");
        EncoderSettings es;
        es.path = file.getFullPathName().toStdString();
        es.width = 320; es.height = 180; es.fps = 30; es.videoBitrate = 2000000; es.audio = true; es.sampleRate = 48000;
        auto enc = createVideoEncoder();
        std::string err;
        if (! enc->open (es, err))
        {
            std::cout << "SKIP: no video encoder here (" << err << ")\n";
        }
        else
        {
            std::vector<uint8_t> px ((size_t) 320 * 180 * 4);
            std::vector<int16_t> pcm (1600 * 2);
            bool ok = true;
            for (int f = 0; f < 30; ++f)
            {
                for (int y = 0; y < 180; ++y)
                    for (int x = 0; x < 320; ++x)
                    {
                        auto* q = &px[((size_t) y * 320 + (size_t) x) * 4];
                        q[0] = y < 90 ? 230 : 20; q[1] = 20; q[2] = y < 90 ? 20 : 230; q[3] = 255;   // red on top, blue below
                    }
                for (int i = 0; i < 1600; ++i)
                    pcm[(size_t) i * 2] = pcm[(size_t) i * 2 + 1] = (int16_t) (8000 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * (f * 1600 + i) / 48000.0));
                ok = enc->addFrame (px.data()) && ok;
                ok = enc->addAudio (pcm.data(), 1600) && ok;
            }
            ok = enc->finish (err) && ok;
            enc.reset();
            check (ok && file.getSize() > 2000, "encoder writes an .mp4 (" + juce::String (file.getSize()) + " bytes" + (err.empty() ? "" : ", " + juce::String (err)) + ")");
            std::atomic<bool> cancel { false };
            std::atomic<float> progress { 0.0f };
            DecodedVideo dv;
            if (decodeVideo (es.path, 320, (size_t) 64 << 20, cancel, progress, dv) && ! dv.frames.empty())
            {
                const auto& f0 = dv.frames.front();
                const size_t top = ((size_t) (dv.height / 4) * (size_t) dv.width + (size_t) dv.width / 2) * 3;
                const size_t bottom = ((size_t) (dv.height * 3 / 4) * (size_t) dv.width + (size_t) dv.width / 2) * 3;
                check (std::abs ((int) dv.frames.size() - 30) <= 1 && f0[top] > 180 && f0[top + 2] < 70 && f0[bottom + 2] > 180 && f0[bottom] < 70,
                       "...and it plays back: " + juce::String ((int) dv.frames.size()) + " frames, red on top, blue below (right way up, right colours)");
            }
            else
                std::cout << "SKIP: can't decode the written video here (" << dv.error << ")\n";
        }
        dir.deleteRecursively();
    }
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
    setParam (p, "M1_dst", (float) (targetIndex (1, L_explode) + 1));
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
    // MORPH TIME (v0.4): a jump of IMAGE travels at one picture per MORPH TIME, at a steady pace.
    setParam (p, "L1_morphTime", 2.0f);
    setParam (p, "L1_image", 0.0f);
    for (int i = 0; i < 600; ++i) vs.update (1.0f / 60.0f, quiet, f);
    check (f.l[0][L_image] < 0.001f, "IMAGE back at picture 1");
    setParam (p, "L1_image", 1.0f);
    for (int i = 0; i < 60; ++i) vs.update (1.0f / 60.0f, quiet, f);
    const float afterOne = f.l[0][L_image];
    for (int i = 0; i < 60; ++i) vs.update (1.0f / 60.0f, quiet, f);
    const float afterTwo = f.l[0][L_image];
    for (int i = 0; i < 30; ++i) vs.update (1.0f / 60.0f, quiet, f);
    check (std::abs (afterOne - 0.5f) < 0.04f && std::abs (afterTwo - 1.0f) < 0.04f && std::abs (f.l[0][L_image] - 1.0f) < 0.001f,
           "MORPH TIME 2 s: half way after 1 s (" + juce::String (afterOne, 3) + "), there after 2 s (" + juce::String (afterTwo, 3) + "), then stays");
    setParam (p, "L1_morphTime", 0.0f);
    setParam (p, "L1_image", 3.0f);
    for (int i = 0; i < 30; ++i) vs.update (1.0f / 60.0f, quiet, f);
    check (f.l[0][L_image] > 2.9f, "MORPH TIME 0: IMAGE follows quickly (" + juce::String (f.l[0][L_image], 2) + " after 0.5 s)");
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
    p.media.waitUntilIdle (5000);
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

    // MORPH styles (v0.4): half way between two pictures, every style renders without GL errors, with
    // dots and lines, and the styles look different from each other.
    {
        p.media.setStill (0, 1, cachedBuiltin (0));
        setParam (p, "L1_morphTime", 0.0f);
        setParam (p, "L1_lines", 0.6f);
        setParam (p, "L1_image", 0.5f);
        std::vector<std::vector<uint8_t>> shots;
        bool allOk = true;
        juce::String levels;
        for (int style = 0; style < morphChoices().size(); ++style)
        {
            setParam (p, "L1_morph", (float) style);
            const double m = renderFrames (25);
            gl.run ([&] { err = glGetError(); });
            allOk = allOk && err == GL_NO_ERROR && m > 0.3 && m < 200.0;
            levels << morphChoices()[style] << " " << juce::String (m, 1) << "  ";
            shots.push_back (px);
        }
        check (allOk, "every MORPH style renders mid-morph, no GL error (" + levels.trim() + ")");
        int distinct = 0;
        for (size_t a = 0; a < shots.size(); ++a)
            for (size_t b = a + 1; b < shots.size(); ++b)
            {
                double d = 0.0;
                for (size_t i = 0; i < shots[a].size(); ++i) d += std::abs ((int) shots[a][i] - (int) shots[b][i]);
                if (d / (double) shots[a].size() > 0.5) ++distinct;
            }
        const int pairs = (int) (shots.size() * (shots.size() - 1) / 2);
        check (distinct == pairs, "the MORPH styles look different (" + juce::String (distinct) + " of " + juce::String (pairs) + " pairs differ)");
        setParam (p, "L1_image", 0.0f);
        setParam (p, "L1_lines", 0.0f);
        renderFrames (20);
    }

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
    setParam (p, "G_vignette", 0.45f);   // (FLASH 90 % is a near-white frame by design; the corners must still be darker)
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

// v0.1's starting scene (images, layer 1 look, listener windows, routing). v0.3 starts plain (user's
// wish), so the demos set this up themselves to stay comparable.
static void classicScene (MayaProcessor& p)
{
    p.media.setStill (0, 0, cachedBuiltin (3));
    p.media.setStill (1, 0, cachedBuiltin (2));
    p.media.setStill (1, 1, cachedBuiltin (0));
    p.media.setStill (1, 2, cachedBuiltin (1));
    p.media.setStill (2, 0, cachedBuiltin (4));
    setParam (p, "L1_z", -1.5f); setParam (p, "L1_scale", 1.9f); setParam (p, "L1_flow", 0.25f);
    setParam (p, "L1_density", 0.5f); setParam (p, "L1_size", 0.25f); setParam (p, "L1_color", 0.8f);
    setParam (p, "L3_light", 0.0f);
    for (int l = 0; l < kLayers; ++l)
    {
        if (l > 0) { setParam (p, layerId (l, L_flow), 0.08f); setParam (p, layerId (l, L_color), 0.5f); }
        setParam (p, layerId (l, L_depth), 0.35f); setParam (p, layerId (l, L_cut), 0.06f);
    }
    setParam (p, "G_trails", 0.45f); setParam (p, "G_bloom", 0.5f); setParam (p, "G_chroma", 0.08f);
    setParam (p, "G_vignette", 0.45f); setParam (p, "G_grain", 0.12f);
    const float freq[] = { 55.0f, 160.0f, 1500.0f, 9000.0f }, width[] = { 1.0f, 1.3f, 3.0f, 3.0f }, rel[] = { 220.0f, 250.0f, 300.0f, 140.0f };
    const int mode[] = { 1, 0, 0, 1 };
    for (int a = 0; a < kListeners; ++a)
    {
        setParam (p, listenerId (a, "freq"), freq[a]); setParam (p, listenerId (a, "width"), width[a]);
        setParam (p, listenerId (a, "mode"), (float) mode[a]); setParam (p, listenerId (a, "release"), rel[a]);
    }
    p.addModulation (S_L1, targetIndex (1, L_explode), 0.10f);
    p.addModulation (S_L1, G_flash, 0.12f);
    p.addModulation (S_L2, targetIndex (0, L_flow), 0.45f);
    p.addModulation (S_L3, targetIndex (1, L_swirl), 0.15f);
    p.addModulation (S_L4, targetIndex (1, L_glitch), 0.30f);
    p.addModulation (S_L4, G_chroma, 0.30f);
    p.addModulation (S_L1, targetIndex (1, L_size), 0.10f);
    p.addModulation (S_Wave, targetIndex (0, L_hue), 0.15f);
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

// Second demo (v0.2): a video on the back layer (a zooming fractal, KEY Dark removes its black),
// the light being turned into a line drawing (CONTOURS) in front, video clock = Song.
static const Key kVideoScript[] = {
    { 0.0f, "L1_light", 1.0f }, { 0.0f, "L1_scale", 1.25f }, { 0.0f, "L1_z", -0.8f }, { 0.0f, "L1_color", 0.6f },
    { 0.0f, "L1_depth", 0.3f }, { 0.0f, "L1_tilt", 0.0f }, { 10.0f, "L1_tilt", 0.35f },
    { 0.0f, "L1_lines", 0.0f }, { 6.0f, "L1_lines", 0.0f }, { 9.0f, "L1_lines", 0.35f },
    { 0.0f, "L1_mirror", 0.0f }, { 12.0f, "L1_mirror", 0.0f }, { 14.0f, "L1_mirror", 1.0f },
    { 0.0f, "L1_flow", 0.1f }, { 0.0f, "G_journey", 0.0f }, { 16.0f, "G_journey", 1.0f },
    { 0.0f, "G_moodA", 2.0f }, { 0.0f, "G_moodB", 3.0f }, // Acid -> Holy
    { 0.0f, "L2_light", 0.0f }, { 3.0f, "L2_light", 0.0f }, { 5.0f, "L2_light", 1.0f },
    { 0.0f, "L2_cut", 0.3f }, { 0.0f, "G_trails", 0.5f }, { 0.0f, "L1_vclock", 1.0f },
};
static const Key* gScript = kScript;
static size_t gScriptSize = std::size (kScript);

static void applyScript (MayaProcessor& p, float t)
{
    // For each parameter: linear between its surrounding keys (held before the first / after the last).
    std::map<juce::String, std::vector<const Key*>> byId;
    for (size_t i = 0; i < gScriptSize; ++i) byId[gScript[i].id].push_back (&gScript[i]);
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


static int renderDemo (const juce::File& wav, const juce::File& out, int W, int H, const juce::File& video = {})
{
    if (video.existsAsFile())
    {
        gScript = kVideoScript;
        gScriptSize = std::size (kVideoScript);
    }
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
    classicScene (p);
    if (video.existsAsFile())
    {
        Adjust key;
        key.key = 1; key.keyAmount = 0.12f; key.keySoft = 0.1f;
        key.exposure = 1.0f; key.saturation = 1.4f; key.edges = 0.6f;
        p.media.loadVideo (0, 0, video, key);
        Adjust lines;
        lines.edges = 2.0f; lines.saturation = 0.3f;
        p.media.setAdjust (1, 0, lines);
    }
    p.media.waitUntilIdle (60000);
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
        vs.update ((float) (1.0 / fps), in, f, i / fps);
        for (int l = 0; l < kLayers; ++l)
            p.media.setPlayback (l, f.videoTime[l], f.visibleMask[l]);
        p.media.waitUntilIdle (2000);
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

// v0.4 morph demo: one layer, two pictures with a TORN border; IMAGE flips every 3 s and each MORPH
// style gets two flips (6 s). No audio. Raw RGB frames, 30 fps, like --demo.
static int renderMorphDemo (const juce::File& out, int W, int H)
{
    GLHarness gl;
    if (! gl.open()) { std::cerr << "no GL\n"; return 1; }
    MayaProcessor p;
    Adjust torn; torn.shape = 3; torn.fade = 0.35f; torn.rough = 0.8f;
    p.media.setStill (0, 0, cachedBuiltin (2), torn);
    p.media.setStill (0, 1, cachedBuiltin (0), torn);
    p.media.waitUntilIdle (60000);
    setParam (p, "L1_lines", 0.35f); setParam (p, "L1_flow", 0.06f); setParam (p, "L1_color", 0.6f);
    setParam (p, "L1_morphTime", 2.0f); setParam (p, "L1_fly", 0.5f); setParam (p, "G_trails", 0.25f);
    VisualState vs;
    vs.bind (p.apvts);
    Frame f;
    const float silence[kBands] {};
    ListenerInputs in; in.bands[0] = silence;
    Renderer r;
    Offscreen off;
    bool ok = false;
    gl.run ([&] { ok = r.init(); off.create (W, H); });
    if (! ok) { std::cerr << r.error << "\n"; return 1; }
    std::unique_ptr<juce::FileOutputStream> os (out.createOutputStream());
    os->setPosition (0);
    os->truncate();
    const double fps = 30.0;
    const int styles = morphChoices().size(), frames = (int) (styles * 6.0 * fps);
    for (int i = 0; i < frames; ++i)
    {
        const double t = i / fps;
        setParam (p, "L1_morph", (float) std::min (styles - 1, (int) (t / 6.0)));
        setParam (p, "L1_image", ((int) ((t + 0.5) / 3.0)) % 2 == 1 ? 1.0f : 0.0f);
        vs.update ((float) (1.0 / fps), in, f, t);
        std::vector<uint8_t> px;
        gl.run ([&] { r.render (f, p.getImages(), W, H, off.fbo); px = off.read(); });
        os->write (px.data(), px.size());
    }
    os->flush();
    gl.run ([&] { r.release(); off.destroy(); });
    gl.close();
    return 0;
}

// The editor as a PNG: the panel via a component snapshot, the picture area filled with a frame from
// the real renderer (head-less EGL; the GL view itself can't be captured without a window).
static int snapshot (const juce::File& out, int layerTab, const juce::String& scene)
{
    MayaProcessor p;
    // "ears": three Maya Ears (kick, bass, hats tracks) + AUTO-ROUTE, like a real session.
    std::vector<std::unique_ptr<EarProcessor>> ears;
    if (scene == "ears" || scene == "classic" || scene == "borders")
    {
        classicScene (p);
        for (int s = 0; s < kSlots; ++s) p.removeModulation (s);
    }
    if (scene == "borders")   // v0.4: the main picture with a smoke border, the background torn
    {
        Adjust smoke; smoke.shape = 4; smoke.fade = 0.6f; smoke.rough = 0.8f;
        Adjust torn; torn.shape = 3; torn.fade = 0.3f; torn.rough = 0.9f;
        p.media.setAdjust (1, 0, smoke);
        p.media.setAdjust (0, 0, torn);
    }
    if (scene == "ears")
    {
        for (auto n : { "Kick", "Bass", "Hats" })
        {
            ears.push_back (std::make_unique<EarProcessor>());
            ears.back()->setEarName (n, true);
            ears.back()->prepareToPlay (48000.0, 480);
            feedTone (*ears.back(), juce::String (n) == "Kick" ? 55.0f : juce::String (n) == "Bass" ? 110.0f : 9000.0f, 10);
        }
        p.autoRouteEars();
        std::array<std::array<float, kBands>, kListeners> st {};
        ListenerInputs li;
        p.readBands (st, li);
    }
    p.media.waitUntilIdle (5000);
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

// ---- Video export, end to end: processor + window drawing + encoder, like in FL ------------------------
struct TestHead : juce::AudioPlayHead
{
    std::atomic<bool> playing { false };
    std::atomic<double> seconds { 0.0 };
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (playing.load());
        p.setTimeInSeconds (seconds.load());
        return p;
    }
};

static juce::String probe (const juce::File& f, const juce::String& what)
{
    juce::ChildProcess cp;
    juce::StringArray cmd { "ffprobe", "-v", "error" };
    cmd.addArray (juce::StringArray::fromTokens (what, " ", ""));
    cmd.add (f.getFullPathName());
    if (! cp.start (cmd)) return {};
    return cp.readAllProcessOutput().trim();
}

/// Records `seconds` of a kick-like tone through Maya, FL-style. offline = FL's song export (as fast as it
/// goes, every frame waited for), else live (real-time pacing). Returns the file (or none).
static juce::File recordWithMaya (bool offline, double seconds, int format, int fps, int& framesExpected, int& missed, juce::String& status)
{
    MayaProcessor p;
    classicScene (p);
    p.media.waitUntilIdle (5000);
    TestHead head;
    p.setPlayHead (&head);
    p.setRateAndBufferSizeDetails (48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    p.setNonRealtime (offline);
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (offline ? "maya-export-offline" : "maya-export-live");
    dir.deleteRecursively();
    ExportSettings s;
    s.format = format; s.fps = fps; s.quality = 0; s.folder = dir.getFullPathName();
    p.exporter.setSettings (s);
    p.exporter.arm();

    Renderer r;
    r.init();
    PictureDriver driver (p);
    Offscreen screen;
    screen.create (480, 270);
    p.exporter.setRendererAlive (true);

    std::atomic<bool> audioDone { false };
    std::atomic<int64_t> totalSamples { 0 };
    std::thread audio ([&]
    {
        juce::AudioBuffer<float> buf (juce::jmax (2, p.getTotalNumInputChannels()), 512);
        juce::MidiBuffer midi;
        const int blocks = (int) std::ceil (seconds * 48000.0 / 512.0);
        head.playing = true;
        const double start = juce::Time::getMillisecondCounterHiRes();
        int64_t pos = 0;
        for (int b = 0; b < blocks; ++b)
        {
            buf.clear();
            for (int i = 0; i < 512; ++i, ++pos)
            {
                const double t = (double) pos / 48000.0, beat = std::fmod (t, 0.5);
                const float v = (float) (0.8 * std::exp (-beat * 12.0) * std::sin (2.0 * juce::MathConstants<double>::pi * 55.0 * beat));
                buf.setSample (0, i, v); buf.setSample (1, i, v);
            }
            head.seconds = (double) b * 512.0 / 48000.0;
            p.processBlock (buf, midi);
            totalSamples += 512;
            if (! offline)   // live: real-time pace
                while (juce::Time::getMillisecondCounterHiRes() - start < (b + 1) * 512.0 / 48.0)
                    juce::Thread::sleep (1);
        }
        head.playing = false;   // FL stops: the recording ends
        buf.clear();
        p.processBlock (buf, midi);
        audioDone = true;
    });

    const double t0 = juce::Time::getMillisecondCounterHiRes();
    double last = t0;
    while (juce::Time::getMillisecondCounterHiRes() - t0 < 240000.0)
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        driver.renderFrame (r, (float) ((now - last) / 1000.0), screen.fbo, screen.w, screen.h);
        last = now;
        if (audioDone && p.exporter.state() == VideoExporter::State::Idle)
            break;
        juce::Thread::sleep (offline ? 1 : 15);
    }
    audio.join();
    framesExpected = (int) std::ceil ((double) totalSamples.load() * fps / 48000.0 - 1e-9);
    status = p.exporter.statusText();
    missed = 0;
    if (auto i = status.indexOf ("("); status.contains ("shown twice") && i >= 0)
        missed = status.substring (i + 1).getIntValue();
    p.exporter.setRendererAlive (false);
    driver.release();
    r.release();
    screen.destroy();
    p.setPlayHead (nullptr);
    return p.exporter.lastFile();
}

static void testExportGL()
{
    GLHarness gl;
    if (! gl.open()) { check (false, "OpenGL context for the export checks"); return; }
    if (probe ({}, "-version").isEmpty() && ! juce::File ("/usr/bin/ffprobe").existsAsFile())
    {
        std::cout << "SKIP: no ffmpeg / ffprobe here\n";
        gl.close();
        return;
    }
    // FL's song export: every frame waited for -> exact frame count, no frame shown twice.
    {
        int expected = 0, missed = 0;
        juce::String status;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto f = recordWithMaya (true, 2.0, 1, 24, expected, missed, status);
        const double took = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        check (f.existsAsFile(), "offline export (FL's song export) saved a file: " + status + " (took " + juce::String (took, 1) + " s)");
        if (f.existsAsFile())
        {
            const auto v = probe (f, "-count_frames -select_streams v:0 -show_entries stream=nb_read_frames,width,height,r_frame_rate -of csv=p=0");
            const auto a = probe (f, "-select_streams a:0 -show_entries stream=codec_name,sample_rate,channels -of csv=p=0");
            const auto dur = probe (f, "-select_streams a:0 -show_entries stream=duration -of csv=p=0").getDoubleValue();
            const auto parts = juce::StringArray::fromTokens (v, ",", "");
            check (parts.size() >= 4 && parts[0] == "1280" && parts[1] == "720" && parts[2] == "24/1" && parts[3].getIntValue() == expected,
                   "offline: 1280x720, 24 fps, every frame there (" + v + ", expected " + juce::String (expected) + " frames)");
            check (a.startsWith ("aac,48000,2") && std::abs (dur - expected / 24.0) < 0.1,
                   "offline: AAC stereo 48 kHz sound track, as long as the picture (" + a + ", " + juce::String (dur, 2) + " s)");
            check (missed == 0, "offline: no frame shown twice");
            // The picture is there and moves with the kick: frames differ.
            const auto rawFile = f.getSiblingFile ("frames.gray");
            juce::ChildProcess cp;
            cp.start (juce::StringArray { "ffmpeg", "-v", "error", "-y", "-i", f.getFullPathName(), "-vf", "scale=32:18,format=gray",
                                          "-f", "rawvideo", rawFile.getFullPathName() });
            cp.waitForProcessToFinish (60000);
            juce::MemoryBlock raw;
            rawFile.loadFileAsData (raw);
            const size_t fs = 32 * 18, n = raw.getSize() / fs;
            const auto* d = static_cast<const uint8_t*> (raw.getData());
            double mean = 0.0, change = 0.0;
            for (size_t i = 0; i < n * fs; ++i) mean += d[i];
            for (size_t k = 1; k < n; ++k)
                for (size_t i = 0; i < fs; ++i) change += std::abs ((int) d[k * fs + i] - (int) d[(k - 1) * fs + i]);
            mean /= (double) juce::jmax<size_t> (1, n * fs);
            change /= (double) juce::jmax<size_t> (1, (n - 1) * fs);
            check (n > 10 && mean > 2.0 && change > 0.3, "offline: the video shows Maya's picture (mean level " + juce::String (mean, 1)
                   + ") and it moves (" + juce::String (change, 2) + " per frame)");
            // Sync: the kick hits every 0.5 s = every 12 frames. The picture brightens on the frame right after each
            // hit (frames 13, 25, 37) and nowhere else as much: picture and sound line up to the frame.
            std::vector<double> m (n, 0.0);
            for (size_t k = 0; k < n; ++k) { for (size_t i = 0; i < fs; ++i) m[k] += d[k * fs + i]; m[k] /= (double) fs; }
            // For each hit frame h: no brightening yet AT h (nothing early), the big jump at h + 1, and that jump is the
            // biggest of its beat.
            bool synced = n >= 40;
            juce::String rises;
            for (size_t h : { (size_t) 12, (size_t) 24, (size_t) 36 })
            {
                if (h + 11 >= n) { synced = false; break; }
                const double before = m[h] - m[h - 1], jump = m[h + 1] - m[h];
                double later = -1e9;
                for (size_t k = h + 2; k <= h + 11; ++k) later = juce::jmax (later, m[k] - m[k - 1]);
                synced = synced && before < 0.5 && jump > 2.0 && jump > later;
                rises << juce::String (jump, 1) << " ";
            }
            rises = rises.trim();
            check (synced, "offline: picture in sync with the kick to the frame (brightness jumps on the frame after each hit: " + rises + ")");
        }
    }
    // Live (FL playing): real-time pacing; the file stays exactly as long as the song part, frames that came
    // late repeat.
    {
        int expected = 0, missed = 0;
        juce::String status;
        const auto f = recordWithMaya (false, 1.5, 1, 24, expected, missed, status);
        check (f.existsAsFile(), "live recording saved a file: " + status);
        if (f.existsAsFile())
        {
            const auto v = probe (f, "-count_frames -select_streams v:0 -show_entries stream=nb_read_frames -of csv=p=0");
            check (v.getIntValue() == expected, "live: exactly as many frames as the song time needs (" + v + " of " + juce::String (expected)
                   + ", " + juce::String (missed) + " repeated because this container draws slowly)");
        }
    }
    gl.close();
}

int main (int argc, char** argv)
{
    // Unbuffered output + a crash handler with a stack trace: on Windows CI a crash otherwise loses every
    // line printed before it (stdout to a pipe is fully buffered), and ctest only says "SegFault".
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    std::cout << std::unitbuf;
    juce::SystemStats::setApplicationCrashHandler ([] (void*)
    {
        std::cout << "\nCRASH. Stack:\n" << juce::SystemStats::getStackBacktrace() << std::endl;
        std::_Exit (99);
    });
    juce::ScopedJuceInitialiser_GUI gui;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add (argv[i]);

    if (args[0] == "--demo" && args.size() >= 5)
        return renderDemo (juce::File (args[1]), juce::File (args[2]), args[3].getIntValue(), args[4].getIntValue(),
                           args.size() >= 6 ? juce::File (args[5]) : juce::File());
    if (args[0] == "--morphdemo" && args.size() >= 4)
        return renderMorphDemo (juce::File (args[1]), args[2].getIntValue(), args[3].getIntValue());
    if (args[0] == "--bench")
    {
        auto im = makeBuiltin (3);
        ImageData d = *im;
        auto t1 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 10; ++i) buildCloud (d, 5, kVideoPointBits, false);
        std::cout << "video-style cloud " << (juce::Time::getMillisecondCounterHiRes() - t1) / 10 << " ms\n";
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 10; ++i) buildCloud (d, 5);
        std::cout << "cloud " << (juce::Time::getMillisecondCounterHiRes() - t0) / 10 << " ms at " << d.width << "x" << d.height << "\n";
        // A video frame (384 x 216) through each ADJUST option: the per-frame cost on the media worker.
        auto src = makeBuiltin (3);
        std::vector<uint8_t> frame ((size_t) 384 * 216 * 4);
        for (size_t k = 0; k < frame.size(); ++k) frame[k] = (uint8_t) ((k * 2654435761u) >> 24);
        auto timeIt = [&] (const char* what, const Adjust& a)
        {
            const auto s0 = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 10; ++i) processPixels ("v", -1, 384, 216, frame, a, kVideoPointBits, false, 777u);
            std::cout << "video frame, " << what << ": " << (juce::Time::getMillisecondCounterHiRes() - s0) / 10 << " ms\n";
        };
        timeIt ("default", {});
        { Adjust a; a.exposure = 0.5f; a.contrast = 1.3f; a.mid = 0.2f; a.saturation = 1.4f; timeIt ("tone (exposure, contrast, midtones, saturation)", a); }
        { Adjust a; a.key = 3; a.keyAmount = 0.3f; timeIt ("KEY background colour", a); }
        for (int sh = 0; sh < borderChoices().size(); ++sh) { Adjust a; a.shape = sh; a.fade = 0.5f; timeIt (("BORDER " + borderChoices()[sh]).toRawUTF8(), a); }
        { Adjust a; a.edges = 2.0f; timeIt ("CONTOURS 200", a); }
        return 0;
    }
    if (args[0] == "--exportdemo" && args.size() >= 4)
    {
        // A real export through the plugin's own path (FL-song-export style): --exportdemo <format> <seconds> <fps>
        GLHarness gl;
        if (! gl.open()) return 1;
        int expected = 0, missed = 0;
        juce::String status;
        const auto f = recordWithMaya (true, args[2].getDoubleValue(), args[1].getIntValue(), args[3].getIntValue(), expected, missed, status);
        std::cout << status << "\n" << f.getFullPathName() << "\n";
        gl.close();
        return f.existsAsFile() ? 0 : 1;
    }
    if (args[0] == "--snapshot" && args.size() >= 2)
        return snapshot (juce::File (args[1]), args.size() >= 3 ? args[2].getIntValue() : -1, args[3]);

    std::cout << "-- testParams\n"; testParams();
    std::cout << "-- testAnalyzer\n"; testAnalyzer();
    std::cout << "-- testListeners\n"; testListeners();
    std::cout << "-- testImages\n"; testImages();
    std::cout << "-- testStateAndAudio\n"; testStateAndAudio();
    std::cout << "-- testAdjust\n"; testAdjust();
    std::cout << "-- testOrientation\n"; testOrientation();
    std::cout << "-- testStatePersists\n"; testStatePersists();
    std::cout << "-- testVideo\n"; testVideo();
    std::cout << "-- testExport\n"; testExport();
    std::cout << "-- testVisualState\n"; testVisualState();
    std::cout << "-- testEars\n"; testEars();
    std::cout << "-- testFreshStart\n"; testFreshStart();
    std::cout << "-- testEditorLifecycle\n"; testEditorLifecycle();
    std::cout << "-- testHostMenu\n"; testHostMenu();
    if (args.contains ("--gl"))
    {
        testRenderer();
        std::cout << "-- testExportGL\n"; testExportGL();
    }
    std::cout << "\n" << (checks - failures) << " / " << checks << " checks passed\n";
    return failures;
}
