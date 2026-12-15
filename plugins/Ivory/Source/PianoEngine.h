#pragma once
// Ivory — the piano. A MODAL model: every key is a set of decaying sine "modes" (the string's / bar's overtones),
// computed with complex rotators (one complex multiply per mode and sample), excited by a model of the hammer,
// heard through a generated stereo soundboard (Board.h). What it vibrates like is chosen by the PIANO TYPE
// (Models.h: grand, upright, felt, honky-tonk, tine EP, toy, celesta, prepared, glass, cimbalom).
//
// What makes it sound alive (research notes in plugins/Ivory/README.md):
//  * INHARMONIC overtones: a stiff string's partial n sits at n f1 sqrt(1+Bn^2)/sqrt(1+B); B grows ~100x from the
//    tenor to the top (Fletcher; Rigaud et al.). Bars and tines have their own (much wider) overtone ladders.
//  * TWO-STAGE DECAY + BEATING: a key has 1-3 strings tuned a cent or so apart (Weinreich 1977): a fast "prompt"
//    copy of every overtone + 1-2 slow, slightly detuned "aftersound" copies.
//  * IRREGULARITY: in a real instrument every overtone of every key decays, beats and sits a little differently
//    (string coupling through the bridge, two polarisations, uneven hammer felt). v0.1 was too regular and sounded
//    "simple". v0.2 gives every overtone of every key its own decay, coupling, detune and level, fixed per
//    instrument (PIANO #) and growing with AGE. That pattern is what makes one piano differ from another.
//  * FELT HAMMER: louder = shorter contact = more high overtones; HARDNESS shifts the contact time.
//  * STRIKE POINT comb (strings), bar mode weights (bars), pickup "bark" (tine).
//  * PHANTOM PARTIALS (bass, loud), PITCH GLIDE on loud hits.
//  * DAMPERS (none in the top ~1.5 octaves of a grand), half pedal, sostenuto, una corda.
//  * SYMPATHETIC RESONANCE: 128 comb "strings" tuned to the CURRENT tuning, free while the pedal is down.
//  * SOUNDBOARD: generated stereo body response (natural width), knock and noises go through it too.
//  * LIFE: every strike different (velocity, contact, strike point, overtone levels, coupling, timing).
// Everything is live: every parameter reaches held / ringing notes within a few milliseconds.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include "Board.h"
#include "Fx.h"
#include "Models.h"

namespace ivory
{
/// All knob values, 0..1 unless noted (the processor converts from the parameters).
struct EngineParams
{
    float hardness = 0.5f, dynamics = 0.6f, strike = 0.5f, life = 0.35f, age = 0.1f;
    int seed = 1, model = 0;
    float sustain = 0.5f, damper = 0.5f, unison = 0.35f, stiffness = 1.0f /* x real */, stretch = 0.6f, resonance = 0.4f;
    float body = 0.65f, knock = 0.4f, mechanics = 0.3f, release = 0.2f;
    float tone = 0.0f /* -1..1 */, width = 0.6f /* -1..1 */, comp = 0.2f, reverb = 0.25f, room = 0.45f, warmth = 0.0f;
    float volumeDb = 0.0f;
    float tape = 0.0f, chorus = 0.0f, tremolo = 0.0f; // v0.3 MOTION (0 = untouched)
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
    static constexpr int kMaxPartials = 64, kMaxOsc = 176, kLanes = 8, kGroups = kMaxOsc / kLanes;
    static constexpr int kBlock = 32; // control-rate step (coefficients, smoothing) in samples
    static constexpr int kRes = 128;  // sympathetic resonators, one per MIDI key

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        voices.assign (kMaxVoices, Voice {});
        keyVoice.fill (-1);
        resLen = 1;
        while (resLen < (int) (sr / 20.0) + 8) resLen <<= 1;
        resBuf.assign ((size_t) (kRes * resLen), 0.0f);
        for (auto& r : res) r = Resonator {};
        room.prepare (sr, 160.0, 40.0);
        tapeFx.prepare (sr);
        chorusFx.prepare (sr);
        tremoloFx.prepare (sr);
        comp.prepare (sr);
        bursts.clear();
        bursts.reserve (32);
        hpRes.highpass (sr, 40.0, 0.7);
        noiseRng.seedWith (12345);
        board.prepare ((int) std::ceil (0.45 * sr / BoardConvolver::B) + 2);
        applyFxParams (true);
        bendCentsNow = bendCentsTarget;
        bodySm = bodyGains (p.body);
        sideSm = 1.7f * std::abs (p.width);
        warmSm = p.warmth;
    }

    /// The body impulse response for the current model + PIANO # (built by the caller, see IvoryProcessor).
    BoardConvolver& boardConvolver() { return board; }

