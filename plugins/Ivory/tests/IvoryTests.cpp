// Ivory — headless checks. Drives the real IvoryProcessor (MIDI in, audio out) and measures what comes out:
// tuning maths (Equal, Scala + kbm, .tun, hand-set keys), pitch of rendered notes, inharmonicity, live retuning
// of held notes, Life (identical vs varied strikes), dampers / pedal / damperless treble, level safety, CPU.
//   IvoryTests                     run all checks (exit code = number of failures)
//   IvoryTests --wav dir           also write demo renders (WAV)
//   IvoryTests --snapshot x.png    also render the editor to a PNG (xvfb-run on Linux)
//   IvoryTests --bench             print CPU use
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <iostream>
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace ivory;

static int failures = 0, checks = 0;
static void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok) { ++failures; std::cout << "FAIL: " << what << std::endl; }
}
static void info (const juce::String& s) { std::cout << "  " << s << std::endl; }

static constexpr double kSr = 48000.0;
static constexpr int kBlockSize = 480;

struct Ev { double t; juce::MidiMessage m; };

struct Rig
{
    IvoryProcessor p;
    Rig()
    {
        p.setPlayConfigDetails (0, 2, kSr, kBlockSize);
        p.prepareToPlay (kSr, kBlockSize);
    }
    void set (const char* id, float plain)
    {
        auto* prm = p.apvts.getParameter (id);
        prm->setValueNotifyingHost (prm->convertTo0to1 (plain));
    }
    /// "Clean lab piano": no randomness, no stretch, no unevenness, no room (for exact measurements).
    void lab()
    {
        set (ids::life, 0); set (ids::age, 0); set (ids::stretch, 0); set (ids::reverb, 0); set (ids::comp, 0);
        set (ids::knock, 0); set (ids::mechanics, 0); set (ids::resonance, 0);
    }
    /// Renders `sec` seconds; events at times (s). Returns {L, R}.
    std::pair<std::vector<float>, std::vector<float>> render (double sec, std::vector<Ev> evs,
                                                               std::function<void (double)> atBlock = {})
    {
        const int total = (int) (sec * kSr);
        std::vector<float> L ((size_t) total), R ((size_t) total);
        juce::AudioBuffer<float> buf (2, kBlockSize);
        std::sort (evs.begin(), evs.end(), [] (const Ev& a, const Ev& b) { return a.t < b.t; });
        size_t next = 0;
        for (int pos = 0; pos < total; pos += kBlockSize)
        {
            const int n = std::min (kBlockSize, total - pos);
            if (atBlock) atBlock (pos / kSr);
            juce::MidiBuffer midi;
            while (next < evs.size() && (int) (evs[next].t * kSr) < pos + n)
            {
                midi.addEvent (evs[next].m, std::max (0, (int) (evs[next].t * kSr) - pos));
                ++next;
            }
            buf.setSize (2, n, false, false, true);
            p.processBlock (buf, midi);
            std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + n, L.begin() + pos);
            std::copy (buf.getReadPointer (1), buf.getReadPointer (1) + n, R.begin() + pos);
        }
        return { L, R };
    }
};

static juce::MidiMessage on (int k, float v) { return juce::MidiMessage::noteOn (1, k, v); }
static juce::MidiMessage off (int k) { return juce::MidiMessage::noteOff (1, k); }
static juce::MidiMessage cc (int c, int v) { return juce::MidiMessage::controllerEvent (1, c, v); }

static double rms (const std::vector<float>& x, double t0, double t1)
{
    const size_t a = (size_t) (t0 * kSr), b = std::min (x.size(), (size_t) (t1 * kSr));
    double e = 0; for (size_t i = a; i < b; ++i) e += (double) x[i] * x[i];
    return std::sqrt (e / std::max<size_t> (1, b - a));
}
static double db (double x) { return 20.0 * std::log10 (std::max (x, 1e-12)); }
static float peak (const std::vector<float>& x) { float m = 0; for (float v : x) m = std::max (m, std::abs (v)); return m; }
static bool finite (const std::vector<float>& x) { for (float v : x) if (! std::isfinite (v)) return false; return true; }

