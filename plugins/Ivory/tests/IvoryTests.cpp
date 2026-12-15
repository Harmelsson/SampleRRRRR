// Ivory — headless checks. Drives the real IvoryProcessor (MIDI in, audio out) and measures what comes out:
// tuning maths (Equal, Scala + kbm, .tun, hand-set keys), pitch of rendered notes, inharmonicity, live retuning
// of held notes, Life (identical vs varied strikes), dampers / pedal / damperless treble, level safety, CPU.
//   IvoryTests                     run all checks (exit code = number of failures)
//   IvoryTests --wav dir           also write demo renders (WAV)
//   IvoryTests --snapshot x.png    also render the editor to a PNG (xvfb-run on Linux)
//   IvoryTests --bench             print CPU use
//   IvoryTests --probe dir         single dry notes (3 registers, 2 velocities, 4 types) + repeats, for spectrograms
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <iostream>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"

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
    void serviceBoard() { p.serviceMessageThread(); }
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

// ---- soundboard convolver ------------------------------------------------------------------------------
static void testBoard()
{
    const auto ir = makeBoardIr (modelSpec (0), 1, kSr);
    BoardConvolver c;
    c.prepare ((int) std::ceil (0.45 * kSr / BoardConvolver::B) + 2);
    c.setNow (c.build (ir));
    const int n = (int) ir.L.size() + 1000;
    std::vector<float> inL ((size_t) n, 0.0f), inR ((size_t) n, 0.0f), oL ((size_t) n), oR ((size_t) n);
    inL[37] = 1.0f; inR[37] = 1.0f;
    for (int pos = 0; pos < n; pos += 100) c.process (inL.data() + pos, inR.data() + pos, oL.data() + pos, oR.data() + pos, std::min (100, n - pos));
    double err = 0, ref = 0;
    for (size_t i = 0; i < ir.L.size(); ++i) { err = std::max (err, (double) std::abs (oL[i + 37] - ir.L[i])); ref = std::max (ref, (double) std::abs (ir.L[i])); }
    info ("board convolver max error " + juce::String (err / ref, 7) + " of peak, IR " + juce::String ((int) ir.L.size()) + " taps");
    check (err < 1e-4 * ref, "soundboard convolution = the impulse response (zero latency, exact)");
    double e = 0; for (float x : oL) e += (double) x * x;
    check (std::abs (e - 1.0) < 0.3, "soundboard response has about unit energy (" + juce::String (e, 3) + ")");
    // L / R differ (natural width) but the lows agree.
    double cLR = 0, eL = 0, eR = 0;
    for (size_t i = 0; i < ir.L.size(); ++i) { cLR += ir.L[i] * ir.R[i]; eL += ir.L[i] * ir.L[i]; eR += ir.R[i] * ir.R[i]; }
    info ("board L/R correlation " + juce::String (cLR / std::sqrt (eL * eR), 3));
    check (cLR / std::sqrt (eL * eR) < 0.7, "soundboard L and R differ (stereo)");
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
    check (std::abs (hz[61] / hz[60] - std::pow (2.0, 1.0 / 19.0)) < 1e-12 && std::abs (hz[60] - 261.6255653) < 1e-6,
           "19-EDO: root key C4 keeps its pitch, one key up = 1/19 octave");
    p.edoSteps = 13; p.period = 1901.955; // Bohlen-Pierce: 13 steps per tritave
    buildTable (s, p, hz);
    check (std::abs (hz[60 + 13] / hz[60] - 3.0) < 1e-4, "Bohlen-Pierce: 13 keys up = 3/1");
    // Historical / world / calculated systems (root C4).
    auto table = [&] (int mode, std::function<void (TuningParams&)> f = {}) { TuningParams q; q.mode = mode; if (f) f (q); buildTable (s, q, hz); };
    table (JustIntonation);
    check (std::abs (hz[67] / hz[60] - 1.5) < 1e-12 && std::abs (hz[64] / hz[60] - 1.25) < 1e-12, "Just intonation: 3/2 and 5/4");
    table (Pythagorean);
    check (std::abs (cents (hz[67], hz[60]) - 701.955) < 1e-6, "Pythagorean fifth 701.955 c");
    table (Meantone);
    check (std::abs (cents (hz[64], hz[60]) - 386.31) < 0.05, "1/4-comma meantone: pure major third");
    table (HarmonicSeries);
    check (std::abs (hz[61] / hz[60] - 9.0 / 8.0) < 1e-12 && std::abs (hz[68] / hz[60] - 2.0) < 1e-12, "Harmonic series from 8: 9/8 ... octave after 8 keys");
    table (SubharmonicSeries);
    check (std::abs (hz[61] / hz[60] - 16.0 / 15.0) < 1e-12, "Subharmonic series: 16/15");
    table (GeneratorMos, [] (TuningParams& q) { q.edoSteps = 7; q.generator = 701.955; });
    check (std::abs (cents (hz[64], hz[60]) - 701.955) < 1e-6 || std::abs (cents (hz[61], hz[60]) - 203.91) < 0.01, "Generator stack: 7 fifths = Pythagorean diatonic");
    table (Slendro);
    check (std::abs (hz[65] / hz[60] - 2.0) < 1e-12, "Slendro: 5 keys per octave");
    table (Pelog, [] (TuningParams& q) { q.layout = 1; });
    check (hz[61] <= 0.0 && std::abs (cents (hz[62], hz[60]) - 120.0) < 1e-9 && std::abs (hz[72] / hz[60] - 2.0) < 1e-12,
           "White-keys layout: black keys silent, white keys step through the 7 notes");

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
        const double want = 261.6255653 * std::pow (2.0, 1.0 / 19.0);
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
        check (db (peak (b)) < -0.9, "ff chord below the ceiling");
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
    check (std::abs (r2.p.uiHz[65].load() / r2.p.uiHz[64].load() - 1.2) < 1e-4, "state: scale active after load (5/4 -> 3/2)");
}

