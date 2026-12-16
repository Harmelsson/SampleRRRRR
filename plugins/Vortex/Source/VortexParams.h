#pragma once
// Vortex — parameter ids and layout. IDs are saved in FL projects: never rename one, only add.
//
// Coordinates: the field is a unit circle, x right, y UP (math convention; the editor flips y).
// The rim is the spectrum: left channel on the top half (20 Hz at 9 o'clock, over 12 o'clock,
// to 20 kHz at 3 o'clock), right channel mirrored on the bottom half. See VortexEngine.h.
#include <juce_audio_processors/juce_audio_processors.h>

namespace vortex
{
inline constexpr const char* kVersion = "0.4.0";
inline constexpr int kHoles = 3;

namespace ids
{
    inline constexpr const char* cx = "cx";             // -1..1  the "null point" (center), x
    inline constexpr const char* cy = "cy";             // -1..1  center, y
    inline constexpr const char* crush = "crush";       // %      distortion of frequencies near the center
    inline constexpr const char* dissolve = "dissolve"; // %      phase scramble of frequencies near the center
    inline constexpr const char* whirl = "whirl";       // %      whirlpool depth (inner = loud frequencies spin)
    inline constexpr const char* speed = "speed";       // turns / s, sign = direction
    inline constexpr const char* mix = "mix";           // %
    inline constexpr const char* fall = "fall";         // s      v0.3: time for sound to fall into the holes (0 = at once)
    inline constexpr const char* out = "out";           // dB

    // Black hole n (1..3): "h1x", "h1y", "h1mass", "h1spin".
    inline juce::String hole (int n, const char* what) { return "h" + juce::String (n + 1) + what; }

    // v0.4 (all added LAST in the layout so older parameters keep their index):
    // White hole n (1..3): "w1x", "w1y", "w1force". The opposite of a black hole: pushes frequencies AWAY
    // from its pitch (a gap opens there; a tone sitting right on it is torn in two, one half up, one down).
    inline juce::String white (int n, const char* what) { return "w" + juce::String (n + 1) + what; }
    inline constexpr const char* worm = "worm";         // %      WORMHOLE: what black hole n catches comes out of white hole n
    inline constexpr const char* transit = "transit";   // s      wormhole travel time (0 = at once; else a transposed echo)
    inline constexpr const char* orbit = "orbit";       // %      ORBIT: every hole circles around its spot on its own
    inline constexpr const char* nova = "nova";         // %      NOVA: every hit explodes (partials flung away, fall back)
}

namespace defaults
{
    inline constexpr float cx = 0.0f, cy = 0.0f, crush = 0.0f, dissolve = 0.0f, whirl = 0.0f, speed = 0.25f,
                           mix = 100.0f, out = 0.0f, fall = 0.0f;
    // Holes start on the horizontal center line (= both channels) at ~100 Hz, 1 kHz, 5 kHz, mass 0 = no
    // effect. A hole's pitch is the rim frequency straight above / below it: x = cos((1 - u) * pi).
    inline constexpr float holeX[kHoles] = { -0.743f, 0.207f, 0.809f };
    inline constexpr float holeY[kHoles] = { 0.0f, 0.0f, 0.0f };
    inline constexpr float holeSpin = 0.0f;
    // White holes start on the center line at ~250 Hz, 2.5 kHz and 8 kHz, force 0 = no effect.
    inline constexpr float whiteX[kHoles] = { -0.4097f, 0.5852f, 0.9145f };
    inline constexpr float whiteY[kHoles] = { 0.0f, 0.0f, 0.0f };
    inline constexpr float worm = 0.0f, transit = 0.0f, orbit = 0.0f, nova = 0.0f;
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
} // namespace vortex