/// Magnitude spectrum (Hann, 2^order points) of x from time t0.
static std::vector<double> spectrum (const std::vector<float>& x, double t0, int order)
{
    const int N = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> buf ((size_t) N * 2, 0.0f);
    const size_t a = (size_t) (t0 * kSr);
    for (int i = 0; i < N && a + (size_t) i < x.size(); ++i)
        buf[(size_t) i] = x[a + (size_t) i] * (0.5f - 0.5f * std::cos (6.2831853f * (float) i / (float) N));
    fft.performFrequencyOnlyForwardTransform (buf.data());
    return std::vector<double> (buf.begin(), buf.begin() + N / 2);
}
/// Frequency of the strongest peak in [lo, hi] Hz (parabolic interpolation on log magnitude).
static double peakHz (const std::vector<double>& sp, int order, double lo, double hi)
{
    const double bin = kSr / (1 << order);
    int best = -1; double bm = 0;
    for (int i = std::max (1, (int) (lo / bin)); i < std::min ((int) sp.size() - 1, (int) (hi / bin)); ++i)
        if (sp[(size_t) i] > bm) { bm = sp[(size_t) i]; best = i; }
    if (best < 1) return 0;
    const double a = std::log (sp[(size_t) best - 1] + 1e-12), b = std::log (sp[(size_t) best] + 1e-12), c = std::log (sp[(size_t) best + 1] + 1e-12);
    const double d = 0.5 * (a - c) / (a - 2 * b + c);
    return (best + d) * bin;
}
static double cents (double f, double ref) { return 1200.0 * std::log2 (f / ref); }
static double centroid (const std::vector<double>& sp, int order)
{
    const double bin = kSr / (1 << order);
    double num = 0, den = 0;
    for (size_t i = 1; i < sp.size(); ++i) { num += i * bin * sp[i]; den += sp[i]; }
    return num / std::max (den, 1e-12);
}

static void writeWav (const juce::File& f, const std::vector<float>& L, const std::vector<float>& R)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (kSr).withNumChannels (2).withBitsPerSample (24));
    if (w == nullptr) return;
    juce::AudioBuffer<float> b (2, (int) L.size());
    std::copy (L.begin(), L.end(), b.getWritePointer (0));
    std::copy (R.begin(), R.end(), b.getWritePointer (1));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

// ---- tuning maths --------------------------------------------------------------------------------------
static void testTuningMaths()
{
    TuningSource s;
    TuningParams p;
    std::array<double, 128> hz {};
    buildTable (s, p, hz);
    check (std::abs (hz[69] - 440.0) < 1e-9, "12-EDO: key 69 = 440 Hz");
    check (std::abs (hz[60] - 261.6255653) < 1e-6, "12-EDO: key 60 = 261.6256 Hz");
    p.edoSteps = 19;
    buildTable (s, p, hz);
    check (std::abs (hz[70] - 440.0 * std::pow (2.0, 1.0 / 19.0)) < 1e-9, "19-EDO: one key up = 1/19 octave");
    p.edoSteps = 13; p.period = 1901.955; // Bohlen-Pierce: 13 steps per tritave
    buildTable (s, p, hz);
    check (std::abs (hz[69 + 13] - 1320.0) < 1e-3, "Bohlen-Pierce: 13 keys up = 3/1");

    const std::string ji = "! ji.scl\n5-limit JI\n 12\n!\n16/15\n9/8\n6/5\n5/4\n4/3\n45/32\n3/2\n8/5\n5/3\n9/5\n15/8\n2/1\n";
    check (loadScl (s, ji), "Scala: JI parses");
    p = {}; p.mode = ScalaFile; p.refKey = 60; p.refHz = 261.6256;
    buildTable (s, p, hz);
    check (std::abs (hz[67] / hz[60] - 1.5) < 1e-9, "Scala, no kbm: key 67 = 3/2 above the reference key");
    check (std::abs (hz[48] - 261.6256 / 2.0) < 1e-6, "Scala: an octave down = half");
    check (std::abs (hz[64] / hz[60] - 1.25) < 1e-9, "Scala: major third 5/4");

    // .kbm: 7 white keys per octave mapped onto a 7-note scale, black keys unmapped; key 69 = 440.
    const std::string sev = "! 7.scl\nseven\n7\n200.\n400.\n500.\n700.\n900.\n1100.\n1200.\n";
    TuningSource s7;
    loadScl (s7, sev);
    s7.kbm = parseKbm ("! map\n12\n0\n127\n60\n69\n440.0\n7\n0\nx\n1\nx\n2\n3\nx\n4\nx\n5\nx\n6\n");
    check (s7.kbm.valid && s7.kbm.mapSize == 12, ".kbm parses");
    buildTable (s7, p, hz);
    check (std::abs (hz[69] - 440.0) < 1e-9, ".kbm: reference key plays its frequency");
    check (hz[61] <= 0.0, ".kbm: 'x' key is unmapped (silent)");
    check (std::abs (hz[72] / hz[60] - 2.0) < 1e-9, ".kbm: octave degree 7 -> key 72 = octave above 60");
    check (std::abs (cents (hz[62], hz[60]) - 200.0) < 1e-6, ".kbm: key 62 = degree 1 = 200 c");

    // .tun
    std::array<double, 128> t {};
    check (parseTun ("[Tuning]\nnote 69 = 6900\nnote 60 = 6000\n", t) && std::abs (t[69] - 440.0) < 1e-6, ".tun [Tuning] cents from 8.18 Hz");
    check (parseTun ("[Exact Tuning]\nnote 60 = 300.5\n", t) && std::abs (t[60] - 300.5) < 1e-9, ".tun [Exact Tuning] Hz");
    // Overrides win.
    TuningSource so; so.overrideHz[60] = 300.0;
    TuningParams pe;
    buildTable (so, pe, hz);
    check (std::abs (hz[60] - 300.0) < 1e-12 && std::abs (hz[69] - 440.0) < 1e-9, "hand-set key wins, others untouched");
}

