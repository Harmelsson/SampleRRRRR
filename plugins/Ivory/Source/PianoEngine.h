#pragma once
// Ivory — the piano. A MODAL string model: every key is a set of decaying sine "modes" (the string's partials),
// computed with complex rotators (one multiply per mode and sample), excited by a model of the felt hammer.
//
// What makes it sound like a piano (research notes in plugins/Ivory/README.md):
//  * INHARMONIC partials: a stiff string's partial n sits at n*f1*sqrt(1+B n^2)/sqrt(1+B). B grows ~100x from
//    the tenor to the top treble (Fletcher; Rigaud et al.). STIFFNESS scales B (0 = harmonic, 10x = bell).
//  * TWO-STAGE DECAY + BEATING: a key has 1-3 strings, tuned a cent or so apart (Weinreich 1977). The struck
//    strings first move together and pour energy into the bridge fast ("prompt sound"), then drift out of phase
//    and ring on slowly ("aftersound"). Modelled per partial: a fast-decaying mode + 1-2 slow, slightly detuned
//    modes. UNISON sets the detune.
//  * FREQUENCY-DEPENDENT LOSS: high partials die first (1/T60 = 1/T60(f1) + b3 f^2, Bank et al.).
//  * NONLINEAR FELT HAMMER: louder = shorter contact = more high partials (contact ~4 ms soft .. <1 ms loud,
//    Askenfelt & Jansson), with a shallower slope at high velocity. HARDNESS shifts the contact time.
//  * STRIKE POINT at ~1/8 of the string: partials near multiples of 8 are weak (comb). STRIKE moves it.
//  * PHANTOM PARTIALS (bass, loud): sums of partial frequencies from the string's tension modulation.
//  * PITCH GLIDE ON LOUD HITS: tension modulation makes ff notes start a few cents sharp.
//  * SOUNDBOARD: weak radiation of bass fundamentals (A0's fundamental is ~20 dB down), an uneven frequency
//    response unique to each instrument, a wooden diffusion, and the knock of the key/hammer through the body.
//  * DAMPERS: released keys are damped (slower in the bass), except the top ~1.5 octaves, which have none.
//    The sustain pedal lifts them (half-pedal works: CC64 is continuous), sostenuto keeps the held ones up.
//  * SYMPATHETIC RESONANCE: undamped strings of other keys ring along — tuned to the CURRENT tuning, so it
//    resonates microtonally too.
//  * LIFE: no two strikes are identical: velocity, contact time, strike point, partial levels, string coupling
//    and timing vary a little each time. AGE: fixed per-key unevenness (detune, voicing, level) of one
//    particular instrument, chosen by SEED.
// Everything is live: every parameter reaches held / ringing notes within a few milliseconds.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include "Fx.h"

namespace ivory
{
/// All knob values, 0..1 unless noted (the processor converts from the parameters).
struct EngineParams
{
    float hardness = 0.5f, dynamics = 0.6f, strike = 0.5f, life = 0.35f, age = 0.1f;
    int seed = 1;
    float sustain = 0.5f, damper = 0.5f, unison = 0.35f, stiffness = 1.0f /* x real */, stretch = 0.6f, resonance = 0.4f;
    float body = 0.5f, knock = 0.4f, mechanics = 0.3f;
    float tone = 0.0f /* -1..1 */, width = 0.6f /* -1..1 */, comp = 0.2f, reverb = 0.25f, room = 0.45f;
    float volumeDb = 0.0f;
};

// ---- small helpers ---------------------------------------------------------------------------------
struct Rng
{
    uint64_t s = 0x9E3779B97F4A7C15ull;
    explicit Rng (uint64_t seed = 1) { seedWith (seed); }
    void seedWith (uint64_t seed) { s = seed * 0x9E3779B97F4A7C15ull + 0x632BE59BD9B4E019ull; if (s == 0) s = 1; next(); }
    uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
    float uni() { return (float) ((next() >> 40) * (1.0 / 16777216.0)) * 2.0f - 1.0f; } // [-1, 1)
    float gauss() { return (uni() + uni() + uni()) * 0.577f; } // ~N(0, 1), bounded at +-1.7
};

/// Deterministic per-key random in [-1, 1] (the instrument's fixed unevenness).
inline float keyRand (int seed, int key, int salt)
{
    uint64_t h = (uint64_t) (uint32_t) seed * (uint64_t) 0x9E3779B97F4A7C15ull ^ (uint64_t) (uint32_t) (key + 1) * (uint64_t) 0xC2B2AE3D27D4EB4Full
               ^ (uint64_t) (uint32_t) (salt + 7) * (uint64_t) 0x165667B19E3779F9ull;
    h ^= h >> 33; h *= 0xff51afd7ed558ccdull; h ^= h >> 33; h *= 0xc4ceb9fe1a85ec53ull; h ^= h >> 33;
    return (float) ((h >> 40) * (1.0 / 16777216.0)) * 2.0f - 1.0f;
}

/// Inharmonicity coefficient B of a real grand's string with fundamental f1 (piecewise fit in log B over
/// octaves above A0; ~2.8e-4 at A0, minimum ~1.2e-4 in the low tenor, 3.5e-4 at C4, 1e-2 at C7).
inline double realB (double f1)
{
    static constexpr double xs[] = { 0.0, 1.25, 2.25, 3.25, 4.25, 5.25, 6.25, 7.25 };
    static constexpr double ys[] = { -3.55, -3.90, -3.85, -3.45, -2.95, -2.45, -2.00, -1.60 };
    const double x = std::log2 (std::max (1.0, f1) / 27.5);
    double y;
    if (x <= xs[0]) y = ys[0] + (x - xs[0]) * (ys[1] - ys[0]) / (xs[1] - xs[0]);
    else if (x >= xs[7]) y = ys[7] + (x - xs[7]) * (ys[7] - ys[6]) / (xs[7] - xs[6]);
    else
    {
        int i = 0;
        while (x > xs[i + 1]) ++i;
        y = ys[i] + (x - xs[i]) * (ys[i + 1] - ys[i]) / (xs[i + 1] - xs[i]);
    }
    return std::pow (10.0, std::clamp (y, -5.0, -1.0));
}

/// Ratio of partial n to the fundamental for a string with inharmonicity B (partial 1 = 1 exactly).
inline double partialRatio (int n, double B) { return n * std::sqrt ((1.0 + B * n * n) / (1.0 + B)); }

/// Octave stretch of a tuned piano (Railsback curve), in cents, at frequency f, for amount 0..1.
inline double stretchCents (double f, double amount)
{
    const double x = std::log2 (std::max (1.0, f) / 440.0);
    return amount * (x > 0.0 ? 3.0 * x * x : -2.2 * x * x);
}

class PianoEngine
{
public:
    static constexpr int kMaxVoices = 64, kSoftVoiceLimit = 52;
    static constexpr int kMaxPartials = 64, kMaxOsc = 160, kLanes = 8, kGroups = kMaxOsc / kLanes;
    static constexpr int kBlock = 32; // control-rate step (coefficients, smoothing) in samples
    static constexpr int kRes = 128;  // sympathetic resonators, one per MIDI key

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        voices.assign (kMaxVoices, Voice {});
        keyVoice.fill (-1);
        // Sympathetic strings: delay lines long enough for 20 Hz.
        resLen = 1;
        while (resLen < (int) (sr / 20.0) + 8) resLen <<= 1;
        resBuf.assign ((size_t) (kRes * resLen), 0.0f);
        for (auto& r : res) r = Resonator {};
        board.prepare (sr, 20.0, 1.0);
        room.prepare (sr, 160.0, 40.0);
        comp.prepare (sr);
        knockF.clear();
        knockF.reserve (32);
        static constexpr double bodyHz[kBody] = { 68, 112, 176, 262, 385, 560, 830, 1240, 1900, 2900 };
        static constexpr double bodyQ[kBody] = { 4, 6, 7, 8, 9, 9, 8, 7, 6, 5 };
        for (int i = 0; i < kBody; ++i)
            for (int c = 0; c < 2; ++c)
                bodyBank[(size_t) c][(size_t) i].bandpass (sr, bodyHz[i] * (c ? 1.03 : 0.97), bodyQ[i]);
        hpRes.highpass (sr, 40.0, 0.7);
        noiseRng.seedWith (12345);
        scratchL.assign (4096, 0.0f); scratchR.assign (4096, 0.0f);
        wetL.assign (4096, 0.0f); wetR.assign (4096, 0.0f);
        applyFxParams (true);
        bendCentsNow = bendCentsTarget;
    }

