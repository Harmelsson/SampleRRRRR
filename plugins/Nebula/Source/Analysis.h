#pragma once
// Nebula — the analysed sample. Loading a file turns it into a short-time spectrum (STFT) once, on a background
// thread; playback then only READS these frames (at any speed, any position, any pitch) and resynthesises.
//
// Layout: FFT size kN = 4096, hop kH = 1024 (4x overlap, Hann window). Frame j is centred on sample j * kH.
// Per frame, channel and bin we keep
//   mag   - magnitude (float)
//   phase - phase, quantised to int16 (2*pi / 65536 steps: inaudible)
// A bin's TRUE frequency (the classic phase-vocoder estimate) comes from the phase advance between a frame and the
// one before it; the engine computes it on the fly from these quantised phases (trueBinOffset), so the small
// quantisation errors telescope instead of drifting: resynthesising at speed 1 / pitch 1 reproduces the sample
// exactly (the engine's identity test, -80 dB).
// Memory: 6 bytes per bin: 2049 bins * 2812 frames (60 s at 48 kHz) * 2 channels * 6 B = 69 MB. Hence the cap
// (kMaxSeconds); a typical 10 s stereo sample takes ~12 MB.
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "Spiral.h"

namespace nebula
{
inline constexpr int kOrder = 12;
inline constexpr int kN = 1 << kOrder;  // 4096
inline constexpr int kH = kN / 4;       // 1024
inline constexpr int kBins = kN / 2 + 1; // 2049
inline constexpr double kMaxSeconds = 60.0;
inline constexpr float kPhaseScale = 32767.0f / 3.14159265358979f;
inline constexpr int kDisplayBins = 600;      // the spiral for display: 60 per octave (5 per semitone)
inline constexpr int kEnvPoints = 512;        // the sample's loudness around the time ring

inline float princarg (float a)
{
    constexpr float pi = 3.14159265358979f, twoPi = 6.28318530717959f;
    return a - twoPi * std::floor ((a + pi) / twoPi);
}

/// Periodic Hann window (sums to a constant at 4x overlap, so analysis + resynthesis is exact).
inline const std::vector<float>& hann()
{
    static const std::vector<float> w = [] {
        std::vector<float> v ((size_t) kN);
        for (int i = 0; i < kN; ++i) v[(size_t) i] = 0.5f - 0.5f * std::cos (6.28318530717959f * (float) i / (float) kN);
        return v;
    }();
    return w;
}

struct Analysis
{
    double sampleRate = 48000.0;
    int channels = 1, frames = 0, lengthSamples = 0;
    std::vector<float> mag;
    std::vector<int16_t> phase;
    std::vector<uint8_t> onset;                 // 1 = a transient starts in this frame (phase reset point)
    std::array<float, kEnvPoints> envelope {};  // loudness 0..1 along the sample (time ring picture)
    std::array<float, kDisplayBins> average {}; // mean spectrum on the spiral, 0..1 (idle picture)
    std::string name, path;
    bool truncated = false, isDemo = false;

