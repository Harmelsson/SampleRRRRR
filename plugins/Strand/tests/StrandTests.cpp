// Strand — headless checks. Drives the real StrandProcessor: load a WAV, analyse, play via MIDI,
// measure the output's frequencies and levels.
//   StrandTests                   run all checks (exit code = number of failures)
//   StrandTests --wav dir         also write renders of the demo voice (original / snapped / ...)
//   StrandTests --snapshot x.png  also render the editor to a PNG (xvfb-run on Linux)
//   StrandTests --bench           print CPU use of 8 voices
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <iostream>
#include "PluginProcessor.h"
#include "StrandAnalysis.h"
#include "PartialView.h"

using namespace strand;

static int failures = 0, checks = 0;
static void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok) { ++failures; std::cout << "FAIL: " << what << std::endl; }
}
static void approx (double got, double want, double tol, const juce::String& what)
{
    check (std::abs (got - want) <= tol, what + ": got " + juce::String (got, 3) + ", want " + juce::String (want, 3) + " +-" + juce::String (tol, 3));
}

static const double kSr = 48000.0;

/// Strongest frequency between lo and hi Hz in a stretch of audio (Hann + parabolic peak).
static double peakHz (const std::vector<float>& x, int from, int len, double lo, double hi, float* ampOut = nullptr)
{
    const int order = 16, M = 1 << order;
    len = std::min ({ len, M, (int) x.size() - from });
    std::vector<float> buf ((size_t) (2 * M), 0.0f);
    double wsum = 0.0;
    for (int i = 0; i < len; ++i)
    {
        const float w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) len);
        buf[(size_t) i] = x[(size_t) (from + i)] * w;
        wsum += w;
    }
    juce::dsp::FFT fft (order);
    fft.performFrequencyOnlyForwardTransform (buf.data(), true);
    const double binHz = kSr / M;
    int best = (int) (lo / binHz);
    for (int k = (int) (lo / binHz); k <= (int) (hi / binHz); ++k) if (buf[(size_t) k] > buf[(size_t) best]) best = k;
    const double a = std::log (std::max (buf[(size_t) best - 1], 1.0e-12f)), b = std::log (std::max (buf[(size_t) best], 1.0e-12f)), c = std::log (std::max (buf[(size_t) best + 1], 1.0e-12f));
    const double d = 0.5 * (a - c) / (a - 2.0 * b + c);
    if (ampOut != nullptr) *ampOut = (float) (2.0 * buf[(size_t) best] / wsum);
    return (best + d) * binHz;
}

static float rms (const std::vector<float>& x, int from, int len)
{
    double e = 0.0;
    len = std::min (len, (int) x.size() - from);
    for (int i = 0; i < len; ++i) e += (double) x[(size_t) (from + i)] * x[(size_t) (from + i)];
    return (float) std::sqrt (e / std::max (1, len));
}

static juce::File writeWav (const std::vector<float>& x, double sr, const juce::String& name)
{
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (new juce::FileOutputStream (f));
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24));
    const float* chans[] = { x.data() };
    w->writeFromFloatArrays (chans, 1, (int) x.size());
    return f;
}

static std::vector<float> sines (std::initializer_list<std::pair<double, double>> parts, double seconds, double sr = 44100.0)
{
    std::vector<float> x ((size_t) (seconds * sr), 0.0f);
    for (auto [hz, amp] : parts)
        for (size_t i = 0; i < x.size(); ++i)
            x[i] += (float) (amp * std::sin (2.0 * juce::MathConstants<double>::pi * hz * (double) i / sr));
    // Short fades so the file has no clicks of its own.
    const int fade = (int) (0.01 * sr);
    for (int i = 0; i < fade; ++i) { x[(size_t) i] *= (float) i / fade; x[x.size() - 1 - (size_t) i] *= (float) i / fade; }
    return x;
}

struct Rig
{
    std::unique_ptr<StrandProcessor> proc;
    juce::MidiBuffer midi;
    static constexpr int block = 256;

    Rig()
    {
        proc = std::make_unique<StrandProcessor>();
        proc->setPlayConfigDetails (0, 2, kSr, block);
        proc->prepareToPlay (kSr, block);
        settle();
    }
    void settle() { proc->waitForAnalysis(); render (0.05); }
    void load (const juce::File& f) { proc->loadFile (f); settle(); }
    void set (const char* id, float v)
    {
        auto& p = proc->param (id);
        p.setValueNotifyingHost (p.convertTo0to1 (v));
    }
    void on (int note = 60, float vel = 1.0f) { midi.addEvent (juce::MidiMessage::noteOn (1, note, vel), 0); }
    void off (int note = 60) { midi.addEvent (juce::MidiMessage::noteOff (1, note), 0); }
    /// Renders `seconds`; returns the left channel (right goes to `right` if given).
    std::vector<float> render (double seconds, std::vector<float>* right = nullptr)
    {
        std::vector<float> out;
        juce::AudioBuffer<float> buf (2, block);
        const int blocks = (int) std::ceil (seconds * kSr / block);
        for (int b = 0; b < blocks; ++b)
        {
            buf.clear();
            proc->processBlock (buf, midi);
            midi.clear();
            out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + block);
            if (right) right->insert (right->end(), buf.getReadPointer (1), buf.getReadPointer (1) + block);
        }
        return out;
    }
    void silence() { off(); proc->engine.allNotesOff (true); render (0.05); }
};

