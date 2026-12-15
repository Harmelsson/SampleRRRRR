#pragma once
// Ivory — the SOUNDBOARD / BODY (v0.2). The strings' sound reaches the listener only through the body, and the
// body is what makes a piano sound wooden, warm and wide. v0.1 used a tiny 8-line delay network, which sounded
// thin and nearly mono ("width does nothing"). v0.2:
//
//  1. synthesise a STEREO body impulse response per piano type + PIANO # (makeBoardIr): a dense set of decaying
//     body modes (~0.05 modes/Hz in the plate region, fewer above, loss factor ~2 % so lows ring ~0.5 s and highs
//     a few ms: Ege/Boutillon/Rébillat 2013), a hump around the model's main body resonance, a brightness tilt,
//     and for small cabinets one dominant "box" mode. The two channels share mode frequencies and decays (one
//     body) but see each mode with a different strength/sign above ~250 Hz (two microphones): that is the natural
//     stereo width, while the lows stay mono-compatible. Every PIANO # draws a different set of modes.
//  2. convolve with it at ZERO latency (BoardConvolver): the first 256 taps as a direct FIR, the rest as
//     uniformly partitioned FFT convolution (overlap-save). A new impulse response (other model / PIANO #)
//     crossfades in over ~60 ms while both run on the same input spectra, so switching is click-free and live.
//
// Hand-over between threads: the message thread builds an IrSet and parks it in `pending` under a spin lock; the
// audio thread takes it with a try-lock (never blocks) and parks the retired one for the message thread to free
// (no allocation or freeing on the audio thread).
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <complex>
#include <memory>
#include <vector>
#include "Models.h"

namespace ivory
{
struct BoardIr
{
    std::vector<float> L, R; // impulse responses, same length
};

/// Deterministic random in [-1, 1).
struct BoardRng
{
    uint64_t s;
    explicit BoardRng (uint64_t seed) : s (seed * 0x9E3779B97F4A7C15ull + 0x1234567ull) { if (s == 0) s = 1; }
    double uni() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return (double) (s >> 11) * (1.0 / 4503599627370496.0) - 1.0; }
};

