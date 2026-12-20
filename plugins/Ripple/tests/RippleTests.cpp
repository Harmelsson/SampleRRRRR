// Ripple — headless checks. Drives the real RippleProcessor with MIDI notes / mouse events and measures what
// comes out: silent until touched, a pebble sounds at its pitch first and then spreads, THICKNESS / WALLS / STIR
// / TONE do what they say, live changes never click, nothing ever blows up.
//   RippleTests                     run all checks (exit code = number of failures)
//   RippleTests --wav dir           also write demo renders as WAVs
//   RippleTests --snapshot x.png    also render the editor to a PNG (xvfb-run on Linux)
//   RippleTests --bench             print CPU use
//   RippleTests --trace [id value ...]   field energy + output level after one pebble (debugging)
//   RippleTests --trace --field keep sponge   bare water sim, PNG frames into the temp folder
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <iostream>
#include <map>
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace ripple;
using Sig = std::vector<float>;
static double kSr = 48000.0;
static constexpr int kBlock = 512;

static int failures = 0, checks = 0;
static void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok) { ++failures; std::cout << "FAIL: " << what << std::endl; }
    else std::cout << "ok:   " << what << std::endl;
}

using Settings = std::map<juce::String, float>;
struct Ev { double t; int type; int note; float vel; float x = 0, y = 0; }; // type 0 on, 1 off, 2 bend(vel=semis), 3 pedal(vel>0.5)

