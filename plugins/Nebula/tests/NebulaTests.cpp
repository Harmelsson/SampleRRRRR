// Nebula — headless checks. Builds samples (sines, click trains, a little synthetic song), loads them into the real
// NebulaProcessor / Engine and measures what comes out:
//   - speed 1, nothing painted = the sample itself (delayed by the reported latency)
//   - SPEED changes duration but not pitch; keys / TUNE change pitch but not duration; the speed curve's duration
//     matches the integral of the curve; speed 0 freezes and keeps sounding
//   - wells pull a tone onto their note / push it away; BRIGHT / ERASE / STRETCH paint do what they say
//   - CLOUD keeps the level but scrambles the waveform; changes on held notes don't click
//   - GROW breeds different children, adopt / back work; state round trip; extreme settings stay safe
//   NebulaTests                  run all checks (exit code = number of failures)
//   NebulaTests --wav dir        also write demo renders
//   NebulaTests --snapshot x.png also render the editor to a PNG (xvfb-run on Linux)
//   NebulaTests --bench          print CPU use
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <iostream>
#include <map>
#include <thread>
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace nebula;
using Sig = std::vector<float>;
static constexpr double kSr = 48000.0;
static constexpr int kBlock = 512;
static constexpr float kPi = 3.14159265358979f;

static int failures = 0, checks = 0;
static void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok) { ++failures; std::cout << "FAIL: " << what << std::endl; }
    else std::cout << "ok:   " << what << std::endl;
}
static juce::String fmt (double v, int d = 2) { return juce::String (v, d); }

// ---------------------------------------------------------------------------------------------- signals
static juce::AudioBuffer<float> sine (double hz, double seconds, float amp = 0.3f, int channels = 1)
{
    const int n = (int) (seconds * kSr);
    juce::AudioBuffer<float> b (channels, n);
    for (int i = 0; i < n; ++i)
    {
        const float fade = (float) std::min ({ 1.0, i / (0.005 * kSr), (n - i) / (0.005 * kSr) });
        for (int c = 0; c < channels; ++c) b.setSample (c, i, amp * fade * (float) std::sin (2.0 * kPi * hz * i / kSr));
    }
    return b;
}

static juce::AudioBuffer<float> mix (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    juce::AudioBuffer<float> o (std::max (a.getNumChannels(), b.getNumChannels()), std::max (a.getNumSamples(), b.getNumSamples()));
    o.clear();
    for (int c = 0; c < o.getNumChannels(); ++c)
    {
        o.addFrom (c, 0, a, std::min (c, a.getNumChannels() - 1), 0, a.getNumSamples());
        o.addFrom (c, 0, b, std::min (c, b.getNumChannels() - 1), 0, b.getNumSamples());
    }
    return o;
}

/// A little song (4 s, 120 BPM, stereo): kick / snare / hats, a bass line and plucked chords. Deterministic.
static juce::AudioBuffer<float> song (double seconds = 4.0)
{
    const int n = (int) (seconds * kSr);
    juce::AudioBuffer<float> b (2, n);
    b.clear();
    uint32_t rng = 777u;
    auto noise = [&rng] { rng = rng * 1664525u + 1013904223u; return (float) ((int32_t) rng) / 2147483648.0f; };
    const double beat = 0.5;
    const double bassNotes[] = { 55.0, 55.0, 43.65, 49.0 };          // A1 A1 F1 G1
    const double chords[4][3] = { { 220.0, 261.63, 329.63 }, { 220.0, 261.63, 329.63 }, { 174.61, 220.0, 261.63 }, { 196.0, 246.94, 293.66 } };
    for (int i = 0; i < n; ++i)
    {
        const double t = i / kSr;
        const int bar = (int) (t / (4 * beat)) % 4;
        const double tb = std::fmod (t, beat), t8 = std::fmod (t, beat / 2);
        const int beatNo = (int) (t / beat) % 4;
        float l = 0, r = 0;
        // kick on 1 and 3, snare on 2 and 4, hats on 8ths
        if (beatNo % 2 == 0) { const float e = (float) std::exp (-tb * 18.0); l += r += 0.0f; const float k = 0.45f * e * (float) std::sin (2 * kPi * (50.0 + 90.0 * std::exp (-tb * 30.0)) * tb); l += k; r += k; }
        else { const float s = 0.22f * (float) std::exp (-tb * 22.0) * noise() + 0.12f * (float) std::exp (-tb * 30.0) * (float) std::sin (2 * kPi * 190.0 * tb); l += s; r += s; }
        const float h = 0.05f * (float) std::exp (-t8 * 60.0) * noise();
        l += h * 0.7f; r += h;
        // bass (8th notes)
        const float bs = 0.16f * (float) std::exp (-t8 * 5.0) * (float) std::tanh (2.0 * std::sin (2 * kPi * bassNotes[bar] * t));
        l += bs; r += bs;
        // plucked chord on every beat
        for (int v = 0; v < 3; ++v)
        {
            const float pl = 0.06f * (float) std::exp (-tb * 4.0) * (float) (std::sin (2 * kPi * chords[bar][v] * 2 * t) + 0.4 * std::sin (2 * kPi * chords[bar][v] * 4 * t));
            l += pl * (v == 0 ? 1.0f : 0.6f);
            r += pl * (v == 2 ? 1.0f : 0.6f);
        }
        b.setSample (0, i, l);
        b.setSample (1, i, r);
    }
    return b;
}

// ---------------------------------------------------------------------------------------------- analysis helpers
static float rms (const Sig& s, double from, double to)
{
    const size_t a = (size_t) std::clamp (from * kSr, 0.0, (double) s.size()), b = (size_t) std::clamp (to * kSr, 0.0, (double) s.size());
    double e = 0;
    for (size_t i = a; i < b; ++i) e += (double) s[i] * s[i];
    return b > a ? (float) std::sqrt (e / (double) (b - a)) : 0.0f;
}
static float db (float x) { return 20.0f * std::log10 (std::max (x, 1.0e-9f)); }

/// Magnitude spectrum (2^15, Hann) of s from `from` seconds; returns {peak Hz, level at hz (if given)}.
static std::vector<float> spectrum (const Sig& s, double from)
{
    constexpr int order = 15, n = 1 << order;
    juce::dsp::FFT f (order);
    std::vector<float> buf ((size_t) n * 2, 0.0f);
    const size_t a = (size_t) (from * kSr);
    for (int i = 0; i < n && a + (size_t) i < s.size(); ++i)
        buf[(size_t) i] = s[a + (size_t) i] * (0.5f - 0.5f * std::cos (2.0f * kPi * (float) i / (float) n));
    f.performFrequencyOnlyForwardTransform (buf.data(), true);
    buf.resize ((size_t) n / 2);
    return buf;
}
static float peakHz (const Sig& s, double from, float minHz = 30.0f, float maxHz = 20000.0f)
{
    const auto m = spectrum (s, from);
    const double binHz = kSr / 32768.0;
    int best = 1;
    for (int k = std::max (1, (int) (minHz / binHz)); k < std::min ((int) m.size() - 1, (int) (maxHz / binHz)); ++k)
        if (m[(size_t) k] > m[(size_t) best]) best = k;
    const float a = std::log (m[(size_t) best - 1] + 1e-12f), b = std::log (m[(size_t) best] + 1e-12f), c = std::log (m[(size_t) best + 1] + 1e-12f);
    const float off = 0.5f * (a - c) / (a - 2 * b + c);
    return (float) ((best + off) * binHz);
}
static float levelAt (const Sig& s, double from, float hz, float widthHz = 12.0f)
{
    const auto m = spectrum (s, from);
    const double binHz = kSr / 32768.0;
    float best = 0;
    for (int k = (int) ((hz - widthHz) / binHz); k <= (int) ((hz + widthHz) / binHz); ++k)
        if (k > 0 && k < (int) m.size()) best = std::max (best, m[(size_t) k]);
    return best;
}

// ---------------------------------------------------------------------------------------------- rig
using Settings = std::map<juce::String, float>;
struct Event { double t; int note; float vel; }; // vel 0 = note off

static juce::File writeWav (const juce::AudioBuffer<float>& b, const juce::String& name, double sr = kSr)
{
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("nebula-test-" + name + ".wav");
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (new juce::FileOutputStream (f));
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (b.getNumChannels()).withBitsPerSample (32)
                                          .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return f;
}

