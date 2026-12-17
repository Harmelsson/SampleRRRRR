#pragma once
// Ivory — parameter ids, defaults and layout. IDs are saved in FL projects: never rename one, only add.
// Every parameter is live: changing it while notes ring changes those notes too (CLAUDE.md rule).
#include <juce_audio_processors/juce_audio_processors.h>

namespace ivory
{
inline constexpr const char* kVersion = "0.3.1";

namespace ids
{
    // ---- Hammer / playing -------------------------------------------------------------------
    inline constexpr const char* hardness = "hardness"; // %  felt hardness: dark/soft .. bright/hard
    inline constexpr const char* dynamics = "dynamics"; // %  how far apart soft and loud notes are
    inline constexpr const char* strike = "strike";     // %  where the hammer hits the string (hollow .. full)
    inline constexpr const char* life = "life";         // %  every strike a little different
    inline constexpr const char* age = "age";           // %  fixed per-key unevenness (new piano .. old upright)
    inline constexpr const char* seed = "seed";         //    which "instrument" (the per-key unevenness pattern)
    // ---- Strings ----------------------------------------------------------------------------
    inline constexpr const char* sustain = "sustain";   // %  how long notes ring
    inline constexpr const char* damper = "damper";     // %  how fast released keys stop
    inline constexpr const char* unison = "unison";     // %  detune between a key's 2-3 strings (beating)
    inline constexpr const char* stiffness = "stiffness"; // % inharmonicity: 0 harmonic, 100 real, up to bell
    inline constexpr const char* stretch = "stretch";   // %  octave stretch like a tuner does it (0 = exact)
    inline constexpr const char* resonance = "resonance"; // % sympathetic strings (pedal bloom)
    // ---- Body / noises ----------------------------------------------------------------------
    inline constexpr const char* body = "body";         // %  soundboard colour + wood
    inline constexpr const char* knock = "knock";       // %  hammer / key thump
    inline constexpr const char* mechanics = "mechanics"; // % key release, damper and pedal noises
    // ---- Output -----------------------------------------------------------------------------
    inline constexpr const char* tone = "tone";         // %  -100 dark .. +100 bright (lid)
    inline constexpr const char* width = "width";       // %  stereo: -100 audience view .. +100 player view
    inline constexpr const char* comp = "comp";         // %  compressor amount
    inline constexpr const char* reverb = "reverb";     // %  reverb level
    inline constexpr const char* room = "room";         // %  small room .. big hall
    inline constexpr const char* volume = "volume";     // dB output
    // ---- Tuning -----------------------------------------------------------------------------
    inline constexpr const char* tuneMode = "tuneMode"; //    Equal / Scala file / .tun file
    inline constexpr const char* edoSteps = "edoSteps"; //    steps per period (Equal)
    inline constexpr const char* period = "period";     // c  period in cents (Equal; 1200 = octave)
    inline constexpr const char* refKey = "refKey";     //    the MIDI key that plays refHz
    inline constexpr const char* refHz = "refHz";       // Hz
    inline constexpr const char* bendRange = "bendRange"; // semitones of the pitch wheel
    // ---- v0.2 -------------------------------------------------------------------------------
    inline constexpr const char* model = "model";       //    piano type (Grand, Upright, Felt, ... Cimbalom)
    inline constexpr const char* release = "release";   // %  key-release / damper noise (was part of Mechanics)
    inline constexpr const char* warmth = "warmth";     // %  tube-style saturation
    inline constexpr const char* root = "root";         //    MIDI key that plays degree 0 of the scale
    inline constexpr const char* generator = "generator"; // c generator of the Generator (MOS) tuning
    inline constexpr const char* harmonic = "harmonic"; //    first harmonic of the Harmonic / Subharmonic series
    inline constexpr const char* layout = "layout";     //    every key / white keys only
    // ---- v0.3 MOTION ------------------------------------------------------------------------
    inline constexpr const char* tape = "tape";         // %  tape wow + flutter (lo-fi drift .. seasick cassette)
    inline constexpr const char* chorus = "chorus";     // %  stereo chorus / ensemble
    inline constexpr const char* tremolo = "tremolo";   // %  stereo tremolo (auto-pan), eighth notes of the song tempo
}

namespace defaults
{
    inline constexpr float hardness = 50, dynamics = 60, strike = 50, life = 35, age = 10, seed = 1;
    inline constexpr float sustain = 50, damper = 50, unison = 35, stiffness = 100, stretch = 60, resonance = 40;
    inline constexpr float body = 50, knock = 40, mechanics = 30;
    inline constexpr float tone = 0, width = 60, comp = 20, reverb = 25, room = 45, volume = 0;
    inline constexpr float tuneMode = 0, edoSteps = 12, period = 1200, refKey = 69, refHz = 440, bendRange = 2;
    inline constexpr float model = 0, release = 20, warmth = 0, root = 60, generator = 696.58f, harmonic = 8, layout = 0;
    inline constexpr float tape = 0, chorus = 0, tremolo = 0;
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
} // namespace ivory
