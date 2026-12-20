#include "NebulaParams.h"

namespace nebula
{
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using F = juce::AudioParameterFloat;
    using R = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto pid = [] (const juce::String& id) { return juce::ParameterID { id, 1 }; };
    auto pct = juce::AudioParameterFloatAttributes().withLabel ("%");

    R speedRange (0.0f, 4.0f, 0.001f);
    speedRange.setSkewForCentre (1.0f); // 1x sits in the middle of the knob; 0 (frozen) .. 4x
    l.add (std::make_unique<F> (pid (ids::speed), "Speed", speedRange, 1.0f, juce::AudioParameterFloatAttributes().withLabel ("x")));
    l.add (std::make_unique<F> (pid (ids::curve), "Speed curve", R (0.0f, 100.0f, 0.1f), 100.0f, pct));
    l.add (std::make_unique<F> (pid (ids::cloud), "Cloud", R (0.0f, 100.0f, 0.1f), 0.0f, pct));
    l.add (std::make_unique<F> (pid (ids::tune), "Tune", R (-24.0f, 24.0f, 0.01f), 0.0f,
                                juce::AudioParameterFloatAttributes().withLabel ("st")));
    l.add (std::make_unique<F> (pid (ids::paint), "Paint depth", R (0.0f, 100.0f, 0.1f), 100.0f, pct));
    l.add (std::make_unique<F> (pid (ids::release), "Release", R (0.01f, 8.0f, 0.001f, 0.4f), 0.4f,
                                juce::AudioParameterFloatAttributes().withLabel ("s")));
    l.add (std::make_unique<juce::AudioParameterBool> (pid (ids::loop), "Loop", true));
    l.add (std::make_unique<F> (pid (ids::wild), "Grow wildness", R (0.0f, 100.0f, 0.1f), 40.0f, pct));
    l.add (std::make_unique<F> (pid (ids::out), "Output", R (-24.0f, 12.0f, 0.1f), 0.0f,
                                juce::AudioParameterFloatAttributes().withLabel ("dB")));
    // Wells start parked on the spiral at different pitch classes, force 0 (= off, hidden).
    const float wx[kWells] = { -0.35f, 0.35f, 0.0f, 0.0f }, wy[kWells] = { 0.15f, 0.15f, -0.45f, 0.55f };
    for (int w = 0; w < kWells; ++w)
    {
        const auto n = " " + juce::String (w + 1);
        l.add (std::make_unique<F> (pid (ids::well (w, "x")), "Well" + n + " X", R (-1.0f, 1.0f, 0.001f), wx[w]));
        l.add (std::make_unique<F> (pid (ids::well (w, "y")), "Well" + n + " Y", R (-1.0f, 1.0f, 0.001f), wy[w]));
        l.add (std::make_unique<F> (pid (ids::well (w, "force")), "Well" + n + " Force", R (-100.0f, 100.0f, 0.1f), 0.0f, pct));
        l.add (std::make_unique<F> (pid (ids::well (w, "size")), "Well" + n + " Size", R (0.0f, 100.0f, 0.1f), 35.0f, pct));
    }
    // v0.2 - appended, so the v0.1 parameters keep their index (FL automation clips address them by index).
    l.add (std::make_unique<F> (pid (ids::start), "Start", R (0.0f, 100.0f, 0.01f), 0.0f, pct));
    l.add (std::make_unique<F> (pid (ids::end), "End", R (0.0f, 100.0f, 0.01f), 100.0f, pct));
    l.add (std::make_unique<F> (pid (ids::drift), "Drift", R (0.0f, 100.0f, 0.1f), 0.0f, pct));
    return l;
}
} // namespace nebula