    void setParams (const EngineParams& np)
    {
        auto ne = [] (float a, float b) { return std::abs (a - b) > 1e-7f; };
        const bool shapeChange = ne (np.hardness, p.hardness) || ne (np.dynamics, p.dynamics) || ne (np.strike, p.strike)
                              || ne (np.body, p.body) || ne (np.stiffness, p.stiffness) || ne (np.age, p.age) || np.seed != p.seed;
        const bool pitchChange = ne (np.stretch, p.stretch) || ne (np.age, p.age) || np.seed != p.seed || ne (np.stiffness, p.stiffness)
                              || ne (np.unison, p.unison);
        const bool decayChange = ne (np.sustain, p.sustain) || ne (np.damper, p.damper) || ne (np.age, p.age) || np.seed != p.seed;
        const bool panChange = ne (np.width, p.width);
        p = np;
        if (shapeChange) shapeDirty = true;
        if (pitchChange || decayChange) coefDirty = true;
        if (panChange) panDirty = true;
    }
    const EngineParams& params() const { return p; }

    /// The tuning table (Hz per key, 0 = unmapped). Read every block: changes glide held notes.
    void setTuning (const std::array<double, 128>& hz, const std::array<bool, 128>& exact)
    {
        tableHz = hz;
        exactKey = exact;
    }

    // ---- MIDI ---------------------------------------------------------------------------------------
    void noteOn (int key, float velocity)
    {
        if (key < 0 || key > 127 || tableHz[(size_t) key] <= 0.0) return;
        int vi = keyVoice[(size_t) key];
        if (vi < 0 || voices[(size_t) vi].dying) vi = allocate (key);
        auto& v = voices[(size_t) vi];
        v.keyHeld = true;
        // The key lifts its damper before the hammer arrives: no damping on the new strike.
        if (v.damp > 0.0f) { v.damp = 0.0f; coefDirtyVoice (v); }
        // Timing life: a strike lands up to ~3 ms late (only when Life is up; Life 0 = sample-exact).
        const int delay = p.life > 0.0f ? (int) (std::abs (rng.uni()) * p.life * 0.003 * sr) : 0;
        v.pendingVel = velocity;
        v.pendingDelay = delay;
        v.pending = true;
    }

    void noteOff (int key)
    {
        if (key < 0 || key > 127) return;
        const int vi = keyVoice[(size_t) key];
        if (vi < 0) return;
        auto& v = voices[(size_t) vi];
        v.keyHeld = false;
        // The damper falls back (unless the pedal holds it): soft felt thud + key return noise.
        if (! v.sostenuto && pedal < 0.5f && v.f0 < kDamperlessHz)
            addBurst (0.18f * p.mechanics * (0.4f + 0.6f * v.vel), 0.012f, 0, 700.0f + (float) v.f0 * 0.5f, v.pan);
    }

    /// Sustain pedal, 0..1 (continuous: half-pedalling works).
    void setPedal (float value)
    {
        value = std::clamp (value, 0.0f, 1.0f);
        const bool wasDown = pedal >= 0.5f, isDown = value >= 0.5f;
        if (isDown && ! wasDown)
        {
            // Dampers lift off every string: a soft rush (all strings brushed) + mechanical thump.
            addBurst (0.10f * p.mechanics, 0.05f, 1, 400.0f, 0.0f);
            resKick = 0.05f * p.mechanics;
        }
        else if (! isDown && wasDown)
            addBurst (0.12f * p.mechanics, 0.02f, 0, 300.0f, 0.0f); // dampers land
        pedal = value;
    }
    void setSostenuto (bool on)
    {
        if (on && ! sostenutoOn)
            for (auto& v : voices) v.sostenuto = v.active && v.keyHeld;
        if (! on)
            for (auto& v : voices) v.sostenuto = false;
        sostenutoOn = on;
    }
    void setSoftPedal (bool on) { softPedal = on; }
    void setBendCents (double c) { bendCentsTarget = c; }
    void allNotesOff()
    {
        for (auto& v : voices) { v.keyHeld = false; v.sostenuto = false; }
        pedal = 0.0f;
    }
    void panic()
    {
        for (auto& v : voices) v = Voice {};
        keyVoice.fill (-1);
        std::fill (resBuf.begin(), resBuf.end(), 0.0f);
        for (auto& r : res) r = Resonator {};
        board.reset(); room.reset();
    }

