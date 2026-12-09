#pragma once
// Sane's DSP building blocks. Plain C++ (no JUCE), used by the audio engine AND the UI (the UI
// draws the exact same burst / mode positions the engine plays, by calling the same functions).
//
//   Rng            deterministic noise (a seed fully defines a burst, so the UI can redraw it)
//   modes          physical mode tables + the Calc/File/Linked sources + Bessel strike weights
//   BurstGen       the noise exciter (one burst per note)
//   InsertState    per-loop state of one insert slot (filter, fine delay, disperse, ..., v0.3 Dyn EQ)
//   Tone3          v0.3: the exciter's 3-band tone (low shelf / mid bell / high shelf) before the loop
//   envShape       v0.3: the per-hit modulation envelopes (attack, decay, curve)
//
// Background for a future agent: docs/DRUM_RESEARCH.md (why feedback loops, why these tables).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include "dsp/Eq.h"   // shared: the same SVF sections Seed's EQ uses (stable under fast coefficient changes)

namespace sane::dsp
{
inline constexpr double kPi = 3.14159265358979323846;
inline constexpr int kMaxModes = 16;

// ------------------------------------------------------------------------------------------------
// Small helpers
// ------------------------------------------------------------------------------------------------

/// Exact float equality without -Wfloat-equal noise (used for "did this setting change?" caches).
inline bool sameValue (float a, float b) noexcept { return ! (a < b) && ! (b < a); }
inline bool sameValue (double a, double b) noexcept { return ! (a < b) && ! (b < a); }

/// Cheap tanh (Pade), exact enough for saturation; clamps beyond +-3.
inline float fastTanh (float x) noexcept
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

/// sin(2*pi*x) for x in [0, 1): cheap polynomial, plenty for LFOs (error < 0.1 %).
inline float fastSin2Pi (float x) noexcept
{
    x -= std::floor (x);
    const float t = x < 0.5f ? x : x - 0.5f;          // half cycle 0..0.5
    const float y = 16.0f * t * (0.5f - t);             // Bhaskara-like parabola, 0..1
    const float r = y * (0.775f + 0.225f * y);          // refinement
    return x < 0.5f ? r : -r;
}

/// A rotating phasor: e^(i*2*pi*inc*n) without per-sample sin/cos. The rotation is recomputed only when the
/// increment changes (parameter / pitch changes), the magnitude is renormalised every 256 samples.
struct Phasor
{
    float re = 1.0f, im = 0.0f, rr = 1.0f, ri = 0.0f, lastInc = -1e9f;
    int n = 0;
    void step (float inc) noexcept
    {
        if (std::abs (inc - lastInc) > 1e-12f) { lastInc = inc; rr = std::cos (6.2831853f * inc); ri = std::sin (6.2831853f * inc); }
        const float a = re * rr - im * ri, b = re * ri + im * rr;
        re = a; im = b;
        if (++n >= 256) { n = 0; const float m = 1.0f / std::sqrt (re * re + im * im); re *= m; im *= m; }
    }
};

/// The loop guard: transparent below ~1, never above +-kGuard. Every loop passes through it, so even a
/// loop gain > 1 (self-oscillation, resonant filters, folders) can't grow without bound.
inline constexpr float kGuard = 2.5f;
inline float guard (float x) noexcept { return kGuard * fastTanh (x * (1.0f / kGuard)); }

/// xorshift32: fast, deterministic. next() in [-1, 1), uni() in [0, 1).
struct Rng
{
    uint32_t s = 0x9E3779B9u;
    explicit Rng (uint32_t seed = 1) noexcept : s (seed == 0 ? 0x9E3779B9u : seed) {}
    uint32_t bits() noexcept { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() noexcept { return (float) (bits() >> 8) * (1.0f / 16777216.0f); }
    float next() noexcept { return uni() * 2.0f - 1.0f; }
};

/// Bessel function of the first kind J_m(x) by its power series (fine for x < ~15, which is all we use).
inline double besselJ (int m, double x) noexcept
{
    double fk = 1.0, fkm = 1.0, s = 0.0;
    for (int i = 2; i <= m; ++i) fkm *= i;
    for (int k = 0; k < 40; ++k)
    {
        if (k > 0) { fk *= k; fkm *= (k + m); }
        const double term = ((k % 2) != 0 ? -1.0 : 1.0) / (fk * fkm) * std::pow (x / 2.0, 2 * k + m);
        s += term;
        if (std::abs (term) < 1e-12 && k > 4) break;
    }
    return s;
}

// ------------------------------------------------------------------------------------------------
// Modes: where the core's resonances sit (ratios to the played pitch)
// ------------------------------------------------------------------------------------------------
namespace modes
{
    // Ideal circular membrane: zeros j_mn of the Bessel functions, sorted. ratio = j_mn / j_01.
    // (Order m, zero j) — m decides how a strike position excites the mode (see strikeWeight).
    struct MemMode { int m; double j; };
    inline constexpr std::array<MemMode, kMaxModes> kMembrane { {
        { 0, 2.4048 }, { 1, 3.8317 }, { 2, 5.1356 }, { 0, 5.5201 }, { 3, 6.3802 }, { 1, 7.0156 }, { 4, 7.5883 }, { 2, 8.4172 },
        { 0, 8.6537 }, { 5, 8.7715 }, { 3, 9.7610 }, { 6, 9.9361 }, { 1, 10.1735 }, { 4, 11.0647 }, { 7, 11.0864 }, { 2, 11.6198 } } };
    // Timpani: kettle + air pull the "rocking" modes (11, 21, 31...) near 1 : 1.5 : 2 : 2.5 (Rossing / Munroe).
    inline constexpr std::array<double, kMaxModes> kTimpani { 1, 1.5, 1.98, 2.44, 2.9, 3.36, 3.8, 4.24, 4.68, 5.1, 5.55, 6.0, 6.42, 6.85, 7.3, 7.75 };
    // Tabla / mridangam: the loaded head makes the first modes harmonic (Raman 1920); higher ones drift.
    inline constexpr std::array<double, kMaxModes> kTabla { 1, 2, 3, 4, 5, 5.86, 6.62, 7.4, 8.1, 8.85, 9.6, 10.4, 11.1, 11.9, 12.6, 13.4 };
    // Circular plate (free edge, approximate): dense, cymbal/gong-like.
    inline constexpr std::array<double, kMaxModes> kPlate { 1, 1.73, 2.33, 3.0, 3.91, 4.4, 5.2, 5.9, 6.6, 7.6, 8.4, 9.3, 10.1, 11.0, 12.2, 13.3 };
    // Partial list used by the File source until .scl/partial-list import exists (a gamelan-ish set).
    inline constexpr std::array<double, kMaxModes> kFileDemo { 1, 2.32, 2.76, 3.91, 4.62, 5.43, 6.1, 6.95, 7.6, 8.4, 9.2, 10.1, 11.3, 12.0, 13.1, 14.2 };

