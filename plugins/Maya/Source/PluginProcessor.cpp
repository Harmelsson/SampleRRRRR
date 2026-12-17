#include "PluginProcessor.h"
#include "PluginEditor.h"

MayaProcessor::MayaProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "MAYA", maya::createLayout())
{
    sendParam = apvts.getRawParameterValue ("G_send");
    loadDefaultImages();
}

bool MayaProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void MayaProcessor::prepareToPlay (double sampleRate, int)
{
    localAnalyzer.prepare (sampleRate);
    sideAnalyzer.prepare (sampleRate);
}

bool MayaProcessor::hasSidechain() const
{
    auto* bus = getBus (true, 1);
    return bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() > 0;
}

void MayaProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();

    // Read the inputs BEFORE anything is written: with in-place buses the sidechain may share channels
    // with the output (docs/LESSONS.md, "JUCE process buffer layout").
    auto mainIn = getBusBuffer (buffer, true, 0);
    if (mainIn.getNumChannels() > 0)
        localAnalyzer.process (mainIn.getReadPointer (0), mainIn.getNumChannels() > 1 ? mainIn.getReadPointer (1) : nullptr, n, localBands);
    if (getBusCount (true) > 1 && hasSidechain())
    {
        auto sc = getBusBuffer (buffer, true, 1);
        if (sc.getNumChannels() > 0)
            sideAnalyzer.process (sc.getReadPointer (0), sc.getNumChannels() > 1 ? sc.getReadPointer (1) : nullptr, n, sideBands);
    }

    // Publish this track to a send slot (A-D) if asked: other Maya instances read it.
    const int send = (int) sendParam->load();
    const auto now = maya::nowMs();
    if (send >= 1 && send <= 4)
    {
        auto& slot = maya::gSends[(size_t) send - 1];
        for (int k = 0; k < maya::kBands; ++k)
            slot.bands[(size_t) k].store (localBands[(size_t) k].load (std::memory_order_relaxed), std::memory_order_relaxed);
        slot.stampMs.store (now);
    }
    lastProcessMs.store (now);
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto secs = pos->getTimeInSeconds())
                songPos.store (*secs);

    // Output = input. Only extra channels are cleared, and non-finite samples become silence.
    const int outCh = getMainBusNumOutputChannels();
    for (int ch = getMainBusNumInputChannels(); ch < outCh; ++ch)
        buffer.clear (ch, 0, n);
    int bad = 0;
    for (int ch = 0; ch < outCh; ++ch)
    {
        auto* d = buffer.getWritePointer (ch);
        for (int i = 0; i < n; ++i)
            if (! std::isfinite (d[i])) { d[i] = 0.0f; ++bad; }
    }
    if (bad > 0)
        scrubbed.fetch_add (bad);
}

void MayaProcessor::readBands (std::array<std::array<float, maya::kBands>, 6>& store, maya::ListenerInputs& in) const
{
    const auto now = maya::nowMs();
    // When the host stops calling processBlock (FL "smart disable"), the bands would freeze: fade them.
    const bool live = now - lastProcessMs.load() < 300;
    for (int k = 0; k < maya::kBands; ++k)
    {
        store[0][(size_t) k] = live ? localBands[(size_t) k].load (std::memory_order_relaxed) : 0.0f;
        store[1][(size_t) k] = live ? sideBands[(size_t) k].load (std::memory_order_relaxed) : 0.0f;
    }
    in.bands[0] = store[0].data();
    in.bands[1] = store[1].data();
    for (int s = 0; s < 4; ++s)
    {
        const auto& slot = maya::gSends[(size_t) s];
        const bool fresh = now - slot.stampMs.load() < 300;
        for (int k = 0; k < maya::kBands; ++k)
            store[(size_t) s + 2][(size_t) k] = fresh ? slot.bands[(size_t) k].load (std::memory_order_relaxed) : 0.0f;
        in.bands[s + 2] = store[(size_t) s + 2].data();
    }
}

// ---- Images -----------------------------------------------------------------------------------------
void MayaProcessor::loadDefaultImages()
{
    // Back: Nebula. Middle: Light being -> Mandala -> Eye -> (empty = scatter). Front: Tunnel (LIGHT 0).
    for (int l = 0; l < maya::kLayers; ++l)
        for (int s = 0; s < maya::kImages; ++s)
            media.clear (l, s);
    media.setStill (0, 0, maya::cachedBuiltin (3));
    media.setStill (1, 0, maya::cachedBuiltin (2));
    media.setStill (1, 1, maya::cachedBuiltin (0));
    media.setStill (1, 2, maya::cachedBuiltin (1));
    media.setStill (2, 0, maya::cachedBuiltin (4));
}

// ---- State ----------------------------------------------------------------------------------------
// Parameters as usual, plus <IMAGES> (see MediaBank::writeState): pictures travel inside the project,
// videos by file path, each with its ADJUST settings.
void MayaProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    auto xml = state.createXml();
    media.writeState (*xml->createNewChildElement ("IMAGES"));
    copyXmlToBinary (*xml, destData);
}

void MayaProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
        return;
    std::unique_ptr<juce::XmlElement> imgs;
    if (auto* e = xml->getChildByName ("IMAGES"))
    {
        imgs = std::make_unique<juce::XmlElement> (*e);
        xml->removeChildElement (e, true);
    }
    if (xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
    if (imgs != nullptr)
        media.readState (*imgs);
}

juce::AudioProcessorEditor* MayaProcessor::createEditor() { return new MayaEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MayaProcessor(); }
