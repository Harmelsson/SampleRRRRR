// Beef — headless checks. Drives the real BeefProcessor with synthetic drums / voice / bass / sines
// and measures what comes out: no NaNs, no runaway level, silence stays silent, the sub really is an
// octave down, the vocoder follows the voice, knob jumps don't click, latency is reported right.
//   BeefTests                          run all checks (exit code = number of failures)
//   BeefTests --wav dir [--input f]    also write before/after demo renders (+ your own file f)
//   BeefTests --snapshot x.png         also render the editor to a PNG (xvfb-run on Linux)
//   BeefTests --bench                  print CPU use
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <iostream>
#include <random>
#include "PluginProcessor.h"
#include "ui/HostMenu.h"

using namespace beef;
using Sig = std::vector<float>;

static int failures = 0, checks = 0;
static void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok) { ++failures; std::cout << "FAIL: " << what << std::endl; }
}

static const float kTwoPi = 6.2831853f;

// ---- test signals (mono, at sample rate sr) --------------------------------------------------------
static Sig drums (double sr, double sec)
{
    Sig x ((size_t) (sr * sec), 0.0f);
    std::mt19937 rng (7);
    std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    const double eighth = 60.0 / 120.0 / 2.0;
    for (int hit = 0; hit * eighth < sec; ++hit)
    {
        const int start = (int) (hit * eighth * sr);
        const bool kick = hit % 4 == 0, snare = hit % 4 == 2;
        float phase = 0.0f, prevNoise = 0.0f;
        for (int i = 0; i < (int) (0.45 * sr) && start + i < (int) x.size(); ++i)
        {
            const float t = (float) i / (float) sr;
            float v = 0.0f;
            if (kick)
            {
                const float f = 45.0f + 75.0f * std::exp (-t / 0.04f);
                phase += kTwoPi * f / (float) sr;
                v += 0.8f * std::sin (phase) * std::exp (-t / 0.35f);
            }
            else if (snare)
            {
                v += 0.35f * u (rng) * std::exp (-t / 0.12f) + 0.3f * std::sin (kTwoPi * 180.0f * t) * std::exp (-t / 0.08f);
            }
            const float n = u (rng);
            v += 0.12f * (n - prevNoise) * std::exp (-t / 0.03f); // hat: differentiated noise = bright
            prevNoise = n;
            x[(size_t) (start + i)] += v;
        }
    }
    return x;
}

/// Additive "voice": 130 Hz glottal source shaped by moving vowel formants, in syllables
/// (0.3 s on, 0.1 s off) so gaps can be measured.
static Sig voice (double sr, double sec)
{
    Sig x ((size_t) (sr * sec), 0.0f);
    const float vowels[4][3] = { { 730, 1090, 2440 }, { 530, 1840, 2480 }, { 270, 2290, 3010 }, { 570, 840, 2410 } };
    double phase = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / sr;
        const int syl = (int) (t / 0.4);
        const double inSyl = t - syl * 0.4;
        float gate = inSyl < 0.3 ? 1.0f : 0.0f;
        gate *= (float) std::min ({ 1.0, inSyl / 0.01, std::max (0.0, (0.3 - inSyl) / 0.01) });
        const auto& v = vowels[syl % 4];
        const double f0 = 130.0 * (1.0 + 0.012 * std::sin (kTwoPi * 5.0 * t)) * (1.0 + 0.06 * (syl % 3));
        phase += f0 / sr;
        float s = 0.0f;
        for (int k = 1; k * f0 < 5000.0; ++k)
        {
            float a = 0.0f;
            for (int f = 0; f < 3; ++f)
            {
                const float d = (float) ((k * f0 - v[f]) / (80.0 + 20.0 * f));
                a += std::exp (-0.5f * d * d) / (float) (f + 1);
            }
            s += (a + 0.03f) / (float) k * std::sin (kTwoPi * (float) std::fmod (k * phase, 1.0));
        }
        x[i] = gate * s;
    }
    // Normalise to -1 dBFS peak, like a typical vocal sample.
    float pk = 0; for (auto v : x) pk = std::max (pk, std::abs (v));
    for (auto& v : x) v *= 0.89f / pk;
    return x;
}

