#pragma once
// Elegy — the HALL: a lush, smooth concert-hall reverb, fully live (every knob moves the sound while it rings:
// no impulse response is rebuilt, nothing crossfades).
//
// Structure (classic high-end algorithmic hall, after Jot & Chaigne 1991, Dattorro 1997, Schlecht & Habets 2017):
//   input L/R -> PRE-DELAY (live, 0-150 ms)
//             -> EARLY REFLECTIONS: per side 12 taps whose times follow a shoebox hall's first reflections, scaled
//                by SIZE, each side's taps differ (the hall surrounds the listener), smeared by two short allpasses
//                so they never "flam" on a piano attack.
//             -> INPUT DIFFUSION: 4 allpasses per side (density from the first milliseconds).
//             -> FDN: 16 delay lines (13..160 ms x SIZE), orthogonal 16x16 Hadamard mixing (lossless), per line a
//                3-band absorption (low / mid / high: T60 low = 1.3 x DECAY "warm bass ratio", high = HALL TONE),
//                so the decay is exactly DECAY seconds at mid frequencies whatever SIZE is.
//                LUSH: every line's length drifts slowly (0.05-0.9 Hz, own rate and phase), read with cubic
//                interpolation: the tail blooms and never rings metallic (no fixed comb resonances).
//             -> SHIMMER: the tail, pitched up an octave (two-grain shifter), is fed back in; each pass climbs an
//                octave higher and is softened by the high damping: a glow that grows out of the tail.
//   Output: two orthogonal taps of the 16 lines (decorrelated L/R) + early reflections. Wet only; the engine mixes.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace elegy
{
struct HallParams
{
    float size = 0.65f;      // 0..1
    float decay = 2.6f;      // seconds (T60 mid)
    float predelayMs = 24.0f;
    float tone = 0.45f;      // 0 dark .. 1 bright
    float lush = 0.35f;      // 0..1
    float shimmer = 0.0f;    // 0..1
};

class Hall
{
public:
    static constexpr int kLines = 16;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        const int maxLine = (int) (0.30 * sr) + 64;
        for (int i = 0; i < kLines; ++i)
        {
            line[(size_t) i].assign ((size_t) nextPow2 (maxLine), 0.0f);
            wpos[(size_t) i] = 0;
            lpLo[(size_t) i] = lpHi[(size_t) i] = 0.0f;
            lfoPh[(size_t) i] = 6.2831853 * frac (0.618034 * (i + 1));
            lfoHz[(size_t) i] = 0.05 + 0.85 * frac (0.7548777 * (i + 3));
        }
        const int maxPre = (int) (0.16 * sr) + 8;
        for (auto& p : pre) p.assign ((size_t) nextPow2 (maxPre + (int) (0.12 * sr)), 0.0f);
        preW = 0;
        for (int c = 0; c < 2; ++c)
        {
            for (int k = 0; k < 4; ++k) diff[(size_t) c][(size_t) k].prepare ((int) (0.02 * sr));
            for (int k = 0; k < 2; ++k) erDiff[(size_t) c][(size_t) k].prepare ((int) (0.012 * sr));
        }
        shim.assign ((size_t) nextPow2 ((int) (0.25 * sr)), 0.0f);
        shimW = 0; shimPh = 0.0; shimLp = shimHp = 0.0f; shimEnv = 0.0f;
        sizeSm = p.size; lushSm = p.lush; shimSm = p.shimmer;
        preSm = p.predelayMs;
        updateCoefs();
    }

    void setParams (const HallParams& np) { p = np; }

    /// Adds nothing to the inputs; writes the wet signal to wL / wR (overwrites).
    void process (const float* inL, const float* inR, float* wL, float* wR, int n)
    {
        // Control rate (once per call; the engine calls in 32-sample steps).
        sizeSm += (p.size - sizeSm) * 0.02f;   // size glides (~50 ms): delay lengths move like a tape, no clicks
        lushSm += (p.lush - lushSm) * 0.05f;
        shimSm += (p.shimmer - shimSm) * 0.05f;
        preSm += (p.predelayMs - preSm) * 0.05f;
        updateCoefs();
        const int preMask = (int) pre[0].size() - 1;
        const double preD = std::clamp ((double) preSm * 0.001 * sr, 1.0, (double) preMask - 4.0);
        const double erScale = (0.35 + 0.95 * sizeSm) * 0.001 * sr;
        const double modDepth = (0.6 + 14.0 * lushSm * lushSm + 3.0 * lushSm) * sr / 48000.0;
        const float shimG = 0.55f * shimSm;

        for (int s = 0; s < n; ++s)
        {
            // pre-delay
            pre[0][(size_t) preW] = inL[s];
            pre[1][(size_t) preW] = inR[s];
            const float xL = readFrac (pre[0], preW, preD, preMask), xR = readFrac (pre[1], preW, preD, preMask);
            // early reflections: taps read further back in the same pre-delay buffers (behind the pre-delay)
            float eL = 0.0f, eR = 0.0f;
            for (int k = 0; k < kEr; ++k)
            {
                const double dL = preD + kErMs[(size_t) k] * erScale, dR = preD + kErMs[(size_t) ((k + 5) % kEr)] * erScale * 1.07;
                const float gl = kErG[(size_t) k], gr = kErG[(size_t) ((k + 5) % kEr)];
                // Reflections come from both sides; each ear gets a different mix of the two inputs.
                eL += gl * readInt (k % 3 == 0 ? pre[1] : pre[0], preW, dL, preMask);
                eR += gr * readInt (k % 3 == 1 ? pre[0] : pre[1], preW, dR, preMask);
            }
            preW = (preW + 1) & preMask;
            eL = erDiff[0][1].process (erDiff[0][0].process (eL, 0.55f), -0.5f);
            eR = erDiff[1][1].process (erDiff[1][0].process (eR, 0.55f), -0.5f);

            // input diffusion -> FDN input
            float dL = xL + 0.35f * eL, dR = xR + 0.35f * eR;
            for (int k = 0; k < 4; ++k) { dL = diff[0][(size_t) k].process (dL, kDiffG[(size_t) k]); dR = diff[1][(size_t) k].process (dR, kDiffG[(size_t) k]); }

            // shimmer: an octave up of the previous output, fed into the tail
            float shimIn = 0.0f;
            if (shimG > 1e-4f) shimIn = shimmerSample (lastMono) * shimG;

            // FDN: read the 16 lines (modulated, cubic), absorb, mix (Hadamard), write back with input.
            alignas (32) float y[kLines];
            for (int i = 0; i < kLines; ++i)
            {
                const auto& L = line[(size_t) i];
                const int mask = (int) L.size() - 1;
                lfoPh[(size_t) i] += 6.2831853 * lfoHz[(size_t) i] / sr;
                if (lfoPh[(size_t) i] > 6.2831853) lfoPh[(size_t) i] -= 6.2831853;
                const double d = dl[(size_t) i] + modDepth * std::sin (lfoPh[(size_t) i]);
                float v = readCubic (L, wpos[(size_t) i], d, mask);
                // 3-band absorption: low / mid / high split (bands sum to v exactly), each with its own gain.
                lpLo[(size_t) i] += aLo * (v - lpLo[(size_t) i]);
                lpHi[(size_t) i] += aHi * (v - lpHi[(size_t) i]);
                const float low = lpLo[(size_t) i], high = v - lpHi[(size_t) i], mid = v - low - high;
                y[i] = gLo[(size_t) i] * low + gMid[(size_t) i] * mid + gHi[(size_t) i] * high;
            }
            hadamard16 (y);
            float oL = 0.0f, oR = 0.0f;
            for (int i = 0; i < kLines; ++i)
            {
                auto& L = line[(size_t) i];
                const int mask = (int) L.size() - 1;
                const float in = (i & 1) ? dR : dL;
                const float sign = (i & 2) ? -1.0f : 1.0f;
                L[(size_t) wpos[(size_t) i]] = y[i] + 0.25f * sign * in + (i < 8 ? shimIn * 0.25f : 0.0f);
                wpos[(size_t) i] = (wpos[(size_t) i] + 1) & mask;
                oL += kOutL[(size_t) i] * y[i];
                oR += kOutR[(size_t) i] * y[i];
            }
            oL *= 0.25f; oR *= 0.25f;
            lastMono = 0.5f * (oL + oR);
            wL[s] = wetG * (oL + erMix * eL);
            wR[s] = wetG * (oR + erMix * eR);
        }
    }

    /// Energy check for tests: the loop is lossless only if all gains are 1.
    float maxLoopGain() const { float m = 0; for (int i = 0; i < kLines; ++i) m = std::max ({ m, gLo[(size_t) i], gMid[(size_t) i], gHi[(size_t) i] }); return m; }

private:
    struct Allpass
    {
        std::vector<float> b; int w = 0, d = 1;
        void prepare (int len) { b.assign ((size_t) std::max (2, len), 0.0f); w = 0; d = std::max (1, len - 1); }
        void setDelay (int dd) { d = std::clamp (dd, 1, (int) b.size() - 1); }
        float process (float x, float g)
        {
            int r = w - d; if (r < 0) r += (int) b.size();
            const float z = b[(size_t) r];
            const float v = x + g * z;
            b[(size_t) w] = v;
            if (++w >= (int) b.size()) w = 0;
            return z - g * v;
        }
    };

    static int nextPow2 (int x) { int p = 1; while (p < x) p <<= 1; return p; }
    static double frac (double x) { return x - std::floor (x); }

    static float readInt (const std::vector<float>& b, int w, double d, int mask)
    {
        return b[(size_t) ((w - (int) d) & mask)];
    }
    static float readFrac (const std::vector<float>& b, int w, double d, int mask)
    {
        const int di = (int) d; const float f = (float) (d - di);
        const float a = b[(size_t) ((w - di) & mask)], c = b[(size_t) ((w - di - 1) & mask)];
        return a + f * (c - a);
    }
    static float readCubic (const std::vector<float>& b, int w, double d, int mask)
    {
        // d samples back (d >= 2), 4-point Lagrange around it.
        const int di = (int) d; const float t = (float) (d - di);
        const float x0 = b[(size_t) ((w - di + 1) & mask)], x1 = b[(size_t) ((w - di) & mask)];
        const float x2 = b[(size_t) ((w - di - 1) & mask)], x3 = b[(size_t) ((w - di - 2) & mask)];
        const float c0 = x1, c1 = x2 - (1.0f / 3.0f) * x0 - 0.5f * x1 - (1.0f / 6.0f) * x3;
        const float c2 = 0.5f * (x0 + x2) - x1, c3 = (1.0f / 6.0f) * (x3 - x0) + 0.5f * (x1 - x2);
        return ((c3 * t + c2) * t + c1) * t + c0;
    }

    static void hadamard16 (float* x)
    {
        for (int h = 1; h < kLines; h <<= 1)
            for (int i = 0; i < kLines; i += h << 1)
                for (int j = i; j < i + h; ++j) { const float a = x[j], b = x[j + h]; x[j] = a + b; x[j + h] = a - b; }
        for (int i = 0; i < kLines; ++i) x[i] *= 0.25f; // 1/sqrt(16): orthogonal
    }

    void updateCoefs()
    {
        const double scale = 0.30 + 1.05 * sizeSm;
        const double t60 = std::max (0.2, (double) p.decay);
        const double t60Lo = t60 * 1.3;                                // warm hall: bass rings a little longer
        const double t60Hi = t60 * (0.22 + 0.68 * p.tone);              // dark velvet .. bright stone
        for (int i = 0; i < kLines; ++i)
        {
            dl[(size_t) i] = kLineMs[(size_t) i] * 0.001 * sr * scale;
            const double sec = dl[(size_t) i] / sr;
            gMid[(size_t) i] = (float) std::pow (10.0, -3.0 * sec / t60);
            gLo[(size_t) i] = (float) std::pow (10.0, -3.0 * sec / t60Lo);
            gHi[(size_t) i] = (float) std::pow (10.0, -3.0 * sec / t60Hi);
        }
        aLo = (float) (1.0 - std::exp (-2.0 * 3.14159265 * 260.0 / sr));
        aHi = (float) (1.0 - std::exp (-2.0 * 3.14159265 * (2500.0 + 5000.0 * p.tone) / sr));
        // Diffusers follow the size a little (bigger hall = slower build-up).
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 4; ++k)
                diff[(size_t) c][(size_t) k].setDelay ((int) (kDiffMs[(size_t) k] * (c ? 1.13 : 1.0) * (0.6 + 0.6 * sizeSm) * 0.001 * sr));
        for (int c = 0; c < 2; ++c)
        {
            erDiff[(size_t) c][0].setDelay ((int) ((c ? 5.3 : 4.7) * 0.001 * sr));
            erDiff[(size_t) c][1].setDelay ((int) ((c ? 1.7 : 2.1) * 0.001 * sr));
        }
        // Level: a longer hall is louder (as in reality) but not without bound.
        wetG = (float) (0.9 * std::pow (t60 / 2.6, -0.25) * std::pow (scale / 0.98, -0.2));
        erMix = (float) (0.55 - 0.25 * sizeSm);
    }

    float shimmerSample (float x)
    {
        // Two-grain octave-up shifter: grains of ~70 ms read at double speed, crossfaded with a sine window.
        const int mask = (int) shim.size() - 1;
        shim[(size_t) shimW] = x;
        const double grain = 0.07 * sr;
        shimPh += 1.0 / grain;
        if (shimPh >= 1.0) shimPh -= 1.0;
        float y = 0.0f;
        for (int g = 0; g < 2; ++g)
        {
            double ph = shimPh + 0.5 * g; if (ph >= 1.0) ph -= 1.0;
            // delay shrinks from `grain` to 0 over a grain: read speed 2x = octave up.
            const double d = 2.0 + (1.0 - ph) * grain;
            const float w = (float) std::sin (3.14159265 * ph);
            y += w * w * readFrac (shim, shimW, d, mask);
        }
        shimW = (shimW + 1) & mask;
        // band-limit (no fizz, no rumble) and keep it soft
        shimLp += 0.35f * (y - shimLp);
        shimHp += 0.01f * (shimLp - shimHp);
        const float out = shimLp - shimHp;
        return std::tanh (out * 2.0f) * 0.5f;
    }

    static constexpr int kEr = 12;
    static constexpr std::array<double, kLines> kLineMs { 13.7, 17.9, 21.3, 26.1, 31.7, 37.3, 43.9, 50.3,
                                                          58.1, 66.7, 75.1, 85.9, 97.3, 109.9, 124.3, 141.1 };
    static constexpr std::array<float, kLines> kOutL { 1, -1, 1, 1, -1, 1, -1, -1, 1, 1, -1, 1, 1, -1, -1, 1 };
    static constexpr std::array<float, kLines> kOutR { 1, 1, -1, 1, 1, -1, -1, 1, -1, 1, 1, -1, 1, 1, -1, -1 };
    static constexpr std::array<double, 4> kDiffMs { 4.77, 3.59, 12.73, 9.31 };
    static constexpr std::array<float, 4> kDiffG { 0.72f, 0.70f, 0.62f, 0.62f };
    static constexpr std::array<double, kEr> kErMs { 7.1, 11.9, 16.3, 19.7, 23.9, 29.3, 34.1, 41.7, 47.3, 55.9, 63.1, 71.3 };
    static constexpr std::array<float, kEr> kErG { 0.62f, -0.55f, 0.50f, 0.46f, -0.42f, 0.38f, -0.33f, 0.30f, 0.27f, -0.23f, 0.20f, 0.17f };

    double sr = 48000.0;
    HallParams p;
    std::array<std::vector<float>, kLines> line;
    std::array<int, kLines> wpos {};
    std::array<double, kLines> dl {}, lfoPh {}, lfoHz {};
    std::array<float, kLines> gLo {}, gMid {}, gHi {}, lpLo {}, lpHi {};
    float aLo = 0.03f, aHi = 0.3f, wetG = 1.0f, erMix = 0.4f, lastMono = 0.0f;
    std::array<std::vector<float>, 2> pre;
    int preW = 0;
    std::array<std::array<Allpass, 4>, 2> diff;
    std::array<std::array<Allpass, 2>, 2> erDiff;
    std::vector<float> shim;
    int shimW = 0;
    double shimPh = 0.0;
    float shimLp = 0, shimHp = 0, shimEnv = 0;
    float sizeSm = 0.65f, lushSm = 0.35f, shimSm = 0.0f, preSm = 24.0f;
};
} // namespace elegy
