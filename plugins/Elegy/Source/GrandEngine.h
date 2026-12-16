#pragma once
// Elegy — the concert grand. A physically based MODAL piano (after Bank, Zambon & Fontana 2010):
//
//  HAMMER     the felt hammer is simulated against the string at every strike (Hammer.h): velocity changes the
//             tone continuously, the contact force is fed into the strings in real time.
//  STRINGS    every key has 1 (low bass), 2 or 3 strings. Each overtone of each string is a decaying sine
//             ("mode") at the stiff-string frequency n f0 sqrt(1+Bn^2). The 2-3 strings of a key are COUPLED
//             through the bridge (Weinreich, JASA 1977): we solve that coupled system exactly per overtone
//             (eigenvalues of D + c 11^T, see coupledModes) and run its normal modes. That gives the two most
//             important things a concert grand does over time, with no tricks: the PROMPT sound (strings moving
//             together push the bridge hard and lose energy fast) and the long singing AFTERSOUND (the strings
//             drift out of phase, the bridge barely moves, they ring on), plus the gentle beating between them.
//             UNISON sets how far apart the strings are tuned; the una corda pedal hits only 2 of 3 strings, which
//             (as on a real grand) gives a softer, more singing tone. Each string also swings sideways
//             (horizontal polarisation): barely excited, barely damped, it carries the very end of a long note.
//  PHANTOMS   longitudinal string motion: the tension changes with the square of the transverse motion, which
//             adds sum-frequency "phantom partials" and the metallic bass "bite" of a concert grand at forte.
//             Computed live from each voice's own bridge signal (squared, filtered through the longitudinal
//             resonance ~ 5000 m/s / 2L).
//  BOARD      everything reaches the listener through the soundboard (Board.h): each key drives the bridge at
//             its own place (bass end .. treble end), seen by two microphones.
//  BLOOM      with the pedal down every string is free and picks up the others (128 sympathetic strings tuned
//             to the CURRENT tuning); undamped top strings ring along even without pedal.
//  HALL       a lush 16-line hall (Hall.h).
// Everything is live: every parameter reaches held / ringing notes within a few milliseconds (CLAUDE.md rule).
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>
#include "Board.h"
#include "Character.h"
#include "Hall.h"
#include "Hammer.h"

namespace elegy
{
/// All knob values, 0..1 unless noted (the processor converts from the parameters).
struct EngineParams
{
    int character = 0, seed = 1, mic = 0;
    float hardness = 0.5f, dynamics = 0.6f, lid = 0.8f, sustain = 0.5f, unison = 0.3f, stiffness = 1.0f /* x real */;
    float stretch = 0.6f, bloom = 0.45f, damper = 0.5f, hammerNoise = 0.3f, mechanics = 0.25f, life = 0.2f;
    float distance = 0.3f, width = 0.7f;
    float reverb = 0.32f, size = 0.65f, decay = 2.6f /* s */, predelay = 24.0f /* ms */, hallTone = 0.45f, lush = 0.35f, shimmer = 0.0f;
    float volumeDb = 0.0f;
};

struct Rng
{
    uint64_t s = 0x9E3779B97F4A7C15ull;
    explicit Rng (uint64_t seed = 1) { seedWith (seed); }
    void seedWith (uint64_t seed) { s = seed * 0x9E3779B97F4A7C15ull + 0x632BE59BD9B4E019ull; if (s == 0) s = 1; next(); }
    uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
    float uni() { return (float) ((next() >> 40) * (1.0 / 16777216.0)) * 2.0f - 1.0f; } // [-1, 1)
    float gauss() { return (uni() + uni() + uni()) * 0.577f; }
};

/// Deterministic per-key random in [-1, 1] (the instrument's fixed voicing pattern, chosen by INSTRUMENT #).
inline float keyRand (int seed, int key, int salt)
{
    uint64_t h = (uint64_t) (uint32_t) seed * (uint64_t) 0x9E3779B97F4A7C15ull ^ (uint64_t) (uint32_t) (key + 1) * (uint64_t) 0xC2B2AE3D27D4EB4Full
               ^ (uint64_t) (uint32_t) (salt + 7) * (uint64_t) 0x165667B19E3779F9ull;
    h ^= h >> 33; h *= 0xff51afd7ed558ccdull; h ^= h >> 33; h *= 0xc4ceb9fe1a85ec53ull; h ^= h >> 33;
    return (float) ((h >> 40) * (1.0 / 16777216.0)) * 2.0f - 1.0f;
}

/// Normal modes of N (1..3) strings coupled through the bridge, for one overtone. In a frame rotating at the
/// overtone's nominal frequency: string i alone has eigenvalue d_i = j*detune_i - sigma_i; the bridge adds
/// c = -(kr + j ki) times the sum of all strings to each one (A = D + c 11^T). The eigenvalues solve
/// 1 = c sum 1/(lambda - d_i) (a polynomial of degree N, solved by Durand-Kerner); the eigenvectors are
/// v_i = 1/(lambda - d_i). The hammer gives the strings the shares w (sum 1); the bridge hears the sum of the strings.
/// gain_k = (v_k . w)(v_k . 1)/(v_k . v_k) (A is complex symmetric: plain dot products); the gains sum to 1.
inline void coupledModes (int N, const std::complex<double>* d, std::complex<double> c, const double* w,
                          std::complex<double>* lambda, std::complex<double>* gain)
{
    using C = std::complex<double>;
    if (N <= 1) { lambda[0] = d[0] + c; gain[0] = 1.0; return; }
    // Monic polynomial coefficients: P(l) = prod(l - d_i) - c sum_i prod_{j != i}(l - d_j).
    C a[4]; // a[0] l^N + a[1] l^(N-1) + ...
    if (N == 2)
    {
        const C e1 = d[0] + d[1], e2 = d[0] * d[1];
        a[0] = 1.0; a[1] = -(e1 + 2.0 * c); a[2] = e2 + c * e1;
    }
    else
    {
        const C e1 = d[0] + d[1] + d[2], e2 = d[0] * d[1] + d[0] * d[2] + d[1] * d[2], e3 = d[0] * d[1] * d[2];
        a[0] = 1.0; a[1] = -(e1 + 3.0 * c); a[2] = e2 + 2.0 * c * e1; a[3] = -(e3 + c * e2);
    }
    auto P = [&] (C l) { C r = a[0]; for (int i = 1; i <= N; ++i) r = r * l + a[i]; return r; };
    C r[3];
    const double scale = std::abs (c) + std::abs (d[0] - d[N - 1]) + 1e-6;
    for (int i = 0; i < N; ++i) r[i] = d[i] + c + scale * C (0.4, 0.9) * std::pow (C (0.4, 0.9), i) * 0.3;
    for (int it = 0; it < 80; ++it)
    {
        double moved = 0.0;
        for (int i = 0; i < N; ++i)
        {
            C den = 1.0;
            for (int j = 0; j < N; ++j) if (j != i) den *= (r[i] - r[j]);
            if (std::abs (den) < 1e-300) den = 1e-300;
            const C step = P (r[i]) / den;
            r[i] -= step;
            moved = std::max (moved, std::abs (step));
        }
        if (moved < 1e-12 * scale) break;
    }
    for (int k = 0; k < N; ++k)
    {
        C v[3], vw = 0.0, v1 = 0.0, vv = 0.0;
        for (int i = 0; i < N; ++i)
        {
            C den = r[k] - d[i];
            if (std::abs (den) < 1e-12) den = 1e-12;
            v[i] = 1.0 / den;
            vw += v[i] * w[i]; v1 += v[i]; vv += v[i] * v[i];
        }
        lambda[k] = r[k];
        gain[k] = std::abs (vv) > 1e-300 ? vw * v1 / vv : C (0.0);
    }
}

class GrandEngine
{
public:
    static constexpr int kMaxVoices = 64, kSoftVoiceLimit = 48;
    static constexpr int kMaxPartials = 128, kMaxOsc = 224, kLanes = 8, kGroups = kMaxOsc / kLanes;
    static constexpr int kBlock = 32;        // control-rate step in samples
    static constexpr int kRes = 128;         // sympathetic strings, one per MIDI key
    static constexpr int kForce = 2400;      // max contact-force samples (12 ms at 192 kHz)
    static constexpr int kHoriz = 12;        // overtones that get a horizontal-polarisation mode
    static constexpr int kFullUnison = 24;   // overtones that keep all 3 coupled strings (higher: 2)
    static constexpr int kPhantomParts = 32; // overtones that feed the longitudinal (phantom) path

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        voices.assign (kMaxVoices, Voice {});
        keyVoice.fill (-1);
        resLen = 1;
        while (resLen < (int) (sr / 20.0) + 8) resLen <<= 1;
        resBuf.assign ((size_t) (kRes * resLen), 0.0f);
        for (auto& r : res) r = Resonator {};
        hall.prepare (sr);
        bursts.clear();
        bursts.reserve (32);
        hpRes.highpass (sr, 40.0, 0.7);
        noiseRng.seedWith (12345);
        board.prepare ((int) std::ceil (0.65 * sr / TrueStereoConvolver::B) + 2);
        for (int c = 0; c < 4; ++c) buildCalibration (c);
        applyOutputParams (true);
        bendCentsNow = bendCentsTarget;
    }