static Sig bass (double sr, double sec)
{
    Sig x ((size_t) (sr * sec), 0.0f);
    const double notes[4] = { 41.2, 55.0, 49.0, 36.7 };
    double phase = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / sr;
        const double f0 = notes[(int) (t / 0.5) % 4];
        phase += f0 / sr;
        float s = 0.0f;
        for (int k = 1; k * f0 < 2000.0; ++k)
            s += std::sin (kTwoPi * (float) std::fmod (k * phase, 1.0)) / (float) k / (1.0f + (float) (k * f0) / 300.0f);
        const double inNote = std::fmod (t, 0.5);
        x[i] = 0.45f * s * (float) std::min (1.0, inNote / 0.005) * (float) std::exp (-inNote / 1.5);
    }
    return x;
}

static Sig sine (double sr, double sec, float hz, float amp)
{
    Sig x ((size_t) (sr * sec));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = amp * std::sin (kTwoPi * hz * (float) ((double) i / sr));
    return x;
}

// ---- measuring ---------------------------------------------------------------------------------
static float rms (const Sig& x, int from = 0, int len = -1)
{
    if (len < 0) len = (int) x.size() - from;
    len = std::min (len, (int) x.size() - from);
    double e = 0.0;
    for (int i = 0; i < len; ++i) e += (double) x[(size_t) (from + i)] * x[(size_t) (from + i)];
    return (float) std::sqrt (e / std::max (1, len));
}
static float peakAbs (const Sig& x) { float p = 0; for (auto v : x) p = std::max (p, std::abs (v)); return p; }
static bool finite (const Sig& x) { for (auto v : x) if (! std::isfinite (v)) return false; return true; }
static float db (float lin) { return 20.0f * std::log10 (std::max (lin, 1.0e-9f)); }

/// Amplitude of the component at `hz` (single-bin DFT with a Hann window, over [from, from+len)).
static float amplitudeAt (const Sig& x, double sr, double hz, int from, int len)
{
    double re = 0, im = 0, wsum = 0;
    for (int i = 0; i < len; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * i / len);
        const double ph = 2.0 * juce::MathConstants<double>::pi * hz * i / sr;
        re += x[(size_t) (from + i)] * w * std::cos (ph);
        im += x[(size_t) (from + i)] * w * std::sin (ph);
        wsum += w;
    }
    return (float) (2.0 * std::sqrt (re * re + im * im) / wsum);
}

/// Strongest frequency between lo and hi Hz (scan in 0.25 Hz steps).
static double strongestHz (const Sig& x, double sr, double lo, double hi, int from, int len)
{
    double best = lo; float bestA = -1;
    for (double f = lo; f <= hi; f += 0.25)
    {
        const float a = amplitudeAt (x, sr, f, from, len);
        if (a > bestA) { bestA = a; best = f; }
    }
    return best;
}

// ---- driving the processor ------------------------------------------------------------------------
struct Setting
{
    juce::String name;
    float beef = defaults::beef, sub = defaults::sub, growl = defaults::growl, tone = defaults::tone,
          melt = defaults::melt, mix = defaults::mix, out = defaults::out;
};

struct Rig
{
    std::unique_ptr<BeefProcessor> p = std::make_unique<BeefProcessor>();
    double sr;
    int block, numCh;

    explicit Rig (const Setting& s, double sampleRate = 48000.0, int channels = 2, int blockSize = 512)
        : sr (sampleRate), block (blockSize), numCh (channels)
    {
        if (channels == 1)
        {
            juce::AudioProcessor::BusesLayout l;
            l.inputBuses.add (juce::AudioChannelSet::mono());
            l.outputBuses.add (juce::AudioChannelSet::mono());
            p->setBusesLayout (l);
        }
        apply (s);
        p->setRateAndBufferSizeDetails (sr, block);
        p->prepareToPlay (sr, block);
    }
    void set (const char* id, float v)
    {
        auto* prm = p->apvts.getParameter (id);
        prm->setValueNotifyingHost (prm->convertTo0to1 (v));
    }
    void apply (const Setting& s)
    {
        set (ids::beef, s.beef); set (ids::sub, s.sub); set (ids::growl, s.growl); set (ids::tone, s.tone);
        set (ids::melt, s.melt); set (ids::mix, s.mix); set (ids::out, s.out);
    }
    /// Render a mono signal (copied to every channel); returns channel 0 (and channel 1 in `right`).
    Sig render (const Sig& in, Sig* right = nullptr, std::function<void (int)> atSample = {})
    {
        Sig out (in.size()), r (in.size());
        juce::AudioBuffer<float> buf (numCh, block);
        juce::MidiBuffer midi;
        for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
        {
            if (atSample) atSample ((int) pos);
            const int n = (int) std::min ((size_t) block, in.size() - pos);
            buf.setSize (numCh, n, false, false, true);
            for (int c = 0; c < numCh; ++c)
                for (int i = 0; i < n; ++i) buf.setSample (c, i, in[pos + (size_t) i]);
            p->processBlock (buf, midi);
            for (int i = 0; i < n; ++i)
            {
                out[pos + (size_t) i] = buf.getSample (0, i);
                r[pos + (size_t) i] = buf.getSample (numCh > 1 ? 1 : 0, i);
            }
        }
        if (right) *right = r;
        return out;
    }
};

