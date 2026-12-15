#pragma once
// Ivory — the effects after the strings: biquads (tone tilt), an 8-line feedback delay network used twice
// (a tiny one = the soundboard's wooden diffusion, a big one = the room reverb), and a gentle compressor.
// All of them take their settings every block and move smoothly (live knob changes never click).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ivory
{
constexpr double kPi = 3.14159265358979323846;

/// RBJ cookbook biquad (transposed direct form II). Coefficients are swapped per block; a shelf whose gain
/// moves a little each block does not click.
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void shelf (bool high, double sr, double f, double gainDb)
    {
        const double A = std::pow (10.0, gainDb / 40.0), w = 2.0 * kPi * f / sr;
        const double cw = std::cos (w), sw = std::sin (w), alpha = sw / 2.0 * std::sqrt (2.0); // S = 1
        const double sq = 2.0 * std::sqrt (A) * alpha;
        double B0, B1, B2, A0, A1, A2;
        if (high)
        {
            B0 = A * ((A + 1) + (A - 1) * cw + sq); B1 = -2 * A * ((A - 1) + (A + 1) * cw); B2 = A * ((A + 1) + (A - 1) * cw - sq);
            A0 = (A + 1) - (A - 1) * cw + sq; A1 = 2 * ((A - 1) - (A + 1) * cw); A2 = (A + 1) - (A - 1) * cw - sq;
        }
        else
        {
            B0 = A * ((A + 1) - (A - 1) * cw + sq); B1 = 2 * A * ((A - 1) - (A + 1) * cw); B2 = A * ((A + 1) - (A - 1) * cw - sq);
            A0 = (A + 1) + (A - 1) * cw + sq; A1 = -2 * ((A - 1) + (A + 1) * cw); A2 = (A + 1) + (A - 1) * cw - sq;
        }
        b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0); a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
    }
    void bandpass (double sr, double f, double q) // constant 0 dB peak gain
    {
        const double w = 2.0 * kPi * f / sr, alpha = std::sin (w) / (2.0 * q), a0 = 1 + alpha;
        b0 = (float) (alpha / a0); b1 = 0; b2 = (float) (-alpha / a0);
        a1 = (float) (-2 * std::cos (w) / a0); a2 = (float) ((1 - alpha) / a0);
    }
    void highpass (double sr, double f, double q)
    {
        const double w = 2.0 * kPi * f / sr, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q), a0 = 1 + alpha;
        b0 = (float) ((1 + cw) / 2 / a0); b1 = (float) (-(1 + cw) / a0); b2 = b0;
        a1 = (float) (-2 * cw / a0); a2 = (float) ((1 - alpha) / a0);
    }
};

/// Stereo feedback delay network: 8 lines, Hadamard mixing (lossless), per-line damping (one-pole low-pass)
/// and loop gains set from a T60. Input diffused by 4 all-passes. Two lines are slowly modulated so the
/// tail does not ring metallically. Used for the soundboard (tiny sizes) and the room (big sizes).
class Fdn
{
public:
    void prepare (double sampleRate, double maxLineMs, double maxPreMs)
    {
        sr = sampleRate;
        const int maxLen = (int) std::ceil (maxLineMs * 1e-3 * sr * 1.05) + 16;
        for (auto& l : lines) { l.assign ((size_t) maxLen, 0.0f); }
        lineMask = maxLen;
        for (size_t i = 0; i < ap.size(); ++i) ap[i].assign ((size_t) std::ceil (0.02 * sr) + 4, 0.0f);
        pre.assign ((size_t) std::ceil (maxPreMs * 1e-3 * sr) + 4, 0.0f);
        reset();
    }
    void reset()
    {
        for (auto& l : lines) std::fill (l.begin(), l.end(), 0.0f);
        for (auto& a : ap) std::fill (a.begin(), a.end(), 0.0f);
        std::fill (pre.begin(), pre.end(), 0.0f);
        lp.fill (0.0f); w = 0; apW.fill (0); preW = 0; phase = 0;
    }