    TrueStereoConvolver& boardConvolver() { return board; }

    void setParams (const EngineParams& np)
    {
        auto ne = [] (float a, float b) { return std::abs (a - b) > 1e-7f; };
        const bool charChange = np.character != p.character;
        const bool shapeChange = ne (np.hardness, p.hardness) || ne (np.dynamics, p.dynamics) || charChange;
        const bool eigChange = ne (np.sustain, p.sustain) || ne (np.unison, p.unison) || ne (np.stiffness, p.stiffness)
                            || np.seed != p.seed || charChange;
        const bool coefChange = eigChange || ne (np.stretch, p.stretch) || ne (np.damper, p.damper);
        p = np;
        ch = &characterSpec (p.character);
        if (shapeChange) for (auto& v : voices) if (v.active) v.reshape = true;
        if (eigChange) for (auto& v : voices) if (v.active) v.eigDirty = true;
        if (coefChange) coefDirty = true;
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
        if (v.damp > 0.0f) { v.damp = 0.0f; v.coefNow = true; }
        // A real player is never sample-exact: up to ~2 ms late with LIFE (LIFE 0 = exact).
        const int delay = p.life > 0.0f ? (int) (std::abs (rng.uni()) * p.life * 0.002 * sr) : 0;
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
        if (! v.sostenuto && pedal < 0.5f && hasDamper (v.f0))
        {
            // The damper felt settles on the strings: a soft "tuck", far below the note (real: -35..-50 dB).
            const float lvl = (float) kVoiceLevel * p.mechanics * 0.35f * (0.4f + 0.6f * v.vel);
            addBurst (0.22f * lvl, 0.012f, 450.0f + (float) std::min (v.f0, 2000.0) * 0.3f, v.pos, false);
            addBurst (0.05f * lvl, 0.003f, 2500.0f, v.pos, true);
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
            addBurst (0.04f * lvl, 0.07f, 3000.0f, 0.5f, true);  // felt lifting off all strings
            addBurst (0.10f * lvl, 0.02f, 220.0f, 0.3f, false);  // pedal mechanism
            resKick = 0.0006f * (0.3f + p.mechanics);            // the freed strings get brushed: a faint halo
        }
        else if (! isDown && wasDown)
            addBurst (0.08f * lvl, 0.025f, 320.0f, 0.4f, false); // dampers land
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
    void setSoftPedal (bool on) { if (on != softPedal) { softPedal = on; for (auto& v : voices) if (v.active) { v.reshape = true; v.eigDirty = true; } } }
    void setBendCents (double c) { bendCentsTarget = c; }
    void allNotesOff()
    {
        for (auto& v : voices) { v.keyHeld = false; v.sostenuto = false; }
        pedal = 0.0f;
    }

    // ---- info for the UI / tests --------------------------------------------------------------------
    int activeVoices() const { int n = 0; for (auto& v : voices) n += v.active ? 1 : 0; return n; }
    int activeOscillators() const { int n = 0; for (auto& v : voices) if (v.active) n += v.nOsc; return n; }
    double voiceF0 (int key) const { const int vi = keyVoice[(size_t) key]; return vi < 0 ? 0.0 : voices[(size_t) vi].f0; }
    int voiceStrings (int key) const { const int vi = keyVoice[(size_t) key]; return vi < 0 ? 0 : voices[(size_t) vi].phys.nStrings; }
    /// For tests: the contact duration (s) of the last strike on this key (force above 1 % of its peak).
    double lastContactSec (int key) const
    {
        const int vi = keyVoice[(size_t) key];
        if (vi < 0) return 0.0;
        const auto& v = voices[(size_t) vi];
        float pk = 0.0f;
        for (int i = 0; i < v.forceLen; ++i) pk = std::max (pk, v.force[(size_t) i]);
        int a = -1, b = -1;
        for (int i = 0; i < v.forceLen; ++i) if (v.force[(size_t) i] > 0.01f * pk) { if (a < 0) a = i; b = i; }
        return a < 0 ? 0.0 : (b - a + 1) / sr;
    }
    bool hasDamper (double f0) const { return f0 < 1400.0; }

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
        bool active = false, dying = false, keyHeld = false, sostenuto = false, pending = false;
        bool reshape = false, eigDirty = false, coefNow = false, shapeMoving = false;
        int key = 0, pendingDelay = 0, nPart = 0, nOsc = 0;
        float pendingVel = 0.0f, vel = 0.0f;
        double vHammer = 2.0, kMul = 1.0, betaMul = 1.0;
        double f0 = 0.0, f0Coef = -1.0, f0Eig = -1.0, glideCents = 0.0;
        float damp = 0.0f, pos = 0.5f, wB = 0.7f, wT = 0.7f, gain = 1.0f, phAmt = 0.0f, aRef = 1.0f;
        StringPhys phys;
        std::array<double, kMaxPartials> strikeMag {}, ratio {};
        // oscillators (structure of arrays)
        alignas (32) std::array<float, kMaxOsc> re {}, im {}, cr {}, ci {}, gr {}, gi {}, wPh {};
        std::array<double, kMaxOsc> muRe {}, muIm {}, sigD {};
        std::array<float, kMaxOsc> applied {}, target {};
        std::array<int16_t, kMaxOsc> partN {};
        std::array<uint8_t, kMaxOsc> kind {}; // 0 vertical (coupled), 1 horizontal
        std::array<bool, kGroups> alive {};
        // the blow
        std::array<float, kForce> force {};
        int forceLen = 0, forcePos = 0;
        // phantom path filters (biquad states)
        float hp1 = 0, hp2 = 0, hpY1 = 0, hpY2 = 0, bp1 = 0, bp2 = 0, bpY1 = 0, bpY2 = 0;
        std::array<float, 5> hpC {}, bpC {};
    };

