#pragma once
// Maya — listening to the audio.
//
// AUDIO THREAD (BandAnalyzer): every instance splits its input into 30 third-octave bands (25 Hz ..
// 20 kHz) and keeps a fast "energy envelope" per band (instant attack, ~60 ms release, so a kick
// shorter than one video frame is still seen by the next frame). Published as atomics.
//
// SENDS: Maya on any FL mixer track can publish its bands to one of 4 global "send" slots (A-D).
// All instances of the plugin live in the same DLL inside FL's process, so a plain global is shared
// between them. The instance that shows the picture reads them = several tracks drive one video with
// no sidechain routing at all. (A bridged / separate-process plugin would not see the sends.)
//
// RENDER THREAD (Listener): a listener picks one input and a frequency window, turns its energy into
// a 0..1 value (auto-levelled against its own recent peak, so quiet and loud tracks both move the
// picture), either as LEVEL or as HITS (onsets only), with attack / release smoothing.
#include <atomic>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdint>
#include "MayaParams.h"

namespace maya
{
/// Band centre frequencies: 25 Hz * 2^(k/3).
inline float bandFreq (int k) { return 25.0f * std::pow (2.0f, (float) k / 3.0f); }

using BandArray = std::array<std::atomic<float>, kBands>;

inline int64_t nowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds> (
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

/// One global send slot (A-D). Written by the sending instance's audio thread, read by any viewer.
struct SendSlot
{
    BandArray bands {};
    std::atomic<int64_t> stampMs { 0 };   // last write; a slot not written for 300 ms reads as silence
};
inline std::array<SendSlot, 4> gSends {};

class BandAnalyzer
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        // Two identical band-pass stages in series (4th order): steep skirts, so a kick doesn't leak into
        // the hats' window (-100 dB at 7 octaves instead of -50). Q 3 keeps the dips between
        // neighbouring bands under 0.5 dB when their energies are summed.
        const double q = 3.0;
        for (int k = 0; k < kBands; ++k)
        {
            auto& b = filt[(size_t) k];
            const double f = bandFreq (k);
            b.active = f < 0.45 * sr;
            b.z1 = b.z2 = b.z3 = b.z4 = 0.0;
            b.pow = 0.0;
            b.c = 1.0 - std::exp (-1.0 / (sr * std::max (0.002, 1.5 / f)));
            env[(size_t) k] = 0.0f;
            if (! b.active)
                continue;
            // RBJ band-pass, 0 dB peak gain.
            const double w0 = 2.0 * 3.14159265358979323846 * f / sr;
            const double alpha = std::sin (w0) / (2.0 * q);
            const double a0 = 1.0 + alpha;
            b.b0 = alpha / a0;
            b.b2 = -alpha / a0;
            b.a1 = -2.0 * std::cos (w0) / a0;
            b.a2 = (1.0 - alpha) / a0;
        }
        counted = 0;
        decay = (float) std::exp (-(double) kChunk / (sr * 0.06));
    }

    /// Feed audio (mono or stereo; R may be null). Writes the envelopes into `out` every 128 samples.
    void process (const float* L, const float* R, int n, BandArray& out)
    {
        for (int i = 0; i < n; ++i)
        {
            float x = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
            if (! std::isfinite (x))
                x = 0.0f;
            for (auto& b : filt)
            {
                if (! b.active)
                    continue;
                // Transposed direct form II (b1 = 0 for a band-pass).
                const double y1 = b.b0 * x + b.z1;
                b.z1 = -b.a1 * y1 + b.z2;
                b.z2 = b.b2 * x - b.a2 * y1;
                const double y = b.b0 * y1 + b.z3;
                b.z3 = -b.a1 * y + b.z4;
                b.z4 = b.b2 * y1 - b.a2 * y;
                // Smoothed power, time constant ~1.5 periods: a low sine reads steady, not as ripple.
                b.pow += (y * y - b.pow) * b.c;
            }
            if (++counted == kChunk)
            {
                counted = 0;
                for (int k = 0; k < kBands; ++k)
                {
                    auto& b = filt[(size_t) k];
                    // Power x2 = the squared amplitude of a sine (a full-scale sine reads 1.0).
                    const float ms = (float) (2.0 * b.pow);
                    env[(size_t) k] = std::max (ms, env[(size_t) k] * decay);
                    out[(size_t) k].store (env[(size_t) k], std::memory_order_relaxed);
                }
            }
        }
    }

private:
    static constexpr int kChunk = 128;
    struct Biquad { double b0 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0, z3 = 0, z4 = 0, pow = 0, c = 0; bool active = false; };
    std::array<Biquad, kBands> filt {};
    std::array<float, kBands> env {};
    double sr = 48000.0;
    float decay = 0.9f;
    int counted = 0;
};