    /// Free-free bar (slit drum, marimba, woodblock): 1 : 2.756 : 5.404 : 8.933 ...
    /// beta_n L = 4.7300, 7.8532, 10.9956, then (2n+1) pi / 2; frequency ~ beta^2.
    inline double barRatio (int i) noexcept
    {
        const double beta = i == 0 ? 4.7300 : (i == 1 ? 7.8532 : (2.0 * i + 3.0) * kPi * 0.5);
        return (beta / 4.7300) * (beta / 4.7300);
    }

    /// Mode i of a physical table (0-based).
    inline double physical (int table, int i) noexcept
    {
        i = std::clamp (i, 0, kMaxModes - 1);
        switch (table)
        {
            case 1: return kTimpani[(size_t) i];
            case 2: return kTabla[(size_t) i];
            case 3: return barRatio (i);
            case 4: return kPlate[(size_t) i];
            default: return kMembrane[(size_t) i].j / kMembrane[0].j;
        }
    }

    /// Mode i from a source (Physical / Calc / File / Linked). Linked falls back to Calc until link groups exist.
    inline double fromSource (int source, int table, double calcSeed, int i) noexcept
    {
        switch (source)
        {
            case 0: return physical (table, i);
            case 2: return kFileDemo[(size_t) std::clamp (i, 0, kMaxModes - 1)];
            default: return std::pow ((double) (i + 1), std::log2 (std::max (0.01, calcSeed))); // Calc = Seed's n^log2(seed)
        }
    }