static Sig concat (Sig a, const Sig& b) { a.insert (a.end(), b.begin(), b.end()); return a; }

static std::vector<Setting> namedSettings()
{
    std::vector<Setting> v;
    v.push_back ({ "default" });
    Setting s;
    s = {}; s.name = "all zero"; s.beef = s.sub = s.growl = s.melt = 0; v.push_back (s);
    s = {}; s.name = "all max"; s.beef = s.sub = s.growl = s.melt = 100; s.tone = 100; v.push_back (s);
    s = {}; s.name = "all max dark"; s.beef = s.sub = s.growl = s.melt = 100; s.tone = -100; v.push_back (s);
    s = {}; s.name = "beef 100"; s.beef = 100; v.push_back (s);
    s = {}; s.name = "sub 100"; s.sub = 100; v.push_back (s);
    s = {}; s.name = "growl 100"; s.growl = 100; v.push_back (s);
    s = {}; s.name = "melt 50"; s.melt = 50; v.push_back (s);
    s = {}; s.name = "melt 100"; s.melt = 100; v.push_back (s);
    s = {}; s.name = "tone -100"; s.tone = -100; v.push_back (s);
    s = {}; s.name = "tone +100"; s.tone = 100; v.push_back (s);
    s = {}; s.name = "out +12"; s.beef = 100; s.sub = 100; s.out = 12; v.push_back (s);
    return v;
}

/// The demo presets rendered with --wav (also used for the level checks).
static std::vector<Setting> demoSettings()
{
    std::vector<Setting> v;
    Setting s;
    s = {}; s.name = "1_default"; v.push_back (s);
    s = {}; s.name = "2_heavy"; s.beef = 80; s.sub = 70; s.tone = -40; v.push_back (s);
    s = {}; s.name = "3_growl"; s.beef = 50; s.sub = 40; s.growl = 100; s.tone = -50; v.push_back (s);
    s = {}; s.name = "4_melt"; s.beef = 60; s.sub = 50; s.melt = 85; s.tone = 20; v.push_back (s);
    s = {}; s.name = "5_bite"; s.beef = 90; s.sub = 20; s.tone = 80; v.push_back (s);
    return v;
}

static void writeWav (const juce::File& f, const Sig& l, const Sig& r, double sr)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (new juce::FileOutputStream (f));
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24));
    if (w == nullptr) return;
    const float* chans[] = { l.data(), r.data() };
    w->writeFromFloatArrays (chans, 2, (int) l.size());
}

static Sig loadMono (const juce::File& f, double& srOut)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f));
    if (rd == nullptr) return {};
    srOut = rd->sampleRate;
    const int n = (int) std::min<juce::int64> (rd->lengthInSamples, (juce::int64) (rd->sampleRate * 30));
    juce::AudioBuffer<float> b ((int) rd->numChannels, n);
    rd->read (&b, 0, n, 0, true, true);
    Sig x ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        float s = 0;
        for (int c = 0; c < b.getNumChannels(); ++c) s += b.getSample (c, i);
        x[(size_t) i] = s / (float) b.getNumChannels();
    }
    // Normalise to -6 dBFS peak, so quiet recordings show the plugin at a normal level.
    const float pk = peakAbs (x);
    if (pk > 0) for (auto& v : x) v *= 0.5f / pk;
    return x;
}

