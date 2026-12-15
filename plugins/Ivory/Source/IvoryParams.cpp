#include "IvoryParams.h"
#include "Models.h"

namespace ivory
{
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using F = juce::AudioParameterFloat;
    using I = juce::AudioParameterInt;
    using R = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto pid = [] (const char* id) { return juce::ParameterID { id, 1 }; };
    auto pct = juce::AudioParameterFloatAttributes().withLabel ("%");
    auto add01 = [&] (const char* id, const char* name, float def) {
        l.add (std::make_unique<F> (pid (id), name, R (0.0f, 100.0f, 0.1f), def, pct));
    };

    add01 (ids::hardness, "Hardness", defaults::hardness);
    add01 (ids::dynamics, "Dynamics", defaults::dynamics);
    add01 (ids::strike, "Strike point", defaults::strike);
    add01 (ids::life, "Life", defaults::life);
    add01 (ids::age, "Age", defaults::age);
    l.add (std::make_unique<I> (pid (ids::seed), "Instrument", 1, 999, (int) defaults::seed));

    add01 (ids::sustain, "Sustain", defaults::sustain);
    add01 (ids::damper, "Damper", defaults::damper);
    add01 (ids::unison, "Unison", defaults::unison);
    // Stiffness: 100 % = a real piano. Skewed so 0..200 % gets most of the knob; up to 1000 % = bells.
    l.add (std::make_unique<F> (pid (ids::stiffness), "Stiffness", R (0.0f, 1000.0f, 0.1f, 0.4f), defaults::stiffness, pct));
    add01 (ids::stretch, "Stretch", defaults::stretch);
    add01 (ids::resonance, "Resonance", defaults::resonance);

    add01 (ids::body, "Body", defaults::body);
    add01 (ids::knock, "Knock", defaults::knock);
    add01 (ids::mechanics, "Mechanics", defaults::mechanics);

    l.add (std::make_unique<F> (pid (ids::tone), "Tone", R (-100.0f, 100.0f, 0.1f), defaults::tone, pct));
    l.add (std::make_unique<F> (pid (ids::width), "Width", R (-100.0f, 100.0f, 0.1f), defaults::width, pct));
    add01 (ids::comp, "Compression", defaults::comp);
    add01 (ids::reverb, "Reverb", defaults::reverb);
    add01 (ids::room, "Room", defaults::room);
    l.add (std::make_unique<F> (pid (ids::volume), "Volume", R (-36.0f, 12.0f, 0.1f), defaults::volume,
                                juce::AudioParameterFloatAttributes().withLabel ("dB")));

    l.add (std::make_unique<juce::AudioParameterChoice> (pid (ids::tuneMode), "Tuning",
                                                         tuneModeNames(), 0));
    l.add (std::make_unique<I> (pid (ids::edoSteps), "Steps per period", 1, 144, (int) defaults::edoSteps));
    l.add (std::make_unique<F> (pid (ids::period), "Period", R (100.0f, 2400.0f, 0.01f), defaults::period,
                                juce::AudioParameterFloatAttributes().withLabel ("c")));
    l.add (std::make_unique<I> (pid (ids::refKey), "Reference key", 0, 127, (int) defaults::refKey));
    l.add (std::make_unique<F> (pid (ids::refHz), "Reference Hz", R (20.0f, 2000.0f, 0.001f, 0.4f), defaults::refHz,
                                juce::AudioParameterFloatAttributes().withLabel ("Hz")));
    l.add (std::make_unique<F> (pid (ids::bendRange), "Bend range", R (0.0f, 24.0f, 0.01f), defaults::bendRange,
                                juce::AudioParameterFloatAttributes().withLabel ("st")));
    // v0.2
    l.add (std::make_unique<juce::AudioParameterChoice> (pid (ids::model), "Piano type", modelNames(), 0));
    add01 (ids::release, "Release noise", defaults::release);
    add01 (ids::warmth, "Warmth", defaults::warmth);
    l.add (std::make_unique<I> (pid (ids::root), "Root key", 0, 127, (int) defaults::root));
    l.add (std::make_unique<F> (pid (ids::generator), "Generator", R (0.0f, 1200.0f, 0.01f), defaults::generator,
                                juce::AudioParameterFloatAttributes().withLabel ("c")));
    l.add (std::make_unique<I> (pid (ids::harmonic), "First harmonic", 2, 64, (int) defaults::harmonic));
    l.add (std::make_unique<juce::AudioParameterChoice> (pid (ids::layout), "Key layout",
                                                         juce::StringArray { "Every key", "White keys only" }, 0));
    // v0.3
    add01 (ids::tape, "Tape", defaults::tape);
    add01 (ids::chorus, "Chorus", defaults::chorus);
    add01 (ids::tremolo, "Tremolo", defaults::tremolo);
    return l;
}
} // namespace ivory
