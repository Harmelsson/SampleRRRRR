#pragma once
// Elegy — parameter ids, defaults and layout. IDs are saved in FL projects: never rename one, only add.
// Every parameter is live: changing it while notes ring changes those notes too (CLAUDE.md rule).
#include <juce_audio_processors/juce_audio_processors.h>

namespace elegy
{
inline constexpr const char* kVersion = "0.1.0";

namespace ids
{
    // ---- Piano ----------------------------------------------------------------------------------
    inline constexpr const char* character = "character"; //  which concert grand (Concert / Romantic / Brilliant / Salon)
    inline constexpr const char* hardness = "hardness";   // %  hammer felt voicing: velvet .. brilliant
    inline constexpr const char* dynamics = "dynamics";   // %  how far apart pianissimo and fortissimo are
    inline constexpr const char* lid = "lid";             // %  lid closed (veiled) .. full stick (open, brilliant)
    inline constexpr const char* sustain = "sustain";     // %  how long notes sing
    inline constexpr const char* unison = "unison";       // %  detune of a key's 2-3 strings (shimmer, bloom)
    inline constexpr const char* stiffness = "stiffness"; // %  inharmonicity: 0 harmonic, 100 real, up to bells
    inline constexpr const char* stretch = "stretch";     // %  octave stretch like a concert tuner (0 = exact)
    inline constexpr const char* bloom = "bloom";         // %  sympathetic strings (the pedal's halo)
    inline constexpr const char* damper = "damper";       // %  how fast released keys stop
    inline constexpr const char* hammerNoise = "hammerNoise"; // % hammer / key thump
    inline constexpr const char* mechanics = "mechanics"; // %  pedal, damper and key-release noises
    inline constexpr const char* life = "life";           // %  every strike a little different
    inline constexpr const char* seed = "seed";           //    which instrument (its per-key / per-overtone voicing)
    // ---- Microphones --------------------------------------------------------------------------------
    inline constexpr const char* mic = "mic";             //    Player / Close (inside the lid) / Audience
    inline constexpr const char* distance = "distance";   // %  close .. far (darker, more hall)
    inline constexpr const char* width = "width";         // %  stereo width
    // ---- Hall ---------------------------------------------------------------------------------------
    inline constexpr const char* reverb = "reverb";       // %  hall level
    inline constexpr const char* size = "size";           // %  chamber .. cathedral
    inline constexpr const char* decay = "decay";         // s  hall decay time (T60 at mid frequencies)
    inline constexpr const char* predelay = "predelay";   // ms gap before the hall answers
    inline constexpr const char* hallTone = "hallTone";   // %  dark (velvet seats) .. bright (stone)
    inline constexpr const char* lush = "lush";           // %  slow movement in the hall tail (chorus-like bloom)
    inline constexpr const char* shimmer = "shimmer";     // %  octave-up glow that grows in the tail
    inline constexpr const char* volume = "volume";       // dB output
    // ---- Tuning (same ids and meaning as Ivory) -----------------------------------------------------
    inline constexpr const char* tuneMode = "tuneMode";
    inline constexpr const char* edoSteps = "edoSteps";
    inline constexpr const char* period = "period";
    inline constexpr const char* refKey = "refKey";
    inline constexpr const char* refHz = "refHz";
    inline constexpr const char* bendRange = "bendRange";
    inline constexpr const char* root = "root";
    inline constexpr const char* generator = "generator";
    inline constexpr const char* harmonic = "harmonic";
    inline constexpr const char* layout = "layout";
}

namespace defaults
{
    inline constexpr float character = 0, hardness = 50, dynamics = 60, lid = 80, sustain = 50, unison = 30, stiffness = 100;
    inline constexpr float stretch = 60, bloom = 45, damper = 50, hammerNoise = 30, mechanics = 25, life = 20, seed = 1;
    inline constexpr float mic = 0, distance = 30, width = 70;
    inline constexpr float reverb = 32, size = 65, decay = 2.6f, predelay = 24, hallTone = 45, lush = 35, shimmer = 0, volume = 0;
    inline constexpr float tuneMode = 0, edoSteps = 12, period = 1200, refKey = 69, refHz = 440, bendRange = 2;
    inline constexpr float root = 60, generator = 696.58f, harmonic = 8, layout = 0;
}

inline const juce::StringArray& characterNames()
{
    static const juce::StringArray n { "Concert", "Romantic", "Brilliant", "Salon" };
    return n;
}
inline const juce::StringArray& micNames()
{
    static const juce::StringArray n { "Player", "Inside the lid", "Audience" };
    return n;
}

/// Tuning systems. The ORDER is saved in projects (choice index): only append.
enum TuneMode
{
    Equal = 0, ScalaFile = 1, TunFile = 2,
    JustIntonation = 3, Pythagorean = 4, Meantone = 5, Werckmeister = 6, Vallotti = 7,
    HarmonicSeries = 8, SubharmonicSeries = 9, GeneratorMos = 10, TimbreMatched = 11,
    Slendro = 12, Pelog = 13, BohlenPierce = 14, MaqamRast = 15,
    kNumTuneModes = 16
};
inline const juce::StringArray& tuneModeNames()
{
    static const juce::StringArray n { "Equal steps (EDO)", "Scala file (.scl)", ".tun file", "Just intonation (5-limit)",
                                       "Pythagorean", "Meantone (1/4 comma)", "Werckmeister III", "Vallotti",
                                       "Harmonic series", "Subharmonic series", "Generator stack (MOS)",
                                       "Fits the piano's timbre", "Slendro (gamelan)", "Pelog (gamelan)",
                                       "Bohlen-Pierce (just)", "Maqam Rast" };
    return n;
}

/// Ids of the parameters that belong to the TUNING (kept when a sound preset is loaded).
inline bool isTuningParam (const juce::String& id)
{
    return id == ids::tuneMode || id == ids::edoSteps || id == ids::period || id == ids::refKey || id == ids::refHz
        || id == ids::bendRange || id == ids::root || id == ids::generator || id == ids::harmonic || id == ids::layout;
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
} // namespace elegy