// ---- pitch / timbre ---------------------------------------------------------------------------------------
static void testPitch()
{
    {
        Rig r; r.lab();
        auto [L, R] = r.render (1.2, { { 0.0, on (60, 0.6f) } });
        const auto sp = spectrum (L, 0.4, 16);
        const double f1 = peakHz (sp, 16, 230, 290);
        info ("C4 fundamental " + juce::String (f1, 3) + " Hz (" + juce::String (cents (f1, 261.6256), 2) + " c)");
        check (std::abs (cents (f1, 261.6256)) < 1.5, "C4 plays 261.63 Hz (lab, within 1.5 c)");
        const double f2 = peakHz (sp, 16, 500, 560), f6 = peakHz (sp, 16, 1540, 1620);
        const double B = realB (261.6256);
        info ("partial 2 ratio " + juce::String (f2 / f1, 5) + " expected " + juce::String (partialRatio (2, B), 5)
              + "; partial 6 " + juce::String (f6 / f1, 5) + " expected " + juce::String (partialRatio (6, B), 5));
        check (std::abs (cents (f2 / f1, partialRatio (2, B))) < 1.5, "partial 2 is stretched by the string's stiffness");
        check (std::abs (cents (f6 / f1, partialRatio (6, B))) < 1.5, "partial 6 is stretched by the string's stiffness");
        check (f6 / f1 > 6.005, "partials are inharmonic (sharp)");
    }
    {
        Rig r; r.lab(); r.set (ids::stiffness, 0);
        auto [L, R] = r.render (1.0, { { 0.0, on (57, 0.6f) } });
        const auto sp = spectrum (L, 0.4, 16);
        const double f1 = peakHz (sp, 16, 200, 240), f5 = peakHz (sp, 16, 1050, 1150);
        check (std::abs (cents (f5 / f1, 5.0)) < 1.0, "Stiffness 0 = plain harmonic series");
    }
    {   // 19-EDO and a hand-set key.
        Rig r; r.lab(); r.set (ids::edoSteps, 19);
        r.p.setKeyHz (64, 300.0);
        info ("19-EDO table: key 61 " + juce::String (r.p.uiHz[61].load()) + " Hz, key 64 " + juce::String (r.p.uiHz[64].load()));
        auto [L, R] = r.render (1.0, { { 0.0, on (61, 0.6f) }, { 0.0, on (64, 0.6f) } });
        const auto sp = spectrum (L, 0.4, 16);
        const double want = 440.0 * std::pow (2.0, -8.0 / 19.0);
        const double f = peakHz (sp, 16, want * 0.97, want * 1.03);
        check (std::abs (cents (f, want)) < 1.5, "19-EDO key 61 plays " + juce::String (want, 2) + " Hz (got " + juce::String (f, 2) + ")");
        const double fo = peakHz (sp, 16, 290, 310);
        check (std::abs (cents (fo, 300.0)) < 1.5, "hand-set key 64 = 300 Hz (got " + juce::String (fo, 2) + ")");
    }
    {   // Stretch: the top gets sharper, exact keys are not stretched.
        Rig r; r.lab(); r.set (ids::stretch, 100);
        auto [L, R] = r.render (0.8, { { 0.0, on (96, 0.6f) } });
        const auto sp = spectrum (L, 0.25, 16);
        const double f = peakHz (sp, 16, 2000, 2200);
        info ("C7 with stretch 100: " + juce::String (cents (f, 2093.0045), 1) + " c");
        check (cents (f, 2093.0045) > 10.0, "Stretch 100 makes C7 sharp (Railsback)");
    }
    {   // Live retune: a held note glides to the new tuning.
        Rig r; r.lab();
        auto [L, R] = r.render (1.6, { { 0.0, on (60, 0.6f) } }, [&r] (double t) { if (t >= 0.6) r.set (ids::refHz, 466.1638f); });
        const auto sp = spectrum (L, 0.9, 15);
        const double f = peakHz (sp, 15, 250, 300);
        check (std::abs (cents (f, 277.1826)) < 3.0, "held note follows a tuning change live (got " + juce::String (f, 2) + ")");
    }
    {   // Loud hits are brighter.
        Rig r1; r1.lab(); Rig r2; r2.lab();
        auto [a, a2] = r1.render (0.6, { { 0.0, on (60, 0.25f) } });
        auto [b, b2] = r2.render (0.6, { { 0.0, on (60, 1.0f) } });
        const double ca = centroid (spectrum (a, 0.02, 14), 14), cb = centroid (spectrum (b, 0.02, 14), 14);
        info ("C4 centroid soft " + juce::String (ca, 0) + " Hz, loud " + juce::String (cb, 0) + " Hz; level soft "
              + juce::String (db (rms (a, 0, 0.3)), 1) + " dB, loud " + juce::String (db (rms (b, 0, 0.3)), 1) + " dB");
        check (cb > ca * 1.3, "loud strikes are brighter");
        check (db (rms (b, 0, 0.3)) - db (rms (a, 0, 0.3)) > 12.0, "loud strikes are much louder");
        Rig r3; r3.lab(); r3.set (ids::hardness, 100);
        auto [c, c2] = r3.render (0.6, { { 0.0, on (60, 0.6f) } });
        Rig r4; r4.lab(); r4.set (ids::hardness, 0);
        auto [d, d2] = r4.render (0.6, { { 0.0, on (60, 0.6f) } });
        check (centroid (spectrum (c, 0.02, 14), 14) > 1.3 * centroid (spectrum (d, 0.02, 14), 14), "Hardness 100 brighter than 0");
    }
}

