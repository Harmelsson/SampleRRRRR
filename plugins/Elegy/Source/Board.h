#pragma once
// Elegy — the SOUNDBOARD and the microphones. In a real grand nothing of the strings is heard directly: the strings
// push the bridge, the bridge drives the soundboard, the soundboard radiates. So the board's response colours
// every note, and WHERE along the bridge a string sits decides how it excites the board's modes (that is what
// makes the bass sound from one side and the treble from the other, with a natural, non-panned width).
//
//  1. makeBoardSet synthesises FOUR impulse responses per character + instrument # + microphone setup:
//     bridge point (bass end, treble end) x microphone (left, right). All four share the same board modes
//     (frequencies, decays), but each mode is seen with its own strength and sign at each bridge point and each
//     microphone (mode shapes). Low modes are global (all four see them alike = solid, mono-compatible bass),
//     high modes are local (decorrelated = air and width). Board data: modal density of a ~2.7 m board
//     (one mode every ~12-20 Hz below ~1.2 kHz, sparser above), loss factor ~1.5-2.5 % (Ege, Boutillon & Rébillat,
//     JSV 2013; Berthaut, Ichchou & Jézéquel 2003), radiation weak below the first modes, falling above ~3 kHz.
//     The microphone setup moves the pickups: PLAYER (bass left, treble right, as heard from the bench),
//     INSIDE THE LID (close, wide, bright), AUDIENCE (from the hall: mirrored, narrower, darker).
//  2. TrueStereoConvolver: input 0 = everything that drives the bass end of the bridge, input 1 = the treble end;
//     out L = in0*IR(bass,L) + in1*IR(treble,L), out R likewise. Zero latency (256-tap direct head + uniformly
//     partitioned FFT tail); a new set crossfades in over ~60 ms (live, click-free).
//
// Hand-over between threads: the message thread builds an IrSet and parks it in `pending` under a spin lock; the
// audio thread takes it with a try-lock (never blocks) and parks the retired one for the message thread to free.
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <memory>
#include <vector>
#include "Character.h"

namespace elegy
{
/// 4 impulse responses: [bridge point 0 = bass end, 1 = treble end][mic 0 = L, 1 = R], same length.
struct BoardSet
{
    std::array<std::array<std::vector<float>, 2>, 2> ir;
    /// VOICING: what a piano technician does when voicing the hammers to the board — notes whose fundamental hits a
    /// strong body resonance are made a little softer, notes in a weak spot a little stronger. dB per 1/24 octave
    /// from 16 Hz (kVoicingSteps steps). Filled by makeBoardSet; the engine applies it per key at every blow.
    static constexpr int kVoicingSteps = 960;
    std::array<std::array<float, kVoicingSteps>, 2> relPower {}; // [bridge end] body power / mean, smoothed
    static double voicingIndex (double f) { return std::clamp (96.0 * std::log2 (std::max (16.0, f) / 16.0), 0.0, kVoicingSteps - 1.001); }
};

/// Deterministic random in [-1, 1).
struct BoardRng
{
    uint64_t s;
    explicit BoardRng (uint64_t seed) : s (seed * 0x9E3779B97F4A7C15ull + 0x1234567ull) { if (s == 0) s = 1; }
    double uni() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return (double) (s >> 11) * (1.0 / 4503599627370496.0) - 1.0; }
    double gauss() { return (uni() + uni() + uni() + uni()) * 0.866; }
};

/// Microphone setups (the `mic` parameter).
struct MicSetup
{
    double cross;      // how strongly a bridge end is heard in the far microphone (0 = hard split, 1 = mono)
    double delayMs;    // extra arrival time at the far microphone
    double tiltDb;     // brightness of the pickup, dB per octave above 1 kHz
    double decorrHz;   // above this, the two microphones see modes independently
    bool mirrored;     // bass on the right (audience view)
};
inline MicSetup micSetup (int mic)
{
    switch (mic)
    {
        case 1:  return { 0.32, 0.85, 0.9, 180.0, false }; // inside the lid: close, wide, bright
        case 2:  return { 0.72, 0.30, -0.8, 320.0, true };  // audience: mirrored, narrower, darker
        default: return { 0.50, 0.55, 0.0, 240.0, false }; // player: bass left, treble right
    }
}