    struct Resonator
    {
        int w = 0;
        float lp = 0.0f, g = 0.0f, len = 0.0f, energy = 0.0f, pos = 0.5f;
        bool on = false;
    };

    struct Burst // a short noise burst into the bridge / board (hammer knock, damper, pedal noises)
    {
        float amp = 0, decay = 0, lp = 0, lpA = 0, pos = 0.5f, hpPrev = 0;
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
                v.coefNow = true;
                if (keyVoice[(size_t) v.key] == best) keyVoice[(size_t) v.key] = -1;
                if (freeIdx < 0) freeIdx = best;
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

    // ---- per key physics ----------------------------------------------------------------------------
    double targetF0 (const Voice& v) const
    {
        const double base = tableHz[(size_t) v.key];
        if (base <= 0.0) return v.f0;
        double cents = bendCentsNow + v.glideCents;
        if (! exactKey[(size_t) v.key]) cents += stretchCents (base, p.stretch);
        return base * std::pow (2.0, cents / 1200.0);
    }

    double sustainMul() const { return std::pow (2.0, (p.sustain - 0.5) * 2.6) * ch->sustain; }

    /// Internal (non-bridge) loss of the string at frequency f (1/s, amplitude): air + internal friction.
    double sigmaInternal (double f0, double f) const
    {
        const double a0 = 0.11 * std::pow (std::max (20.0, f0) / 27.5, 0.38);
        return (a0 + 3.2e-7 * ch->hfLoss * f * f) / sustainMul();
    }
    /// Bridge coupling rate for overtone n of this key (1/s), with the instrument's per-overtone irregularity:
    /// the soundboard's admittance is not smooth, so some overtones lose energy faster than their neighbours.
    double couplingRate (const Voice& v, int n, double fn) const
    {
        const double k0 = 0.32 * std::pow (std::max (20.0, v.f0) / 262.0, 0.45) * ch->coupling;
        const double irr = std::exp (0.38 * keyRand (p.seed, v.key * 131 + n, 20));
        return k0 * std::pow (fn / std::max (1.0, v.f0), 0.3) * irr / std::sqrt (sustainMul());
    }

    double unisonSpreadCents (const Voice& v) const
    {
        const double base = 0.08 + 3.2 * (double) p.unison * p.unison;
        return base * ch->unison * (0.55 + 0.45 * std::abs (keyRand (p.seed, v.key, 3)));
    }

    /// Decay rate added by the damper felt (when fully down), for overtone frequency fn.
    double damperSigma (const Voice& v, double fn) const
    {
        const double t60 = std::clamp (0.16 * std::pow (std::max (20.0, v.f0) / 262.0, -0.45) * std::pow (2.0, (0.5 - p.damper) * 4.0), 0.03, 8.0);
        return 6.9078 / t60 * (1.0 + fn / 3000.0);
    }

    double sigmaPartial (const Voice& v, int n) const
    {
        const double fn = v.f0 * partialRatio (n, v.phys.B);
        return sigmaInternal (v.f0, fn) + (double) v.phys.nStrings * couplingRate (v, n, fn) * 0.5;
    }

    /// The level calibration: the energy a reference blow (3 m/s, middle voicing) gives at frequency f0, per
    /// character, sampled over 20 Hz..9 kHz (computed once at prepare).
    void buildCalibration (int c)
    {
        auto& tab = calib[(size_t) c];
        const auto& cs = characterSpec (c);
        for (int i = 0; i < kCal; ++i)
        {
            const double f0 = 20.0 * std::pow (450.0, i / (double) (kCal - 1));
            const StringPhys s = makeString (f0, cs, 1.0, 0.5);
            const int nPart = std::max (1, std::min (kMaxPartials, (int) (16000.0 / f0)));
            const double fmax = std::min (0.45 * sr, 16000.0);
            int N = 0;
            while (N < nPart && f0 * partialRatio (N + 1, s.B) < fmax) ++N;
            N = std::max (1, N);
            simulateBlow (s, 3.0, sr, N, [&] (int) { return 1.0; }, (double) s.nStrings, calForce, calMag);
            double e = 0.0;
            for (int n = 1; n <= N; ++n)
            {
                // displacement -> bridge force; the voice hears all strings of the key (the simulation's modes are
                // the struck strings together), so the calibration counts them too.
                const double outW = s.T * n * kPi / s.L * s.nStrings;
                const double a = calMag[(size_t) n - 1] * outW;
                e += a * a;
            }
            tab[(size_t) i] = std::sqrt (std::max (1e-30, e));
        }
    }
    double calibAt (double f0) const
    {
        const auto& tab = calib[(size_t) p.character];
        const double x = std::clamp (std::log (std::max (1.0, f0) / 20.0) / std::log (450.0) * (kCal - 1), 0.0, (double) kCal - 1.001);
        const int i = (int) x; const double t = x - i;
        return std::exp (std::log (tab[(size_t) i]) * (1.0 - t) + std::log (tab[(size_t) i + 1]) * t);
    }

