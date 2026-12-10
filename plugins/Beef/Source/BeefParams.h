#pragma once
// Beef — parameter ids and layout. IDs are saved in FL projects: never rename one, only add.
#include <juce_audio_processors/juce_audio_processors.h>

namespace beef
{
inline constexpr const char* kVersion = "0.1.0";

namespace ids
{
    inline constexpr const char* beef = "beef";   // %   drive + glue compression + low push
    inline constexpr const char* sub = "sub";     // %   octave-down sub generator (1 then 2 octaves)
    inline constexpr const char* growl = "growl"; // %   vocoder: the input "speaks" through a fat sub synth
    inline constexpr const char* tone = "tone";   // %   -100 dark .. +100 bite
    inline constexpr const char* melt = "melt";   // %   wavefold, then pitch-tracking feedback
    inline constexpr const char* mix = "mix";     // %   dry / beefed
    inline constexpr const char* out = "out";     // dB  output trim
}

/// Defaults: loading the plugin should already sound beefy (user: "make it BEEEEEF").
namespace defaults
{
    inline constexpr float beef = 50.0f, sub = 35.0f, growl = 0.0f, tone = 0.0f, melt = 0.0f, mix = 100.0f, out = 0.0f;
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
} // namespace beef