// ---- life, dampers, safety ---------------------------------------------------------------------------------
static void testLifeAndDampers()
{
    {
        Rig r1; r1.lab(); r1.set (ids::knock, 40); r1.set (ids::life, 0);
        auto [a, a2] = r1.render (1.5, { { 0.0, on (60, 0.7f) }, { 0.5, off (60) }, { 0.75, on (60, 0.7f) } });
        // Second strike vs first strike, same length windows.
        double diff = 0, ref = 0;
        for (int i = 0; i < (int) (0.5 * kSr); ++i)
        {
            const double x = a[(size_t) i], y = a[(size_t) i + (size_t) (0.75 * kSr)];
            diff += (x - y) * (x - y); ref += x * x;
        }
        info ("Life 0, re-strike difference " + juce::String (db (std::sqrt (diff / ref)), 1) + " dB");
        Rig r2; r2.lab(); r2.set (ids::knock, 40); r2.set (ids::life, 60);
        auto [b, b2] = r2.render (1.5, { { 0.0, on (60, 0.7f) }, { 0.5, off (60) }, { 0.75, on (60, 0.7f) } });
        double diff2 = 0, ref2 = 0;
        for (int i = 0; i < (int) (0.5 * kSr); ++i)
        {
            const double x = b[(size_t) i], y = b[(size_t) i + (size_t) (0.75 * kSr)];
            diff2 += (x - y) * (x - y); ref2 += x * x;
        }
        info ("Life 60, re-strike difference " + juce::String (db (std::sqrt (diff2 / ref2)), 1) + " dB");
        check (db (std::sqrt (diff2 / ref2)) > db (std::sqrt (diff / ref)) + 6.0, "Life makes repeated strikes differ");
        check (std::abs (db (rms (b, 0, 0.5)) - db (rms (b, 0.75, 1.25))) < 4.0, "...but they stay about equally loud");
    }
    {   // Two separate processors with Life 0 render the same.
        Rig r1; r1.set (ids::life, 0); Rig r2; r2.set (ids::life, 0);
        auto [a, a2] = r1.render (0.5, { { 0.0, on (55, 0.7f) } });
        auto [b, b2] = r2.render (0.5, { { 0.0, on (55, 0.7f) } });
        double d = 0; for (size_t i = 0; i < a.size(); ++i) d = std::max (d, (double) std::abs (a[i] - b[i]));
        check (d < 1e-6, "Life 0: identical strikes");
    }
    {   // Damper: released key stops; with pedal it rings on; the damperless top rings anyway.
        Rig r; r.lab(); r.set (ids::reverb, 0);
        auto [a, a2] = r.render (1.6, { { 0.0, on (48, 0.7f) }, { 0.6, off (48) } });
        const double before = rms (a, 0.4, 0.55), after = rms (a, 1.2, 1.5);
        info ("C3 released: " + juce::String (db (after / before), 1) + " dB 0.6 s after");
        check (db (after / before) < -40.0, "damper stops a released key");
        Rig rp; rp.lab();
        auto [b, b2] = rp.render (1.6, { { 0.0, cc (64, 127) }, { 0.01, on (48, 0.7f) }, { 0.6, off (48) } });
        check (db (rms (b, 1.2, 1.5) / rms (b, 0.4, 0.55)) > -15.0, "sustain pedal keeps it ringing");
        Rig rt; rt.lab();
        auto [c, c2] = rt.render (1.2, { { 0.0, on (100, 0.7f) }, { 0.3, off (100) } });
        check (db (rms (c, 0.6, 0.8) / rms (c, 0.2, 0.28)) > -25.0, "top keys have no dampers");
        Rig rh; rh.lab(); // half pedal: in between
        auto [h, h2] = rh.render (1.6, { { 0.0, cc (64, 55) }, { 0.01, on (48, 0.7f) }, { 0.6, off (48) } });
        const double half = db (rms (h, 1.2, 1.5) / rms (h, 0.4, 0.55));
        info ("half pedal: " + juce::String (half, 1) + " dB");
        check (half < -15.0 && half > -60.0, "half pedal damps partly");
    }
    {   // Level safety: loud cluster with pedal and everything up stays finite and below the ceiling.
        Rig r;
        r.set (ids::resonance, 100); r.set (ids::reverb, 100); r.set (ids::body, 100); r.set (ids::knock, 100); r.set (ids::stiffness, 1000);
        std::vector<Ev> ev { { 0.0, cc (64, 127) } };
        for (int k = 21; k <= 108; k += 3) ev.push_back ({ 0.01 + (k - 21) * 0.001, on (k, 1.0f) });
        auto [L, R] = r.render (3.0, ev);
        check (finite (L) && finite (R), "extreme cluster: no NaN / Inf");
        check (peak (L) <= 0.892f && peak (R) <= 0.892f, "extreme cluster stays under the -1 dBFS ceiling");
        check (r.p.safetyFaults() == 0, "no safety faults");
    }
    {   // Normal levels: a mf C4 sits around -20 dBFS; a ff chord does not need the limiter much.
        Rig r;
        auto [a, a2] = r.render (1.0, { { 0.0, on (60, 0.6f) } });
        info ("C4 mf peak " + juce::String (db (peak (a)), 1) + " dBFS");
        check (db (peak (a)) > -34.0 && db (peak (a)) < -10.0, "mf C4 at a sensible level");
        Rig r2;
        auto [b, b2] = r2.render (1.0, { { 0.0, on (48, 1.0f) }, { 0.0, on (52, 1.0f) }, { 0.0, on (55, 1.0f) }, { 0.0, on (60, 1.0f) }, { 0.0, on (36, 1.0f) } });
        info ("ff 5-note chord peak " + juce::String (db (peak (b)), 1) + " dBFS");
        check (db (peak (b)) < -1.0, "ff chord below the ceiling");
    }
}