    // ---- info for the UI / tests --------------------------------------------------------------------
    int activeVoices() const { int n = 0; for (auto& v : voices) n += v.active ? 1 : 0; return n; }
    double voiceF0 (int key) const { const int vi = keyVoice[(size_t) key]; return vi < 0 ? 0.0 : voices[(size_t) vi].f0; }
    float compReductionDb() const { return comp.reductionDb(); }
    static constexpr double kDamperlessHz = 1400.0; // strings above ~F6 have no dampers

    /// Renders n samples (any n), adding nothing: overwrites L / R.
    void render (float* L, float* R, int n)
    {
        if ((int) scratchL.size() < n)
        {
            // Should not happen (the processor splits blocks), but stay safe.
            n = (int) scratchL.size();
        }
        int done = 0;
        while (done < n)
        {
            const int m = std::min (kBlock, n - done);
            renderStep (L + done, R + done, m);
            done += m;
        }
    }

private:
    struct Voice
    {
        bool active = false, dying = false, keyHeld = false, sostenuto = false, pending = false, shapeMoving = false;
        int key = 0, pendingDelay = 0, nPart = 0, nOsc = 0, nStrings = 3;
        float pendingVel = 0.0f, vel = 0.0f;
        double f0 = 0.0, f0Coef = -1.0; // current fundamental (glides), and the f0 used for the coefficients
        double glideCents = 0.0;        // loud-hit tension glide, decays to 0
        float damp = 0.0f;              // 0 = free, 1 = damper down (smoothed)
        float pan = 0.0f;               // -1..1 by register (before width)
        // per strike (life)
        float tcMul = 1.0f, betaMul = 1.0f, alphaMul = 1.0f;
        std::array<float, kMaxPartials> rnd {};
        // oscillators (structure of arrays, aligned for vectorisation)
        alignas (32) std::array<float, kMaxOsc> re {}, im {}, cr {}, ci {}, gL {}, gR {};
        std::array<double, kMaxOsc> sigBase {}, sigDamp {};
        std::array<float, kMaxOsc> applied {}, target {}, panOff {};
        std::array<int16_t, kMaxOsc> partN {}, partM {};
        std::array<uint8_t, kMaxOsc> kind {}; // 0 prompt, 1 after (+detune), 2 after2 (-detune), 3 phantom
        std::array<bool, kGroups> alive {};
    };

    struct Resonator
    {
        int w = 0;
        float lp = 0.0f, g = 0.0f, len = 0.0f, energy = 0.0f, panL = 0.7f, panR = 0.7f;
        bool on = false;
    };

    struct Burst // a short noise burst into the body (knock, damper, pedal noises)
    {
        float amp = 0, decay = 0, lp = 0, lpA = 0, pan = 0;
        int toRes = 0;
        uint64_t seed = 1;
        float hpPrev = 0;
        bool highPass = false;
    };

    // ---- allocation ---------------------------------------------------------------------------------
    int allocate (int key)
    {
        int count = 0, freeIdx = -1;
        for (int i = 0; i < kMaxVoices; ++i)
        {
            const auto& vv = voices[(size_t) i];
            if ((vv.active || vv.pending) && ! vv.dying) ++count;
            if (! vv.active && ! vv.pending && freeIdx < 0) freeIdx = i;
        }
        if (count >= kSoftVoiceLimit || freeIdx < 0)
        {
            // Steal: fade out the quietest released voice (or quietest overall).
            int best = -1; double bestE = 1e30;
            for (int i = 0; i < kMaxVoices; ++i)
            {
                auto& v = voices[(size_t) i];
                if (! v.active || v.dying || v.pending) continue;
                const double e = voiceEnergy (v) * (v.keyHeld ? 100.0 : 1.0);
                if (e < bestE) { bestE = e; best = i; }
            }
            if (best >= 0)
            {
                auto& v = voices[(size_t) best];
                v.dying = true;
                coefDirty = true;
                if (keyVoice[(size_t) v.key] == best) keyVoice[(size_t) v.key] = -1;
                if (freeIdx < 0) freeIdx = best; // no free slot at all: hard reuse
            }
        }
        auto& v = voices[(size_t) freeIdx];
        if (v.active && keyVoice[(size_t) v.key] == freeIdx) keyVoice[(size_t) v.key] = -1;
        v = Voice {};
        v.key = key;
        keyVoice[(size_t) key] = freeIdx;
        return freeIdx;
    }

    void coefDirtyVoice (Voice& v) { if (v.active) computeCoefs (v); }

    static double voiceEnergy (const Voice& v)
    {
        double e = 0;
        for (int i = 0; i < v.nOsc; ++i) e += (double) v.re[(size_t) i] * v.re[(size_t) i] + (double) v.im[(size_t) i] * v.im[(size_t) i];
        return e;
    }

    // ---- per key model ------------------------------------------------------------------------------
    double targetF0 (const Voice& v) const
    {
        const double base = tableHz[(size_t) v.key];
        if (base <= 0.0) return v.f0;
        double cents = bendCentsNow + v.glideCents;
        if (! exactKey[(size_t) v.key]) cents += stretchCents (base, p.stretch);
        cents += p.age * 7.0 * keyRand (p.seed, v.key, 1); // an old piano drifts out of tune, key by key
        return base * std::pow (2.0, cents / 1200.0);
    }