// ---- v0.2: noises, width, resonance, piano #, models, presets, timbre tuning -------------------------------
static double peakIn (const std::vector<float>& x, double t0, double t1)
{
    float m = 0; for (size_t i = (size_t) (t0 * kSr); i < std::min (x.size(), (size_t) (t1 * kSr)); ++i) m = std::max (m, std::abs (x[i])); return m;
}
static std::vector<float> diff (const std::vector<float>& a, const std::vector<float>& b)
{
    std::vector<float> d (a.size()); for (size_t i = 0; i < a.size(); ++i) d[i] = a[i] - b[i]; return d;
}

static void testV02()
{
    // 1. Release noise ("release hitback"): no jump at the release, and the noise itself far below the note.
    auto relRender = [] (float rel) { Rig r; r.set (ids::life, 0); r.set (ids::reverb, 0); r.set (ids::release, rel);
                                      return r.render (1.4, { { 0.0, on (60, 0.7f) }, { 1.0, off (60) } }).first; };
    const auto r0 = relRender (0), rDef = relRender (defaults::release), r100 = relRender (100);
    const double attack = peakIn (rDef, 0.0, 0.2);
    info ("release: note attack " + juce::String (db (attack), 1) + " dBFS, just before release " + juce::String (db (peakIn (rDef, 0.9, 1.0)), 1)
          + ", after " + juce::String (db (peakIn (rDef, 1.0, 1.08)), 1));
    check (peakIn (rDef, 1.0, 1.08) <= peakIn (rDef, 0.9, 1.0) * 1.05, "default: no loud hit when a key is released");
    const double nDef = db (peakIn (diff (rDef, r0), 1.0, 1.2) / attack), n100 = db (peakIn (diff (r100, r0), 1.0, 1.2) / attack);
    info ("release noise vs attack: default " + juce::String (nDef, 1) + " dB, 100 % " + juce::String (n100, 1) + " dB");
    check (nDef < -35.0 && nDef > -80.0, "default release noise quiet but present");
    check (n100 < -18.0, "release noise at 100 % still well under the note");
    // Knock.
    auto knockRender = [] (float k) { Rig r; r.set (ids::life, 0); r.set (ids::reverb, 0); r.set (ids::knock, k); return r.render (0.4, { { 0.0, on (72, 0.8f) } }).first; };
    const auto k0 = knockRender (0), kDef = knockRender (defaults::knock), k100 = knockRender (100);
    const double kd = db (peakIn (diff (kDef, k0), 0, 0.1) / peakIn (k0, 0, 0.3)), k1 = db (peakIn (diff (k100, k0), 0, 0.1) / peakIn (k0, 0, 0.3));
    info ("knock vs note: default " + juce::String (kd, 1) + " dB, 100 % " + juce::String (k1, 1) + " dB");
    check (kd < -14.0 && kd > -50.0 && k1 < -6.0, "knock audible but under the note");

    // 2. Width.
    auto corr = [] (const std::pair<std::vector<float>, std::vector<float>>& lr)
    {
        double a = 0, b = 0, c = 0;
        for (size_t i = (size_t) (0.1 * kSr); i < lr.first.size(); ++i) { a += lr.first[i] * lr.second[i]; b += lr.first[i] * lr.first[i]; c += lr.second[i] * lr.second[i]; }
        return a / std::sqrt (b * c + 1e-30);
    };
    std::vector<Ev> chord { { 0.0, on (36, 0.7f) }, { 0.0, on (55, 0.6f) }, { 0.0, on (64, 0.6f) }, { 0.0, on (84, 0.6f) } };
    double cw[3];
    const float widths[3] = { 0, 60, 100 };
    for (int i = 0; i < 3; ++i) { Rig r; r.set (ids::width, widths[i]); r.set (ids::reverb, 0); cw[i] = corr (r.render (1.5, chord)); }
    info ("L/R correlation: width 0 " + juce::String (cw[0], 3) + ", 60 " + juce::String (cw[1], 3) + ", 100 " + juce::String (cw[2], 3));
    check (cw[0] > 0.999, "Width 0 = mono");
    check (cw[2] < 0.55 && cw[1] < 0.8, "Width 60 / 100 = clearly stereo");

    // 3. Resonance: staccato chord with the pedal down, the halo afterwards.
    auto resRender = [] (float res) {
        Rig r; r.set (ids::resonance, res); r.set (ids::reverb, 0); r.set (ids::life, 0);
        return r.render (3.0, { { 0.0, cc (64, 127) }, { 0.01, on (48, 0.9f) }, { 0.01, on (55, 0.9f) }, { 0.01, on (64, 0.9f) } }).first; };
    const auto res0 = resRender (0), res100 = resRender (100), resDef = resRender (defaults::resonance);
    const double gain100 = db (rms (res100, 1.0, 3.0) / rms (res0, 1.0, 3.0)), gainDef = db (rms (resDef, 1.0, 3.0) / rms (res0, 1.0, 3.0));
    info ("resonance halo with pedal: default +" + juce::String (gainDef, 1) + " dB, 100 % +" + juce::String (gain100, 1) + " dB");
    check (gain100 > 4.0, "Resonance 100 clearly audible with the pedal");
    check (gainDef > 1.0, "Resonance default audible");

    // 4. PIANO # is audible even on a brand-new piano (Age 0).
    auto seedRender = [] (int seed) { Rig r; r.set (ids::life, 0); r.set (ids::age, 0); r.set (ids::seed, (float) seed); r.serviceBoard();
                                      return r.render (1.2, { { 0.0, on (57, 0.7f) } }).first; };
    const auto s1 = seedRender (1), s2 = seedRender (2);
    const double sd = db (rms (diff (s1, s2), 0.0, 1.2) / rms (s1, 0.0, 1.2));
    info ("PIANO # 1 vs 2 (Age 0): difference " + juce::String (sd, 1) + " dB re the note");
    check (sd > -6.0, "PIANO # changes the sound clearly");

    // 5. Every piano type: right pitch, sane level, no NaN, each different from the grand.
    std::vector<float> grandC4;
    for (int mi = 0; mi < (int) models().size(); ++mi)
    {
        Rig r; r.set (ids::model, (float) mi); r.set (ids::life, 0); r.set (ids::reverb, 0); r.serviceBoard();
        auto [L, R] = r.render (2.4, { { 0.0, on (36, 0.6f) }, { 0.8, on (60, 0.6f) }, { 1.6, on (84, 0.6f) } });
        const double pk = std::max (db (peakIn (L, 0, 2.4)), db (peakIn (R, 0, 2.4)));
        const auto sp = spectrum (L, 1.0, 15);
        const double f = peakHz (sp, 15, 240, 285);
        const double cen = centroid (spectrum (L, 0.82, 13), 13);
        info (juce::String (models()[(size_t) mi].name).paddedRight (' ', 16) + " peak " + juce::String (pk, 1) + " dBFS, C4 at " + juce::String (f, 2)
              + " Hz, centroid " + juce::String (cen, 0) + " Hz");
        check (finite (L) && finite (R), juce::String (models()[(size_t) mi].name) + ": no NaN");
        check (pk > -30.0 && pk < -3.0, juce::String (models()[(size_t) mi].name) + ": level " + juce::String (pk, 1) + " dBFS");
        if (models()[(size_t) mi].extra != Extra::Prepared)
            check (std::abs (cents (f, 261.6256)) < 8.0, juce::String (models()[(size_t) mi].name) + ": C4 pitch (" + juce::String (f, 2) + ")");
        if (mi == 0) grandC4 = L;
        else { info ("  difference from the grand " + juce::String (db (rms (diff (L, grandC4), 0.0, 2.4) / rms (grandC4, 0.0, 2.4)), 1) + " dB");
               check (db (rms (diff (L, grandC4), 0.0, 2.4) / rms (grandC4, 0.0, 2.4)) > -6.0, juce::String (models()[(size_t) mi].name) + " sounds different from the grand"); }
    }

    // 6. Switching piano type while a chord rings: no NaN, no click.
    {
        Rig r;
        auto [L, R] = r.render (2.0, { { 0.0, on (48, 0.7f) }, { 0.0, on (60, 0.7f) }, { 0.0, on (67, 0.7f) } },
                                [&r] (double t) { if (t >= 0.8 && t < 0.81) { r.set (ids::model, 6); r.serviceBoard(); } });
        float jump = 0; for (size_t i = (size_t) (0.79 * kSr); i < (size_t) (1.0 * kSr); ++i) jump = std::max (jump, std::abs (L[i] - L[i - 1]));
        float jumpBefore = 0; for (size_t i = (size_t) (0.5 * kSr); i < (size_t) (0.79 * kSr); ++i) jumpBefore = std::max (jumpBefore, std::abs (L[i] - L[i - 1]));
        check (finite (L) && jump < 4.0f * jumpBefore + 1e-3f, "piano type switch on ringing notes: no click");
    }

    // 7. Presets: every factory preset plays cleanly, keeps the tuning; user preset round trip.
    for (int i = 0; i < (int) factoryPresets().size(); ++i)
    {
        Rig r; r.set (ids::edoSteps, 19);
        r.p.applyFactoryPreset (i); r.serviceBoard();
        auto [L, R] = r.render (1.5, { { 0.0, cc (64, 127) }, { 0.0, on (40, 0.9f) }, { 0.0, on (60, 0.9f) }, { 0.0, on (64, 0.8f) }, { 0.0, on (79, 0.8f) } });
        const double pk = db (std::max (peakIn (L, 0, 1.5), peakIn (R, 0, 1.5)));
        info ("preset " + juce::String (factoryPresets()[(size_t) i].name).paddedRight (' ', 34) + " ff chord peak " + juce::String (pk, 1) + " dBFS");
        check (finite (L) && pk < -0.9 && pk > -30.0, "preset '" + juce::String (factoryPresets()[(size_t) i].name) + "' level OK");
        check ((int) r.p.value (ids::edoSteps) == 19, "preset keeps the tuning");
    }
    {
        Rig r;
        r.p.applyFactoryPreset (5);
        r.set (ids::hardness, 61.5f);
        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("ivory_test.ivorypreset");
        check (r.p.saveUserPreset (f), "user preset saved");
        Rig r2;
        check (r2.p.loadUserPreset (f) && std::abs (r2.p.value (ids::hardness) - 61.5f) < 0.01f && (int) r2.p.value (ids::model) == 2,
               "user preset loads back");
        f.deleteFile();
    }

    // 8. Tuning that fits the timbre (Sethares).
    {
        TuningSource ts;
        computeTimbreScale (modelSpec (0), 0.0, 12, ts);
        juce::String notes; for (int i = 0; i < ts.timbreCount; ++i) notes << juce::String (ts.timbreCents[(size_t) i], 0) << " ";
        info ("timbre scale, harmonic strings: " + notes + "/ period " + juce::String (ts.timbrePeriod, 0));
        auto has = [&] (double c) { for (int i = 0; i < ts.timbreCount; ++i) if (std::abs (ts.timbreCents[(size_t) i] - c) < 6.0) return true; return false; };
        check (has (702) && has (498) && has (386) && std::abs (ts.timbrePeriod - 1200.0) < 4.0, "harmonic timbre -> just fifth, fourth, third, pure octave");
        TuningSource tb;
        computeTimbreScale (modelSpec (8), 1.0, 12, tb);
        juce::String nb; for (int i = 0; i < tb.timbreCount; ++i) nb << juce::String (tb.timbreCents[(size_t) i], 0) << " ";
        info ("timbre scale, glass bars: " + nb + "/ period " + juce::String (tb.timbrePeriod, 0));
        check (tb.timbreCount >= 3, "bar timbre gives its own scale");
        Rig r; r.set (ids::tuneMode, TimbreMatched); r.p.serviceMessageThread(); r.render (0.05, {});
        check (r.p.uiHz[60].load() > 0.0f && std::abs (r.p.uiHz[60].load() - 261.6256f) < 0.01f, "timbre-matched tuning active, root keeps its pitch");
    }
}