static void testState()
{
    juce::MemoryBlock mb;
    {
        Rig r;
        r.p.loadTuningText ("ji.scl", "! ji\nJust\n 3\n5/4\n3/2\n2/1\n");
        r.p.setKeyHz (62, 333.0);
        r.set (ids::hardness, 77);
        r.p.getStateInformation (mb);
    }
    Rig r2;
    r2.p.setStateInformation (mb.getData(), (int) mb.getSize());
    check (std::abs (r2.p.keyOverride (62) - 333.0) < 1e-6, "state: hand-set key restored");
    check (r2.p.sclName() == "ji.scl" && (int) r2.p.value (ids::tuneMode) == ScalaFile, "state: scale file restored");
    check (std::abs (r2.p.value (ids::hardness) - 77.0f) < 0.01f, "state: knob restored");
    r2.render (0.05, {});
    check (std::abs (r2.p.uiHz[71].load() / r2.p.uiHz[70].load() - 1.2) < 1e-4, "state: scale active after load (5/4 -> 3/2)");
}

static void bench()
{
    Rig r;
    std::vector<Ev> ev { { 0.0, cc (64, 127) } };
    for (int i = 0; i < 40; ++i) ev.push_back ({ 0.05 * i, on (30 + (i * 7) % 60, 0.8f) });
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    r.render (6.0, ev);
    const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
    info ("CPU: 40 notes with pedal, 6 s audio in " + juce::String (ms, 0) + " ms = " + juce::String (ms / 60.0, 1) + " % of one core");
}