/// Synthesises the body impulse response for a piano type, instrument number and sample rate.
inline BoardIr makeBoardIr (const ModelSpec& m, int pianoNumber, double sr)
{
    constexpr double pi = 3.14159265358979323846;
    const int len = std::max (2048, (int) (m.boardLenSec * sr));
    BoardIr ir;
    ir.L.assign ((size_t) len, 0.0f);
    ir.R.assign ((size_t) len, 0.0f);
    std::vector<double> l ((size_t) len, 0.0), r ((size_t) len, 0.0);
    BoardRng rng ((uint64_t) (pianoNumber * 7919 + (int) (m.boardLowHz * 13.0)));
    const double fMax = std::min (14000.0, 0.45 * sr);
    double f = 40.0;
    while (f < fMax)
    {
        // Mode spacing: dense in the plate region (~20 Hz), sparser above (density ~ f^-1/2 above 1.1 kHz).
        const double spacing = (f < 1100.0 ? 20.0 : 20.0 * std::sqrt (f / 1100.0)) * (0.4 + 1.2 * (0.5 + 0.5 * rng.uni()));
        f += spacing;
        if (f >= fMax) break;
        const double oct = std::log2 (f / 500.0);
        double gainDb = (oct > 0 ? m.boardTiltDb * oct : 0.0);
        // Hump around the body's main resonance region (one octave wide).
        const double h = std::log2 (f / m.boardLowHz);
        gainDb += 6.0 * std::exp (-h * h * 1.5);
        // Radiation: small bodies radiate the lowest modes poorly.
        const double rad = (f * f) / (f * f + 0.5 * m.boardLowHz * 0.5 * m.boardLowHz);
        double a = std::pow (10.0, gainDb / 20.0) * rad * (0.3 + 0.7 * std::abs (rng.uni()));
        // Loss factor ~2 %: sigma = pi f eta; a floor so the lowest modes do not ring for seconds.
        const double eta = 0.02 * m.boardLoss * (1.0 + 0.4 * rng.uni());
        const double sigma = std::max (6.0, pi * f * eta);
        // Two microphones: same mode, different strength / sign above ~250 Hz.
        const double dec = std::clamp ((f - 150.0) / 400.0, 0.0, 1.0);
        const double th = pi * 0.25 + dec * pi * 0.5 * rng.uni();
        const double aL = a * std::cos (th) * 1.41421356, aR = a * std::sin (th) * 1.41421356;
        const double ph = pi * rng.uni();
        const double w = 2.0 * pi * f / sr, decay = std::exp (-sigma / sr);
        // Recursive oscillator: x_n = A r^n sin(w n + ph).
        double re = std::cos (ph), im = std::sin (ph), cr = decay * std::cos (w), ci = decay * std::sin (w);
        const int n = std::min (len, (int) (8.0 / sigma * sr) + 1); // until ~-70 dB
        for (int i = 0; i < n; ++i)
        {
            l[(size_t) i] += aL * im;
            r[(size_t) i] += aR * im;
            const double nr = re * cr - im * ci;
            im = re * ci + im * cr;
            re = nr;
        }
    }
    // A dominant box / resonator mode for small cabinets (toy, celesta, tine amp).
    if (m.boardBox > 0.0)
    {
        const double fb = m.boardLowHz * (1.0 + 0.05 * rng.uni()), sigma = pi * fb * 0.012;
        const double w = 2.0 * pi * fb / sr, decay = std::exp (-sigma / sr);
        double re = 1.0, im = 0.0;
        const double cr = decay * std::cos (w), ci = decay * std::sin (w);
        const double a = m.boardBox * 6.0;
        for (int i = 0; i < len; ++i)
        {
            l[(size_t) i] += a * im; r[(size_t) i] += a * im;
            const double nr = re * cr - im * ci; im = re * ci + im * cr; re = nr;
        }
    }
    // Fade the last 15 % (no truncation click), normalise to unit energy per channel (wet as loud as dry).
    const int fadeStart = (int) (len * 0.85);
    for (int i = fadeStart; i < len; ++i)
    {
        const double g = 0.5 + 0.5 * std::cos (pi * (i - fadeStart) / (double) (len - fadeStart));
        l[(size_t) i] *= g; r[(size_t) i] *= g;
    }
    double el = 0, er = 0;
    for (int i = 0; i < len; ++i) { el += l[(size_t) i] * l[(size_t) i]; er += r[(size_t) i] * r[(size_t) i]; }
    const double norm = 1.0 / std::sqrt (std::max (1e-30, 0.5 * (el + er)));
    for (int i = 0; i < len; ++i) { ir.L[(size_t) i] = (float) (l[(size_t) i] * norm); ir.R[(size_t) i] = (float) (r[(size_t) i] * norm); }
    return ir;
}

/// Zero-latency stereo convolver (L input with the L response, R with the R response).
class BoardConvolver
{
public:
    static constexpr int B = 256;           // head length = partition size
    static constexpr int kFftOrder = 9;     // 2B = 512
    static constexpr int kBins = B + 1;
    using Cpx = std::complex<float>;

    /// Spectra of one impulse response, ready for the audio thread.
    struct IrSet
    {
        int parts = 0;
        std::array<std::vector<float>, 2> headRev;        // head taps, reversed
        std::array<std::vector<Cpx>, 2> spec;             // parts x kBins
    };