struct ListenerSettings
{
    int input = 0;            // 0 this track, 1 sidechain, 2..5 send A..D
    float freq = 100.0f;      // centre, Hz
    float width = 1.0f;       // octaves
    int mode = 0;             // 0 level, 1 hits
    float range = 24.0f;      // dB that map onto 0..1 (below the recent peak)
    float attackMs = 5.0f;
    float releaseMs = 200.0f;
};

/// Turns band energies into one 0..1 control value. Pure (no globals): testable.
class Listener
{
public:
    float value() const { return out; }
    float levelDb() const { return lastDb; }

    /// `bands`: 30 energies (linear, amplitude^2). `dt`: seconds since the last call.
    float update (const float* bands, const ListenerSettings& s, float dt)
    {
        // Energy inside the frequency window (soft 1/3-octave edges).
        double e = 0.0, wsum = 0.0;
        int nearest = 0;
        float nearestDist = 1e9f;
        for (int k = 0; k < kBands; ++k)
        {
            const float dist = std::abs (std::log2 (bandFreq (k) / std::max (1.0f, s.freq)));
            if (dist < nearestDist) { nearestDist = dist; nearest = k; }
            const float w = std::clamp ((s.width * 0.5f + 1.0f / 6.0f - dist) * 3.0f, 0.0f, 1.0f);
            e += w * bands[k];
            wsum += w;
        }
        if (wsum <= 0.0)
            e = bands[nearest];
        double total = 0.0;
        for (int k = 0; k < kBands; ++k)
            total += bands[k];
        const float db = 10.0f * std::log10 ((float) e + 1e-12f);
        const float totalDb = 10.0f * std::log10 ((float) total + 1e-12f);
        lastDb = db;

        // Auto level: follow the window's own peak (instant up, 3 dB/s down, never below -60 dB), but
        // never more than 18 dB below the whole input's peak: otherwise a window with nothing in it
        // (hats on a kick-only track) would turn the leakage of other sounds into a full-scale signal.
        peakDb = db > peakDb ? db : std::max (-60.0f, peakDb - 3.0f * dt);
        totalPeakDb = totalDb > totalPeakDb ? totalDb : std::max (-60.0f, totalPeakDb - 3.0f * dt);
        const float ref = std::max (peakDb, totalPeakDb - 18.0f);
        const float range = std::max (3.0f, s.range);
        const float gate = std::clamp ((db - (ref - range)) / range, 0.0f, 1.0f);

        float target = 0.0f;
        if (s.mode == 0)
        {
            target = db < -72.0f ? 0.0f : gate;
        }
        else
        {
            // Hits: how far the level jumps above the quiet just before it.
            const float rise = db - slowDb;
            target = db < -72.0f ? 0.0f : std::clamp ((rise - 2.0f) / (range * 0.5f), 0.0f, 1.0f) * std::min (1.0f, gate * 3.0f);
        }
        // The "floor" between hits: falls fast (40 ms), rises slowly (0.5 s), so every new hit stands out
        // against the quiet before it, while a sustained swell stops counting as hits within ~0.5 s.
        slowDb += (db - slowDb) * (1.0f - std::exp (-dt / (db < slowDb ? 0.04f : 0.5f)));
        if (! std::isfinite (slowDb)) slowDb = -90.0f;

        const float tau = (target > out ? s.attackMs : s.releaseMs) * 0.001f;
        out = tau <= 0.0005f ? target : out + (target - out) * (1.0f - std::exp (-dt / tau));
        out = std::clamp (out, 0.0f, 1.0f);
        return out;
    }

private:
    float out = 0.0f, peakDb = -60.0f, totalPeakDb = -60.0f, slowDb = -90.0f, lastDb = -120.0f;
};
} // namespace maya
