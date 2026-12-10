#include "BeefParams.h"

namespace beef
{
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using F = juce::AudioParameterFloat;
    using R = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto pid = [] (const char* id) { return juce::ParameterID { id, 1 }; };
    auto pct = juce::AudioParameterFloatAttributes().withLabel ("%");

    l.add (std::make_unique<F> (pid (ids::beef), "Beef", R (0.0f, 100.0f, 0.1f), defaults::beef, pct));
    l.add (std::make_unique<F> (pid (ids::sub), "Sub", R (0.0f, 100.0f, 0.1f), defaults::sub, pct));
    l.add (std::make_unique<F> (pid (ids::growl), "Growl", R (0.0f, 100.0f, 0.1f), defaults::growl, pct));
    l.add (std::make_unique<F> (pid (ids::tone), "Tone", R (-100.0f, 100.0f, 0.1f), defaults::tone, pct));
    l.add (std::make_unique<F> (pid (ids::melt), "Melt", R (0.0f, 100.0f, 0.1f), defaults::melt, pct));
    l.add (std::make_unique<F> (pid (ids::mix), "Mix", R (0.0f, 100.0f, 0.1f), defaults::mix, pct));
    l.add (std::make_unique<F> (pid (ids::out), "Output", R (-24.0f, 12.0f, 0.1f), defaults::out,
                                juce::AudioParameterFloatAttributes().withLabel ("dB")));
    return l;
}
} // namespace beef