    double keyB (const Voice& v) const
    {
        return realB (v.f0) * p.stiffness * (1.0 + 0.15 * p.age * keyRand (p.seed, v.key, 2));
    }

    /// Unison detune of the key's strings, cents.
    double unisonCents (const Voice& v) const
    {
        const double spread = 0.15 + 0.85 * std::abs (keyRand (p.seed, v.key, 3));
        double c = p.unison * 2.2 * spread * (1.0 + 2.5 * p.age);
        if (v.nStrings == 1) c *= 0.15; // one string: only its two polarisations differ
        return std::max (0.02, c);
    }

    /// Aftersound T60 of the fundamental (seconds), for the current Sustain / Age.
    double t60After (const Voice& v) const
    {
        const double sF = std::pow (2.0, (p.sustain - 0.5) * 3.2);
        const double ageMul = 1.0 + 0.25 * p.age * keyRand (p.seed, v.key, 4) - 0.2 * p.age;
        return 38.0 * std::pow (std::max (20.0, v.f0) / 27.5, -0.55) * sF * ageMul;
    }

    void computeDecays (Voice& v)
    {
        const double sF = std::pow (2.0, (p.sustain - 0.5) * 3.2);
        const double base = 6.9078 / t60After (v);
        const double promptRatio = 3.5 + 1.0 * keyRand (p.seed, v.key, 5);
        // Damper: released keys stop in ~0.2 s (bass slower: heavier strings). DAMPER scales it.
        const double dampT60 = std::clamp (0.22 * std::pow (std::max (20.0, v.f0) / 262.0, -0.4) * std::pow (2.0, (0.5 - p.damper) * 4.0), 0.03, 6.0);
        // Above ~F6 there are no dampers; fade the damper out over 1250..1550 Hz (also microtonal: by Hz).
        const double hasDamper = std::clamp ((1550.0 - v.f0) / 300.0, 0.0, 1.0);
        const double B = keyB (v);
        for (int i = 0; i < v.nOsc; ++i)
        {
            const int n = v.partN[(size_t) i], m = v.partM[(size_t) i];
            double fn = v.f0 * partialRatio (n, B);
            if (v.kind[(size_t) i] == 3) fn += v.f0 * partialRatio (m, B);
            double s = base + 5.0e-8 * fn * fn / sF;
            if (v.kind[(size_t) i] == 0) s *= promptRatio;
            else if (v.kind[(size_t) i] == 2) s *= 1.15;
            else if (v.kind[(size_t) i] == 3) s *= 0.5 * (1.0 + promptRatio);
            v.sigBase[(size_t) i] = s;
            v.sigDamp[(size_t) i] = hasDamper * 6.9078 / dampT60 * (1.0 + fn / 2500.0);
        }
    }

    /// Frequencies + decays -> rotation coefficients. Modes above ~0.47*sr are muted.
    void computeCoefs (Voice& v)
    {
        const double B = keyB (v);
        const double uc = unisonCents (v);
        const double det1 = std::pow (2.0, uc / 1200.0), det2 = std::pow (2.0, -0.7 * uc / 1200.0);
        const double dyingSig = v.dying ? 6.9078 / 0.015 : 0.0;
        for (int i = 0; i < v.nOsc; ++i)
        {
            const int n = v.partN[(size_t) i];
            const auto k = v.kind[(size_t) i];
            double f = v.f0 * partialRatio (n, B);
            // Partial-dependent spread of the unison detune: the strings' B differ slightly, so higher
            // partials beat at their own rates.
            const double pd = 1.0 + 0.18 * keyRand (p.seed, v.key * 131 + n, 6);
            if (k == 1) f *= std::pow (det1, pd);
            else if (k == 2) f *= std::pow (det2, pd);
            else if (k == 3) f += v.f0 * partialRatio (v.partM[(size_t) i], B);
            const double w = 2.0 * kPi * f / sr;
            const double sig = v.sigBase[(size_t) i] + v.damp * v.sigDamp[(size_t) i] + dyingSig;
            if (w > kPi * 0.94 || f < 5.0)
            {
                v.cr[(size_t) i] = 0.0f; v.ci[(size_t) i] = 0.0f;
                continue;
            }
            const double r = std::exp (-sig / sr);
            v.cr[(size_t) i] = (float) (r * std::cos (w));
            v.ci[(size_t) i] = (float) (r * std::sin (w));
        }
        v.f0Coef = v.f0;
    }

    void computePans (Voice& v)
    {
        const float W = p.width;
        for (int i = 0; i < v.nOsc; ++i)
        {
            const float pos = std::clamp (W * (v.pan + 0.3f * v.panOff[(size_t) i]), -1.0f, 1.0f);
            const float th = (pos + 1.0f) * (float) kPi * 0.25f;
            v.gL[(size_t) i] = std::cos (th);
            v.gR[(size_t) i] = std::sin (th);
        }
    }