    /// Lays out a new voice's modes: string physics, which overtones exist, the coupled-string normal modes.
    void setupVoice (Voice& v)
    {
        v.f0 = targetF0 (v);
        v.phys = makeString (v.f0, *ch, p.stiffness, p.hardness);
        const double fmax = std::min (0.45 * sr, 16000.0);
        int N = 0;
        while (N < kMaxPartials && v.f0 * partialRatio (N + 1, v.phys.B) < fmax) ++N;
        v.nPart = std::max (1, N);
        v.pos = (float) v.phys.xk;
        // Between linear (flat for the shared low body modes) and equal-power (flat for the decorrelated highs).
        const float nrm = 1.0f / std::pow ((1.0f - v.pos) * (1.0f - v.pos) + v.pos * v.pos, 0.25f);
        v.wB = (1.0f - v.pos) * nrm;
        v.wT = v.pos * nrm;
        v.damp = 0.0f;
        v.ratio.fill (1.0);
    }

    /// Runs the blow for this voice with the current knobs. Writes the force and the overtone amplitudes.
    void runBlow (Voice& v, std::array<float, kForce>& forceOut, int& forceLen, std::array<double, kMaxPartials>& magOut)
    {
        StringPhys s = makeString (v.f0, *ch, p.stiffness, p.hardness);
        s.K *= v.kMul * (softPedal ? 0.55 : 1.0); // una corda: the hammer's softer, less-used felt meets the strings
        s.beta = std::clamp (s.beta * v.betaMul, 0.03, 0.45);
        const double struck = softPedal && s.nStrings == 3 ? 2.15 : (softPedal && s.nStrings == 2 ? 1.6 : (double) s.nStrings);
        v.vHammer = hammerVelocity (v.vel, p.dynamics);
        forceLen = simulateBlow (s, v.vHammer, sr, v.nPart, [&] (int n) { return sigmaPartial (v, n); }, struck, forceOut, magOut);
        v.phys.K = s.K;
    }

    /// The coupled-string normal modes of every overtone (and the horizontal modes). Rebuilds the oscillator
    /// layout only when `layout` (first strike); otherwise updates the existing modes in place.
    void computeEigen (Voice& v, bool layout)
    {
        using C = std::complex<double>;
        const int Ns = v.phys.nStrings;
        const double spread = unisonSpreadCents (v);
        // The strings' own detune (cents) at the fundamental + how their stiffness differs (grows with n^2).
        double detC[3], dB[3];
        for (int i = 0; i < 3; ++i)
        {
            detC[i] = spread * (i == 0 ? 0.0 : (i == 1 ? 0.6 + 0.4 * keyRand (p.seed, v.key, 31) : -(0.5 + 0.5 * keyRand (p.seed, v.key, 32))));
            dB[i] = 0.02 * keyRand (p.seed, v.key, 33 + i);
        }
        // centre the detune
        double mean = 0.0; for (int i = 0; i < Ns; ++i) mean += detC[i]; mean /= Ns;
        for (int i = 0; i < Ns; ++i) detC[i] -= mean;
        double w[3] = { 1.0, 1.0, 1.0 };
        if (softPedal && Ns == 3) w[2] = 0.15;      // una corda: the third string is barely touched
        if (softPedal && Ns == 2) w[1] = 0.6;
        double ws = 0.0; for (int i = 0; i < Ns; ++i) ws += w[i];
        for (int i = 0; i < Ns; ++i) w[i] /= ws;

        int o = 0;
        for (int n = 1; n <= v.nPart; ++n)
        {
            const double fn = v.f0 * partialRatio (n, v.phys.B);
            const double wn = 2.0 * kPi * fn;
            const double sgInt = sigmaInternal (v.f0, fn);
            const double kr = couplingRate (v, n, fn);
            const double ki = 0.3 * kr * keyRand (p.seed, v.key * 131 + n, 21);
            C d[3], lam[3], g[3];
            for (int i = 0; i < Ns; ++i)
            {
                const double cents = detC[i] + 866.0 * dB[i] * v.phys.B * n * n * 1.0e0;
                d[i] = C (-sgInt * (1.0 + 0.04 * keyRand (p.seed, v.key * 7 + i, 34)), wn * cents * 5.7762e-4);
            }
            coupledModes (Ns, d, C (-kr, -ki), w, lam, g);
            int order[3] = { 0, 1, 2 };
            int keep = n <= kFullUnison ? Ns : std::min (Ns, 2);
            if (keep < Ns) std::sort (order, order + Ns, [&] (int a, int b) { return std::abs (g[a]) > std::abs (g[b]); });
            if (layout)
            {
                for (int q = 0; q < keep && o < kMaxOsc; ++q)
                {
                    const int k = order[q];
                    v.partN[(size_t) o] = (int16_t) n; v.kind[(size_t) o] = 0;
                    v.wPh[(size_t) o] = n <= kPhantomParts ? 1.0f : 0.0f;
                    v.muRe[(size_t) o] = lam[k].real(); v.muIm[(size_t) o] = lam[k].imag();
                    v.sigD[(size_t) o] = damperSigma (v, fn);
                    setInject (v, o, n, g[k]);
                    ++o;
                }
            }
            else
            {
                // Live update: each oscillator carries one normal mode's energy, so the new eigenvalues must go to
                // the oscillators whose old eigenvalues they continue (nearest match), never be shuffled.
                int slots[3], ns = 0;
                while (o < v.nOsc && v.partN[(size_t) o] < n) ++o;
                for (int q = o; q < v.nOsc && v.partN[(size_t) q] == n && ns < 3; ++q)
                    if (v.kind[(size_t) q] == 0) slots[ns++] = q;
                ns = std::min (ns, keep);
                int best[3] = { 0, 1, 2 };
                double bestCost = 1e300;
                int perm[3] = { order[0], order[1], order[2] };
                std::sort (perm, perm + Ns);
                do
                {
                    double cost = 0.0;
                    for (int q = 0; q < ns; ++q) cost += std::abs (lam[perm[q]] - C (v.muRe[(size_t) slots[q]], v.muIm[(size_t) slots[q]]));
                    if (cost < bestCost) { bestCost = cost; for (int q = 0; q < 3; ++q) best[q] = perm[q]; }
                } while (std::next_permutation (perm, perm + Ns));
                for (int q = 0; q < ns; ++q)
                {
                    const int so = slots[q], k = best[q];
                    v.muRe[(size_t) so] = lam[k].real(); v.muIm[(size_t) so] = lam[k].imag();
                    v.sigD[(size_t) so] = damperSigma (v, fn);
                    setInject (v, so, n, g[k]);
                }
            }
            if (n <= kHoriz)
            {
                int so = -1;
                if (layout) { if (o < kMaxOsc) { so = o++; v.partN[(size_t) so] = (int16_t) n; v.kind[(size_t) so] = 1; v.wPh[(size_t) so] = 0.0f; } }
                else
                    for (int q = 0; q < v.nOsc; ++q) if (v.partN[(size_t) q] == n && v.kind[(size_t) q] == 1) { so = q; break; }
                if (so >= 0)
                {
                    // Horizontal swing: ~-18 dB, barely coupled to the bridge, a fraction of a cent off.
                    const double hc = 0.25 * keyRand (p.seed, v.key * 131 + n, 35);
                    v.muRe[(size_t) so] = -(sgInt + 0.12 * Ns * kr);
                    v.muIm[(size_t) so] = wn * hc * 5.7762e-4;
                    v.sigD[(size_t) so] = damperSigma (v, fn);
                    setInject (v, so, n, C (0.12 * (1.0 + 0.5 * keyRand (p.seed, v.key * 131 + n, 36)), 0.0));
                }
            }
            if (layout && o >= kMaxOsc) break;
            if (! layout) while (o < v.nOsc && v.partN[(size_t) o] <= n) ++o;
        }
        if (layout) v.nOsc = o;
        v.f0Eig = v.f0;
        v.eigDirty = false;
        v.coefNow = true;
    }