// ==== v0.3: MOTION (tape / chorus / tremolo), long hall, tuning export ====================================
static void testV03()
{
    // 1. At 0 the motion effects are bit-exactly out of the way, also after having been used.
    std::vector<Ev> piece { { 2.0, on (48, 0.6f) }, { 2.0, on (64, 0.5f) }, { 2.3, on (72, 0.7f) }, { 3.0, off (72) } };
    std::vector<float> plainL;
    { Rig r; plainL = r.render (4.0, piece).first; }
    {
        Rig r;
        r.set (ids::tape, 90); r.set (ids::chorus, 90); r.set (ids::tremolo, 90);
        auto [L, R] = r.render (4.0, piece, [&] (double t) { if (t >= 0.4 && t < 0.45) { r.set (ids::tape, 0); r.set (ids::chorus, 0); r.set (ids::tremolo, 0); } });
        double maxDiff = 0;
        for (size_t i = (size_t) (2.0 * kSr); i < L.size(); ++i) maxDiff = std::max (maxDiff, (double) std::abs (L[i] - plainL[i]));
        check (maxDiff == 0.0, "motion knobs back at 0: output bit-identical to never having used them (diff " + juce::String (maxDiff) + ")");
    }

    // 2. TAPE: the pitch wobbles; gentle at 30, seasick at 100. (Pitch of a long glass-bar note in 0.17 s windows.)
    auto wobble = [] (float tape)
    {
        Rig r; r.lab(); r.set (ids::model, 8); r.set (ids::sustain, 100); r.set (ids::tape, tape); r.serviceBoard();
        r.render (3.0, {}); // the tape gets up to speed (the wobble depth ramps in, no pitch jump)
        const auto L = r.render (4.0, { { 0.0, on (81, 0.8f) } }).first;
        double lo = 1e9, hi = -1e9;
        for (double t = 0.2; t < 3.6; t += 0.1)
        {
            const double f = peakHz (spectrum (L, t, 13), 13, 800.0, 1000.0);
            const double c = cents (f, 880.0);
            lo = std::min (lo, c); hi = std::max (hi, c);
        }
        return hi - lo;
    };
    const double w0 = wobble (0), w30 = wobble (30), w100 = wobble (100);
    info ("tape pitch swing: 0 % " + juce::String (w0, 2) + " c, 30 % " + juce::String (w30, 2) + " c, 100 % " + juce::String (w100, 2) + " c");
    check (w0 < 0.5, "tape 0: steady pitch");
    check (w30 > 1.0 && w30 < 12.0, "tape 30: gentle drift");
    check (w100 > 20.0 && w100 < 100.0, "tape 100: seasick wobble");

    // 3. Knob jumps on a ringing note: no clicks (largest sample step stays near the note's own).
    for (const char* id : { ids::tape, ids::chorus, ids::tremolo })
    {
        Rig r; r.set (ids::life, 0);
        auto [L, R] = r.render (2.0, { { 0.0, on (60, 0.8f) }, { 0.0, on (67, 0.7f) } },
                                [&] (double t) { if (t >= 0.6 && t < 0.61) r.set (id, 100); if (t >= 1.3 && t < 1.31) r.set (id, 0); });
        float before = 0, during = 0;
        for (size_t i = (size_t) (0.3 * kSr); i < (size_t) (0.6 * kSr); ++i) before = std::max (before, std::abs (L[i] - L[i - 1]));
        for (size_t i = (size_t) (0.6 * kSr); i < (size_t) (2.0 * kSr); ++i) during = std::max ({ during, std::abs (L[i] - L[i - 1]), std::abs (R[i] - R[i - 1]) });
        check (finite (L) && finite (R) && during < 2.5f * before + 1e-4f, juce::String (id) + " 0 -> 100 -> 0 on ringing notes: no click (step "
                                                                   + juce::String (during / before, 2) + "x)");
        check (peakIn (L, 0, 2.0) < 0.9f && peakIn (R, 0, 2.0) < 0.9f, juce::String (id) + " 100: level safe");
    }

    // 4. TREMOLO: left and right swing in opposite directions (4.5 Hz without a host tempo).
    {
        Rig r; r.lab(); r.set (ids::width, 0); r.set (ids::tremolo, 100);
        auto [L, R] = r.render (2.5, { { 0.0, on (69, 0.8f) } });
        std::vector<double> eL, eR;
        for (double t = 0.5; t < 2.4; t += 0.01) { eL.push_back (rms (L, t, t + 0.01)); eR.push_back (rms (R, t, t + 0.01)); }
        // Pan position per 10 ms window: -1 = all left, +1 = all right (the note's own decay cancels out).
        double lo = 1, hi = -1;
        int crossings = 0;
        for (size_t i = 0; i < eL.size(); ++i)
        {
            const double pan = (eR[i] - eL[i]) / (eL[i] + eR[i] + 1e-12);
            lo = std::min (lo, pan); hi = std::max (hi, pan);
            if (i > 0) crossings += ((eL[i] - eR[i]) > 0) != ((eL[i - 1] - eR[i - 1]) > 0);
        }
        const double hz = crossings / 2.0 / 1.9;
        info ("tremolo: pan swings " + juce::String (lo, 2) + " .. " + juce::String (hi, 2) + ", rate " + juce::String (hz, 2) + " Hz");
        check (hi - lo > 1.5, "tremolo pans left / right");
        check (hz > 3.8 && hz < 5.2, "tremolo rate ~4.5 Hz without host tempo");
    }

    // 5. CHORUS widens a mono piano (width 0): left / right decorrelate.
    {
        auto corrLR = [] (float ch)
        {
            Rig r; r.lab(); r.set (ids::width, 0); r.set (ids::chorus, ch);
            auto [L, R] = r.render (2.0, { { 0.0, on (60, 0.7f) }, { 0.0, on (64, 0.7f) }, { 0.0, on (67, 0.7f) } });
            double a = 0, b = 0, c = 0;
            for (size_t i = (size_t) (0.5 * kSr); i < L.size(); ++i) { a += L[i] * R[i]; b += L[i] * L[i]; c += R[i] * R[i]; }
            return a / std::sqrt (b * c + 1e-30);
        };
        const double c0 = corrLR (0), c100 = corrLR (100);
        info ("chorus: L/R correlation " + juce::String (c0, 3) + " (off) -> " + juce::String (c100, 3) + " (100)");
        check (c0 > 0.98 && c100 < c0 - 0.15, "chorus widens");
    }

    // 6. ROOM 100 = a long hall (v0.3), the default room unchanged in character.
    {
        auto tail = [] (float roomPct)
        {
            Rig r; r.set (ids::reverb, 100); r.set (ids::room, roomPct); r.set (ids::life, 0);
            auto [L, R] = r.render (6.0, { { 0.0, on (60, 0.9f) }, { 0.3, off (60) } });
            return db (rms (L, 3.5, 4.0) / rms (L, 0.0, 0.3));
        };
        const double t45 = tail (45), t100 = tail (100);
        info ("reverb tail at 3.5 s vs note: room 45 " + juce::String (t45, 1) + " dB, room 100 " + juce::String (t100, 1) + " dB");
        check (t100 > t45 + 20.0 && t100 > -50.0, "room 100 rings like a long hall");
    }

    // 7. EXPORT: the .tun brings back every key exactly (hand-set keys included); the .scl the same scale.
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("ivory_export_test");
        dir.deleteRecursively(); dir.createDirectory();
        Rig a; a.set (ids::tuneMode, (float) GeneratorMos); a.set (ids::edoSteps, 7); a.set (ids::generator, 720.0f);
        a.p.setKeyHz (62, 301.5);
        a.render (0.05, {});
        const auto msg = a.p.exportTuning (dir.getChildFile ("found.scl"));
        info ("export: " + msg);
        check (dir.getChildFile ("found.scl").existsAsFile() && dir.getChildFile ("found.tun").existsAsFile(), "export writes .scl + .tun");
        Rig b; check (b.p.loadTuningFile (dir.getChildFile ("found.tun")).isEmpty(), "exported .tun loads");
        b.render (0.05, {});
        double worst = 0;
        for (int k = 0; k < 128; ++k)
            if (a.p.uiHz[(size_t) k].load() > 0.0f) worst = std::max (worst, std::abs (cents (b.p.uiHz[(size_t) k].load(), a.p.uiHz[(size_t) k].load())));
        check (worst < 0.01, "exported .tun = the same tuning on every key (worst " + juce::String (worst, 4) + " c)");
        Rig c; check (c.p.loadTuningFile (dir.getChildFile ("found.scl")).isEmpty(), "exported .scl loads");
        c.render (0.05, {});
        double worstS = 0;
        for (int k = 40; k < 90; ++k)
            if (k != 62) worstS = std::max (worstS, std::abs (cents (c.p.uiHz[(size_t) k].load(), a.p.uiHz[(size_t) k].load())));
        check (worstS < 0.01, "exported .scl = the same scale (worst " + juce::String (worstS, 4) + " c)");
        dir.deleteRecursively();
    }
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
    // v0.2: every factory preset plays the same piece (01_... 18_...).
    const auto& fp = ivory::factoryPresets();
    for (size_t i = 0; i < fp.size(); ++i)
    {
        Rig r; r.p.applyFactoryPreset ((int) i); r.serviceBoard();
        auto name = juce::String (i + 1).paddedLeft ('0', 2) + "_" + juce::String (fp[i].name).retainCharacters (
                        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ").replaceCharacter (' ', '_') + ".wav";
        save (name.toRawUTF8(), r.render (13.0, piece (0)));
    }
    // Calculated tunings.
    { Rig r; r.p.applyFactoryPreset (13); r.set (ids::tuneMode, (float) TimbreMatched); r.serviceBoard();
      save ("t1_glass_piano_timbre_matched_tuning.wav", r.render (13.0, piece (0))); }
    { Rig r; r.set (ids::tuneMode, (float) GeneratorMos); r.set (ids::edoSteps, 7); r.set (ids::generator, 720.0f); r.serviceBoard();
      save ("t2_grand_generator_720c_7notes.wav", r.render (13.0, piece (0))); }
    { Rig r; r.set (ids::tuneMode, (float) HarmonicSeries); r.set (ids::harmonic, 8); r.set (ids::layout, 1); r.set (ids::stiffness, 0); r.serviceBoard();
      save ("t3_harmonic_series_white_keys.wav", r.render (13.0, piece (0))); }
    // Release noise at default vs 100 (the v0.1 "hitback" complaint).
    auto stacc = [] { std::vector<Ev> e; for (int i = 0; i < 6; ++i) { e.push_back ({ i * 0.7, on (60 + 2 * i, 0.7f) }); e.push_back ({ i * 0.7 + 0.35, off (60 + 2 * i) }); } return e; };
    { Rig r; save ("r1_release_default.wav", r.render (5.0, stacc())); }
    { Rig r; r.set (ids::release, 100); save ("r2_release_100.wav", r.render (5.0, stacc())); }
}


