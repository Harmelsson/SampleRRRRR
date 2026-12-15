#pragma once
// Vortex — parameter ids and layout. IDs are saved in FL projects: never rename one, only add.
//
// Coordinates: the field is a unit circle, x right, y UP (math convention; the editor flips y).
// The rim is the spectrum: left channel on the top half (20 Hz at 9 o'clock, over 12 o'clock,
// to 20 kHz at 3 o'clock), right channel mirrored on the bottom half. See VortexEngine.h.
#include <juce_audio_processors/juce_audio_processors.h>

namespace vortex
{
inline constexpr const char* kVersion = "0.1.0";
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
    inline constexpr const char* out = "out";           // dB

    // Black hole n (1..3): "h1x", "h1y", "h1mass", "h1spin".
    inline juce::String hole (int n, const char* what) { return "h" + juce::String (n + 1) + what; }
}

namespace defaults
{
    inline constexpr float cx = 0.0f, cy = 0.0f, crush = 0.0f, dissolve = 0.0f, whirl = 0.0f, speed = 0.25f,
                           mix = 100.0f, out = 0.0f;
    // Holes start placed (~120 Hz left, ~800 Hz right, ~3.5 kHz left, inside the circle) but with mass 0 = no effect.
    inline constexpr float holeX[kHoles] = { -0.42f, 0.05f, 0.40f };
    inline constexpr float holeY[kHoles] = { 0.45f, -0.55f, 0.40f };
    inline constexpr float holeSpin = 0.0f;
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
} // namespace vortex