    /// Hammer + strike point + radiation + soundboard colour + dynamics: the amplitude every mode gets
    /// from a strike of velocity v.vel with the current knobs (energy-normalised before radiation).
    void computeShape (Voice& v)
    {
        const double f0 = std::max (10.0, v.f0);
        const double B = keyB (v);
        const float vel = v.vel;
        // Felt contact time: ~2 ms at C4 mf, longer in the bass, shorter in the treble; loud = shorter.
        double tc = 0.0020 * std::pow (f0 / 262.0, -0.42);
        tc *= 1.55 - 1.0 * std::pow (vel, 0.7);
        tc *= std::pow (2.0, (0.5 - p.hardness) * 2.6);                          // HARDNESS: +-1.3 octaves
        tc *= std::pow (2.0, 0.55 * p.age * keyRand (p.seed, v.key, 7));        // uneven voicing (AGE)
        tc *= v.tcMul * (softPedal ? 1.35 : 1.0);                                  // LIFE, una corda (softer felt)
        tc = std::clamp (tc, 0.00012, 0.012);
        const double fc = 0.9 / tc;
        const double q = 2.3 - 1.0 * vel - 0.5 * (p.hardness - 0.5);             // slope, in 6 dB/oct units
        // Strike point: ~1/8 of the string, a bit closer to the end in the treble.
        const double xk = std::clamp (std::log2 (f0 / 27.5) / 7.25, 0.0, 1.0);
        const double beta = std::clamp ((0.07 + 0.13 * p.strike) * (1.0 - 0.35 * xk) * v.betaMul, 0.02, 0.45);

        std::array<double, kMaxPartials> hs {};
        double energy = 0.0;
        for (int n = 1; n <= v.nPart; ++n)
        {
            const double fn = f0 * partialRatio (n, B);
            const double H = std::pow (1.0 + (fn / fc) * (fn / fc), -0.5 * q);
            const double sn = std::sin (kPi * n * beta);
            const double S = std::sqrt (sn * sn + 0.012);
            hs[(size_t) n - 1] = H * S;
            energy += H * S * H * S;
        }
        const double norm = 1.0 / std::sqrt (std::max (energy, 1e-12));
        // Loudness: velocity curve over DYNAMICS dB (12..42 dB between velocity 1 and 127).
        const double rangeDb = 12.0 + 30.0 * p.dynamics;
        const double vg = std::pow (10.0, rangeDb * (std::pow (std::max (0.0f, vel), 0.8) - 1.0) / 20.0);
        // Register balance (treble a bit quieter, like a real one) + per-key level (AGE) + una corda.
        const double reg = 1.0 / (1.0 + std::pow (f0 / 3000.0, 2.0)) * std::pow (10.0, 1.8 * p.age * keyRand (p.seed, v.key, 8) / 20.0)
                         * (softPedal ? 0.75 : 1.0);
        const double amp = kVoiceLevel * vg * reg * norm;
        const double alpha = std::clamp ((0.17 + 0.07 * keyRand (p.seed, v.key, 9)) * v.alphaMul * (softPedal ? 1.7 : 1.0), 0.03, 0.6);

        std::array<double, kMaxPartials> a {};
        for (int n = 1; n <= v.nPart; ++n)
        {
            const double fn = f0 * partialRatio (n, B);
            const double rad = (fn * fn) / (fn * fn + 85.0 * 85.0);                   // soundboard radiates bass badly
            const double boardDb = std::pow (10.0, p.body * 3.5 * soundboardCurve (fn) / 20.0); // uneven board
            a[(size_t) n - 1] = amp * hs[(size_t) n - 1] * rad * boardDb * v.rnd[(size_t) n - 1];
        }
        const double ph = kPhantom * std::pow (vel, 1.6) * std::clamp (1.0 - f0 / 700.0, 0.0, 1.0);
        for (int i = 0; i < v.nOsc; ++i)
        {
            const int n = v.partN[(size_t) i];
            double t = 0.0;
            switch (v.kind[(size_t) i])
            {
                case 0: t = (1.0 - alpha) * a[(size_t) n - 1]; break;
                case 1: t = alpha * (v.nStrings == 3 && n <= kThirdString ? 0.75 : 1.0) * a[(size_t) n - 1]; break;
                case 2: t = alpha * 0.55 * a[(size_t) n - 1]; break;
                case 3: t = ph * std::sqrt (a[(size_t) n - 1] * a[(size_t) v.partM[(size_t) i] - 1]) * 4.0; break;
                default: break;
            }
            v.target[(size_t) i] = (float) t;
        }
    }

    /// A smooth, instrument-specific "soundboard response": +-1 around 0 over log-frequency.
    double soundboardCurve (double f) const
    {
        const double x = std::log2 (std::max (20.0, f) / 20.0);
        double s = 0.0;
        for (int i = 0; i < 4; ++i)
            s += std::sin (x * (1.7 + 1.3 * i) + 3.0 * keyRand (p.seed, 1000 + i, 10)) / (1.0 + i);
        return s * 0.5;
    }

    /// Lays out the modes of a voice (first strike) and computes everything.
    void setupVoice (Voice& v)
    {
        v.f0 = targetF0 (v);
        v.nStrings = v.f0 < 41.0 ? 1 : (v.f0 < 110.0 ? 2 : 3);
        const double B = keyB (v);
        const double fmax = std::min (0.45 * sr, 16000.0);
        int N = 0;
        while (N < kMaxPartials && v.f0 * partialRatio (N + 1, B) < fmax) ++N;
        N = std::max (1, N);
        v.nPart = N;
        int o = 0;
        auto add = [&] (int n, int m, uint8_t k) {
            if (o >= kMaxOsc) return;
            v.partN[(size_t) o] = (int16_t) n; v.partM[(size_t) o] = (int16_t) m; v.kind[(size_t) o] = k;
            v.panOff[(size_t) o] = keyRand (p.seed + 77, v.key * 257 + o, 11);
            ++o;
        };
        for (int n = 1; n <= N; ++n) add (n, 0, 0);
        for (int n = 1; n <= N; ++n) add (n, 0, 1);
        if (v.nStrings == 3)
            for (int n = 1; n <= std::min (N, kThirdString); ++n) add (n, 0, 2);
        if (v.f0 < 700.0)
            for (int n = 1; n <= 8; ++n)
            {
                if (n <= N && v.f0 * (partialRatio (n, B) * 2.0) < fmax) add (n, n, 3);
                if (n + 1 <= N && v.f0 * (partialRatio (n, B) + partialRatio (n + 1, B)) < fmax) add (n, n + 1, 3);
            }
        v.nOsc = o;
        const double xk = std::clamp (std::log2 (v.f0 / 27.5) / 7.25, 0.0, 1.0);
        v.pan = (float) (xk * 2.0 - 1.0) * 0.75f;
        v.damp = 0.0f;
        computeDecays (v);
        computeCoefs (v);
        computePans (v);
    }

