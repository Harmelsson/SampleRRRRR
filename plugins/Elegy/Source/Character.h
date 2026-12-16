#pragma once
// Elegy — the four CHARACTERS: the same physical engine set up as four kinds of modern grand.
//
// These are not samples or brands: each is a set of physical scalings, chosen after what the literature and
// piano technicians say distinguishes the classic concert instruments:
//   Concert   — the reference 2.7 m concert grand: long bass strings (low inharmonicity), powerful but round
//               bass with longitudinal "bite" at forte, singing tenor, clear treble; balanced voicing.
//   Romantic  — the Viennese ideal: softer, heavier hammers, longer sustain, darker and warmer soundboard,
//               less phantom-partial growl, lots of bloom. Sounds "sung", never hard.
//   Brilliant — the modern Italian ideal: harder voicing, clearer and brighter treble, very even, a little faster
//               high-partial decay (clarity), strong projection.
//   Salon     — a 2.1 m grand for a salon / studio: shorter bass strings (more inharmonic, less fundamental),
//               shorter sustain, closer, more intimate board.
// Every knob works ON TOP of the character (knobs are relative). The order is saved in projects: only append.
#include <array>

namespace elegy
{
struct CharacterSpec
{
    const char* name;
    double bassLength;  // bass string length x concert (shorter = more inharmonic bass, weaker fundamental)
    double bScale;      // inharmonicity x real
    double sustain;     // T60 x concert (internal string losses)
    double hfLoss;      // high-partial loss x concert
    double coupling;    // bridge coupling x concert (prompt decay speed)
    double unison;      // unison detune x knob
    double contact;     // hammer contact time x concert (bigger = softer felt, darker)
    double hammerMass;  // hammer mass x concert
    double strike;      // strike point x concert
    double phantom;     // phantom-partial (longitudinal) amount x concert
    double level;       // loudness calibration
    // soundboard (Board.h)
    double boardLowHz;  // main low body resonance
    double boardLoss;   // loss factor x concert (bigger = drier body)
    double boardTiltDb; // dB per octave above 1 kHz
    double boardWarmDb; // extra low-mid (150..500 Hz) warmth
    double boardDensity;// mode spacing x concert (bigger board = denser)
    double knock;       // hammer / key thump x concert
};

inline const CharacterSpec& characterSpec (int i)
{
    static const std::array<CharacterSpec, 4> specs { {
        //  name         bassL  bScl  sust  hf    coupl unis  cont  mass  strike phant level  bLow  bLoss tilt  warm dens  knock
        { "Concert",     1.00, 1.00, 1.00, 1.00, 1.00, 1.00, 1.00, 1.00, 1.00,  1.00, 1.00,  95.0, 1.00, -2.2, 0.0, 1.00, 1.00 },
        { "Romantic",    1.04, 0.90, 1.25, 1.25, 0.85, 1.15, 1.28, 1.08, 1.02,  0.55, 1.05,  85.0, 0.85, -3.6, 2.5, 0.90, 0.80 },
        { "Brilliant",   1.00, 1.05, 0.95, 0.90, 1.10, 0.80, 0.80, 0.97, 0.96,  1.15, 0.95, 105.0, 1.05, -1.0,-1.0, 1.00, 1.10 },
        { "Salon",       0.74, 1.35, 0.78, 1.10, 1.15, 1.10, 1.05, 0.95, 1.00,  0.80, 1.00, 120.0, 1.20, -2.6, 1.0, 1.20, 1.20 },
    } };
    return specs[(size_t) (i < 0 ? 0 : (i > 3 ? 3 : i))];
}
} // namespace elegy