    /// Injection gain of oscillator o: force (N, per sample) -> bridge-force amplitude, for overtone n.
    void setInject (Voice& v, int o, int n, std::complex<double> g)
    {
        const double fn = v.f0 * partialRatio (n, v.phys.B);
        const double m1 = v.phys.mu * v.phys.L * 0.5;
        const double phi = std::sin (kPi * n * v.phys.beta);
        const double outW = v.phys.T * n * kPi / v.phys.L;
        const double base = phi / (m1 * 2.0 * kPi * fn * sr) * outW * v.gain;
        const auto c = g * base * v.ratio[(size_t) n - 1];
        v.gr[(size_t) o] = (float) c.real();
        v.gi[(size_t) o] = (float) c.imag();
    }

    void computeCoefs (Voice& v)
    {
        const double dyingSig = v.dying ? 6.9078 / 0.015 : 0.0;
        for (int i = 0; i < v.nOsc; ++i)
        {
            const int n = v.partN[(size_t) i];
            const double w = 2.0 * kPi * v.f0 * partialRatio (n, v.phys.B) + v.muIm[(size_t) i];
            const double sig = -v.muRe[(size_t) i] + v.damp * v.sigD[(size_t) i] + dyingSig;
            if (w > kPi * 0.94 * sr || w < 2.0 * kPi * 5.0)
            {
                v.cr[(size_t) i] = 0.0f; v.ci[(size_t) i] = 0.0f;
                continue;
            }
            const double r = std::exp (-sig / sr);
            v.cr[(size_t) i] = (float) (r * std::cos (w / sr));
            v.ci[(size_t) i] = (float) (r * std::sin (w / sr));
        }
        v.f0Coef = v.f0;
        v.coefNow = false;
    }

    void setupPhantom (Voice& v)
    {
        // Longitudinal path: strong in the bass, gone above ~900 Hz. Filters: high-pass at ~1.8 f0 (removes the
        // difference tones and DC of the square) and a resonance at the first longitudinal mode (steel ~5000 m/s,
        // wound bass strings slower).
        const double f0 = v.f0;
        v.phAmt = (float) (0.07 * ch->phantom * std::clamp (1.0 - f0 / 900.0, 0.0, 1.0));
        v.aRef = (float) (kVoiceLevel * targetLevel (f0));
        const double cL = f0 < 110.0 ? 2600.0 : 5000.0;
        const double fL = std::clamp (cL / (2.0 * v.phys.L), 2.5 * f0, 0.4 * sr);
        hpDesign (v.hpC, std::min (0.4 * sr, 1.8 * f0), 0.7);
        bandpass (v.bpC, fL, 14.0);
    }

    void hpDesign (std::array<float, 5>& c, double f, double q) const
    {
        const double w = 2.0 * kPi * f / sr, cs = std::cos (w), al = std::sin (w) / (2.0 * q), a0 = 1.0 + al;
        c = { (float) ((1.0 + cs) * 0.5 / a0), (float) (-(1.0 + cs) / a0), (float) ((1.0 + cs) * 0.5 / a0), (float) (-2.0 * cs / a0), (float) ((1.0 - al) / a0) };
    }
    void bandpass (std::array<float, 5>& c, double f, double q) const
    {
        const double w = 2.0 * kPi * f / sr, cs = std::cos (w), al = std::sin (w) / (2.0 * q), a0 = 1.0 + al;
        c = { (float) (al / a0), 0.0f, (float) (-al / a0), (float) (-2.0 * cs / a0), (float) ((1.0 - al) / a0) };
    }

    static double targetLevel (double f0)
    {
        // Balance over the keyboard at equal velocity. The top octaves ring only briefly, so they get a small lift
        // (up to ~+2 dB net at C8) that keeps melodies up there singing instead of thinning out.
        return std::pow (std::max (1.0, f0 / 800.0), 0.3) / std::sqrt (1.0 + std::pow (f0 / 5000.0, 2.0));
    }