    void prepare (int maxParts)
    {
        fft = std::make_unique<juce::dsp::FFT> (kFftOrder);
        maxP = maxParts;
        for (int c = 0; c < 2; ++c)
        {
            hist[(size_t) c].assign ((size_t) (2 * B), 0.0f);
            inBlk[(size_t) c].assign ((size_t) (2 * B), 0.0f);
            tailOut[(size_t) c].assign ((size_t) B, 0.0f);
            fdlC[(size_t) c].assign ((size_t) (maxP * kBins), Cpx {});
        }
        work.assign ((size_t) (4 * B), 0.0f);
        acc.assign ((size_t) kBins, Cpx {});
        // Calibrate the FFT round trip (JUCE's inverse scaling depends on the backend).
        std::fill (work.begin(), work.end(), 0.0f);
        work[0] = 1.0f;
        fft->performRealOnlyForwardTransform (work.data());
        fft->performRealOnlyInverseTransform (work.data());
        ifftScale = std::abs (work[0]) > 1e-9f ? 1.0f / work[0] : 1.0f;
        pos = 0; hpos = 0; fdlPos = 0;
    }

    /// Builds the spectra of an impulse response (message thread / prepare: allocates).
    std::unique_ptr<IrSet> build (const BoardIr& ir) const
    {
        auto s = std::make_unique<IrSet>();
        const int len = (int) ir.L.size();
        s->parts = std::clamp ((len - B + B - 1) / B, 0, maxP);
        juce::dsp::FFT f (kFftOrder);
        std::vector<float> w ((size_t) (4 * B));
        for (int c = 0; c < 2; ++c)
        {
            const auto& h = c == 0 ? ir.L : ir.R;
            auto& hr = s->headRev[(size_t) c];
            hr.assign ((size_t) B, 0.0f);
            for (int j = 0; j < B && j < len; ++j) hr[(size_t) (B - 1 - j)] = h[(size_t) j];
            auto& sp = s->spec[(size_t) c];
            sp.assign ((size_t) (s->parts * kBins), Cpx {});
            for (int p = 0; p < s->parts; ++p)
            {
                std::fill (w.begin(), w.end(), 0.0f);
                for (int j = 0; j < B; ++j)
                {
                    const int idx = B + p * B + j;
                    if (idx < len) w[(size_t) j] = h[(size_t) idx];
                }
                f.performRealOnlyForwardTransform (w.data());
                for (int k = 0; k < kBins; ++k) sp[(size_t) (p * kBins + k)] = Cpx (w[(size_t) (2 * k)], w[(size_t) (2 * k + 1)]);
            }
        }
        return s;
    }

    // ---- hand-over -------------------------------------------------------------------------------------
    void setNow (std::unique_ptr<IrSet> s) { cur = std::move (s); inc.reset(); fading = false; } // not realtime
    void publish (std::unique_ptr<IrSet> s) // message thread
    {
        std::unique_ptr<IrSet> old;
        {
            const juce::SpinLock::ScopedLockType l (lock);
            old = std::move (pending);
            pending = std::move (s);
            pendingFresh = true;
        }
    }
    void collectGarbage() // message thread
    {
        std::unique_ptr<IrSet> a;
        {
            const juce::SpinLock::ScopedLockType l (lock);
            a = std::move (retired);
        }
    }
    bool isFading() const { return fading; }

