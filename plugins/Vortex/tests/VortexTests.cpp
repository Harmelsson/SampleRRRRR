// Vortex — headless checks. Drives the real VortexProcessor with sines / noise / a little synthetic
// song and measures what comes out: neutral = sample-exact copy (delayed by the reported latency),
// black holes pull a tone towards their frequency and swallow it at 100 %, the center changes level
// and crushes, the whirlpool carries sound into the other channel, nothing ever blows up.
//   VortexTests                     run all checks (exit code = number of failures)
//   VortexTests --wav dir           also write demo renders (dry + settings) as WAVs
//   VortexTests --snapshot x.png    also render the editor to a PNG (xvfb-run on Linux)
//   VortexTests --bench             print CPU use
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <iostream>
#include <map>
#include <random>
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace vortex;
using Sig = std::vector<float>;
static constexpr double kSr = 48000.0;
static constexpr int kBlock = 512;

static int failures = 0, checks = 0;
static void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok) { ++failures; std::cout << "FAIL: " << what << std::endl; }
    else std::cout << "ok:   " << what << std::endl;
}

using Settings = std::map<juce::String, float>;

struct Rig
{
    VortexProcessor p;
    explicit Rig (const Settings& s = {}, int channels = 2)
    {
        const auto set = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        juce::AudioProcessor::BusesLayout l;
        l.inputBuses.add (set);
        l.outputBuses.add (set);
        p.setBusesLayout (l);
        apply (s);
        p.prepareToPlay (kSr, kBlock);
    }
    void apply (const Settings& s)
    {
        for (auto& [id, v] : s)
        {
            auto* prm = p.apvts.getParameter (id);
            jassert (prm != nullptr);
            if (prm == nullptr) { std::cout << "missing param " << id << std::endl; ++failures; continue; }
            prm->setValueNotifyingHost (prm->convertTo0to1 (v));
        }
    }
    /// Runs L / R through the plugin (in blocks), returns the output.
    std::pair<Sig, Sig> run (const Sig& l, const Sig& r, std::function<void (int)> perBlock = {})
    {
        const int chans = p.getTotalNumOutputChannels();
        Sig ol (l.size()), orr (r.size());
        juce::AudioBuffer<float> buf (chans, kBlock);
        juce::MidiBuffer midi;
        for (size_t at = 0, blk = 0; at < l.size(); at += kBlock, ++blk)
        {
            if (perBlock) perBlock ((int) blk);
            const int n = (int) std::min<size_t> (kBlock, l.size() - at);
            buf.setSize (chans, n, false, false, true);
            for (int i = 0; i < n; ++i)
            {
                buf.setSample (0, i, l[at + (size_t) i]);
                if (chans > 1) buf.setSample (1, i, r[at + (size_t) i]);
            }
            p.processBlock (buf, midi);
            for (int i = 0; i < n; ++i)
            {
                ol[at + (size_t) i] = buf.getSample (0, i);
                orr[at + (size_t) i] = chans > 1 ? buf.getSample (1, i) : 0.0f;
            }
        }
        return { ol, orr };
    }
};

static Sig sine (double hz, double sec, float amp = 0.3f)
{
    Sig x ((size_t) (kSr * sec));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * (double) i / kSr);
    return x;
}
static Sig noise (double sec, float amp, unsigned seed)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<float> u (-amp, amp);
    Sig x ((size_t) (kSr * sec));
    for (auto& v : x) v = u (rng);
    return x;
}
static float rms (const Sig& x, size_t from, size_t to)
{
    double s = 0; to = std::min (to, x.size());
    for (size_t i = from; i < to; ++i) s += (double) x[i] * x[i];
    return (float) std::sqrt (s / std::max<size_t> (1, to - from));
}
static float db (float lin) { return 20.0f * std::log10 (lin + 1.0e-12f); }
static bool finiteAll (const Sig& x) { for (float v : x) if (! std::isfinite (v)) return false; return true; }
static float peak (const Sig& x) { float m = 0; for (float v : x) m = std::max (m, std::abs (v)); return m; }

/// Power spectrum (Hann, 2^15) of the tail of x; returns (bin Hz, magnitudes).
static std::vector<float> spectrum (const Sig& x, size_t from)
{
    constexpr int order = 15, n = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> d (2 * n, 0.0f);
    for (int i = 0; i < n && from + (size_t) i < x.size(); ++i)
        d[(size_t) i] = x[from + (size_t) i] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / n));
    fft.performFrequencyOnlyForwardTransform (d.data(), true);
    d.resize (n / 2);
    return d;
}
static double binHz() { return kSr / 32768.0; }
static double peakHz (const Sig& x, size_t from)
{
    auto s = spectrum (x, from);
    size_t best = 1;
    for (size_t k = 1; k < s.size(); ++k) if (s[k] > s[best]) best = k;
    return (double) best * binHz();
}
/// Level (dB) of the band [lo, hi] Hz relative to the whole spectrum's energy.
static float bandShare (const Sig& x, size_t from, double lo, double hi)
{
    auto s = spectrum (x, from);
    double band = 0, all = 0;
    for (size_t k = 1; k < s.size(); ++k)
    {
        const double e = (double) s[k] * s[k], hz = (double) k * binHz();
        all += e;
        if (hz >= lo && hz <= hi) band += e;
    }
    return (float) (10.0 * std::log10 (band / std::max (all, 1e-30)));
}

/// A field position on the rim side for frequency hz (top half = left channel), at radius r.
static juce::Point<float> at (double hz, float r, int half = 0)
{
    const double a = Engine::angleOf (half, Engine::uOfFreq (hz));
    return { (float) (r * std::cos (a)), (float) (r * std::sin (a)) };
}

// ------------------------------------------------------------------------------------------------
static void testNeutral()
{
    Rig rig;
    const int lat = rig.p.getLatencySamples();
    check (lat == 2048, "latency reported = FFT size 2048 at 48 kHz (got " + juce::String (lat) + ")");
    auto l = noise (1.0, 0.3f, 1), r = sine (440.0, 1.0);
    for (size_t i = 0; i < r.size(); ++i) { const double t = (double) i / kSr; r[i] += 0.2f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * (200.0 * t + 300.0 * t * t)); }
    auto [ol, orr] = rig.run (l, r);
    float err = 0;
    for (size_t i = (size_t) lat + 4096; i < l.size(); ++i)
        err = std::max ({ err, std::abs (ol[i] - l[i - (size_t) lat]), std::abs (orr[i] - r[i - (size_t) lat]) });
    check (err < 1.0e-2f, "defaults = copy of the input, delayed by the latency (only the safety DC blocker differs; max error " + juce::String (err, 7) + ")");
}

static void testEngineNeutral()
{
    Engine e;
    e.setParams ({});
    e.prepare (kSr, 2);
    auto l = noise (1.0, 0.3f, 1), r = sine (440.0, 1.0);
    Sig a = l, b = r;
    for (size_t at = 0; at < a.size(); at += kBlock)
    {
        float* p[2] = { a.data() + at, b.data() + at };
        e.process (p, (int) std::min<size_t> (kBlock, a.size() - at));
    }
    const int lat = e.latency();
    float err = 0;
    for (size_t i = (size_t) lat + 4096; i < l.size(); ++i)
        err = std::max ({ err, std::abs (a[i] - l[i - (size_t) lat]), std::abs (b[i] - r[i - (size_t) lat]) });
    check (err < 1.0e-4f, "engine alone, neutral: exact delayed copy (max error " + juce::String (err, 7) + ")");
}