struct Rig
{
    RippleProcessor p;
    explicit Rig (const Settings& s = {}, int channels = 2, double sr = kSr)
    {
        juce::AudioProcessor::BusesLayout l;
        l.outputBuses.add (channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
        p.setBusesLayout (l);
        apply (s);
        p.prepareToPlay (sr, kBlock);
        rate = sr;
    }
    double rate;
    void apply (const Settings& s)
    {
        for (auto& [id, v] : s)
        {
            auto* prm = p.apvts.getParameter (id);
            if (prm == nullptr) { std::cout << "missing param " << id << std::endl; ++failures; continue; }
            prm->setValueNotifyingHost (prm->convertTo0to1 (v));
        }
    }
    std::pair<Sig, Sig> run (double sec, std::vector<Ev> evs = {}, std::function<void (int, double)> perBlock = {})
    {
        const int chans = p.getTotalNumOutputChannels();
        const size_t total = (size_t) (sec * rate);
        Sig ol (total), orr (total);
        juce::AudioBuffer<float> buf (chans, kBlock);
        std::sort (evs.begin(), evs.end(), [] (const Ev& a, const Ev& b) { return a.t < b.t; });
        size_t ei = 0;
        for (size_t at = 0, blk = 0; at < total; at += kBlock, ++blk)
        {
            if (perBlock) perBlock ((int) blk, (double) at / rate);
            const int n = (int) std::min<size_t> (kBlock, total - at);
            buf.setSize (chans, n, false, false, true);
            buf.clear();
            juce::MidiBuffer midi;
            while (ei < evs.size() && (size_t) (evs[ei].t * rate) < at + (size_t) n)
            {
                const auto& e = evs[ei];
                const int pos = (int) std::max<long long> (0, (long long) (e.t * rate) - (long long) at);
                if (e.type == 0) midi.addEvent (juce::MidiMessage::noteOn (1, e.note, e.vel), pos);
                else if (e.type == 1) midi.addEvent (juce::MidiMessage::noteOff (1, e.note), pos);
                else if (e.type == 2) midi.addEvent (juce::MidiMessage::pitchWheel (1, juce::jlimit (0, 16383, 8192 + (int) (e.vel / 2.0f * 8192))), pos);
                else if (e.type == 3) midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, e.vel > 0.5f ? 127 : 0), pos);
                else if (e.type == 4) p.pushUiEvent ({ RippleProcessor::UiEventType::FingerDown, e.x, e.y, e.vel, 0 });
                else if (e.type == 5) p.pushUiEvent ({ RippleProcessor::UiEventType::FingerMove, e.x, e.y, 0, 0 });
                else if (e.type == 6) p.pushUiEvent ({ RippleProcessor::UiEventType::FingerUp, 0, 0, e.x, e.y });
                ++ei;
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

static double rms (const Sig& x, size_t a, size_t b)
{
    b = std::min (b, x.size());
    if (b <= a) return 0;
    double s = 0;
    for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i];
    return std::sqrt (s / (double) (b - a));
}
static float peakOf (const Sig& x) { float m = 0; for (auto v : x) m = std::max (m, std::abs (v)); return m; }
static bool finite (const Sig& x) { for (auto v : x) if (! std::isfinite (v)) return false; return true; }
static double db (double v) { return 20.0 * std::log10 (std::max (1e-12, v)); }
static size_t smp (double sec) { return (size_t) (sec * kSr); }

/// Power spectrum of x[a .. a+N) (Blackman), N = 2^order.
static std::vector<double> spectrum (const Sig& x, size_t a, int order = 14)
{
    const int N = 1 << order;
    juce::dsp::FFT f (order);
    std::vector<float> d ((size_t) (2 * N), 0.0f);
    for (int i = 0; i < N && a + (size_t) i < x.size(); ++i)
    {
        const double w = 0.42 - 0.5 * std::cos (2 * juce::MathConstants<double>::pi * i / (N - 1)) + 0.08 * std::cos (4 * juce::MathConstants<double>::pi * i / (N - 1));
        d[(size_t) i] = x[a + (size_t) i] * (float) w;
    }
    f.performFrequencyOnlyForwardTransform (d.data());
    std::vector<double> p ((size_t) N / 2);
    for (int k = 0; k < N / 2; ++k) p[(size_t) k] = (double) d[(size_t) k] * d[(size_t) k];
    return p;
}
static double bandPower (const std::vector<double>& p, double lo, double hi, int order = 14)
{
    const double binHz = kSr / (1 << order);
    double s = 0;
    for (size_t k = (size_t) std::max (1.0, lo / binHz); k < p.size() && (double) k * binHz < hi; ++k) s += p[k];
    return s;
}
/// Spectral flatness (geometric / arithmetic mean) over 100 Hz .. 8 kHz: 1 = white noise, ~0 = pure tones.
static double flatness (const std::vector<double>& p, int order = 14)
{
    const double binHz = kSr / (1 << order);
    double lg = 0, ar = 0; int n = 0;
    for (size_t k = (size_t) (100 / binHz); k < p.size() && (double) k * binHz < 8000; ++k) { lg += std::log (p[k] + 1e-30); ar += p[k]; ++n; }
    return std::exp (lg / n) / (ar / n + 1e-30);
}
/// Largest jump between neighbouring samples relative to the local RMS (click detector).
static double maxStepRatio (const Sig& x, size_t a, size_t b)
{
    double mx = 0;
    for (size_t i = std::max<size_t> (a, 1); i < b && i < x.size(); ++i) mx = std::max (mx, (double) std::abs (x[i] - x[i - 1]));
    return mx / std::max (1e-9, rms (x, a, b));
}

// ---------------------------------------------------------------------------------------------- tests
static void testGeometry()
{
    // Every C on one ray (straight up), radius growing by one ring per octave.
    bool sameRay = true, growing = true;
    float lastR = 0;
    for (int o = 1; o <= 9; ++o)
    {
        const auto p = Engine::posOfNote (12.0 * (o + 1));
        if (std::abs (p.x) > 1e-4f || p.y <= 0) sameRay = false;
        if (p.y <= lastR) growing = false;
        lastR = p.y;
    }
    check (sameRay, "all Cs sit on the ray straight up");
    check (growing, "higher octaves sit further out");
    // A (9 semitones above C) at 270 degrees clockwise = 9 o'clock (x < 0).
    const auto a4 = Engine::posOfNote (69);
    check (a4.x < -0.3f && std::abs (a4.y) < 0.02f, "A4 sits at 9 o'clock (pitch rises clockwise)");
    // nearestHz inverts pos.
    double worst = 0;
    for (double hz = 40; hz < 15000; hz *= 1.037)
    {
        const auto p = Geo::pos (hz);
        worst = std::max (worst, std::abs (1200.0 * std::log2 (Geo::nearestHz (p.x, p.y) / hz)));
    }
    check (worst < 1.0, "spiral position -> pitch round trip (worst " + juce::String (worst, 3) + " cents)");
    // Every note C1..C10 lies inside every bowl shape after keepInside.
    bool inside = true;
    for (int s = 0; s < Geo::kShapes; ++s)
        for (int n = 24; n <= 132; ++n)
        {
            const auto p = Geo::keepInside (s, Engine::posOfNote (n));
            if (Geo::inside (s, p.x, p.y) <= 0) inside = false;
        }
    check (inside, "every note lands inside every bowl shape");
}

static void testSilence()
{
    Rig rig;
    auto [l, r] = rig.run (2.0);
    check (peakOf (l) <= 0.0f && peakOf (r) <= 0.0f, "silent until something touches the water");
}

static void testPebble()
{
    Rig rig ({ { ids::tone, 0.0f }, { ids::stir, 0.0f }, { ids::space, 0.0f } });
    auto [l, r] = rig.run (4.0, { { 0.1, 0, 60, 1.0f }, { 0.3, 1, 60, 0.0f } });
    check (finite (l) && finite (r), "pebble: output finite");
    const double pk = db (std::max (peakOf (l), peakOf (r)));
    check (pk > -24.0 && pk < -4.0, "one pebble at full velocity peaks at a sane level (" + juce::String (pk, 1) + " dBFS)");
    // At first the ring is small: the sound sits around C4 and its octave neighbours, not everywhere.
    auto early = spectrum (l, smp (0.11), 12); // ~85 ms after the hit
    const double nearC4 = bandPower (early, 200, 340, 12), all = bandPower (early, 30, 18000, 12);
    // White noise would put ~(340-200)/18000 = 0.8 % there; pink ~ 7 %.
    check (nearC4 / all > 0.25, "pebble at C4 is heard around C4 first (" + juce::String (100 * nearC4 / all, 1) + " % of the energy within 200-340 Hz)");
    // Later the rings have spread: the energy is spread wider.
    auto later = spectrum (l, smp (0.8), 12);
    const double nearC4l = bandPower (later, 200, 340, 12), alll = bandPower (later, 30, 18000, 12);
    check (nearC4l / alll < nearC4 / all, "the rings spread through the spectrum (" + juce::String (100 * nearC4l / alll, 1) + " % near C4 after 0.7 s)");
    // Left and right are different noise (wide), similar level.
    double c = 0, el = 0, er = 0;
    for (size_t i = smp (0.1); i < smp (1.5); ++i) { c += (double) l[i] * r[i]; el += (double) l[i] * l[i]; er += (double) r[i] * r[i]; }
    check (std::abs (c / std::sqrt (el * er)) < 0.3, "left / right decorrelated (corr " + juce::String (c / std::sqrt (el * er), 2) + ")");
    check (std::abs (db (std::sqrt (el / er))) < 2.0, "left / right equally loud");
    // Soft attack: the first ms do not click.
    check (maxStepRatio (l, smp (0.09), smp (0.3)) < 12.0, "pebble attack has no click");
}

static void testOctaveNeighbours()
{
    // A pebble at C4: C3 and C5 (one ring in / out, 0.096 away) light up before semitone neighbours along the arm
    // at the same distance in pitch would; F#4 (opposite side of the bowl, same octave ring) stays dark for longer.
    Rig rig ({ { ids::tone, 100.0f }, { ids::stir, 0.0f }, { ids::space, 0.0f }, { ids::speed, 25.0f }, { ids::size, 15.0f } });
    auto [l, r] = rig.run (1.2, { { 0.05, 0, 60, 1.0f } });
    auto s = spectrum (l, smp (0.25), 14);
    const double c3 = bandPower (s, 128, 134), c5 = bandPower (s, 515, 532), fs4 = bandPower (s, 365, 375), c4 = bandPower (s, 257, 266);
    check (c4 > 0 && c3 > fs4 * 3 && c5 > fs4 * 3, "glass: C3 / C5 (neighbour rings) ring before F#4 (far side) - C3 "
                                                   + juce::String (db (c3 / c4), 1) + " dB, C5 " + juce::String (db (c5 / c4), 1) + " dB, F#4 "
                                                   + juce::String (db (fs4 / c4), 1) + " dB re C4");
}

static double lateEnergy (const Settings& s, double from, double to, std::vector<Ev> evs = { { 0.1, 0, 60, 1.0f }, { 0.25, 1, 60, 0 } })
{
    Rig rig (s);
    auto [l, r] = rig.run (to + 0.1, evs);
    return rms (l, smp (from), smp (to)) + rms (r, smp (from), smp (to));
}

static void testControls()
{
    const Settings base { { ids::stir, 0.0f }, { ids::space, 0.0f } };
    auto with = [&] (Settings s) { for (auto& kv : base) if (! s.count (kv.first)) s[kv.first] = kv.second; return s; };
    const double thin = lateEnergy (with ({ { ids::thick, 0.0f } }), 2.0, 2.5), honey = lateEnergy (with ({ { ids::thick, 90.0f } }), 2.0, 2.5);
    check (thin > honey * 30, "THICKNESS: thin water still rings at 2 s, honey is gone (" + juce::String (db (thin / std::max (1e-12, honey)), 1) + " dB)");
    const double bounce = lateEnergy (with ({ { ids::walls, 100.0f }, { ids::thick, 10.0f } }), 2.5, 3.5),
                 swallow = lateEnergy (with ({ { ids::walls, 0.0f }, { ids::thick, 10.0f } }), 2.5, 3.5);
    check (bounce > swallow * 4, "WALLS: bouncing bowl rings on, swallowing rim fades (" + juce::String (db (bounce / std::max (1e-12, swallow)), 1) + " dB)");
    const std::vector<Ev> held { { 0.1, 0, 60, 1.0f }, { 3.0, 1, 60, 0 } };
    const double stirOn = lateEnergy (with ({ { ids::stir, 80.0f }, { ids::thick, 60.0f } }), 2.0, 2.8, held),
                 stirOff = lateEnergy (with ({ { ids::stir, 0.0f }, { ids::thick, 60.0f } }), 2.0, 2.8, held);
    check (stirOn > stirOff * 5, "STIR: a held key keeps sounding (" + juce::String (db (stirOn / std::max (1e-12, stirOff)), 1) + " dB vs no stir)");
    // Steady stirring is steady: no strong flutter at the ripple rate (20 ms RMS ripple).
    {
        Rig rig (with ({ { ids::stir, 80.0f }, { ids::thick, 60.0f }, { ids::walls, 0.0f }, { ids::tone, 100.0f } })); // glass: no noise randomness in the measurement
        auto [l, r] = rig.run (3.0, held);
        double lo = 1e9, hi = 0;
        for (size_t a = smp (1.5); a + 960 < smp (2.9); a += 960) { const double v = rms (l, a, a + 960) + rms (r, a, a + 960); lo = std::min (lo, v); hi = std::max (hi, v); }
        check (db (hi / lo) < 5.0, "STIR: a held note is steady, no hard flutter (" + juce::String (db (hi / lo), 1) + " dB max-min of 20 ms RMS)");
    }
    // TONE: glass is tonal (spectral flatness far below the noise's).
    {
        double fl[2];
        for (int i = 0; i < 2; ++i)
        {
            Rig rig (with ({ { ids::tone, i == 0 ? 0.0f : 100.0f }, { ids::stir, 60.0f } }));
            auto [l, r] = rig.run (1.5, { { 0.05, 0, 60, 1.0f }, { 0.05, 0, 64, 1.0f }, { 0.05, 0, 67, 1.0f } });
            fl[i] = flatness (spectrum (l, smp (0.8)));
        }
        check (fl[0] > 0.01 && fl[1] < fl[0] / 100.0, "TONE: 0 = noise (flatness " + juce::String (fl[0], 3) + "), 100 = glass tones (flatness "
                                                    + juce::String (fl[1], 5) + ")");
    }
    // BRIGHT: tilts the spectrum.
    {
        double ratio[2];
        for (int i = 0; i < 2; ++i)
        {
            Rig rig (with ({ { ids::bright, i == 0 ? -100.0f : 100.0f }, { ids::stir, 60.0f }, { ids::speed, 80.0f } }));
            auto [l, r] = rig.run (1.5, { { 0.05, 0, 72, 1.0f } });
            auto s = spectrum (l, smp (0.8));
            ratio[i] = bandPower (s, 3000, 12000) / bandPower (s, 50, 600);
        }
        check (db (ratio[1] / ratio[0]) > 12.0, "BRIGHT: +100 has far more highs than -100 (" + juce::String (db (ratio[1] / ratio[0]), 1) + " dB)");
    }
    // SPACE: outer (high) notes get a long tail, the centre stays dry.
    {
        const std::vector<Ev> hi { { 0.1, 0, 108, 1.0f }, { 0.2, 1, 108, 0 } };
        const Settings fastDie { { ids::thick, 85.0f }, { ids::stir, 0.0f } };
        Settings dry = fastDie, wet = fastDie;
        dry[ids::space] = 0.0f; wet[ids::space] = 100.0f;
        const double d = lateEnergy (dry, 1.5, 2.5, hi), w = lateEnergy (wet, 1.5, 2.5, hi);
        check (w > d * 10, "SPACE: a high (outer) note melts into a long hall (" + juce::String (db (w / std::max (1e-12, d)), 1) + " dB more tail)");
    }
}

static void testLiveChanges()
{
    // Everything is live: turn every knob and flip the bowl shape while a chord rings and is stirred -> no clicks.
    Rig rig ({ { ids::stir, 70.0f }, { ids::walls, 90.0f }, { ids::tone, 50.0f } });
    std::vector<Ev> evs { { 0.05, 0, 48, 0.9f }, { 0.05, 0, 55, 0.9f }, { 0.05, 0, 64, 0.9f }, { 0.05, 0, 71, 0.9f } };
    auto [l, r] = rig.run (6.0, evs, [&] (int blk, double t)
    {
        if (t < 1.0) return;
        const float ph = (float) blk * 0.05f;
        rig.apply ({ { ids::thick, 50.0f + 40.0f * std::sin (ph) }, { ids::speed, 50.0f + 45.0f * std::sin (ph * 0.7f) },
                     { ids::size, 50.0f + 45.0f * std::sin (ph * 1.3f) }, { ids::tone, 50.0f + 50.0f * std::sin (ph * 0.4f) },
                     { ids::bright, 90.0f * std::sin (ph * 0.9f) }, { ids::space, 50.0f + 50.0f * std::sin (ph * 0.3f) },
                     { ids::walls, 50.0f + 50.0f * std::sin (ph * 1.1f) } });
        if (blk % 60 == 0) rig.apply ({ { ids::shape, (float) ((blk / 60) % 4) } });
    });
    check (finite (l) && finite (r), "live knob sweeps: finite");
    double worst = 0;
    for (size_t a = smp (1.0); a + 4800 < l.size(); a += 4800) worst = std::max (worst, maxStepRatio (l, a, a + 4800));
    check (worst < 14.0, "live knob sweeps + shape flips: no clicks (worst step / RMS = " + juce::String (worst, 1) + ")");
    check (rig.p.safetyFaults() == 0, "live sweeps: no NaN caught by the safety stage");
}

static void testStress()
{
    // Worst case: thin water, mirror walls, fastest rings, max stir, 16 notes, big and tiny pebbles. Must stay bounded.
    for (float size : { 0.0f, 100.0f })
    {
        Rig rig ({ { ids::thick, 0.0f }, { ids::walls, 100.0f }, { ids::speed, 100.0f }, { ids::stir, 100.0f }, { ids::size, size }, { ids::space, 100.0f } });
        std::vector<Ev> evs;
        for (int i = 0; i < 16; ++i) { evs.push_back ({ 0.05 + 0.03 * i, 0, 30 + i * 5, 1.0f }); evs.push_back ({ 9.5, 1, 30 + i * 5, 0.0f }); }
        auto [l, r] = rig.run (10.0, evs);
        const double e1 = rig.p.getEngine().getField().totalEnergy();
        auto [l2, r2] = rig.run (5.0);
        const double e2 = rig.p.getEngine().getField().totalEnergy();
        check (finite (l) && finite (r) && peakOf (l) <= 0.9f && peakOf (r) <= 0.9f, "stress (size " + juce::String (size) + "): finite, under the ceiling");
        check (std::isfinite (e1) && e2 < e1, "stress: water energy decays after release (no runaway), " + juce::String (e1, 1) + " -> " + juce::String (e2, 1));
    }
}

static void testPedalBendMono()
{
    // Sustain pedal keeps the stirring going after note-off.
    const std::vector<Ev> ped { { 0.05, 3, 0, 1.0f }, { 0.1, 0, 60, 1.0f }, { 0.3, 1, 60, 0 }, { 4.0, 3, 0, 0.0f } };
    const std::vector<Ev> noPed { { 0.1, 0, 60, 1.0f }, { 0.3, 1, 60, 0 } };
    const Settings s { { ids::stir, 80.0f }, { ids::thick, 70.0f }, { ids::space, 0.0f } };
    const double a = lateEnergy (s, 2.0, 2.5, ped), b = lateEnergy (s, 2.0, 2.5, noPed);
    check (a > b * 5, "sustain pedal keeps a released key stirring (" + juce::String (db (a / std::max (1e-12, b)), 1) + " dB)");
    // Pitch bend moves a held note along the spiral (live).
    Rig rig ({ { ids::stir, 80.0f } });
    rig.run (0.5, { { 0.05, 0, 60, 1.0f } });
    const float x0 = rig.p.getEngine().srcX[0].load(), y0 = rig.p.getEngine().srcY[0].load();
    rig.run (0.3, { { 0.0, 2, 0, 2.0f } });
    const float x1 = rig.p.getEngine().srcX[0].load(), y1 = rig.p.getEngine().srcY[0].load();
    const auto d = Engine::posOfNote (62);
    check (std::hypot (x1 - d.x, y1 - d.y) < 0.01f && std::hypot (x1 - x0, y1 - y0) > 0.05f, "pitch bend +2 moves the held C4 to D4's place");
    // Mono output works.
    Rig mono ({}, 1);
    auto [l, r] = mono.run (1.0, { { 0.05, 0, 60, 1.0f } });
    check (finite (l) && peakOf (l) > 0.01f, "mono output works");
    // Other sample rates: similar loudness.
    double lv[2];
    int k = 0;
    for (double sr : { 44100.0, 96000.0 })
    {
        Rig rr ({ { ids::stir, 0.0f } }, 2, sr);
        auto [a2, b2] = rr.run (2.0, { { 0.05, 0, 60, 1.0f } });
        lv[k++] = rms (a2, 0, a2.size());
        check (finite (a2), "sample rate " + juce::String (sr) + ": finite");
    }
    check (std::abs (db (lv[0] / lv[1])) < 3.0, "44.1 vs 96 kHz: same loudness within 3 dB (" + juce::String (db (lv[0] / lv[1]), 1) + " dB)");
}

static void testMouse()
{
    // Click = pebble; drag = wake; flick outward along the C ray = C in several octaves.
    Rig rig ({ { ids::tone, 100.0f }, { ids::stir, 0.0f }, { ids::space, 0.0f }, { ids::walls, 0.0f }, { ids::size, 20.0f }, { ids::speed, 30.0f } });
    const auto c3 = Engine::posOfNote (48), c4 = Engine::posOfNote (60);
    auto [l, r] = rig.run (2.0, { { 0.05, 4, 0, 0.8f, c3.x, c3.y }, { 0.10, 5, 0, 0, c3.x, (c3.y + c4.y) * 0.5f }, { 0.15, 5, 0, 0, c4.x, c4.y },
                                  { 0.15, 6, 0, 0, 0.0f, 6.0f } });
    check (finite (l) && peakOf (l) > 0.01f, "mouse: click + drag + flick make sound");
    auto s = spectrum (l, smp (0.7), 14);
    double cs = 0, fs = 0;
    for (int o = 4; o <= 7; ++o)
    {
        const double c = Geo::noteHz (12.0 * (o + 1)), f = Geo::noteHz (12.0 * (o + 1) + 6);
        cs += bandPower (s, c * 0.985, c * 1.015);
        fs += bandPower (s, f * 0.985, f * 1.015);
    }
    check (cs > fs * 10, "flick outward along the C ray rings C through its octaves (C vs F# " + juce::String (db (cs / std::max (1e-30, fs)), 1) + " dB)");
}

static void testState()
{
    Rig a ({ { ids::thick, 77.0f }, { ids::shape, 2.0f }, { ids::tone, 33.0f } });
    juce::MemoryBlock mb;
    a.p.getStateInformation (mb);
    Rig b;
    b.p.setStateInformation (mb.getData(), (int) mb.getSize());
    check (std::abs (b.p.value (ids::thick) - 77.0f) < 0.01f && juce::roundToInt (b.p.value (ids::shape)) == 2 && std::abs (b.p.value (ids::tone) - 33.0f) < 0.01f,
           "state save / load round trip");
    // Presets load and play.
    Rig c;
    bool ok = true;
    for (int i = 0; i < c.p.factoryPresetNames().size(); ++i)
    {
        c.p.loadFactoryPreset (i);
        auto [l, r] = c.run (0.6, { { 0.02, 0, 60 + i, 0.9f }, { 0.3, 1, 60 + i, 0 } });
        if (! finite (l) || peakOf (l) < 1e-4f) ok = false;
    }
    check (ok, "every preset loads and sounds");
}

// ---------------------------------------------------------------------------------------------- demos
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

static std::vector<Ev> melody (double start, std::initializer_list<int> notes, double step, double len, float vel = 0.85f)
{
    std::vector<Ev> e;
    double t = start;
    for (int n : notes) { e.push_back ({ t, 0, n, vel }); e.push_back ({ t + len, 1, n, 0 }); t += step; }
    return e;
}
static std::vector<Ev> chord (double t, double len, std::initializer_list<int> notes, float vel = 0.8f)
{
    std::vector<Ev> e;
    for (int n : notes) { e.push_back ({ t, 0, n, vel }); e.push_back ({ t + len, 1, n, 0 }); }
    return e;
}
static std::vector<Ev> cat (std::vector<std::vector<Ev>> parts)
{
    std::vector<Ev> e;
    for (auto& p : parts) e.insert (e.end(), p.begin(), p.end());
    return e;
}

// ---------------------------------------------------------------------------------------------- v0.2
static void testStabilityScan()
{
    // v0.2 found THICKNESS 70+ at SPEED ~45 exploding on the bigger grid: scan the whole knob space.
    bool ok = true; juce::String bad;
    for (float thick : { 0.0f, 50.0f, 70.0f, 85.0f, 100.0f })
        for (float speed : { 0.0f, 25.0f, 45.0f, 70.0f, 100.0f })
            for (float size : { 0.0f, 100.0f })
                for (float walls : { 0.0f, 100.0f })
                {
                    Rig rig ({ { ids::thick, thick }, { ids::speed, speed }, { ids::size, size }, { ids::walls, walls }, { ids::stir, 80.0f } });
                    auto [l, r] = rig.run (1.2, { { 0.05, 0, 40, 1.0f }, { 0.05, 0, 90, 1.0f } });
                    const double e = rig.p.getEngine().getField().totalEnergy();
                    if (! std::isfinite (e) || e > 1.0e7 || ! finite (l) || rig.p.safetyFaults() > 0)
                    { ok = false; bad << " thick " << thick << " speed " << speed << " size " << size << " walls " << walls << ";"; }
                }
    check (ok, "water stays stable over the whole THICKNESS x SPEED x PEBBLE x WALLS range" + bad);
}

static void testClean()
{
    // A dense, hard chord with the default sound: the clean limiter keeps every peak under the safety stage's
    // threshold (so its instant, crackly limiter never acts), and the compressor stays gentle.
    Rig rig ({ { ids::stir, 100.0f } });
    float gr = 0.0f;
    auto [l, r] = rig.run (5.0, chord (0.05, 4.5, { 36, 43, 48, 55, 60, 64, 67, 72 }, 1.0f),
                           [&] (int, double) { gr = std::min (gr, rig.p.getEngine().compressionDb()); });
    const double pk = db (std::max (peakOf (l), peakOf (r)));
    check (pk < -2.9, "dense chord: peaks stay under the safety limiter (" + juce::String (pk, 1) + " dBFS)");
    check (gr > -9.0, "dense chord: the compressor stays gentle (" + juce::String (gr, 1) + " dB)");
    check (std::abs (rig.p.getLatencySamples() - 72) < 2, "look-ahead reported as latency (" + juce::String (rig.p.getLatencySamples()) + " samples)");
}

static void testLowPitch()
{
    // v0.1 made low notes from ~4 FFT bins (muddy). The v0.2 band-pass bank must put a low C2 right at 65.4 Hz.
    Rig rig ({ { ids::tone, 50.0f }, { ids::organ, 0.0f }, { ids::halo, 0.0f }, { ids::space, 0.0f }, { ids::stir, 60.0f } });
    auto [l, r] = rig.run (2.0, { { 0.05, 0, 36, 1.0f } });
    auto s = spectrum (l, smp (0.5), 15);
    double best = 0, bestHz = 0;
    for (size_t k = 1; k < s.size(); ++k) { const double hz = k * kSr / (1 << 15); if (hz > 40 && hz < 110 && s[k] > best) { best = s[k]; bestHz = hz; } }
    check (std::abs (bestHz - 65.4) < 2.0, "low C2 pebble sounds at 65.4 Hz (" + juce::String (bestHz, 1) + " Hz)");
}

static void testNotesMask()
{
    double offRatio[2];
    for (int mode = 0; mode < 2; ++mode)
    {
        Rig rig ({ { ids::tone, 100.0f }, { ids::organ, 0.0f }, { ids::halo, 0.0f }, { ids::space, 0.0f }, { ids::stir, 70.0f },
                   { ids::speed, 70.0f }, { ids::notes, (float) mode } });
        auto [l, r] = rig.run (2.5, chord (0.05, 2.4, { 60, 64, 67 }, 1.0f));
        auto s = spectrum (l, smp (1.0), 15);
        double on = 0, off = 0;
        for (int n = 48; n < 96; ++n)
        {
            const double f = 440.0 * std::pow (2.0, (n - 69) / 12.0), p = bandPower (s, f * 0.985, f * 1.015, 15);
            const int pc = n % 12;
            (pc == 0 || pc == 4 || pc == 7 ? on : off) += p;
        }
        offRatio[mode] = off / std::max (1e-30, on);
    }
    check (db (offRatio[1]) < -30.0 && db (offRatio[0]) > db (offRatio[1]) + 20.0,
           "NOTES Held: only C / E / G sound (others " + juce::String (db (offRatio[1]), 1) + " dB, vs " + juce::String (db (offRatio[0]), 1) + " dB with All notes)");
}

static void testRain()
{
    const Settings base { { ids::stir, 0.0f }, { ids::thick, 60.0f }, { ids::space, 0.0f } };
    auto with = [&] (float rain) { Settings s = base; s[ids::rain] = rain; return s; };
    const std::vector<Ev> held { { 0.1, 0, 60, 1.0f }, { 4.0, 1, 60, 0 } };
    const double wet = lateEnergy (with (100.0f), 2.0, 3.5, held), dry = lateEnergy (with (0.0f), 2.0, 3.5, held);
    check (wet > dry * 10, "RAIN: drops keep falling while a note is held (" + juce::String (db (wet / std::max (1e-12, dry)), 1) + " dB)");
    Rig rig (with (100.0f));
    auto [l, r] = rig.run (2.0);
    check (peakOf (l) <= 0.0f, "RAIN: no notes held = no rain (silent)");
}

static void testSwirl()
{
    // The spiral turns under the rings: a C4 pebble drifts away from C4.
    double share[2];
    for (int i = 0; i < 2; ++i)
    {
        Rig rig ({ { ids::tone, 100.0f }, { ids::organ, 0.0f }, { ids::halo, 0.0f }, { ids::space, 0.0f }, { ids::stir, 0.0f },
                   { ids::thick, 5.0f }, { ids::walls, 100.0f }, { ids::speed, 20.0f }, { ids::notes, 0.0f }, { ids::swirl, i == 0 ? 0.0f : 100.0f } });
        auto [l, r] = rig.run (2.2, { { 0.05, 0, 60, 1.0f }, { 0.1, 1, 60, 0 } });
        auto s = spectrum (l, smp (1.4), 14);
        share[i] = bandPower (s, 254, 270) / std::max (1e-30, bandPower (s, 100, 2000));
    }
    check (share[1] < share[0] * 0.5, "SWIRL: the turning spiral re-pitches the rings (C4 share " + juce::String (share[0] * 100, 1) + " % -> "
                                         + juce::String (share[1] * 100, 1) + " %)");
}

static void testFreeze()
{
    Rig rig ({ { ids::tone, 100.0f }, { ids::stir, 0.0f }, { ids::space, 0.0f }, { ids::thick, 40.0f } });
    auto [l, r] = rig.run (2.5, { { 0.05, 0, 60, 1.0f }, { 0.1, 1, 60, 0 } }, [&] (int, double t) { if (t > 0.6) rig.apply ({ { ids::freeze, 1.0f } }); });
    double lo = 1e9, hi = 0;
    for (size_t a = smp (1.0); a + 2400 < smp (2.5); a += 2400) { const double v = rms (l, a, a + 2400); lo = std::min (lo, v); hi = std::max (hi, v); }
    check (lo > 1e-5 && db (hi / lo) < 2.0, "FREEZE: the frozen water holds one steady chord (" + juce::String (db (hi / std::max (1e-12, lo)), 1) + " dB wobble)");
    rig.apply ({ { ids::freeze, 0.0f } });
    auto [l2, r2] = rig.run (5.0);
    check (rms (l2, smp (4.0), smp (5.0)) < 0.3 * lo, "FREEZE off: the water moves and fades again");
}

static void testOrganHalo()
{
    double g[2];
    for (int i = 0; i < 2; ++i) // ORGAN adds the 12th (3rd harmonic): G4 over a held C3, a pitch class that is masked
    {
        Rig rig ({ { ids::tone, 100.0f }, { ids::organ, i == 0 ? 0.0f : 100.0f }, { ids::halo, 0.0f }, { ids::space, 0.0f }, { ids::stir, 60.0f } });
        auto [l, r] = rig.run (1.5, { { 0.05, 0, 48, 1.0f } });
        auto s = spectrum (l, smp (0.6), 15);
        g[i] = bandPower (s, 388, 397, 15) / std::max (1e-30, bandPower (s, 128, 134, 15));
    }
    check (db (g[1] / std::max (1e-30, g[0])) > 20.0, "ORGAN: adds the organ's harmonics (3rd harmonic +" + juce::String (db (g[1] / std::max (1e-30, g[0])), 1) + " dB)");
    double tail[2];
    for (int i = 0; i < 2; ++i) // HALO: an octave shimmer that lives only in the hall (tail after the water died)
        tail[i] = lateEnergy ({ { ids::tone, 100.0f }, { ids::halo, i == 0 ? 0.0f : 100.0f }, { ids::space, 0.0f }, { ids::thick, 95.0f }, { ids::stir, 0.0f } },
                              1.2, 2.0);
    check (tail[1] > tail[0] * 2.0, "HALO: leaves a shimmering tail in the hall (" + juce::String (db (tail[1] / std::max (1e-12, tail[0])), 1) + " dB more)");
}

static void renderDemos (const juce::File& dir)
{
    dir.createDirectory();
    // Each demo starts from a factory preset (so the demo = what Marc hears when he picks it), plus a few tweaks.
    struct Demo { const char* name; const char* preset; Settings s; std::vector<Ev> evs; double sec; std::function<void (Rig&, int, double)> automate; };
    auto flicks = [] {
        std::vector<Ev> e;
        for (int k = 0; k < 3; ++k)
        {
            const double t0 = 0.3 + 3.5 * k;
            const auto a = Engine::posOfNote (36 + 12 * k), b = Engine::posOfNote (48 + 12 * k);
            e.push_back ({ t0, 4, 0, 0.6f, a.x, a.y });
            e.push_back ({ t0 + 0.05, 5, 0, 0, b.x, b.y });
            e.push_back ({ t0 + 0.06, 6, 0, 0, 0.0f, 5.0f });
        }
        return e;
    };
    std::vector<Demo> demos = {
        { "01_mystic_organ_chords", "Mystic organ", {},
          cat ({ chord (0.2, 3.8, { 45, 57, 60, 64 }), chord (4.2, 3.8, { 41, 53, 57, 60 }), chord (8.2, 3.8, { 36, 48, 55, 64 }),
                 chord (12.2, 3.6, { 43, 55, 59, 62 }) }), 19.0, {} },
        { "02_deep_bass_organ", "Deep bass organ", {},
          cat ({ chord (0.2, 5.5, { 28, 40 }), chord (6.0, 5.5, { 31, 43 }), chord (11.8, 5.0, { 26, 38, 45 }) }), 20.0, {} },
        { "03_cathedral_glass_melody", "Cathedral glass", {},
          cat ({ chord (0.2, 13.0, { 48 }, 0.6f), melody (0.4, { 72, 76, 79, 84, 83, 79, 76, 74, 72, 67 }, 1.2, 0.7) }), 17.0, {} },
        { "04_rain_on_the_chord", "Rain on the chord", {}, chord (0.2, 13.0, { 50, 57, 62, 65, 69 }, 0.7f), 17.0, {} },
        { "05_swirling_galaxy", "Swirling galaxy", {}, chord (0.2, 13.0, { 40, 52, 59, 64, 71 }, 0.75f), 17.0, {} },
        { "06_freeze_then_thaw", "Mystic organ", { { ids::notes, 0.0f }, { ids::stir, 0.0f } },
          cat ({ melody (0.2, { 48, 60, 67, 76 }, 0.5, 0.2), melody (4.5, { 55, 71, 79 }, 1.0, 0.2) }), 14.0,
          [] (Rig& rig, int, double t) { rig.apply ({ { ids::freeze, t > 2.6 && t < 9.5 ? 1.0f : 0.0f } }); } },
        { "07_breathing_air_noise", "Breathing air (noise)", {},
          cat ({ chord (0.2, 3.5, { 48, 55, 64 }), chord (4.2, 3.5, { 53, 60, 69 }), chord (8.2, 4.0, { 50, 57, 65, 72 }) }), 15.0, {} },
        { "08_whistling_wind", "Whistling wind", {}, cat ({ chord (0.2, 6.0, { 52, 59 }), chord (6.5, 6.0, { 50, 57 }) }), 15.0, {} },
        { "09_single_whoosh", "Single whoosh (rim swallows the rings)", {}, melody (0.2, { 48, 60, 72, 55, 67 }, 2.0, 0.15), 12.0, {} },
        { "10_night_pond", "Night pond (dark, far away)", {}, melody (0.3, { 50, 57, 62, 69, 74, 66, 59 }, 1.4, 0.8), 14.0, {} },
        { "11_flick_along_the_C_ray", "Mystic organ", { { ids::notes, 0.0f }, { ids::stir, 0.0f } }, flicks(), 12.0, {} },
        { "12_honey_chords", "Honey", { { ids::stir, 70.0f } },
          cat ({ chord (0.2, 2.6, { 48, 55, 63, 67 }), chord (3.2, 2.6, { 44, 51, 60, 67 }), chord (6.2, 2.6, { 46, 53, 62, 65 }), chord (9.2, 2.4, { 48, 55, 64, 67 }) }), 13.0, {} },
        { "13_whole_spectrum_v01_style", "The whole spectrum (v0.1 style)", {}, melody (0.2, { 48, 60, 67, 72, 79, 64, 55, 84 }, 1.2, 0.15), 12.0, {} },
    };
    const auto names = RippleProcessor().factoryPresetNames();
    for (auto& d : demos)
    {
        Rig rig;
        rig.p.loadFactoryPreset (names.indexOf (d.preset));
        rig.apply (d.s);
        rig.run (1.0); // let the preset's glide settle
        auto [l, r] = rig.run (d.sec, d.evs, d.automate ? [&] (int b, double t) { d.automate (rig, b, t); } : std::function<void (int, double)> {});
        writeWav (dir.getChildFile (juce::String (d.name) + ".wav"), l, r);
        std::cout << "demo " << d.name << " peak " << db (std::max (peakOf (l), peakOf (r))) << " dBFS, rms " << db (rms (l, 0, l.size())) << std::endl;
    }
}

static void snapshot (const juce::File& png)
{
    Rig rig ({ { ids::tone, 40.0f }, { ids::stir, 60.0f } });
    auto evs = cat ({ chord (0.05, 5.0, { 48, 60, 64 }), melody (0.4, { 79, 86 }, 0.35, 0.1) });
    rig.run (1.05, evs);
    std::unique_ptr<juce::AudioProcessorEditor> ed (rig.p.createEditor());
    for (int i = 0; i < 12; ++i) { rig.run (0.02); juce::MessageManager::getInstance()->runDispatchLoopUntil (20); }
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
    png.deleteFile();
    juce::FileOutputStream os (png);
    juce::PNGImageFormat().writeImageToStream (img, os);
    std::cout << "snapshot " << png.getFullPathName() << std::endl;
}

static void bench()
{
    struct Case { const char* name; Settings s; int notes; };
    const std::vector<Case> cases {
        { "defaults, 4 notes", {}, 4 },
        { "fastest rings, 16 stirred notes, tone 50", { { ids::speed, 100.0f }, { ids::stir, 100.0f }, { ids::tone, 50.0f }, { ids::space, 100.0f } }, 16 },
        { "  same, tone 0 (noise only)", { { ids::speed, 100.0f }, { ids::stir, 100.0f }, { ids::tone, 0.0f }, { ids::space, 100.0f } }, 16 },
        { "  same, tone 100 (glass only)", { { ids::speed, 100.0f }, { ids::stir, 100.0f }, { ids::tone, 100.0f }, { ids::space, 100.0f } }, 16 },
        { "  same, speed 45", { { ids::speed, 45.0f }, { ids::stir, 100.0f }, { ids::tone, 50.0f }, { ids::space, 100.0f } }, 16 },
    };
    for (const auto& c : cases)
    {
        Rig rig (c.s);
        std::vector<Ev> evs;
        for (int i = 0; i < c.notes; ++i) evs.push_back ({ 0.05 + 0.1 * i, 0, 36 + i * 5, 0.9f });
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        rig.run (10.0, evs);
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        std::cout << c.name << ": " << juce::String (ms / 100.0, 2) << " % of one core" << std::endl;
    }
}

static void fieldTrace (float keep, float sponge)
{
    Field f;
    Field::StepParams p;
    p.c = 0.39f; p.keep = keep; p.visc = 0.01f; p.sponge = sponge; p.omega = 2 * kPi * 0.39f / 11.0f; p.eCoef = 0.12f;
    f.addGauss (0.1f, 0.2f, 1.0f, 3.0f);
    for (int s = 0; s <= 2000; ++s)
    {
        f.step (p);
        if (s % 200 == 0)
        {
            double su = 0;
            for (int i = 0; i < kS * kS; ++i) su += (double) f.surface()[i] * f.surface()[i];
            std::cout << s << " E " << f.totalEnergy() << " u2 " << su << " sponge " << f.spongeSum() << std::endl;
            juce::Image img (juce::Image::RGB, kG, kG, true);
            float mx = 1e-9f;
            for (int i = 0; i < kS * kS; ++i) mx = std::max (mx, std::abs (f.surface()[i]));
            for (int j = 0; j < kG; ++j)
                for (int i = 0; i < kG; ++i)
                {
                    const float v = f.surface()[Field::idx (i, kG - 1 - j)] / mx;
                    img.setPixelAt (i, j, juce::Colour::fromFloatRGBA (std::max (0.0f, v), 0.2f * f.insideAt (Geo::fromGrid ((float) i), Geo::fromGrid ((float) (kG - 1 - j))) + 0.2f, std::max (0.0f, -v), 1.0f));
                }
            const auto png = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("field_" + juce::String (s) + ".png");
            png.deleteFile();
            juce::FileOutputStream os (png);
            juce::PNGImageFormat().writeImageToStream (img.rescaled (384, 384), os);
        }
    }
}

// Level survey (calibration aid): every preset, one pebble and a held 5-note chord: peak, RMS, worst compression.
static void levels()
{
    const auto names = RippleProcessor().factoryPresetNames();
    for (int i = 0; i < names.size(); ++i)
        for (int k = 0; k < 2; ++k)
        {
            Rig rig;
            rig.p.loadFactoryPreset (i);
            rig.run (0.5);
            float gr = 0.0f;
            const std::vector<Ev> one { { 0.05, 0, 60, 1.0f }, { 0.6, 1, 60, 0 } };
            auto evs = k == 0 ? one : chord (0.05, 4.0, { 48, 55, 60, 64, 67 });
            auto [l, r] = rig.run (6.0, evs, [&] (int, double) { gr = std::min (gr, rig.p.getEngine().compressionDb()); });
            std::cout << juce::String (names[i]).paddedRight (' ', 44) << (k == 0 ? " pebble " : " chord  ")
                      << " peak " << juce::String (db (std::max (peakOf (l), peakOf (r))), 1) << "  rms " << juce::String (db (rms (l, 0, l.size())), 1)
                      << "  comp " << juce::String (gr, 1) << " dB" << std::endl;
        }
}

// --render out.wav "Preset name" "48,55,60" [id value ...]: hold those notes 6 s from a preset (+tweaks), 8 s file.
static void renderOne (const juce::StringArray& args)
{
    const int at = args.indexOf ("--render");
    const auto names = RippleProcessor().factoryPresetNames();
    Rig rig;
    rig.p.loadFactoryPreset (std::max (0, names.indexOf (args[at + 2])));
    Settings s;
    for (int i = at + 4; i + 1 < args.size(); i += 2) s[args[i]] = args[i + 1].getFloatValue();
    rig.apply (s);
    rig.run (1.0);
    std::vector<Ev> evs;
    for (auto& n : juce::StringArray::fromTokens (args[at + 3], ",", "")) { evs.push_back ({ 0.1, 0, n.getIntValue(), 0.8f }); evs.push_back ({ 6.1, 1, n.getIntValue(), 0 }); }
    auto [l, r] = rig.run (8.0, evs);
    writeWav (juce::File::getCurrentWorkingDirectory().getChildFile (args[at + 1]), l, r);
}

static void trace (const juce::StringArray& args)
{
    if (args.contains ("--field")) { fieldTrace (args[args.indexOf ("--field") + 1].getFloatValue(), args[args.indexOf ("--field") + 2].getFloatValue()); return; }
    Settings s;
    for (int i = args.indexOf ("--trace") + 1; i + 1 < args.size(); i += 2) s[args[i]] = args[i + 1].getFloatValue();
    int note = 60; // "note 108" on the command line picks the pebble's note
    if (s.count ("note")) { note = (int) s["note"]; s.erase ("note"); }
    Rig rig (s);
    rig.run (0.1, { { 0.0, 0, note, 1.0f }, { 0.05, 1, note, 0 } });
    for (int k = 0; k < 24; ++k)
    {
        auto [l, r] = rig.run (0.25);
        std::cout << juce::String (0.1 + 0.25 * (k + 1), 2) << " s: field " << rig.p.getEngine().getField().totalEnergy() << "  out rms " << db (rms (l, 0, l.size())) << " dB" << std::endl;
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add (argv[i]);
    if (args.contains ("--snapshot")) { snapshot (juce::File::getCurrentWorkingDirectory().getChildFile (args[args.indexOf ("--snapshot") + 1])); return 0; }
    if (args.contains ("--bench")) { bench(); return 0; }
    if (args.contains ("--levels")) { levels(); return 0; }
    if (args.contains ("--render")) { renderOne (args); return 0; }
    if (args.contains ("--trace")) { trace (args); return 0; }
    testGeometry();
    testSilence();
    testPebble();
    testOctaveNeighbours();
    testControls();
    testLiveChanges();
    testStress();
    testPedalBendMono();
    testMouse();
    testState();
    testStabilityScan();
    testClean();
    testLowPitch();
    testNotesMask();
    testRain();
    testSwirl();
    testFreeze();
    testOrganHalo();
    if (args.contains ("--wav")) renderDemos (juce::File::getCurrentWorkingDirectory().getChildFile (args[args.indexOf ("--wav") + 1]));
    std::cout << (checks - failures) << " / " << checks << " checks passed" << std::endl;
    return failures;
}