    void setParams (const EngineParams& np)
    {
        auto ne = [] (float a, float b) { return std::abs (a - b) > 1e-7f; };
        const bool modelChange = np.model != p.model;
        const bool shapeChange = ne (np.hardness, p.hardness) || ne (np.dynamics, p.dynamics) || ne (np.strike, p.strike)
                              || ne (np.stiffness, p.stiffness) || ne (np.age, p.age) || np.seed != p.seed || modelChange;
        const bool pitchChange = ne (np.stretch, p.stretch) || ne (np.age, p.age) || np.seed != p.seed || ne (np.stiffness, p.stiffness)
                              || ne (np.unison, p.unison) || modelChange;
        const bool decayChange = ne (np.sustain, p.sustain) || ne (np.damper, p.damper) || ne (np.age, p.age) || np.seed != p.seed || modelChange;
        const bool panChange = (np.width < 0.0f) != (p.width < 0.0f) || modelChange;
        p = np;
        m = &modelSpec (p.model);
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
        if (v.damp > 0.0f) { v.damp = 0.0f; if (v.active) computeCoefs (v); }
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
        // The damper falls back on the string (unless the pedal holds it): a soft felt "tuck" + the key's return.
        // v0.1 made this as loud as the note ("release hitback"); it is now its own knob (RELEASE) and calibrated
        // against the note's level: at the default it sits far under the attack, like a real piano.
        if (! v.sostenuto && pedal < 0.5f && hasDamper (v.f0))
        {
            const float lvl = (float) (kVoiceLevel * m->level) * p.release * (float) m->releaseNoise * (0.4f + 0.6f * v.vel);
            addBurst (0.25f * lvl, 0.010f, 500.0f + (float) std::min (v.f0, 2000.0) * 0.3f, v.pan, false);
            addBurst (0.08f * lvl, 0.003f, 2500.0f, v.pan, true);
        }
    }