    /// The morph: geometric interpolation (in cents) between endpoint A and B.
    inline double morphed (double a, double b, double t) noexcept
    {
        return std::exp ((1.0 - t) * std::log (std::max (1e-6, a)) + t * std::log (std::max (1e-6, b)));
    }

    /// How strongly a strike at radius r (0 centre .. 1 rim) excites mode i of a table.
    /// Membrane-like tables use the real mode shapes |J_m(j_mn * r)|; a bar uses a cosine shape along its length.
    inline double strikeWeight (int table, int i, double r) noexcept
    {
        i = std::clamp (i, 0, kMaxModes - 1);
        r = std::clamp (r, 0.0, 0.99);
        double w;
        if (table == 3) // bar: centre = middle of the bar, rim = its end
            w = std::abs (std::cos ((i + 1) * kPi * 0.5 * (1.0 - r) + (i % 2) * kPi * 0.5));
        else if (table == 1) // timpani: rocking modes m = i + 1 (first zero of J_m)
        {
            static constexpr double j1[kMaxModes] = { 3.8317, 5.1356, 6.3802, 7.5883, 8.7715, 9.9361, 11.0864, 12.2251, 13.3543, 14.4755, 15.5898, 16.6983, 17.8014, 18.9000, 19.9944, 21.0851 };
            w = std::abs (besselJ (i + 1, j1[i] * r)) / 0.58;
        }
        else
        {
            const auto& md = kMembrane[(size_t) i];
            w = std::abs (besselJ (md.m, md.j * r)) / (md.m == 0 ? 1.0 : 0.58);
        }
        return std::max (0.03, std::min (1.0, w));
    }
} // namespace modes

// ------------------------------------------------------------------------------------------------
// The noise exciter
// ------------------------------------------------------------------------------------------------

/// Settings of ONE burst (after the per-note randomisation has been applied).
struct BurstSettings
{
    uint32_t seed = 1;
    float lengthMs = 5.0f;  // decay time constant-ish
    float color = 0.45f;    // 0 dark .. 1 white
    float grain = 0.15f;    // crackle density
    float level = 1.0f;     // linear
    float spread = 0.5f;    // 0 = same noise both sides, 1 = independent
    float attackMs = 0.3f;  // v0.3: linear fade-in
    float holdMs = 0.0f;    // v0.3: full level before the decay starts
};

/// Energy of a burst relative to the v0.2 default shape (0.3 ms attack, no hold, 5 ms decay): the engine divides the
/// level by sqrt of this, so the envelope changes the CHARACTER of the hit (stick .. brush .. push), not its loudness.
inline float burstEnergy (float attackMs, float holdMs, float decayMs) noexcept
{
    // integral of env^2: attack ramp a/3, hold h, exponential tail with time constant 0.45 d -> 0.45 d / 2
    const float e = attackMs / 3.0f + holdMs + 0.225f * std::max (0.3f, decayMs);
    return e / (0.1f + 0.225f * 5.0f);
}

/// Generates a burst sample by sample: fast attack (0.3 ms), exponential decay. Stereo (two related noises).
class BurstGen
{
public:
    void start (const BurstSettings& s, double sampleRate) noexcept
    {
        set = s;
        rng = Rng (s.seed);
        rng2 = Rng (s.seed * 2654435761u + 7u);
        sr = sampleRate;
        n = 0;
        attackN = std::max (1, (int) (0.001 * std::max (0.02f, s.attackMs) * sr));
        holdN = std::max (0, (int) (0.001 * std::max (0.0f, s.holdMs) * sr));
        decay = (float) std::exp (-1.0 / std::max (1.0, 0.001 * s.lengthMs * sr * 0.45));
        env = 0.0f;
        lp1 = lp2 = 0.0f;
        // colour -> one-pole low-pass coefficient: 0 = very dark (~150 Hz), 1 = white
        coef = (float) (0.02 * std::pow (50.0, std::clamp ((double) s.color, 0.0, 1.0)));
        coef = std::min (1.0f, coef * (float) (48000.0 / sr));
        active = true;
    }