    void strike (Voice& v, float velocity)
    {
        const bool fresh = ! v.active;
        v.active = true;
        v.dying = false;
        const float L = p.life;
        v.vel = std::clamp (velocity * (1.0f + L * 0.05f * rng.gauss()), 0.01f, 1.0f);
        v.kMul = std::pow (2.0, (double) L * 0.25 * rng.gauss());
        v.betaMul = 1.0 + L * 0.04 * rng.gauss();
        if (fresh) setupVoice (v);
        runBlow (v, v.force, v.forceLen, v.strikeMag);
        v.forcePos = 0;
        // Level: calibrated per frequency so a reference blow gives the same loudness over the keyboard; the blow
        // itself makes soft notes soft and loud notes loud (and brighter).
        // VOICING to the body (what a technician does with the hammers): the body's power, weighted over this
        // note's own overtones as this blow excites them, compared with the body's mean; 90 % compensated.
        double eAll = 0.0, eBody = 0.0;
        for (int n = 1; n <= v.nPart; ++n)
        {
            const double a = v.strikeMag[(size_t) n - 1] * n;
            const double fn = v.f0 * partialRatio (n, v.phys.B);
            eAll += a * a;
            eBody += a * a * board.relPower (fn, v.wB, v.wT);
        }
        const double voiceDb = std::clamp (-9.0 * std::log10 (std::max (1e-6, eBody / std::max (1e-30, eAll))), -11.0, 11.0);
        v.gain = (float) (kVoiceLevel * targetLevel (v.f0) * ch->level / calibAt (v.f0)
                          * std::pow (10.0, (voiceDb + 0.6 * keyRand (p.seed, v.key, 8)) / 20.0));
        v.ratio.fill (1.0);
        // Loud hits start a little sharp (tension rises with amplitude) and settle within ~0.1 s.
        v.glideCents = 3.5 * std::pow ((double) v.vel, 2.5) * (0.3 + 0.7 * std::clamp (1.0 - v.f0 / 1500.0, 0.0, 1.0));
        if (fresh)
        {
            computeEigen (v, true);
            setupPhantom (v);
            for (int i = 0; i < v.nOsc; ++i) { v.re[(size_t) i] = 0.0f; v.im[(size_t) i] = 0.0f; }
        }
        else
            computeEigen (v, false);
        for (int i = 0; i < v.nOsc; ++i) { v.applied[(size_t) i] = 1.0f; v.target[(size_t) i] = 1.0f; }
        v.shapeMoving = false;
        v.reshape = false;
        computeCoefs (v);
        v.alive.fill (true);
        // Hammer / key noise: the key hitting the keybed and the action's thump, through the bridge into the board.
        const float kv = std::pow (v.vel, 1.8f);
        const float lvl = (float) kVoiceLevel * p.hammerNoise * (float) ch->knock * kv * (1.0f + 0.3f * L * rng.gauss());
        addBurst (0.9f * lvl * (0.5f + 0.7f * (float) v.phys.xk), 0.006f, 180.0f + 500.0f * v.vel, v.pos, false, v.key);
        addBurst (0.12f * lvl * v.vel, 0.0012f, 7000.0f, v.pos, true, v.key + 300);
    }

    /// Live HAMMER VOICING / DYNAMICS changes on a ringing note: re-run the blow with the new knobs and move every
    /// overtone towards the level the new blow would have given it.
    void reshapeVoice (Voice& v)
    {
        runBlow (v, scratchForce, scratchLen, scratchMag);
        for (int n = 1; n <= v.nPart; ++n)
        {
            const double a = v.strikeMag[(size_t) n - 1];
            v.ratio[(size_t) n - 1] = a > 1e-30 ? std::clamp (scratchMag[(size_t) n - 1] / a, 0.0, 30.0) : 1.0;
        }
        for (int i = 0; i < v.nOsc; ++i) v.target[(size_t) i] = (float) v.ratio[(size_t) v.partN[(size_t) i] - 1];
        v.shapeMoving = true;
        v.reshape = false;
    }

    void addBurst (float amp, float decaySec, float lpHz, float pos, bool highPass, int fixedSeed = -1)
    {
        if (amp <= 1e-7f) return;
        if (bursts.size() >= 24) bursts.erase (bursts.begin());
        Burst b;
        b.amp = amp;
        b.decay = (float) std::exp (-1.0 / (decaySec * sr));
        b.lpA = (float) std::exp (-2.0 * kPi * std::min ((double) lpHz, 0.45 * sr) / sr);
        b.pos = pos;
        b.highPass = highPass;
        b.seed = (p.life <= 0.0f && fixedSeed >= 0) ? (uint64_t) fixedSeed * 7919 + 17 : noiseRng.next();
        bursts.push_back (b);
    }

    // ---- control rate -------------------------------------------------------------------------------
    void applyOutputParams (bool init)
    {
        HallParams hp;
        hp.size = p.size; hp.decay = p.decay; hp.predelayMs = p.predelay * (1.0f - 0.4f * p.distance);
        hp.tone = p.hallTone; hp.lush = p.lush; hp.shimmer = p.shimmer;
        hall.setParams (hp);
        const float k = init ? 1.0f : 0.15f;
        lidSm += (p.lid - lidSm) * k;
        distSm += (p.distance - distSm) * k;
        for (size_t c = 0; c < 2; ++c)
        {
            // LID: closed = veiled highs and a little boom, full stick = open, brilliant.
            lidHigh[c].shelf (true, sr, 2400.0, -8.0 + 10.0 * lidSm);
            lidLow[c].shelf (false, sr, 220.0, 1.5 * (1.0f - lidSm));
            // DISTANCE: air absorbs the highs.
            air[c].shelf (true, sr, 5500.0, -7.0 * distSm);
        }
    }

    void updateResonators()
    {
        const float lift = std::clamp ((pedal - 0.2f) / 0.45f, 0.0f, 1.0f);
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
            // T60 of a free string picking up the others: long (it is a real, undamped string).
            const double t60u = 0.6 * 6.9 / sigmaInternal (f, f);
            const double t60 = openness > 0.0f ? 0.06 + (std::min (t60u, 40.0) - 0.06) * openness * openness : 0.06;
            r.g = (float) std::pow (10.0, -3.0 * len / (sr * t60));
            r.len = (float) len;
            r.pos = (float) std::clamp (std::log2 (f / 27.5) / 7.25, 0.0, 1.0);
        }
    }