/// Single notes for analysis (spectrograms): dry (no reverb) grand, three registers, three velocities, repeats.
static void probes (const juce::File& dir)
{
    dir.createDirectory();
    auto save = [&] (const juce::String& name, std::pair<std::vector<float>, std::vector<float>> lr) { writeWav (dir.getChildFile (name), lr.first, lr.second); };
    for (int model : { 0, 1, 2, 4 })
        for (int key : { 36, 60, 84 })
            for (float vel : { 0.3f, 0.8f })
            {
                Rig r; r.set (ids::model, (float) model); r.set (ids::reverb, 0); r.serviceBoard();
                save ("n_m" + juce::String (model) + "_k" + juce::String (key) + "_v" + juce::String ((int) (vel * 100)) + ".wav",
                      r.render (5.0, { { 0.05, on (key, vel) }, { 3.5, off (key) } }));
            }
    { Rig r; r.set (ids::reverb, 0); std::vector<Ev> e; for (int i = 0; i < 6; ++i) { e.push_back ({ 0.05 + i * 0.6, on (60, 0.7f) }); e.push_back ({ 0.05 + i * 0.6 + 0.5, off (60) }); }
      save ("rep_c4.wav", r.render (4.0, e)); }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::String wavDir, snap, probeDir;
    bool doBench = false;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (a == "--wav" && i + 1 < argc) wavDir = argv[++i];
        else if (a == "--snapshot" && i + 1 < argc) snap = argv[++i];
        else if (a == "--bench") doBench = true;
        else if (a == "--probe" && i + 1 < argc) probeDir = argv[++i];
    }
    testBoard();
    testTuningMaths();
    testPitch();
    testLifeAndDampers();
    testState();
    testV02();
    testV03();
    if (doBench) bench();
    if (wavDir.isNotEmpty()) demos (juce::File (wavDir));
    if (probeDir.isNotEmpty()) probes (juce::File (probeDir));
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
