#pragma once
// Ivory — the PIANO TYPES (v0.2, user: "I'd like multiple types of pianos inside").
//
// A model is not a sample set: it is a set of PHYSICAL settings for the same engine — what vibrates (a stiff
// string, a free bar, a clamped rod/tine), how stiff it is, how many strings per key and how far apart they are
// tuned, how long it rings and how fast its highs die, how hard / big the hammer is, where it strikes, which keys
// have dampers, how big and resonant the body is (this drives the generated soundboard impulse response, Board.h),
// and the noises. Every knob works ON TOP of the model (knobs are relative), so every knob still does something on
// every model. The order of the list is saved in projects: only append.
//
// Sources: bar overtones (free-free 1 : 2.756 : 5.404 : 8.933, clamped-free 1 : 6.267 : 17.55 : 34.39 —
// Fletcher & Rossing, "The Physics of Musical Instruments", ch. 2; UConn notes on bars); Rhodes = clamped tine +
// tonebar, pickup adds harmonics growing with amplitude (Shear 2011, Sonderbo thesis); soundboard modal density
// ~0.05 modes/Hz, loss factor ~2 %, plate below ~1.1 kHz (Ege, Boutillon, Rébillat 2013); upright vs grand:
// shorter strings => higher inharmonicity, boxier body, shorter sustain.
#include <juce_core/juce_core.h>
#include <array>
#include <cmath>

