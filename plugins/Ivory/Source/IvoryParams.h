#pragma once
// Ivory — parameter ids, defaults and layout. IDs are saved in FL projects: never rename one, only add.
// Every parameter is live: changing it while notes ring changes those notes too (CLAUDE.md rule).
#include <juce_audio_processors/juce_audio_processors.h>

namespace ivory
{
inline constexpr const char* kVersion = "0.1.0";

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
}

namespace defaults
{
    inline constexpr float hardness = 50, dynamics = 60, strike = 50, life = 35, age = 10, seed = 1;
    inline constexpr float sustain = 50, damper = 50, unison = 35, stiffness = 100, stretch = 60, resonance = 40;
    inline constexpr float body = 50, knock = 40, mechanics = 30;
    inline constexpr float tone = 0, width = 60, comp = 20, reverb = 25, room = 45, volume = 0;
    inline constexpr float tuneMode = 0, edoSteps = 12, period = 1200, refKey = 69, refHz = 440, bendRange = 2;
}

enum TuneMode { Equal = 0, ScalaFile = 1, TunFile = 2 };

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
} // namespace ivory