// ---- checks ---------------------------------------------------------------------------------------
static void testSafetyAndLevels()
{
    const double sr = 48000.0;
    struct Src { const char* name; Sig x; };
    std::vector<Src> srcs { { "drums", drums (sr, 3.0) }, { "voice", voice (sr, 3.0) }, { "bass", bass (sr, 3.0) } };
    auto settings = namedSettings();
    for (auto& d : demoSettings()) settings.push_back (d);
    std::mt19937 rng (3);
    std::uniform_real_distribution<float> u (0.0f, 100.0f);
    for (int i = 0; i < 12; ++i)
    {
        Setting s; s.name = "random " + juce::String (i);
        s.beef = u (rng); s.sub = u (rng); s.growl = u (rng); s.melt = u (rng); s.tone = u (rng) * 2.0f - 100.0f; s.mix = u (rng);
        settings.push_back (s);
    }
    {
        // Info: the same drums 10 dB quieter (shows how much of the drum level drop is the limiter).
        Sig q = srcs[0].x;
        for (auto& v : q) v *= 0.316f;
        std::cout << "Quiet drums (-10 dB):";
        for (auto& s : demoSettings())
        {
            Rig rig (s, sr);
            std::cout << " [" << s.name << " " << juce::String (db (rms (rig.render (q))) - db (rms (q)), 1) << "]";
        }
        std::cout << "   input peak " << juce::String (db (peakAbs (srcs[0].x)), 1) << " dBFS, rms " << juce::String (db (rms (srcs[0].x)), 1) << std::endl;
    }
    std::cout << "Level change (dB, output vs input RMS):" << std::endl;
    for (auto& src : srcs)
    {
        std::cout << "  " << src.name << " (in: rms " << juce::String (db (rms (src.x)), 1) << " dBFS):";
        const float inRms = rms (src.x);
        for (auto& s : settings)
        {
            Rig rig (s, sr);
            Sig right;
            const Sig out = rig.render (src.x, &right);
            const juce::String what = juce::String (src.name) + " / " + s.name;
            check (finite (out) && finite (right), what + ": output has NaN/Inf");
            check (peakAbs (out) <= pvst::SafetyStage::kCeiling + 1e-4f && peakAbs (right) <= pvst::SafetyStage::kCeiling + 1e-4f,
                   what + ": peak above the ceiling");
            check (rig.p->safetyFaults() == 0, what + ": safety stage caught a non-finite sample");
            const float change = db (rms (out)) - db (inRms);
            if (s.name.startsWith ("random") == false)
                std::cout << " [" << s.name << " " << juce::String (change, 1) << "]";
            if (s.out <= 0.0f)
                check (change > -12.0f && change < 12.0f, what + ": level change " + juce::String (change, 1) + " dB is outside +-12 dB");
        }
        std::cout << std::endl;
    }
}

static void testSilence()
{
    for (auto& s : namedSettings())
    {
        Rig rig (s);
        const Sig out = rig.render (Sig (48000, 0.0f));
        check (peakAbs (out) < 1.0e-6f, "silence in -> silence out (" + s.name + "): peak " + juce::String (peakAbs (out)));
    }
}

static void testTail()
{
    Setting s; s.beef = s.sub = s.growl = s.melt = 100; s.tone = -100;
    Rig rig (s);
    const Sig out = rig.render (concat (drums (48000, 2.0), Sig (48000 * 2, 0.0f)));
    const float tail = rms (out, 48000 * 2 + 72000, 24000); // 1.5 .. 2.0 s after the input stopped
    check (tail < 1.0e-4f, "MELT feedback dies after the input stops: rms 1.5 s later = " + juce::String (db (tail), 1) + " dB");
}