    /// size scales the base line lengths; t60 in seconds; dampHz = where high frequencies start dying faster.
    void set (const std::array<double, 8>& baseMs, double size, double t60, double dampHz, double preMs, double modMs)
    {
        for (size_t i = 0; i < 8; ++i)
        {
            const double len = std::clamp (baseMs[i] * size * 1e-3 * sr, 8.0, (double) lineMask - 4.0);
            targetLen[i] = len;
            const double g = std::pow (10.0, -3.0 * len / (sr * std::max (0.05, t60)));
            gain[i] = (float) g;
        }
        dampA = (float) std::exp (-2.0 * kPi * dampHz / sr);
        preLen = std::clamp ((int) (preMs * 1e-3 * sr), 0, (int) pre.size() - 2);
        modDepth = (float) (modMs * 1e-3 * sr);
        static constexpr double apMs[4] = { 4.71, 3.63, 12.73, 9.31 };
        for (size_t i = 0; i < 4; ++i) apLen[i] = std::clamp ((int) (apMs[i] * std::min (1.0, size) * 1e-3 * sr), 4, (int) ap[i].size() - 2);
        if (! started) { curLen = targetLen; started = true; }
    }

    /// Adds the network's wet output to outL / outR (in-place sum).
    void process (const float* inL, const float* inR, float* outL, float* outR, int n, float wet)
    {
        const int L = lineMask;
        for (int s = 0; s < n; ++s)
        {
            // Smoothly follow size changes (live Room knob).
            if ((s & 15) == 0)
                for (size_t i = 0; i < 8; ++i) curLen[i] += (targetLen[i] - curLen[i]) * 0.02;
            float x = 0.5f * (inL[s] + inR[s]);
            // Pre-delay.
            if (preLen > 0)
            {
                pre[(size_t) preW] = x;
                int r = preW - preLen; if (r < 0) r += (int) pre.size();
                x = pre[(size_t) r];
                if (++preW >= (int) pre.size()) preW = 0;
            }
            // Input diffusion.
            for (size_t a = 0; a < 4; ++a)
            {
                auto& buf = ap[a];
                int r = apW[a] - apLen[a]; if (r < 0) r += (int) buf.size();
                const float d = buf[(size_t) r];
                const float v = x + 0.6f * d;
                buf[(size_t) apW[a]] = v;
                x = d - 0.6f * v;
                if (++apW[a] >= (int) buf.size()) apW[a] = 0;
            }
            // v0.3: every line moves slowly, each at its own rate (v0.2 moved two): a smoother, lusher, less metallic
            // tail. The moving lengths are updated every 16 samples (the sines are the expensive part).
            if ((s & 15) == 0)
            {
                phase += 16.0 / sr;
                if (phase > 1000.0) phase -= 1000.0;
                static constexpr double rates[8] = { 0.31, 0.37, 0.43, 0.29, 0.53, 0.41, 0.47, 0.34 };
                for (size_t i = 0; i < 8; ++i)
                    modNow[i] = modDepth * (float) std::sin (2.0 * kPi * (rates[i] * phase + 0.125 * (double) i));
            }
            // Read the 8 line outputs (fractional, linear interpolation).
            std::array<float, 8> y;
            for (size_t i = 0; i < 8; ++i)
            {
                double len = curLen[i] + modNow[i];
                double rp = (double) w - len; while (rp < 0) rp += L;
                const int i0 = (int) rp; const float fr = (float) (rp - i0);
                const int i1 = i0 + 1 >= L ? 0 : i0 + 1;
                const float v = lines[i][(size_t) i0] + fr * (lines[i][(size_t) i1] - lines[i][(size_t) i0]);
                lp[i] = v + dampA * (lp[i] - v); // damping low-pass
                y[i] = lp[i] * gain[i];
            }
            // Stereo out: two orthogonal sign patterns.
            const float oL = y[0] - y[1] + y[2] + y[3] - y[4] + y[5] - y[6] + y[7];
            const float oR = y[0] + y[1] - y[2] + y[3] + y[4] - y[5] - y[6] - y[7];
            outL[s] += wet * 0.35f * oL;
            outR[s] += wet * 0.35f * oR;
            // Hadamard mix (fast Walsh-Hadamard, normalised), then feed back with the input.
            for (int h = 1; h < 8; h <<= 1)
                for (int i = 0; i < 8; i += h << 1)
                    for (int j = i; j < i + h; ++j)
                    {
                        const float a = y[(size_t) j], b = y[(size_t) (j + h)];
                        y[(size_t) j] = a + b; y[(size_t) (j + h)] = a - b;
                    }
            for (size_t i = 0; i < 8; ++i)
                lines[i][(size_t) w] = y[i] * 0.35355339f + x * ((i & 1) ? 0.5f : -0.5f);
            if (++w >= L) w = 0;
        }
    }

private:
    double sr = 48000.0;
    std::array<std::vector<float>, 8> lines;
    std::array<std::vector<float>, 4> ap;
    std::vector<float> pre;
    std::array<double, 8> targetLen {}, curLen {};
    std::array<float, 8> gain {}, lp {}, modNow {};
    std::array<int, 4> apLen {}, apW {};
    float dampA = 0.5f, modDepth = 0.0f;
    int lineMask = 1, w = 0, preLen = 0, preW = 0;
    double phase = 0.0;
    bool started = false;
};