    bool isActive() const noexcept { return active; }

    /// Next stereo sample pair.
    void next (float& l, float& r) noexcept
    {
        if (! active) { l = r = 0.0f; return; }
        if (n < attackN) env = (float) (n + 1) / (float) attackN;
        else if (n >= attackN + holdN) env *= decay;
        ++n;
        float a = rng.next(), b = rng2.next();
        if (set.grain > 0.0f && rng.uni() < set.grain * 0.03f) a += (rng.next() > 0.0f ? 1.6f : -1.6f);
        lp1 += coef * (a - lp1);
        lp2 += coef * (b - lp2);
        // darker noise is quieter after the low-pass: make up roughly so colour doesn't change loudness much
        const float makeup = 1.0f / std::sqrt (std::max (0.02f, coef));
        const float m = lp1 * makeup, o = lp2 * makeup;
        const float k = env * set.level * 0.7f;
        l = k * m;
        r = k * (m * (1.0f - set.spread) + o * set.spread);
        if (n > attackN + holdN && env < 1e-4f) active = false;
    }

    /// For the UI: the envelope value n samples after the start (same maths as next()).
    static float envelopeAt (const BurstSettings& s, double sampleRate, int n) noexcept
    {
        const int a = std::max (1, (int) (0.001 * std::max (0.02f, s.attackMs) * sampleRate));
        const int h = std::max (0, (int) (0.001 * std::max (0.0f, s.holdMs) * sampleRate));
        if (n < a) return (float) (n + 1) / (float) a;
        if (n < a + h) return 1.0f;
        return (float) std::exp (-(double) (n - a - h + 1) / std::max (1.0, 0.001 * s.lengthMs * sampleRate * 0.45));
    }

private:
    BurstSettings set;
    Rng rng, rng2;
    double sr = 48000.0;
    int n = 0, attackN = 14, holdN = 0;
    float env = 0.0f, decay = 0.99f, coef = 0.5f, lp1 = 0.0f, lp2 = 0.0f;
    bool active = false;
};

// ------------------------------------------------------------------------------------------------
// v0.3: exciter tone (3 bands on the noise, before the loop)
// ------------------------------------------------------------------------------------------------
struct Tone3
{
    std::array<pvst::eq::Section, 3> sec {};
    std::array<std::array<pvst::eq::State, 3>, 2> st {};
    bool on = false;
    float lastLow = 1e9f, lastMid = 1e9f, lastFreq = 1e9f, lastHigh = 1e9f;

