#pragma once
// Elegy — the physics of one key: string scaling of a concert grand and the HAMMER-STRING COLLISION.
//
// Why simulate the hammer instead of drawing a spectrum? Because what makes a real grand "breathe" with the
// player is that the felt is a NONLINEAR spring (force = K * compression^p, p ~ 2.2 in the bass .. 3.3 in the
// treble): a harder blow compresses the felt further, where it is much stiffer, so the contact gets shorter and
// the tone opens up — continuously, in a way no velocity crossfade does. The contact also interacts with the
// string's own waves (in the treble the hammer is thrown off by the reflected wave, in the bass it stays on
// ~4 ms), and where the hammer hits (~1/8 of the string) notches out some overtones. All of that falls out of
// simulating it: we run the collision against the string's modes at note-on (a few milliseconds of physics,
// ~0.1 ms of CPU), keep the contact FORCE as a signal, and the voice then feeds that force into its modes in real
// time (so the attack has the true shape and timing of the blow).
//
// Model (Chaigne & Askenfelt, JASA 1994; Stulov 1995; Bank, Zambon & Fontana, IEEE TASLP 2010, "A modal-based
// real-time piano synthesizer"): string modes q_n'' + 2 s_n q_n' + w_n^2 q_n = F(t) sin(n pi b) / M_n,
// hammer M_h y'' = -F, F = K max(y - y_s, 0)^p (1 + lambda d/dt(compression)) (Hunt-Crossley felt hysteresis).
// The modes are advanced with an exact complex rotation per step and take the force one step later (as in Bank
// 2010), so there is no delay-free loop and the scheme is stable at any blow strength.
//
// String scaling (speaking lengths, tension, hammer masses) after published data of ~2.7 m concert grands
// (Conklin 1996; Chabassier, Chaigne & Joly, JASA 2013; Askenfelt & Jansson 1990 for contact times: ~4 ms bass,
// ~2 ms middle, <1 ms top at mezzo-forte).
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include "Character.h"