/// Stereo-linked compressor with soft knee and automatic partial make-up. amount 0 = off (exactly).
class Compressor
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        att = (float) std::exp (-1.0 / (0.008 * sr));
        rel = (float) std::exp (-1.0 / (0.16 * sr));
        env = 0.0f; gainSm = 1.0f;
    }
    float reductionDb() const { return lastGr; }
    void process (float* L, float* R, int n, float amount)
    {
        if (amount <= 0.0005f && gainSm > 0.9999f) { lastGr = 0.0f; return; }
        const float thr = -10.0f - 26.0f * amount;  // dB
        const float ratio = 1.0f + 5.0f * amount;
        const float knee = 8.0f;
        const float makeup = std::pow (10.0f, (-thr * (1.0f - 1.0f / ratio) * 0.35f * amount) / 20.0f);
        float gr = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float pk = std::max (std::abs (L[i]), std::abs (R[i]));
            env = pk > env ? pk + att * (env - pk) : pk + rel * (env - pk);
            const float db = 20.0f * std::log10 (std::max (env, 1e-6f));
            const float over = db - thr;
            float red = 0.0f;
            if (over > knee * 0.5f) red = over * (1.0f - 1.0f / ratio);
            else if (over > -knee * 0.5f) { const float t = over + knee * 0.5f; red = (1.0f - 1.0f / ratio) * t * t / (2.0f * knee); }
            const float g = std::pow (10.0f, -red / 20.0f) * makeup;
            gainSm = g + 0.995f * (gainSm - g); // tiny smoothing so amount changes glide
            L[i] *= gainSm; R[i] *= gainSm;
            gr = std::max (gr, red);
        }
        lastGr = gr;
    }

private:
    double sr = 48000.0;
    float att = 0.99f, rel = 0.999f, env = 0.0f, gainSm = 1.0f, lastGr = 0.0f;
};
// ==== v0.3 MOTION: tape wow / flutter, chorus, tremolo (user: "can't create anything lush or characteristic") ====
// A piano model alone is clean and still; the lush / characterful piano sounds people know come from what happens
// AFTER the instrument: a cassette that wobbles, a chorus pedal, an electric piano's stereo tremolo. Each of these
// is exactly transparent at 0 (bit-identical output), and every knob move is smooth (no clicks, no pitch jumps).

