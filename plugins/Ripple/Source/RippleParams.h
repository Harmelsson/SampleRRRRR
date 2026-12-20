#pragma once
// Ripple — parameter ids and layout. IDs are saved in FL projects: never rename one, only add (at the END
// of the layout, so older parameters keep their index for FL's automation).
#include <juce_audio_processors/juce_audio_processors.h>

namespace ripple
{
inline constexpr const char* kVersion = "0.1.0";

namespace ids
{
    inline constexpr const char* thick = "thick";   // %   water thickness: 0 = thin (rings travel far, long tail), 100 = honey
    inline constexpr const char* speed = "speed";   // %   how fast rings spread (0 = ~6 s across the bowl, 100 = ~0.35 s)
    inline constexpr const char* walls = "walls";   // %   0 = the rim swallows every ring (one fading whoosh), 100 = rings bounce (rippling bowl)
    inline constexpr const char* shape = "shape";   // choice: Round, Square, Flower, Pond (the bowl's outline = its reflections)
    inline constexpr const char* size = "size";     // %   pebble size: small = thin sharp rings (narrow pitch), big = wide soft swells
    inline constexpr const char* stir = "stir";     // %   while a key / the mouse is held, it keeps stirring (0 = one pebble only)
    inline constexpr const char* tone = "tone";     // %   0 = white noise in the water, 100 = glass tones (one per semitone)
    inline constexpr const char* bright = "bright"; // %   -100 dark .. 0 soft (pink) .. +100 bright (white)
    inline constexpr const char* space = "space";   // %   how far away / reverberant the OUTER (high) part of the bowl sounds
    inline constexpr const char* out = "out";       // dB
}

namespace defaults
{
    inline constexpr float thick = 30.0f, speed = 45.0f, walls = 70.0f, size = 40.0f, stir = 40.0f, tone = 20.0f,
                           bright = 0.0f, space = 40.0f, out = 0.0f;
    inline constexpr int shape = 0;
}

inline const juce::StringArray& shapeNames()
{
    static const juce::StringArray n { "Round", "Square", "Flower", "Pond" };
    return n;
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
} // namespace ripple
