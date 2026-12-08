#pragma once
// Beef — the DSP. Runs at the OVERSAMPLED rate (the processor wraps it in 2x/4x oversampling, so
// the saturator, the wavefolder and the square-wave sub don't alias into the audible band).
//
// Signal flow, per sample (knob names in capitals):
//
//   input ─┬─────────────────────────────────────────── dry ──────────────────────────┐
//          │                                                                           │ MIX
//          ├─ octave divider ── SUB: square 1 / 2 octaves down, shaped by the input's  │
//          │  (analog-pedal style:   low-band envelope, low-passed into a round sub    │
//          │   flip-flops toggled                                                       │
//          │   on zero crossings)── GROWL: 16-band vocoder; carrier = the divider's     │
//          │                        stair-step square + level-independent fuzz of the   │
//          │                        input, modulator = the input. TONE shifts formants.│
//          ▼                                                                           │
//    sum ─► TONE EQ ─► MELT (wavefold, then pitch-tracking comb feedback) ─► glue comp ─► │
//          ─► BEEF drive (asymmetric tanh, level-compensated) ─► TONE low-pass ─► out ─┘
//
// Everything is smoothed, so every knob can be moved while audio plays without clicks
// (user's core rule: "everything is dynamic"). Nothing here allocates on the audio thread.
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace beef
{
inline constexpr float kPi = 3.14159265358979f;

/// Knob values as the engine sees them: all 0..1, except tone -1 (dark) .. +1 (bite).
struct Params
{
    float beef = 0.5f, sub = 0.35f, growl = 0.0f, tone = 0.0f, melt = 0.0f, mix = 1.0f;
};

/// Andrew Simper's (Cytomic) trapezoidal state-variable filter: stable under fast coefficient
/// changes, which matters because TONE / MELT move cutoffs while audio plays.
struct Svf
{
    float a1 = 0, a2 = 0, a3 = 0, m0 = 0, m1 = 0, m2 = 1, ic1 = 0, ic2 = 0;

    void reset() { ic1 = ic2 = 0; }
    void lowpass (float fc, float q, float fs)  { set (fc, 1.0f / q, fs, 1.0f); m0 = 0; m1 = 0; m2 = 1; }
    void highpass (float fc, float q, float fs) { const float k = 1.0f / q; set (fc, k, fs, 1.0f); m0 = 1; m1 = -k; m2 = -1; }
    /// Band-pass with 0 dB at the centre (so band levels are directly comparable).
    void bandpass (float fc, float q, float fs) { const float k = 1.0f / q; set (fc, k, fs, 1.0f); m0 = 0; m1 = k; m2 = 0; }
    void bell (float fc, float q, float dB, float fs)
    {
        const float A = std::pow (10.0f, dB / 40.0f), k = 1.0f / (q * A);
        set (fc, k, fs, 1.0f);
        m0 = 1; m1 = k * (A * A - 1.0f); m2 = 0;
    }
    void lowShelf (float fc, float q, float dB, float fs)
    {
        const float A = std::pow (10.0f, dB / 40.0f), k = 1.0f / q;
        set (fc, k, fs, 1.0f / std::sqrt (A));
        m0 = 1; m1 = k * (A - 1.0f); m2 = A * A - 1.0f;
    }

    inline float tick (float v0)
    {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        return m0 * v0 + m1 * v1 + m2 * v2;
    }

private:
    void set (float fc, float k, float fs, float gScale)
    {
        fc = std::clamp (fc, 5.0f, 0.45f * fs);
        const float g = std::tan (kPi * fc / fs) * gScale;
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
};

/// Envelope follower with separate attack / release times.
struct Follower
{
    float att = 0, rel = 0, y = 0;
    void set (float attackSec, float releaseSec, float fs)
    {
        att = std::exp (-1.0f / (attackSec * fs));
        rel = std::exp (-1.0f / (releaseSec * fs));
    }
    inline float tick (float x) { y = x + (x > y ? att : rel) * (y - x); return y; }
};

class Engine
{
public:
    static constexpr int kMaxCh = 2;
    static constexpr int kBands = 16;   // vocoder bands, 70 Hz .. 8 kHz
    static constexpr int kChunk = 32;   // knob smoothing + filter coefficient updates happen per chunk

    void prepare (double oversampledRate, int numChannels)
    {
        fs = (float) oversampledRate;
        numCh = std::clamp (numChannels, 1, kMaxCh);

        envFull.set (0.001f, 0.06f, fs);
        envLow.set (0.003f, 0.06f, fs);
        slowMs.set (0.3f, 0.3f, fs);
        compEnv.set (0.010f, 0.15f, fs);
        for (int c = 0; c < kMaxCh; ++c)
            preMs[(size_t) c].set (0.2f, 0.2f, fs);

        // Divider input: everything above ~280 Hz removed, so the flip-flops follow the
        // fundamental / the kick and not the hats or the consonants.
        detA.lowpass (280.0f, 0.54f, fs);
        detB.lowpass (280.0f, 1.31f, fs);
        // Sub tone: a round low-passed square (the classic octave-pedal sound), minus sub-sonic junk.
        subA.lowpass (150.0f, 0.707f, fs);
        subB.lowpass (150.0f, 0.707f, fs);
        subHp.highpass (24.0f, 0.707f, fs);

        for (int i = 0; i < kBands; ++i)
        {
            const float fc = 70.0f * std::pow (8000.0f / 70.0f, (float) i / (float) (kBands - 1));
            modBp[(size_t) i].bandpass (fc, 4.0f, fs);
            carBp[(size_t) i].bandpass (fc, 4.0f, fs);
            modEnv[(size_t) i].set (0.002f, 0.025f, fs);
            carEnv[(size_t) i].set (0.002f, 0.025f, fs);
            // Classic vocoder width: neighbouring bands lean left / right.
            const float pan = (i % 2 == 0 ? -0.35f : 0.35f);
            panL[(size_t) i] = 1.0f - pan;
            panR[(size_t) i] = 1.0f + pan;
        }

        for (int c = 0; c < kMaxCh; ++c)
        {
            combLp[(size_t) c].lowpass (3500.0f, 0.707f, fs);
            combHp[(size_t) c].highpass (20.0f, 0.707f, fs);
            postHp[(size_t) c].highpass (18.0f, 0.707f, fs);
            delay[(size_t) c].assign ((size_t) std::ceil (0.12f * fs) + 8, 0.0f);
        }

        smoothCoef = std::exp (-(float) kChunk / (0.03f * fs));
        buildDriveTable();
        cur = target;
        updateChunk (true);
        reset();
    }

    void reset()
    {
        envFull.y = envLow.y = slowMs.y = compEnv.y = 0.0f;
        detA.reset(); detB.reset(); subA.reset(); subB.reset(); subHp.reset();
        for (int i = 0; i < kBands; ++i)
        {
            modBp[(size_t) i].reset(); carBp[(size_t) i].reset();
            modEnv[(size_t) i].y = carEnv[(size_t) i].y = 0.0f;
        }
        for (int c = 0; c < kMaxCh; ++c)
        {
            lowShelf[(size_t) c].reset(); bellEq[(size_t) c].reset(); postLp[(size_t) c].reset(); postHp[(size_t) c].reset();
            combLp[(size_t) c].reset(); combHp[(size_t) c].reset();
            preMs[(size_t) c].y = 0.0f;
            std::fill (delay[(size_t) c].begin(), delay[(size_t) c].end(), 0.0f);
        }
        writePos = 0;
        armed = true; ff1 = ff2 = false;
        sinceTrigger = 0;
        period = fs / 100.0f;
        combDelay = 2.0f * period;
        chunkPos = 0;
    }

    void setParams (const Params& p) { target = p; }

    /// Detected input period in seconds (what the divider / MELT comb lock to). For the tests + UI.
    float detectedPeriodSeconds() const { return period / fs; }
    /// Compressor gain reduction in dB right now (for a meter).
    float gainReductionDb() const { return lastGrDb; }

    /// In-place processing of n oversampled samples on numCh (1 or 2) channels.
    void process (float* const* ch, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            if (chunkPos == 0)
                updateChunk (false);
            chunkPos = (chunkPos + 1) % kChunk;

            const float x0 = ch[0][i];
            const float x1 = numCh > 1 ? ch[1][i] : x0;
            const float m = numCh > 1 ? 0.5f * (x0 + x1) : x0;

            // ---- analysis: envelopes + octave divider ------------------------------------------
            envFull.tick (std::abs (m));
            const float ms = slowMs.tick (m * m);
            const float lo = detB.tick (detA.tick (m));
            const float el = envLow.tick (std::abs (lo));
            ++sinceTrigger;
            // Schmitt trigger: hysteresis relative to the low band's own level, so quiet and loud
            // samples divide equally well and noise around zero doesn't chatter.
            const float h = std::max (0.25f * el, 1.0e-5f);
            if (armed && lo > h)
            {
                armed = false;
                if (sinceTrigger > (int) (fs / 1000.0f) && sinceTrigger < (int) (fs / 18.0f))
                    period += 0.35f * ((float) sinceTrigger - period);
                sinceTrigger = 0;
                ff1 = ! ff1;
                if (ff1)
                    ff2 = ! ff2;
            }
            else if (! armed && lo < -h)
                armed = true;
            period = std::clamp (period, fs / 900.0f, fs / 22.0f);

            const float sq1 = ff1 ? 1.0f : -1.0f;
            const float sq2 = ff2 ? 1.0f : -1.0f;

            // ---- SUB ---------------------------------------------------------------------------
            // Square multiplied by the low band's envelope BEFORE the low-pass, so the envelope's
            // own steps are smoothed too (no thumps when the divider flips on a loud transient).
            const float subRaw = ((1.0f - k.oct2) * sq1 + k.oct2 * sq2) * el;
            const float subSig = subHp.tick (subB.tick (subA.tick (subRaw))) * k.subGain;

            // ---- GROWL (vocoder) ---------------------------------------------------------------
            float gl = 0.0f, gr = 0.0f;
            if (k.growlGain > 1.0e-5f)
            {
                // Carrier: mostly the stair-step of the two flip-flops (odd + even harmonics of the
                // octave-down pitch = the "bassy synth"), plus a little fuzz of the input normalised by
                // its own level, which gives consonants / hats something to excite. More fuzz made the
                // result sound like the dry voice again (correlation 0.75 at 40 % fuzz, see LOG).
                const float stair = 0.67f * sq1 + 0.33f * sq2;
                const float fz = std::tanh (5.0f * m / (std::sqrt (ms) + 1.0e-4f));
                const float car = 0.85f * stair + 0.15f * fz;
                std::array<float, kBands> cb {}, me {};
                for (int b = 0; b < kBands; ++b)
                {
                    me[(size_t) b] = modEnv[(size_t) b].tick (std::abs (modBp[(size_t) b].tick (m)));
                    cb[(size_t) b] = carBp[(size_t) b].tick (car);
                    const float ce = carEnv[(size_t) b].tick (std::abs (cb[(size_t) b]));
                    cb[(size_t) b] /= (ce + 0.002f); // whitened carrier: every band equally strong
                }
                for (int b = 0; b < kBands; ++b)
                {
                    // Formant shift: carrier band b takes the modulator envelope from band b + shift.
                    const float pos = (float) b + k.formantShift;
                    const int i0 = (int) std::floor (pos);
                    const float fr = pos - (float) i0;
                    const float e0 = (i0 >= 0 && i0 < kBands) ? me[(size_t) i0] : 0.0f;
                    const float e1 = (i0 + 1 >= 0 && i0 + 1 < kBands) ? me[(size_t) (i0 + 1)] : 0.0f;
                    const float o = cb[(size_t) b] * (e0 + fr * (e1 - e0));
                    gl += o * panL[(size_t) b];
                    gr += o * panR[(size_t) b];
                }
                gl *= k.growlGain;
                gr *= k.growlGain;
                if (numCh == 1)
                    gl = 0.5f * (gl + gr);
            }

            // ---- per channel: tone EQ, MELT ---------------------------------------------------
            float pre[kMaxCh] {};
            float peak = 0.0f;
            for (int c = 0; c < numCh; ++c)
            {
                const size_t cc = (size_t) c;
                const float x = c == 0 ? x0 : x1;
                float v = x * k.dryAmt + subSig + (c == 0 ? gl : gr);
                v = bellEq[cc].tick (lowShelf[cc].tick (v));

                const float lvl = std::sqrt (preMs[cc].tick (v * v)) + 1.0e-4f;
                if (k.fold > 1.0e-4f)
                {
                    // Sine wavefolder on the signal normalised to its own level: the fold depth is the
                    // same for quiet and loud samples, and transients fold more than the body.
                    const float xn = v / lvl * 0.5f;
                    const float folded = std::sin (0.5f * kPi * xn * (1.0f + 4.0f * k.fold)) * lvl / 0.65f;
                    v += k.fold * (folded - v);
                }

                // Pitch-tracking comb: feedback delay = the divider's period x 2 (the octave below the
                // input), so the comb rings on the sub octave and its harmonics and glides with the
                // input's pitch. Feedback is bounded by tanh relative to the level -> can't run away,
                // and dies with the input. Written always, so turning MELT up is seamless.
                auto& dl = delay[cc];
                const int size = (int) dl.size();
                float rp = (float) writePos - combDelay;
                while (rp < 0.0f) rp += (float) size;
                const int r0 = (int) rp;
                const float rf = rp - (float) r0;
                const float rd = dl[(size_t) r0] + rf * (dl[(size_t) ((r0 + 1) % size)] - dl[(size_t) r0]);
                const float fbSig = combHp[cc].tick (combLp[cc].tick (rd));
                if (k.feedback > 1.0e-4f)
                {
                    const float lim = 2.0f * lvl;
                    v += k.feedback * lim * std::tanh (fbSig / lim);
                }
                dl[(size_t) writePos] = v;

                pre[c] = v;
                peak = std::max (peak, std::abs (v));
            }
            writePos = (writePos + 1) % (int) delay[0].size();
            combDelay += combSmooth * (2.0f * period - combDelay);

            // ---- glue compressor (linked) --------------------------------------------------------
            const float ce = compEnv.tick (peak);
            float compGain = k.makeup;
            if (k.ratio > 1.001f && ce > 1.0e-6f)
            {
                const float over = 20.0f * std::log10 (ce) - k.thresholdDb;
                if (over > 0.0f)
                {
                    lastGrDb = over * (1.0f - 1.0f / k.ratio);
                    compGain = k.makeup * std::pow (10.0f, -lastGrDb / 20.0f);
                }
                else
                    lastGrDb = 0.0f;
            }

            // ---- BEEF drive + post -------------------------------------------------------------
            for (int c = 0; c < numCh; ++c)
            {
                const size_t cc = (size_t) c;
                const float x = c == 0 ? x0 : x1;
                float v = pre[c] * compGain;
                // Asymmetric tanh: the bias adds even harmonics (tube-like warmth); the offset is
                // subtracted so silence stays silence.
                const float sat = (std::tanh (v * k.drive + kBias) - kTanhBias) * k.driveComp;
                v += k.satBlend * (sat - v);
                v = postHp[cc].tick (postLp[cc].tick (v));
                ch[c][i] = x + k.mix * (v - x);
            }
        }
    }

private:
    static constexpr float kBias = 0.15f;
    const float kTanhBias = std::tanh (kBias);

    /// Per-chunk derived values (from the smoothed knobs).
    struct Derived
    {
        float dryAmt = 1, subGain = 0, oct2 = 0, growlGain = 0, formantShift = 0;
        float fold = 0, feedback = 0, ratio = 1, thresholdDb = 0, makeup = 1, drive = 1, driveComp = 1, satBlend = 0, mix = 1;
    };

    void updateChunk (bool force)
    {
        auto sm = [this, force] (float& c, float t) { c = force ? t : t + smoothCoef * (c - t); };
        sm (cur.beef, target.beef);
        sm (cur.sub, target.sub);
        sm (cur.growl, target.growl);
        sm (cur.tone, target.tone);
        sm (cur.melt, target.melt);
        sm (cur.mix, target.mix);

        const float t = cur.tone;
        k.dryAmt = 1.0f - 0.8f * cur.growl;
        // SUB: 0..55 % = one octave down getting louder; above that the 2-octaves-down square fades in.
        k.subGain = 2.2f * cur.sub;
        const float s2 = std::clamp ((cur.sub - 0.55f) / 0.45f, 0.0f, 1.0f);
        k.oct2 = 0.6f * s2 * s2 * (3.0f - 2.0f * s2);
        k.growlGain = cur.growl < 1.0e-4f ? 0.0f : cur.growl * kGrowlMakeup;
        k.formantShift = -2.0f * t; // dark: formants move down (monster), bite: up
        k.fold = std::min (1.0f, 2.0f * cur.melt);
        k.feedback = std::max (0.0f, 2.0f * cur.melt - 1.0f) * 0.88f;
        k.ratio = 1.0f + 5.0f * cur.beef;
        k.thresholdDb = -8.0f - 16.0f * cur.beef;
        // Make-up gain: without it a hot drum loop (peaks near 0 dBFS) came out 5 dB QUIETER at the
        // default setting (11 dB of squash, nothing given back). Gives back ~40 % of the squash a
        // full-scale peak gets; quiet material gets lifted a little.
        k.makeup = std::pow (10.0f, kMakeupShare * -k.thresholdDb * (1.0f - 1.0f / k.ratio) / 20.0f);
        k.satBlend = std::min (1.0f, 4.0f * cur.beef);
        const float pos = std::clamp (cur.beef, 0.0f, 1.0f) * (float) (kTable - 1);
        const int i0 = std::min ((int) pos, kTable - 2);
        k.drive = std::pow (10.0f, cur.beef * kMaxDriveDb / 20.0f);
        k.driveComp = driveTable[(size_t) i0] + (pos - (float) i0) * (driveTable[(size_t) i0 + 1] - driveTable[(size_t) i0]);
        k.mix = cur.mix;

        // TONE: dark = big low shelf, a mid dip and a low top end; bite = mid push into the drive and
        // an open top. BEEF itself also pushes the lows a little (beefier = heavier).
        const float shelfDb = 2.0f - 4.0f * t + 3.0f * cur.beef;
        const float bellDb = t > 0.0f ? 6.0f * t : 3.0f * t;
        const float lpHz = 9000.0f * std::pow (2.0f, 0.9f * t);
        for (int c = 0; c < kMaxCh; ++c)
        {
            lowShelf[(size_t) c].lowShelf (90.0f, 0.707f, shelfDb, fs);
            bellEq[(size_t) c].bell (1100.0f, 0.8f, bellDb, fs);
            postLp[(size_t) c].lowpass (lpHz, 0.6f, fs);
        }
        combSmooth = 1.0f - std::exp (-1.0f / (0.015f * fs));
    }

    /// Level compensation for the drive: for a reference sine (RMS 0.25, i.e. a normal mix level)
    /// output level = input level at every BEEF setting, so turning BEEF changes the character,
    /// not mostly the loudness. Louder inputs still get denser; quieter ones get lifted.
    void buildDriveTable()
    {
        const int steps = 256;
        const float amp = 0.25f * std::sqrt (2.0f);
        for (int t = 0; t < kTable; ++t)
        {
            const float drive = std::pow (10.0f, ((float) t / (float) (kTable - 1)) * kMaxDriveDb / 20.0f);
            double e = 0.0;
            for (int s = 0; s < steps; ++s)
            {
                const float x = amp * std::sin (2.0f * kPi * (float) s / (float) steps);
                const float y = std::tanh (x * drive + kBias) - kTanhBias;
                e += (double) y * y;
            }
            const float rmsOut = (float) std::sqrt (e / steps);
            // + up to 4 dB at full BEEF: denser should also feel a bit bigger (and peaky drums, whose
            // RMS after the squash sits below the reference, otherwise came out quieter).
            const float lift = std::pow (10.0f, 4.0f * ((float) t / (float) (kTable - 1)) / 20.0f);
            driveTable[(size_t) t] = 0.25f * lift / std::max (rmsOut, 1.0e-6f);
        }
    }

    static constexpr int kTable = 65;
    static constexpr float kMaxDriveDb = 30.0f;
    static constexpr float kGrowlMakeup = 1.6f;
    static constexpr float kMakeupShare = 0.6f;

    float fs = 192000.0f;
    int numCh = 2;
    Params target, cur;
    Derived k;
    float smoothCoef = 0.99f, combSmooth = 0.001f;
    int chunkPos = 0;

    Follower envFull, envLow, slowMs, compEnv;
    std::array<Follower, kMaxCh> preMs;
    Svf detA, detB, subA, subB, subHp;
    bool armed = true, ff1 = false, ff2 = false;
    int sinceTrigger = 0;
    float period = 480.0f, combDelay = 960.0f;

    std::array<Svf, kBands> modBp, carBp;
    std::array<Follower, kBands> modEnv, carEnv;
    std::array<float, kBands> panL {}, panR {};

    std::array<Svf, kMaxCh> lowShelf, bellEq, postLp, postHp, combLp, combHp;
    std::array<std::vector<float>, kMaxCh> delay;
    int writePos = 0;

    std::array<float, kTable> driveTable {};
    float lastGrDb = 0.0f;
};
} // namespace beef