    void renderStep (float* outL, float* outR, int n)
    {
        bendCentsNow += (bendCentsTarget - bendCentsNow) * (1.0 - std::exp (-(double) n / (0.006 * sr)));
        const double glideK = 1.0 - std::exp (-(double) n / (0.018 * sr));
        const double tensionK = std::exp (-(double) n / (0.08 * sr));
        const float dampK = (float) (1.0 - std::exp (-(double) n / (0.012 * sr)));
        const float lift = std::clamp ((pedal - 0.2f) / 0.45f, 0.0f, 1.0f);

        float busB[kBlock] {}, busT[kBlock] {};
        int heavyBudget = 3; // eigen / blow recomputations per step (spreads knob changes over blocks)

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
            const float dt = (v.keyHeld || v.sostenuto) ? 0.0f : std::pow (1.0f - lift, 2.5f) * (hasDamper (v.f0) ? 1.0f : 0.0f);
            const bool dampMoving = std::abs (dt - v.damp) > 1e-4f;
            v.damp += (dt - v.damp) * dampK;
            if (! dampMoving) v.damp = dt;
            if (std::abs (v.f0 - v.f0Eig) > 0.03 * v.f0Eig) v.eigDirty = true;
            if (v.eigDirty && heavyBudget > 0) { --heavyBudget; v.phys = makeString (v.f0, *ch, p.stiffness, p.hardness); computeEigen (v, false); }
            if (v.reshape && heavyBudget > 0) { --heavyBudget; reshapeVoice (v); }
            const bool pitchMoving = std::abs (v.f0 - v.f0Coef) > v.f0 * 2e-7;
            if (pitchMoving || dampMoving || coefDirty || v.dying || v.coefNow)
            {
                if (coefDirty) for (int i = 0; i < v.nOsc; ++i) v.sigD[(size_t) i] = damperSigma (v, v.f0 * partialRatio (v.partN[(size_t) i], v.phys.B));
                computeCoefs (v);
            }
            if (v.shapeMoving)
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
            float vo[kBlock], vp[kBlock];
            renderVoice (v, n, vo, vp);
            // Phantom partials: the square of the bridge signal (tension modulation), filtered.
            if (v.phAmt > 0.0f)
            {
                const float k = v.phAmt / std::max (1e-9f, v.aRef);
                for (int s = 0; s < n; ++s)
                {
                    const float x = vp[s] * vp[s] * k;
                    const auto& h = v.hpC;
                    const float y = h[0] * x + h[1] * v.hp1 + h[2] * v.hp2 - h[3] * v.hpY1 - h[4] * v.hpY2;
                    v.hp2 = v.hp1; v.hp1 = x; v.hpY2 = v.hpY1; v.hpY1 = y;
                    const auto& b = v.bpC;
                    const float z = b[0] * y + b[2] * v.bp2 - b[3] * v.bpY1 - b[4] * v.bpY2;
                    v.bp2 = v.bp1; v.bp1 = y; v.bpY2 = v.bpY1; v.bpY1 = z;
                    vo[s] += y + 2.5f * z;
                }
            }
            for (int s = 0; s < n; ++s) { busB[s] += v.wB * vo[s]; busT[s] += v.wT * vo[s]; }
        }
        coefDirty = false;

        // Noise bursts -> the bridge.
        for (auto it = bursts.begin(); it != bursts.end();)
        {
            auto& b = *it;
            Rng r (b.seed);
            const float gb = std::cos (b.pos * (float) kPi * 0.5f), gt = std::sin (b.pos * (float) kPi * 0.5f);
            for (int s = 0; s < n; ++s)
            {
                const float x = r.uni();
                b.lp = x + b.lpA * (b.lp - x);
                float y = b.lp;
                if (b.highPass) { const float hp = y - b.hpPrev; b.hpPrev = y; y = hp; }
                y *= b.amp;
                b.amp *= b.decay;
                busB[s] += y * gb; busT[s] += y * gt;
            }
            b.seed = r.s;
            if (b.amp < 1e-8f) it = bursts.erase (it); else ++it;
        }

        // BLOOM: sympathetic strings, driven by the bridge (+ the pedal's brush).
        updateResonators();
        {
            float drive[kBlock];
            for (int s = 0; s < n; ++s)
            {
                const float x = busB[s] + busT[s] + (resKick > 0 ? resKick * noiseRng.uni() : 0.0f);
                drive[s] = hpRes.process (x) * 0.05f;
                resKick *= 0.9996f; if (resKick < 1e-7f) resKick = 0.0f;
            }
            const float resGain = 0.3f * std::pow (p.bloom, 1.3f);
            for (int k = 0; k < kRes; ++k)
            {
                auto& r = res[(size_t) k];
                if (! r.on) continue;
                float* buf = resBuf.data() + (size_t) k * (size_t) resLen;
                const int mask = resLen - 1;
                const float len = r.len;
                const int li = (int) len; const float fr = len - (float) li;
                const float gb = resGain * std::cos (r.pos * (float) kPi * 0.5f), gt = resGain * std::sin (r.pos * (float) kPi * 0.5f);
                float e = 0.0f;
                for (int s = 0; s < n; ++s)
                {
                    const int i0 = (r.w - li) & mask, i1 = (r.w - li - 1) & mask;
                    const float d = buf[i0] + fr * (buf[i1] - buf[i0]);
                    r.lp = d + 0.2f * (r.lp - d);
                    buf[r.w] = drive[s] + r.g * r.lp;
                    r.w = (r.w + 1) & mask;
                    busB[s] += d * gb; busT[s] += d * gt;
                    e += d * d;
                }
                r.energy = e / (float) n;
                if (r.energy < 1e-14f && r.g < 0.5f) { r.on = false; r.energy = 0.0f; }
            }
        }

        // SOUNDBOARD + microphones.
        float sL[kBlock], sR[kBlock];
        board.process (busB, busT, sL, sR, n);