static void testSub()
{
    const double sr = 48000.0;
    const Sig in = sine (sr, 2.0, 110.0f, 0.3f);
    auto run = [&] (float sub)
    {
        Setting s; s.beef = 0; s.growl = 0; s.melt = 0; s.sub = sub;
        Rig rig (s, sr);
        return rig.render (in);
    };
    const Sig off = run (0), half = run (50), full = run (100);
    const int from = 48000, len = 48000;
    const float a55off = amplitudeAt (off, sr, 55.0, from, len), a55 = amplitudeAt (half, sr, 55.0, from, len);
    check (a55off < 0.003f, "SUB 0: no 55 Hz in the output (" + juce::String (a55off, 4) + ")");
    check (a55 > 0.08f, "SUB 50: strong 55 Hz (one octave below 110 Hz): " + juce::String (a55, 4));
    const double f = strongestHz (half, sr, 35.0, 90.0, from, len);
    check (std::abs (f - 55.0) < 1.0, "SUB 50: strongest low component at " + juce::String (f, 2) + " Hz, want 55");
    const float a27 = amplitudeAt (full, sr, 27.5, from, len), a27half = amplitudeAt (half, sr, 27.5, from, len);
    check (a27 > 0.03f && a27 > 4.0f * a27half, "SUB 100: two octaves down (27.5 Hz) fades in: " + juce::String (a27, 4)
                                                     + " vs " + juce::String (a27half, 4) + " at 50");
    // A voice-range pitch at a quiet level divides just as well (hysteresis is relative).
    Setting s; s.beef = 0; s.melt = 0; s.sub = 50;
    Rig rig (s, sr);
    const Sig q = rig.render (sine (sr, 2.0, 196.0f, 0.03f));
    const double fq = strongestHz (q, sr, 60.0, 130.0, from, len);
    check (std::abs (fq - 98.0) < 1.0, "SUB on a quiet 196 Hz tone: sub at " + juce::String (fq, 2) + " Hz, want 98");
}

static void testEngineDivider()
{
    Engine e;
    Params p; p.beef = 0; p.sub = 0.5f;
    e.setParams (p);
    e.prepare (192000.0, 1);
    Sig x = sine (192000.0, 1.0, 82.4f, 0.4f);
    float* ptr[1] = { x.data() };
    e.process (ptr, (int) x.size());
    const float per = e.detectedPeriodSeconds();
    check (std::abs (1.0f / per - 82.4f) < 1.0f, "divider locks to an 82.4 Hz input: " + juce::String (1.0f / per, 2) + " Hz");
}

static void testGrowlFollowsVoice()
{
    Setting s; s.beef = 30; s.sub = 0; s.growl = 100; s.tone = 0;
    Rig rig (s);
    const Sig in = voice (48000, 3.0);
    const Sig out = rig.render (in);
    // Syllables: 0.3 s on / 0.1 s off. Compare the middle of syllables 2..6 with the middle of their gaps.
    double on = 0, off = 0;
    for (int syl = 2; syl < 7; ++syl)
    {
        on += rms (out, (int) ((syl * 0.4 + 0.1) * 48000), 4800);
        off += rms (out, (int) ((syl * 0.4 + 0.34) * 48000), 1440);
    }
    const float ratio = db ((float) (off / on));
    check (ratio < -20.0f, "GROWL follows the voice: gaps are " + juce::String (ratio, 1) + " dB below syllables (want < -20)");
    // The vocoder output must not be just the dry voice: correlation with the input stays low.
    double xy = 0, xx = 0, yy = 0;
    const int lat = rig.p->getLatencySamples();
    for (size_t i = 48000; i + (size_t) lat < in.size(); ++i)
    {
        xy += (double) in[i] * out[i + (size_t) lat]; xx += (double) in[i] * in[i]; yy += (double) out[i + (size_t) lat] * out[i + (size_t) lat];
    }
    const double corr = xy / std::sqrt (xx * yy + 1e-12);
    check (std::abs (corr) < 0.6, "GROWL 100 is mostly vocoder, not dry voice: correlation " + juce::String (corr, 2));
}

static void testMixAndLatency()
{
    Setting s; s.mix = 0; s.beef = 100; s.sub = 100; s.growl = 100; s.melt = 100;
    Rig rig (s);
    const Sig in = sine (48000, 1.0, 1000.0f, 0.3f);
    const Sig out = rig.render (in);
    const float d = db (rms (out, 24000, 24000)) - db (rms (in, 24000, 24000));
    check (std::abs (d) < 0.3f, "MIX 0 = untouched level: " + juce::String (d, 2) + " dB");

    Rig r2 (s);
    Sig imp (4096, 0.0f);
    imp[100] = 0.5f;
    const Sig o2 = r2.render (imp);
    int best = 0;
    for (int i = 0; i < (int) o2.size(); ++i) if (std::abs (o2[(size_t) i]) > std::abs (o2[(size_t) best])) best = i;
    const int lat = r2.p->getLatencySamples();
    check (std::abs ((best - 100) - lat) <= 2, "reported latency " + juce::String (lat) + " matches measured " + juce::String (best - 100));
}