    void reset() noexcept { for (auto& ch : st) for (auto& x : ch) x = {}; }
    /// Recomputes the three sections only when a setting changed (called at control rate).
    void set (float lowDb, float midDb, float midHz, float highDb, double sr) noexcept
    {
        if (sameValue (lowDb, lastLow) && sameValue (midDb, lastMid) && sameValue (midHz, lastFreq) && sameValue (highDb, lastHigh)) return;
        lastLow = lowDb; lastMid = midDb; lastFreq = midHz; lastHigh = highDb;
        on = std::abs (lowDb) > 0.01f || std::abs (midDb) > 0.01f || std::abs (highDb) > 0.01f;
        sec[0] = pvst::eq::makeSection (pvst::eq::LowShelf, 250.0, 0.7071, lowDb, sr);
        sec[1] = pvst::eq::makeSection (pvst::eq::Bell, midHz, 0.8, midDb, sr);
        sec[2] = pvst::eq::makeSection (pvst::eq::HighShelf, 4000.0, 0.7071, highDb, sr);
    }
    void process (float& l, float& r) noexcept
    {
        if (! on) return;
        for (int i = 0; i < 3; ++i)
        {
            l = pvst::eq::tick (sec[(size_t) i], st[0][(size_t) i], l);
            r = pvst::eq::tick (sec[(size_t) i], st[1][(size_t) i], r);
        }
    }
    /// Gain (dB) of the tone at f, for the UI curve.
    double magnitudeDb (double f, double sr) const
    {
        double m = 1.0;
        for (auto& s : sec) { pvst::eq::Coefs c; c.n = 1; c.s[0] = s; m *= pvst::eq::magnitude (c, f, sr); }
        return 20.0 * std::log10 (std::max (1e-9, m));
    }
};

/// v0.3 per-hit modulation envelope: rises linearly over `att`, falls to 0 over `dec`.
/// curve +1 = fast drop then a long tail ((1-u)^4), -1 = stays up then falls late ((1-u)^0.25), 0 = straight line.
inline float envShape (double t, double attMs, double decMs, double curve) noexcept
{
    const double a = std::max (0.0001, attMs * 0.001), d = std::max (0.001, decMs * 0.001);
    if (t < a) return (float) (t / a);
    const double u = (t - a) / d;
    if (u >= 1.0) return 0.0f;
    return (float) std::pow (1.0 - u, std::pow (4.0, std::clamp (curve, -1.0, 1.0)));
}

/// One EQ band as set by the user (Dyn EQ slot and output EQ). Band index decides the type (see eqBandType).
struct EqBandP { float freq = 1000.0f, gain = 0.0f, q = 0.8f, dyn = 0.0f; };
inline int eqBandType (int band, int numBands) noexcept
{
    return band == 0 ? pvst::eq::LowShelf : (band == numBands - 1 ? pvst::eq::HighShelf : pvst::eq::Bell);
}

// ------------------------------------------------------------------------------------------------
// Insert slots (run INSIDE each loop, once per loop line)
// ------------------------------------------------------------------------------------------------

/// Per-block coefficients of one slot, shared by all lines of all voices (line-dependent parts are
/// computed by the engine per line, see InsertState::process arguments).
struct SlotCoeffs
{
    int type = 0;
    float a = 0.5f, b = 0.5f, c = 1.0f;     // raw knobs 0..1
    // filter (TPT state-variable)
    float g = 0.1f, k = 1.4f, h = 0.5f, wLp = 1.0f, wBp = 0.0f, wHp = 0.0f;
    // fine delay / chorus
    float delaySamples = 0.0f, followPeriods = 0.0f, wobbleSamples = 0.0f, lfoInc = 0.0f;
    // disperse
    float apCoef = 0.0f; int apStages = 1;
    // saturate / fold
    float drive = 1.0f, bias = 0.0f, biasOut = 0.0f, invDrive = 1.0f, invDriveAfter = 1.0f;
    // freq shift
    float shiftInc = 0.0f;
    // ring mod
    float ringRatio = 1.0f; bool ringFollow = true; float ringFixedInc = 0.0f;
    // flip
    float flipChance = 0.0f;
    float mix = 1.0f;
    float spreadAmt = 0.0f;   // in-loop freq shift / chorus / ring mod: how differently each line is detuned
    bool inLoop = true;
    // v0.3 Dyn EQ: up to 5 sections (one per band that does something); recomputed per voice at control rate
    std::array<pvst::eq::Section, 5> eq {};
    std::array<int, 5> eqBand {};      // which band each section belongs to (its state slot)
    int eqN = 0;
};

/// Per-line state of one slot. Buffer memory comes from the engine's pool (no allocation on the audio thread).
struct InsertState
{
    // filter
    float s1 = 0.0f, s2 = 0.0f;
    // disperse: up to 12 first-order all-passes
    std::array<float, 12> ap {};
    // hilbert (freq shift): 2 x 4 second-order sections in z^-2 form + one-sample delay on path 1
    std::array<float, 8> hx1 {}, hx2 {}, hy1 {}, hy2 {};
    std::array<float, 8> hz1 {}, hz2 {}, hw1 {}, hw2 {};
    float hDelay = 0.0f, phase = 0.0f, lfo = 0.0f;
    Phasor rot;   // freq shift / ring mod carrier
    std::array<pvst::eq::State, 5> eqs {};   // v0.3 Dyn EQ band states
    // delay buffer (fine delay / chorus)
    float* buf = nullptr;
    int mask = 0, w = 0;
    bool used = false;   // v0.3 (CPU): the delay buffer was written since the last clear (only then clear() wipes it)
    Rng rng { 12345 };