static bool allFinite (const std::vector<float>& x, float* peak = nullptr)
{
    float p = 0.0f;
    for (float v : x) { if (! std::isfinite (v)) return false; p = std::max (p, std::abs (v)); }
    if (peak) *peak = p;
    return true;
}

static void saveWav (const juce::File& dir, const juce::String& name, const std::vector<float>& l, const std::vector<float>& r)
{
    dir.createDirectory();
    auto f = dir.getChildFile (name);
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (new juce::FileOutputStream (f));
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (kSr).withNumChannels (2).withBitsPerSample (16));
    const float* chans[] = { l.data(), r.data() };
    w->writeFromFloatArrays (chans, 2, (int) std::min (l.size(), r.size()));
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    // ---- 1. analysis finds exactly the sines that are there --------------------------------------
    {
        const auto x = sines ({ { 220.0, 0.3 }, { 330.5, 0.2 }, { 1000.0, 0.1 } }, 1.2);
        auto m = analyse (x.data(), (int) x.size(), 44100.0);
        check (m != nullptr && m->tracks.size() == 3, "three sines -> three partials (got " + juce::String (m ? (int) m->tracks.size() : -1) + ")");
        if (m && m->tracks.size() != 3)
            for (auto& t : m->tracks) std::cout << "  track start " << t.start << " len " << t.length() << " hz " << std::exp2 (t.centre) << " amp " << t.peakAmp << std::endl;
        if (m && m->tracks.size() == 3)
        {
            std::vector<std::pair<float, float>> found;
            for (auto& t : m->tracks) found.push_back ({ std::exp2 (t.centre), t.peakAmp });
            std::sort (found.begin(), found.end());
            approx (found[0].first, 220.0, 0.15, "partial 1 Hz");
            approx (found[1].first, 330.5, 0.2, "partial 2 Hz");
            approx (found[2].first, 1000.0, 0.5, "partial 3 Hz");
            approx (found[0].second, 0.3, 0.015, "partial 1 amplitude");
            approx (found[2].second, 0.1, 0.006, "partial 3 amplitude");
            approx (std::exp2 (m->basePitch), 220.0, 1.0, "fundamental estimate");
            float res = 0.0f;
            for (float v : m->residual) res = std::max (res, std::abs (v));
            check (res < 0.03f, "residual of pure sines is near silent (peak " + juce::String (res, 4) + ")");
        }
        // Noise alone must leave (almost) everything in the residual.
        std::vector<float> noise (44100);
        std::uint32_t rng = 1;
        for (auto& v : noise) { rng = rng * 1664525u + 1013904223u; v = ((float) (rng >> 8) / (float) (1u << 24) - 0.5f) * 0.4f; }
        auto mn = analyse (noise.data(), (int) noise.size(), 44100.0);
        const float inRms = rms (noise, 4000, 30000), resRms = rms (mn->residual, 4000, 30000);
        check (resRms > 0.5f * inRms && resRms < 1.1f * inRms, "noise stays in the residual (" + juce::String (resRms / inRms, 2) + " of the input)");
    }

    Rig r;

    // ---- 2. plain playback = the recording ---------------------------------------------------
    const auto threeSines = writeWav (sines ({ { 220.0, 0.3 }, { 330.5, 0.2 }, { 1000.0, 0.1 } }, 1.2), 44100.0, "strand_test_sines.wav");
    r.load (threeSines);
    check (r.proc->getModel() != nullptr && r.proc->getModel()->tracks.size() == 3, "file loaded through the processor");
    {
        r.on();
        auto y = r.render (1.0);
        float a = 0.0f;
        approx (peakHz (y, 9600, 28800, 150, 280, &a), 220.0, 0.3, "playback: 220 Hz partial");
        approx (a, 0.3, 0.03, "playback: its level");
        approx (peakHz (y, 9600, 28800, 280, 400), 330.5, 0.3, "playback: 330.5 Hz partial");
        approx (peakHz (y, 9600, 28800, 800, 1200), 1000.0, 0.5, "playback: 1000 Hz partial");
        r.silence();
    }

    // ---- 3. THE milestone: snap to 12-EDO ----------------------------------------------------------
    // 220 = A (on the grid). 330.5 Hz is 4 cents above E (329.63). 1000 Hz is between B (987.77) and C.
    for (int mode = 0; mode < 2; ++mode)
    {
        r.set (ids::snap, 1.0f);
        r.set (ids::snapMode, (float) mode);
        r.on();
        auto y = r.render (1.0);
        const juce::String tag = mode == 0 ? "snap (whole partial): " : "snap (every moment): ";
        approx (peakHz (y, 9600, 28800, 150, 280), 220.0, 0.2, tag + "A stays A");
        approx (peakHz (y, 9600, 28800, 280, 400), 329.628, 0.2, tag + "330.5 -> E 329.63");
        approx (peakHz (y, 9600, 28800, 800, 1200), 987.767, 0.4, tag + "1000 -> B 987.77");
        r.silence();
    }
    {
        // Half amount = half way (in pitch).
        r.set (ids::snapAmt, 50.0f);
        r.on();
        auto y = r.render (1.0);
        approx (peakHz (y, 9600, 28800, 800, 1200), std::sqrt (1000.0 * 987.767), 0.5, "snap amount 50 % = half way");
        r.silence();
        r.set (ids::snapAmt, 100.0f);
        // Another scale: 19 equal steps. Nearest 19-EDO step to 1000 Hz, anchored on C 261.63.
        r.set (ids::edo, 19.0f);
        const double step = std::round (std::log2 (1000.0 / 261.6255653) * 19.0);
        r.on();
        y = r.render (1.0);
        approx (peakHz (y, 9600, 28800, 800, 1200), 261.6255653 * std::exp2 (step / 19.0), 0.5, "19-EDO snap");
        r.silence();
        r.set (ids::edo, 12.0f);
    }
    {
        // LIVE: switching snap on while a note is held must retune it (the "everything is dynamic" rule).
        r.set (ids::snap, 0.0f);
        r.set (ids::loop, 1.0f);
        r.on();
        auto y1 = r.render (0.6);
        r.set (ids::snap, 1.0f);
        auto y2 = r.render (0.8);
        approx (peakHz (y1, 9600, 16000, 800, 1200), 1000.0, 0.8, "held note, snap off");
        approx (peakHz (y2, 14400, 20000, 800, 1200), 987.767, 0.8, "held note, snap switched on live");
        check (rms (y2, 30000, 4000) > 0.05f, "loop keeps the note sounding past the end of the file");
        r.silence();
        r.set (ids::loop, 0.0f);
        r.set (ids::snap, 0.0f);
    }

    // ---- 4. sampler behaviour ------------------------------------------------------------------
    {
        r.on (72); // an octave above the root key
        auto y = r.render (1.0);
        approx (peakHz (y, 9600, 28800, 300, 600), 440.0, 0.5, "key +12 = one octave up");
        check (rms (y, 40000, 4000) > 0.05f, "transposing does not shorten the sound");
        r.silence();

        r.set (ids::speed, 50.0f);
        r.on();
        y = r.render (2.2);
        approx (peakHz (y, 9600, 28800, 150, 280), 220.0, 0.3, "half speed keeps the pitch");
        check (rms (y, 96000, 4000) > 0.05f, "half speed = twice as long");
        r.silence();

        r.set (ids::speed, 0.0f);
        r.set (ids::start, 50.0f);
        r.on();
        y = r.render (3.0);
        check (rms (y, 135000, 4000) > 0.05f, "speed 0 = frozen, sounds as long as the key is held");
        r.off();
        y = r.render (1.5);
        check (rms (y, 60000, 4000) < 1.0e-4f, "release ends the note");
        r.silence();

        r.set (ids::speed, -100.0f);
        r.set (ids::start, 0.0f);
        r.on();
        y = r.render (0.8);
        approx (peakHz (y, 9600, 24000, 150, 280), 220.0, 0.3, "backwards plays (and keeps the pitch)");
        r.silence();
        r.set (ids::speed, 100.0f);

        // Spread: partials pulled apart around the fundamental (220): 1000 Hz -> 220 * (1000/220)^2.
        r.set (ids::spread, 200.0f);
        r.on();
        y = r.render (1.0);
        approx (peakHz (y, 9600, 28800, 3000, 6000), 220.0 * std::pow (1000.0 / 220.0, 2.0), 4.0, "spread 200 %");
        approx (peakHz (y, 9600, 28800, 150, 280), 220.0, 0.5, "spread leaves the fundamental");
        r.silence();
        r.set (ids::spread, 100.0f);

        // Width: every other partial left / right.
        r.set (ids::width, 100.0f);
        r.on();
        std::vector<float> right;
        y = r.render (1.0, &right);
        float l1, r1;
        peakHz (y, 9600, 28800, 150, 280, &l1); peakHz (right, 9600, 28800, 150, 280, &r1);
        check (std::max (l1, r1) > 20.0f * std::min (l1, r1), "width 100 %: a partial sits on one side only");
        r.silence();
        r.set (ids::width, 0.0f);
    }

    // ---- 5. hand edits + state -----------------------------------------------------------------
    {
        auto m = r.proc->getModel();
        int lowest = 0;
        for (int i = 0; i < 3; ++i) if (m->tracks[(size_t) i].centre < m->tracks[(size_t) lowest].centre) lowest = i;
        m->edits.offset[(size_t) lowest].store (7.0f); // a fifth up
        r.on();
        auto y = r.render (1.0);
        approx (peakHz (y, 9600, 28800, 300, 350), 220.0 * std::exp2 (7.0 / 12.0), 0.4, "partial dragged +7 semitones");
        check (rms (y, 9600, 28800) > 0.05f, "edited sound plays");
        r.silence();

        m->edits.flags[(size_t) lowest].store (Edits::mute);
        r.on();
        y = r.render (1.0);
        float a = 1.0f;
        peakHz (y, 9600, 28800, 300, 350, &a);
        // (330.5 Hz neighbour is still there; the moved partial at 329.6 is gone -> level = the 0.2 one)
        approx (a, 0.2, 0.03, "muted partial is silent");
        r.silence();

        // Save, load into a fresh plugin: file, edits and parameters come back.
        r.set (ids::edo, 31.0f);
        juce::MemoryBlock state;
        r.proc->getStateInformation (state);
        Rig r2;
        r2.proc->setStateInformation (state.getData(), (int) state.getSize());
        r2.settle();
        auto m2 = r2.proc->getModel();
        check (m2->sourcePath == m->sourcePath && m2->tracks.size() == 3, "state: file is loaded again");
        approx (m2->edits.offset[(size_t) lowest].load(), 7.0, 0.001, "state: hand offset restored");
        check (m2->edits.flags[(size_t) lowest].load() == Edits::mute, "state: mute restored");
        approx (r2.proc->value (ids::edo), 31.0, 0.001, "state: parameter restored");
        r.set (ids::edo, 12.0f);

        // A project whose file has moved: falls back to the demo voice and says so.
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        xml->setAttribute ("file", "/nowhere/gone.wav");
        juce::MemoryBlock moved;
        juce::AudioProcessor::copyXmlToBinary (*xml, moved);
        r2.proc->setStateInformation (moved.getData(), (int) moved.getSize());
        r2.settle();
        check (r2.proc->statusText().contains ("not found") && r2.proc->getModel()->tracks.size() > 10, "missing file: demo voice + a message");
    }

    // ---- 6. the demo voice: real-world-ish material ------------------------------------------------
    juce::File wavDir;
    bool bench = false;
    juce::String snapshot;
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String (argv[i]) == "--wav" && i + 1 < argc) wavDir = juce::File::getCurrentWorkingDirectory().getChildFile (argv[i + 1]);
        if (juce::String (argv[i]) == "--bench") bench = true;
        if (juce::String (argv[i]) == "--snapshot" && i + 1 < argc) snapshot = argv[i + 1];
    }
    {
        r.proc->loadDemo();
        r.settle();
        auto m = r.proc->getModel();
        check (m->tracks.size() > 20 && m->tracks.size() < 2000, "demo voice: sensible number of partials (" + juce::String ((int) m->tracks.size()) + ")");
        approx (m->lengthSeconds(), 3.5, 0.05, "demo voice length");

        struct Case { const char* name; std::function<void()> setup; };
        const Case cases[] = {
            { "1_original.wav", [&] {} },
            { "2_snap_every_moment.wav", [&] { r.set (ids::snap, 1.0f); r.set (ids::snapMode, 1.0f); } },
            { "3_snap_whole_partial.wav", [&] { r.set (ids::snapMode, 0.0f); } },
            { "4_snap_flat_lines.wav", [&] { r.set (ids::motion, 0.0f); } },
            { "5_snap_5edo.wav", [&] { r.set (ids::motion, 100.0f); r.set (ids::snapMode, 1.0f); r.set (ids::edo, 5.0f); } },
            { "6_spread_70_wide.wav", [&] { r.set (ids::edo, 12.0f); r.set (ids::snap, 0.0f); r.set (ids::spread, 70.0f); r.set (ids::width, 100.0f); } },
            { "7_half_speed_snapped.wav", [&] { r.set (ids::spread, 100.0f); r.set (ids::width, 0.0f); r.set (ids::snap, 1.0f); r.set (ids::speed, 50.0f); } },
        };
        float originalRms = 0.0f;
        for (const auto& c : cases)
        {
            c.setup();
            r.on();
            std::vector<float> right;
            auto y = r.render (juce::String (c.name).contains ("half") ? 7.4 : 3.8, &right);
            float peak = 0.0f;
            check (allFinite (y, &peak) && allFinite (right), juce::String (c.name) + ": no NaN");
            check (peak <= pvst::SafetyStage::kCeiling + 1.0e-4f, juce::String (c.name) + ": below the safety ceiling");
            const float e = rms (y, 24000, 96000);
            if (originalRms <= 0.0f) originalRms = e;
            check (e > 0.4f * originalRms && e < 2.5f * originalRms, juce::String (c.name) + ": level in range (" + juce::String (e / originalRms, 2) + " x original)");
            check (r.proc->safetyFaults() == 0, juce::String (c.name) + ": no safety fault");
            if (wavDir != juce::File()) saveWav (wavDir, c.name, y, right);
            r.silence();
        }
        r.set (ids::speed, 100.0f);
        r.set (ids::snap, 0.0f);

        // The resynthesis should resemble the input: compare levels with the source signal.
        const auto src = makeDemoSound (44100.0);
        const float srcRms = rms (src, 22050, 88200);
        check (originalRms > 0.6f * srcRms && originalRms < 1.4f * srcRms, "demo voice: resynthesis level matches the recording (" + juce::String (originalRms / srcRms, 2) + ")");
        if (wavDir != juce::File()) { auto f = writeWav (src, 44100.0, "strand_demo_source.wav"); f.copyFileTo (wavDir.getChildFile ("0_source.wav")); }
    }

    // ---- 7. v0.2.0: melody detection ------------------------------------------------------------
    {
        // The demo voice's real pitch is known (see makeDemoSound): compare frame by frame.
        auto m = r.proc->getModel();
        int voicedFrames = 0, good = 0;
        for (int f = 0; f < m->numFrames; ++f)
        {
            const double t = (double) f * m->hop / m->sampleRate;
            if (t < 0.3 || t > 3.1 || ! m->voiced[(size_t) f]) continue;
            const double u = t / 3.5;
            const double semis = 0.35 + 7.3 * (0.5 - 0.5 * std::cos (u * juce::MathConstants<double>::pi)) + 0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.2 * t) * std::min (1.0, t);
            const double want = std::log2 (110.0 * std::exp2 (semis / 12.0));
            ++voicedFrames;
            if (std::abs (m->f0[(size_t) f] - want) * 1200.0 < 35.0) ++good;
        }
        const int total = (int) std::round ((3.1 - 0.3) * m->sampleRate / m->hop);
        check (voicedFrames > total * 8 / 10, "melody: demo voice is found to be pitched (" + juce::String (voicedFrames) + " of " + juce::String (total) + " frames)");
        check (good > voicedFrames * 95 / 100, "melody: demo voice pitch within 35 cents (" + juce::String (good) + " of " + juce::String (voicedFrames) + ")");
    }

    const auto harm200 = writeWav (sines ({ { 200.0, 0.3 }, { 400.0, 0.2 }, { 600.0, 0.1 } }, 1.2), 44100.0, "strand_test_h200.wav");
    r.load (harm200);
    {
        auto m = r.proc->getModel();
        int f = m->numFrames / 2;
        approx (std::exp2 (m->f0[(size_t) f]), 200.0, 0.5, "melody: 200/400/600 Hz -> fundamental 200");

        // MELODY PEN: a line drawn at 250 Hz over the whole sound moves every partial by 250/200.
        for (int k = 0; k < m->numFrames; ++k) m->tuneLine[(size_t) k].store (std::log2 (250.0f));
        r.on();
        auto y = r.render (1.0);
        approx (peakHz (y, 9600, 28800, 150, 300), 250.0, 0.4, "melody pen: fundamental follows the drawn line");
        approx (peakHz (y, 9600, 28800, 650, 850), 750.0, 0.8, "melody pen: overtones move with it (600 -> 750)");
        r.silence();
        // Drawn melody 50 % = half way (in pitch). Changed while the note is held (dynamic rule).
        r.set (ids::loop, 1.0f);
        r.on();
        r.render (0.4);
        r.set (ids::tuneAmt, 50.0f);
        y = r.render (0.8);
        approx (peakHz (y, 9600, 24000, 150, 300), std::sqrt (200.0 * 250.0), 0.5, "melody pen at 50 %, changed on a held note");
        r.silence();
        r.set (ids::tuneAmt, 100.0f);
        r.set (ids::loop, 0.0f);

        // State: the drawn line is saved and comes back.
        juce::MemoryBlock state;
        r.proc->getStateInformation (state);
        Rig r2;
        r2.proc->setStateInformation (state.getData(), (int) state.getSize());
        r2.settle();
        approx (std::exp2 (r2.proc->getModel()->tuneAt (r2.proc->getModel()->numFrames / 2)), 250.0, 0.01, "state: drawn melody line restored");
        for (int k = 0; k < m->numFrames; ++k) m->tuneLine[(size_t) k].store (0.0f);

        // PARTIAL PEN: a drawn 500 Hz partial plays, live on a held note, and is saved.
        r.set (ids::loop, 1.0f);
        r.on();
        r.render (0.3);
        auto& dp = m->drawn[0];
        for (int k = 10; k < m->numFrames - 10; ++k) dp.pitch[(size_t) k].store (std::log2 (500.0f));
        dp.level.store (0.1f);
        dp.end.store (m->numFrames - 11);
        dp.start.store (10);
        m->updateDrawnCentre (0);
        y = r.render (0.8);
        float a = 0.0f;
        approx (peakHz (y, 9600, 24000, 450, 550, &a), 500.0, 0.4, "partial pen: drawn partial sounds (added on a held note)");
        approx (a, 0.1, 0.02, "partial pen: at its level");
        // ...and can be snapped like any other: 500 Hz -> B4 493.88.
        r.set (ids::snap, 1.0f);
        y = r.render (0.8);
        approx (peakHz (y, 9600, 24000, 450, 550), 493.883, 0.5, "partial pen: drawn partial snaps to 12-EDO");
        r.set (ids::snap, 0.0f);
        r.silence();
        r.set (ids::loop, 0.0f);
        m->edits.gain[(size_t) kMaxTracks].store (0.5f);
        r.proc->getStateInformation (state);
        Rig r3;
        r3.proc->setStateInformation (state.getData(), (int) state.getSize());
        r3.settle();
        auto m3 = r3.proc->getModel();
        check (m3->drawn[0].live() && m3->drawn[0].start.load() == 10 && std::abs (std::exp2 (m3->pitchOf (kMaxTracks, 100)) - 500.0) < 0.01, "state: drawn partial restored");
        approx (m3->edits.gain[(size_t) kMaxTracks].load(), 0.5, 0.001, "state: hand edit of a drawn partial restored");
        m->edits.gain[(size_t) kMaxTracks].store (1.0f);
        dp.clear();

        // Sustain pedal: a released key keeps sounding while the pedal is down.
        r.set (ids::speed, 0.0f);
        r.set (ids::start, 50.0f);
        r.on();
        r.midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 10);
        r.midi.addEvent (juce::MidiMessage::noteOff (1, 60), 20);
        y = r.render (1.0);
        check (rms (y, 40000, 4000) > 0.05f, "sustain pedal holds a released note");
        r.midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, 0), 0);
        y = r.render (1.0);
        check (rms (y, 40000, 4000) < 1.0e-4f, "pedal up releases it");
        r.silence();
        r.set (ids::speed, 100.0f);
        r.set (ids::start, 0.0f);
    }

    // MELODY % : two notes (200 Hz, then 300 Hz, each with overtones). 0 % = both on one pitch.
    {
        std::vector<float> x ((size_t) (1.6 * 44100.0), 0.0f);
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = (double) i / 44100.0, f = t < 0.8 ? 200.0 : 300.0;
            for (int h = 1; h <= 3; ++h) x[i] += (float) (0.3 / h * std::sin (2.0 * juce::MathConstants<double>::pi * f * h * t));
        }
        const auto twoNotes = writeWav (x, 44100.0, "strand_test_two.wav");
        r.load (twoNotes);
        r.set (ids::melody, 0.0f);
        r.on();
        auto y = r.render (1.6);
        const double p1 = peakHz (y, 4800, 24000, 150, 400), p2 = peakHz (y, 48000, 24000, 150, 400);
        check (std::abs (std::log2 (p1 / p2)) * 1200.0 < 15.0, "melody 0 %: both notes on one pitch (" + juce::String (p1, 1) + " / " + juce::String (p2, 1) + " Hz)");
        r.silence();
        r.set (ids::melody, -100.0f);
        r.on();
        y = r.render (1.6);
        const double q1 = peakHz (y, 4800, 24000, 100, 500), q2 = peakHz (y, 48000, 24000, 100, 500);
        check (q1 > q2 * 1.3, "melody -100 %: the melody goes the other way (" + juce::String (q1, 1) + " then " + juce::String (q2, 1) + " Hz)");
        r.silence();
        r.set (ids::melody, 100.0f);
        twoNotes.deleteFile();
    }

    // ---- 8. v0.2.0: scales ------------------------------------------------------------------------
    {
        // THE MELODY snap: only the fundamental is snapped (230 -> A#3 233.08), the overtones keep
        // their exact ratios (690 -> 699.25, not to the nearest note F5 698.46).
        const auto h230 = writeWav (sines ({ { 230.0, 0.3 }, { 460.0, 0.2 }, { 690.0, 0.1 } }, 1.2), 44100.0, "strand_test_h230.wav");
        r.load (h230);
        r.set (ids::snap, 1.0f);
        r.set (ids::snapWhat, 1.0f);
        r.on();
        auto y = r.render (1.0);
        approx (peakHz (y, 9600, 28800, 150, 300), 233.082, 0.3, "melody snap: fundamental on A#3");
        approx (peakHz (y, 9600, 28800, 650, 750), 3.0 * 233.082, 0.3, "melody snap: overtone moves with it (stays harmonic)");
        r.silence();
        r.set (ids::snapWhat, 0.0f);
        r.on();
        y = r.render (1.0);
        approx (peakHz (y, 9600, 28800, 650, 750), 698.456, 0.3, "every-overtone snap: overtone on its own nearest note");
        r.silence();
        h230.deleteFile();

        // Harmonics of the voice: slightly-off overtones are pulled onto exact multiples of the melody.
        const auto off = writeWav (sines ({ { 200.0, 0.3 }, { 405.0, 0.2 }, { 590.0, 0.1 } }, 1.2), 44100.0, "strand_test_off.wav");
        r.load (off);
        r.set (ids::scale, (float) gridHarmVoice);
        for (int mode = 0; mode < 2; ++mode)
        {
            r.set (ids::snapMode, (float) mode);
            r.on();
            y = r.render (1.0);
            approx (peakHz (y, 9600, 28800, 350, 450), 400.0, 0.4, juce::String ("harmonics of the voice (mode ") + juce::String (mode) + "): 405 -> 400");
            approx (peakHz (y, 9600, 28800, 550, 650), 600.0, 0.5, juce::String ("harmonics of the voice (mode ") + juce::String (mode) + "): 590 -> 600");
            r.silence();
        }
        off.deleteFile();

        // Harmonics of the key: at the root key C5 (261.63 Hz), 255 -> 261.63 and 530 -> 523.25.
        const auto nearC = writeWav (sines ({ { 255.0, 0.3 }, { 530.0, 0.2 } }, 1.2), 44100.0, "strand_test_nearc.wav");
        r.load (nearC);
        r.set (ids::scale, (float) gridHarmKey);
        r.on();
        y = r.render (1.0);
        approx (peakHz (y, 9600, 28800, 200, 300), 261.626, 0.3, "harmonics of the key: 255 -> C5");
        approx (peakHz (y, 9600, 28800, 480, 580), 523.251, 0.4, "harmonics of the key: 530 -> 2 x C5");
        r.silence();
        nearC.deleteFile();

        // Scala: a 3-note just scale (5/4, 3/2, 2/1). 1000 Hz -> nearest = 2 x C5 (1046.5).
        r.load (threeSines);
        check (r.proc->setScala ("! test.scl\nJust triad\n3\n5/4\n3/2\n2/1\n", "triad"), "scala: scale accepted");
        check (! r.proc->setScala ("garbage", "x"), "scala: garbage refused");
        r.set (ids::scale, (float) gridScala);
        r.on();
        y = r.render (1.0);
        approx (peakHz (y, 9600, 28800, 800, 1200), 1046.502, 0.5, "scala snap: 1000 -> 2/1 above C5");
        approx (peakHz (y, 9600, 28800, 150, 280), 261.626 * 0.75, 0.3, "scala snap: 220 -> 3/2 below C5 (196.2)");
        r.silence();
        // One key = one scale note: key +1 = 5/4 up (snap off, 220 -> 275).
        r.set (ids::snap, 0.0f);
        r.on (61);
        y = r.render (1.0);
        approx (peakHz (y, 9600, 28800, 240, 300), 275.0, 0.4, "scala keyboard: one key = one scale note");
        r.silence();
        juce::MemoryBlock state;
        r.proc->getStateInformation (state);
        Rig r2;
        r2.proc->setStateInformation (state.getData(), (int) state.getSize());
        r2.settle();
        check (r2.proc->scalaName() == "triad", "state: scala scale restored");
        r.set (ids::scale, (float) gridEdo);
    }

    // ---- 9. saving while a file is still being analysed keeps the new file ---------------------------
    {
        const auto longFile = writeWav (sines ({ { 220.0, 0.2 }, { 440.0, 0.1 } }, 20.0), 44100.0, "strand_test_long.wav");
        r.proc->loadFile (longFile);
        juce::MemoryBlock state;
        r.proc->getStateInformation (state);
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        check (xml != nullptr && xml->getStringAttribute ("file") == longFile.getFullPathName(), "state saved during analysis names the new file");
        r.settle();
        longFile.deleteFile();
    }

    // ---- 10. v0.2.0 on the demo voice: no NaN, sane levels ---------------------------------------------
    {
        r.proc->loadDemo();
        r.settle();
        struct Case { const char* name; std::function<void()> setup; };
        const Case cases[] = {
            { "8_harmonics_of_voice.wav", [&] { r.set (ids::snap, 1.0f); r.set (ids::scale, (float) gridHarmVoice); } },
            { "9_harmonics_of_key_A3.wav", [&] { r.set (ids::scale, (float) gridHarmKey); } },
            { "10_melody_snap_12edo.wav", [&] { r.set (ids::scale, (float) gridEdo); r.set (ids::snapWhat, 1.0f); } },
            { "11_melody_flat.wav", [&] { r.set (ids::snap, 0.0f); r.set (ids::snapWhat, 0.0f); r.set (ids::melody, 0.0f); } },
            { "12_melody_upside_down.wav", [&] { r.set (ids::melody, -100.0f); } },
        };
        for (const auto& c : cases)
        {
            c.setup();
            r.on (juce::String (c.name).contains ("key") ? 57 : 60);
            std::vector<float> right;
            auto y = r.render (3.8, &right);
            float peak = 0.0f;
            check (allFinite (y, &peak) && allFinite (right), juce::String (c.name) + ": no NaN");
            check (peak <= pvst::SafetyStage::kCeiling + 1.0e-4f, juce::String (c.name) + ": below the safety ceiling");
            const float e = rms (y, 24000, 96000);
            check (e > 0.02f && e < 0.5f, juce::String (c.name) + ": level in range (" + juce::String (e, 3) + ")");
            if (wavDir != juce::File()) saveWav (wavDir, c.name, y, right);
            r.silence();
        }
        r.set (ids::melody, 100.0f);
    }

    // --render in.wav outdir : original + snapped renders of any file (for listening / numpy).
    for (int i = 1; i + 2 < argc; ++i)
        if (juce::String (argv[i]) == "--render")
        {
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            r.load (juce::File::getCurrentWorkingDirectory().getChildFile (argv[i + 1]));
            auto m = r.proc->getModel();
            std::cout << "render: " << m->name << ": " << m->lengthSeconds() << " s, " << m->tracks.size() << " partials, base "
                      << std::exp2 (m->basePitch) << " Hz, analysed in " << (juce::Time::getMillisecondCounterHiRes() - t0) << " ms" << std::endl;
            const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile (argv[i + 2]);
            {
                // The detected melody, for comparing with other pitch trackers: time, Hz, clear (1/0).
                dir.createDirectory();
                juce::String csv;
                for (int f = 0; f < m->numFrames; ++f)
                    csv << juce::String ((double) f * m->hop / m->sampleRate, 4) << ',' << juce::String (std::exp2 (m->f0[(size_t) f]), 2) << ',' << (int) m->voiced[(size_t) f] << '\n';
                dir.getChildFile ("f0.csv").replaceWithText (csv);
            }
            for (int k = 0; k < 3; ++k)
            {
                r.set (ids::snap, k > 0 ? 1.0f : 0.0f);
                r.set (ids::snapMode, k == 2 ? 0.0f : 1.0f);
                r.on();
                std::vector<float> right;
                auto y = r.render (m->lengthSeconds() + 0.3, &right);
                check (allFinite (y), "render: finite");
                saveWav (dir, juce::String (k == 0 ? "file_original.wav" : k == 1 ? "file_snap_moment.wav" : "file_snap_whole.wav"), y, right);
                std::cout << "  max oscillators " << r.proc->engine.uiActivePartials.load() << std::endl;
                r.silence();
            }
            r.set (ids::snap, 0.0f);
        }

    if (bench)
    {
        r.set (ids::snap, 1.0f);
        r.set (ids::loop, 1.0f);
        for (int n = 0; n < 8; ++n) r.on (48 + n * 2);
        r.render (0.5);
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        r.render (10.0);
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        std::cout << "bench: 8 voices of the demo voice, snapped: " << juce::String (ms / 100.0, 1) << " % of one core, "
                  << r.proc->engine.uiActivePartials.load() << " oscillators" << std::endl;
        r.silence();
        r.set (ids::loop, 0.0f);
        r.set (ids::snap, 0.0f);
    }

    if (snapshot.isNotEmpty())
    {
        r.proc->loadDemo();
        r.settle();
        {
            // Show the v0.2.0 pens in the picture: a drawn melody line (a wavy tune over the middle)
            // and one drawn partial.
            auto m = r.proc->getModel();
            for (int f = m->numFrames / 4; f < m->numFrames * 3 / 4; ++f)
                m->tuneLine[(size_t) f].store (m->f0[(size_t) f] + 0.12f * std::sin ((float) f * 0.02f));
            auto& dp = m->drawn[0];
            for (int f = 40; f < m->numFrames - 60; ++f) dp.pitch[(size_t) f].store (std::log2 (1500.0f) + 0.3f * std::sin ((float) f * 0.01f));
            dp.level.store (0.05f); dp.end.store (m->numFrames - 61); dp.start.store (40);
            m->updateDrawnCentre (0);
        }
        r.set (ids::snap, 1.0f);
        r.on();
        r.render (1.2);
        std::unique_ptr<juce::AudioProcessorEditor> ed (r.proc->createEditor());
        // --snapshot-pen: show the MELODY PEN tool (detected melody dotted).
        for (int i = 1; i < argc; ++i)
            if (juce::String (argv[i]) == "--snapshot-pen")
                for (auto* c : ed->getChildren())
                    if (auto* pv = dynamic_cast<PartialView*> (c)) pv->setTool (PartialView::Tool::melodyPen);
        for (int k = 0; k < 20; ++k) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto f = juce::File::getCurrentWorkingDirectory().getChildFile (snapshot);
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
        std::cout << "snapshot: " << f.getFullPathName() << std::endl;
    }

    threeSines.deleteFile();
    harm200.deleteFile();
    std::cout << checks << " checks, " << (failures == 0 ? juce::String ("ALL PASSED") : juce::String (failures) + " FAILED") << std::endl;
    return failures;
}