    /// Sustain pedal, 0..1 (continuous: half-pedalling works).
    void setPedal (float value)
    {
        value = std::clamp (value, 0.0f, 1.0f);
        const bool wasDown = pedal >= 0.5f, isDown = value >= 0.5f;
        const float lvl = (float) kVoiceLevel * p.mechanics;
        if (isDown && ! wasDown)
        {
            addBurst (0.06f * lvl, 0.06f, 3000.0f, 0.0f, true); // felt rushing off all strings
            addBurst (0.15f * lvl, 0.02f, 250.0f, 0.0f, false); // pedal mechanism thump
            resKick = 0.0008f * p.mechanics;                     // the free strings get brushed: a halo
        }
        else if (! isDown && wasDown)
            addBurst (0.12f * lvl, 0.025f, 350.0f, 0.0f, false); // dampers land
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
    void setSoftPedal (bool on) { softPedal = on; shapeDirty = true; }
    void setBendCents (double c) { bendCentsTarget = c; }
    /// Song tempo from the host (0 = unknown): the tremolo swings in eighth notes.
    void setTempo (double bpm) { tremoloFx.setRateHz (bpm > 20.0 ? bpm / 60.0 * 2.0 : 4.5); }
    void allNotesOff()
    {
        for (auto& v : voices) { v.keyHeld = false; v.sostenuto = false; }
        pedal = 0.0f;
    }

    // ---- info for the UI / tests --------------------------------------------------------------------
    int activeVoices() const { int n = 0; for (auto& v : voices) n += v.active ? 1 : 0; return n; }
    double voiceF0 (int key) const { const int vi = keyVoice[(size_t) key]; return vi < 0 ? 0.0 : voices[(size_t) vi].f0; }
    float compReductionDb() const { return comp.reductionDb(); }
    bool hasDamper (double f0) const { return m->damperHz > 0.0 && f0 < m->damperHz + 150.0; }

    /// Renders n samples: overwrites L / R.
    void render (float* L, float* R, int n)
    {
        int done = 0;
        while (done < n)
        {
            const int k = std::min (kBlock, n - done);
            renderStep (L + done, R + done, k);
            done += k;
        }
    }

private:
    struct Voice
    {
        bool active = false, dying = false, keyHeld = false, sostenuto = false, pending = false, shapeMoving = false;
        int key = 0, pendingDelay = 0, nPart = 0, nOsc = 0, nStrings = 3, prep = 0;
        float pendingVel = 0.0f, vel = 0.0f;
        double f0 = 0.0, f0Coef = -1.0; // current fundamental (glides), and the f0 used for the coefficients
        double glideCents = 0.0;        // loud-hit tension glide, decays to 0
        float damp = 0.0f;              // 0 = free, 1 = damper down (smoothed)
        float pan = 0.0f;               // -1..1 by register (before width)
        // per strike (life)
        float tcMul = 1.0f, betaMul = 1.0f, alphaMul = 1.0f;
        std::array<float, kMaxPartials> rnd {};
        // oscillators (structure of arrays)
        alignas (32) std::array<float, kMaxOsc> re {}, im {}, cr {}, ci {}, gL {}, gR {};
        std::array<double, kMaxOsc> sigBase {}, sigDamp {};
        std::array<float, kMaxOsc> applied {}, target {}, panOff {}, xRatio {}, xDecay {}, xAmp {};
        std::array<int16_t, kMaxOsc> partN {}, partM {};
        std::array<uint8_t, kMaxOsc> kind {}; // 0 prompt, 1 after (+detune), 2 after2 (-detune), 3 phantom, 4 extra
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
        float amp = 0, decay = 0, lp = 0, lpA = 0, pan = 0, hpPrev = 0;
        uint64_t seed = 1;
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

    static double voiceEnergy (const Voice& v)
    {
        double e = 0;
        for (int i = 0; i < v.nOsc; ++i) e += (double) v.re[(size_t) i] * v.re[(size_t) i] + (double) v.im[(size_t) i] * v.im[(size_t) i];
        return e;
    }

    // ---- per key model ------------------------------------------------------------------------------
    /// How strongly this instrument's fixed irregularities show: a new instrument already has them (that is
    /// what PIANO # chooses), AGE makes them much larger.
    double individuality() const { return 0.55 + 1.6 * p.age; }
    /// Per key, per overtone fixed random (PIANO #).
    float pr (const Voice& v, int n, int salt) const { return keyRand (p.seed, v.key * 131 + n, salt); }

    double targetF0 (const Voice& v) const
    {
        const double base = tableHz[(size_t) v.key];
        if (base <= 0.0) return v.f0;
        double cents = bendCentsNow + v.glideCents;
        if (! exactKey[(size_t) v.key]) cents += stretchCents (base, p.stretch) * (m->law == Law::String ? 1.0 : 0.3);
        cents += p.age * 7.0 * keyRand (p.seed, v.key, 1); // an old piano drifts out of tune, key by key
        return base * std::pow (2.0, cents / 1200.0);
    }

    /// Inharmonicity: B for strings, the bar exponent for bars (STIFFNESS 100 % = the real thing).
    double inharm (const Voice& v) const
    {
        switch (m->law)
        {
            case Law::String:
            {
                double B = realB (v.f0) * p.stiffness * m->bScale * (1.0 + 0.15 * p.age * keyRand (p.seed, v.key, 2));
                if (v.prep == 1) B *= 3.0; // bolt: much stiffer
                return B;
            }
            case Law::Tine: return 2e-5 * p.stiffness;
            case Law::FreeBar:
            case Law::ClampedBar:
            default: return p.stiffness;
        }
    }

    /// Unison detune of the key's strings, cents.
    double unisonCents (const Voice& v) const
    {
        const double spread = 0.15 + 0.85 * std::abs (keyRand (p.seed, v.key, 3));
        double c = p.unison * 2.2 * spread * (1.0 + 2.5 * p.age) * m->unison;
        if (v.nStrings == 1) c *= 0.15; // one string: only its two polarisations differ
        return std::max (0.02, c);
    }

    double sustainKnob() const { return std::pow (2.0, (p.sustain - 0.5) * 3.2); }

    /// Aftersound T60 of the fundamental (seconds).
    double t60After (const Voice& v) const
    {
        const double ageMul = 1.0 + 0.25 * p.age * keyRand (p.seed, v.key, 4) - 0.2 * p.age;
        double t = 38.0 * std::pow (std::max (20.0, v.f0) / 27.5, -0.55) * sustainKnob() * m->sustain * ageMul;
        if (v.prep == 2) t *= 0.15; // rubber / felt wedge: dead thud
        return t;
    }

    void computeDecays (Voice& v)
    {
        const double sK = sustainKnob();
        const double base = 6.9078 / t60After (v);
        const double ind = individuality();
        const double promptRatio = m->promptRatio * (1.0 + 0.25 * keyRand (p.seed, v.key, 5));
        // Damper: released keys stop in ~0.2 s (bass slower: heavier strings). DAMPER scales it.
        const double dampT60 = std::clamp (0.22 * std::pow (std::max (20.0, v.f0) / 262.0, -0.4) * std::pow (2.0, (0.5 - p.damper) * 4.0)
                                               * m->damperTime, 0.03, 8.0);
        const double hasD = m->damperHz <= 0.0 ? 0.0 : std::clamp ((m->damperHz + 150.0 - v.f0) / 300.0, 0.0, 1.0);
        const double hf = 5.0e-8 * m->hfLoss * (v.prep == 2 ? 6.0 : 1.0) / sK;
        const double B = inharm (v);
        for (int i = 0; i < v.nOsc; ++i)
        {
            const int n = v.partN[(size_t) i];
            const auto k = v.kind[(size_t) i];
            double fn = k == 4 ? v.f0 * v.xRatio[(size_t) i] : v.f0 * modeRatio (m->law, n, B);
            if (k == 3) fn += v.f0 * modeRatio (m->law, v.partM[(size_t) i], B);
            double s = base + hf * fn * fn;
            // This overtone's own decay (fixed per instrument): real partials do not die in a neat order.
            s *= std::exp (0.28 * ind * pr (v, n, 20));
            if (k == 0) s *= promptRatio * (1.0 + 0.15 * ind * pr (v, n, 21));
            else if (k == 2) s *= 1.15;
            else if (k == 3) s *= 0.5 * (1.0 + promptRatio);
            else if (k == 4) s = (base + hf * fn * fn * 0.3) * v.xDecay[(size_t) i];
            if (v.prep == 1 && k != 4) s *= 1.8;
            v.sigBase[(size_t) i] = s;
            v.sigDamp[(size_t) i] = hasD * 6.9078 / dampT60 * (1.0 + fn / 2500.0);
        }
    }

    /// Frequencies + decays -> rotation coefficients. Modes above ~0.47*sr are muted.
    void computeCoefs (Voice& v)
    {
        const double B = inharm (v);
        const double uc = unisonCents (v);
        const double ind = individuality();
        const double det1 = uc / 1200.0, det2 = -0.7 * uc / 1200.0;
        const double dyingSig = v.dying ? 6.9078 / 0.015 : 0.0;
        for (int i = 0; i < v.nOsc; ++i)
        {
            const int n = v.partN[(size_t) i];
            const auto k = v.kind[(size_t) i];
            double f = k == 4 ? v.f0 * v.xRatio[(size_t) i] : v.f0 * modeRatio (m->law, n, B);
            // Each overtone beats at its own rate (the strings' B and bridge coupling differ a little).
            const double pd = 1.0 + 0.45 * ind * pr (v, n, 6);
            if (k == 1) f *= std::pow (2.0, det1 * pd);
            else if (k == 2) f *= std::pow (2.0, det2 * pd);
            else if (k == 3) f += v.f0 * modeRatio (m->law, v.partM[(size_t) i], B);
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
        const float sign = p.width < 0.0f ? -1.0f : 1.0f;
        for (int i = 0; i < v.nOsc; ++i)
        {
            const float pos = std::clamp (sign * (v.pan + 0.35f * v.panOff[(size_t) i]), -1.0f, 1.0f);
            const float th = (pos + 1.0f) * (float) kPi * 0.25f;
            v.gL[(size_t) i] = std::cos (th);
            v.gR[(size_t) i] = std::sin (th);
        }
    }

    /// Hammer + strike point / bar weights + radiation + dynamics: the amplitude every mode gets from a strike
    /// of velocity v.vel with the current knobs (energy-normalised before radiation).
    void computeShape (Voice& v)
    {
        const double f0 = std::max (10.0, v.f0);
        const double B = inharm (v);
        const float vel = v.vel;
        const double ind = individuality();
        // Felt contact time: ~2 ms at C4 mf, longer in the bass, shorter in the treble; loud = shorter.
        double tc = 0.0020 * std::pow (f0 / 262.0, -0.42) * m->contact;
        tc *= std::max (0.12, (1.0 + 0.55 * m->velBright) - m->velBright * std::pow (vel, 0.7));
        tc *= std::pow (2.0, (0.5 - p.hardness) * 2.6);                         // HARDNESS: +-1.3 octaves
        tc *= std::pow (2.0, (0.2 + 0.5 * p.age) * keyRand (p.seed, v.key, 7));  // uneven voicing (PIANO #, AGE)
        tc *= v.tcMul * (softPedal ? 1.35 : 1.0) * (v.prep == 2 ? 1.5 : 1.0);
        tc = std::clamp (tc, 0.00012, 0.02);
        const double fc = 0.9 / tc;
        const double q = std::max (0.6, 2.3 - 1.0 * vel - 0.5 * (p.hardness - 0.5) + m->slope);
        // Strike point: the model's (~1/8 of the string), moved by STRIKE, a bit closer to the end in the treble.
        const double xk = std::clamp (std::log2 (f0 / 27.5) / 7.25, 0.0, 1.0);
        const double beta = std::clamp (m->strike * std::pow (2.0, (p.strike - 0.5) * 1.8) * (1.0 - 0.35 * xk) * v.betaMul, 0.02, 0.48);
        auto hammer = [&] (double fn) { return std::pow (1.0 + (fn / fc) * (fn / fc), -0.5 * q); };

        std::array<double, kMaxPartials> hs {};
        double energy = 0.0;
        for (int n = 1; n <= v.nPart; ++n)
        {
            const double fn = f0 * modeRatio (m->law, n, B);
            double S;
            if (m->law == Law::String)
            {
                const double sn = std::sin (kPi * n * beta);
                S = std::sqrt (sn * sn + 0.012);
            }
            else if (m->law == Law::Tine)
            {
                // Pickup: the tine moves near a magnet; the louder, the more the (nonlinear) pickup adds
                // harmonics ("bark"). STRIKE moves the tine relative to the pickup = more/less overtones.
                const double bark = std::pow (vel, 1.6) * (0.5 + p.strike);
                S = n == 1 ? 1.0 : (n == 2 ? 0.12 + 0.55 * bark : (0.05 + 0.3 * bark) * std::pow (0.45, n - 3));
            }
            else
                S = std::pow (barWeight (m->law, n), 1.0 + (0.5 - p.strike));
            hs[(size_t) n - 1] = hammer (fn) * S;
            energy += hs[(size_t) n - 1] * hs[(size_t) n - 1];
        }
        const double norm = 1.0 / std::sqrt (std::max (energy, 1e-12));
        // Loudness: velocity curve over DYNAMICS dB (12..42 dB between velocity 1 and 127) x the model's range.
        const double rangeDb = (12.0 + 30.0 * p.dynamics) * m->dynRange;
        const double vg = std::pow (10.0, rangeDb * (std::pow (std::max (0.0f, vel), 0.8) - 1.0) / 20.0);
        const double reg = 1.0 / (1.0 + std::pow (f0 / 3000.0, 2.0)) * std::pow (10.0, (0.5 + 1.5 * p.age) * keyRand (p.seed, v.key, 8) / 20.0)
                         * (softPedal ? 0.75 : 1.0) * (v.prep == 2 ? 0.8 : 1.0);
        const double amp = kVoiceLevel * m->level * vg * reg * norm;
        const double radHz = m->radiationHz;

        std::array<double, kMaxPartials> a {}, alphaN {};
        for (int n = 1; n <= v.nPart; ++n)
        {
            const double fn = f0 * modeRatio (m->law, n, B);
            const double rad = (fn * fn) / (fn * fn + radHz * radHz);
            const double irr = std::pow (10.0, 2.2 * ind * pr (v, n, 22) / 20.0); // uneven overtone levels
            a[(size_t) n - 1] = amp * hs[(size_t) n - 1] * rad * irr * v.rnd[(size_t) n - 1];
            alphaN[(size_t) n - 1] = std::clamp (m->alpha * std::exp (0.6 * ind * pr (v, n, 23)) * v.alphaMul * (softPedal ? 1.7 : 1.0), 0.02, 0.97);
        }
        const double ph = kPhantom * m->phantom * std::pow (vel, 1.6) * std::clamp (1.0 - f0 / 700.0, 0.0, 1.0);
        const double a1 = a[0], h1 = std::max (1e-9, hammer (f0));
        for (int i = 0; i < v.nOsc; ++i)
        {
            const int n = v.partN[(size_t) i];
            const double al = n >= 1 && n <= kMaxPartials ? alphaN[(size_t) n - 1] : 0.5;
            double t = 0.0;
            switch (v.kind[(size_t) i])
            {
                case 0: t = (1.0 - al) * a[(size_t) n - 1]; break;
                case 1: t = al * (v.nStrings == 3 && n <= kThirdString ? 0.75 : 1.0) * a[(size_t) n - 1]; break;
                case 2: t = al * 0.55 * a[(size_t) n - 1]; break;
                case 3: t = ph * std::sqrt (a[(size_t) n - 1] * a[(size_t) v.partM[(size_t) i] - 1]) * 4.0; break;
                case 4:
                {
                    const double fx = f0 * v.xRatio[(size_t) i];
                    const double velMul = m->extra == Extra::Tine ? (0.25 + 1.2 * std::pow (vel, 1.5)) : 1.0;
                    t = v.xAmp[(size_t) i] * a1 * hammer (fx) / h1 * velMul;
                    break;
                }
                default: break;
            }
            v.target[(size_t) i] = (float) t;
        }
    }

    /// Lays out the modes of a voice (first strike) and computes everything.
    void setupVoice (Voice& v)
    {
        v.f0 = targetF0 (v);
        v.nStrings = std::min (m->maxStrings, v.f0 < 41.0 ? 1 : (v.f0 < 110.0 ? 2 : 3));
        // Prepared piano: what is stuck in this key's strings (fixed per PIANO #).
        v.prep = 0;
        if (m->extra == Extra::Prepared)
        {
            const float r = 0.5f + 0.5f * keyRand (p.seed, v.key, 40);
            v.prep = r < 0.4f ? 1 : (r < 0.65f ? 2 : (r < 0.88f ? 3 : 0)); // 1 bolt, 2 rubber, 3 screw buzz
        }
        const double B = inharm (v);
        const double fmax = std::min (0.45 * sr, 16000.0);
        int N = 0;
        const int cap = std::min (kMaxPartials, m->maxPartials);
        while (N < cap && v.f0 * modeRatio (m->law, N + 1, B) < fmax) ++N;
        N = std::max (1, N);
        v.nPart = N;
        int o = 0;
        auto add = [&] (int n, int mm, uint8_t k) {
            if (o >= kMaxOsc) return -1;
            v.partN[(size_t) o] = (int16_t) n; v.partM[(size_t) o] = (int16_t) mm; v.kind[(size_t) o] = k;
            v.panOff[(size_t) o] = keyRand (p.seed + 77, v.key * 257 + o, 11);
            return o++;
        };
        for (int n = 1; n <= N; ++n) add (n, 0, 0);
        for (int n = 1; n <= N; ++n) add (n, 0, 1);
        if (v.nStrings == 3)
            for (int n = 1; n <= std::min (N, kThirdString); ++n) add (n, 0, 2);
        if (m->law == Law::String && m->phantom > 0.0 && v.f0 < 700.0)
            for (int n = 1; n <= 8; ++n)
            {
                if (n <= N && v.f0 * (partialRatio (n, B) * 2.0) < fmax) add (n, n, 3);
                if (n + 1 <= N && v.f0 * (partialRatio (n, B) + partialRatio (n + 1, B)) < fmax) add (n, n + 1, 3);
            }
        auto extra = [&] (float ratio, float amp, float decay) {
            if (v.f0 * ratio >= fmax) return;
            const int i = add (1, 0, 4);
            if (i < 0) return;
            v.xRatio[(size_t) i] = ratio; v.xAmp[(size_t) i] = amp; v.xDecay[(size_t) i] = decay;
        };
        if (m->extra == Extra::Tine)
        {
            // The tine's own clamped-bar overtones: the bell-like "ping" of an electric piano's attack.
            extra ((float) modeRatio (Law::ClampedBar, 2, 1.0), 0.55f, 9.0f);
            extra ((float) modeRatio (Law::ClampedBar, 3, 1.0), 0.25f, 18.0f);
        }
        if (v.prep == 1) // bolt between the strings: strong, clangy, inharmonic extra modes
            for (int j = 0; j < 6; ++j)
                extra (1.4f + 9.0f * (0.5f + 0.5f * keyRand (p.seed, v.key * 17 + j, 41)), 0.45f / (1.0f + 0.3f * (float) j), 1.4f);
        if (v.prep == 3) // loose screw: buzzing near-copies of the low overtones
            for (int j = 1; j <= 6; ++j)
            {
                const float c = (9.0f + 16.0f * std::abs (keyRand (p.seed, v.key * 19 + j, 42))) * (j % 2 ? 1.0f : -1.0f);
                extra ((float) (modeRatio (m->law, j, B) * std::pow (2.0, c / 1200.0)), 0.6f / (float) j, 1.0f);
            }
        v.nOsc = o;
        const double xk = std::clamp (std::log2 (v.f0 / 27.5) / 7.25, 0.0, 1.0);
        v.pan = (float) (xk * 2.0 - 1.0) * 0.9f * (float) m->spread;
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
        // Loud hits start sharp (tension modulation) and settle within ~0.1 s (strings only).
        v.glideCents = m->law == Law::String
                         ? 6.0 * std::pow ((double) v.vel, 2.5) * (1.0 + 0.3 * L * rng.gauss()) * (0.4 + 0.6 * std::clamp (1.0 - v.f0 / 2000.0, 0.0, 1.0))
                         : 0.0;
        computeShape (v);
        // Excite: every mode gets its amplitude added in sine phase (starts from zero: no click). A string that
        // is still ringing keeps ringing — the new strike adds to it, like a real re-strike.
        for (int i = 0; i < v.nOsc; ++i)
        {
            v.re[(size_t) i] += v.target[(size_t) i];
            v.applied[(size_t) i] = v.target[(size_t) i];
        }
        v.alive.fill (true);
        // Knock: key bottoming + hammer through the body (a soundboard "thump": the board shapes it).
        const float kv = std::pow (v.vel, 1.7f);
        const float lk = 1.0f + 0.4f * L * rng.gauss();
        const float lvl = (float) (kVoiceLevel * m->level) * p.knock * (float) m->knock * kv * lk;
        addBurst (1.1f * lvl * (0.6f + 0.6f * (float) std::clamp (v.f0 / 1500.0, 0.0, 1.0)), 0.005f,
                  (float) m->knockHz * (0.6f + 0.8f * v.vel), v.pan * 0.5f, false, v.key);
        addBurst (0.25f * lvl * v.vel, 0.0012f, 9000.0f, v.pan, true, v.key + 300); // felt on steel: a tiny tick
    }

    void addBurst (float amp, float decaySec, float lpHz, float pan, bool highPass, int fixedSeed = -1)
    {
        if (amp <= 1e-7f) return;
        if (bursts.size() >= 24) bursts.erase (bursts.begin());
        Burst b;
        b.amp = amp;
        b.decay = (float) std::exp (-1.0 / (decaySec * sr));
        b.lpA = (float) std::exp (-2.0 * kPi * std::min ((double) lpHz, 0.45 * sr) / sr);
        b.pan = pan;
        b.highPass = highPass;
        // Life 0 = identical strikes: the noise is then fixed per key too.
        b.seed = (p.life <= 0.0f && fixedSeed >= 0) ? (uint64_t) fixedSeed * 7919 + 17 : noiseRng.next();
        bursts.push_back (b);
    }

    // ---- control rate -------------------------------------------------------------------------------
    static std::pair<float, float> bodyGains (float body) // equal-power dry / board mix
    {
        const float a = body * (float) kPi * 0.5f;
        return { std::cos (a), std::sin (a) * 1.12f };
    }

    void applyFxParams (bool init)
    {
        static constexpr std::array<double, 8> roomMs { 29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.7, 73.1 };
        const double size = 0.45 + 1.25 * p.room;
        // v0.3: the top of ROOM reaches a long, lush hall (~8 s at 100; the default 45 stays ~1.9 s as before).
        const double t60 = 0.5 + 3.8 * std::pow ((double) p.room, 1.4) + 4.0 * std::pow ((double) p.room, 4.0);
        room.set (roomMs, size, t60, 7500.0 - 3500.0 * p.room, 6.0 + 22.0 * p.room, 0.35 + 0.5 * p.room);
        const float tone = init ? p.tone : toneSm + (p.tone - toneSm) * 0.2f;
        toneSm = tone;
        for (size_t c = 0; c < 2; ++c)
        {
            lowShelf[c].shelf (false, sr, 220.0, -4.5 * tone);
            highShelf[c].shelf (true, sr, 2800.0, 9.0 * tone);
        }
    }

    void updateResonators()
    {
        // Which strings are free to ring: pedal up = only the damperless top, pedal down = all.
        // A key's own sounding voice is its string, so its resonator is kept quiet (no doubled string).
        const float lift = std::clamp ((pedal - 0.2f) / 0.45f, 0.0f, 1.0f);
        const double sF = sustainKnob() * std::min (1.5, m->sustain);
        for (int k = 0; k < kRes; ++k)
        {
            auto& r = res[(size_t) k];
            const double f = tableHz[(size_t) k];
            const int vi = keyVoice[(size_t) k];
            const bool sounding = vi >= 0 && voices[(size_t) vi].active;
            const bool free = f >= 25.0 && f <= 4200.0 && ! sounding;
            float openness = 0.0f;
            if (free) openness = hasDamper (f) ? lift : 1.0f;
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
            const float pos = std::clamp ((p.width < 0 ? -1.0f : 1.0f) * (float) (xk * 2.0 - 1.0) * 0.9f, -1.0f, 1.0f);
            r.panL = std::cos ((pos + 1.0f) * (float) kPi * 0.25f);
            r.panR = std::sin ((pos + 1.0f) * (float) kPi * 0.25f);
        }
    }

    void renderStep (float* outL, float* outR, int n)
    {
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
            if (v.pending)
            {
                if (v.pendingDelay >= n) v.pendingDelay -= n;
                else { v.pending = false; strike (v, v.pendingVel); }
                if (! v.active) continue;
            }
            v.glideCents *= tensionK;
            const double tf = targetF0 (v);
            v.f0 += (tf - v.f0) * glideK;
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

        float sL[kBlock], sR[kBlock];
        for (int s = 0; s < n; ++s)
        {
            float l = 0, r = 0;
            for (int k = 0; k < kLanes; ++k) { l += accL[(size_t) (s * kLanes + k)]; r += accR[(size_t) (s * kLanes + k)]; }
            sL[s] = l; sR[s] = r;
        }

        // Noise bursts (knock, release, pedal) -> the board input.
        float kL[kBlock] {}, kR[kBlock] {};
        for (auto it = bursts.begin(); it != bursts.end();)
        {
            auto& b = *it;
            Rng r (b.seed);
            const float pl = std::cos ((b.pan + 1.0f) * (float) kPi * 0.25f), pr2 = std::sin ((b.pan + 1.0f) * (float) kPi * 0.25f);
            for (int s = 0; s < n; ++s)
            {
                const float x = r.uni();
                b.lp = x + b.lpA * (b.lp - x);
                float y = b.lp;
                if (b.highPass) { const float hp = y - b.hpPrev; b.hpPrev = y; y = hp; }
                y *= b.amp;
                b.amp *= b.decay;
                kL[s] += y * pl; kR[s] += y * pr2;
            }
            b.seed = r.s;
            if (b.amp < 1e-8f) it = bursts.erase (it); else ++it;
        }

        // Sympathetic strings: driven by the strings' sound (+ the pedal's brush), heard via RESONANCE.
        updateResonators();
        float rL[kBlock] {}, rR[kBlock] {};
        {
            float drive[kBlock];
            for (int s = 0; s < n; ++s)
            {
                const float x = 0.5f * (sL[s] + sR[s]) + (resKick > 0 ? resKick * noiseRng.uni() : 0.0f);
                drive[s] = hpRes.process (x) * 0.05f;
                resKick *= 0.9996f; if (resKick < 1e-7f) resKick = 0.0f;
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
                    r.lp = d + 0.2f * (r.lp - d); // gentle loss of highs per round trip
                    buf[r.w] = drive[s] + r.g * r.lp;
                    r.w = (r.w + 1) & mask;
                    rL[s] += d * r.panL; rR[s] += d * r.panR;
                    e += d * d;
                }
                r.energy = e / (float) n;
                if (r.energy < 1e-14f && r.g < 0.5f) { r.on = false; r.energy = 0.0f; }
            }
        }
        const float resGain = 0.25f * std::pow (p.resonance, 1.3f);
        for (int s = 0; s < n; ++s) { sL[s] += resGain * rL[s]; sR[s] += resGain * rR[s]; }

        // Soundboard (BODY): dry strings and the board's response, equal-power mix. Noises always go through it.
        const auto bg = bodyGains (p.body);
        float bIn[2][kBlock], bOut[2][kBlock];
        for (int s = 0; s < n; ++s)
        {
            bodySm.first += (bg.first - bodySm.first) * 0.002f;
            bodySm.second += (bg.second - bodySm.second) * 0.002f;
            bIn[0][s] = bodySm.second * sL[s] + kL[s];
            bIn[1][s] = bodySm.second * sR[s] + kR[s];
            sL[s] *= bodySm.first; sR[s] *= bodySm.first;
        }
        board.process (bIn[0], bIn[1], bOut[0], bOut[1], n);
        for (int s = 0; s < n; ++s) { sL[s] += bOut[0][s] + 0.08f * kL[s]; sR[s] += bOut[1][s] + 0.08f * kR[s]; }

        // Tone (lid), width (mid / side), warmth, compression, room, volume.
        applyFxParams (false);
        const float sideT = 1.7f * std::abs (p.width);
        const float warmT = p.warmth;
        for (int s = 0; s < n; ++s)
        {
            float l = highShelf[0].process (lowShelf[0].process (sL[s]));
            float r = highShelf[1].process (lowShelf[1].process (sR[s]));
            sideSm += (sideT - sideSm) * 0.002f;
            const float mid = 0.5f * (l + r), side = 0.5f * (l - r) * sideSm;
            l = mid + side; r = mid - side;
            warmSm += (warmT - warmSm) * 0.002f;
            if (warmSm > 1e-4f)
            {
                // Tube-style: soft, slightly asymmetric (even harmonics); small-signal gain kept at 1.
                const float d = 1.0f + 7.0f * warmSm, bias = 0.2f * warmSm, tb = std::tanh (bias);
                const float k = 1.0f / (d * (1.0f - tb * tb));
                const float g = 3.0f; // the piano bus sits well below 0 dBFS: push it into the curve
                l = (std::tanh (d * l * g + bias) - tb) * k / g;
                r = (std::tanh (d * r * g + bias) - tb) * k / g;
            }
            sL[s] = l; sR[s] = r;
        }
        comp.process (sL, sR, n, p.comp);
        // MOTION (v0.3): tremolo and chorus on the piano (before the room, like pedals before an amp in a room) ...
        tremoloFx.process (sL, sR, n, p.tremolo);
        chorusFx.process (sL, sR, n, p.chorus);
        const float wet = 0.9f * std::pow (p.reverb, 1.3f);
        const float outG = std::pow (10.0f, p.volumeDb / 20.0f);
        float wL[kBlock] {}, wR[kBlock] {};
        room.process (sL, sR, wL, wR, n, 1.0f);
        for (int s = 0; s < n; ++s)
        {
            sL[s] += wet * wL[s];
            sR[s] += wet * wR[s];
        }
        // ... and the tape last: the whole recording, room included, wobbles.
        tapeFx.process (sL, sR, n, p.tape);
        for (int s = 0; s < n; ++s)
        {
            volSm += (outG - volSm) * 0.003f;
            outL[s] = sL[s] * volSm;
            outR[s] = sR[s] * volSm;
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
                for (int k = 0; k < kLanes; ++k)
                {
                    const float nr = re[k] * cr[k] - im[k] * ci[k];
                    const float ni = re[k] * ci[k] + im[k] * cr[k];
                    re[k] = nr; im[k] = ni;
                    aL[s * kLanes + k] += gl[k] * ni;
                    aR[s * kLanes + k] += gr[k] * ni;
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
    static constexpr double kVoiceLevel = 0.065;
    static constexpr double kPhantom = 0.05;

    double sr = 48000.0;
    EngineParams p;
    const ModelSpec* m = &modelSpec (0);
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

    std::array<Resonator, kRes> res {};
    std::vector<float> resBuf;
    int resLen = 1;
    float resKick = 0.0f;
    Biquad hpRes;

    std::vector<Burst> bursts;
    BoardConvolver board;
    Fdn room;
    Compressor comp;
    TapeWobble tapeFx;
    Chorus chorusFx;
    Tremolo tremoloFx;
    std::array<Biquad, 2> lowShelf, highShelf;
    std::pair<float, float> bodySm { 1.0f, 0.0f };
    float toneSm = 0.0f, volSm = 1.0f, sideSm = 1.0f, warmSm = 0.0f;
};
} // namespace ivory