    void clear() noexcept
    {
        s1 = s2 = 0.0f;
        ap.fill (0.0f);
        hx1.fill (0.0f); hx2.fill (0.0f); hy1.fill (0.0f); hy2.fill (0.0f);
        hz1.fill (0.0f); hz2.fill (0.0f); hw1.fill (0.0f); hw2.fill (0.0f);
        hDelay = 0.0f;
        rot = Phasor();
        for (auto& e : eqs) e = {};
        if (buf != nullptr && used) std::fill (buf, buf + mask + 1, 0.0f);
        used = false;
        w = 0;
    }

    float readLinear (float d) const noexcept
    {
        d = std::clamp (d, 1.0f, (float) (mask - 2));
        const int i = (int) d;
        const float f = d - (float) i;
        const float x0 = buf[(w - i) & mask], x1 = buf[(w - i - 1) & mask];
        return x0 + f * (x1 - x0);
    }

    /// One sample through the slot. `period` = this line's period in samples (for "follow pitch"),
    /// `lineInc` = this line's frequency as phase increment (cycles/sample), `spread` (-1..1) decorrelates lines.
    /// v0.3 (CPU): templated on the slot type, so the engine can run one slot over ALL lines with the type decided once
    /// (instead of a switch per line per sample); `process` below is the plain dispatcher for single calls.
    template <int T>
    float proc (float x, const SlotCoeffs& c, float period, float lineInc, float spread) noexcept
    {
        float y = x;
        switch (T)
        {
            case 1: // filter: TPT SVF, blend LP / BP(normalised) / HP
            {
                const float hp = (x - (c.k + c.g) * s1 - s2) * c.h;
                const float v1 = c.g * hp;
                const float bp = v1 + s1;
                s1 = bp + v1;
                const float v2 = c.g * bp;
                const float lp = v2 + s2;
                s2 = lp + v2;
                y = c.wLp * lp + c.wBp * (c.k * bp) + c.wHp * hp;
                break;
            }
            case 2: // fine delay
            {
                if (buf == nullptr) break;
                used = true;
                buf[w] = x;
                float d = c.followPeriods > 0.0f ? c.followPeriods * period : c.delaySamples;
                lfo += c.lfoInc; if (lfo >= 1.0f) lfo -= 1.0f;
                d += c.wobbleSamples * (0.5f + 0.5f * fastSin2Pi (lfo));
                y = d < 1.0f ? x : readLinear (d);
                w = (w + 1) & mask;
                break;
            }
            case 3: // disperse: chain of first-order all-passes y = a*x + s; s = x - a*y
            {
                const float a = c.apCoef;
                float v = x;
                for (int i = 0; i < c.apStages; ++i)
                {
                    const float o = a * v + ap[(size_t) i];
                    ap[(size_t) i] = v - a * o;
                    v = o;
                }
                y = v;
                break;
            }
            case 4: // saturate. In the loop: small-signal gain 1 (else the loop explodes), loud parts squashed — the loop
                    // level is calibrated to ~1.0, so DRIVE really bites. After the loop: drive pushes the (quieter) output.
                if (c.inLoop) y = (fastTanh (c.drive * x + c.bias) - c.biasOut) * c.invDrive;
                else y = (fastTanh (c.drive * x * 3.0f + c.bias) - c.biasOut) * c.invDriveAfter;
                y = x + c.mix * (y - x);
                break;
            case 5: // freq shift: Hilbert pair (Niemitalo coefficients) + complex rotation
            {
                static constexpr float A1[4] = { 0.4794074f, 0.8762103f, 0.9765983f, 0.9974992f };   // squared coefficients, path 1
                static constexpr float A2[4] = { 0.1617585f, 0.7330289f, 0.9453497f, 0.9905991f };   // path 2
                float p = x, q = x;
                for (int i = 0; i < 4; ++i)
                {
                    const float o = A1[i] * (p + hy2[(size_t) i]) - hx2[(size_t) i];
                    hx2[(size_t) i] = hx1[(size_t) i]; hx1[(size_t) i] = p;
                    hy2[(size_t) i] = hy1[(size_t) i]; hy1[(size_t) i] = o;
                    p = o;
                    const float o2 = A2[i] * (q + hw2[(size_t) i]) - hz2[(size_t) i];
                    hz2[(size_t) i] = hz1[(size_t) i]; hz1[(size_t) i] = q;
                    hw2[(size_t) i] = hw1[(size_t) i]; hw1[(size_t) i] = o2;
                    q = o2;
                }
                const float re = hDelay; hDelay = p;
                rot.step (c.shiftInc * (1.0f + c.spreadAmt * spread));
                const float sh = re * rot.re - q * rot.im;
                y = x + c.mix * (sh - x);
                break;
            }
            case 6: // chorus: moving delay around `depth`
            {
                if (buf == nullptr) break;
                used = true;
                buf[w] = x;
                lfo += c.lfoInc * (1.0f + 0.6f * c.spreadAmt * spread); if (lfo >= 1.0f) lfo -= 1.0f;
                const float d = 1.0f + c.wobbleSamples * (1.0f + fastSin2Pi (lfo));
                const float wet = readLinear (d);
                w = (w + 1) & mask;
                y = x + c.mix * (wet - x);
                break;
            }
            case 7: // fold: triangle folder, scaled back so small signals pass at gain ~1
            {
                const float v = c.drive * x + c.bias;
                const float t = v * 0.25f + 0.25f;
                const float fl = 4.0f * std::abs (t - std::floor (t + 0.5f)) - 1.0f; // triangle in [-1, 1], = v near 0
                const float folded = (-fl - c.biasOut) * c.invDrive;
                y = x + c.mix * (folded - x);
                break;
            }
            case 8: // ring mod
            {
                rot.step ((c.ringFollow ? lineInc * c.ringRatio : c.ringFixedInc) * (1.0f + 0.1f * c.spreadAmt * spread));
                const float rm = x * rot.re;
                y = x + c.mix * (rm - x);
                break;
            }
            case 9: // flip: random sign (Karplus-Strong drum)
            {
                const float f = rng.uni() < c.flipChance ? -x : x;
                y = x + c.mix * (f - x);
                break;
            }
            case 10: // Dyn EQ: the voice computed the band gains (static + dynamic, depth, in-loop rate) into sections
                for (int i = 0; i < c.eqN; ++i) y = pvst::eq::tick (c.eq[(size_t) i], eqs[(size_t) c.eqBand[(size_t) i]], y);
                break;
            default: break;
        }
        return y;
    }

