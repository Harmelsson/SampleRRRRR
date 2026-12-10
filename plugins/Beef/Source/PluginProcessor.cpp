#include "PluginProcessor.h"
#include "PluginEditor.h"

BeefProcessor::BeefProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "BeefState", beef::createParameterLayout())
{
}

bool BeefProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void BeefProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    numCh = juce::jlimit (1, 2, getMainBusNumOutputChannels());
    // Oversample to ~176-192 kHz: the drive, the folder and the divider's square waves make
    // harmonics far above 20 kHz that would otherwise fold back as inharmonic fizz.
    const int order = sampleRate <= 50000.0 ? 2 : (sampleRate <= 100000.0 ? 1 : 0);
    osFactor = 1 << order;
    oversampler = std::make_unique<juce::dsp::Oversampling<float>> (
        (size_t) numCh, (size_t) order, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
    oversampler->initProcessing ((size_t) samplesPerBlock);
    setLatencySamples ((int) std::lround (oversampler->getLatencyInSamples()));

    engine.prepare (sampleRate * osFactor, numCh);
    engine.setParams (readParams());
    engine.prepare (sampleRate * osFactor, numCh); // again, so the knobs start at their real values

    outGain.reset (sampleRate, 0.03);
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (value (beef::ids::out)));
    safety.prepare (sampleRate);
}

beef::Params BeefProcessor::readParams() const
{
    beef::Params p;
    p.beef = value (beef::ids::beef) / 100.0f;
    p.sub = value (beef::ids::sub) / 100.0f;
    p.growl = value (beef::ids::growl) / 100.0f;
    p.tone = value (beef::ids::tone) / 100.0f;
    p.melt = value (beef::ids::melt) / 100.0f;
    p.mix = value (beef::ids::mix) / 100.0f;
    return p;
}

void BeefProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int ch = std::min (numCh, buffer.getNumChannels());
    for (int c = ch; c < buffer.getNumChannels(); ++c)
        buffer.clear (c, 0, n);
    if (n == 0 || ch == 0 || oversampler == nullptr)
        return;

    meterIn.store (buffer.getMagnitude (0, n));

    engine.setParams (readParams());
    juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) ch, (size_t) n);
    auto up = oversampler->processSamplesUp (block);
    float* ptrs[beef::Engine::kMaxCh] {};
    for (int c = 0; c < ch; ++c)
        ptrs[c] = up.getChannelPointer ((size_t) c);
    engine.process (ptrs, (int) up.getNumSamples());
    oversampler->processSamplesDown (block);

    outGain.setTargetValue (juce::Decibels::decibelsToGain (value (beef::ids::out)));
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
    meterOut.store (buffer.getMagnitude (0, n));
    meterGr.store (engine.gainReductionDb());
}

void BeefProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void BeefProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* BeefProcessor::createEditor() { return new BeefEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BeefProcessor(); }