namespace elegy
{
constexpr double kPi = 3.14159265358979323846;

/// Inharmonicity coefficient B of a real grand's string with fundamental f1 (piecewise fit in log B over octaves
/// above A0: ~2.8e-4 at A0, minimum ~1.2e-4 in the low tenor, 3.5e-4 at C4, 1e-2 at C7; Rigaud et al. 2013).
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

/// Octave stretch of a concert tuning (Railsback curve), in cents, at frequency f, for amount 0..1.
inline double stretchCents (double f, double amount)
{
    const double x = std::log2 (std::max (1.0, f) / 440.0);
    return amount * (x > 0.0 ? 3.0 * x * x : -2.2 * x * x);
}

/// Physical description of one key's string(s) and hammer.
struct StringPhys
{
    double f0 = 262.0;   // Hz
    double L = 0.62;     // speaking length, m
    double T = 750.0;    // tension per string, N
    double mu = 0.006;   // linear density, kg/m
    double B = 3.5e-4;   // inharmonicity
    double beta = 0.12;  // strike point (fraction of L)
    int nStrings = 3;
    double Mh = 0.0065;  // hammer mass, kg
    double p = 2.6;      // felt exponent
    double K = 1e9;      // felt stiffness
    double lambda = 0.1; // felt hysteresis, s/m
    double xk = 0.5;     // register 0 (A0) .. 1 (C8)
};

/// Contact time of a power-law spring against a rigid wall, used to choose K from a target contact time:
/// T = 2 dmax / v * I(p+1), dmax = ((p+1) M v^2 / (2K))^(1/(p+1)), I(q) = Gamma(1/q + 1) Gamma(1/2) / Gamma(1/q + 1/2).
inline double stiffnessForContact (double M, double p, double v, double Tc)
{
    const double q = p + 1.0;
    const double I = std::tgamma (1.0 / q + 1.0) * std::sqrt (kPi) / std::tgamma (1.0 / q + 0.5);
    const double dmax = Tc * v / (2.0 * I);
    return q * M * v * v / (2.0 * std::pow (dmax, q));
}

/// Hammer velocity (m/s) for MIDI velocity 0..1 and the DYNAMICS knob 0..1 (pp ~0.26 m/s at the default .. ff ~5.5 m/s).
inline double hammerVelocity (double vel, double dynamics)
{
    const double vmax = 5.5, vmin = vmax * std::pow (10.0, -(0.6 + 1.2 * dynamics));
    return vmin * std::pow (vmax / vmin, std::pow (std::clamp (vel, 0.0, 1.0), 0.85));
}

/// The string + hammer of a key with fundamental f0 (any frequency: microtonal keys get a "virtual" string of
/// exactly that pitch) for a character, stiffness knob (x real) and hardness knob 0..1.
inline StringPhys makeString (double f0, const CharacterSpec& c, double stiffness, double hardness)
{
    StringPhys s;
    s.f0 = std::max (8.0, f0);
    const double x = std::log2 (s.f0 / 27.5);
    s.xk = std::clamp (x / 7.25, 0.0, 1.0);
    // Speaking length: ~2.1 m at A0 (foreshortened bass), 0.62 m at C4, 5.5 cm at C8.
    s.L = s.f0 >= 262.0 ? 0.62 * std::pow (s.f0 / 262.0, -0.88) : 0.62 * std::pow (s.f0 / 262.0, -0.55);
    if (s.f0 < 262.0) s.L *= 1.0 + (c.bassLength - 1.0) * std::clamp ((262.0 - s.f0) / 200.0, 0.0, 1.0);
    s.L = std::clamp (s.L, 0.03, 2.6);
    s.T = 780.0;
    s.mu = s.T / std::pow (2.0 * s.L * s.f0, 2.0);
    // Shorter bass strings are stiffer relative to their pitch (Salon): B grows ~ 1 / L^2 at fixed pitch.
    const double shortB = s.f0 < 262.0 ? std::pow (1.0 / (1.0 + (c.bassLength - 1.0) * std::clamp ((262.0 - s.f0) / 200.0, 0.0, 1.0)), 2.0) : 1.0;
    s.B = realB (s.f0) * stiffness * c.bScale * shortB;
    s.nStrings = s.f0 < 46.0 ? 1 : (s.f0 < 98.0 ? 2 : 3);
    s.beta = std::clamp ((0.122 - 0.05 * s.xk * s.xk) * c.strike, 0.03, 0.4);
    // Hammer: ~10 g in the bass, ~6.5 g middle, ~3.8 g at the top.
    s.Mh = 0.0065 * std::pow (s.f0 / 262.0, -0.2) * c.hammerMass;
    s.p = 2.25 + 1.0 * s.xk;
    s.lambda = 0.08;
    // Contact time at mezzo-forte (2 m/s) against a rigid wall; the string's compliance lengthens it further.
    double tc = 0.0020 * std::pow (s.f0 / 27.5, -0.30) * c.contact; // ~1.9 ms total at C4 mf (Askenfelt & Jansson)
    tc *= std::pow (2.0, (0.5 - hardness) * 1.7); // HAMMER VOICING: needled (soft) .. lacquered (hard)
    tc = std::clamp (tc, 0.00012, 0.012);
    s.K = stiffnessForContact (s.Mh, s.p, 2.0, tc);
    return s;
}

/// Runs the hammer-string collision. Writes the contact force sampled at the audio rate (N, averaged per sample)
/// to `force` (returns the number of samples) and every partial's amplitude after the blow (string displacement,
/// m) to `mag` (partials 1..nPart, index n-1). sigma(n) = decay rate of partial n (1/s).
template <size_t kForce, size_t kMag, typename SigmaFn>
int simulateBlow (const StringPhys& s, double vHammer, double sr, int nPart, SigmaFn sigma, double struckStrings,
                  std::array<float, kForce>& force, std::array<double, kMag>& mag)
{
    constexpr size_t kModes = 256;
    // Modes used for the collision: the audible ones plus some above (they make the string's point impedance
    // right), up to ~20 kHz.
    std::array<std::complex<double>, kModes> z {}, rot {};
    std::array<double, kModes> phi {}, inj {};
    const double Mn = struckStrings * s.mu * s.L * 0.5; // modal mass of the struck strings together
    int N = 0;
    double wMax = 0.0;
    while (N < (int) kModes)
    {
        const double fn = s.f0 * partialRatio (N + 1, s.B);
        if (fn > 20000.0 && N >= nPart) break;
        ++N;
        wMax = 2.0 * kPi * fn;
    }
    // Rough contact time estimate (rigid wall) to choose the step.
    const double tcEst = std::max (1e-4, 0.0020 * std::pow (s.f0 / 27.5, -0.30) * 0.5);
    const int sub = std::clamp ((int) std::ceil ((1.0 / sr) / std::min (tcEst / 120.0, 1.0 / wMax)), 1, 32);
    const double h = 1.0 / (sr * sub);
    for (int n = 1; n <= N; ++n)
    {
        const double w = 2.0 * kPi * s.f0 * partialRatio (n, s.B);
        const double sg = sigma (n);
        rot[(size_t) n - 1] = std::exp (std::complex<double> (-sg * h, w * h));
        phi[(size_t) n - 1] = std::sin (kPi * n * s.beta);
        inj[(size_t) n - 1] = phi[(size_t) n - 1] * h / (Mn * w);
    }
    double yh = 0.0, vh = vHammer, ys = 0.0, ysPrev = 0.0, accF = 0.0;
    int out = 0, sinceContact = 0, step = 0;
    const int maxSteps = (int) std::min ((double) kForce * sub, 0.012 * sr * sub);
    bool touched = false;
    for (; step < maxSteps; ++step)
    {
        const double comp = yh - ys;
        double F = 0.0;
        if (comp > 0.0)
        {
            const double dComp = vh - (ys - ysPrev) / h;
            F = std::max (0.0, s.K * std::pow (comp, s.p) * (1.0 + s.lambda * dComp));
            touched = true;
            sinceContact = 0;
        }
        else
            ++sinceContact;
        vh -= F / s.Mh * h;
        yh += vh * h;
        ysPrev = ys;
        double y = 0.0;
        for (int i = 0; i < N; ++i)
        {
            z[(size_t) i] = rot[(size_t) i] * z[(size_t) i] + inj[(size_t) i] * F;
            y += phi[(size_t) i] * z[(size_t) i].imag();
        }
        ys = y;
        accF += F;
        if ((step + 1) % sub == 0)
        {
            force[(size_t) out++] = (float) (accF / sub);
            accF = 0.0;
            if (out >= (int) kForce) break;
        }
        // Done once the hammer has left and is moving away for ~0.8 ms.
        if (touched && sinceContact > (int) (0.0008 / h) && yh < ys && vh < 0.0) break;
    }
    if (accF > 0.0 && out < (int) kForce) force[(size_t) out++] = (float) (accF / sub);
    for (int n = 1; n <= nPart && n <= (int) kMag; ++n) mag[(size_t) n - 1] = n <= N ? std::abs (z[(size_t) n - 1]) : 0.0;
    return out;
}
} // namespace elegy
