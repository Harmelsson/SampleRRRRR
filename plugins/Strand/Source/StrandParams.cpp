#include "StrandParams.h"

namespace strand
{
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using F = juce::AudioParameterFloat;
    using R = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto pid = [] (const char* id) { return juce::ParameterID { id, 1 }; };
    auto skewed = [] (float lo, float hi, float step, float centre) { R r (lo, hi, step); r.setSkewForCentre (centre); return r; };

    l.add (std::make_unique<juce::AudioParameterBool> (pid (ids::snap), "Snap to scale", false));
    l.add (std::make_unique<F> (pid (ids::snapAmt), "Snap amount", R (0.0f, 100.0f, 0.1f), 100.0f));
    l.add (std::make_unique<juce::AudioParameterChoice> (pid (ids::snapMode), "Snap mode", juce::StringArray { "Whole partial", "Every moment" }, 1));
    l.add (std::make_unique<juce::AudioParameterInt> (pid (ids::edo), "Scale steps per octave", 1, 72, 12));
    l.add (std::make_unique<F> (pid (ids::glide), "Snap glide", skewed (0.0f, 500.0f, 0.1f, 60.0f), 15.0f));
    l.add (std::make_unique<F> (pid (ids::motion), "Keep motion", R (0.0f, 100.0f, 0.1f), 100.0f));
    l.add (std::make_unique<F> (pid (ids::spread), "Spread", skewed (25.0f, 400.0f, 0.1f, 100.0f), 100.0f));
    l.add (std::make_unique<F> (pid (ids::start), "Start", R (0.0f, 100.0f, 0.01f), 0.0f));
    l.add (std::make_unique<F> (pid (ids::end), "End", R (0.0f, 100.0f, 0.01f), 100.0f));
    l.add (std::make_unique<juce::AudioParameterBool> (pid (ids::loop), "Loop", false));
    l.add (std::make_unique<F> (pid (ids::speed), "Speed", R (-400.0f, 400.0f, 0.1f), 100.0f));
    l.add (std::make_unique<juce::AudioParameterInt> (pid (ids::rootKey), "Root key", 0, 127, 60));
    l.add (std::make_unique<F> (pid (ids::tune), "Tune", R (-24.0f, 24.0f, 0.01f), 0.0f));
    l.add (std::make_unique<F> (pid (ids::noise), "Breath", R (0.0f, 200.0f, 0.1f), 100.0f));
    l.add (std::make_unique<F> (pid (ids::width), "Width", R (0.0f, 100.0f, 0.1f), 0.0f));
    l.add (std::make_unique<F> (pid (ids::attack), "Attack", skewed (0.0f, 2000.0f, 0.1f, 200.0f), 5.0f));
    l.add (std::make_unique<F> (pid (ids::release), "Release", skewed (1.0f, 5000.0f, 0.1f, 500.0f), 80.0f));
    l.add (std::make_unique<F> (pid (ids::gain), "Gain", R (-36.0f, 12.0f, 0.1f), 0.0f));
    // v0.2.0 (added at the end: ids and order of the old ones stay as they were)
    l.add (std::make_unique<juce::AudioParameterChoice> (pid (ids::scale), "Scale", juce::StringArray { "Equal steps", "Scala file", "Harmonics of the voice", "Harmonics of the key" }, 0));
    l.add (std::make_unique<juce::AudioParameterChoice> (pid (ids::snapWhat), "What snaps", juce::StringArray { "Every overtone", "The melody" }, 0));
    l.add (std::make_unique<F> (pid (ids::tuneAmt), "Drawn melody", R (0.0f, 100.0f, 0.1f), 100.0f));
    l.add (std::make_unique<F> (pid (ids::melody), "Melody size", R (-200.0f, 300.0f, 0.1f), 100.0f));
    return l;
}
} // namespace strand