    void strike (Voice& v, float velocity)
    {
        const bool fresh = ! v.active;
        v.active = true;
        v.dying = false;
        // LIFE: this strike's own little differences.
        const float L = p.life;
        v.vel = std::clamp (velocity * (1.0f + L * 0.07f * rng.gauss()), 0.01f, 1.0f);
        v.tcMul = std::pow (2.0f, L * 0.28f * rng.gauss());
        v.betaMul = 1.0f + L * 0.05f * rng.gauss();
        v.alphaMul = std::pow (2.0f, L * 0.45f * rng.gauss());
        for (auto& r : v.rnd) r = std::pow (10.0f, L * 1.8f * rng.gauss() / 20.0f);
        if (fresh) setupVoice (v);
        // Loud hits start sharp (tension modulation) and settle within ~0.1 s.
        v.glideCents = 6.0 * std::pow ((double) v.vel, 2.5) * (1.0 + 0.3 * L * rng.gauss()) * (0.4 + 0.6 * std::clamp (1.0 - v.f0 / 2000.0, 0.0, 1.0));
        computeShape (v);
        // Excite: every mode gets its amplitude added in sine phase (starts from zero: no click). A string that
        // is still ringing keeps ringing — the new strike adds to it, like a real re-strike.
        for (int i = 0; i < v.nOsc; ++i)
        {
            v.re[(size_t) i] += v.target[(size_t) i];
            v.applied[(size_t) i] = v.target[(size_t) i];
        }
        v.alive.fill (true);
        // Knock: key bottoming + hammer through the body (louder in relation to the treble's short notes).
        const float kv = std::pow (v.vel, 1.7f);
        const float lk = 1.0f + 0.4f * L * rng.gauss();
        addBurst (p.knock * 0.10f * kv * lk * (0.6f + 0.6f * (float) std::clamp (v.f0 / 1500.0, 0.0, 1.0)), 0.006f, 0,
                  900.0f + 1500.0f * v.vel, v.pan * 0.5f, false, v.key);
        // Hammer-on-string contact: a very short bright tick.
        addBurst (p.knock * 0.035f * kv * v.vel * lk, 0.0012f, 0, 9000.0f, v.pan, true, v.key + 300);
    }

    void addBurst (float amp, float decaySec, int toRes, float lpHz, float pan, bool highPass = false, int fixedSeed = -1)
    {
        if (amp <= 1e-6f) return;
        if (knockF.size() >= 24) knockF.erase (knockF.begin());
        Burst b;
        b.amp = amp;
        b.decay = (float) std::exp (-1.0 / (decaySec * sr));
        b.lpA = (float) std::exp (-2.0 * kPi * std::min ((double) lpHz, 0.45 * sr) / sr);
        b.pan = pan;
        b.toRes = toRes;
        b.highPass = highPass;
        // Life 0 = identical strikes: the noise is then fixed per key too.
        b.seed = (p.life <= 0.0f && fixedSeed >= 0) ? (uint64_t) fixedSeed * 7919 + 17 : noiseRng.next();
        knockF.push_back (b);
    }

    // ---- control rate -------------------------------------------------------------------------------
    void applyFxParams (bool init)
    {
        static constexpr std::array<double, 8> boardMs { 1.13, 1.71, 2.39, 2.93, 3.61, 4.27, 5.03, 5.89 };
        static constexpr std::array<double, 8> roomMs { 29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.7, 73.1 };
        board.set (boardMs, 1.0, 0.09 + 0.18 * p.body, 5200.0, 0.0, 0.0);
        const double size = 0.45 + 1.25 * p.room;
        room.set (roomMs, size, 0.5 + 3.8 * std::pow ((double) p.room, 1.4), 7500.0 - 3500.0 * p.room, 6.0 + 22.0 * p.room, 0.35);
        const float tone = init ? p.tone : toneSm + (p.tone - toneSm) * 0.2f;
        toneSm = tone;
        for (int c = 0; c < 2; ++c)
        {
            lowShelf[(size_t) c].shelf (false, sr, 220.0, -4.5 * tone);
            highShelf[(size_t) c].shelf (true, sr, 2800.0, 9.0 * tone);
        }
    }

    void updateResonators()
    {
        // Which strings are free to ring: pedal up = only held keys (+ the damperless top), pedal down = all.
        // A key's own sounding voice is its string, so its resonator is kept quiet (no doubled string).
        const float lift = std::clamp ((pedal - 0.2f) / 0.45f, 0.0f, 1.0f);
        const double sF = std::pow (2.0, (p.sustain - 0.5) * 3.2);
        for (int k = 0; k < kRes; ++k)
        {
            auto& r = res[(size_t) k];
            const double f = tableHz[(size_t) k];
            const int vi = keyVoice[(size_t) k];
            const bool sounding = vi >= 0 && voices[(size_t) vi].active;
            bool free = f >= 25.0 && f <= 4200.0 && ! sounding;
            float openness = 0.0f;
            if (free)
            {
                if (f >= kDamperlessHz) openness = 1.0f;
                else openness = lift;
            }
            if (openness <= 0.001f && r.energy < 1e-12f && ! r.on) continue;
            r.on = openness > 0.001f || r.energy > 1e-12f;
            if (f < 25.0) { r.g = 0.0f; continue; }
            const double len = std::clamp (sr / f, 2.0, (double) resLen - 4.0);
            // T60 of an undamped sympathetic string ~ half of a struck one's aftersound; damped: ~60 ms.
            const double t60u = 0.5 * 38.0 * std::pow (f / 27.5, -0.55) * sF;
            const double t60 = openness > 0.0f ? 0.06 + (t60u - 0.06) * openness * openness : 0.06;
            r.g = (float) std::pow (10.0, -3.0 * len / (sr * t60));
            r.len = (float) len;
            const double xk = std::clamp (std::log2 (f / 27.5) / 7.25, 0.0, 1.0);
            const float pos = std::clamp (p.width * (float) (xk * 2.0 - 1.0) * 0.75f, -1.0f, 1.0f);
            r.panL = std::cos ((pos + 1.0f) * (float) kPi * 0.25f);
            r.panR = std::sin ((pos + 1.0f) * (float) kPi * 0.25f);
        }
    }