static float holeX (double hz) { return (float) Engine::holeXForU (Engine::uOfFreq (hz)); }
static float whiteX (double hz) { return holeX (hz); } // white holes are placed the same way

static void testHolePull()
{
    // v0.2: a hole on the center line at 100 Hz, mass 60, pulls a 200 Hz tone onto ~100 Hz and keeps its level.
    Rig rig ({ { ids::hole (0, "x"), holeX (100.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 60.0f } });
    auto s = sine (200.0, 3.0);
    auto [ol, orr] = rig.run (s, s);
    const double f = peakHz (ol, ol.size() - 32768), fr = peakHz (orr, orr.size() - 32768);
    check (f > 90.0 && f < 115.0 && fr > 90.0 && fr < 115.0,
           "hole at 100 Hz (mass 60, center line) pulls a 200 Hz tone onto ~100 Hz in both channels (L "
               + juce::String (f, 1) + ", R " + juce::String (fr, 1) + " Hz)");
    const float lvl = db (rms (ol, ol.size() / 2, ol.size())) - db (rms (s, s.size() / 2, s.size()));
    check (lvl > -6.0f, "pulling keeps the level below 70 % mass (" + juce::String (lvl, 1) + " dB)");
    check (finiteAll (ol) && finiteAll (orr), "pull: no NaN");

    // Mass 30: the tone bends only part of the way.
    Rig rigH ({ { ids::hole (0, "x"), holeX (100.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 30.0f } });
    auto [hl, hr] = rigH.run (s, s);
    const double fh = peakHz (hl, hl.size() - 32768);
    check (fh > 105.0 && fh < 196.0, "mass 30 bends 200 Hz part of the way (" + juce::String (fh, 1) + " Hz)");

    // Same, mass 100: swallowed.
    Rig rig2 ({ { ids::hole (0, "x"), holeX (100.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 100.0f } });
    auto [sl, sr] = rig2.run (s, s);
    const float drop = db (rms (sl, sl.size() / 2, sl.size())) - db (rms (s, s.size() / 2, s.size()));
    check (drop < -30.0f, "mass 100 swallows the tone into the void (" + juce::String (drop, 1) + " dB)");

    // Hole above the line (left only): the right channel is untouched.
    Rig rigL ({ { ids::hole (0, "x"), holeX (100.0) }, { ids::hole (0, "y"), 0.6f }, { ids::hole (0, "mass"), 60.0f } });
    auto [ll, lr] = rigL.run (s, s);
    const double fl1 = peakHz (ll, ll.size() - 32768), fr1 = peakHz (lr, lr.size() - 32768);
    check (fl1 < 115.0 && std::abs (fr1 - 200.0) < 3.0, "hole up in the left half: left pulled (" + juce::String (fl1, 1)
                                                            + " Hz), right untouched (" + juce::String (fr1, 1) + " Hz)");

    // Hole far away (8 kHz) does nothing to the 200 Hz tone.
    Rig rig3 ({ { ids::hole (0, "x"), holeX (8000.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 60.0f } });
    auto [fl, fr3] = rig3.run (s, s);
    const double f3 = peakHz (fl, fl.size() - 32768);
    const float d3 = db (rms (fl, fl.size() / 2, fl.size())) - db (rms (s, s.size() / 2, s.size()));
    check (std::abs (f3 - 200.0) < 3.0 && std::abs (d3) < 1.0, "a far-away hole leaves the tone alone ("
                                                                   + juce::String (f3, 1) + " Hz, " + juce::String (d3, 2) + " dB)");

    // Spin: the captured tone wobbles = the peak moves between snapshots.
    Rig rig4 ({ { ids::hole (0, "x"), holeX (100.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 50.0f }, { ids::hole (0, "spin"), 1.0f } });
    auto [wl, wr] = rig4.run (s, s);
    double lo = 1e9, hi = 0;
    for (size_t from = 48000; from + 32768 < wl.size(); from += 6000)
    {
        const double f4 = peakHz (Sig (wl.begin() + (long) from, wl.begin() + (long) from + 9000), 0);
        lo = std::min (lo, f4); hi = std::max (hi, f4);
    }
    check (hi - lo > 10.0, "spin makes the captured tone wobble (" + juce::String (lo, 0) + " .. " + juce::String (hi, 0) + " Hz)");
}

static Sig kick (double sec, float peakLevel)
{
    Sig x ((size_t) (kSr * sec), 0.0f);
    for (size_t start = 0; start < x.size(); start += (size_t) (kSr * 0.5))
    {
        double ph = 0;
        for (size_t i = 0; i < (size_t) (0.4 * kSr) && start + i < x.size(); ++i)
        {
            const double t = (double) i / kSr;
            ph += 2.0 * juce::MathConstants<double>::pi * (45.0 + 110.0 * std::exp (-t / 0.03)) / kSr;
            x[start + i] = (float) (std::sin (ph) * std::exp (-t / 0.2) * (i < 48 ? (double) i / 48.0 : 1.0));
        }
    }
    float m = 0; for (float v : x) m = std::max (m, std::abs (v));
    for (auto& v : x) v *= peakLevel / m;
    return x;
}

static void testTransparency()
{
    // User 2026-12-15: "changes the sound without any settings turned up, very apparent on a kick".
    // 1. A kick peaking at -0.2 dBFS through the defaults comes out unchanged (was squashed by the
    //    -2 dBFS safety limiter).
    Rig rig;
    const int lat = rig.p.getLatencySamples();
    auto k = kick (3.0, 0.977f);
    auto [ol, orr] = rig.run (k, k);
    // Reference = the delayed kick through the safety stage's 4 Hz DC blocker (the one thing that always
    // acts; it only removes the kick's sub-audible DC offset, ~5 % of the peak here).
    const double R = 1.0 - 2.0 * juce::MathConstants<double>::pi * 4.0 / kSr;
    double x1 = 0, y1 = 0;
    float err = 0;
    for (size_t i = (size_t) lat; i < k.size(); ++i)
    {
        const double x = k[i - (size_t) lat], y = x - x1 + R * y1;
        x1 = x; y1 = y;
        if (i > (size_t) lat + 4096) err = std::max (err, std::abs (ol[i] - (float) y));
    }
    check (err < 1.0e-3f, "loud kick (-0.2 dBFS) at defaults passes unchanged, no limiting (max error " + juce::String (err, 5) + ")");
    check (peak (ol) > 0.95f, "kick keeps its peak (" + juce::String (db (peak (ol)), 2) + " dBFS)");

    // 2. After DISSOLVE / WHIRL / a hole were used and set back to 0, the sound is exact again
    //    (leftover per-bin phase offsets used to smear transients forever).
    Engine e;
    e.setParams ({});
    e.prepare (kSr, 2);
    Params used;
    used.dissolve = 1.0f; used.whirl = 0.7f; used.speed = 1.0f;
    used.hx[0] = holeX (100.0); used.mass[0] = 0.6f;
    Sig a = k, b = k;
    for (size_t at = 0; at < a.size(); at += kBlock)
    {
        e.setParams (at < a.size() / 3 ? used : Params {});
        float* p[2] = { a.data() + at, b.data() + at };
        e.process (p, (int) std::min<size_t> (kBlock, a.size() - at));
    }
    float err2 = 0;
    for (size_t i = a.size() * 2 / 3; i < a.size(); ++i)
        err2 = std::max (err2, std::abs (a[i] - k[i - (size_t) e.latency()]));
    check (err2 < 1.0e-3f, "after using dissolve / whirl / a hole and returning to 0: exact again (max error " + juce::String (err2, 5) + ")");

    // 3. Still safe: what Vortex makes LOUDER than the input is limited.
    const auto c = at (40.0, 0.8f, 1); // center near the right channel's bass: left's top end gets +6 dB
    Rig loud ({ { ids::cx, c.x }, { ids::cy, c.y } });
    auto tone = sine (8000.0, 2.0, 0.9f);
    auto [tl, tr] = loud.run (tone, tone);
    check (peak (tl) <= 0.9f * 1.06f * 1.13f && peak (tl) <= 0.99f, "boosted beyond the input: still limited (peak "
                                                                         + juce::String (peak (tl), 3) + ", input 0.9)");
}

static void testCenter()
{
    // Center dragged to the 1 kHz rim point (left half): 1 kHz quieter, 8 kHz on the other side louder.
    const auto c = at (1000.0, 0.8f);
    Rig rig ({ { ids::cx, c.x }, { ids::cy, c.y } });
    auto lo = sine (1000.0, 1.5), hi = sine (40.0, 1.5);
    auto [a, a2] = rig.run (lo, lo);
    const float dLo = db (rms (a, 48000, a.size())) - db (rms (lo, 48000, lo.size()));
    Rig rigB ({ { ids::cx, c.x }, { ids::cy, c.y } });
    auto [b, b2] = rigB.run (hi, hi);
    const float dHi = db (rms (b, 48000, b.size())) - db (rms (hi, 48000, hi.size()));
    check (dLo < -10.0f, "center near 1 kHz: 1 kHz gets quieter (" + juce::String (dLo, 1) + " dB)");
    check (dHi > 0.5f, "center near 1 kHz: 40 Hz (far side) gets louder (" + juce::String (dHi, 1) + " dB)");

    // Crush with the center near 1 kHz: harmonics appear at 2 kHz (3 kHz).
    const auto c2 = at (1000.0, 0.5f);
    Rig rigC ({ { ids::cx, c2.x }, { ids::cy, c2.y }, { ids::crush, 100.0f } });
    auto [cl, cr] = rigC.run (lo, lo);
    const float h2 = bandShare (cl, 30000, 1900, 2100);
    const float h2dry = bandShare (lo, 30000, 1900, 2100);
    check (h2 > -40.0f && h2 > h2dry + 30.0f, "crush near 1 kHz adds a 2nd harmonic (" + juce::String (h2, 1) + " dB of total)");

    // Dissolve: a pure tone near the center turns into a wider band.
    Rig rigD ({ { ids::cx, c2.x }, { ids::cy, c2.y }, { ids::dissolve, 100.0f } });
    auto [dl, dr] = rigD.run (lo, lo);
    const float pure = bandShare (lo, 30000, 996, 1004), diss = bandShare (dl, 30000, 996, 1004);
    check (diss < pure - 3.0f, "dissolve smears the tone (in-band share " + juce::String (pure, 1) + " -> " + juce::String (diss, 1) + " dB)");
}

static void testWhirl()
{
    // Left-only loud tone; whirl 100 % turns it into the right channel at some point.
    Rig rig ({ { ids::whirl, 100.0f }, { ids::speed, 1.0f } });
    auto l = sine (500.0, 4.0, 0.5f);
    Sig r (l.size(), 0.0f);
    auto [ol, orr] = rig.run (l, r);
    const float rOut = rms (orr, 48000, orr.size());
    check (db (rOut) > -30.0f, "whirl 100 % carries a left-only tone into the right channel (R " + juce::String (db (rOut), 1) + " dBFS)");
    check (finiteAll (ol) && finiteAll (orr), "whirl: no NaN");

    // Whirl back to 0: the field springs back = output becomes the input again.
    Rig rig2 ({ { ids::whirl, 60.0f }, { ids::speed, 1.0f } });
    auto [w1, w2] = rig2.run (l, r, [&rig2] (int blk) { if (blk == 150) rig2.apply ({ { ids::whirl, 0.0f } }); });
    const float rTail = rms (w2, w2.size() - 24000, w2.size());
    check (db (rTail) < -50.0f, "whirl back to 0: the swirl springs back (R tail " + juce::String (db (rTail), 1) + " dBFS)");
}

static void testExtremesAndSafety()
{
    std::mt19937 rng (3);
    std::uniform_real_distribution<float> u (0.0f, 1.0f);
    auto l = noise (6.0, 0.9f, 4), r = sine (110.0, 6.0, 0.9f);
    for (size_t i = 0; i < l.size(); ++i) l[i] += 0.5f * (float) std::sin (0.01 * (double) i);
    Rig rig;
    auto all = rig.p.getParameters();
    auto [ol, orr] = rig.run (l, r, [&] (int blk)
    {
        if (blk % 20 == 0) // random jumps of every parameter, every ~0.2 s
            for (auto* prm : all)
                prm->setValueNotifyingHost (u (rng));
    });
    check (finiteAll (ol) && finiteAll (orr), "random parameter jumps on loud input: no NaN / Inf");
    const float pk = std::max (peak (ol), peak (orr));
    check (pk <= 0.99f, "output never above the safety ceiling (peak " + juce::String (pk, 3) + ")");

    // All holes at 100 % in the middle, crush + dissolve + whirl max.
    Rig rig2 ({ { ids::crush, 100.0f }, { ids::dissolve, 100.0f }, { ids::whirl, 100.0f }, { ids::speed, -2.0f },
                { ids::cx, 0.5f }, { ids::cy, 0.6f },
                { ids::hole (0, "mass"), 100.0f }, { ids::hole (1, "mass"), 100.0f }, { ids::hole (2, "mass"), 100.0f },
                { ids::hole (0, "spin"), 10.0f }, { ids::hole (1, "x"), 0.0f }, { ids::hole (1, "y"), 0.0f },
                { ids::white (0, "force"), 100.0f }, { ids::white (1, "force"), 100.0f }, { ids::white (2, "force"), 100.0f },
                { ids::white (0, "x"), 0.0f }, { ids::worm, 100.0f }, { ids::transit, 0.3f }, { ids::orbit, 100.0f }, { ids::nova, 100.0f } });
    auto [xl, xr] = rig2.run (l, r);
    check (finiteAll (xl) && finiteAll (xr), "everything at max: no NaN");
    check (rig2.p.safetyFaults() == 0 && rig.p.safetyFaults() == 0, "safety stage never had to catch a NaN");

    // Silence in -> silence out, whatever the settings.
    Sig z (96000, 0.0f);
    auto [zl, zr] = rig2.run (z, z);
    const Sig zl2 (zl.begin() + 24000, zl.end()), zr2 (zr.begin() + 24000, zr.end());
    check (peak (zl2) < 1e-6f && peak (zr2) < 1e-6f, "silence stays silent at extreme settings");
}

static void testPresets()
{
    Rig rig;
    const auto names = rig.p.factoryPresetNames();
    auto s = sine (150.0, 0.6);
    bool ok = names.size() >= 8;
    for (int i = 0; i < names.size(); ++i)
    {
        rig.p.loadFactoryPreset (i);
        auto [l, r] = rig.run (s, s);
        ok = ok && finiteAll (l) && finiteAll (r) && rig.p.currentPresetName() == names[i];
    }
    check (ok, "all " + juce::String (names.size()) + " built-in presets load and play");

    rig.p.loadFactoryPreset (1);
    const float m = rig.p.value (ids::hole (0, "mass"));
    auto xml = rig.p.apvts.copyState().createXml();
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("vortex-test-preset.xml");
    xml->writeTo (f);
    rig.p.loadFactoryPreset (0);
    const bool reset = rig.p.value (ids::hole (0, "mass")) < 0.01f;
    rig.p.loadUserPreset (f);
    check (reset && std::abs (rig.p.value (ids::hole (0, "mass")) - m) < 0.1f && rig.p.currentPresetName() == "vortex-test-preset",
           "user preset file: save / load round trip");
    f.deleteFile();
}

static void testMonoAndState()
{
    Rig rig ({ { ids::whirl, 80.0f }, { ids::hole (0, "mass"), 50.0f } }, 1);
    auto s = sine (300.0, 1.0);
    auto [ol, orr] = rig.run (s, s);
    check (rig.p.getTotalNumOutputChannels() == 1 && finiteAll (ol) && rms (ol, 24000, ol.size()) > 0.01f, "mono layout works");

    Rig a ({ { ids::cx, 0.3f }, { ids::hole (2, "spin"), 2.5f }, { ids::crush, 42.0f } });
    juce::MemoryBlock mb;
    a.p.getStateInformation (mb);
    Rig b;
    b.p.setStateInformation (mb.getData(), (int) mb.getSize());
    check (std::abs (b.p.value (ids::cx) - 0.3f) < 1e-3f && std::abs (b.p.value (ids::hole (2, "spin")) - 2.5f) < 1e-2f
               && std::abs (b.p.value (ids::crush) - 42.0f) < 0.1f,
           "state save / load restores the field");
}

// ---- demos -------------------------------------------------------------------------------------
static std::pair<Sig, Sig> demoSong (double sec)
{
    // A little loop: kick, hat, a bass line and a chord pad (left/right slightly different).
    const size_t n = (size_t) (kSr * sec);
    Sig l (n, 0.0f), r (n, 0.0f);
    std::mt19937 rng (9);
    std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    const double beat = 0.5;
    const double bassNotes[] = { 55.0, 55.0, 65.41, 49.0 };
    const double chord[4][3] = { { 220, 261.6, 329.6 }, { 220, 261.6, 329.6 }, { 261.6, 329.6, 392 }, { 196, 246.9, 293.7 } };
    for (size_t i = 0; i < n; ++i)
    {
        const double t = (double) i / kSr;
        const int b = (int) (t / beat);
        const double tb = t - b * beat;
        const int bar = (b / 4) % 4;
        float v = 0.0f;
        const double fk = 45.0 + 80.0 * std::exp (-tb / 0.03);
        v += 0.7f * (float) std::sin (2 * juce::MathConstants<double>::pi * fk * tb) * (float) std::exp (-tb / 0.25);
        const double th = std::fmod (t, beat / 2.0);
        const float hat = 0.12f * u (rng) * (float) std::exp (-th / 0.02);
        const float bass = 0.25f * (float) std::tanh (2.0 * std::sin (2 * juce::MathConstants<double>::pi * bassNotes[bar] * t));
        float pad = 0.0f;
        for (double f : chord[bar])
            pad += 0.06f * (float) (std::sin (2 * juce::MathConstants<double>::pi * f * t) + 0.5 * std::sin (2 * juce::MathConstants<double>::pi * f * 2.003 * t));
        l[i] = 0.5f * (v + hat + bass + pad);
        r[i] = 0.5f * (v + 0.8f * hat + bass + pad * 0.9f);
    }
    return { l, r };
}

static void writeWav (const juce::File& f, const Sig& l, const Sig& r)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (new juce::FileOutputStream (f));
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (kSr).withNumChannels (2).withBitsPerSample (24));
    if (w == nullptr) return;
    const float* chans[] = { l.data(), r.data() };
    w->writeFromFloatArrays (chans, 2, (int) l.size());
}

static void renderDemos (const juce::File& dir)
{
    dir.createDirectory();
    auto [l, r] = demoSong (12.0);
    writeWav (dir.getChildFile ("0_dry.wav"), l, r);
    const juce::Point<float> h100 { holeX (100.0), 0.0f }, h2k { holeX (2000.0), -0.3f };
    const auto c1k = at (1000.0, 0.7f);
    struct Demo { const char* name; Settings s; std::function<void (Rig&, int)> automate; };
    std::vector<Demo> demos = {
        { "1_hole_bass", { { ids::hole (0, "x"), h100.x }, { ids::hole (0, "y"), h100.y }, { ids::hole (0, "mass"), 65.0f } }, {} },
        { "2_hole_sweep_to_void", { { ids::hole (0, "x"), h100.x }, { ids::hole (0, "y"), h100.y } },
          [] (Rig& rig, int blk) { rig.apply ({ { ids::hole (0, "mass"), std::min (100.0f, (float) blk / 11.0f) } }); } },
        { "3_spinning_holes", { { ids::hole (0, "x"), h100.x }, { ids::hole (0, "y"), h100.y }, { ids::hole (0, "mass"), 45.0f },
                                { ids::hole (0, "spin"), 0.7f }, { ids::hole (1, "x"), h2k.x }, { ids::hole (1, "y"), h2k.y },
                                { ids::hole (1, "mass"), 55.0f }, { ids::hole (1, "spin"), 3.0f } }, {} },
        { "4_center_crush", { { ids::cx, c1k.x }, { ids::cy, c1k.y }, { ids::crush, 80.0f } }, {} },
        { "5_center_dissolve_moving", { { ids::dissolve, 90.0f } },
          [] (Rig& rig, int blk) { const float a = (float) blk * 0.012f; rig.apply ({ { ids::cx, 0.7f * std::cos (a) }, { ids::cy, 0.7f * std::sin (a) } }); } },
        { "6_whirlpool_wobble", { { ids::whirl, 60.0f }, { ids::speed, 0.5f } }, {} },
        { "7_tornado", { { ids::whirl, 100.0f }, { ids::speed, 0.8f } }, {} },
        // v0.3 FALL: every note / hit starts at its own pitch, then sinks into the hole.
        { "8_fall_gravity_drop", { { ids::hole (0, "x"), holeX (55.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 65.0f },
                                   { ids::fall, 0.35f } }, {} },
        { "9_fall_event_horizon", { { ids::hole (1, "x"), holeX (300.0) }, { ids::hole (1, "y"), 0.0f }, { ids::hole (1, "mass"), 100.0f },
                                    { ids::fall, 1.2f } }, {} },
        { "10_fall_slow_bass_melt", { { ids::hole (0, "x"), h100.x }, { ids::hole (0, "y"), h100.y }, { ids::hole (0, "mass"), 65.0f },
                                      { ids::fall, 1.5f } }, {} },
        // v0.4: white holes, wormholes, orbit, nova.
        { "11_white_hole_tear_chords", { { ids::white (0, "x"), whiteX (300.0) }, { ids::white (0, "y"), 0.0f }, { ids::white (0, "force"), 60.0f } }, {} },
        { "12_white_hole_repel_bass", { { ids::white (0, "x"), whiteX (60.0) }, { ids::white (0, "y"), 0.0f }, { ids::white (0, "force"), 75.0f } }, {} },
        { "13_white_hole_sweep_100Hz_to_5kHz", { { ids::white (1, "y"), 0.0f }, { ids::white (1, "force"), 70.0f } },
          [] (Rig& rig, int blk) { rig.apply ({ { ids::white (1, "x"), whiteX (100.0 * std::pow (50.0, std::min (1.0, blk / 1100.0))) } }); } },
        { "14_wormhole_bass_reborn_as_air", { { ids::hole (0, "x"), holeX (90.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 80.0f },
                                              { ids::white (0, "x"), whiteX (1800.0) }, { ids::white (0, "y"), 0.0f }, { ids::worm, 100.0f } }, {} },
        { "15_wormhole_echo", { { ids::hole (1, "x"), holeX (330.0) }, { ids::hole (1, "y"), 0.0f }, { ids::hole (1, "mass"), 60.0f },
                                { ids::white (1, "x"), whiteX (990.0) }, { ids::white (1, "y"), 0.0f }, { ids::worm, 60.0f }, { ids::transit, 0.375f } }, {} },
        { "16_wormhole_pingpong_L_to_R", { { ids::hole (0, "x"), holeX (200.0) }, { ids::hole (0, "y"), 0.6f }, { ids::hole (0, "mass"), 60.0f },
                                           { ids::white (0, "x"), whiteX (300.0) }, { ids::white (0, "y"), -0.6f }, { ids::worm, 80.0f }, { ids::transit, 0.25f } }, {} },
        { "17_orbiting_holes", { { ids::hole (0, "x"), holeX (110.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 50.0f },
                                 { ids::hole (1, "x"), holeX (700.0) }, { ids::hole (1, "y"), 0.0f }, { ids::hole (1, "mass"), 40.0f },
                                 { ids::hole (2, "x"), holeX (4000.0) }, { ids::hole (2, "y"), 0.0f }, { ids::hole (2, "mass"), 40.0f }, { ids::orbit, 45.0f } }, {} },
        { "18_binary_star", { { ids::hole (1, "x"), holeX (800.0) }, { ids::hole (1, "y"), 0.0f }, { ids::hole (1, "mass"), 55.0f },
                              { ids::white (1, "x"), whiteX (1300.0) }, { ids::white (1, "y"), 0.0f }, { ids::white (1, "force"), 55.0f }, { ids::orbit, 35.0f } }, {} },
        { "19_supernova_drums", { { ids::nova, 70.0f } }, {} },
        { "20_cosmic_everything", { { ids::hole (0, "x"), holeX (100.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 70.0f },
                                    { ids::white (0, "x"), whiteX (1200.0) }, { ids::white (0, "y"), 0.3f }, { ids::white (0, "force"), 40.0f },
                                    { ids::white (1, "x"), whiteX (400.0) }, { ids::white (1, "y"), -0.2f }, { ids::white (1, "force"), 50.0f },
                                    { ids::worm, 70.0f }, { ids::transit, 0.5f }, { ids::orbit, 30.0f }, { ids::nova, 40.0f } }, {} },
    };
    for (auto& d : demos)
    {
        Rig rig (d.s);
        auto [ol, orr] = rig.run (l, r, d.automate ? std::function<void (int)> ([&] (int b) { d.automate (rig, b); }) : std::function<void (int)> {});
        writeWav (dir.getChildFile (juce::String (d.name) + ".wav"), ol, orr);
        std::cout << "wrote " << d.name << "  peak " << std::max (peak (ol), peak (orr)) << std::endl;
    }
}

static void snapshot (const juce::File& png)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::Point<float> h100 { holeX (100.0), 0.0f }, h2k { holeX (2000.0), -0.3f };
    Rig rig ({ { ids::hole (0, "x"), h100.x }, { ids::hole (0, "y"), h100.y }, { ids::hole (0, "mass"), 65.0f },
               { ids::hole (1, "x"), h2k.x }, { ids::hole (1, "y"), h2k.y }, { ids::hole (1, "mass"), 40.0f }, { ids::hole (1, "spin"), 2.0f },
               { ids::cx, 0.15f }, { ids::cy, -0.1f }, { ids::whirl, 30.0f },
               { ids::white (0, "x"), whiteX (300.0) }, { ids::white (0, "y"), 0.0f }, { ids::white (0, "force"), 60.0f },
               { ids::white (1, "x"), whiteX (4000.0) }, { ids::white (1, "y"), 0.35f }, { ids::white (1, "force"), 30.0f },
               { ids::worm, 60.0f }, { ids::transit, 0.3f }, { ids::nova, 50.0f } });
    auto [l, r] = demoSong (2.0);
    rig.run (l, r);
    std::unique_ptr<juce::AudioProcessorEditor> ed (rig.p.createEditor());
    for (int i = 0; i < 10; ++i) { juce::MessageManager::getInstance()->runDispatchLoopUntil (40); }
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    png.deleteFile();
    juce::FileOutputStream os (png);
    juce::PNGImageFormat().writeImageToStream (img, os);
    std::cout << "snapshot " << png.getFullPathName() << std::endl;
}

static void bench()
{
    auto [l, r] = demoSong (10.0);
    for (int mode = 0; mode < 2; ++mode)
    {
        Rig rig (mode == 0 ? Settings {} : Settings { { ids::crush, 70.0f }, { ids::dissolve, 50.0f }, { ids::whirl, 70.0f },
                                                      { ids::hole (0, "mass"), 60.0f }, { ids::hole (1, "mass"), 60.0f },
                                                      { ids::hole (2, "mass"), 60.0f }, { ids::hole (2, "spin"), 3.0f },
                                                      { ids::white (0, "force"), 60.0f }, { ids::white (1, "force"), 60.0f },
                                                      { ids::white (2, "force"), 60.0f }, { ids::worm, 60.0f }, { ids::transit, 0.4f },
                                                      { ids::orbit, 50.0f }, { ids::nova, 60.0f } });
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        rig.run (l, r);
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        std::cout << (mode == 0 ? "defaults" : "everything on") << ": " << juce::String (ms / 100.0, 2) << " % of one core" << std::endl;
    }
}


// ---- v0.3 helpers ----------------------------------------------------------------------------
static float rippleDb (const Sig& x, size_t from) // max-min of 20 ms RMS in dB
{
    float lo = 1e9f, hi = -1e9f;
    for (size_t a = from; a + 960 < x.size(); a += 960)
    {
        const float r = db (rms (x, a, a + 960));
        lo = std::min (lo, r); hi = std::max (hi, r);
    }
    return hi - lo;
}
static Sig saw (double hz, double sec, float amp)
{
    Sig x ((size_t) (kSr * sec));
    for (size_t i = 0; i < x.size(); ++i)
    {
        double v = 0; const double t = (double) i / kSr;
        for (int h = 1; h * hz < 4000; ++h) v += std::sin (2.0 * juce::MathConstants<double>::pi * hz * h * t) / h;
        x[i] = amp * (float) v;
    }
    return x;
}
// v0.3: a pulled tone must stay ONE clean tone. Before phase locking + true-frequency mapping, the ~3 bins
// of a sine were pulled by different amounts -> 3 tones beating: 15-30 dB deep tremolo and ~3 dB lost.
static void testPullQuality()
{
    auto s = sine (200.0, 3.0);
    for (float m : { 15.0f, 30.0f, 60.0f })
    {
        Rig r ({ { ids::hole (0, "x"), holeX (100.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), m } });
        auto [l, rr] = r.run (s, s);
        const float rip = rippleDb (l, l.size() / 2);
        const float lvl = db (rms (l, l.size() / 2, l.size())) - db (rms (s, s.size() / 2, s.size()));
        check (rip < 2.0f && std::abs (lvl) < 1.5f, "mass " + juce::String (m, 0) + ": pulled sine stays one steady tone ("
                                                        + juce::String (peakHz (l, l.size() - 32768), 1) + " Hz, level wobble "
                                                        + juce::String (rip, 2) + " dB, level " + juce::String (lvl, 2) + " dB)");
    }
    // Spin: the wobbling tone keeps a fairly even level (was ~21 dB).
    Rig r ({ { ids::hole (0, "x"), holeX (100.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 50.0f }, { ids::hole (0, "spin"), 1.0f } });
    auto [l, rr] = r.run (s, s);
    check (rippleDb (l, l.size() / 2) < 8.0f, "spin: wobbling tone keeps an even level (wobble " + juce::String (rippleDb (l, l.size() / 2), 1) + " dB)");
    // A sawtooth bass collapsing into the hole keeps its level.
    auto sw = saw (55.0, 3.0, 0.2f);
    Rig r2 ({ { ids::hole (0, "x"), holeX (100.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 60.0f } });
    auto [sl, sr2] = r2.run (sw, sw);
    const float lv = db (rms (sl, sl.size() / 2, sl.size())) - db (rms (sw, sw.size() / 2, sw.size()));
    check (std::abs (lv) < 2.0f, "55 Hz saw collapsing into a 100 Hz hole keeps its level (" + juce::String (lv, 2) + " dB)");
}

/// Peak frequency of a short stretch (4096 samples, zero-padded to the 2^15 analysis).
static double peakHzAt (const Sig& x, size_t from) { return peakHz (Sig (x.begin() + (long) from, x.begin() + (long) std::min (x.size(), from + 4096)), 0); }

// v0.3 FALL: a new note starts at its own pitch and then sinks into the hole.
static void testFall()
{
    // 300 Hz bursts (0.9 s on, 0.6 s off), hole at 200 Hz mass 60 (300 Hz is well inside), FALL 0.6 s.
    Sig x ((size_t) (kSr * 4.5), 0.0f);
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = std::fmod ((double) i / kSr, 1.5);
        if (t < 0.9) x[i] = 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 300.0 * (double) i / kSr) * (float) std::min (1.0, t / 0.005);
    }
    Rig r ({ { ids::hole (0, "x"), holeX (200.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 60.0f }, { ids::fall, 0.6f } });
    const size_t lat = (size_t) r.p.getLatencySamples();
    auto [l, rr] = r.run (x, x);
    for (int burst : { 1, 2 }) // not the first: the plugin starts "fallen" (no jump when FALL is turned up)
    {
        const size_t on = (size_t) (burst * 1.5 * kSr) + lat;
        const double early = peakHzAt (l, on + (size_t) (0.03 * kSr)), late = peakHzAt (l, on + (size_t) (0.75 * kSr));
        check (early > 260.0 && late < 215.0, "FALL 0.6 s: burst " + juce::String (burst) + " starts near its own 300 Hz ("
                                                  + juce::String (early, 0) + " Hz) and lands in the 200 Hz hole (" + juce::String (late, 0) + " Hz)");
    }
    check (finiteAll (l) && finiteAll (rr), "FALL: no NaN");

    // FALL 0 = no fall (v0.2): every burst sits in the hole from the start.
    Rig r0 ({ { ids::hole (0, "x"), holeX (200.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 60.0f } });
    auto [l0, rr0] = r0.run (x, x);
    const double f0 = peakHzAt (l0, (size_t) (1.5 * kSr) + lat + (size_t) (0.03 * kSr));
    check (f0 < 215.0, "FALL 0: a new burst is in the hole at once (" + juce::String (f0, 0) + " Hz)");

    // Mass 100 + FALL: the note is heard first, then vanishes as it falls in.
    Rig rv ({ { ids::hole (0, "x"), holeX (200.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 100.0f }, { ids::fall, 0.6f } });
    auto [lv, rv2] = rv.run (x, x);
    const size_t on = (size_t) (1.5 * kSr) + lat;
    const float startLvl = db (rms (lv, on + 960, on + 4800)), endLvl = db (rms (lv, on + (size_t) (0.75 * kSr), on + (size_t) (0.85 * kSr)));
    check (startLvl > -16.0f && endLvl < startLvl - 20.0f, "mass 100 + FALL: the note sounds first (" + juce::String (startLvl, 1)
                                                               + " dBFS), then vanishes into the hole (" + juce::String (endLvl, 1) + " dBFS)");

    // Turning FALL from 0.6 s to 0 while a note holds: no blow-up, the tone glides into the hole.
    Rig rs ({ { ids::hole (0, "x"), holeX (200.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 60.0f }, { ids::fall, 2.0f } });
    auto tone = sine (300.0, 3.0);
    auto [ls, rs2] = rs.run (tone, tone, [&rs] (int blk) { if (blk == 100) rs.apply ({ { ids::fall, 0.0f } }); });
    check (finiteAll (ls) && peakHz (ls, ls.size() - 32768) < 215.0, "FALL turned to 0 mid-note: lands in the hole, no NaN ("
                                                                       + juce::String (peakHz (ls, ls.size() - 32768), 0) + " Hz)");
}


// ---- v0.4: white holes, wormhole, orbit, nova -------------------------------------------------

static void testWhiteHoles()
{
    // A 500 Hz tone just above a white hole at 400 Hz (force 60) is pushed UP, stays one steady tone, keeps its level.
    auto s = sine (500.0, 3.0);
    Rig r ({ { ids::white (0, "x"), whiteX (400.0) }, { ids::white (0, "y"), 0.0f }, { ids::white (0, "force"), 60.0f } });
    auto [l, rr] = r.run (s, s);
    const double f = peakHz (l, l.size() - 32768), fr = peakHz (rr, rr.size() - 32768);
    const float lvl = db (rms (l, l.size() / 2, l.size())) - db (rms (s, s.size() / 2, s.size()));
    const float rip = rippleDb (l, l.size() / 2);
    check (f > 560.0 && fr > 560.0, "white hole at 400 Hz pushes a 500 Hz tone up (L " + juce::String (f, 0) + ", R " + juce::String (fr, 0) + " Hz)");
    check (std::abs (lvl) < 1.5f && rip < 2.0f, "pushed tone keeps its level and stays steady (" + juce::String (lvl, 2) + " dB, wobble "
                                                    + juce::String (rip, 2) + " dB)");

    // A tone below it is pushed DOWN.
    auto s3 = sine (320.0, 3.0);
    Rig rd ({ { ids::white (0, "x"), whiteX (400.0) }, { ids::white (0, "y"), 0.0f }, { ids::white (0, "force"), 60.0f } });
    auto [dl, dr] = rd.run (s3, s3);
    const double fd = peakHz (dl, dl.size() - 32768);
    check (fd < 290.0, "a 320 Hz tone below the 400 Hz white hole is pushed down (" + juce::String (fd, 0) + " Hz)");

    // A tone right ON the white hole is torn in two: one part above, one below, almost nothing left at 500 Hz.
    Rig r2 ({ { ids::white (0, "x"), whiteX (500.0) }, { ids::white (0, "y"), 0.0f }, { ids::white (0, "force"), 60.0f } });
    auto [l2, rr2] = r2.run (s, s);
    const size_t from = l2.size() - 32768;
    const float below = bandShare (l2, from, 200, 470), above = bandShare (l2, from, 530, 1200), mid = bandShare (l2, from, 490, 510);
    const float lvl2 = db (rms (l2, l2.size() / 2, l2.size())) - db (rms (s, s.size() / 2, s.size()));
    check (below > -6.0f && above > -6.0f && mid < -20.0f, "tone on a white hole splits in two (below " + juce::String (below, 1) + " dB, above "
                                                               + juce::String (above, 1) + " dB, left at 500 Hz " + juce::String (mid, 1) + " dB)");
    check (std::abs (lvl2) < 2.0f, "split keeps the level (" + juce::String (lvl2, 2) + " dB)");

    // Far away: nothing happens. Left-only white hole: the right channel is untouched.
    Rig r3 ({ { ids::white (0, "x"), whiteX (8000.0) }, { ids::white (0, "y"), 0.0f }, { ids::white (0, "force"), 60.0f } });
    auto [l3, rr3] = r3.run (s, s);
    check (std::abs (peakHz (l3, l3.size() - 32768) - 500.0) < 3.0, "a far white hole leaves the tone alone");
    Rig r4 ({ { ids::white (0, "x"), whiteX (400.0) }, { ids::white (0, "y"), 0.6f }, { ids::white (0, "force"), 60.0f } });
    auto [l4, rr4] = r4.run (s, s);
    check (peakHz (l4, l4.size() - 32768) > 560.0 && std::abs (peakHz (rr4, rr4.size() - 32768) - 500.0) < 3.0,
           "white hole in the left half: left pushed, right untouched");

    // Force 100 on a saw: no NaN, level sane, the region around the hole is emptied.
    auto sw = saw (110.0, 3.0, 0.2f);
    Rig r5 ({ { ids::white (1, "x"), whiteX (660.0) }, { ids::white (1, "y"), 0.0f }, { ids::white (1, "force"), 100.0f } });
    auto [l5, rr5] = r5.run (sw, sw);
    const float g5 = bandShare (l5, l5.size() - 32768, 600, 720), g5dry = bandShare (sw, sw.size() - 32768, 600, 720);
    const float lv5 = db (rms (l5, l5.size() / 2, l5.size())) - db (rms (sw, sw.size() / 2, sw.size()));
    check (finiteAll (l5) && g5 < g5dry - 15.0f && std::abs (lv5) < 3.0f, "force 100 on a saw: a gap opens at 660 Hz (" + juce::String (g5dry, 1)
                                                                             + " -> " + juce::String (g5, 1) + " dB), level " + juce::String (lv5, 2) + " dB");
}

static void testWormhole()
{
    // Black hole 1 at 200 Hz (mass 50), white hole 1 at 800 Hz, WORMHOLE 100: the 200 Hz tone comes out at ~800 Hz.
    auto s = sine (200.0, 3.0);
    Settings base { { ids::hole (0, "x"), holeX (200.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 50.0f },
                    { ids::white (0, "x"), whiteX (800.0) }, { ids::white (0, "y"), 0.0f }, { ids::worm, 100.0f } };
    Rig r (base);
    auto [l, rr] = r.run (s, s);
    const size_t from = l.size() - 32768;
    const float exit = bandShare (l, from, 740, 860), left = bandShare (l, from, 180, 220);
    const float lvl = db (rms (l, l.size() / 2, l.size())) - db (rms (s, s.size() / 2, s.size()));
    check (exit > -3.0f && left < -10.0f, "wormhole: a 200 Hz tone caught by black hole 1 comes out of white hole 1 at 800 Hz (exit "
                                              + juce::String (exit, 1) + " dB, left at 200 Hz " + juce::String (left, 1) + " dB)");
    check (std::abs (lvl) < 2.0f && rippleDb (l, l.size() / 2) < 3.0f, "wormhole keeps the level and the tone steady (" + juce::String (lvl, 2) + " dB)");

    // Mass 100 = void, but with WORMHOLE 100 everything comes out the other side instead.
    Settings vs = base; vs[ids::hole (0, "mass")] = 100.0f;
    Rig rv (vs);
    auto [lv, rv2] = rv.run (s, s);
    const float lvlV = db (rms (lv, lv.size() / 2, lv.size())) - db (rms (s, s.size() / 2, s.size()));
    check (lvlV > -3.0f && bandShare (lv, lv.size() - 32768, 740, 860) > -3.0f, "mass 100 + wormhole: the void re-emits at 800 Hz ("
                                                                                     + juce::String (lvlV, 1) + " dB)");

    // White hole in the right half: a left-channel catch comes out on the right.
    Settings sr = base; sr[ids::white (0, "y")] = -0.7f;
    Rig rs (sr);
    Sig z (s.size(), 0.0f);
    auto [ls, rs2] = rs.run (s, z);
    const float rOut = db (rms (rs2, rs2.size() / 2, rs2.size()));
    check (rOut > -20.0f && std::abs (peakHz (rs2, rs2.size() - 32768) - 800.0) < 40.0, "exit on the right half: left catch comes out on the right ("
                                                                                            + juce::String (rOut, 1) + " dBFS)");

    // TRANSIT 0.5 s: a 0.3 s burst at 200 Hz -> the 800 Hz copy appears ~0.5 s later (an echo).
    Settings ts = base; ts[ids::transit] = 0.5f;
    Rig rt (ts);
    const size_t lat = (size_t) rt.p.getLatencySamples();
    Sig x ((size_t) (kSr * 3.0), 0.0f);
    for (size_t i = (size_t) (1.0 * kSr); i < (size_t) (1.3 * kSr); ++i)
        x[i] = 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 200.0 * (double) i / kSr);
    auto [lt, rt2] = rt.run (x, x);
    auto band800 = [&] (double t0) { return bandShare (Sig (lt.begin() + (long) (t0 * kSr) + (long) lat, lt.begin() + (long) (t0 * kSr) + (long) lat + 9600), 0, 740, 860); };
    auto lvlAt = [&] (double t0) { return db (rms (lt, (size_t) (t0 * kSr) + lat, (size_t) (t0 * kSr) + lat + 9600)); };
    // (During the burst its 200 Hz core is in the tunnel: the output is quiet there, and has no 800 Hz yet.)
    check (band800 (1.1) < -10.0f && lvlAt (1.65) > -25.0f && lvlAt (1.65) > lvlAt (1.1) + 10.0f && band800 (1.65) > -3.0f,
           "transit 0.5 s: no 800 Hz during the burst (" + juce::String (band800 (1.1), 1) + " dB), its 800 Hz echo arrives 0.5 s later ("
               + juce::String (band800 (1.65), 1) + " dB, " + juce::String (lvlAt (1.65), 1) + " dBFS)");
    check (finiteAll (lt) && lvlAt (2.6) < -80.0f, "transit: the echo is gone afterwards (" + juce::String (lvlAt (2.6), 1) + " dBFS)");
}

static void testOrbit()
{
    // ORBIT moves the holes on their own: a tone caught by a 100 Hz hole drifts in pitch over time.
    auto s = sine (200.0, 8.0);
    Rig r ({ { ids::hole (0, "x"), holeX (150.0) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 60.0f }, { ids::orbit, 70.0f } });
    float xmin = 9, xmax = -9;
    auto [l, rr] = r.run (s, s, [&r, &xmin, &xmax] (int)
    {
        const float x = r.p.getEngine().displayHoleX[0].load();
        xmin = std::min (xmin, x); xmax = std::max (xmax, x);
    });
    double lo = 1e9, hi = 0;
    for (size_t from = 48000; from + 9000 < l.size(); from += 12000)
    {
        const double f = peakHzAt (l, from);
        lo = std::min (lo, f); hi = std::max (hi, f);
    }
    check (xmax - xmin > 0.3f && hi - lo > 30.0, "orbit: hole 1 moves on its own (x " + juce::String (xmin, 2) + " .. " + juce::String (xmax, 2)
                                                     + "), the caught tone drifts " + juce::String (lo, 0) + " .. " + juce::String (hi, 0) + " Hz");
    check (finiteAll (l) && finiteAll (rr), "orbit: no NaN");
    // ORBIT back to 0: the hole returns to where it was put.
    r.apply ({ { ids::orbit, 0.0f } });
    r.run (Sig (48000, 0.0f), Sig (48000, 0.0f));
    check (std::abs (r.p.getEngine().displayHoleX[0].load() - holeX (150.0)) < 1.0e-3f, "orbit 0: the hole is back on its spot");
}

static void testNova()
{
    // 300 Hz bursts every 0.6 s: with NOVA each burst starts flung away from 300 Hz and settles back on it.
    Sig x ((size_t) (kSr * 4.0), 0.0f);
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = std::fmod ((double) i / kSr, 0.6);
        if (t < 0.5 && i > (size_t) (0.3 * kSr))
            x[i] = 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 300.0 * (double) i / kSr) * (float) std::min (1.0, t / 0.002);
    }
    Rig r ({ { ids::nova, 30.0f } }); // blast length 0.52 s: over before the next hit
    const size_t lat = (size_t) r.p.getLatencySamples();
    auto [l, rr] = r.run (x, x);
    int flung = 0, settled = 0;
    juce::String detail;
    for (int burst = 1; burst <= 5; ++burst)
    {
        const size_t on = (size_t) (burst * 0.6 * kSr) + lat;
        const double early = peakHzAt (l, on + (size_t) (0.02 * kSr)), late = peakHzAt (l, on + (size_t) (0.4 * kSr));
        flung += std::abs (early - 300.0) > 12.0 ? 1 : 0;
        settled += std::abs (late - 300.0) < 4.0 ? 1 : 0;
        detail << juce::String (early, 0) << "->" << juce::String (late, 0) << " ";
    }
    check (flung >= 4 && settled == 5, "nova: hits are flung away from 300 Hz and fall back (" + detail + "Hz)");
    check (finiteAll (l) && peak (l) < 0.99f, "nova: no NaN, below the ceiling");
    // A steady tone (no hits) is left alone.
    auto s = sine (440.0, 3.5);
    Rig r2 ({ { ids::nova, 100.0f } });
    auto [l2, rr2] = r2.run (s, s);
    float err = 0;
    // (its start is a hit: at NOVA 100 that blast is over after 1.5 s)
    for (size_t i = (size_t) (2.0 * kSr); i < s.size(); ++i) err = std::max (err, std::abs (l2[i] - s[i - lat]));
    check (err < 1.0e-2f, "nova: a steady tone without new hits passes unchanged (max error " + juce::String (err, 4) + ")");
}

static void testNovaOnLoop()
{
    // The demo loop has a hit every 0.25 s (kick / hat) over a bass line + pad: NOVA must fire on every hit and
    // nowhere else (a bass note's 10 ms energy swings with its phase and used to fire false hits in between).
    auto [l, r] = demoSong (6.0);
    Rig rig ({ { ids::nova, 70.0f } });
    float last = 0.0f;
    std::vector<double> at;
    rig.run (l, r, [&] (int blk)
    {
        const float b = rig.p.getEngine().displayBlast.load();
        if (b > last + 0.05f) at.push_back (blk * kBlock / kSr);
        last = b;
    });
    bool regular = at.size() >= 22 && at.size() <= 25;
    for (size_t i = 1; i < at.size(); ++i)
        regular = regular && std::abs (at[i] - at[i - 1] - 0.25) < 0.03;
    check (regular, "nova on a drum loop: fires on every hit (" + juce::String ((int) at.size()) + " blasts in 6 s, hits every 0.25 s), nothing in between");
}

static void testV04Transparency()
{
    // After using every v0.4 control and returning to 0: exact again (engine alone).
    auto k = kick (4.0, 0.9f);
    Engine e;
    e.setParams ({});
    e.prepare (kSr, 2);
    Params used;
    used.hx[0] = holeX (100.0); used.mass[0] = 0.8f;
    used.wx[0] = whiteX (300.0); used.force[0] = 0.8f; used.wx[1] = whiteX (2000.0); used.force[1] = 0.5f;
    used.worm = 1.0f; used.transit = 0.2f; used.orbit = 0.7f; used.nova = 1.0f;
    Sig a = k, b = k;
    for (size_t at = 0; at < a.size(); at += kBlock)
    {
        e.setParams (at < a.size() / 4 ? used : Params {});
        float* p[2] = { a.data() + at, b.data() + at };
        e.process (p, (int) std::min<size_t> (kBlock, a.size() - at));
    }
    float err = 0;
    for (size_t i = a.size() * 2 / 3; i < a.size(); ++i)
        err = std::max (err, std::abs (a[i] - k[i - (size_t) e.latency()]));
    check (err < 1.0e-3f, "after white holes / wormhole / orbit / nova went back to 0: exact again (max error " + juce::String (err, 5) + ")");
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add (argv[i]);
    if (args.contains ("--snapshot")) { snapshot (juce::File::getCurrentWorkingDirectory().getChildFile (args[args.indexOf ("--snapshot") + 1])); return 0; }
    if (args.contains ("--bench")) { bench(); return 0; }
    testEngineNeutral();
    testNeutral();
    testHolePull();
    testPullQuality();
    testFall();
    testWhiteHoles();
    testWormhole();
    testOrbit();
    testNova();
    testNovaOnLoop();
    testV04Transparency();
    testTransparency();
    testCenter();
    testWhirl();
    testExtremesAndSafety();
    testPresets();
    testMonoAndState();
    if (args.contains ("--wav"))
        renderDemos (juce::File::getCurrentWorkingDirectory().getChildFile (args[args.indexOf ("--wav") + 1]));
    std::cout << (checks - failures) << " / " << checks << " checks passed" << std::endl;
    return failures;
}