namespace ivory
{
enum class Law { String, FreeBar, ClampedBar, Tine };
enum class Extra { None, Tine, Prepared };

struct ModelSpec
{
    const char* name;
    Law law;
    Extra extra;
    double bScale;        // string stiffness x real grand (strings only)
    double sustain;       // aftersound T60 x grand
    double hfLoss;        // high-partial loss x grand
    double promptRatio;   // how much faster the prompt sound dies than the aftersound
    double alpha;         // share of the aftersound (string coupling); bars ~ 1 (no two-stage decay)
    double unison;        // unison detune x grand
    int maxStrings;       // strings per key in the mid range (1..3)
    double contact;       // hammer contact time x grand (bigger = softer, darker)
    double slope;         // extra hammer spectrum slope (+ = darker top)
    double velBright;     // how strongly velocity opens the tone (1 = grand)
    double strike;        // strike point (fraction of the string at STRIKE 50)
    double radiationHz;   // body radiates poorly below this
    double knock;         // knock level x grand
    double knockHz;       // knock colour (low-pass of the thump)
    double damperHz;      // keys above this have no dampers (0 = no dampers at all)
    double damperTime;    // damper speed: T60 x grand
    double dynRange;      // velocity range x grand
    double spread;        // stereo spread by register
    double phantom;       // phantom partial amount x grand
    double releaseNoise;  // key-release noise x grand
    double level;         // loudness calibration
    int maxPartials;
    // soundboard / body (Board.h synthesises a stereo impulse response from these)
    double boardLowHz;    // main body resonance region
    double boardLoss;     // loss factor (bigger = shorter, drier body)
    double boardTiltDb;   // dB per octave above 500 Hz (negative = darker body)
    double boardLenSec;   // impulse response length
    double boardBox;      // 0..1: one dominant "box" resonance (small cabinets, resonator tubes)
};

// clang-format off
inline const std::array<ModelSpec, 10>& models()
{
    static const std::array<ModelSpec, 10> m { {
        // name              law               extra           bSc  sust  hfL  prR  alpha unis  str cont slope velB strike radHz knock knHz  dampHz dampT dyn  sprd phan relN level  maxP  bLow bLoss tilt  len  box
        { "Concert Grand",   Law::String,      Extra::None,     1.0, 1.0,  1.0, 4.0, 0.17, 1.0,  3, 1.0, 0.0, 1.0, 0.125, 85,  1.0,  900, 1400, 1.0, 1.0, 1.0, 1.0, 1.0, 1.00, 64,  90, 1.0, -1.0, 0.34, 0.0 },
        { "Studio Upright",  Law::String,      Extra::None,     1.8, 0.65, 1.3, 3.5, 0.20, 1.3,  3, 0.9, 0.1, 1.1, 0.120, 115, 1.3, 1200, 1300, 0.8, 0.9, 0.7, 0.8, 1.2, 1.05, 64, 160, 1.4, -1.5, 0.26, 0.25 },
        { "Felt Piano",      Law::String,      Extra::None,     1.8, 0.55, 2.2, 3.0, 0.22, 1.1,  3, 3.2, 0.9, 0.5, 0.120, 115, 0.6,  450, 1300, 1.3, 0.7, 0.6, 0.3, 2.0, 1.00, 48, 150, 1.6, -4.0, 0.26, 0.3 },
        { "Honky-Tonk",      Law::String,      Extra::None,     2.0, 0.6,  1.2, 3.0, 0.24, 5.5,  3, 0.75,0.0, 1.2, 0.110, 115, 1.4, 1400, 1300, 0.7, 0.9, 0.7, 1.0, 1.4, 1.00, 64, 170, 1.5, -0.5, 0.24, 0.35 },
        { "Tine Electric",   Law::Tine,        Extra::Tine,     0.0, 0.42, 4.0, 1.6, 0.90, 0.12, 1, 1.1, 0.6, 1.8, 0.125, 60,  0.25, 700,  1e9, 0.5, 0.8, 0.5, 0.0, 0.6, 0.75, 12, 220, 2.2, -3.0, 0.10, 0.6 },
        { "Toy Piano",       Law::ClampedBar,  Extra::None,     0.0, 0.07, 2.5, 1.4, 0.95, 0.1,  1, 0.55,-0.2,1.2, 0.180, 380, 1.8, 2500, 0.0, 1.0, 0.7, 0.6, 0.0, 1.0, 2.20,  6, 650, 2.6,  1.0, 0.12, 0.8 },
        { "Celesta",         Law::FreeBar,     Extra::None,     0.0, 0.16, 1.6, 1.5, 0.92, 0.12, 1, 0.9, 0.2, 0.9, 0.220, 200, 0.7, 1800, 1e9, 1.2, 0.8, 0.8, 0.0, 0.8, 2.40,  8, 420, 1.2,  0.0, 0.30, 0.7 },
        { "Prepared Piano",  Law::String,      Extra::Prepared, 1.2, 0.8,  1.2, 4.0, 0.18, 1.5,  3, 0.9, 0.0, 1.1, 0.125, 85,  1.3, 1000, 1400, 1.0, 1.0, 1.0, 1.4, 1.2, 1.00, 48,  90, 1.0, -1.0, 0.34, 0.0 },
        { "Glass Piano",     Law::FreeBar,     Extra::None,     0.0, 0.55, 0.35,1.3, 0.92, 0.25, 2, 1.7, 0.4, 0.8, 0.220, 250, 0.3, 3000, 0.0, 1.0, 0.8, 1.2, 0.0, 0.3, 1.15,  8, 700, 0.5,  1.5, 0.40, 0.2 },
        { "Cimbalom",        Law::String,      Extra::None,     3.0, 1.4,  0.8, 2.5, 0.30, 2.6,  3, 0.55,-0.3,1.0, 0.090, 140, 1.6, 2600, 1e9, 3.5, 0.8, 1.0, 0.6, 0.5, 0.95, 64, 240, 0.9,  0.5, 0.28, 0.35 },
    } };
    return m;
}
// clang-format on

inline const ModelSpec& modelSpec (int i) { return models()[(size_t) std::clamp (i, 0, (int) models().size() - 1)]; }

inline juce::StringArray modelNames()
{
    juce::StringArray s;
    for (auto& m : models()) s.add (m.name);
    return s;
}

/// Overtone n (1-based) of the vibrating body, as a ratio to the fundamental, for a given law.
/// `inharm` = how inharmonic: strings use it as B (already scaled), bars as an exponent between a harmonic
/// series (0) and the true bar (1) and beyond (STIFFNESS knob), so every law reacts to STIFFNESS.
inline double modeRatio (Law law, int n, double inharm)
{
    switch (law)
    {
        case Law::String:
        case Law::Tine:
            return n * std::sqrt ((1.0 + inharm * n * n) / (1.0 + inharm));
        case Law::FreeBar:
        case Law::ClampedBar:
        {
            static constexpr double freeR[] = { 1.0, 2.756, 5.404, 8.933, 13.345, 18.638 };
            static constexpr double clampR[] = { 1.0, 6.267, 17.547, 34.386, 56.843 };
            double r;
            if (law == Law::FreeBar) r = n <= 6 ? freeR[n - 1] : 0.993 * (2.0 * n + 1) * (2.0 * n + 1) / 9.0;
            else r = n <= 5 ? clampR[n - 1] : (2.0 * n - 1) * (2.0 * n - 1) / (1.194 * 1.194);
            // inharm 1 = the real bar; 0 = harmonic n; in between / beyond: geometric blend.
            return n * std::pow (r / n, inharm);
        }
    }
    return (double) n;
}

/// Relative amplitude of overtone n of a bar (how strongly a mallet near the end excites it). Strings use
/// the strike-point comb instead.
inline double barWeight (Law law, int n)
{
    if (law == Law::ClampedBar) { static constexpr double w[] = { 1.0, 0.45, 0.18, 0.08, 0.04 }; return n <= 5 ? w[n - 1] : 0.02; }
    static constexpr double w[] = { 1.0, 0.55, 0.32, 0.18, 0.1, 0.06 };
    return n <= 6 ? w[n - 1] : 0.03;
}
} // namespace ivory
