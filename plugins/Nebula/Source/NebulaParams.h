#pragma once
// Nebula — parameter ids and layout. IDs are saved in FL projects: never rename one, only add (at the END of
// the layout, so older parameters keep their index for FL's automation).
#include <juce_audio_processors/juce_audio_processors.h>

namespace nebula
{
inline constexpr const char* kVersion = "0.2.0";
inline constexpr int kWells = 4;

namespace ids
{
    inline constexpr const char* speed = "speed";     // x      global playback speed (0 = frozen in place)
    inline constexpr const char* curve = "curve";     // %      how much of the drawn speed curve (time ring) applies
    inline constexpr const char* cloud = "cloud";     // %      0 = clear phase vocoder, 100 = Paulstretch-like cloud
    inline constexpr const char* tune = "tune";       // st     transpose (on top of the played key; C4 = original pitch)
    inline constexpr const char* paint = "paint";     // %      depth of everything painted on the spiral
    inline constexpr const char* release = "release"; // s      fade after note-off
    inline constexpr const char* loop = "loop";       // bool   wrap around at the end of the sample
    inline constexpr const char* wild = "wild";       // %      GROW: how far the children wander from the parent
    inline constexpr const char* out = "out";         // dB

    // v0.2 (appended at the end of the layout):
    inline constexpr const char* start = "start";     // %      where the played region begins (time ring handle)
    inline constexpr const char* end = "end";         // %      where it ends
    inline constexpr const char* drift = "drift";     // %      the wells sway slowly around where you put them

    // Gravity well n (0..3): "w1x", "w1y" (field position, unit circle, y up), "w1force" (-100 push .. +100 pull),
    // "w1size" (reach, %). Force 0 = the well is switched off (and hidden).
    inline juce::String well (int n, const char* what) { return "w" + juce::String (n + 1) + what; }
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
} // namespace nebula
