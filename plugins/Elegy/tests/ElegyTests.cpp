// Elegy — headless checks. Drives the real ElegyProcessor (MIDI in, audio out) and measures what comes out:
// tuning maths (copied from Ivory), the hammer simulation (contact times, velocity -> brightness), coupled strings
// (two-stage decay, beating), phantom partials, pitch + inharmonicity, live changes on held notes, dampers / pedal,
// soundboard + microphones, the hall (decay time, stability, shimmer), presets, level safety, CPU.
//   ElegyTests                     run all checks (exit code = number of failures)
//   ElegyTests --wav dir           also write demo renders (WAV)
//   ElegyTests --snapshot x.png    also render the editor to a PNG (xvfb-run on Linux)
//   ElegyTests --bench             print CPU use
//   ElegyTests --probe dir         single dry notes (registers x velocities x characters), for spectrograms
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <iostream>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"

using namespace elegy;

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
    ElegyProcessor p;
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
    /// "Clean lab piano": no randomness, no stretch, no hall, no noises, no bloom (for exact measurements).
    void lab()
    {
        set (ids::life, 0); set (ids::stretch, 0); set (ids::reverb, 0);
        set (ids::hammerNoise, 0); set (ids::mechanics, 0); set (ids::bloom, 0);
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


// ---- soundboard ------------------------------------------------------------------------------------------
static void testBoard()
{
    const auto set = makeBoardSet (characterSpec (0), 1, 0, kSr);
    TrueStereoConvolver c;
    c.prepare ((int) std::ceil (0.65 * kSr / TrueStereoConvolver::B) + 2);
    c.setNow (c.build (set));
    const int len = (int) set.ir[0][0].size();
    const int n = len + 1000;
    std::vector<float> in0 ((size_t) n, 0.0f), in1 ((size_t) n, 0.0f), oL ((size_t) n), oR ((size_t) n);
    in1[37] = 1.0f; // treble end only
    for (int pos = 0; pos < n; pos += 100) c.process (in0.data() + pos, in1.data() + pos, oL.data() + pos, oR.data() + pos, std::min (100, n - pos));
    double err = 0, ref = 0;
    for (int i = 0; i < len; ++i)
    {
        err = std::max ({ err, (double) std::abs (oL[(size_t) i + 37] - set.ir[1][0][(size_t) i]), (double) std::abs (oR[(size_t) i + 37] - set.ir[1][1][(size_t) i]) });
        ref = std::max (ref, (double) std::abs (set.ir[1][0][(size_t) i]));
    }
    info ("true-stereo board convolver max error " + juce::String (err / ref, 7) + " of peak, IR " + juce::String (len) + " taps");
    check (err < 1e-4 * ref, "soundboard convolution = the impulse responses (zero latency, exact, true stereo)");
    auto energy = [] (const std::vector<float>& x) { double e = 0; for (float v : x) e += (double) v * v; return e; };
    // Player view: the bass end is louder in the left microphone, the treble end in the right.
    const double bL = energy (set.ir[0][0]), bR = energy (set.ir[0][1]), tL = energy (set.ir[1][0]), tR = energy (set.ir[1][1]);
    info ("board energies bass L/R " + juce::String (db (std::sqrt (bL / bR)), 1) + " dB, treble L/R " + juce::String (db (std::sqrt (tL / tR)), 1) + " dB");
    check (bL > 1.5 * bR && tR > 1.5 * tL, "Player mics: bass left, treble right");
    const auto aud = makeBoardSet (characterSpec (0), 1, 2, kSr);
    check (energy (aud.ir[0][1]) > energy (aud.ir[0][0]), "Audience mics: mirrored (bass right)");
    // Low frequencies: both ends and both mics see the same body (solid, mono-compatible bass).
    auto lowCorr = [] (const std::vector<float>& a, const std::vector<float>& b)
    {
        std::vector<float> la (a.size()), lb (b.size());
        float sa = 0, sb = 0; const float k = 1.0f - std::exp (-6.2831853f * 150.0f / (float) kSr);
        for (size_t i = 0; i < a.size(); ++i) { sa += k * (a[i] - sa); sb += k * (b[i] - sb); sa += 0; la[i] = sa; lb[i] = sb; }
        double c = 0, ea = 0, eb = 0; for (size_t i = 0; i < a.size(); ++i) { c += la[i] * lb[i]; ea += la[i] * la[i]; eb += lb[i] * lb[i]; }
        return c / std::sqrt (ea * eb + 1e-30);
    };
    auto corr = [] (const std::vector<float>& a, const std::vector<float>& b)
    { double c = 0, ea = 0, eb = 0; for (size_t i = 0; i < a.size(); ++i) { c += a[i] * b[i]; ea += a[i] * a[i]; eb += b[i] * b[i]; } return c / std::sqrt (ea * eb); };
    const double lc = lowCorr (set.ir[0][0], set.ir[1][1]), fc = corr (set.ir[0][0], set.ir[1][1]);
    info ("bass-end-L vs treble-end-R correlation: below 150 Hz " + juce::String (lc, 2) + ", full band " + juce::String (fc, 2));
    check (lc > 0.4 && fc < 0.5, "board: lows shared, highs decorrelated (natural width)");
}

// ---- hammer, strings ----------------------------------------------------------------------------------
static void testHammer()
{
    const auto& c = characterSpec (0);
    std::array<float, 4096> F {};
    std::array<double, 128> mag {};
    auto contact = [&] (double f0, double v, double hard) {
        const auto s = makeString (f0, c, 1.0, hard);
        const int n = simulateBlow (s, v, kSr * 4, 60, [] (int) { return 1.0; }, (double) s.nStrings, F, mag);
        float pk = 0; for (int i = 0; i < n; ++i) pk = std::max (pk, F[(size_t) i]);
        int a = -1, b = -1; for (int i = 0; i < n; ++i) if (F[(size_t) i] > 0.01f * pk) { if (a < 0) a = i; b = i; }
        return std::make_pair ((b - a + 1) / (kSr * 4), (double) pk);
    };
    const auto a0 = contact (27.5, 2.0, 0.5), c4 = contact (261.63, 2.0, 0.5), c7 = contact (2093.0, 2.0, 0.5);
    info ("contact at 2 m/s: A0 " + juce::String (a0.first * 1000, 2) + " ms, C4 " + juce::String (c4.first * 1000, 2) + " ms, C7 "
          + juce::String (c7.first * 1000, 2) + " ms (Askenfelt & Jansson: ~4 / ~2 / <1 ms)");
    check (a0.first > 2.0e-3 && a0.first < 6.5e-3, "bass contact a few ms");
    check (c4.first > 0.9e-3 && c4.first < 3.2e-3, "middle contact ~2 ms");
    check (c7.first < 1.2e-3, "treble contact under ~1 ms");
    const auto soft = contact (261.63, 0.5, 0.5), loud = contact (261.63, 5.0, 0.5);
    info ("C4 contact pp " + juce::String (soft.first * 1000, 2) + " ms, ff " + juce::String (loud.first * 1000, 2) + " ms; peak force "
          + juce::String (soft.second, 1) + " / " + juce::String (loud.second, 1) + " N");
    check (loud.first < soft.first * 0.85, "harder blow = shorter contact (nonlinear felt)");
    check (loud.second > 10.0 * soft.second, "harder blow = much larger force");
    const auto hard = contact (261.63, 2.0, 1.0), velvet = contact (261.63, 2.0, 0.0);
    check (hard.first < velvet.first, "hammer voicing: hard felt = shorter contact");

    // Coupled strings: gains sum to 1 (completeness); detuned strings give one fast + slower modes.
    using Cx = std::complex<double>;
    Cx d[3] = { Cx (-0.3, 0.0), Cx (-0.3, 0.12), Cx (-0.3, -0.09) }, lam[3], g[3];
    const double w[3] = { 1.0 / 3, 1.0 / 3, 1.0 / 3 };
    coupledModes (3, d, Cx (-0.35, -0.05), w, lam, g);
    Cx sum = 0; double fastest = 0, slowest = 1e9;
    for (int k = 0; k < 3; ++k) { sum += g[k]; fastest = std::max (fastest, -lam[k].real()); slowest = std::min (slowest, -lam[k].real()); }
    info ("coupled modes: decay rates " + juce::String (-lam[0].real(), 3) + " / " + juce::String (-lam[1].real(), 3) + " / " + juce::String (-lam[2].real(), 3)
          + " 1/s, gain sum " + juce::String (sum.real(), 6) + " + " + juce::String (sum.imag(), 6) + "j");
    check (std::abs (sum - Cx (1.0)) < 1e-6, "coupled strings: mode gains sum to 1");
    check (fastest > 2.0 * slowest, "coupled strings: a fast prompt mode and slow aftersound modes (Weinreich)");
    // Each eigenvalue really solves the coupled system.
    double worst = 0;
    for (int k = 0; k < 3; ++k) { Cx sres = 0; for (int i = 0; i < 3; ++i) sres += 1.0 / (lam[k] - d[i]); worst = std::max (worst, std::abs (1.0 - Cx (-0.35, -0.05) * sres)); }
    check (worst < 1e-8, "coupled strings: eigenvalues solve 1 = c sum 1/(l - d)");
}

/// Level of partial f (dB) in a window starting at t.
static double partialDb (const std::vector<float>& x, double t, double f, int order = 15)
{
    const auto sp = spectrum (x, t, order);
    const double bin = kSr / (1 << order);
    double m = 0; for (int i = (int) (f * 0.985 / bin); i <= (int) (f * 1.015 / bin) + 1 && i < (int) sp.size(); ++i) m = std::max (m, sp[(size_t) i]);
    return db (m);
}

static void testDecayAndPhantoms()
{
    {   // Two-stage decay: the C4 fundamental falls fast first, then sings on (with unison), single-rate without.
        auto slopes = [] (float unison) {
            Rig r; r.lab(); r.set (ids::unison, unison);
            auto [L, R] = r.render (9.0, { { 0.0, on (60, 0.7f) } });
            std::vector<float> m (L.size()); for (size_t i = 0; i < L.size(); ++i) m[i] = 0.5f * (L[i] + R[i]);
            const double a = partialDb (m, 0.2, 261.6), b = partialDb (m, 1.5, 261.6), c = partialDb (m, 4.5, 261.6), d = partialDb (m, 8.0, 261.6);
            return std::make_tuple ((a - b) / 1.3, (c - d) / 3.5, a);
        };
        const auto [early, late, lvl] = slopes (30);
        info ("C4 fundamental decay: early " + juce::String (early, 1) + " dB/s, late " + juce::String (late, 1) + " dB/s (Weinreich: ~8 vs <2)");
        check (early > 2.0 * late, "two-stage decay: prompt sound, then a long aftersound");
        check (late < 3.0, "the aftersound sings on (< 3 dB/s)");
    }
    {   // Register: bass rings much longer than treble.
        Rig r; r.lab();
        auto [L, R] = r.render (6.0, { { 0.0, on (33, 0.7f) }, { 0.0, on (96, 0.7f) } });
        const double bass = partialDb (L, 0.3, 55.0, 16) - partialDb (L, 5.0, 55.0, 16);
        const double treb = partialDb (L, 0.3, 2093.0) - partialDb (L, 2.0, 2093.0);
        info ("A1 fundamental falls " + juce::String (bass, 1) + " dB in 4.7 s; C7 falls " + juce::String (treb, 1) + " dB in 1.7 s");
        check (bass < 30.0 && treb > 25.0, "bass sings long, treble dies fast");
    }
    {   // Phantom partials: a loud bass note has energy at f_m + f_n between the string's own overtones only when
        // played loud (quadratic). Measure the band around the 2nd partial's sum-tone (f1+f2 ~ 3 f0 is a partial
        // itself), so use the inharmonic gap: phantom 2*f8 vs transverse partial 16 (stretched further).
        auto ratio = [] (float vel) {
            Rig r; r.lab();
            auto [L, R] = r.render (1.5, { { 0.0, on (28, vel) } }); // E1
            const auto s = makeString (41.2034, characterSpec (0), 1.0, 0.5);
            const double f8 = 41.2034 * partialRatio (8, s.B), f16 = 41.2034 * partialRatio (16, s.B);
            const double ph = partialDb (L, 0.1, 2.0 * f8, 16), tr = partialDb (L, 0.1, f16, 16);
            return std::make_tuple (ph - tr, 2.0 * f8, f16);
        };
        const auto [soft, fph, f16] = ratio (0.3f);
        const auto [loud, fph2, f162] = ratio (1.0f);
        info ("E1 phantom 2*f8 (" + juce::String (fph, 1) + " Hz) vs partial 16 (" + juce::String (f16, 1) + " Hz): soft "
              + juce::String (soft, 1) + " dB, loud " + juce::String (loud, 1) + " dB");
        check (loud > soft + 3.0, "phantom partials grow faster than the note (longitudinal, quadratic)");
    }
}

static void testLive()
{
    {   // Hammer voicing on a held note: the ringing note gets brighter (re-blown live).
        Rig r; r.lab();
        double cBefore = 0, cAfter = 0;
        auto [L, R] = r.render (2.0, { { 0.0, on (60, 0.6f) } }, [&r] (double t) { if (t >= 0.8) r.set (ids::hardness, 100); });
        cBefore = centroid (spectrum (L, 0.5, 13), 13);
        cAfter = centroid (spectrum (L, 1.4, 13), 13);
        Rig r2; r2.lab();
        auto [L2, R2] = r2.render (2.0, { { 0.0, on (60, 0.6f) } });
        const double cRef = centroid (spectrum (L2, 1.4, 13), 13);
        info ("held C4 centroid: " + juce::String (cBefore, 0) + " Hz, after VOICING 100 " + juce::String (cAfter, 0) + " Hz (untouched " + juce::String (cRef, 0) + ")");
        check (cAfter > cRef * 1.08, "VOICING reaches a held note");
        double jump = 0;
        for (size_t i = (size_t) (0.79 * kSr); i < (size_t) (1.0 * kSr); ++i) jump = std::max (jump, (double) std::abs (L[i] - L[i - 1]));
        double jumpRef = 0;
        for (size_t i = (size_t) (0.79 * kSr); i < (size_t) (1.0 * kSr); ++i) jumpRef = std::max (jumpRef, (double) std::abs (L2[i] - L2[i - 1]));
        check (jump < 2.0 * jumpRef + 1e-4, "...without a click");
    }
    {   // Sustain on a held note.
        Rig r; r.lab();
        auto [L, R] = r.render (4.0, { { 0.0, on (60, 0.6f) } }, [&r] (double t) { if (t >= 1.0) r.set (ids::sustain, 0); });
        Rig r2; r2.lab();
        auto [L2, R2] = r2.render (4.0, { { 0.0, on (60, 0.6f) } });
        info ("SUSTAIN 0 at 1 s on a held C4: level at 3 s " + juce::String (db (rms (L, 3.0, 3.5)), 1) + " dB vs untouched " + juce::String (db (rms (L2, 3.0, 3.5)), 1));
        check (db (rms (L, 3.0, 3.5)) < db (rms (L2, 3.0, 3.5)) - 6.0, "SUSTAIN reaches a held note");
    }
    {   // Character switch while ringing: no NaN, still sounding, no click.
        Rig r; r.lab();
        auto [L, R] = r.render (2.0, { { 0.0, on (48, 0.7f) }, { 0.0, on (60, 0.7f) } }, [&r] (double t) { if (t >= 0.7) r.set (ids::character, 1); if (t >= 1.2) r.set (ids::mic, 2); });
        check (finite (L) && rms (L, 1.6, 1.9) > 1e-4, "character / mic switch on ringing notes: keeps sounding");
    }
}

static void testHall()
{
    {   // DECAY = T60: a burst into the hall decays 60 dB in ~DECAY seconds (measured on the slope -5..-35 dB).
        for (float dec : { 1.5f, 4.0f })
        {
            Hall h; h.prepare (kSr);
            HallParams hp; hp.decay = dec; hp.predelayMs = 0; hp.lush = 0.3f;
            h.setParams (hp);
            const int n = (int) (kSr * (dec * 1.5 + 0.5));
            std::vector<float> in ((size_t) n, 0.0f), wl ((size_t) n), wr ((size_t) n);
            Rng rng (5);
            for (int i = 0; i < (int) (0.05 * kSr); ++i) in[(size_t) i] = rng.uni();
            for (int pos = 0; pos < n; pos += 32) h.process (in.data() + pos, in.data() + pos, wl.data() + pos, wr.data() + pos, std::min (32, n - pos));
            // energy envelope in 50 ms windows; band-limit to mids with a simple band-pass (1st-order HP+LP)
            std::vector<double> env;
            float hpf = 0, lp = 0, prev = 0;
            std::vector<float> mid (wl.size());
            for (size_t i = 0; i < wl.size(); ++i) { const float x = wl[i]; hpf = 0.95f * (hpf + x - prev); prev = x; lp += 0.15f * (hpf - lp); mid[i] = lp; }
            for (int w = 0; w + (int) (0.05 * kSr) < n; w += (int) (0.05 * kSr)) env.push_back (db (rms (mid, w / kSr, w / kSr + 0.05)));
            double peakE = -300; int pk = 0; for (size_t i = 0; i < env.size(); ++i) if (env[i] > peakE) { peakE = env[i]; pk = (int) i; }
            int a = -1, b = -1;
            for (size_t i = (size_t) pk; i < env.size(); ++i) { if (a < 0 && env[i] < peakE - 5) a = (int) i; if (b < 0 && env[i] < peakE - 30) b = (int) i; }
            const double t60 = b > a && a >= 0 ? (b - a) * 0.05 * 60.0 / 25.0 : -1.0;
            info ("hall DECAY " + juce::String (dec, 1) + " s -> measured T60 " + juce::String (t60, 2) + " s");
            check (t60 > dec * 0.7 && t60 < dec * 1.35, "hall decay matches the DECAY knob");
            check (finite (wl) && finite (wr), "hall finite");
        }
    }
    {   // L/R decorrelated, stable at extremes (shimmer 100, decay 20 s, size 100).
        Hall h; h.prepare (kSr);
        HallParams hp; hp.decay = 20.0f; hp.size = 1.0f; hp.shimmer = 1.0f; hp.lush = 1.0f; hp.tone = 1.0f;
        h.setParams (hp);
        const int n = (int) (kSr * 20);
        std::vector<float> in ((size_t) n, 0.0f), wl ((size_t) n), wr ((size_t) n);
        Rng rng (7);
        for (int i = 0; i < (int) (2.0 * kSr); ++i) in[(size_t) i] = 0.3f * rng.uni();
        for (int pos = 0; pos < n; pos += 32) h.process (in.data() + pos, in.data() + pos, wl.data() + pos, wr.data() + pos, std::min (32, n - pos));
        const double e2 = rms (wl, 2.0, 3.0), e19 = rms (wl, 18.0, 19.0);
        info ("hall extreme (20 s, shimmer 100): level 2 s " + juce::String (db (e2), 1) + " dB, 18 s " + juce::String (db (e19), 1) + " dB");
        check (finite (wl) && e19 < e2, "hall at extremes (shimmer 100, 20 s) decays, never runs away");
        double c = 0, ea = 0, eb = 0;
        for (size_t i = (size_t) (3 * kSr); i < (size_t) (5 * kSr); ++i) { c += wl[i] * wr[i]; ea += wl[i] * wl[i]; eb += wr[i] * wr[i]; }
        info ("hall L/R correlation " + juce::String (c / std::sqrt (ea * eb), 2));
        check (std::abs (c / std::sqrt (ea * eb)) < 0.5, "hall tail is wide (L/R decorrelated)");
    }
    {   // Shimmer adds energy an octave up.
        auto octaveUp = [] (float shim) {
            Hall h; h.prepare (kSr);
            HallParams hp; hp.decay = 4.0f; hp.shimmer = shim; hp.lush = 0.0f;
            h.setParams (hp);
            const int n = (int) (kSr * 4);
            std::vector<float> in ((size_t) n, 0.0f), wl ((size_t) n), wr ((size_t) n);
            for (int i = 0; i < (int) (1.0 * kSr); ++i) in[(size_t) i] = 0.2f * std::sin (6.2831853f * 440.0f * (float) i / (float) kSr);
            for (int pos = 0; pos < n; pos += 32) h.process (in.data() + pos, in.data() + pos, wl.data() + pos, wr.data() + pos, std::min (32, n - pos));
            return partialDb (wl, 2.0, 880.0) - partialDb (wl, 2.0, 440.0);
        };
        const double off = octaveUp (0.0), on = octaveUp (1.0);
        info ("shimmer: 880 Hz vs 440 Hz in the tail: off " + juce::String (off, 1) + " dB, on " + juce::String (on, 1) + " dB");
        check (on > off + 15.0, "SHIMMER grows an octave-up glow in the tail");
    }
}

static void testPresetsAndLevels()
{
    for (size_t i = 0; i < factoryPresets().size(); ++i)
    {
        Rig r;
        r.p.applyFactoryPreset ((int) i);
        r.serviceBoard();
        auto [L, R] = r.render (2.5, { { 0.0, on (48, 0.7f) }, { 0.0, on (55, 0.7f) }, { 0.0, on (60, 0.7f) }, { 0.0, on (64, 0.7f) }, { 1.5, off (48) }, { 1.5, off (55) }, { 1.5, off (60) }, { 1.5, off (64) } });
        info (juce::String ("preset ") + factoryPresets()[i].name + ": RMS " + juce::String (db (rms (L, 0.0, 1.5)), 1) + " dBFS, peak " + juce::String (db (peak (L)), 1));
        check (finite (L) && db (rms (L, 0.0, 1.5)) > -40.0 && db (peak (L)) < -0.5, juce::String ("preset level sensible: ") + factoryPresets()[i].name);
    }
    {   // Keyboard balance: every 6th key at mf within a sensible range of each other.
        double lo = 1e9, hi = -1e9;
        juce::String row;
        for (int k = 21; k <= 108; k += 6)
        {
            Rig r; r.lab();
            auto [L, R] = r.render (0.6, { { 0.0, on (k, 0.6f) } });
            const double l = db (std::sqrt (0.5 * (rms (L, 0.0, 0.4) * rms (L, 0.0, 0.4) + rms (R, 0.0, 0.4) * rms (R, 0.0, 0.4))));
            row << k << ":" << juce::String (l, 1) << " ";
            lo = std::min (lo, l); hi = std::max (hi, l);
        }
        info ("mf level per key (dB RMS, first 0.4 s): " + row);
        check (hi - lo < 16.0, "keyboard balance within 16 dB from A0 to C8");
    }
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
        Rig r1; r1.lab(); r1.set (ids::hammerNoise, 40); r1.set (ids::life, 0);
        auto [a, a2] = r1.render (1.5, { { 0.0, on (60, 0.7f) }, { 0.5, off (60) }, { 0.75, on (60, 0.7f) } });
        // Second strike vs first strike, same length windows.
        double diff = 0, ref = 0;
        for (int i = 0; i < (int) (0.5 * kSr); ++i)
        {
            const double x = a[(size_t) i], y = a[(size_t) i + (size_t) (0.75 * kSr)];
            diff += (x - y) * (x - y); ref += x * x;
        }
        info ("Life 0, re-strike difference " + juce::String (db (std::sqrt (diff / ref)), 1) + " dB");
        Rig r2; r2.lab(); r2.set (ids::hammerNoise, 40); r2.set (ids::life, 60);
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
        r.set (ids::bloom, 100); r.set (ids::reverb, 100); r.set (ids::hammerNoise, 100); r.set (ids::stiffness, 1000);
        r.set (ids::shimmer, 100); r.set (ids::decay, 20); r.set (ids::sustain, 100); r.set (ids::dynamics, 100);
        std::vector<Ev> ev { { 0.0, cc (64, 127) } };
        for (int k = 21; k <= 108; k += 3) ev.push_back ({ 0.01 + (k - 21) * 0.001, on (k, 1.0f) });
        auto [L, R] = r.render (3.0, ev);
        check (finite (L) && finite (R), "extreme cluster: no NaN / Inf");
        check (peak (L) <= 0.97f && peak (R) <= 0.97f, "extreme cluster stays under the ceiling (peak " + juce::String (db (peak (L)), 2) + " dBFS)");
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

static double peakIn (const std::vector<float>& x, double t0, double t1)
{
    float m = 0; for (size_t i = (size_t) (t0 * kSr); i < std::min (x.size(), (size_t) (t1 * kSr)); ++i) m = std::max (m, std::abs (x[i])); return m;
}
static std::vector<float> diff (const std::vector<float>& a, const std::vector<float>& b)
{
    std::vector<float> d (a.size()); for (size_t i = 0; i < a.size(); ++i) d[i] = a[i] - b[i]; return d;
}


static void diag()
{
    // Per-key mf level, with the real soundboard and with a flat one (delta), and the board's 1/3-octave response.
    BoardSet flat;
    for (auto& e : flat.ir) for (auto& m : e) { m.assign (4096, 0.0f); m[0] = 0.7071f; }
    juce::String a, b;
    for (int k = 21; k <= 108; k += 3)
    {
        double lv[2];
        for (int f = 0; f < 2; ++f)
        {
            Rig r; r.lab();
            if (f == 1) { auto& c = r.p.engineForTests().boardConvolver(); c.setNow (c.build (flat)); }
            auto [L, R] = r.render (0.6, { { 0.0, on (k, 0.6f) } });
            lv[f] = db (std::sqrt (0.5 * (rms (L, 0.0, 0.4) * rms (L, 0.0, 0.4) + rms (R, 0.0, 0.4) * rms (R, 0.0, 0.4))));
        }
        a << k << ":" << juce::String (lv[0], 1) << " ";
        b << k << ":" << juce::String (lv[1], 1) << " ";
    }
    {
        Rig r; r.lab();
        auto& c = r.p.engineForTests().boardConvolver(); c.setNow (c.build (flat));
        auto [L, R] = r.render (0.4, { { 0.0, on (48, 1.0f) } });
        juce::File ("/tmp/c3ff_flat.raw").replaceWithData (L.data(), L.size() * sizeof (float));
    }
    info ("board: " + a);
    info ("flat:  " + b);
    const auto set = makeBoardSet (characterSpec (0), 1, 0, kSr);
    std::vector<float> ir (set.ir[0][0].size());
    for (size_t i = 0; i < ir.size(); ++i) ir[i] = set.ir[0][0][i] + set.ir[1][1][i];
    // rectangular window (the IR starts at 0; a Hann window would hide its fast-dying highs)
    std::vector<float> buf (65536, 0.0f);
    for (size_t i = 0; i < std::min<size_t> (ir.size(), 32768); ++i) buf[i] = ir[i];
    juce::dsp::FFT fft (15);
    fft.performFrequencyOnlyForwardTransform (buf.data());
    std::vector<double> sp (buf.begin(), buf.begin() + 16384);
    juce::String t;
    for (double f = 50; f < 12000; f *= 1.26)
    {
        const double bin = kSr / 32768.0; double e = 0; int c = 0;
        for (int i = (int) (f / 1.12 / bin); i <= (int) (f * 1.12 / bin); ++i) { e += sp[(size_t) i] * sp[(size_t) i]; ++c; }
        t << juce::roundToInt (f) << ":" << juce::String (db (std::sqrt (e / std::max (1, c))), 0) << " ";
    }
    info ("board 1/3-oct: " + t);
    juce::String u;
    const double bin = kSr / 32768.0;
    for (int k = 54; k <= 81; k += 3)
    {
        const double f = 440.0 * std::pow (2.0, (k - 69) / 12.0);
        u << k << ":" << juce::String (db (sp[(size_t) std::lround (f / bin)]), 1) << " ";
    }
    info ("board |H| at key fundamentals: " + u);
    for (int e = 0; e < 2; ++e) for (int m = 0; m < 2; ++m)
        juce::File ("/tmp/board_ir" + juce::String (e) + juce::String (m) + ".raw").replaceWithData (set.ir[(size_t) e][(size_t) m].data(), set.ir[(size_t) e][(size_t) m].size() * sizeof (float));
}

static void bench()
{
    Rig r;
    std::vector<Ev> ev { { 0.0, cc (64, 127) } };
    for (int i = 0; i < 40; ++i) ev.push_back ({ 0.01 * i, on (24 + (i * 7) % 80, 0.7f) });
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    r.render (10.0, ev);
    const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
    info ("CPU: 40 notes + pedal + hall, 10 s audio in " + juce::String (ms, 0) + " ms = " + juce::String (ms / 100.0, 1) + " % of one core; oscillators "
          + juce::String (r.p.engineForTests().activeOscillators()));
}

static void demos (const juce::File& dir)
{
    dir.createDirectory();
    // A slow, emotional phrase in C minor / Ab major with pedal (written for this demo).
    auto phrase = [] (double t0, std::vector<Ev>& ev, float dyn)
    {
        const std::vector<std::tuple<double, int, float, double>> notes {
            // time, key, velocity, length
            { 0.0, 36, 0.55f, 3.8 }, { 0.0, 48, 0.45f, 3.8 }, { 0.45, 63, 0.42f, 1.0 }, { 0.9, 67, 0.48f, 1.0 }, { 1.35, 72, 0.55f, 2.0 },
            { 2.4, 75, 0.60f, 1.2 }, { 3.0, 74, 0.50f, 0.9 },
            { 4.0, 32, 0.55f, 3.8 }, { 4.0, 44, 0.45f, 3.8 }, { 4.45, 60, 0.42f, 1.0 }, { 4.9, 63, 0.48f, 1.0 }, { 5.35, 68, 0.6f, 1.8 },
            { 6.2, 72, 0.66f, 1.0 }, { 6.8, 79, 0.72f, 1.6 }, { 7.6, 77, 0.55f, 0.5 }, { 7.9, 75, 0.48f, 2.5 },
            { 8.0, 31, 0.6f, 4.0 }, { 8.0, 43, 0.5f, 4.0 }, { 8.5, 62, 0.4f, 3.0 }, { 8.9, 65, 0.42f, 3.0 }, { 9.4, 71, 0.5f, 3.0 },
        };
        for (auto& [t, k, v, len] : notes)
        {
            ev.push_back ({ t0 + t, on (k, std::clamp (v * dyn, 0.05f, 1.0f)) });
            ev.push_back ({ t0 + t + len, off (k) });
        }
        for (double pt : { 0.0, 3.95, 7.95 }) { ev.push_back ({ t0 + pt + 0.05, cc (64, 127) }); ev.push_back ({ t0 + pt + 3.9, cc (64, 0) }); }
    };
    auto save = [&] (const juce::String& name, std::function<void (Rig&)> setup, std::vector<Ev> ev, double sec)
    {
        Rig r;
        setup (r);
        r.serviceBoard();
        auto [L, R] = r.render (sec, ev);
        writeWav (dir.getChildFile (name + ".wav"), L, R);
        info ("wrote " + name + ".wav  peak " + juce::String (db (peak (L)), 1) + " dBFS");
    };
    std::vector<Ev> ph; phrase (0.2, ph, 1.0f);
    for (size_t i = 0; i < factoryPresets().size(); ++i)
    {
        juce::String nm = juce::String (i + 1).paddedLeft ('0', 2) + "_" + juce::String (factoryPresets()[i].name).retainCharacters ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ").replaceCharacter (' ', '_');
        save (nm, [i] (Rig& r) { r.p.applyFactoryPreset ((int) i); }, ph, 15.0);
    }
    {   // Dynamics: the same note from ppp to fff.
        std::vector<Ev> ev;
        int j = 0;
        for (float v : { 0.08f, 0.2f, 0.35f, 0.5f, 0.65f, 0.8f, 0.95f, 1.0f }) { ev.push_back ({ 0.2 + 1.1 * j, on (48, v) }); ev.push_back ({ 0.2 + 1.1 * j + 1.0, off (48) }); ++j; }
        save ("d1_dynamics_C3_ppp_to_fff", [] (Rig&) {}, ev, 10.0);
    }
    {   // Single long notes over the keyboard (dry): hear the decay, the bloom, the beating.
        std::vector<Ev> ev;
        int j = 0;
        for (int k : { 21, 33, 45, 57, 69, 81, 93, 105 }) { ev.push_back ({ 0.2 + 2.5 * j, on (k, 0.7f) }); ev.push_back ({ 0.2 + 2.5 * j + 2.3, off (k) }); ++j; }
        save ("d2_keyboard_dry", [] (Rig& r) { r.set (ids::reverb, 0); }, ev, 21.0);
    }
    {   // Microtonal: the phrase in 19-EDO-ish retuned keys is not meaningful; play a 22-EDO chord progression.
        std::vector<Ev> ev;
        for (auto [t, ks] : std::vector<std::pair<double, std::vector<int>>> { { 0.2, { 48, 55, 61, 66 } }, { 2.6, { 46, 53, 59, 68 } }, { 5.0, { 44, 51, 57, 66 } }, { 7.4, { 48, 55, 61, 70 } } })
            for (int k : ks) { ev.push_back ({ t, on (k, 0.55f) }); ev.push_back ({ t + 2.3, off (k) }); }
        ev.push_back ({ 0.1, cc (64, 127) });
        save ("m1_22edo_chords", [] (Rig& r) { r.set (ids::edoSteps, 22); }, ev, 12.0);
    }
}

static void probes (const juce::File& dir)
{
    dir.createDirectory();
    for (int c = 0; c < 4; ++c)
        for (int k : { 33, 60, 84 })
            for (float v : { 0.3f, 0.9f })
            {
                Rig r; r.lab(); r.set (ids::character, (float) c);
                r.serviceBoard();
                auto [L, R] = r.render (4.0, { { 0.0, on (k, v) } });
                writeWav (dir.getChildFile ("c" + juce::String (c) + "_k" + juce::String (k) + "_v" + juce::String ((int) (v * 100)) + ".wav"), L, R);
            }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::String wavDir, snap, probeDir;
    bool doBench = false, only = false;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (a == "--wav" && i + 1 < argc) wavDir = argv[++i];
        else if (a == "--snapshot" && i + 1 < argc) snap = argv[++i];
        else if (a == "--probe" && i + 1 < argc) probeDir = argv[++i];
        else if (a == "--bench") doBench = true;
        else if (a == "--only") only = true;
        else if (a == "--diag") { only = true; diag(); }
    }
    if (! only)
    {
        testBoard();
        testHammer();
        testTuningMaths();
        testPitch();
        testDecayAndPhantoms();
        testLive();
        testLifeAndDampers();
        testHall();
        testPresetsAndLevels();
        testState();
    }
    if (doBench) bench();
    if (wavDir.isNotEmpty()) demos (juce::File::getCurrentWorkingDirectory().getChildFile (wavDir));
    if (probeDir.isNotEmpty()) probes (juce::File::getCurrentWorkingDirectory().getChildFile (probeDir));
    if (snap.isNotEmpty())
    {
        ElegyProcessor p;
        p.setPlayConfigDetails (0, 2, kSr, kBlockSize);
        p.prepareToPlay (kSr, kBlockSize);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        for (int i = 0; i < 20; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile (snap);
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat png;
        png.writeImageToStream (img, os);
        info ("snapshot " + f.getFullPathName());
    }
    std::cout << (failures == 0 ? "ALL PASS" : "FAILURES") << ": " << checks - failures << " / " << checks << " checks" << std::endl;
    return failures;
}