    size_t at (int ch, int frame) const { return ((size_t) ch * (size_t) frames + (size_t) frame) * (size_t) kBins; }
    double seconds() const { return (double) lengthSamples / sampleRate; }
};

/// True frequency of bin k, as an offset from the bin centre (in bins, about -2..2), from the phase advance between
/// a frame (phaseF) and the one before it (phasePrev). The engine uses frame 1's for frame 0 (nothing before it).
inline float trueBinOffset (const int16_t* phaseF, const int16_t* phasePrev, int k)
{
    constexpr float halfPi = 1.57079632679490f;
    const float expected = (float) (k & 3) * halfPi; // 2*pi*k*kH/kN with kH = kN/4, wrapped
    const float adv = ((float) phaseF[k] - (float) phasePrev[k]) / kPhaseScale;
    return princarg (adv - expected) * (float) kN / (6.28318530717959f * (float) kH);
}

/// Analyses audio (channels x length). Returns nullptr when `cancelled` says so. Runs on a background thread.
inline std::shared_ptr<Analysis> analyse (const juce::AudioBuffer<float>& audio, double sr,
                                          std::function<bool()> cancelled = {}, std::function<void (float)> progress = {})
{
    auto a = std::make_shared<Analysis>();
    a->sampleRate = sr;
    a->channels = std::clamp (audio.getNumChannels(), 1, 2);
    a->lengthSamples = audio.getNumSamples();
    a->frames = a->lengthSamples / kH + 3; // frame j centred on j*kH; the last frames hold the tail
    const size_t total = (size_t) a->channels * (size_t) a->frames * (size_t) kBins;
    a->mag.assign (total, 0.0f);
    a->phase.assign (total, 0);
    a->onset.assign ((size_t) a->frames, 0);

    juce::dsp::FFT fft (kOrder);
    std::vector<float> buf ((size_t) kN * 2);
    const auto& w = hann();
    for (int ch = 0; ch < a->channels; ++ch)
    {
        const float* x = audio.getReadPointer (ch);
        for (int f = 0; f < a->frames; ++f)
        {
            if ((f & 31) == 0)
            {
                if (cancelled && cancelled()) return nullptr;
                if (progress) progress (((float) ch + (float) f / (float) a->frames) / (float) a->channels);
            }
            const int start = f * kH - kN / 2;
            for (int i = 0; i < kN; ++i)
            {
                const int si = start + i;
                buf[(size_t) i] = (si >= 0 && si < a->lengthSamples) ? x[si] * w[(size_t) i] : 0.0f;
            }
            std::fill (buf.begin() + kN, buf.end(), 0.0f);
            fft.performRealOnlyForwardTransform (buf.data(), true);
            const size_t base = a->at (ch, f);
            for (int k = 0; k < kBins; ++k)
            {
                const float re = buf[(size_t) (2 * k)], im = buf[(size_t) (2 * k + 1)];
                const float m = std::sqrt (re * re + im * im);
                const float ph = m > 0.0f ? std::atan2 (im, re) : 0.0f;
                a->mag[base + (size_t) k] = m;
                a->phase[base + (size_t) k] = (int16_t) std::clamp (std::lround (ph * kPhaseScale), -32767l, 32767l);
            }
        }
    }

    // Transients: positive spectral flux of log magnitude (all channels), peak-picked against a running median-ish
    // average. These frames get a phase reset during playback, so drums stay crisp when slowed down.
    std::vector<float> flux ((size_t) a->frames, 0.0f), energy ((size_t) a->frames, 0.0f);
    for (int f = 1; f < a->frames; ++f)
    {
        float fl = 0.0f, e = 0.0f;
        for (int ch = 0; ch < a->channels; ++ch)
        {
            const float* m0 = &a->mag[a->at (ch, f - 1)];
            const float* m1 = &a->mag[a->at (ch, f)];
            for (int k = 2; k < kBins; k += 2)
            {
                const float d = std::log1p (m1[k] * 4.0f) - std::log1p (m0[k] * 4.0f);
                if (d > 0.0f) fl += d;
                e += m1[k] * m1[k];
            }
        }
        flux[(size_t) f] = fl;
        energy[(size_t) f] = e;
    }
    for (int f = 2; f < a->frames - 1; ++f)
    {
        float mean = 0.0f;
        int n = 0;
        for (int j = std::max (1, f - 8); j < f; ++j) { mean += flux[(size_t) j]; ++n; }
        mean = n > 0 ? mean / (float) n : 0.0f;
        const bool peak = flux[(size_t) f] > flux[(size_t) (f - 1)] && flux[(size_t) f] >= flux[(size_t) (f + 1)];
        if (peak && flux[(size_t) f] > 2.5f * mean + 1.0f && energy[(size_t) f] > 1.0e-6f
            && (f < 3 || a->onset[(size_t) (f - 1)] + a->onset[(size_t) (f - 2)] == 0))
            a->onset[(size_t) f] = 1;
    }

    // Pictures: loudness along the sample, mean spectrum on the spiral.
    float envMax = 1.0e-9f;
    for (int i = 0; i < kEnvPoints; ++i)
    {
        const int f = std::clamp ((int) ((double) i / kEnvPoints * a->frames), 0, a->frames - 1);
        envMax = std::max (envMax, a->envelope[(size_t) i] = std::sqrt (energy[(size_t) f]));
    }
    for (auto& e : a->envelope) e = std::pow (e / envMax, 0.6f);
    std::array<double, kDisplayBins> avg {};
    for (int ch = 0; ch < a->channels; ++ch)
        for (int f = 0; f < a->frames; f += 2)
        {
            const float* m = &a->mag[a->at (ch, f)];
            for (int k = 1; k < kBins; ++k)
            {
                const double s = spiral::sOfHz (k * sr / kN);
                const int d = (int) (s * kDisplayBins / spiral::kOctaves);
                if (d >= 0 && d < kDisplayBins) avg[(size_t) d] += (double) m[k] * m[k];
            }
        }
    double avgMax = 1.0e-12;
    for (auto v : avg) avgMax = std::max (avgMax, v);
    for (int d = 0; d < kDisplayBins; ++d)
    {
        const double db = 10.0 * std::log10 (avg[(size_t) d] / avgMax + 1.0e-12);
        a->average[(size_t) d] = (float) std::clamp ((db + 60.0) / 60.0, 0.0, 1.0);
    }
    if (progress) progress (1.0f);
    return a;
}

/// The built-in sound (so Nebula makes sound before any sample is dropped in): a slowly opening, gliding chord of
/// breathy saw-ish voices over a soft pulse, ~8 s. Deterministic.
inline juce::AudioBuffer<float> makeDemoSound (double sr)
{
    const int n = (int) (8.0 * sr);
    juce::AudioBuffer<float> b (2, n);
    b.clear();
    const double notes[] = { 130.81, 196.00, 246.94, 329.63, 392.00 }; // C3 G3 B3 E4 G4
    uint32_t rng = 12345u;
    auto noise = [&rng] { rng = rng * 1664525u + 1013904223u; return (float) ((int32_t) rng) / 2147483648.0f; };
    double ph[5][8] = {};
    float lp = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr;
        const float open = (float) std::min (1.0, t / 5.0);
        float l = 0.0f, r = 0.0f;
        for (int v = 0; v < 5; ++v)
        {
            const double glide = 1.0 + 0.012 * std::sin (0.7 * t + v);
            const float vEnv = (float) std::clamp ((t - v * 0.6) / 1.2, 0.0, 1.0);
            for (int h = 1; h <= 8; ++h)
            {
                ph[v][h - 1] += 6.283185307 * notes[v] * glide * h / sr;
                const float amp = vEnv * 0.06f / (float) h * (h <= 2 + (int) (open * 6.0f) ? 1.0f : 0.15f);
                const float s = amp * (float) std::sin (ph[v][h - 1]);
                const float pan = (float) (v % 2 == 0 ? 0.35 : 0.65);
                l += s * (1.0f - pan);
                r += s * pan;
            }
        }
        lp += 0.02f * (noise() - lp);
        const float pulse = (float) std::pow (std::max (0.0, std::sin (6.283185307 * 1.0 * t)), 12.0);
        const float breath = lp * 0.4f * (0.3f + open) + noise() * 0.01f * open;
        const float kick = pulse * 0.18f * (float) std::sin (6.283185307 * 55.0 * t);
        b.setSample (0, i, l + breath + kick);
        b.setSample (1, i, r + breath + kick);
    }
    // fade the edges
    for (int i = 0; i < (int) (0.01 * sr); ++i)
        for (int c = 0; c < 2; ++c) b.setSample (c, i, b.getSample (c, i) * (float) i / (float) (0.01 * sr));
    return b;
}
} // namespace nebula