        // Lid, distance, width.
        applyOutputParams (false);
        const float sideT = p.width / 0.7f;
        for (int s = 0; s < n; ++s)
        {
            float l = air[0].process (lidHigh[0].process (lidLow[0].process (sL[s])));
            float r = air[1].process (lidHigh[1].process (lidLow[1].process (sR[s])));
            sideSm += (sideT - sideSm) * 0.002f;
            const float mid = 0.5f * (l + r), side = 0.5f * (l - r) * sideSm;
            sL[s] = mid + side; sR[s] = mid - side;
        }
        // HALL.
        float wL[kBlock], wR[kBlock];
        hall.process (sL, sR, wL, wR, n);
        const float wetT = 1.15f * std::pow (p.reverb, 1.2f) * (0.75f + 0.6f * p.distance);
        const float dryT = 1.0f - 0.3f * p.distance;
        const float outG = std::pow (10.0f, p.volumeDb / 20.0f);
        for (int s = 0; s < n; ++s)
        {
            wetSm += (wetT - wetSm) * 0.003f;
            drySm += (dryT - drySm) * 0.003f;
            volSm += (outG - volSm) * 0.003f;
            outL[s] = (drySm * sL[s] + wetSm * wL[s]) * volSm;
            outR[s] = (drySm * sR[s] + wetSm * wR[s]) * volSm;
        }
    }

    /// Advances all modes of a voice by n samples: vo = bridge signal, vp = phantom feed (low overtones).
    void renderVoice (Voice& v, int n, float* vo, float* vp)
    {
        alignas (32) float aO[kBlock * kLanes], aP[kBlock * kLanes];
        std::fill (aO, aO + n * kLanes, 0.0f);
        std::fill (aP, aP + n * kLanes, 0.0f);
        // The blow's force for these samples (zero once it is over).
        float F[kBlock];
        const bool hit = v.forcePos < v.forceLen;
        for (int s = 0; s < n; ++s)
        {
            const int i = v.forcePos + s;
            F[s] = i < v.forceLen ? v.force[(size_t) i] : 0.0f;
        }
        if (hit) v.forcePos += n;
        bool any = false;
        for (int g = 0; g < kGroups; ++g)
        {
            const int base = g * kLanes;
            if (base >= v.nOsc) break;
            if (! v.alive[(size_t) g] && ! hit) continue;
            alignas (32) float re[kLanes], im[kLanes], cr[kLanes], ci[kLanes], gr[kLanes], gi[kLanes], wp[kLanes];
            for (int k = 0; k < kLanes; ++k)
            {
                const bool inUse = base + k < v.nOsc;
                const size_t o = (size_t) (base + k);
                re[k] = inUse ? v.re[o] : 0.0f; im[k] = inUse ? v.im[o] : 0.0f;
                cr[k] = inUse ? v.cr[o] : 0.0f; ci[k] = inUse ? v.ci[o] : 0.0f;
                gr[k] = inUse ? v.gr[o] * v.applied[o] : 0.0f; gi[k] = inUse ? v.gi[o] * v.applied[o] : 0.0f;
                wp[k] = inUse ? v.wPh[o] : 0.0f;
            }
            if (hit)
            {
                for (int s = 0; s < n; ++s)
                    for (int k = 0; k < kLanes; ++k)
                    {
                        const float nr = re[k] * cr[k] - im[k] * ci[k] + gr[k] * F[s];
                        const float ni = re[k] * ci[k] + im[k] * cr[k] + gi[k] * F[s];
                        re[k] = nr; im[k] = ni;
                        aO[s * kLanes + k] += ni;
                        aP[s * kLanes + k] += wp[k] * ni;
                    }
            }
            else
            {
                for (int s = 0; s < n; ++s)
                    for (int k = 0; k < kLanes; ++k)
                    {
                        const float nr = re[k] * cr[k] - im[k] * ci[k];
                        const float ni = re[k] * ci[k] + im[k] * cr[k];
                        re[k] = nr; im[k] = ni;
                        aO[s * kLanes + k] += ni;
                        aP[s * kLanes + k] += wp[k] * ni;
                    }
            }
            float mx = 0.0f;
            for (int k = 0; k < kLanes && base + k < v.nOsc; ++k)
            {
                v.re[(size_t) (base + k)] = re[k];
                v.im[(size_t) (base + k)] = im[k];
                mx = std::max (mx, re[k] * re[k] + im[k] * im[k]);
            }
            // A group whose modes are all below ~-110 dB is switched off (saves CPU; high overtones die first).
            if (mx < 1e-11f && ! hit)
            {
                v.alive[(size_t) g] = false;
                for (int k = 0; k < kLanes && base + k < v.nOsc; ++k) { v.re[(size_t) (base + k)] = 0.0f; v.im[(size_t) (base + k)] = 0.0f; }
            }
            else { v.alive[(size_t) g] = true; any = true; }
        }
        for (int s = 0; s < n; ++s)
        {
            float o = 0, ph = 0;
            for (int k = 0; k < kLanes; ++k) { o += aO[s * kLanes + k]; ph += aP[s * kLanes + k]; }
            vo[s] = o; vp[s] = ph;
        }
        if (! any && ! v.pending && ! hit)
        {
            v.active = false;
            if (keyVoice[(size_t) v.key] >= 0 && &voices[(size_t) keyVoice[(size_t) v.key]] == &v) keyVoice[(size_t) v.key] = -1;
        }
    }

    // ---- small filters ------------------------------------------------------------------------------
    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        float process (float x) { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
        void set (double B0, double B1, double B2, double A0, double A1, double A2)
        {
            b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0); a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
        }
        void highpass (double sr, double f, double q)
        {
            const double w = 2.0 * kPi * f / sr, cs = std::cos (w), al = std::sin (w) / (2.0 * q);
            set ((1 + cs) / 2, -(1 + cs), (1 + cs) / 2, 1 + al, -2 * cs, 1 - al);
        }
        void shelf (bool high, double sr, double f, double db)
        {
            const double A = std::pow (10.0, db / 40.0), w = 2.0 * kPi * f / sr, cs = std::cos (w), sn = std::sin (w);
            const double al = sn / 2.0 * std::sqrt (2.0), sq = 2.0 * std::sqrt (A) * al;
            if (high)
                set (A * ((A + 1) + (A - 1) * cs + sq), -2 * A * ((A - 1) + (A + 1) * cs), A * ((A + 1) + (A - 1) * cs - sq),
                     (A + 1) - (A - 1) * cs + sq, 2 * ((A - 1) - (A + 1) * cs), (A + 1) - (A - 1) * cs - sq);
            else
                set (A * ((A + 1) - (A - 1) * cs + sq), 2 * A * ((A - 1) - (A + 1) * cs), A * ((A + 1) - (A - 1) * cs - sq),
                     (A + 1) + (A - 1) * cs + sq, -2 * ((A - 1) + (A + 1) * cs), (A + 1) + (A - 1) * cs - sq);
        }
    };

    // ---- members ------------------------------------------------------------------------------------
    static constexpr double kVoiceLevel = 0.027;
    static constexpr int kCal = 48;

    double sr = 48000.0;
    EngineParams p;
    const CharacterSpec* ch = &characterSpec (0);
    std::vector<Voice> voices;
    std::array<int, 128> keyVoice {};
    std::array<double, 128> tableHz {};
    std::array<bool, 128> exactKey {};
    Rng rng { 2024 }, noiseRng { 99 };
    bool coefDirty = true;
    float pedal = 0.0f;
    bool sostenutoOn = false, softPedal = false;
    double bendCentsNow = 0.0, bendCentsTarget = 0.0;

    std::array<std::array<double, kCal>, 4> calib {};
    std::array<float, kForce> calForce {}, scratchForce {};
    std::array<double, kMaxPartials> calMag {}, scratchMag {};
    int scratchLen = 0;

    std::array<Resonator, kRes> res {};
    std::vector<float> resBuf;
    int resLen = 1;
    float resKick = 0.0f;
    Biquad hpRes;

    std::vector<Burst> bursts;
    TrueStereoConvolver board;
    Hall hall;
    std::array<Biquad, 2> lidHigh, lidLow, air;
    float lidSm = 0.8f, distSm = 0.3f, sideSm = 1.0f, wetSm = 0.0f, drySm = 1.0f, volSm = 1.0f;
};
} // namespace elegy