struct Rig
{
    NebulaProcessor p;
    bool resetVoices = true;
    explicit Rig (const Settings& s = {}, int channels = 2)
    {
        juce::AudioProcessor::BusesLayout l;
        l.outputBuses.add (channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
        p.setBusesLayout (l);
        apply (s);
        p.prepareToPlay (kSr, kBlock);
    }
    void apply (const Settings& s)
    {
        for (auto& [id, v] : s)
        {
            auto* prm = p.apvts.getParameter (id);
            if (prm == nullptr) { std::cout << "missing param " << id << std::endl; ++failures; continue; }
            prm->setValueNotifyingHost (prm->convertTo0to1 (v));
        }
    }
    bool waitInstalled()
    {
        juce::AudioBuffer<float> buf (p.getTotalNumOutputChannels(), kBlock);
        juce::MidiBuffer none;
        for (int i = 0; i < 1500; ++i)
        {
            if (p.analysisInstalled()) return true;
            std::this_thread::sleep_for (std::chrono::milliseconds (5));
            p.processBlock (buf, none);
        }
        return false;
    }
    bool load (const juce::AudioBuffer<float>& b, const juce::String& name, double sr = kSr)
    {
        p.loadFile (writeWav (b, name, sr));
        std::this_thread::sleep_for (std::chrono::milliseconds (20));
        return waitInstalled();
    }
    /// Renders `seconds`; events at times; perBlock(time) may change things live.
    std::pair<Sig, Sig> render (double seconds, std::vector<Event> events, std::function<void (double)> perBlock = {})
    {
        const int total = (int) (seconds * kSr);
        const int chans = p.getTotalNumOutputChannels();
        if (resetVoices) p.getEngine().allNotesOff (true); // every render starts from silence (no voices left over from the last one)
        Sig l ((size_t) total), r ((size_t) total);
        juce::AudioBuffer<float> buf (chans, kBlock);
        for (int at = 0; at < total; at += kBlock)
        {
            const int n = std::min (kBlock, total - at);
            buf.setSize (chans, n, false, false, true);
            juce::MidiBuffer midi;
            for (auto& e : events)
            {
                const int s = (int) std::lround (e.t * kSr);
                if (s >= at && s < at + n)
                    midi.addEvent (e.vel > 0 ? juce::MidiMessage::noteOn (1, e.note, e.vel) : juce::MidiMessage::noteOff (1, e.note), s - at);
            }
            if (perBlock) perBlock (at / kSr);
            p.processBlock (buf, midi);
            for (int i = 0; i < n; ++i)
            {
                l[(size_t) (at + i)] = buf.getSample (0, i);
                r[(size_t) (at + i)] = buf.getSample (chans > 1 ? 1 : 0, i);
            }
        }
        return { l, r };
    }
};

static double latencySec() { return (kN / 2) / kSr; }

// ---------------------------------------------------------------------------------------------- engine-level
static double identitySnr (const juce::AudioBuffer<float>& in, bool verbose = false)
{
    auto a = analyse (in, kSr);
    Engine e;
    Canvas cv;
    e.setCanvas (&cv);
    Params p;
    p.loop = false;
    e.setParams (p);
    e.prepare (kSr);
    e.swapAnalysis (a);
    e.noteOn (60, 1.0f);
    const int total = in.getNumSamples() + kN;
    Sig l ((size_t) total), r ((size_t) total);
    for (int at = 0; at < total; at += kBlock)
    {
        const int n = std::min (kBlock, total - at);
        float* o[2] = { l.data() + at, r.data() + at };
        e.process (o, 2, n);
    }
    double err = 0, sig = 0;
    const int lat = e.latency();
    std::vector<double> segE (40, 0.0), segS (40, 0.0);
    // The first kH input samples are skipped: there the frame before frame 0 is missing (it would have to start
    // before the note-on), so the overlap-add only reaches 83..100 % amplitude over those 21 ms. Inaudible.
    for (int i = kH; i < in.getNumSamples(); ++i)
        for (int c = 0; c < in.getNumChannels(); ++c)
        {
            const float y = (c == 0 ? l : r)[(size_t) (i + lat)], x = in.getSample (c, i);
            err += (double) (y - x) * (y - x);
            sig += (double) x * x;
            const size_t sg = (size_t) i * 40 / (size_t) in.getNumSamples();
            segE[sg] += (double) (y - x) * (y - x);
            segS[sg] += (double) x * x;
        }
    if (verbose)
        for (size_t sg = 0; sg < 40; ++sg) std::cout << "  seg " << sg << ": " << 10.0 * std::log10 (segE[sg] / std::max (segS[sg], 1e-20)) << " dB" << std::endl;
    return 10.0 * std::log10 (sig / std::max (err, 1e-20));
}

static void testIdentity()
{
    // Analyse + render through the bare engine at speed 1: must equal the input, delayed by kN/2.
    const double snrSong = identitySnr (song (3.0)), snrSine = identitySnr (sine (440.0, 2.0, 0.3f, 2));
    check (snrSong > 45.0 && snrSine > 45.0, "speed 1, nothing painted: output = the sample (delayed by " + juce::String (kN / 2)
                                                 + " samples), error " + fmt (-snrSong, 1) + " dB (song), " + fmt (-snrSine, 1) + " dB (sine)");
}

static void testFastFft()
{
    // Nebula's own inverse FFT must match juce::dsp::FFT (which is scaled by 1/n; ours isn't).
    for (int order : { 12, 14 })
    {
        const int n = 1 << order;
        juce::dsp::FFT f (order);
        InverseFft mine (order);
        std::vector<juce::dsp::Complex<float>> a ((size_t) n), b ((size_t) n);
        juce::Random r (order);
        for (int i = 0; i < n; ++i) { a[(size_t) i] = { r.nextFloat() - 0.5f, r.nextFloat() - 0.5f }; mine.put (i, a[(size_t) i].real(), a[(size_t) i].imag()); }
        f.perform (a.data(), b.data(), true);
        mine.run();
        double err = 0, sig = 0;
        for (int i = 0; i < n; ++i)
        {
            const double er = mine.real()[i] / n - b[(size_t) i].real(), ei = mine.imag()[i] / n - b[(size_t) i].imag();
            err += er * er + ei * ei;
            sig += (double) std::norm (b[(size_t) i]);
        }
        check (10.0 * std::log10 (sig / std::max (err, 1e-30)) > 110.0, "Nebula's own inverse FFT (" + juce::String (n) + ") matches JUCE's: error "
                                                                          + fmt (10.0 * std::log10 (err / sig), 0) + " dB");
    }
}

static void testOnsetsFound()
{
    auto a = analyse (song (2.0), kSr);
    int count = 0;
    for (auto o : a->onset) count += o;
    // 4 beats per second over 2 s = 8 hits (+ maybe a few hat / pluck onsets)
    check (count >= 6 && count <= 20, "transients found in the song: " + juce::String (count) + " (expect ~8-16)");
}

static void testSpiralGeometry()
{
    // nearestS inverts the spiral; A4 = 440 Hz sits on the A ray (pitch class 9/12)
    float worst = 0;
    for (float s = 0.2f; s < 9.8f; s += 0.137f) worst = std::max (worst, std::abs (spiral::nearestS (spiral::xOf (s), spiral::yOf (s)) - s));
    check (worst < 1.0e-4f, "spiral: nearestS(point of s) = s (worst " + fmt (worst, 6) + ")");
    const float sA4 = (float) spiral::sOfHz (440.0);
    const float pc = spiral::pitchClassAt (spiral::xOf (sA4), spiral::yOf (sA4));
    check (std::abs (pc - 9.0f / 12.0f) < 1.0e-4f, "spiral: A4 lies on the A ray (pitch class " + fmt (pc * 12.0f, 3) + " / 12)");
    // pull well right on A4 at force 1 snaps a pitch a little off A to A exactly, push opens a gap
    spiral::Well w { spiral::xOf (sA4), spiral::yOf (sA4), 1.0f, 0.4f };
    const float sOff = sA4 + 0.4f / 12.0f;
    check (std::abs (sOff + spiral::wellShift (w, sOff) - sA4) < 0.05f / 12.0f, "pull well at 100 % snaps a pitch 40 cents away onto it");
    w.force = -1.0f;
    w.size = 0.9f; // a big push well: its lens spans more than a semitone
    const float below = sA4 - 1.0f / 12.0f;
    check (spiral::wellShift (w, below) < -0.9f / 12.0f, "push well at 100 %: a pitch a semitone below its note bends further down ("
                                                           + fmt (12.0f * spiral::wellShift (w, below), 2) + " st)");
    const auto on = spiral::wellEffect (std::array<spiral::Well, 1> { w }, sA4);
    check (std::abs (on.shift) < 1.0e-4f && on.gain < 0.25f, "push well: the note itself doesn't move but is dimmed (" + fmt (db (on.gain), 1) + " dB)");
    float worstJump = 0.0f; // the lens is smooth: no tearing anywhere around the note
    for (float d = -0.3f; d < 0.3f; d += 0.001f)
        worstJump = std::max (worstJump, std::abs (spiral::wellShift (w, sA4 + d + 0.001f) - spiral::wellShift (w, sA4 + d)));
    check (worstJump < 0.004f, "push well bends smoothly (largest step " + fmt (worstJump * 1200.0f, 2) + " cents per cent)");
}

// ---------------------------------------------------------------------------------------------- processor-level
static void testLoadAndPlay()
{
    Rig rig;
    check (rig.waitInstalled(), "built-in sound loads at start (plays before any file is dropped)");
    auto [l, r] = rig.render (1.5, { { 0.0, 60, 0.9f } });
    check (rms (l, 0.3, 1.5) > 0.01f, "built-in sound: a note makes sound (" + fmt (db (rms (l, 0.3, 1.5)), 1) + " dB)");
    check (rig.load (sine (440.0, 2.0), "sine440"), "a WAV file loads");
    auto [l2, r2] = rig.render (1.5, { { 0.0, 60, 1.0f } });
    check (std::abs (peakHz (l2, 0.3) - 440.0f) < 1.0f, "C4 plays the sample at its own pitch: " + fmt (peakHz (l2, 0.3)) + " Hz");
    auto a = rig.p.getAnalysis();
    check (a != nullptr && ! a->isDemo && std::abs (a->seconds() - 2.0) < 0.01, "analysis knows the file (2.00 s)");
    // a missing file: falls back to the built-in sound and says so
    rig.p.loadFile (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("does-not-exist.wav"));
    std::this_thread::sleep_for (std::chrono::milliseconds (20));
    rig.waitInstalled();
    check (rig.p.getProblem().contains ("not found") && rig.p.getAnalysis()->isDemo, "missing file -> built-in sound + a message");
}

static void testLatencyAndTiming()
{
    Rig rig;
    juce::AudioBuffer<float> click (1, (int) kSr);
    click.clear();
    for (int i = 0; i < 48; ++i) click.setSample (0, 2400 + i, 0.5f * std::sin (kPi * i / 48.0f));
    rig.load (click, "click");
    auto [l, r] = rig.render (1.0, { { 0.1, 60, 1.0f } });
    size_t at = 0;
    float m = 0;
    for (size_t i = 0; i < l.size(); ++i) if (std::abs (l[i]) > m) { m = std::abs (l[i]); at = i; }
    const double expect = 0.1 + 0.05 + 24.0 / kSr + latencySec();
    check (std::abs (at / kSr - expect) < 0.002, "note timing: click at " + fmt (at / kSr * 1000, 1) + " ms (expect " + fmt (expect * 1000, 1)
                                                    + " ms incl. the reported latency " + juce::String (rig.p.getLatencySamples()) + ")");
}

static double soundEnds (const Sig& s, float thresholdDb = -50.0f)
{
    for (int w = (int) (s.size() / 480) - 1; w >= 0; --w)
        if (db (rms (s, w * 0.01, w * 0.01 + 0.01)) > thresholdDb) return w * 0.01 + 0.01;
    return 0.0;
}

static void testSpeed()
{
    // 2 s tone, no loop: at 0.5x it lasts 4 s, at 2x 1 s - pitch unchanged.
    for (float sp : { 0.5f, 2.0f })
    {
        Rig rig ({ { ids::speed, sp }, { ids::loop, 0.0f }, { ids::release, 0.02f } });
        rig.load (sine (440.0, 2.0), "sine2s");
        auto [l, r] = rig.render (5.5, { { 0.0, 60, 1.0f } });
        const double end = soundEnds (l) - latencySec();
        check (std::abs (end - 2.0 / sp) < 0.12, "SPEED " + fmt (sp, 1) + "x: a 2 s sample lasts " + fmt (end) + " s (expect " + fmt (2.0 / sp) + ")");
        const float hz = peakHz (l, 0.3);
        check (std::abs (hz - 440.0f) < 1.5f, "SPEED " + fmt (sp, 1) + "x keeps the pitch: " + fmt (hz) + " Hz");
    }
    // speed 0 = frozen, keeps sounding
    Rig rig ({ { ids::speed, 0.0f }, { ids::loop, 0.0f } });
    rig.load (mix (sine (440.0, 0.6), sine (660.0, 2.0, 0.0f)), "short");
    auto [l, r] = rig.render (3.0, { { 0.0, 60, 1.0f } });
    check (rms (l, 2.5, 3.0) > 0.5f * rms (l, 0.2, 0.5) && rms (l, 0.2, 0.5) > 0.05f, "SPEED 0 freezes: still sounding after 3 s ("
                                                                                       + fmt (db (rms (l, 2.5, 3.0)), 1) + " dB)");
}

static void testPitch()
{
    Rig rig ({ { ids::speed, 1.0f } });
    rig.load (sine (440.0, 2.0), "sine440p");
    auto [l, r] = rig.render (1.2, { { 0.0, 72, 1.0f } });
    check (std::abs (peakHz (l, 0.3) - 880.0f) < 2.0f, "C5 plays an octave up: " + fmt (peakHz (l, 0.3)) + " Hz");
    rig.apply ({ { ids::tune, 7.0f } });
    auto [l2, r2] = rig.render (1.2, { { 0.0, 60, 1.0f } });
    const float want = 440.0f * std::exp2 (7.0f / 12.0f);
    check (std::abs (peakHz (l2, 0.4) - want) < 2.0f, "TUNE +7: " + fmt (peakHz (l2, 0.4)) + " Hz (expect " + fmt (want) + ")");
    // other sample rate: a 44.1 kHz file plays at the right pitch and speed at 48 kHz
    Rig rig2 ({ { ids::loop, 0.0f }, { ids::release, 0.02f } });
    juce::AudioBuffer<float> s441 (1, 88200);
    for (int i = 0; i < 88200; ++i) s441.setSample (0, i, 0.3f * std::sin (2.0f * kPi * 440.0f * i / 44100.0f) * std::min (1.0f, (88200 - i) / 200.0f));
    rig2.load (s441, "sr441", 44100.0);
    auto [l3, r3] = rig2.render (3.0, { { 0.0, 60, 1.0f } });
    check (std::abs (peakHz (l3, 0.3) - 440.0f) < 1.5f && std::abs (soundEnds (l3) - latencySec() - 2.0) < 0.12,
           "44.1 kHz file at 48 kHz: " + fmt (peakHz (l3, 0.3)) + " Hz, lasts " + fmt (soundEnds (l3) - latencySec()) + " s");
}

static void testSpeedCurve()
{
    // "slow -> fast": log2 rate from -2 to +1 along the sample. Duration = len * integral of 2^-(...) dt.
    Rig rig ({ { ids::loop, 0.0f }, { ids::release, 0.02f } });
    rig.load (sine (440.0, 3.0), "sine3s");
    rig.p.setCurveShape (1);
    auto [l, r] = rig.render (7.5, { { 0.0, 60, 1.0f } });
    const double expect = 3.0 * (std::exp2 (2.0) - std::exp2 (-1.0)) / (3.0 * std::log (2.0));
    const double end = soundEnds (l) - latencySec();
    check (std::abs (end - expect) / expect < 0.06, "speed curve 0.25x -> 2x: 3 s sample lasts " + fmt (end) + " s (expect " + fmt (expect) + ")");
    check (std::abs (peakHz (l, 0.5) - 440.0f) < 2.0f, "speed curve keeps the pitch: " + fmt (peakHz (l, 0.5)) + " Hz");
    rig.apply ({ { ids::curve, 0.0f } });
    auto [l2, r2] = rig.render (4.0, { { 0.0, 60, 1.0f } });
    check (std::abs (soundEnds (l2) - latencySec() - 3.0) < 0.12, "CURVE 0 ignores the curve: " + fmt (soundEnds (l2) - latencySec()) + " s");
}

static void testWells()
{
    // A tone at 452 Hz (~47 cents above A4). A pull well on A4's spot pulls it to 440; push moves it away.
    const float sA4 = (float) spiral::sOfHz (440.0);
    Rig rig;
    rig.load (sine (452.0, 3.0), "sine452");
    rig.apply ({ { ids::well (0, "x"), spiral::xOf (sA4) }, { ids::well (0, "y"), spiral::yOf (sA4) },
                 { ids::well (0, "force"), 100.0f }, { ids::well (0, "size"), 40.0f } });
    auto [l, r] = rig.render (1.5, { { 0.0, 60, 1.0f } });
    check (std::abs (peakHz (l, 0.6) - 440.0f) < 3.0f, "PULL well on A4 pulls a 452 Hz tone to " + fmt (peakHz (l, 0.6)) + " Hz");
    const float lvl = rms (l, 0.6, 1.4), lvlDry = 0.3f / std::sqrt (2.0f);
    check (db (lvl / lvlDry) > -1.5f && db (lvl / lvlDry) < 4.5f, "pulled tone keeps its level, blooming a little (" + fmt (db (lvl / lvlDry), 1) + " dB)");
    rig.apply ({ { ids::well (0, "force"), 50.0f } });
    auto [l2, r2] = rig.render (1.5, { { 0.0, 60, 1.0f } });
    const float half = peakHz (l2, 0.6);
    check (half > 441.0f && half < 451.0f, "PULL 50 %: half way (" + fmt (half) + " Hz)");
    // push: a G#4 (415 Hz) next to a push well on A4 bends further down; an A4 right on it is dimmed
    rig.load (sine (415.3, 3.0), "sine415w");
    rig.apply ({ { ids::well (0, "force"), -100.0f }, { ids::well (0, "size"), 90.0f } });
    auto [l3, r3] = rig.render (1.5, { { 0.0, 60, 1.0f } });
    const float pushed = peakHz (l3, 0.6);
    check (12.0f * std::log2 (pushed / 415.3f) < -0.8f, "PUSH well on A4 bends a G#4 (415 Hz) away, down to " + fmt (pushed) + " Hz");
    rig.load (sine (440.0, 3.0), "sine440w");
    auto [ld, rd] = rig.render (1.5, { { 0.0, 60, 1.0f } });
    const float dimmed = db (rms (ld, 0.6, 1.4) / lvlDry);
    check (dimmed < -8.0f && std::abs (peakHz (ld, 0.6) - 440.0f) < 3.0f, "PUSH well dims the note right on it (" + fmt (dimmed, 1) + " dB), without moving it");
    // three big pull wells on C, E, G = snap to a C major chord: A (440) goes to the nearest chord note, G (392)
    {
        Rig rc3;
        rc3.load (sine (440.0, 3.0), "sine440chord");
        const float sC = (float) spiral::sOfHz (523.25), sE = (float) spiral::sOfHz (329.63), sG = (float) spiral::sOfHz (392.0);
        rc3.apply ({ { ids::well (0, "x"), spiral::xOf (sC) }, { ids::well (0, "y"), spiral::yOf (sC) }, { ids::well (0, "force"), 100.0f }, { ids::well (0, "size"), 90.0f },
                    { ids::well (1, "x"), spiral::xOf (sE) }, { ids::well (1, "y"), spiral::yOf (sE) }, { ids::well (1, "force"), 100.0f }, { ids::well (1, "size"), 90.0f },
                    { ids::well (2, "x"), spiral::xOf (sG) }, { ids::well (2, "y"), spiral::yOf (sG) }, { ids::well (2, "force"), 100.0f }, { ids::well (2, "size"), 90.0f } });
        auto [lc, rcc] = rc3.render (1.5, { { 0.0, 60, 1.0f } });
        check (std::abs (peakHz (lc, 0.6) - 392.0f) < 6.0f, "3 big PULL wells on C, E, G snap A4 to the nearest chord note G4: " + fmt (peakHz (lc, 0.6)) + " Hz");
    }
    // far away the well does nothing
    rig.apply ({ { ids::well (0, "force"), 100.0f }, { ids::well (0, "x"), spiral::xOf (sA4 + 3.0f) }, { ids::well (0, "y"), spiral::yOf (sA4 + 3.0f) } });
    auto [l4, r4] = rig.render (1.5, { { 0.0, 60, 1.0f } });
    check (std::abs (peakHz (l4, 0.6) - 440.0f) < 1.0f, "a well 3 octaves away leaves the tone alone (" + fmt (peakHz (l4, 0.6)) + " Hz)");
}

static void paintAround (NebulaProcessor& p, double hz, float semis, float tone, float stretch)
{
    const float s0 = (float) spiral::sOfHz (hz);
    for (int c = 0; c < spiral::kCells; ++c)
        if (std::abs (spiral::cellS (c) - s0) < semis / 12.0f)
        {
            if (std::abs (tone) > 0.0f) p.canvas.tone[(size_t) c].store (tone);
            if (std::abs (stretch) > 0.0f) p.canvas.stretch[(size_t) c].store (stretch);
        }
}

static void testPaint()
{
    Rig rig;
    rig.load (mix (sine (440.0, 3.0, 0.2f), sine (1500.0, 3.0, 0.2f)), "two");
    auto [d, dr] = rig.render (1.2, { { 0.0, 60, 1.0f } });
    const float a0 = levelAt (d, 0.4, 440.0f), b0 = levelAt (d, 0.4, 1500.0f);
    paintAround (rig.p, 440.0, 1.0f, -1.0f, 0.0f);
    auto [e, er] = rig.render (1.2, { { 0.0, 60, 1.0f } });
    const float a1 = levelAt (e, 0.4, 440.0f), b1 = levelAt (e, 0.4, 1500.0f);
    check (db (a1 / a0) < -40.0f && std::abs (db (b1 / b0)) < 1.0f, "ERASE at A4: 440 Hz " + fmt (db (a1 / a0), 1) + " dB, 1500 Hz untouched ("
                                                                       + fmt (db (b1 / b0), 1) + " dB)");
    rig.apply ({ { ids::paint, 0.0f } });
    auto [f, fr] = rig.render (1.2, { { 0.0, 60, 1.0f } });
    check (std::abs (db (levelAt (f, 0.4, 440.0f) / a0)) < 1.0f, "PAINT 0 = as if nothing was painted");
    rig.apply ({ { ids::paint, 100.0f } });
    rig.p.canvas.clearPaint();
    paintAround (rig.p, 1500.0, 1.0f, 1.0f, 0.0f);
    auto [g, gr] = rig.render (1.2, { { 0.0, 60, 1.0f } });
    const float b2 = levelAt (g, 0.4, 1500.0f), sparkle = levelAt (g, 0.4, 3000.0f), sparkle0 = levelAt (d, 0.4, 3000.0f);
    check (db (b2 / b0) > 6.0f && db (b2 / b0) < 11.0f, "BRIGHT at 1500 Hz: +" + fmt (db (b2 / b0), 1) + " dB");
    check (db (sparkle / std::max (sparkle0, 1e-6f)) > 20.0f, "BRIGHT adds an octave-up sparkle at 3 kHz (+" + fmt (db (sparkle / std::max (sparkle0, 1e-6f)), 1) + " dB)");
}

static void testStretchPaint()
{
    // 1 s of 440 Hz + 1500 Hz, then 2 s silence (no loop). Stretch painted on 440 only: it keeps sounding after 1 s.
    juce::AudioBuffer<float> s = mix (mix (sine (440.0, 1.0, 0.2f), sine (1500.0, 1.0, 0.2f)), sine (100.0, 3.0, 0.0f));
    Rig rig ({ { ids::loop, 0.0f }, { ids::release, 0.05f } });
    rig.load (s, "stretch");
    paintAround (rig.p, 440.0, 1.0f, 0.0f, 1.0f);
    auto [l, r] = rig.render (2.5, { { 0.0, 60, 1.0f } });
    const float a = levelAt (l, 1.6, 440.0f), b = levelAt (l, 1.6, 1500.0f), a0 = levelAt (l, 0.3, 440.0f);
    check (db (a / a0) > -12.0f, "STRETCH (full) on 440 Hz: still there after the sample moved on (" + fmt (db (a / a0), 1) + " dB vs start)");
    check (db (b / a0) < -40.0f, "... while the unpainted 1500 Hz is gone (" + fmt (db (b / a0), 1) + " dB)");
    auto [lf, rf] = rig.render (5.0, { { 0.0, 60, 1.0f } });
    check (levelAt (lf, 4.2, 440.0f) > 0.25f * a0, "a frozen band keeps sounding while the key is held, even past the end (LOOP off)");
    // wipe the paint while it holds: the band rushes forward and ends, no click
    Rig rig2 ({ { ids::loop, 0.0f }, { ids::release, 0.05f } });
    rig2.load (s, "stretch2");
    paintAround (rig2.p, 440.0, 1.0f, 0.0f, 1.0f);
    bool wiped = false;
    auto [l2, r2] = rig2.render (4.0, { { 0.0, 60, 1.0f } }, [&] (double t) { if (t > 1.6 && ! wiped) { rig2.p.canvas.clearPaint(); wiped = true; } });
    check (levelAt (l2, 3.2, 440.0f) < 0.02f * a0, "wiping the stretch paint lets the band catch up and end");
}

static void testCloud()
{
    Rig rig;
    auto in = song (3.0);
    rig.load (in, "songc");
    auto [l0, r0] = rig.render (2.5, { { 0.0, 60, 1.0f } });
    rig.apply ({ { ids::cloud, 100.0f } });
    auto [l1, r1] = rig.render (2.5, { { 0.0, 60, 1.0f } });
    const float lv0 = rms (l0, 0.5, 2.4), lv1 = rms (l1, 0.5, 2.4);
    check (std::abs (db (lv1 / lv0)) < 4.0f, "CLOUD 100 keeps the level (" + fmt (db (lv1 / lv0), 1) + " dB)");
    double c = 0, e0 = 0, e1 = 0;
    for (size_t i = (size_t) (0.5 * kSr); i < (size_t) (2.4 * kSr); ++i) { c += (double) l0[i] * l1[i]; e0 += (double) l0[i] * l0[i]; e1 += (double) l1[i] * l1[i]; }
    const double corr = c / std::sqrt (e0 * e1 + 1e-20);
    check (std::abs (corr) < 0.3, "CLOUD 100 scrambles the waveform (correlation with clear " + fmt (corr) + ")");
    double lr = 0, ll = 0, rr = 0;
    for (size_t i = (size_t) (0.5 * kSr); i < (size_t) (2.4 * kSr); ++i) { lr += (double) l1[i] * r1[i]; ll += (double) l1[i] * l1[i]; rr += (double) r1[i] * r1[i]; }
    check (lr / std::sqrt (ll * rr + 1e-20) < 0.9, "CLOUD widens (L/R correlation " + fmt (lr / std::sqrt (ll * rr + 1e-20)) + ")");
}

static float maxJump (const Sig& s, double from, double to)
{
    float m = 0;
    for (size_t i = (size_t) (from * kSr) + 1; i < (size_t) (to * kSr) && i < s.size(); ++i) m = std::max (m, std::abs (s[i] - s[i - 1]));
    return m;
}

/// Click detector: the largest ratio (over 2 ms windows) of second-difference RMS to the signal's RMS around it
/// (20 ms). A sine of f Hz scores (2 pi f / sr)^2 (~0.004 at 400 Hz, 0.03 at 1.3 kHz); a click scores far higher.
static float clickScore (const Sig& s, double from, double to)
{
    float worst = 0;
    const int w = (int) (0.002 * kSr), big = (int) (0.02 * kSr);
    for (int a = (int) (from * kSr); a + big < (int) (to * kSr) && a + big < (int) s.size(); a += w)
    {
        double d2 = 0, e = 0;
        for (int i = a; i < a + w; ++i) { const double v = s[(size_t) i] - 2.0 * s[(size_t) i - 1] + s[(size_t) i - 2]; d2 += v * v; }
        for (int i = a - big / 2; i < a + big / 2; ++i) e += (double) s[(size_t) std::max (0, i)] * s[(size_t) std::max (0, i)];
        if (e > 1e-10) worst = std::max (worst, (float) std::sqrt ((d2 / w) / (e / big)));
    }
    return worst;
}

static void testLiveChangesNoClicks()
{
    // Hold a note; jump wells, paint, speed, cloud, tune mid-note: the biggest sample-to-sample step stays near that of the steady tone.
    Rig rig;
    rig.load (sine (300.0, 4.0, 0.3f), "sine300");
    auto [base, br] = rig.render (2.0, { { 0.0, 60, 1.0f } });
    const float ref = maxJump (base, 0.3, 1.9);
    const float sA = (float) spiral::sOfHz (310.0);
    auto [l, r] = rig.render (3.0, { { 0.0, 60, 1.0f } }, [&] (double t) {
        if (std::abs (t - 0.5) < 0.006) rig.apply ({ { ids::well (1, "x"), spiral::xOf (sA) }, { ids::well (1, "y"), spiral::yOf (sA) }, { ids::well (1, "force"), 100.0f } });
        if (std::abs (t - 1.0) < 0.006) paintAround (rig.p, 300.0, 2.0f, 1.0f, 0.0f);
        if (std::abs (t - 1.5) < 0.006) rig.apply ({ { ids::speed, 0.2f }, { ids::tune, 5.0f } });
        if (std::abs (t - 2.0) < 0.006) rig.apply ({ { ids::cloud, 80.0f }, { ids::well (1, "force"), -100.0f } });
    });
    Sig clicked = base;
    for (size_t i = (size_t) (1.0 * kSr); i < clicked.size(); ++i) clicked[i] *= 0.7f; // a 3 dB step = a click
    check (clickScore (clicked, 0.3, 1.9) > 0.04f, "(click detector self-check: a sudden 3 dB step scores " + fmt (clickScore (clicked, 0.3, 1.9), 3) + ")");
    const float cs = clickScore (l, 0.3, 2.9), cs0 = clickScore (base, 0.3, 1.9);
    check (cs < 0.02f, "live changes (well, paint, speed, tune, cloud) on a held note don't click (click score " + fmt (cs, 4)
                           + ", steady tone " + fmt (cs0, 4) + ", a 3 dB step scores > 0.04)");
    juce::ignoreUnused (ref);
    const float hz = peakHz (l, 0.8, 100, 1000);
    check (hz > 304.0f && hz < 311.0f, "a held 300 Hz note is pulled live towards the new 310 Hz well (" + fmt (hz) + " Hz)");
}

static void testLoopAndRelease()
{
    Rig rig ({ { ids::loop, 1.0f }, { ids::release, 0.2f } });
    rig.load (sine (440.0, 0.5), "short440");
    auto [l, r] = rig.render (3.0, { { 0.0, 60, 1.0f }, { 2.0, 60, 0.0f } });
    check (rms (l, 1.5, 1.9) > 0.05f, "LOOP: a 0.5 s sample keeps sounding while the key is held");
    check (rms (l, 2.5, 3.0) < 1.0e-4f && rig.p.getEngine().activeVoices() == 0, "note-off: fades within RELEASE and the voice ends");
    rig.apply ({ { ids::loop, 0.0f } });
    auto [l2, r2] = rig.render (2.0, { { 0.0, 60, 1.0f } });
    check (rms (l2, 1.2, 2.0) < 1.0e-4f, "LOOP off: the sample plays once and stops even if the key is held");
}

static void testPolyphonyAndSafety()
{
    Rig rig ({ { ids::cloud, 60.0f }, { ids::well (0, "force"), -100.0f }, { ids::well (1, "force"), 100.0f }, { ids::well (2, "force"), 100.0f },
               { ids::well (3, "force"), -100.0f }, { ids::well (0, "size"), 100.0f }, { ids::well (1, "size"), 100.0f } });
    rig.load (song (3.0), "songp");
    for (int c = 0; c < spiral::kCells; ++c) rig.p.canvas.tone[(size_t) c].store (1.0f);
    std::vector<Event> ev;
    for (int i = 0; i < 12; ++i) ev.push_back ({ 0.05 * i, 48 + i * 3, 1.0f });
    auto [l, r] = rig.render (3.0, ev);
    bool finite = true;
    float peak = 0;
    for (size_t i = 0; i < l.size(); ++i)
    {
        finite = finite && std::isfinite (l[i]) && std::isfinite (r[i]);
        peak = std::max ({ peak, std::abs (l[i]), std::abs (r[i]) });
    }
    check (finite && peak <= pvst::SafetyStage::kCeiling + 1e-6f && rig.p.safetyFaults() == 0,
           "12 notes, full BRIGHT everywhere, wells at 100 %: finite, peak " + fmt (db (peak), 1) + " dBFS");
    check (rig.p.getEngine().activeVoices() == Engine::kVoices, "voices are capped at 8 (oldest stolen)");
}

static void testGrowAndState()
{
    Rig rig;
    rig.load (sine (440.0, 2.0), "sinegrow");
    rig.apply ({ { ids::well (0, "force"), 50.0f }, { ids::cloud, 20.0f } });
    paintAround (rig.p, 440.0, 1.0f, 0.5f, 0.0f);
    const auto parent = rig.p.capture();
    rig.p.grow();
    check (rig.p.numChildren() == 4, "GROW makes 4 children");
    int different = 0;
    for (int i = 0; i < 4; ++i)
    {
        const auto& c = rig.p.child (i);
        double d = std::abs (c.cloud - parent.cloud) + std::abs (c.speed - parent.speed) * 10.0;
        for (size_t k = 0; k < c.wells.size(); ++k) d += std::abs (c.wells[k] - parent.wells[k]);
        for (size_t k = 0; k < c.tone.size(); ++k) d += std::abs (c.tone[k] - parent.tone[k]) * 0.1;
        different += d > 1.0 ? 1 : 0;
    }
    check (different == 4, "all 4 children differ from the parent");
    rig.p.adopt (2);
    check (std::abs (rig.p.value (ids::cloud) - rig.p.child (2).cloud) < 0.2f && rig.p.adoptedChild() == 2, "adopt: the child's settings become the sound");
    rig.p.backToParent();
    check (std::abs (rig.p.value (ids::cloud) - 20.0f) < 0.2f && std::abs (rig.p.canvas.tone[(size_t) spiral::cellOfS ((float) spiral::sOfHz (440.0))].load() - 0.5f) < 1e-3f,
           "BACK restores the parent (params + paint)");
    juce::Random r (1);
    const auto same = NebulaProcessor::mutate (parent, 0.0f, r);
    double d0 = 0;
    for (size_t k = 0; k < same.wells.size(); ++k) d0 += std::abs (same.wells[k] - parent.wells[k]);
    check (d0 < 1e-3 && std::abs (same.speed - parent.speed) < 1e-3f, "WILD 0: wells and speed stay the same");
    // the children play
    rig.p.adopt (0);
    auto [l, rr] = rig.render (1.0, { { 0.0, 60, 1.0f } });
    check (rms (l, 0.3, 1.0) > 1e-3f, "an adopted child plays");

    // state round trip (paint, curve, params, file)
    rig.p.setCurveShape (3);
    juce::MemoryBlock mb;
    rig.p.getStateInformation (mb);
    Rig other;
    other.p.setStateInformation (mb.getData(), (int) mb.getSize());
    other.waitInstalled();
    bool same2 = true;
    for (size_t i = 0; i < rig.p.canvas.tone.size(); ++i) same2 = same2 && std::abs (rig.p.canvas.tone[i].load() - other.p.canvas.tone[i].load()) < 1e-6f;
    for (size_t i = 0; i < rig.p.canvas.curve.size(); ++i) same2 = same2 && std::abs (rig.p.canvas.curve[i].load() - other.p.canvas.curve[i].load()) < 1e-6f;
    same2 = same2 && std::abs (other.p.value (ids::well (0, "force")) - rig.p.value (ids::well (0, "force"))) < 1e-4f;
    check (same2, "state: paint, speed curve and parameters come back");
    auto a = other.p.getAnalysis();
    check (a != nullptr && juce::String (a->path).endsWith ("nebula-test-sinegrow.wav"), "state: the sample file comes back");
}

static void testMonoOut()
{
    Rig rig ({}, 1);
    rig.load (sine (440.0, 1.0), "mono");
    auto [l, r] = rig.render (1.0, { { 0.0, 60, 1.0f } });
    check (rms (l, 0.3, 0.9) > 0.05f, "mono output works");
}

static void testDisplay()
{
    Rig rig;
    rig.load (sine (440.0, 2.0), "disp");
    auto& e = rig.p.getEngine();
    e.requestDisplay(); // the editor does this while it is open
    rig.render (0.6, { { 0.0, 60, 1.0f } });
    int best = 0;
    for (int d = 0; d < kDisplayBins; ++d) if (e.display[(size_t) d].load() > e.display[(size_t) best].load()) best = d;
    const float sBest = ((float) best + 0.5f) * spiral::kOctaves / kDisplayBins;
    check (std::abs (sBest - (float) spiral::sOfHz (440.0)) < 0.05f, "the spiral display lights up at A4 for a 440 Hz sample");
    check (e.playhead[0].load() >= 0.0f, "playhead published for the ring");
}


// ---------------------------------------------------------------------------------------------- v0.2
/// 2 s of 440 Hz, then 2 s of 660 Hz (so where in the sample we are can be heard).
static juce::AudioBuffer<float> twoHalves()
{
    auto a = sine (440.0, 2.0), b = sine (660.0, 2.0);
    juce::AudioBuffer<float> o (1, a.getNumSamples() + b.getNumSamples());
    o.copyFrom (0, 0, a, 0, 0, a.getNumSamples());
    o.copyFrom (0, a.getNumSamples(), b, 0, 0, b.getNumSamples());
    return o;
}

static void testRegion()
{
    Rig rig ({ { ids::loop, 0.0f } });
    rig.load (twoHalves(), "halves");
    rig.apply ({ { ids::start, 50.0f } });
    auto [l, r] = rig.render (1.0, { { 0.0, 60, 1.0f } });
    check (std::abs (peakHz (l, 0.2) - 660.0f) < 3.0f, "START 50 %: the note starts half way into the sample (" + fmt (peakHz (l, 0.2)) + " Hz)");
    rig.apply ({ { ids::start, 0.0f }, { ids::end, 50.0f } });
    auto [l2, r2] = rig.render (3.0, { { 0.0, 60, 1.0f } });
    check (std::abs (peakHz (l2, 0.5) - 440.0f) < 3.0f && rms (l2, 2.4, 3.0) < 1.0e-3f,
           "END 50 % (LOOP off): only the first half plays, then it stops (" + fmt (db (rms (l2, 2.4, 3.0)), 0) + " dB after)");
    // LOOP inside the region: 25..50 % keeps playing the 440 Hz part forever
    rig.apply ({ { ids::loop, 1.0f }, { ids::start, 25.0f }, { ids::end, 50.0f } });
    auto [l3, r3] = rig.render (4.0, { { 0.0, 60, 1.0f } });
    check (std::abs (peakHz (l3, 3.0) - 440.0f) < 3.0f && rms (l3, 3.0, 3.6) > 0.05f, "LOOP inside START..END keeps cycling that part (440 Hz at 3 s)");
    check (levelAt (l3, 3.0, 660.0f) < 0.05f * levelAt (l3, 3.0, 440.0f), "... and never reaches the part after END");
    // moving END while a note holds (live): no click
    rig.apply ({ { ids::start, 0.0f }, { ids::end, 100.0f } });
    auto [l4, r4] = rig.render (3.0, { { 0.0, 60, 1.0f } }, [&] (double t) {
        if (std::abs (t - 1.0) < 0.006) rig.apply ({ { ids::end, 30.0f } });
    });
    check (clickScore (l4, 0.3, 2.8) < 0.03f, "moving END under a held note doesn't click (score " + fmt (clickScore (l4, 0.3, 2.8), 4) + ")");
}

static void testScrub()
{
    Rig rig;
    rig.load (twoHalves(), "halvesScrub");
    auto [l, r] = rig.render (2.0, { { 0.0, 60, 1.0f } }, [&] (double t) {
        rig.p.setScrub (t > 0.5 ? 0.8f : -1.0f); // grab the playhead at 0.5 s and hold it at 80 %
    });
    rig.p.setScrub (-1.0f);
    check (std::abs (peakHz (l, 1.2) - 660.0f) < 3.0f, "scrub: holding the playhead at 80 % plays what is there (" + fmt (peakHz (l, 1.2)) + " Hz)");
    const float hold = rig.p.getEngine().playhead[0].load();
    check (std::abs (hold - 0.8f) < 0.02f, "scrub: the playhead sits where the hand holds it (" + fmt (hold, 3) + ")");
    check (clickScore (l, 0.3, 1.9) < 0.05f, "scrub doesn't click (score " + fmt (clickScore (l, 0.3, 1.9), 4) + ")");
}

static void testDrift()
{
    const float sA4 = (float) spiral::sOfHz (440.0);
    Rig rig ({ { ids::well (0, "x"), spiral::xOf (sA4) }, { ids::well (0, "y"), spiral::yOf (sA4) }, { ids::well (0, "force"), 100.0f },
               { ids::well (0, "size"), 40.0f }, { ids::drift, 100.0f } });
    rig.load (sine (452.0, 12.0), "drift");
    float minX = 9.0f, maxX = -9.0f;
    auto [l, r] = rig.render (10.0, { { 0.0, 60, 1.0f } }, [&] (double) {
        const float x = rig.p.getEngine().wellDrawX[0].load();
        minX = std::min (minX, x);
        maxX = std::max (maxX, x);
    });
    check (maxX - minX > 0.02f, "DRIFT: the well sways (x moved " + fmt (maxX - minX, 3) + ")");
    float lo = 1.0e9f, hi = 0.0f;
    for (double t = 1.0; t < 9.0; t += 1.0) { const float f = peakHz (l, t); lo = std::min (lo, f); hi = std::max (hi, f); }
    check (hi - lo > 2.0f && lo > 400.0f && hi < 480.0f, "DRIFT: the pulled tone wanders with it (" + fmt (lo) + " .. " + fmt (hi) + " Hz)");
    check (clickScore (l, 0.5, 9.5) < 0.03f, "DRIFT is smooth (click score " + fmt (clickScore (l, 0.5, 9.5), 4) + ")");
}

static void testCloudQuality()
{
    // Paulstretch keeps a tone a tone: the cloud of a 440 Hz sine stays a narrow line (v0.1's cloud smeared it).
    Rig rig ({ { ids::cloud, 100.0f }, { ids::speed, 0.25f } });
    rig.load (sine (440.0, 4.0), "cloudq");
    auto [l, r] = rig.render (3.0, { { 0.0, 60, 1.0f } });
    const auto m = spectrum (l, 1.0);
    const double binHz = kSr / 32768.0;
    double near = 0, all = 0;
    for (size_t k = 1; k < m.size(); ++k)
    {
        const double e = (double) m[k] * m[k];
        all += e;
        if (std::abs (k * binHz - 440.0) < 15.0) near += e;
    }
    check (near / all > 0.95, "CLOUD keeps a tone a narrow line: " + fmt (100.0 * near / all, 1) + " % of the energy within 15 Hz of 440");
    // frozen cloud (SPEED 0) of a real sound: keeps sounding, level steady (no pumping)
    {
        Rig rf ({ { ids::cloud, 100.0f }, { ids::speed, 0.0f }, { ids::start, 30.0f } });
        rf.load (song (4.0), "cloudfreeze");
        auto [l2, r2] = rf.render (4.0, { { 0.0, 60, 1.0f } });
        float lo = 1.0f, hi = 0.0f;
        for (double t = 0.5; t < 3.7; t += 0.25) { const float v = rms (l2, t, t + 0.25); lo = std::min (lo, v); hi = std::max (hi, v); }
        check (lo > 0.01f && db (hi / lo) < 5.0f, "frozen CLOUD sounds on, steady (level varies " + fmt (db (hi / lo), 1) + " dB over 0.25 s windows)");
    }
    // the cloud is there at once (pre-filled), not fading in over a second like a reverb
    auto [l3, r3] = rig.render (1.0, { { 0.0, 60, 1.0f } });
    const float early = rms (l3, latencySec() + 0.02, latencySec() + 0.12), later = rms (l3, 0.6, 0.9);
    check (db (early / later) > -7.5f, "CLOUD starts with the note (first 100 ms at " + fmt (db (early / later), 1) + " dB of steady)");
}

static void testSeedsStable()
{
    Rig rig;
    rig.load (sine (330.0, 2.0), "seeds");
    rig.apply ({ { ids::wild, 80.0f }, { ids::well (0, "force"), 60.0f } });
    rig.p.grow();
    rig.p.adopt (1);
    rig.apply ({ { ids::cloud, 77.0f } }); // a change made while on seed B
    rig.p.adopt (3);
    const float onD = rig.p.value (ids::cloud);
    rig.p.adopt (1);
    check (std::abs (rig.p.value (ids::cloud) - 77.0f) < 0.2f, "seeds remember your edits: B -> D -> B gives your B back");
    rig.p.adopt (3);
    check (std::abs (rig.p.value (ids::cloud) - onD) < 0.2f, "... and D is still D");
    const float before = rig.p.value (ids::well (0, "x"));
    rig.p.adopt (3);
    check (std::abs (rig.p.value (ids::well (0, "x")) - before) < 1e-6f, "clicking the seed you are on changes nothing");
    // GROW never puts a well outside the spiral, even at WILD 100
    juce::Random rng (7);
    NebulaProcessor::Genome g = rig.p.capture();
    for (int w = 0; w < kWells; ++w) { g.wells[(size_t) (w * 4)] = 0.8f; g.wells[(size_t) (w * 4 + 1)] = 0.6f; g.wells[(size_t) (w * 4 + 2)] = 80.0f; }
    float worst = 0.0f, inner = 1.0f;
    for (int i = 0; i < 300; ++i)
    {
        const auto c = NebulaProcessor::mutate (g, 1.0f, rng);
        for (int w = 0; w < kWells; ++w)
            if (std::abs (c.wells[(size_t) (w * 4 + 2)]) > 1.0f)
            {
                const float rr = std::hypot (c.wells[(size_t) (w * 4)], c.wells[(size_t) (w * 4 + 1)]);
                worst = std::max (worst, rr);
                inner = std::min (inner, rr);
            }
    }
    check (worst <= spiral::kOuter - 0.04f && inner >= spiral::kInner, "GROW keeps every well inside the spiral (radius " + fmt (inner, 2) + " .. " + fmt (worst, 2) + ")");
}

// ---------------------------------------------------------------------------------------------- bench, demos, snapshot
static void bench()
{
    for (int order : { 12, 14 })
    {
        juce::dsp::FFT f (order);
        InverseFft mine (order);
        const int n = 1 << order, reps = order == 12 ? 4000 : 1000;
        std::vector<juce::dsp::Complex<float>> a ((size_t) n), b ((size_t) n);
        for (int i = 0; i < n; ++i) a[(size_t) i] = { (float) (i % 7), (float) (i % 3) };
        auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int r = 0; r < reps; ++r) f.perform (a.data(), b.data(), true);
        const double tJuce = (juce::Time::getMillisecondCounterHiRes() - t0) * 1000.0 / reps;
        t0 = juce::Time::getMillisecondCounterHiRes();
        for (int r = 0; r < reps; ++r)
        {
            for (int i = 0; i < n; ++i) mine.put (i, a[(size_t) i].real(), a[(size_t) i].imag());
            mine.run();
        }
        const double tMine = (juce::Time::getMillisecondCounterHiRes() - t0) * 1000.0 / reps;
        std::cout << "bench: inverse complex FFT " << n << ": juce " << fmt (tJuce, 1) << " us, Nebula's own " << fmt (tMine, 1) << " us (incl. filling it)" << std::endl;
    }
    auto run = [] (const char* what, const Settings& s, int voices, bool stretch)
    {
        Rig rig (s);
        rig.load (song (4.0), "bench");
        if (stretch) paintAround (rig.p, 300.0, 6.0f, 0.0f, 0.6f);
        std::vector<Event> ev;
        for (int i = 0; i < voices; ++i) ev.push_back ({ 0.0, 48 + i * 2, 1.0f });
        rig.render (0.5, ev); // warm up
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        rig.resetVoices = false;
        rig.render (10.0, {});
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        std::cout << "bench: " << what << ": 10 s of audio in " << (int) ms << " ms = " << fmt (ms / 100.0, 2) << " % of one core" << std::endl;
    };
    run ("1 voice, plain", {}, 1, false);
    run ("8 voices, plain", {}, 8, false);
    run ("8 voices, cloud 40 + stretch + well (v0.1 bench: 12.4 %)", { { ids::cloud, 40.0f }, { ids::well (0, "force"), 80.0f } }, 8, true);
    run ("8 voices, cloud 100", { { ids::cloud, 100.0f } }, 8, false);
    run ("8 voices, cloud 40", { { ids::cloud, 40.0f } }, 8, false);
    run ("8 voices, stretch paint", {}, 8, true);
    run ("8 voices, well", { { ids::well (0, "force"), 80.0f } }, 8, false);
}