static void testNoClicksOnKnobJumps()
{
    // Hold a 110 Hz tone, jump one knob from min to max at 1.0 s. The biggest sample-to-sample step
    // around the jump must not exceed the biggest step of the steady sound afterwards (+ margin).
    struct K { const char* id; float lo, hi; };
    const K ks[] = { { ids::beef, 0, 100 }, { ids::sub, 0, 100 }, { ids::growl, 0, 100 }, { ids::tone, -100, 100 },
                     { ids::melt, 0, 100 }, { ids::mix, 0, 100 }, { ids::out, -24, 0 } }; // (out to +12 would test the safety limiter, not the knob)
    const Sig in = sine (48000, 2.0, 110.0f, 0.25f);
    for (auto& k : ks)
    {
        Setting s;
        Rig rig (s);
        rig.set (k.id, k.lo);
        rig.p->prepareToPlay (48000, 512);
        const Sig out = rig.render (in, nullptr, [&] (int pos) { if (pos == 48128) rig.set (k.id, k.hi); });
        auto maxStep = [&] (int from, int to)
        {
            float m = 0; for (int i = from + 1; i < to; ++i) m = std::max (m, std::abs (out[(size_t) i] - out[(size_t) i - 1])); return m;
        };
        const float before = maxStep (24000, 48000), jump = maxStep (48000, 48000 + 9600), after = maxStep (48000 + 24000, 96000 - 100);
        check (jump <= 1.25f * std::max (before, after) + 0.005f,
               juce::String ("no click when ") + k.id + " jumps: step " + juce::String (jump, 4) + " vs steady " + juce::String (std::max (before, after), 4));
    }
}

static void testSampleRatesAndMono()
{
    for (double sr : { 44100.0, 88200.0, 96000.0, 192000.0 })
    {
        Setting s; s.growl = 50; s.melt = 70;
        Rig rig (s, sr);
        const Sig in = drums (sr, 2.0);
        const Sig out = rig.render (in);
        const float change = db (rms (out)) - db (rms (in));
        check (finite (out) && std::abs (change) < 12.0f, "at " + juce::String (sr) + " Hz: finite, level change " + juce::String (change, 1) + " dB");
        const int want = sr <= 50000 ? 4 : (sr <= 100000 ? 2 : 1);
        check (rig.p->oversamplingFactor() == want, "oversampling at " + juce::String (sr) + " Hz is " + juce::String (rig.p->oversamplingFactor()) + "x");
    }
    {
        Setting s; s.growl = 60; s.melt = 60;
        Rig rig (s, 48000, 1);
        const Sig in = voice (48000, 2.0);
        const Sig out = rig.render (in);
        check (rig.p->getTotalNumOutputChannels() == 1, "mono layout accepted");
        check (finite (out) && rms (out) > 0.01f, "mono: plays, finite");
    }
    {
        // Sub at 96 kHz still lands an octave down.
        Setting s; s.beef = 0; s.melt = 0; s.sub = 50;
        Rig rig (s, 96000.0);
        const Sig out = rig.render (sine (96000.0, 2.0, 110.0f, 0.3f));
        const double f = strongestHz (out, 96000.0, 35.0, 90.0, 96000, 96000);
        check (std::abs (f - 55.0) < 1.0, "SUB at 96 kHz: " + juce::String (f, 2) + " Hz");
    }
}

static void testState()
{
    Setting s; s.beef = 12.5f; s.sub = 77; s.growl = 33; s.tone = -42; s.melt = 66; s.mix = 81; s.out = -3.5f;
    Rig a (s);
    juce::MemoryBlock mb;
    a.p->getStateInformation (mb);
    BeefProcessor b;
    b.setStateInformation (mb.getData(), (int) mb.getSize());
    for (auto* id : { ids::beef, ids::sub, ids::growl, ids::tone, ids::melt, ids::mix, ids::out })
        check (std::abs (a.p->value (id) - b.value (id)) < 0.06f, juce::String ("state round trip: ") + id);
}