static void demos (const juce::File& dir)
{
    dir.createDirectory();
    auto save = [&] (const char* name, std::pair<std::vector<float>, std::vector<float>> lr) { writeWav (dir.getChildFile (name), lr.first, lr.second); };
    // 1. A small piece: chords + melody with pedal (default settings).
    auto piece = [] (int transpose)
    {
        std::vector<Ev> e;
        const int chords[4][4] = { { 48, 55, 64, 67 }, { 45, 52, 60, 64 }, { 41, 48, 57, 60 }, { 43, 50, 59, 62 } };
        const int mel[16] = { 76, 74, 72, 71, 72, 74, 76, 79, 77, 76, 74, 72, 71, 72, 74, 71 };
        for (int c = 0; c < 4; ++c)
        {
            const double t = c * 2.0;
            e.push_back ({ t + 0.0, cc (64, 0) });
            e.push_back ({ t + 0.05, cc (64, 127) });
            for (int i = 0; i < 4; ++i) { e.push_back ({ t + 0.01 * i, on (chords[c][i] + transpose, 0.45f + 0.05f * i) }); e.push_back ({ t + 1.9, off (chords[c][i] + transpose) }); }
            for (int m = 0; m < 4; ++m)
            {
                const int k = mel[c * 4 + m] + transpose;
                e.push_back ({ t + m * 0.5, on (k, 0.55f + 0.15f * (m == 0)) });
                e.push_back ({ t + m * 0.5 + 0.45, off (k) });
            }
        }
        e.push_back ({ 8.0, on (36 + transpose, 0.7f) }); e.push_back ({ 8.0, on (48 + transpose, 0.6f) }); e.push_back ({ 8.02, on (60 + transpose, 0.6f) });
        e.push_back ({ 8.04, on (64 + transpose, 0.55f) }); e.push_back ({ 8.06, on (67 + transpose, 0.55f) }); e.push_back ({ 8.08, on (72 + transpose, 0.6f) });
        e.push_back ({ 11.5, cc (64, 0) });
        for (int k : { 36, 48, 60, 64, 67, 72 }) e.push_back ({ 11.4, off (k + transpose) });
        return e;
    };
    { Rig r; save ("1_piece_default.wav", r.render (13.0, piece (0))); }
    // 2. Same key 8 times, Life 0 vs Life 70.
    auto repeats = [] { std::vector<Ev> e; for (int i = 0; i < 8; ++i) { e.push_back ({ i * 0.6, on (64, 0.6f) }); e.push_back ({ i * 0.6 + 0.5, off (64) }); } return e; };
    { Rig r; r.set (ids::life, 0); save ("2a_repeats_life0.wav", r.render (5.5, repeats())); }
    { Rig r; r.set (ids::life, 70); save ("2b_repeats_life70.wav", r.render (5.5, repeats())); }
    // 3. Dynamics: pp .. ff on C4, then a low A.
    {
        std::vector<Ev> e;
        for (int i = 0; i < 6; ++i) { const float v = 0.12f + 0.176f * i; e.push_back ({ i * 1.0, on (60, v) }); e.push_back ({ i * 1.0 + 0.9, off (60) }); }
        for (int i = 0; i < 3; ++i) { e.push_back ({ 6.0 + i * 2.5, on (21 + 12 * i, 0.4f + 0.3f * i) }); e.push_back ({ 8.0 + i * 2.5, off (21 + 12 * i) }); }
        Rig r; save ("3_dynamics_and_bass.wav", r.render (14.0, e));
    }
    // 4. Microtonal: the piece in 19-EDO, then in just intonation (Scala), then Bohlen-Pierce.
    { Rig r; r.set (ids::edoSteps, 19); save ("4a_piece_19edo.wav", r.render (13.0, piece (0))); }
    { Rig r; r.p.loadTuningText ("ji.scl", "! ji.scl\n5-limit JI\n 12\n!\n16/15\n9/8\n6/5\n5/4\n4/3\n45/32\n3/2\n8/5\n5/3\n9/5\n15/8\n2/1\n");
      r.set (ids::refKey, 60); r.set (ids::refHz, 261.6256f); save ("4b_piece_just.wav", r.render (13.0, piece (0))); }
    // 5. Character: honky-tonk (Age 100), bell piano (stiffness 600), dark felt.
    { Rig r; r.set (ids::age, 100); r.set (ids::unison, 80); save ("5a_piece_age100.wav", r.render (13.0, piece (0))); }
    { Rig r; r.set (ids::stiffness, 600); r.set (ids::reverb, 50); save ("5b_piece_bells.wav", r.render (13.0, piece (0))); }
    { Rig r; r.set (ids::hardness, 10); r.set (ids::tone, -40); r.set (ids::mechanics, 70); r.set (ids::knock, 70); r.set (ids::reverb, 10);
      save ("5c_piece_felt.wav", r.render (13.0, piece (0))); }
    // 6. Pedal bloom: staccato chord with pedal down, sympathetic strings ring on.
    {
        std::vector<Ev> e { { 0.0, cc (64, 127) }, { 0.1, on (48, 0.9f) }, { 0.1, on (55, 0.9f) }, { 0.1, on (64, 0.9f) },
                            { 0.25, off (48) }, { 0.25, off (55) }, { 0.25, off (64) }, { 5.0, cc (64, 0) } };
        Rig r; r.set (ids::resonance, 90); save ("6_pedal_resonance.wav", r.render (6.5, e));
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::String wavDir, snap;
    bool doBench = false;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (a == "--wav" && i + 1 < argc) wavDir = argv[++i];
        else if (a == "--snapshot" && i + 1 < argc) snap = argv[++i];
        else if (a == "--bench") doBench = true;
    }
    testTuningMaths();
    testPitch();
    testLifeAndDampers();
    testState();
    if (doBench) bench();
    if (wavDir.isNotEmpty()) demos (juce::File (wavDir));
    if (snap.isNotEmpty())
    {
        Rig r;
        r.render (0.3, { { 0.0, on (60, 0.8f) }, { 0.0, on (64, 0.7f) } });
        std::unique_ptr<juce::AudioProcessorEditor> ed (r.p.createEditor());
        ed->setVisible (true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
        juce::File f (snap);
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
    }
    std::cout << checks - failures << " / " << checks << " checks passed" << std::endl;
    return failures;
}