static void writeOut (const juce::File& dir, const juce::String& name, const Sig& l, const Sig& r)
{
    juce::AudioBuffer<float> b (2, (int) l.size());
    // normalise to -3 dBFS peak for listening
    float peak = 1e-6f;
    for (size_t i = 0; i < l.size(); ++i) peak = std::max ({ peak, std::abs (l[i]), std::abs (r[i]) });
    const float g = 0.708f / peak;
    for (size_t i = 0; i < l.size(); ++i) { b.setSample (0, (int) i, l[i] * g); b.setSample (1, (int) i, r[i] * g); }
    auto f = dir.getChildFile (name + ".wav");
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (new juce::FileOutputStream (f));
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (kSr).withNumChannels (2).withBitsPerSample (24));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    std::cout << "wrote " << f.getFullPathName() << std::endl;
}

static void demos (const juce::File& dir)
{
    dir.createDirectory();
    auto in = song (4.0);
    const float sC5 = (float) spiral::sOfHz (523.25), sG4 = (float) spiral::sOfHz (392.0), sE4 = (float) spiral::sOfHz (329.63);
    struct Demo { const char* name; Settings s; std::function<void (NebulaProcessor&)> setup; double len; std::vector<Event> ev; };
    const std::vector<Event> hold { { 0.0, 60, 1.0f } };
    std::vector<Demo> list = {
        { "0_dry", { { ids::loop, 0.0f } }, {}, 4.5, hold },
        { "1_time_curve_quarter_to_double", { { ids::loop, 0.0f } }, [] (NebulaProcessor& p) { p.setCurveShape (1); }, 9.5, hold },
        { "2_swell_curve", { { ids::loop, 0.0f } }, [] (NebulaProcessor& p) { p.setCurveShape (3); }, 8.0, hold },
        { "3_cloud_stretch_0.2x", { { ids::speed, 0.2f }, { ids::cloud, 100.0f } }, {}, 12.0, hold },
        { "4_half_speed_clear", { { ids::speed, 0.5f }, { ids::loop, 0.0f } }, {}, 8.5, hold },
        { "5_pull_wells_C_E_G", { { ids::well (0, "x"), spiral::xOf (sC5) }, { ids::well (0, "y"), spiral::yOf (sC5) }, { ids::well (0, "force"), 90.0f }, { ids::well (0, "size"), 90.0f },
                                  { ids::well (1, "x"), spiral::xOf (sE4) }, { ids::well (1, "y"), spiral::yOf (sE4) }, { ids::well (1, "force"), 90.0f }, { ids::well (1, "size"), 90.0f },
                                  { ids::well (2, "x"), spiral::xOf (sG4) }, { ids::well (2, "y"), spiral::yOf (sG4) }, { ids::well (2, "force"), 90.0f }, { ids::well (2, "size"), 90.0f } },
          {}, 8.0, hold },
        { "6_push_lens_hole_at_A", { { ids::well (0, "x"), spiral::xOf ((float) spiral::sOfHz (220.0)) }, { ids::well (0, "y"), spiral::yOf ((float) spiral::sOfHz (220.0)) },
                                     { ids::well (0, "force"), -100.0f }, { ids::well (0, "size"), 100.0f } }, {}, 8.0, hold },
        { "7_stretch_paint_bass_frozen", { { ids::loop, 0.0f } }, [] (NebulaProcessor& p) { paintAround (p, 70.0, 14.0f, 0.0f, 1.0f); }, 6.0, hold },
        { "8_bright_highs_erase_mids", {}, [] (NebulaProcessor& p) { paintAround (p, 4000.0, 30.0f, 0.8f, 0.0f); paintAround (p, 300.0, 9.0f, -1.0f, 0.0f); }, 8.0, hold },
        { "9_chord_slow_cloud", { { ids::speed, 0.35f }, { ids::cloud, 55.0f }, { ids::release, 2.0f } }, {}, 10.0,
          { { 0.0, 60, 0.9f }, { 0.0, 64, 0.8f }, { 0.0, 67, 0.8f }, { 7.0, 60, 0.0f }, { 7.0, 64, 0.0f }, { 7.0, 67, 0.0f } } },
        { "11_frozen_cloud_speed0", { { ids::speed, 0.0f }, { ids::cloud, 100.0f }, { ids::start, 31.0f } }, {}, 10.0, hold },
        { "12_drift_wells_wobble", { { ids::well (0, "x"), spiral::xOf (sC5) }, { ids::well (0, "y"), spiral::yOf (sC5) }, { ids::well (0, "force"), 90.0f }, { ids::well (0, "size"), 80.0f },
                                     { ids::well (1, "x"), spiral::xOf (sE4) }, { ids::well (1, "y"), spiral::yOf (sE4) }, { ids::well (1, "force"), 90.0f }, { ids::well (1, "size"), 80.0f },
                                     { ids::drift, 100.0f }, { ids::speed, 0.5f } }, {}, 16.0, hold },
        { "13_loop_start25_end37", { { ids::start, 25.0f }, { ids::end, 37.5f }, { ids::speed, 0.7f } }, {}, 8.0, hold },
        { "14_bright_shimmer_in_cloud", { { ids::cloud, 60.0f }, { ids::speed, 0.3f } }, [] (NebulaProcessor& p) { paintAround (p, 1500.0, 30.0f, 0.6f, 0.0f); }, 10.0, hold },
    };
    for (auto& d : list)
    {
        Rig rig (d.s);
        rig.load (in, "demo");
        if (d.setup) d.setup (rig.p);
        auto [l, r] = rig.render (d.len, d.ev);
        writeOut (dir, d.name, l, r);
    }
    // GROW: 4 children of a starting sound (one pull well + a bit of cloud), 6 s each
    Rig rig ({ { ids::well (0, "x"), spiral::xOf (sC5) }, { ids::well (0, "y"), spiral::yOf (sC5) }, { ids::well (0, "force"), 60.0f },
               { ids::cloud, 15.0f }, { ids::wild, 70.0f } });
    rig.load (in, "demo");
    rig.p.grow();
    Sig L, R;
    for (int i = 0; i < 4; ++i)
    {
        rig.p.adopt (i);
        auto [l, r] = rig.render (6.0, { { 0.0, 60, 1.0f }, { 5.6, 60, 0.0f } });
        L.insert (L.end(), l.begin(), l.end());
        R.insert (R.end(), r.begin(), r.end());
    }
    writeOut (dir, "10_grow_children_A_to_D", L, R);
    // scrub: a hand drags the playhead back and forth (time follows, pitch stays)
    {
        Rig rs;
        rs.load (in, "demo");
        auto [l, r] = rs.render (8.0, hold, [&] (double t) {
            rs.p.setScrub (t < 1.0 ? -1.0f : (float) (0.5 + 0.35 * std::sin (6.2832 * 0.3 * (t - 1.0))));
        });
        rs.p.setScrub (-1.0f);
        writeOut (dir, "15_scrub_back_and_forth", l, r);
    }
    writeOut (dir, "src_song", [&] { Sig s; for (int i = 0; i < in.getNumSamples(); ++i) s.push_back (in.getSample (0, i)); return s; }(),
              [&] { Sig s; for (int i = 0; i < in.getNumSamples(); ++i) s.push_back (in.getSample (1, i)); return s; }());
}

