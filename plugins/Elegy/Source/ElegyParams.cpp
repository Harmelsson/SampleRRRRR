#include "ElegyParams.h"

namespace elegy
{
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using F = juce::AudioParameterFloat;
    using I = juce::AudioParameterInt;
    using C = juce::AudioParameterChoice;
    using R = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto pid = [] (const char* id) { return juce::ParameterID { id, 1 }; };
    auto pct = juce::AudioParameterFloatAttributes().withLabel ("%");
    auto add01 = [&] (const char* id, const char* name, float def) {
        l.add (std::make_unique<F> (pid (id), name, R (0.0f, 100.0f, 0.1f), def, pct));
    };

    l.add (std::make_unique<C> (pid (ids::character), "Character", characterNames(), (int) defaults::character));
    add01 (ids::hardness, "Hammer voicing", defaults::hardness);
    add01 (ids::dynamics, "Dynamics", defaults::dynamics);
    add01 (ids::lid, "Lid", defaults::lid);
    add01 (ids::sustain, "Sustain", defaults::sustain);
    add01 (ids::unison, "Unison", defaults::unison);
    // Stiffness: 100 % = a real concert grand. Skewed so 0..200 % gets most of the knob; up to 1000 % = bells.
    l.add (std::make_unique<F> (pid (ids::stiffness), "Stiffness", R (0.0f, 1000.0f, 0.1f, 0.4f), defaults::stiffness, pct));
    add01 (ids::stretch, "Stretch", defaults::stretch);
    add01 (ids::bloom, "Bloom", defaults::bloom);
    add01 (ids::damper, "Damper", defaults::damper);
    add01 (ids::hammerNoise, "Hammer noise", defaults::hammerNoise);
    add01 (ids::mechanics, "Mechanics", defaults::mechanics);
    add01 (ids::life, "Life", defaults::life);
    l.add (std::make_unique<I> (pid (ids::seed), "Instrument", 1, 999, (int) defaults::seed));

    l.add (std::make_unique<C> (pid (ids::mic), "Microphones", micNames(), (int) defaults::mic));
    add01 (ids::distance, "Distance", defaults::distance);
    add01 (ids::width, "Width", defaults::width);

    add01 (ids::reverb, "Hall", defaults::reverb);
    add01 (ids::size, "Hall size", defaults::size);
    l.add (std::make_unique<F> (pid (ids::decay), "Hall decay", R (0.4f, 20.0f, 0.01f, 0.45f), defaults::decay,
                                juce::AudioParameterFloatAttributes().withLabel ("s")));
    l.add (std::make_unique<F> (pid (ids::predelay), "Pre-delay", R (0.0f, 150.0f, 0.1f), defaults::predelay,
                                juce::AudioParameterFloatAttributes().withLabel ("ms")));
    add01 (ids::hallTone, "Hall tone", defaults::hallTone);
    add01 (ids::lush, "Lush", defaults::lush);
    add01 (ids::shimmer, "Shimmer", defaults::shimmer);
    l.add (std::make_unique<F> (pid (ids::volume), "Volume", R (-36.0f, 12.0f, 0.1f), defaults::volume,
                                juce::AudioParameterFloatAttributes().withLabel ("dB")));

    // ---- tuning (identical to Ivory) ----
    l.add (std::make_unique<C> (pid (ids::tuneMode), "Tuning", tuneModeNames(), 0));
    l.add (std::make_unique<I> (pid (ids::edoSteps), "Steps per period", 1, 144, (int) defaults::edoSteps));
    l.add (std::make_unique<F> (pid (ids::period), "Period", R (100.0f, 2400.0f, 0.01f), defaults::period,
                                juce::AudioParameterFloatAttributes().withLabel ("c")));
    l.add (std::make_unique<I> (pid (ids::refKey), "Reference key", 0, 127, (int) defaults::refKey));
    l.add (std::make_unique<F> (pid (ids::refHz), "Reference Hz", R (20.0f, 2000.0f, 0.001f, 0.4f), defaults::refHz,
                                juce::AudioParameterFloatAttributes().withLabel ("Hz")));
    l.add (std::make_unique<F> (pid (ids::bendRange), "Bend range", R (0.0f, 24.0f, 0.01f), defaults::bendRange,
                                juce::AudioParameterFloatAttributes().withLabel ("st")));
    l.add (std::make_unique<I> (pid (ids::root), "Root key", 0, 127, (int) defaults::root));
    l.add (std::make_unique<F> (pid (ids::generator), "Generator", R (0.0f, 1200.0f, 0.01f), defaults::generator,
                                juce::AudioParameterFloatAttributes().withLabel ("c")));
    l.add (std::make_unique<I> (pid (ids::harmonic), "First harmonic", 2, 64, (int) defaults::harmonic));
    l.add (std::make_unique<C> (pid (ids::layout), "Key layout", juce::StringArray { "Every key", "White keys only" }, 0));
    return l;
}
} // namespace elegy