/// Tape wow + flutter: the whole piano (with its reverb) as if played back from a worn tape. A modulated delay:
/// pitch deviation = (delay change per sample), so the wobble depth in cents sets the delay swing. Low = a gentle
/// lo-fi drift (a few cents), high = a seasick, warped cassette (~35 cents). Also darkens a little (tape head loss).
class TapeWobble
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        // Largest swing (35 c wow at 0.55 Hz + flutter) plus headroom; the mean delay sits in the middle.
        maxSwing = (std::pow (2.0, 42.0 / 1200.0) - 1.0) * sr / (2.0 * kPi * 0.45);
        base = maxSwing + 8.0;
        len = 1;
        while (len < (int) (2.0 * base) + 16) len <<= 1;
        for (auto& b : buf) b.assign ((size_t) len, 0.0f);
        w = 0; amt = 0.0f; swing = 0.0; mix = 0.0f; drift = drift1 = driftT = 0.0; ph1 = ph2 = ph3 = 0.0; lp = { 0.0f, 0.0f };
        lpA = (float) std::exp (-2.0 * kPi * 6500.0 / sr);
        rngS = 0x2545F4914F6CDD1Dull;
    }
    /// amount 0..1. Writes in place.
    void process (float* L, float* R, int n, float amount)
    {
        const bool idle = amount <= 0.0f && mix <= 0.0f;
        for (int i = 0; i < n; ++i)
        {
            buf[0][(size_t) w] = L[i]; buf[1][(size_t) w] = R[i];
            if (! idle)
            {
                amt += (amount - amt) * 0.0008f;
                // Wobble depth in cents: gentle first, seasick at the top.
                const double wowC = 4.0 * amt + 31.0 * amt * amt * amt, flC = 1.5 * amt + 3.5 * amt * amt;
                // Delay swing for those cents (A = (2^(c/1200) - 1) sr / (2 pi f)), changed slowly (a jump of the
                // swing itself would be heard as a pitch blip): at most ~4 c extra while it changes of change.
                const double target = (std::pow (2.0, wowC / 1200.0) - 1.0) * sr / (2.0 * kPi * 0.55);
                swing += std::clamp (target - swing, -0.0025, 0.0025);
                const double flSwing = (std::pow (2.0, flC / 1200.0) - 1.0) * sr / (2.0 * kPi * 6.3);
                // The motor: a steady wow, a slow random drift (stretched tape), and flutter (capstan).
                ph1 += 0.55 / sr; ph2 += 6.3 / sr; ph3 += 9.7 / sr;
                if (ph1 > 1.0) ph1 -= 1.0;
                if (ph2 > 1.0) ph2 -= 1.0;
                if (ph3 > 1.0) ph3 -= 1.0;
                if (--driftCount <= 0)
                {
                    driftCount = (int) (0.8 * sr);
                    rngS ^= rngS << 13; rngS ^= rngS >> 7; rngS ^= rngS << 17;
                    driftT = (double) (rngS >> 11) * (2.0 / 9007199254740992.0) - 1.0;
                }
                // Two smoothing stages: the drift has no corners (a corner would be a pitch jump).
                drift1 += (driftT - drift1) * (1.0 / (0.5 * sr));
                drift += (drift1 - drift) * (1.0 / (0.5 * sr));
                const double m = 0.62 * std::sin (2.0 * kPi * ph1) + 0.38 * drift;
                const double f = 0.75 * std::sin (2.0 * kPi * ph2) + 0.25 * std::sin (2.0 * kPi * ph3);
                const double d = std::clamp (base + swing * m + flSwing * f, 1.0, (double) len - 4.0);
                double rp = (double) w - d;
                if (rp < 0) rp += len;
                const int i0 = (int) rp;
                const float fr = (float) (rp - i0);
                const int i1 = (i0 + 1) & (len - 1);
                // Fade between the untouched signal and the tape (only when switching on / off: no comb in between).
                mix = std::clamp (mix + (amount > 0.0f ? 1.0f : -1.0f) / (float) (0.012 * sr), 0.0f, 1.0f);
                for (int c = 0; c < 2; ++c)
                {
                    const auto& b = buf[(size_t) c];
                    float y = b[(size_t) i0] + fr * (b[(size_t) i1] - b[(size_t) i0]);
                    lp[(size_t) c] = y + lpA * (lp[(size_t) c] - y);
                    y += 0.7f * amt * (lp[(size_t) c] - y); // tape head: highs fade with the wear
                    float* io = c == 0 ? L : R;
                    io[i] += mix * (y - io[i]);
                }
            }
            w = (w + 1) & (len - 1);
        }
        if (mix <= 0.0f) { amt = 0.0f; swing = 0.0; }
    }

private:
    double sr = 48000.0, maxSwing = 0.0, base = 0.0, swing = 0.0, drift = 0.0, drift1 = 0.0, driftT = 0.0, ph1 = 0, ph2 = 0, ph3 = 0;
    std::array<std::vector<float>, 2> buf;
    std::array<float, 2> lp {};
    int len = 1, w = 0, driftCount = 0;
    float amt = 0.0f, mix = 0.0f, lpA = 0.5f;
    uint64_t rngS = 1;
};