// ---- right-click = the host's parameter menu (shared/ui/HostMenu.h, 2026-12-17) ----------------------------
// A fake host stands in for FL (which hands out its menu via VST3 IComponentHandler3). Checks: right-click on a knob
// asks the host for THAT knob's parameter and shows a menu; the right-click never moves the knob or opens an
// automation gesture (that would make FL think the knob is being held); without a host it does what it did before;
// a normal left-drag still works afterwards.
namespace hostmenu_test
{
struct FakeMenu : juce::HostProvidedContextMenu
{
    explicit FakeMenu (int& c) : calls (c) {}
    juce::PopupMenu getEquivalentPopupMenu() const override
    {
        ++calls;
        juce::PopupMenu m;
        m.addItem ("Create automation clip", [] {});
        m.addItem ("Link to controller...", [] {});
        return m;
    }
    void showNativeMenu (juce::Point<int>) const override {}
    int& calls;
};
struct FakeHost : juce::AudioProcessorEditorHostContext
{
    std::unique_ptr<juce::HostProvidedContextMenu> getContextMenuForParameter (const juce::AudioProcessorParameter* p) const override
    {
        asked = p;
        return std::make_unique<FakeMenu> (menus);
    }
    mutable const juce::AudioProcessorParameter* asked = nullptr;
    mutable int menus = 0;
};
struct GestureCount : juce::AudioProcessorParameter::Listener
{
    void parameterValueChanged (int, float) override {}
    void parameterGestureChanged (int, bool starting) override { if (starting) ++begun; }
    int begun = 0;
};
static juce::MouseEvent mouse (juce::Component& c, juce::Point<float> pos, juce::ModifierKeys mods, bool dragged = false)
{
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, mods, juce::MouseInputSource::defaultPressure,
                             0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, c.getLocalBounds().getCentre().toFloat(), now, 1, dragged);
}
}

static void testHostMenu()
{
    using namespace hostmenu_test;
    BeefProcessor proc;
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    std::vector<pvst::HostSlider*> knobs;
    for (auto* c : ed->getChildren()) if (auto* s = dynamic_cast<pvst::HostSlider*> (c)) knobs.push_back (s);
    check (knobs.size() == 7, "host menu: all 7 knobs are HostSliders (" + juce::String ((int) knobs.size()) + ")");
    if (knobs.empty()) return;
    auto& k = *knobs[0];
    auto* prm = const_cast<juce::AudioProcessorParameter*> (k.getHostParam());
    check (prm != nullptr, "host menu: knob knows its parameter");
    if (prm == nullptr) return;
    GestureCount gestures;
    prm->addListener (&gestures);
    // Menus are captured instead of shown (no popup windows on a headless X server). Count their items.
    std::vector<juce::StringArray> shown;
    pvst::menuHookForTests() = [&shown] (const juce::PopupMenu& m) {
        juce::StringArray items;
        for (juce::PopupMenu::MenuItemIterator it (m); it.next();) items.add (it.getItem().text);
        shown.push_back (items);
    };
    const auto centre = k.getLocalBounds().getCentre().toFloat();
    const juce::ModifierKeys right (juce::ModifierKeys::rightButtonModifier), left (juce::ModifierKeys::leftButtonModifier);

    // 1. With a host: right-click (+ a wiggle while held) shows the host's menu for this parameter, knob untouched.
    FakeHost host;
    ed->setHostContext (&host);
    const float before = prm->getValue();
    k.mouseDown (mouse (k, centre, right));
    k.mouseDrag (mouse (k, centre.translated (0, -60), right, true));
    k.mouseUp (mouse (k, centre.translated (0, -60), {}, true));
    check (host.menus == 1 && host.asked == prm, "host menu: right-click asks the host for the knob's own parameter");
    check (shown.size() == 1 && shown[0].size() == 2 && shown[0][0] == "Create automation clip", "host menu: the host's items are shown");
    check (juce::exactlyEqual (prm->getValue(), before), "host menu: right-click (and dragging while held) doesn't move the knob");
    check (gestures.begun == 0, "host menu: right-click opens no automation gesture");

    // 2. Left-drag still turns the knob (one gesture).
    k.mouseDown (mouse (k, centre, left));
    k.mouseDrag (mouse (k, centre.translated (0, -60), left, true));
    k.mouseUp (mouse (k, centre.translated (0, -60), {}, true));
    check (prm->getValue() > before + 0.01f && gestures.begun == 1, "host menu: left-drag still turns the knob");

    // 3. Without a host (standalone / VST2 / tests) right-click asks nobody and shows nothing.
    ed->setHostContext (nullptr);
    k.mouseDown (mouse (k, centre, right));
    k.mouseUp (mouse (k, centre, {}));
    check (host.menus == 1 && shown.size() == 1, "host menu: no host = no menu");

    // 4. Own items + host items: own result IDs reach the callback, host items keep their own actions (ID -1).
    ed->setHostContext (&host);
    juce::PopupMenu own;
    own.addItem (7, "Remove modulator 7");
    check (pvst::showParamMenu (k, prm, std::move (own), [] (int) {}) && host.menus == 2 && shown.size() == 2
               && shown[1].size() == 5 && shown[1][0] == "Remove modulator 7" && shown[1][4] == "Link to controller...",
           "host menu: own items first, then a header + the host's items (" + shown.back().joinIntoString (" | ") + ")");

    // 5. Several parameters (a Vortex hole, an EQ node): one host submenu each.
    shown.clear();
    check (pvst::showMultiParamMenu (k, { { "Pitch", prm }, { "Mass", prm } }) && shown.size() == 1 && shown[0].size() == 3
               && shown[0][1] == "Pitch" && shown[0][2] == "Mass",
           "host menu: multi-parameter menu = header + one submenu per parameter (" + (shown.empty() ? juce::String() : shown[0].joinIntoString (" | ")) + ")");
    pvst::menuHookForTests() = nullptr;
    prm->removeListener (&gestures);
    ed->setHostContext (nullptr);
}