static void snapshot (const juce::File& png)
{
    const float sC5 = (float) spiral::sOfHz (523.25), sA3 = (float) spiral::sOfHz (220.0);
    Rig rig ({ { ids::well (0, "x"), spiral::xOf (sC5) + 0.03f }, { ids::well (0, "y"), spiral::yOf (sC5) }, { ids::well (0, "force"), 80.0f }, { ids::well (0, "size"), 55.0f },
               { ids::well (1, "x"), spiral::xOf (sA3) }, { ids::well (1, "y"), spiral::yOf (sA3) - 0.02f }, { ids::well (1, "force"), -80.0f }, { ids::well (1, "size"), 70.0f },
               { ids::cloud, 25.0f }, { ids::speed, 0.6f }, { ids::start, 12.0f }, { ids::end, 81.0f }, { ids::drift, 30.0f } });
    rig.load (song (4.0), "snap");
    paintAround (rig.p, 3000.0, 5.0f, 0.7f, 0.0f);
    paintAround (rig.p, 6000.0, 3.0f, 0.4f, 0.0f);
    paintAround (rig.p, 800.0, 2.0f, -1.0f, 0.0f);
    paintAround (rig.p, 180.0, 3.0f, 0.0f, 0.8f);
    rig.p.setCurveShape (1);
    rig.p.grow();
    rig.p.adopt (1);
    rig.p.backToParent();
    rig.resetVoices = false;
    std::unique_ptr<juce::AudioProcessorEditor> ed (rig.p.createEditor());
    for (int i = 0; i < 24; ++i)
    {
        rig.render (0.04, i == 0 ? std::vector<Event> { { 0.0, 60, 1.0f }, { 0.0, 67, 0.8f } } : std::vector<Event> {});
        juce::MessageManager::getInstance()->runDispatchLoopUntil (35);
    }
    {
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 30; ++i) (void) ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        std::cout << "editor: one full frame takes " << fmt ((juce::Time::getMillisecondCounterHiRes() - t0) / 30.0, 1) << " ms (software rendering)" << std::endl;
        auto* fieldView = ed->getChildComponent (0);
        juce::Image frame (juce::Image::RGB, fieldView->getWidth(), fieldView->getHeight(), false);
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 30; ++i) { juce::Graphics fg (frame); fieldView->paintEntireComponent (fg, false); }
        std::cout << "editor: the field (what animates) takes " << fmt ((juce::Time::getMillisecondCounterHiRes() - t1) / 30.0, 1) << " ms per frame" << std::endl;
    }
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f); // 2x: crisp for people
    png.deleteFile();
    juce::FileOutputStream os (png);
    juce::PNGImageFormat().writeImageToStream (img, os);
    std::cout << "snapshot " << png.getFullPathName() << std::endl;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add (argv[i]);
    if (args.contains ("--snapshot")) { snapshot (juce::File::getCurrentWorkingDirectory().getChildFile (args[args.indexOf ("--snapshot") + 1])); return 0; }
    if (args.contains ("--bench")) { bench(); return 0; }
    if (args.contains ("--prof")) // one busy scenario, for a profiler (valgrind --tool=callgrind)
    {
        Rig rig ({ { ids::cloud, 40.0f }, { ids::well (0, "force"), 80.0f } });
        rig.load (song (4.0), "prof");
        paintAround (rig.p, 300.0, 6.0f, 0.0f, 0.6f);
        std::vector<Event> ev;
        for (int i = 0; i < 4; ++i) ev.push_back ({ 0.0, 48 + i * 2, 1.0f });
        rig.render (2.0, ev);
        return 0;
    }
    if (args.contains ("--identity")) { std::cout << identitySnr (song (3.0), true) << std::endl; return 0; }
    if (args.contains ("--demos")) { demos (juce::File::getCurrentWorkingDirectory().getChildFile (args[args.indexOf ("--demos") + 1])); return 0; }
    testSpiralGeometry();
    testIdentity();
    testFastFft();
    testOnsetsFound();
    testLoadAndPlay();
    testLatencyAndTiming();
    testSpeed();
    testPitch();
    testSpeedCurve();
    testWells();
    testPaint();
    testStretchPaint();
    testCloud();
    testLiveChangesNoClicks();
    testLoopAndRelease();
    testPolyphonyAndSafety();
    testGrowAndState();
    testMonoOut();
    testDisplay();
    testRegion();
    testScrub();
    testDrift();
    testCloudQuality();
    testSeedsStable();
    if (args.contains ("--wav")) demos (juce::File::getCurrentWorkingDirectory().getChildFile (args[args.indexOf ("--wav") + 1]));
    std::cout << (checks - failures) << " / " << checks << " checks passed" << std::endl;
    return failures;
}
