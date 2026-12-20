#pragma once
// Ripple — the bowl: pitch-spiral geometry + the 2D water simulation. No audio here (see RippleEngine.h).
//
// COORDINATES: the bowl lives in [-1, 1] x [-1, 1], x right, y UP (math convention; the editor flips y).
//
// PITCH SPIRAL (user's layout, 2026-12-20): one turn per octave, so every C sits on the same ray (straight
// up), pitch rises clockwise; low in the middle, high outside. Radius grows linearly with octaves:
//   oct(f) = log2 (f / C1),  r = rMin + (rMax - rMin) * oct / 9,  angle = 2 pi * oct (clockwise from 12 o'clock).
// C1 (32.7 Hz) sits at r = 0.07, C10 (16.7 kHz) at r = 0.93. Neighbours on the field are therefore the same
// note one octave up / down (0.096 apart radially) and the neighbouring semitones along the arm.
//
// WATER: a damped 2D wave equation on a 160 x 160 grid (explicit leapfrog, 5-point Laplacian):
//   u_next = keep * (u + (1 - sponge) (u - u_prev) + C^2 lap(u) + visc lap(u - u_prev))
// - C = wave speed in cells per step (kept <= 0.5 by sub-stepping, so it is always stable; CFL limit is 0.707).
// - keep = amplitude kept per step (THICKNESS: thin water rings for ~14 s, honey dies in ~0.25 s). It scales the
//   whole new state, not only the velocity: velocity damping alone makes thick water OVERDAMPED, and an
//   overdamped bump just creeps flat for seconds (still audible) instead of dying (found in a test).
// - visc = viscosity: smooths short wavelengths away first, so rings get softer as they travel (thicker =
//   blurrier). "Soft, never rough" (user).
// - The bowl's wall: cells outside the shape are held at 0 (a fixed edge reflects every ring, inverted). Inside
//   the rim a "sponge" band absorbs: VELOCITY damping, ramped in quadratically. (Scaling u itself there acts like a
//   spring pulling the water flat = a cut-off frequency: slow ripples cannot enter and bounce off the sponge like
//   off a wall. Velocity damping absorbs ~-20 dB per bounce; checked in a 1D model first.) WALLS 100 = no sponge (rings bounce around = rippling bowl), WALLS 0 =
//   the sponge swallows the rings (a single whoosh that fades). Shape changes morph the outline over ~0.4 s, so a
//   change on a ringing bowl never clicks.
// - Loudness map E: per cell, u^2 + (velocity / omega)^2, smoothed over ~40 ms. For a ring of the typical
//   wavelength that is the squared AMPLITUDE (does not drop to 0 at every zero crossing), so the sound does not
//   flutter at the ripple rate. The engine reads sqrt(E) along the spiral = "what the rings touch is heard".
#include <juce_graphics/juce_graphics.h> // juce::Point
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace ripple
{
inline constexpr int kG = 160;      // grid cells per side (v0.2: 128 -> 160, finer rings)
inline constexpr float kCellScale = kG / 128.0f; // sizes / speeds were tuned in 128-grid cells
inline constexpr int kS = kG + 2;   // row stride: one cell of permanent zeros all around
inline constexpr float kPi = 3.14159265358979f;

// ============================================================================ geometry
struct Geo
{
    static constexpr double fLo = 32.703195662574829; // C1
    static constexpr double nOct = 9.0;
    static constexpr float rMin = 0.07f, rMax = 0.93f;

    static double octOf (double hz) { return std::log2 (std::max (1.0, hz) / fLo); }
    static float radiusOfOct (double oct) { return (float) std::clamp (rMin + (rMax - rMin) * oct / nOct, 0.0, 0.985); }
    static juce::Point<float> posOfOct (double oct)
    {
        const float r = radiusOfOct (oct);
        const double a = 2.0 * juce::MathConstants<double>::pi * oct;
        return { r * (float) std::sin (a), r * (float) std::cos (a) };
    }
    static juce::Point<float> pos (double hz) { return posOfOct (octOf (hz)); }
    static double noteHz (double midiNote) { return 440.0 * std::pow (2.0, (midiNote - 69.0) / 12.0); }

    /// The spiral frequency nearest to a point (the pitch you hear first when a pebble lands there).
    static double nearestHz (float x, float y)
    {
        const double r = std::hypot (x, y);
        double frac = std::atan2 ((double) x, (double) y) / (2.0 * juce::MathConstants<double>::pi);
        if (frac < 0) frac += 1.0;
        const double octGuess = (r - rMin) / (rMax - rMin) * nOct; // the radius tells the octave roughly
        double best = frac, bestD = 1e9;
        for (int k = -1; k <= 10; ++k)
        {
            const double oct = k + frac;
            const double d = std::abs (oct - octGuess);
            if (d < bestD) { bestD = d; best = oct; }
        }
        return fLo * std::pow (2.0, best);
    }

    /// Field x/y (-1..1) -> fractional grid index (cell i covers x in [i, i+1] * 2/kG - 1; centre at i + 0.5).
    static float toGrid (float v) { return (v + 1.0f) * 0.5f * (float) kG - 0.5f; }
    static float fromGrid (float g) { return (g + 0.5f) / (float) kG * 2.0f - 1.0f; }

    static constexpr int kShapes = 4;
    /// Distance (field units, roughly) from the rim INTO the bowl: > 0 inside, < 0 outside.
    static float inside (int shape, float x, float y)
    {
        const float r = std::hypot (x, y);
        const float phi = std::atan2 (x, y);
        switch (shape)
        {
            case 1: // Square, slightly rounded corners
            {
                const float ax = std::abs (x), ay = std::abs (y), h = 0.86f, rc = 0.10f;
                const float qx = std::max (ax - (h - rc), 0.0f), qy = std::max (ay - (h - rc), 0.0f);
                const float outside = std::hypot (qx, qy) + std::min (std::max (ax - (h - rc), ay - (h - rc)), 0.0f) - rc;
                return -outside;
            }
            case 2: // Flower: five soft petals
                return 0.86f + 0.10f * std::cos (5.0f * phi) - r;
            case 3: // Pond: an irregular blob (fixed, so the same pond every time)
                return 0.86f + 0.06f * std::sin (2.0f * phi + 0.6f) + 0.045f * std::cos (3.0f * phi - 1.1f)
                       + 0.03f * std::sin (5.0f * phi + 2.0f) - r;
            default: // Round
                return 0.965f - r;
        }
    }

    /// Moves a point inward along its ray until it lies `margin` inside the shape (pebbles never land in the wall).
    static juce::Point<float> keepInside (int shape, juce::Point<float> p, float margin = 0.03f)
    {
        for (int i = 0; i < 60 && inside (shape, p.x, p.y) < margin; ++i)
            p *= 0.985f;
        return p;
    }
};

// ============================================================================ water
class Field
{
public:
    struct StepParams
    {
        float c = 0.4f;      // wave speed, cells per step (<= 0.5)
        float keep = 0.999f; // amplitude kept per step
        float visc = 0.02f;  // viscosity per step
        float sponge = 0.0f; // max extra loss per step at the rim (0 = perfect reflection)
        float omega = 0.5f;  // typical ripple angular frequency, radians per step (for the loudness map)
        float eCoef = 0.1f;  // loudness-map smoothing per step
        float morph = 0.02f; // shape outline morph per step
    };

    Field()
    {
        const size_t n = (size_t) kS * kS;
        a.assign (n, 0.0f); b.assign (n, 0.0f); c3.assign (n, 0.0f); e.assign (n, 0.0f);
        dCur.assign (n, -1.0f); dTgt.assign (n, -1.0f); wallMul.assign (n, 0.0f); spongeAmt.assign (n, 0.0f);
        u = a.data(); up = b.data(); un = c3.data();
        setShape (0, true);
    }

    void clear()
    {
        std::fill (a.begin(), a.end(), 0.0f);
        std::fill (b.begin(), b.end(), 0.0f);
        std::fill (c3.begin(), c3.end(), 0.0f);
        std::fill (e.begin(), e.end(), 0.0f);
    }

    void setShape (int s, bool instant = false)
    {
        s = std::clamp (s, 0, Geo::kShapes - 1);
        if (s == shape && ! instant) return;
        shape = s;
        for (int j = 0; j < kG; ++j)
            for (int i = 0; i < kG; ++i)
                dTgt[idx (i, j)] = Geo::inside (s, Geo::fromGrid ((float) i), Geo::fromGrid ((float) j));
        if (instant)
            dCur = dTgt;
        morphing = true;
        if (instant)
            refreshOutline (std::max (0.0f, lastSponge), 1.0f);
    }
    int getShape() const { return shape; }

    /// One time step of the water.
    void step (const StepParams& p)
    {
        // 1. The outline (morphs towards the chosen shape; only while it differs or the sponge changes).
        if (morphing || ! juce::exactlyEqual (p.sponge, lastSponge))
            refreshOutline (p.sponge, p.morph);

        // 2. Leapfrog update into a third buffer (lap(u_prev) needs the old neighbours), then rotate.
        const float c2 = p.c * p.c, keep = p.keep, visc = p.visc;
        const float invW2 = 1.0f / std::max (1.0e-4f, p.omega * p.omega), ec = p.eCoef;
        for (int j = 0; j < kG; ++j)
        {
            const size_t row = idx (0, j);
            float* U = u + row;
            const float* P = up + row;
            float* N = un + row;
            float* E = e.data() + row;
            const float* W = wallMul.data() + row;
            const float* S = spongeAmt.data() + row;
            for (int i = 0; i < kG; ++i)
            {
                const float uc = U[i];
                const float lapU = U[i - 1] + U[i + 1] + U[i - kS] + U[i + kS] - 4.0f * uc;
                const float lapP = P[i - 1] + P[i + 1] + P[i - kS] + P[i + kS] - 4.0f * P[i];
                const float vel = uc - P[i];
                const float nu = (uc + (1.0f - S[i]) * vel + c2 * lapU + visc * (lapU - lapP)) * keep * W[i];
                // Loudness map from the NEW state (velocity over this step).
                const float v2 = (nu - uc) * (nu - uc) * invW2;
                E[i] += (nu * nu + v2 - E[i]) * ec;
                N[i] = nu;
            }
        }
        float* oldPrev = up;
        up = u;
        u = un;
        un = oldPrev;
    }

    /// FREEZE (v0.2): time stands still. The surface does not move; only the loudness map keeps following it (so a
    /// pebble dropped into frozen water is heard as a still, bright spot = a held tone).
    void freezeStep (const StepParams& p)
    {
        const float invW2 = 1.0f / std::max (1.0e-4f, p.omega * p.omega), ec = p.eCoef;
        for (int j = 0; j < kG; ++j)
        {
            const size_t row = idx (0, j);
            const float* U = u + row;
            const float* P = up + row;
            float* E = e.data() + row;
            for (int i = 0; i < kG; ++i)
            {
                const float v = U[i] - P[i];
                E[i] += (U[i] * U[i] + v * v * invW2 - E[i]) * ec;
            }
        }
    }

    /// Adds a soft round splash (sigma in cells): a bump with a shallow moat around it whose volume cancels the
    /// bump's (Gaussian(sigma) - Gaussian(2 sigma) / 4). Zero net volume matters: in 2D a plain bump leaves a wake
    /// that never really ends (the net "water added" lingers in the middle and drains only at the rim), so the
    /// sound would hang on and the rim settings would barely matter (found in a test). Zero volume = a clean ring.
    void addGauss (float x, float y, float amp, float sigma)
    {
        // Separable: exp(-(dx^2+dy^2) k) = exp(-dx^2 k) * exp(-dy^2 k), so 4 short rows of exp() instead of two exp()
        // per cell (v0.2: with 16 stirred notes at full SPEED this was most of the CPU).
        const float gx = Geo::toGrid (x), gy = Geo::toGrid (y);
        const int r = std::min (kMaxR, (int) std::ceil (6.0f * sigma));
        const float inv = 1.0f / (2.0f * sigma * sigma), inv2 = inv * 0.25f;
        const int i0 = std::max (0, (int) gx - r), i1 = std::min (kG - 1, (int) gx + r + 1);
        const int j0 = std::max (0, (int) gy - r), j1 = std::min (kG - 1, (int) gy + r + 1);
        if (i1 < i0 || j1 < j0) return;
        std::array<float, 2 * kMaxR + 4> ax {}, bx {};
        for (int i = i0; i <= i1; ++i)
        {
            const float dx = (float) i - gx;
            ax[(size_t) (i - i0)] = std::exp (-dx * dx * inv);
            bx[(size_t) (i - i0)] = std::exp (-dx * dx * inv2);
        }
        for (int j = j0; j <= j1; ++j)
        {
            const float dy = (float) j - gy;
            const float ay = amp * std::exp (-dy * dy * inv), by = -0.25f * amp * std::exp (-dy * dy * inv2);
            float* U = u + idx (i0, j);
            const float* W = wallMul.data() + idx (i0, j);
            const int n = i1 - i0 + 1;
            for (int i = 0; i < n; ++i)
                U[i] += (ay * ax[(size_t) i] + by * bx[(size_t) i]) * W[i];
        }
    }

    /// A straight wave front (a short line across `dir`) that travels along `dir` (unit vector, field units).
    /// Sets u and the previous state like d'Alembert's travelling solution u(s - c t), so most of it moves one way.
    void addDirected (float x, float y, float dx, float dy, float amp, float sigma, float halfWidthCells, float cStep)
    {
        const float gx = Geo::toGrid (x), gy = Geo::toGrid (y);
        const int r = (int) std::ceil (std::max (4.0f * sigma, halfWidthCells)) + 2;
        const float inv = 1.0f / (2.0f * sigma * sigma);
        for (int j = std::max (0, (int) gy - r); j <= std::min (kG - 1, (int) gy + r + 1); ++j)
            for (int i = std::max (0, (int) gx - r); i <= std::min (kG - 1, (int) gx + r + 1); ++i)
            {
                const float qx = (float) i - gx, qy = (float) j - gy;
                const float s = qx * dx + qy * dy, t = -qx * dy + qy * dx; // along / across
                if (std::abs (t) >= halfWidthCells) continue;
                const float across = std::cos (0.5f * kPi * t / halfWidthCells);
                const float w = across * across;
                const size_t k = idx (i, j);
                // Front profile: (1 - s^2/sigma^2) e^(-s^2 / 2 sigma^2) along the direction (zero net volume, see addGauss).
                const float q = s * s * inv * 2.0f;
                u[k] += amp * w * (1.0f - q) * std::exp (-s * s * inv) * wallMul[k];
                const float sp = s + cStep; // one step earlier the front was behind
                const float qp = sp * sp * inv * 2.0f;
                up[k] += amp * w * (1.0f - qp) * std::exp (-sp * sp * inv) * wallMul[k];
            }
    }

    /// Smoothed loudness (squared amplitude) at a fractional grid position, bilinear.
    float energyAt (float gx, float gy) const
    {
        gx = std::clamp (gx, 0.0f, (float) kG - 1.001f);
        gy = std::clamp (gy, 0.0f, (float) kG - 1.001f);
        const int i = (int) gx, j = (int) gy;
        const float fx = gx - (float) i, fy = gy - (float) j;
        const float* E = e.data() + idx (i, j);
        return (E[0] * (1 - fx) + E[1] * fx) * (1 - fy) + (E[kS] * (1 - fx) + E[kS + 1] * fx) * fy;
    }

    float insideAt (float x, float y) const // current (possibly morphing) outline, field units
    {
        const int i = std::clamp ((int) std::lround (Geo::toGrid (x)), 0, kG - 1), j = std::clamp ((int) std::lround (Geo::toGrid (y)), 0, kG - 1);
        return dCur[idx (i, j)];
    }

    void refreshOutline (float sponge, float morph)
    {
        bool still = false;
        for (int j = 0; j < kG; ++j)
            for (int i = 0; i < kG; ++i)
            {
                const size_t k = idx (i, j);
                float& d = dCur[k];
                const float diff = dTgt[k] - d;
                if (std::abs (diff) > 1.0e-4f) { d += diff * morph + (diff > 0 ? 1.0e-4f : -1.0e-4f); still = true; }
                else d = dTgt[k];
                // Held at zero outside; a 1-cell soft edge so a morphing rim does not chop the wave.
                wallMul[k] = std::clamp (d * (float) kG * 0.5f + 0.5f, 0.0f, 1.0f);
                // Sponge band 0.22 wide (14 cells) inside the rim, ramped in quadratically (a steep sponge reflects).
                const float s = std::clamp (1.0f - d / 0.22f, 0.0f, 1.0f);
                spongeAmt[k] = s * s * sponge;
            }
        morphing = still;
        lastSponge = sponge;
    }

    static size_t idx (int i, int j) { return (size_t) (j + 1) * kS + (size_t) (i + 1); }
    const float* surface() const { return u; }
    const float* energy() const { return e.data(); }
    double spongeSum() const { double s = 0; for (auto v : spongeAmt) s += v; return s; }
    double totalEnergy() const { double s = 0; for (auto v : e) s += v; return s; }

private:
    static constexpr int kMaxR = 72; // 6 sigma of the biggest pebble (SIZE 100: sigma 9.25 cells)
    std::vector<float> a, b, c3, e, dCur, dTgt, wallMul, spongeAmt;
    float* u = nullptr;
    float* up = nullptr;
    float* un = nullptr;
    int shape = -1;
    bool morphing = true;
    float lastSponge = -1.0f;
};
} // namespace ripple