static void bench()
{
    Setting s; s.beef = 100; s.sub = 100; s.growl = 100; s.melt = 100;
    Rig rig (s);
    const Sig in = drums (48000, 10.0);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    rig.render (in);
    const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
    std::cout << "CPU (everything on, stereo, 48 kHz, 4x oversampling): " << juce::String (ms / 10000.0 * 100.0, 1)
              << " % of one core" << std::endl;
    Setting d;
    Rig r2 (d);
    const auto t1 = juce::Time::getMillisecondCounterHiRes();
    r2.render (in);
    std::cout << "CPU (defaults, GROWL off): " << juce::String ((juce::Time::getMillisecondCounterHiRes() - t1) / 10000.0 * 100.0, 1)
              << " % of one core" << std::endl;
}

static void renderDemos (const juce::File& dir, const juce::File& extra)
{
    dir.createDirectory();
    const double sr = 48000.0;
    struct Src { juce::String name; Sig x; double sr; };
    std::vector<Src> srcs { { "drums", drums (sr, 6.0), sr }, { "voice", voice (sr, 5.0), sr }, { "bass", bass (sr, 6.0), sr } };
    if (extra.existsAsFile())
    {
        double esr = sr;
        Sig x = loadMono (extra, esr);
        if (! x.empty()) srcs.push_back ({ extra.getFileNameWithoutExtension(), x, esr });
    }
    for (auto& src : srcs)
    {
        writeWav (dir.getChildFile (src.name + "_0_dry.wav"), src.x, src.x, src.sr);
        for (auto& s : demoSettings())
        {
            Rig rig (s, src.sr);
            Sig r;
            const Sig l = rig.render (src.x, &r);
            writeWav (dir.getChildFile (src.name + "_" + s.name + ".wav"), l, r, src.sr);
        }
    }
    std::cout << "demo WAVs written to " << dir.getFullPathName() << std::endl;
}

static void snapshot (const juce::File& f)
{
    juce::ScopedJuceInitialiser_GUI gui;
    BeefProcessor p;
    p.prepareToPlay (48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ed->setVisible (true);
    const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat png;
    png.writeImageToStream (img, os);
    std::cout << "snapshot written to " << f.getFullPathName() << std::endl;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add (argv[i]);

    if (args.contains ("--snapshot"))
    {
        snapshot (juce::File::getCurrentWorkingDirectory().getChildFile (args[args.indexOf ("--snapshot") + 1]));
        return 0;
    }
    if (args.contains ("--bench")) { bench(); return 0; }

    testEngineDivider();
    testSilence();
    testSub();
    testGrowlFollowsVoice();
    testMixAndLatency();
    testTail();
    testNoClicksOnKnobJumps();
    testSampleRatesAndMono();
    testState();
    testSafetyAndLevels();
    testHostMenu();

    if (args.contains ("--wav"))
    {
        juce::File extra;
        if (args.contains ("--input"))
            extra = juce::File::getCurrentWorkingDirectory().getChildFile (args[args.indexOf ("--input") + 1]);
        renderDemos (juce::File::getCurrentWorkingDirectory().getChildFile (args[args.indexOf ("--wav") + 1]), extra);
    }

    std::cout << (checks - failures) << " / " << checks << " checks passed" << std::endl;
    return failures;
}
