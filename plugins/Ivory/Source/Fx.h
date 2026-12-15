#pragma once
// Ivory — the effects after the strings: biquads (tone tilt), an 8-line feedback delay network used twice
// (a tiny one = the soundboard's wooden diffusion, a big one = the room reverb), and a gentle compressor.
// All of them take their settings every block and move smoothly (live knob changes never click).
#include <algorithm>
#include <array>
#include <cmath>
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
            phase += 0.37 / sr; if (phase > 1.0) phase -= 1.0;
            const float m1 = modDepth * (float) std::sin (2.0 * kPi * phase);
            const float m2 = modDepth * (float) std::cos (2.0 * kPi * phase * 1.31);
            // Read the 8 line outputs (fractional, linear interpolation).
            std::array<float, 8> y;
            for (size_t i = 0; i < 8; ++i)
            {
                double len = curLen[i] + (i == 1 ? m1 : (i == 6 ? m2 : 0.0f));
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
    std::array<float, 8> gain {}, lp {};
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
} // namespace ivory
