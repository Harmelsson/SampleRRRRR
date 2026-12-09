#pragma once
// Strand — parameter ids and layout. IDs are saved in FL projects: never rename one, only add.
#include <juce_audio_processors/juce_audio_processors.h>

namespace strand
{
inline constexpr const char* kVersion = "0.2.0";

namespace ids
{
    inline constexpr const char* snap = "snap";         // bool: pull partials onto the scale
    inline constexpr const char* snapAmt = "snapAmt";   // %
    inline constexpr const char* snapMode = "snapMode"; // 0 whole partial, 1 every moment
    inline constexpr const char* edo = "edo";           // steps per octave
    inline constexpr const char* glide = "glide";       // ms (mode 1)
    inline constexpr const char* motion = "motion";     // % (mode 0)
    inline constexpr const char* spread = "spread";     // %
    inline constexpr const char* start = "start";       // %
    inline constexpr const char* end = "end";           // %
    inline constexpr const char* loop = "loop";
    inline constexpr const char* speed = "speed";       // %
    inline constexpr const char* rootKey = "rootKey";
    inline constexpr const char* tune = "tune";         // semitones
    inline constexpr const char* noise = "noise";       // %
    inline constexpr const char* width = "width";       // %
    inline constexpr const char* attack = "attack";     // ms
    inline constexpr const char* release = "release";   // ms
    inline constexpr const char* gain = "gain";         // dB
    // v0.2.0
    inline constexpr const char* scale = "scale";       // GridKind: EDO / Scala file / harmonics of the voice / of the key
    inline constexpr const char* snapWhat = "snapWhat"; // 0 every overtone, 1 the melody (whole voice)
    inline constexpr const char* tuneAmt = "tuneAmt";   // % how much the drawn melody line is followed
    inline constexpr const char* melody = "melody";     // % size of the melody's intervals (100 = as sung)
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
} // namespace strand
