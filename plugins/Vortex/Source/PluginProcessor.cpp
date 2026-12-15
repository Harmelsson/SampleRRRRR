#include "PluginProcessor.h"
#include "PluginEditor.h"

VortexProcessor::VortexProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "VortexState", vortex::createParameterLayout())
{
}

bool VortexProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void VortexProcessor::prepareToPlay (double sampleRate, int)
{
    numCh = juce::jlimit (1, 2, getMainBusNumOutputChannels());
    engine.setParams (readParams());
    engine.prepare (sampleRate, numCh);
    setLatencySamples (engine.latency()); // FL's delay compensation keeps it in time with the other tracks
    outGain.reset (sampleRate, 0.03);
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (value (vortex::ids::out)));
    safety.prepare (sampleRate);
}

vortex::Params VortexProcessor::readParams() const
{
    using namespace vortex;
    Params p;
    p.cx = value (ids::cx);
    p.cy = value (ids::cy);
    p.crush = value (ids::crush) / 100.0f;
    p.dissolve = value (ids::dissolve) / 100.0f;
    p.whirl = value (ids::whirl) / 100.0f;
    p.speed = value (ids::speed);
    for (int h = 0; h < kHoles; ++h)
    {
        p.hx[(size_t) h] = value (ids::hole (h, "x"));
        p.hy[(size_t) h] = value (ids::hole (h, "y"));
        p.mass[(size_t) h] = value (ids::hole (h, "mass")) / 100.0f;
        p.spin[(size_t) h] = value (ids::hole (h, "spin"));
    }
    p.mix = value (ids::mix) / 100.0f;
    return p;
}

void VortexProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int ch = std::min (numCh, buffer.getNumChannels());
    for (int c = ch; c < buffer.getNumChannels(); ++c)
        buffer.clear (c, 0, n);
    if (n == 0 || ch == 0)
        return;

    engine.setParams (readParams());
    engine.process (buffer.getArrayOfWritePointers(), n);

    outGain.setTargetValue (juce::Decibels::decibelsToGain (value (vortex::ids::out)));
    if (outGain.isSmoothing())
    {
        for (int i = 0; i < n; ++i)
        {
            const float g = outGain.getNextValue();
            for (int c = 0; c < ch; ++c)
                buffer.getWritePointer (c)[i] *= g;
        }
    }
    else
        buffer.applyGain (0, n, outGain.getTargetValue());

    safety.process (buffer); // never bypassable (hearing safety)
}

void VortexProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void VortexProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* VortexProcessor::createEditor() { return new VortexEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VortexProcessor(); }