/// Stereo chorus / ensemble: two slowly moving delayed copies per side (like a BBD chorus pedal), the left and
/// right copies moving in opposite phase, so the sound shimmers and widens. More = deeper, wider, more voices.
class Chorus
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        len = 1;
        while (len < (int) (0.04 * sr)) len <<= 1;
        for (auto& b : buf) b.assign ((size_t) len, 0.0f);
        w = 0; ph = 0.0; wetSm = 0.0f; depthSm = 1.0; lp = { 0, 0, 0, 0 };
        lpA = (float) std::exp (-2.0 * kPi * 9000.0 / sr);
    }
    void process (float* L, float* R, int n, float amount)
    {
        if (amount <= 0.0f && wetSm <= 1e-6f) { // idle: keep the lines filled, output untouched
            for (int i = 0; i < n; ++i) { buf[0][(size_t) w] = L[i]; buf[1][(size_t) w] = R[i]; w = (w + 1) & (len - 1); }
            wetSm = 0.0f;
            return;
        }
        static constexpr double baseMs[4] = { 7.3, 11.9, 8.9, 13.7 }, rate[4] = { 0.29, 0.47, 0.29, 0.47 }, off[4] = { 0.0, 0.33, 0.5, 0.83 };
        for (int i = 0; i < n; ++i)
        {
            buf[0][(size_t) w] = L[i] + 0.3f * R[i];
            buf[1][(size_t) w] = R[i] + 0.3f * L[i];
            wetSm += (amount - wetSm) * 0.0015f;
            depthSm += ((1.0 + 3.0 * amount) - depthSm) * (1.0 / (0.5 * sr)); // slow: depth changes bend the wet pitch
            ph += 1.0 / sr;
            if (ph > 1000.0) ph -= 1000.0;
            float y[4];
            for (int v = 0; v < 4; ++v)
            {
                const double d = (baseMs[v] + depthSm * std::sin (2.0 * kPi * (rate[v] * ph + off[v]))) * 1e-3 * sr;
                double rp = (double) w - d;
                if (rp < 0) rp += len;
                const int i0 = (int) rp;
                const float fr = (float) (rp - i0);
                const auto& b = buf[(size_t) (v < 2 ? 0 : 1)];
                const float x = b[(size_t) i0] + fr * (b[(size_t) ((i0 + 1) & (len - 1))] - b[(size_t) i0]);
                lp[(size_t) v] = x + lpA * (lp[(size_t) v] - x);
                y[v] = lp[(size_t) v];
            }
            // Wet up, dry a little down (keeps the level about even).
            const float g = 0.55f * wetSm, dry = 1.0f - 0.3f * wetSm;
            L[i] = dry * L[i] + g * (y[0] + 0.6f * y[1]);
            R[i] = dry * R[i] + g * (y[2] + 0.6f * y[3]);
            w = (w + 1) & (len - 1);
        }
    }

private:
    double sr = 48000.0, ph = 0.0, depthSm = 1.0;
    std::array<std::vector<float>, 2> buf;
    std::array<float, 4> lp {};
    int len = 1, w = 0;
    float wetSm = 0.0f, lpA = 0.5f;
};

/// Stereo tremolo (the electric piano "suitcase" auto-pan): the sound swings left / right. Its speed follows the
/// song's tempo (eighth notes, set by the processor from the host), 4.5 Hz when the host gives none.
class Tremolo
{
public:
    void prepare (double sampleRate) { sr = sampleRate; ph = 0.0; depthSm = 0.0f; hz = hzTarget; }
    void setRateHz (double r) { hzTarget = std::clamp (r, 0.5, 12.0); }
    void process (float* L, float* R, int n, float amount)
    {
        if (amount <= 0.0f && depthSm <= 1e-6f) { depthSm = 0.0f; return; }
        for (int i = 0; i < n; ++i)
        {
            depthSm += (amount - depthSm) * 0.0015f;
            hz += (hzTarget - hz) * 2e-5;
            ph += hz / sr;
            if (ph > 1.0) ph -= 1.0;
            const float s = (float) std::sin (2.0 * kPi * ph);
            L[i] *= 1.0f - depthSm * (0.5f + 0.5f * s);
            R[i] *= 1.0f - depthSm * (0.5f - 0.5f * s);
        }
    }

private:
    double sr = 48000.0, ph = 0.0, hz = 4.5, hzTarget = 4.5;
    float depthSm = 0.0f;
};
} // namespace ivory