    float process (float x, const SlotCoeffs& c, float period, float lineInc, float spread) noexcept
    {
        switch (c.type)
        {
            case 1: return proc<1> (x, c, period, lineInc, spread);
            case 2: return proc<2> (x, c, period, lineInc, spread);
            case 3: return proc<3> (x, c, period, lineInc, spread);
            case 4: return proc<4> (x, c, period, lineInc, spread);
            case 5: return proc<5> (x, c, period, lineInc, spread);
            case 6: return proc<6> (x, c, period, lineInc, spread);
            case 7: return proc<7> (x, c, period, lineInc, spread);
            case 8: return proc<8> (x, c, period, lineInc, spread);
            case 9: return proc<9> (x, c, period, lineInc, spread);
            case 10: return proc<10> (x, c, period, lineInc, spread);
            default: return x;
        }
    }
};

/// Fill the per-block coefficients of a slot from its knobs.
inline SlotCoeffs makeSlotCoeffs (int type, float a, float b, float c, double sr, bool inLoop = true) noexcept
{
    SlotCoeffs k;
    k.type = type; k.a = a; k.b = b; k.c = c;
    k.inLoop = inLoop;
    const double nyq = 0.5 * sr;
    switch (type)
    {
        case 1:
        {
            const double fc = std::min (0.45 * sr, 20.0 * std::pow (1000.0, (double) a));
            k.g = (float) std::tan (kPi * fc / sr);
            k.k = 2.0f - 1.9f * b;                // resonance: k 2 (none) .. 0.1 (sharp peak)
            k.h = 1.0f / (1.0f + k.k * k.g + k.g * k.g);
            const float m = std::clamp (c, 0.0f, 1.0f) * 2.0f; // 0 LP .. 1 BP .. 2 HP
            k.wLp = std::max (0.0f, 1.0f - m);
            k.wBp = 1.0f - std::abs (m - 1.0f);
            k.wHp = std::max (0.0f, m - 1.0f);
            break;
        }
        case 2:
            k.delaySamples = (float) (0.005 * a * a * sr);
            k.followPeriods = b < 0.02f ? 0.0f : b * 2.0f;
            k.wobbleSamples = (float) (0.0002 * c * sr);
            k.lfoInc = (float) (0.7 / sr);
            break;
        case 3:
            k.apCoef = (c < 0.5f ? 1.0f : -1.0f) * a * 0.9f * (std::abs (c - 0.5f) * 2.0f * 0.7f + 0.3f);
            k.apStages = 1 + (int) std::lround (b * 11.0f);
            break;
        case 4:
            k.drive = 1.0f + 39.0f * a * a;
            k.invDrive = 1.0f / k.drive;
            k.invDriveAfter = 1.0f / (3.0f * std::sqrt (k.drive));
            k.bias = (b - 0.5f) * 1.2f;
            k.biasOut = fastTanh (k.bias);
            k.mix = c;
            break;
        case 5:
        {
            const double range = 1.0 + 199.0 * b * b;
            k.shiftInc = (float) (((a - 0.5) * 2.0) * range / sr);
            k.mix = inLoop ? 1.0f : c;        // in the loop: always fully wet, C = spread (see slotCIsSpread)
            k.spreadAmt = inLoop ? c : 0.0f;
            break;
        }
        case 6:
            k.wobbleSamples = (float) (0.001 * a * a * sr);
            k.lfoInc = (float) (0.05 * std::pow (200.0, (double) b) / sr);
            k.mix = inLoop ? 1.0f : c;
            k.spreadAmt = inLoop ? c : 0.0f;
            break;
        case 7:
        {
            k.drive = 1.0f + 19.0f * a;
            k.invDrive = 1.0f / k.drive;
            k.bias = (b - 0.5f) * 1.6f;
            const float t = k.bias * 0.25f + 0.25f;
            k.biasOut = -(4.0f * std::abs (t - std::floor (t + 0.5f)) - 1.0f);
            k.mix = c;
            break;
        }
        case 8:
            k.ringRatio = 0.25f + 7.75f * a * a;
            k.ringFollow = b >= 0.5f;
            k.ringFixedInc = (float) (110.0 * k.ringRatio / sr);
            k.mix = inLoop ? 1.0f : c;
            k.spreadAmt = inLoop ? c : 0.0f;
            break;
        case 9:
            k.flipChance = a * 0.5f;
            k.mix = c;
            break;
        default: break;   // Dyn EQ (10): see setDynEq
    }
    (void) nyq;
    return k;
}

/// v0.3 Dyn EQ coefficients for one voice: gain of band i = depth * (gain + dyn * dynX), dynX = 0..1 from the voice's level.
/// IN LOOP the EQ runs on every pass, so the gain is a RATE: `loopScale` = loop length / 50 ms (max 1), i.e. the knob means
/// "dB per 50 ms" — +6 dB = this band grows 6 dB every 50 ms (rings on / howls, held by the guard), -6 = it dies fast.
inline void setDynEq (SlotCoeffs& k, const EqBandP* bands, int numBands, float dynX, float loopScale, float depth, double sr) noexcept
{
    k.eqN = 0;
    for (int i = 0; i < numBands && i < 5; ++i)
    {
        const auto& b = bands[i];
        const double g = (double) depth * ((double) b.gain + (double) b.dyn * dynX) * loopScale;
        // a band that is flat by its SETTINGS costs nothing (decided on the settings, not on the momentary gain, so a dynamic
        // band that passes through 0 dB keeps running and its filter state stays continuous = no clicks)
        if ((std::abs (b.gain) < 0.01f && std::abs (b.dyn) < 0.01f) || depth < 0.001f) continue;
        k.eq[(size_t) k.eqN] = pvst::eq::makeSection (eqBandType (i, numBands), b.freq, b.q, g, sr);
        k.eqBand[(size_t) k.eqN] = i;
        ++k.eqN;
    }
}
} // namespace sane::dsp
