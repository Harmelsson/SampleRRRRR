#pragma once
// CleanLimiter (Ripple v0.2) — a transparent look-ahead peak limiter in front of the shared safety stage.
//
// Why: the shared SafetyStage limiter has zero look-ahead (instant attack), so every transient that reaches it is
// flattened in one sample = audible crackle. Marc heard v0.1 as "artificial, lots of artifacts, not clean"; part of
// that was pebble onsets and chords hitting that stage. This limiter sees 1.5 ms ahead, so the gain glides down
// *before* a peak arrives (a straight ramp, no step) and the safety stage below it normally never has to act.
//
// Method (classic): need[n] = min(1, thr / |x[n]|); hold = minimum of need over the last L samples; gain = moving
// average of hold over L samples (ramps from 1 to the needed value exactly as the peak arrives); then a slow release
// (gain may only rise along a one-pole curve). Audio is delayed by L samples (reported as plug-in latency).
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace ripple
{
class CleanLimiter
{
public:
    static constexpr float kThreshold = 0.708f; // -3 dBFS: 1 dB under the safety stage's limiter

    void prepare (double sr)
    {
        len = std::max (8, (int) std::round (0.0015 * sr));
        delayL.assign ((size_t) len, 0.0f);
        delayR.assign ((size_t) len, 0.0f);
        holdBuf.assign ((size_t) len, 1.0f);
        needBuf.assign ((size_t) len + 1, 1.0f); // one longer than the delay: the ramp is complete on the peak itself
        needPos = 0;
        sum = (double) len;
        pos = 0;
        gain = 1.0f;
        release = (float) std::exp (-1.0 / (0.25 * sr));
    }
    int latency() const { return len; }
    float reductionDb() const { return 20.0f * std::log10 (std::max (1.0e-6f, gain)); }

    void process (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const float x = L[i], y = R != nullptr ? R[i] : 0.0f;
            const float pk = std::max (std::abs (x), std::abs (y));
            needBuf[(size_t) needPos] = pk > kThreshold ? kThreshold / pk : 1.0f;
            if (++needPos > len) needPos = 0;
            float hold = 1.0f;
            for (float v : needBuf) hold = std::min (hold, v); // L is ~72 samples: a plain scan is cheap enough
            sum += (double) hold - (double) holdBuf[(size_t) pos];
            holdBuf[(size_t) pos] = hold;
            const float ramp = (float) (sum / len);
            gain = ramp < gain ? ramp : ramp + (gain - ramp) * release;
            const float dl = delayL[(size_t) pos], dr = delayR[(size_t) pos];
            delayL[(size_t) pos] = x;
            delayR[(size_t) pos] = y;
            if (++pos >= len) pos = 0;
            L[i] = dl * gain;
            if (R != nullptr) R[i] = dr * gain;
        }
    }

private:
    int len = 72, pos = 0, needPos = 0;
    std::vector<float> delayL, delayR, holdBuf, needBuf;
    double sum = 72.0;
    float gain = 1.0f, release = 0.9999f;
};
} // namespace ripple