inline BoardSet makeBoardSet (const CharacterSpec& c, int pianoNumber, int mic, double sr)
{
    constexpr double pi = 3.14159265358979323846;
    const MicSetup ms = micSetup (mic);
    const int len = std::max (4096, (int) (0.62 * sr));
    std::array<std::array<std::vector<double>, 2>, 2> acc;
    for (auto& e : acc) for (auto& m : e) m.assign ((size_t) len, 0.0);
    BoardRng rng ((uint64_t) (pianoNumber * 7919 + (int) (c.boardLowHz * 13.0) + mic * 104729));
    const double fMax = std::min (15000.0, 0.45 * sr);
    double f = 32.0;
    while (f < fMax)
    {
        const double spacing = (f < 1200.0 ? 12.0 : 12.0 * std::sqrt (f / 1200.0)) * c.boardDensity * (0.35 + 1.3 * (0.5 + 0.5 * rng.uni()));
        f += spacing;
        if (f >= fMax) break;
        // Radiated level per mode: rises through the first body modes, plateau, falls above ~3 kHz.
        const double lowR = std::pow (f / c.boardLowHz, 2.0);
        double gainDb = 10.0 * std::log10 (lowR / (1.0 + lowR));
        const double oct = std::log2 (f / 1000.0);
        if (oct > 0.0) gainDb += (c.boardTiltDb + ms.tiltDb) * oct;
        if (f > 3200.0) gainDb -= 4.0 * std::log2 (f / 3200.0);
        const double w = std::log2 (f / 280.0);
        gainDb += c.boardWarmDb * std::exp (-w * w * 1.2) + 3.0 * std::exp (-std::pow (std::log2 (f / (1.6 * c.boardLowHz)), 2.0) * 2.0);
        // Loss factor ~2 % (a bit lower in the lowest modes): sigma = pi f eta.
        const double eta = 0.03 * c.boardLoss * (1.0 + 0.35 * rng.uni()) * (f < 200.0 ? 0.85 : 1.0);
        const double sigma = std::max (5.0, pi * f * eta);
        // gainDb is the wanted ENERGY response (per Hz). A mode's energy is a^2 / (4 sigma) and modes are `spacing`
        // apart, so a = sqrt(E * sigma * spacing): otherwise the fast-dying, sparse high modes would make the board
        // ~6 dB/octave too dark.
        const double a = std::pow (10.0, gainDb / 20.0) * std::sqrt (sigma * spacing / 300.0) * (0.7 + 0.3 * std::abs (rng.gauss()));
        // Mode shape at the two bridge points: global (same) at low f, independent above ~400 Hz.
        const double locB = std::clamp ((f - 120.0) / 500.0, 0.0, 1.0);
        const double common = rng.gauss();
        double shape[2];
        for (int e = 0; e < 2; ++e) shape[e] = std::sqrt (1.0 - locB) * (0.8 + 0.2 * std::abs (common)) + std::sqrt (locB) * rng.gauss();
        // Two microphones: same mode, own strength / sign above decorrHz.
        const double locM = std::clamp ((f - 0.5 * ms.decorrHz) / ms.decorrHz, 0.0, 1.0);
        double micG[2];
        for (int m = 0; m < 2; ++m) micG[m] = std::sqrt (1.0 - locM) + std::sqrt (locM) * rng.gauss();
        const double ph = pi * rng.uni();
        const double wr = 2.0 * pi * f / sr, decay = std::exp (-sigma / sr);
        const int n = std::min (len, (int) (8.0 / sigma * sr) + 1);
        for (int e = 0; e < 2; ++e)
            for (int m = 0; m < 2; ++m)
            {
                // Which microphone is near which end: near = 1, far = cross (+ a little later).
                const bool near = (e == 0) == (m == 0) ? ! ms.mirrored : ms.mirrored;
                const double g = a * shape[e] * micG[m] * (near ? 1.0 : ms.cross);
                const int d = near ? 0 : (int) std::lround (ms.delayMs * 0.001 * sr);
                double re = std::cos (ph), im = std::sin (ph);
                const double cr = decay * std::cos (wr), ci = decay * std::sin (wr);
                auto& out = acc[(size_t) e][(size_t) m];
                for (int i = 0; i + d < n; ++i)
                {
                    out[(size_t) (i + d)] += g * im;
                    const double nr = re * cr - im * ci;
                    im = re * ci + im * cr;
                    re = nr;
                }
            }
    }
    // The board's non-resonant part (the stiffness / mass-controlled "direct" response of the bridge area): a nearly
    // flat, almost instantaneous response under the modes, ~2 dB below their average level. Physically it is why a
    // real grand stays even from note to note although its board has strong single modes below ~1 kHz; without it
    // a note whose fundamental falls between two body modes would sound 10+ dB weaker than its neighbour.
    {
        double eModes = 0.0;
        for (auto& ee : acc) for (auto& m : ee) for (double x : m) eModes += x * x;
        eModes /= 4.0;
        // a delta through a gentle low-pass (flat to ~5 kHz, like the board's own high-frequency roll-off)
        const int dn = 64;
        std::vector<double> d ((size_t) dn, 0.0);
        const double k = std::exp (-2.0 * pi * 6500.0 / sr);
        double y = 0.0, ed = 0.0;
        for (int i = 0; i < dn; ++i) { y = (i == 0 ? 1.0 - k : 0.0) + k * y; d[(size_t) i] = y; ed += y * y; }
        // flat level g: |D|^2 = g^2 * (sum d^2) at low f... normalise by the DC gain (1) so |D(0)| = g.
        const double g = std::sqrt (2.0 * eModes);
        (void) ed;
        for (int e = 0; e < 2; ++e)
            for (int m = 0; m < 2; ++m)
            {
                const bool near = (e == 0) == (m == 0) ? ! ms.mirrored : ms.mirrored;
                const int off = near ? 0 : (int) std::lround (ms.delayMs * 0.001 * sr);
                const double sign = (e == 1 && m == 1) || (e == 0 && m == 0) ? 1.0 : 1.0;
                for (int i = 0; i < dn && i + off < len; ++i) acc[(size_t) e][(size_t) m][(size_t) (i + off)] += sign * g * d[(size_t) i] * (near ? 1.0 : ms.cross);
            }
    }
    // Fade the last 15 % (no truncation click), normalise to unit average energy.
    const int fadeStart = (int) (len * 0.85);
    double e = 0.0;
    for (auto& ee : acc)
        for (auto& m : ee)
        {
            for (int i = fadeStart; i < len; ++i) m[(size_t) i] *= 0.5 + 0.5 * std::cos (pi * (i - fadeStart) / (double) (len - fadeStart));
            for (double x : m) e += x * x;
        }
    const double norm = 1.0 / std::sqrt (std::max (1e-30, 0.25 * e)) * 0.9;
    BoardSet set;
    {
        // The body's power response (all four paths), smoothed over only +-1/96 octave (narrower than a body mode, so a
        // fundamental that sits in a notch is seen as such; 1/24 octave smeared those away and left 7 dB holes),
        // relative to its mean over 60 Hz..6 kHz; voicing compensates 90 % of it, at most +-11 dB.
        const int order = 17, N = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> buf ((size_t) N * 2);
        std::array<std::vector<double>, 2> P;
        for (int e = 0; e < 2; ++e)
        {
            P[(size_t) e].assign ((size_t) N / 2, 0.0);
            for (int m = 0; m < 2; ++m)
            {
                std::fill (buf.begin(), buf.end(), 0.0f);
                for (int i = 0; i < len && i < N; ++i) buf[(size_t) i] = (float) acc[(size_t) e][(size_t) m][(size_t) i];
                fft.performFrequencyOnlyForwardTransform (buf.data());
                for (int i = 0; i < N / 2; ++i) P[(size_t) e][(size_t) i] += (double) buf[(size_t) i] * buf[(size_t) i];
            }
        }
        const double bin = sr / N;
        auto bandPower = [&] (int e, double f, double halfOct)
        {
            const int a = std::max (1, (int) (f * std::pow (2.0, -halfOct) / bin)), b = std::min (N / 2 - 1, (int) (f * std::pow (2.0, halfOct) / bin) + 1);
            double s = 0.0; for (int i = a; i <= b; ++i) s += P[(size_t) e][(size_t) i];
            return s / std::max (1, b - a + 1);
        };
        double mean = 0.0; int cnt = 0;
        for (int e = 0; e < 2; ++e)
            for (double f = 60.0; f < 6000.0; f *= std::pow (2.0, 1.0 / 24.0)) { mean += bandPower (e, f, 1.0 / 24.0); ++cnt; }
        mean /= std::max (1, cnt);
        for (int e = 0; e < 2; ++e)
            for (int i = 0; i < BoardSet::kVoicingSteps; ++i)
            {
                const double f = 16.0 * std::pow (2.0, i / 96.0);
                set.relPower[(size_t) e][(size_t) i] = (float) (f < 0.45 * sr ? bandPower (e, f, 1.0 / 96.0) / std::max (1e-30, mean) : 1.0);
            }
    }
    for (int ee = 0; ee < 2; ++ee)
        for (int m = 0; m < 2; ++m)
        {
            auto& o = set.ir[(size_t) ee][(size_t) m];
            o.resize ((size_t) len);
            for (int i = 0; i < len; ++i) o[(size_t) i] = (float) (acc[(size_t) ee][(size_t) m][(size_t) i] * norm);
        }
    return set;
}

