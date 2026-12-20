#include "RippleParams.h"

namespace ripple
{
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using F = juce::AudioParameterFloat;
    using R = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto pid = [] (const juce::String& id) { return juce::ParameterID { id, 1 }; };
    auto pct = juce::AudioParameterFloatAttributes().withLabel ("%");

    l.add (std::make_unique<F> (pid (ids::thick), "Thickness", R (0.0f, 100.0f, 0.1f), defaults::thick, pct));
    l.add (std::make_unique<F> (pid (ids::speed), "Ripple speed", R (0.0f, 100.0f, 0.1f), defaults::speed, pct));
    l.add (std::make_unique<F> (pid (ids::walls), "Walls", R (0.0f, 100.0f, 0.1f), defaults::walls, pct));
    l.add (std::make_unique<juce::AudioParameterChoice> (pid (ids::shape), "Bowl shape", shapeNames(), defaults::shape));
    l.add (std::make_unique<F> (pid (ids::size), "Pebble size", R (0.0f, 100.0f, 0.1f), defaults::size, pct));
    l.add (std::make_unique<F> (pid (ids::stir), "Stir", R (0.0f, 100.0f, 0.1f), defaults::stir, pct));
    l.add (std::make_unique<F> (pid (ids::tone), "Noise / glass", R (0.0f, 100.0f, 0.1f), defaults::tone, pct));
    l.add (std::make_unique<F> (pid (ids::bright), "Brightness", R (-100.0f, 100.0f, 0.1f), defaults::bright, pct));
    l.add (std::make_unique<F> (pid (ids::space), "Space", R (0.0f, 100.0f, 0.1f), defaults::space, pct));
    l.add (std::make_unique<F> (pid (ids::out), "Output", R (-24.0f, 12.0f, 0.1f), defaults::out,
                                juce::AudioParameterFloatAttributes().withLabel ("dB")));
    // v0.2, appended.
    l.add (std::make_unique<F> (pid (ids::rain), "Rain", R (0.0f, 100.0f, 0.1f), defaults::rain, pct));
    l.add (std::make_unique<F> (pid (ids::swirl), "Swirl", R (-100.0f, 100.0f, 0.1f), defaults::swirl, pct));
    l.add (std::make_unique<juce::AudioParameterBool> (pid (ids::freeze), "Freeze", false));
    l.add (std::make_unique<F> (pid (ids::organ), "Organ", R (0.0f, 100.0f, 0.1f), defaults::organ, pct));
    l.add (std::make_unique<F> (pid (ids::halo), "Halo", R (0.0f, 100.0f, 0.1f), defaults::halo, pct));
    l.add (std::make_unique<juce::AudioParameterChoice> (pid (ids::notes), "Notes", notesNames(), defaults::notes));
    return l;
}
} // namespace ripple