    void renderStep (float* outL, float* outR, int n)
    {
        // Glide the pitch bend.
        bendCentsNow += (bendCentsTarget - bendCentsNow) * (1.0 - std::exp (-(double) n / (0.006 * sr)));
        const double glideK = 1.0 - std::exp (-(double) n / (0.018 * sr)); // tuning changes glide in ~20 ms
        const double tensionK = std::exp (-(double) n / (0.09 * sr));
        const float dampK = (float) (1.0 - std::exp (-(double) n / (0.012 * sr)));
        const float lift = std::clamp ((pedal - 0.2f) / 0.45f, 0.0f, 1.0f); // half-pedal region 0.2..0.65

        std::fill (accL.begin(), accL.end(), 0.0f);
        std::fill (accR.begin(), accR.end(), 0.0f);

        for (int vi = 0; vi < kMaxVoices; ++vi)
        {
            auto& v = voices[(size_t) vi];
            if (! v.active && ! v.pending) continue;
            // Pending strike (life timing): fires at the start of the step it falls into.
            if (v.pending)
            {
                if (v.pendingDelay >= n) v.pendingDelay -= n;
                else { v.pending = false; strike (v, v.pendingVel); }
                if (! v.active) continue;
            }
            // Pitch: tuning table / bend / stretch / tension glide, all smoothed.
            v.glideCents *= tensionK;
            const double tf = targetF0 (v);
            v.f0 += (tf - v.f0) * glideK;
            // Damper state.
            const float dt = (v.keyHeld || v.sostenuto) ? 0.0f : std::pow (1.0f - lift, 2.5f); // half pedal: felt only grazes
            const bool dampMoving = std::abs (dt - v.damp) > 1e-4f;
            v.damp += (dt - v.damp) * dampK;
            if (! dampMoving) v.damp = dt;
            const bool pitchMoving = std::abs (v.f0 - v.f0Coef) > v.f0 * 2e-7;
            if (coefDirty) computeDecays (v);
            if (pitchMoving || dampMoving || coefDirty || v.dying) computeCoefs (v);
            if (panDirty) computePans (v);
            if (shapeDirty || (pitchMoving && std::abs (v.f0 - v.f0Coef) > v.f0 * 1e-3)) computeShape (v);
            // Live timbre changes: move each mode's amplitude towards its new target, at most ~0.27 dB per step.
            if (shapeDirty || v.shapeMoving)
            {
                bool moving = false;
                for (int i = 0; i < v.nOsc; ++i)
                {
                    const float a = v.applied[(size_t) i], t = v.target[(size_t) i];
                    if (a <= 1e-20f || std::abs (t - a) <= 1e-6f * a) continue;
                    const float ratio = std::clamp (t / a, 0.969f, 1.032f);
                    v.re[(size_t) i] *= ratio; v.im[(size_t) i] *= ratio;
                    v.applied[(size_t) i] = a * ratio;
                    moving = moving || std::abs (ratio - t / a) > 1e-6f;
                }
                v.shapeMoving = moving;
            }
            renderVoice (v, n);
        }
        coefDirty = false; panDirty = false; shapeDirty = false;

        // Sum the lanes -> strings L / R.
        float sL[kBlock], sR[kBlock];
        for (int s = 0; s < n; ++s)
        {
            float l = 0, r = 0;
            for (int k = 0; k < kLanes; ++k) { l += accL[(size_t) (s * kLanes + k)]; r += accR[(size_t) (s * kLanes + k)]; }
            sL[s] = l; sR[s] = r;
        }

        // Noise bursts (knock, mechanics) -> body resonances.
        float nB[kBlock] {}, nPanL[kBlock] {}, nPanR[kBlock] {}, nRes[kBlock] {};
        for (auto it = knockF.begin(); it != knockF.end();)
        {
            auto& b = *it;
            Rng r (b.seed);
            const float pl = std::cos ((b.pan + 1.0f) * (float) kPi * 0.25f), pr = std::sin ((b.pan + 1.0f) * (float) kPi * 0.25f);
            for (int s = 0; s < n; ++s)
            {
                float x = r.uni();
                b.lp = x + b.lpA * (b.lp - x);
                float y = b.lp;
                if (b.highPass) { const float hp = y - b.hpPrev; b.hpPrev = y; y = hp; }
                y *= b.amp;
                b.amp *= b.decay;
                if (b.toRes) nRes[s] += y;
                nB[s] += y; nPanL[s] += y * pl; nPanR[s] += y * pr;
            }
            b.seed = r.s;
            if (b.amp < 1e-7f) it = knockF.erase (it); else ++it;
        }
        for (int s = 0; s < n; ++s)
        {
            float bl = 0, br = 0;
            for (int i = 0; i < kBody; ++i)
            {
                bl += bodyBank[0][(size_t) i].process (nPanL[s]) * kBodyGain[i];
                br += bodyBank[1][(size_t) i].process (nPanR[s]) * kBodyGain[i];
            }
            // Mostly the body's resonances, a little of the raw tick (gives the attack its edge).
            sL[s] += 2.2f * bl + 0.25f * nPanL[s];
            sR[s] += 2.2f * br + 0.25f * nPanR[s];
        }

        // Sympathetic strings: driven by the strings' sound (+ the pedal's rush), heard by RESONANCE.
        updateResonators();
        float rL[kBlock] {}, rR[kBlock] {};
        {
            float drive[kBlock];
            for (int s = 0; s < n; ++s)
            {
                const float x = 0.5f * (sL[s] + sR[s]) + 0.3f * nRes[s] + (resKick > 0 ? resKick * noiseRng.uni() : 0.0f);
                drive[s] = hpRes.process (x) * 0.012f;
                resKick *= 0.9997f; if (resKick < 1e-6f) resKick = 0.0f;
            }
            for (int k = 0; k < kRes; ++k)
            {
                auto& r = res[(size_t) k];
                if (! r.on) continue;
                float* buf = resBuf.data() + (size_t) k * (size_t) resLen;
                const int mask = resLen - 1;
                const float len = r.len;
                const int li = (int) len; const float fr = len - (float) li;
                float e = 0.0f;
                for (int s = 0; s < n; ++s)
                {
                    const int i0 = (r.w - li) & mask, i1 = (r.w - li - 1) & mask;
                    const float d = buf[i0] + fr * (buf[i1] - buf[i0]);
                    r.lp = d + 0.25f * (r.lp - d); // gentle loss of highs per round trip
                    const float y = drive[s] + r.g * r.lp;
                    buf[r.w] = y;
                    r.w = (r.w + 1) & mask;
                    rL[s] += d * r.panL; rR[s] += d * r.panR;
                    e += d * d;
                }
                r.energy = e / (float) n;
                if (r.energy < 1e-14f && r.g < 0.5f) { r.on = false; r.energy = 0.0f; }
            }
        }
        const float resGain = 1.6f * p.resonance * p.resonance + 0.4f * p.resonance;
        for (int s = 0; s < n; ++s) { sL[s] += resGain * rL[s]; sR[s] += resGain * rR[s]; }

        // Soundboard diffusion (BODY): the strings' sound smeared through wood for a few ms.
        float bL[kBlock] {}, bR[kBlock] {};
        board.process (sL, sR, bL, bR, n, 1.0f);
        const float bw = 0.9f * p.body;
        for (int s = 0; s < n; ++s)
        {
            sL[s] = sL[s] * (1.0f - 0.25f * p.body) + bw * bL[s];
            sR[s] = sR[s] * (1.0f - 0.25f * p.body) + bw * bR[s];
        }

        // Tone (lid), compression, room.
        applyFxParams (false);
        for (int s = 0; s < n; ++s)
        {
            sL[s] = highShelf[0].process (lowShelf[0].process (sL[s]));
            sR[s] = highShelf[1].process (lowShelf[1].process (sR[s]));
        }
        comp.process (sL, sR, n, p.comp);
        const float wet = 0.9f * std::pow (p.reverb, 1.3f);
        const float outG = std::pow (10.0f, p.volumeDb / 20.0f);
        float wL[kBlock] {}, wR[kBlock] {};
        room.process (sL, sR, wL, wR, n, 1.0f);
        for (int s = 0; s < n; ++s)
        {
            volSm += (outG - volSm) * 0.003f;
            outL[s] = (sL[s] + wet * wL[s]) * volSm;
            outR[s] = (sR[s] + wet * wR[s]) * volSm;
        }
    }