    /// in: L/R input; out: L/R wet output (overwritten). n any size.
    void process (const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        if (! fading && ! oldWaiting)
        {
            const juce::SpinLock::ScopedTryLockType l (lock);
            if (l.isLocked() && pendingFresh)
            {
                std::swap (inc, pending);
                pendingFresh = false;
                if (inc != nullptr) { fading = cur != nullptr; fadePos = 0; if (cur == nullptr) std::swap (cur, inc); }
            }
        }
        if (oldWaiting)
        {
            const juce::SpinLock::ScopedTryLockType l (lock);
            if (l.isLocked() && retired == nullptr) { std::swap (retired, inc); oldWaiting = false; }
        }
        const float* in[2] = { inL, inR };
        float* out[2] = { outL, outR };
        for (int i = 0; i < n; ++i)
        {
            const float fadeG = fading ? (float) fadePos / (float) kFade : 0.0f;
            for (int c = 0; c < 2; ++c)
            {
                const float x = in[c][i];
                auto& h = hist[(size_t) c];
                h[(size_t) hpos] = x; h[(size_t) (hpos + B)] = x;
                inBlk[(size_t) c][(size_t) (B + pos)] = x;
                const float* win = h.data() + hpos + 1;
                float y = 0.0f;
                if (cur != nullptr) y = (1.0f - fadeG) * dot (cur->headRev[(size_t) c].data(), win);
                if (fading) y += fadeG * dot (inc->headRev[(size_t) c].data(), win);
                out[c][i] = y + tailOut[(size_t) c][(size_t) pos];
            }
            hpos = hpos + 1 >= B ? 0 : hpos + 1;
            if (fading && ++fadePos >= kFade)
            {
                std::swap (cur, inc);
                fading = false;
                oldWaiting = true;
            }
            if (++pos >= B)
            {
                pos = 0;
                blockDone (fadeG);
            }
        }
    }

private:
    static float dot (const float* a, const float* b)
    {
        float s0 = 0, s1 = 0, s2 = 0, s3 = 0;
        for (int j = 0; j < B; j += 4) { s0 += a[j] * b[j]; s1 += a[j + 1] * b[j + 1]; s2 += a[j + 2] * b[j + 2]; s3 += a[j + 3] * b[j + 3]; }
        return (s0 + s1) + (s2 + s3);
    }

    void blockDone (float fadeG)
    {
        fdlPos = fdlPos == 0 ? maxP - 1 : fdlPos - 1; // newest spectrum goes to slot fdlPos
        for (int c = 0; c < 2; ++c)
        {
            auto& ib = inBlk[(size_t) c];
            std::copy (ib.begin(), ib.end(), work.begin());
            std::fill (work.begin() + 2 * B, work.end(), 0.0f);
            fft->performRealOnlyForwardTransform (work.data());
            auto& f = fdlC[(size_t) c];
            for (int k = 0; k < kBins; ++k) f[(size_t) (fdlPos * kBins + k)] = Cpx (work[(size_t) (2 * k)], work[(size_t) (2 * k + 1)]);
            // Shift the input window: the current block becomes the previous one.
            std::copy (ib.begin() + B, ib.end(), ib.begin());

            std::fill (acc.begin(), acc.end(), Cpx {});
            auto mac = [&] (const IrSet& s, float g)
            {
                for (int p = 0; p < s.parts; ++p)
                {
                    const int slot = (fdlPos + p) % maxP;
                    const Cpx* xs = f.data() + slot * kBins;
                    const Cpx* hs = s.spec[(size_t) c].data() + p * kBins;
                    for (int k = 0; k < kBins; ++k) acc[(size_t) k] += g * xs[k] * hs[k];
                }
            };
            if (cur != nullptr) mac (*cur, 1.0f - fadeG);
            if (fading && inc != nullptr) mac (*inc, fadeG);
            for (int k = 0; k < kBins; ++k) { work[(size_t) (2 * k)] = acc[(size_t) k].real(); work[(size_t) (2 * k + 1)] = acc[(size_t) k].imag(); }
            std::fill (work.begin() + 2 * kBins, work.end(), 0.0f);
            fft->performRealOnlyInverseTransform (work.data());
            // Overlap-save: the last B samples are valid. They are the convolution with the TAIL (which starts B
            // samples late), so they are played during the NEXT block: no latency.
            auto& to = tailOut[(size_t) c];
            for (int j = 0; j < B; ++j) to[(size_t) j] = work[(size_t) (B + j)] * ifftScale;
        }
    }

    static constexpr int kFade = 3000;
    std::unique_ptr<juce::dsp::FFT> fft;
    int maxP = 1, pos = 0, hpos = 0, fdlPos = 0, fadePos = 0;
    std::array<std::vector<float>, 2> hist, inBlk, tailOut;
    std::array<std::vector<Cpx>, 2> fdlC;
    std::vector<Cpx> acc;
    std::vector<float> work;
    float ifftScale = 1.0f;
    std::unique_ptr<IrSet> cur, inc, pending, retired;
    bool fading = false, pendingFresh = false, oldWaiting = false;
    juce::SpinLock lock;
};
} // namespace ivory
