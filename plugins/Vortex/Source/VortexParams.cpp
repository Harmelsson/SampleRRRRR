#include "VortexParams.h"

namespace vortex
{
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using F = juce::AudioParameterFloat;
    using R = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto pid = [] (const juce::String& id) { return juce::ParameterID { id, 1 }; };
    auto pct = juce::AudioParameterFloatAttributes().withLabel ("%");

    l.add (std::make_unique<F> (pid (ids::cx), "Center X", R (-1.0f, 1.0f, 0.001f), defaults::cx));
    l.add (std::make_unique<F> (pid (ids::cy), "Center Y", R (-1.0f, 1.0f, 0.001f), defaults::cy));
    l.add (std::make_unique<F> (pid (ids::crush), "Crush", R (0.0f, 100.0f, 0.1f), defaults::crush, pct));
    l.add (std::make_unique<F> (pid (ids::dissolve), "Dissolve", R (0.0f, 100.0f, 0.1f), defaults::dissolve, pct));
    l.add (std::make_unique<F> (pid (ids::whirl), "Whirl", R (0.0f, 100.0f, 0.1f), defaults::whirl, pct));
    l.add (std::make_unique<F> (pid (ids::speed), "Whirl speed", R (-2.0f, 2.0f, 0.001f), defaults::speed,
                                juce::AudioParameterFloatAttributes().withLabel ("turns/s")));
    for (int h = 0; h < kHoles; ++h)
    {
        const auto n = " " + juce::String (h + 1);
        l.add (std::make_unique<F> (pid (ids::hole (h, "x")), "Hole" + n + " X", R (-1.0f, 1.0f, 0.001f), defaults::holeX[h]));
        l.add (std::make_unique<F> (pid (ids::hole (h, "y")), "Hole" + n + " Y", R (-1.0f, 1.0f, 0.001f), defaults::holeY[h]));
        l.add (std::make_unique<F> (pid (ids::hole (h, "mass")), "Hole" + n + " Mass", R (0.0f, 100.0f, 0.1f), 0.0f, pct));
        l.add (std::make_unique<F> (pid (ids::hole (h, "spin")), "Hole" + n + " Spin", R (0.0f, 10.0f, 0.01f, 0.5f),
                                    defaults::holeSpin, juce::AudioParameterFloatAttributes().withLabel ("Hz")));
    }
    l.add (std::make_unique<F> (pid (ids::mix), "Mix", R (0.0f, 100.0f, 0.1f), defaults::mix, pct));
    l.add (std::make_unique<F> (pid (ids::out), "Output", R (-24.0f, 12.0f, 0.1f), defaults::out,
                                juce::AudioParameterFloatAttributes().withLabel ("dB")));
    // v0.3: added LAST so every older parameter keeps its index (FL projects / automation); 0 = v0.2 sound.
    l.add (std::make_unique<F> (pid (ids::fall), "Fall time", R (0.0f, 4.0f, 0.001f, 0.4f), defaults::fall,
                                juce::AudioParameterFloatAttributes().withLabel ("s")));
    // v0.4: white holes, wormhole, orbit, nova. Added LAST (older indices unchanged); all 0 = v0.3 sound.
    for (int h = 0; h < kHoles; ++h)
    {
        const auto n = " " + juce::String (h + 1);
        l.add (std::make_unique<F> (pid (ids::white (h, "x")), "White hole" + n + " X", R (-1.0f, 1.0f, 0.001f), defaults::whiteX[h]));
        l.add (std::make_unique<F> (pid (ids::white (h, "y")), "White hole" + n + " Y", R (-1.0f, 1.0f, 0.001f), defaults::whiteY[h]));
        l.add (std::make_unique<F> (pid (ids::white (h, "force")), "White hole" + n + " Force", R (0.0f, 100.0f, 0.1f), 0.0f, pct));
    }
    l.add (std::make_unique<F> (pid (ids::worm), "Wormhole", R (0.0f, 100.0f, 0.1f), defaults::worm, pct));
    l.add (std::make_unique<F> (pid (ids::transit), "Wormhole transit", R (0.0f, 1.5f, 0.001f, 0.5f), defaults::transit,
                                juce::AudioParameterFloatAttributes().withLabel ("s")));
    l.add (std::make_unique<F> (pid (ids::orbit), "Orbit", R (0.0f, 100.0f, 0.1f), defaults::orbit, pct));
    l.add (std::make_unique<F> (pid (ids::nova), "Nova", R (0.0f, 100.0f, 0.1f), defaults::nova, pct));
    return l;
}
} // namespace vortex