/// Zero-latency TRUE-STEREO convolver: 2 inputs x 2 outputs (4 impulse responses).
class TrueStereoConvolver
{
public:
    static constexpr int B = 256;           // head length = partition size
    static constexpr int kFftOrder = 9;     // 2B = 512
    static constexpr int kBins = B + 1;
    using Cpx = std::complex<float>;

    /// Spectra of one set of impulse responses, ready for the audio thread.
    struct IrSet
    {
        int parts = 0;
        std::array<std::array<std::vector<float>, 2>, 2> headRev; // [in][out] head taps, reversed
        std::array<std::array<std::vector<Cpx>, 2>, 2> spec;      // [in][out] parts x kBins
        std::array<std::array<float, BoardSet::kVoicingSteps>, 2> relPower {};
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
        for (auto& a : acc) a.assign ((size_t) kBins, Cpx {});
        std::fill (work.begin(), work.end(), 0.0f);
        work[0] = 1.0f;
        fft->performRealOnlyForwardTransform (work.data());
        fft->performRealOnlyInverseTransform (work.data());
        ifftScale = std::abs (work[0]) > 1e-9f ? 1.0f / work[0] : 1.0f;
        pos = 0; hpos = 0; fdlPos = 0;
    }

    /// Builds the spectra (message thread / prepare: allocates).
    std::unique_ptr<IrSet> build (const BoardSet& set) const
    {
        auto s = std::make_unique<IrSet>();
        s->relPower = set.relPower;
        const int len = (int) set.ir[0][0].size();
        s->parts = std::clamp ((len - B + B - 1) / B, 0, maxP);
        juce::dsp::FFT f (kFftOrder);
        std::vector<float> w ((size_t) (4 * B));
        for (int e = 0; e < 2; ++e)
            for (int c = 0; c < 2; ++c)
            {
                const auto& h = set.ir[(size_t) e][(size_t) c];
                auto& hr = s->headRev[(size_t) e][(size_t) c];
                hr.assign ((size_t) B, 0.0f);
                for (int j = 0; j < B && j < len; ++j) hr[(size_t) (B - 1 - j)] = h[(size_t) j];
                auto& sp = s->spec[(size_t) e][(size_t) c];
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
        const juce::SpinLock::ScopedLockType l (lock);
        old = std::move (pending);
        pending = std::move (s);
        pendingFresh = true;
    }
    void collectGarbage() // message thread
    {
        std::unique_ptr<IrSet> a;
        const juce::SpinLock::ScopedLockType l (lock);
        a = std::move (retired);
    }
    bool isFading() const { return fading; }
    /// The body now in use (audio thread): its power at frequency f relative to its mean (smoothed over a
    /// quarter tone), for a key driving the bridge ends with weights wB / wT. Used for VOICING (see GrandEngine).
    float relPower (double f, float wB, float wT) const
    {
        const IrSet* s = fading && inc != nullptr ? inc.get() : cur.get();
        if (s == nullptr) return 1.0f;
        const double x = BoardSet::voicingIndex (f);
        const int i = (int) x; const float t = (float) (x - i);
        auto at = [&] (int e) { return s->relPower[(size_t) e][(size_t) i] * (1.0f - t) + s->relPower[(size_t) e][(size_t) i + 1] * t; };
        return (wB * wB * at (0) + wT * wT * at (1)) / std::max (1e-9f, wB * wB + wT * wT);
    }
    bool hasPending() const { return pendingFresh; }

    /// in0 = bass end, in1 = treble end; out: L/R (overwritten). n any size.
    void process (const float* in0, const float* in1, float* outL, float* outR, int n)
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
        const float* in[2] = { in0, in1 };
        float* out[2] = { outL, outR };
        for (int i = 0; i < n; ++i)
        {
            const float fadeG = fading ? (float) fadePos / (float) kFade : 0.0f;
            for (int e = 0; e < 2; ++e)
            {
                const float x = in[e][i];
                auto& h = hist[(size_t) e];
                h[(size_t) hpos] = x; h[(size_t) (hpos + B)] = x;
                inBlk[(size_t) e][(size_t) (B + pos)] = x;
            }
            for (int c = 0; c < 2; ++c)
            {
                float y = 0.0f;
                for (int e = 0; e < 2; ++e)
                {
                    const float* win = hist[(size_t) e].data() + hpos + 1;
                    if (cur != nullptr) y += (1.0f - fadeG) * dot (cur->headRev[(size_t) e][(size_t) c].data(), win);
                    if (fading) y += fadeG * dot (inc->headRev[(size_t) e][(size_t) c].data(), win);
                }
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
        for (int e = 0; e < 2; ++e)
        {
            auto& ib = inBlk[(size_t) e];
            std::copy (ib.begin(), ib.end(), work.begin());
            std::fill (work.begin() + 2 * B, work.end(), 0.0f);
            fft->performRealOnlyForwardTransform (work.data());
            auto& f = fdlC[(size_t) e];
            for (int k = 0; k < kBins; ++k) f[(size_t) (fdlPos * kBins + k)] = Cpx (work[(size_t) (2 * k)], work[(size_t) (2 * k + 1)]);
            std::copy (ib.begin() + B, ib.end(), ib.begin());
        }
        for (int c = 0; c < 2; ++c)
        {
            auto& a = acc[(size_t) c];
            std::fill (a.begin(), a.end(), Cpx {});
            auto mac = [&] (const IrSet& s, float g)
            {
                for (int e = 0; e < 2; ++e)
                {
                    const auto& f = fdlC[(size_t) e];
                    for (int p = 0; p < s.parts; ++p)
                    {
                        const int slot = (fdlPos + p) % maxP;
                        const Cpx* xs = f.data() + slot * kBins;
                        const Cpx* hs = s.spec[(size_t) e][(size_t) c].data() + p * kBins;
                        for (int k = 0; k < kBins; ++k) a[(size_t) k] += g * xs[k] * hs[k];
                    }
                }
            };
            if (cur != nullptr) mac (*cur, 1.0f - fadeG);
            if (fading && inc != nullptr) mac (*inc, fadeG);
            for (int k = 0; k < kBins; ++k) { work[(size_t) (2 * k)] = a[(size_t) k].real(); work[(size_t) (2 * k + 1)] = a[(size_t) k].imag(); }
            std::fill (work.begin() + 2 * kBins, work.end(), 0.0f);
            fft->performRealOnlyInverseTransform (work.data());
            // Overlap-save: the last B samples are valid; they belong to the tail (which starts B samples late),
            // so they are played during the NEXT block: no latency.
            auto& to = tailOut[(size_t) c];
            for (int j = 0; j < B; ++j) to[(size_t) j] = work[(size_t) (B + j)] * ifftScale;
        }
    }

    static constexpr int kFade = 3000;
    std::unique_ptr<juce::dsp::FFT> fft;
    int maxP = 1, pos = 0, hpos = 0, fdlPos = 0, fadePos = 0;
    std::array<std::vector<float>, 2> hist, inBlk, tailOut;
    std::array<std::vector<Cpx>, 2> fdlC;
    std::array<std::vector<Cpx>, 2> acc;
    std::vector<float> work;
    float ifftScale = 1.0f;
    std::unique_ptr<IrSet> cur, inc, pending, retired;
    bool fading = false, pendingFresh = false, oldWaiting = false;
    juce::SpinLock lock;
};
} // namespace elegy