    void renderVoice (Voice& v, int n)
    {
        bool any = false;
        for (int g = 0; g < kGroups; ++g)
        {
            const int base = g * kLanes;
            if (base >= v.nOsc) break;
            if (! v.alive[(size_t) g]) continue;
            alignas (32) float re[kLanes], im[kLanes], cr[kLanes], ci[kLanes], gl[kLanes], gr[kLanes];
            for (int k = 0; k < kLanes; ++k)
            {
                const bool inUse = base + k < v.nOsc;
                re[k] = inUse ? v.re[(size_t) (base + k)] : 0.0f;
                im[k] = inUse ? v.im[(size_t) (base + k)] : 0.0f;
                cr[k] = inUse ? v.cr[(size_t) (base + k)] : 0.0f;
                ci[k] = inUse ? v.ci[(size_t) (base + k)] : 0.0f;
                gl[k] = inUse ? v.gL[(size_t) (base + k)] : 0.0f;
                gr[k] = inUse ? v.gR[(size_t) (base + k)] : 0.0f;
            }
            float* aL = accL.data();
            float* aR = accR.data();
            for (int s = 0; s < n; ++s)
            {
                for (int k = 0; k < kLanes; ++k)
                {
                    const float nr = re[k] * cr[k] - im[k] * ci[k];
                    const float ni = re[k] * ci[k] + im[k] * cr[k];
                    re[k] = nr; im[k] = ni;
                    aL[s * kLanes + k] += gl[k] * ni;
                    aR[s * kLanes + k] += gr[k] * ni;
                }
            }
            float mx = 0.0f;
            for (int k = 0; k < kLanes && base + k < v.nOsc; ++k)
            {
                v.re[(size_t) (base + k)] = re[k];
                v.im[(size_t) (base + k)] = im[k];
                mx = std::max (mx, re[k] * re[k] + im[k] * im[k]);
            }
            // A group whose modes are all below ~-110 dB is switched off (saves CPU; high partials die first).
            if (mx < 1e-11f)
            {
                v.alive[(size_t) g] = false;
                for (int k = 0; k < kLanes && base + k < v.nOsc; ++k) { v.re[(size_t) (base + k)] = 0.0f; v.im[(size_t) (base + k)] = 0.0f; }
            }
            else any = true;
        }
        if (! any && ! v.pending)
        {
            v.active = false;
            if (keyVoice[(size_t) v.key] >= 0 && &voices[(size_t) keyVoice[(size_t) v.key]] == &v) keyVoice[(size_t) v.key] = -1;
        }
    }

    // ---- members ------------------------------------------------------------------------------------
    static constexpr int kThirdString = 12;  // partials that get a third (unison) string mode
    static constexpr double kVoiceLevel = 0.163;
    static constexpr double kPhantom = 0.05;
    static constexpr int kBody = 10;
    static constexpr float kBodyGain[kBody] = { 1.0f, 1.1f, 1.0f, 0.9f, 0.8f, 0.7f, 0.55f, 0.45f, 0.35f, 0.25f };

    double sr = 48000.0;
    EngineParams p;
    std::vector<Voice> voices;
    std::array<int, 128> keyVoice {};
    std::array<double, 128> tableHz {};
    std::array<bool, 128> exactKey {};
    Rng rng { 2024 }, noiseRng { 99 };
    bool coefDirty = true, panDirty = true, shapeDirty = true;
    float pedal = 0.0f;
    bool sostenutoOn = false, softPedal = false;
    double bendCentsNow = 0.0, bendCentsTarget = 0.0;

    alignas (32) std::array<float, kBlock * kLanes> accL {}, accR {};
    std::vector<float> scratchL, scratchR, wetL, wetR; // (kept for block-size safety)

    std::array<Resonator, kRes> res {};
    std::vector<float> resBuf;
    int resLen = 1;
    float resKick = 0.0f;
    Biquad hpRes;

    std::vector<Burst> knockF;
    std::array<std::array<Biquad, kBody>, 2> bodyBank;

    Fdn board, room;
    Compressor comp;
    std::array<Biquad, 2> lowShelf, highShelf;
    float toneSm = 0.0f, volSm = 1.0f;
};
} // namespace ivory
