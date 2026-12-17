#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <mutex>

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

// ---- Images ---------------------------------------------------------------------------------------
maya::ImagePtr MayaProcessor::builtin (int index)
{
    static std::mutex m;
    static std::array<maya::ImagePtr, 8> cache;
    const std::lock_guard<std::mutex> lock (m);
    index = juce::jlimit (0, maya::builtinNames().size() - 1, index);
    if (cache[(size_t) index] == nullptr)
        cache[(size_t) index] = maya::makeBuiltin (index);
    return cache[(size_t) index];
}

void MayaProcessor::loadDefaultImages()
{
    // Back: Nebula. Middle: Light being -> Mandala -> Eye -> (empty = scatter). Front: Tunnel (LIGHT 0).
    const juce::ScopedLock sl (imageLock);
    for (auto& l : images) for (auto& s : l) s = nullptr;
    images[0][0] = builtin (3);
    images[1][0] = builtin (2);
    images[1][1] = builtin (0);
    images[1][2] = builtin (1);
    images[2][0] = builtin (4);
    ++imageVersion;
}

void MayaProcessor::setImage (int layer, int slot, maya::ImagePtr img)
{
    const juce::ScopedLock sl (imageLock);
    images[(size_t) layer][(size_t) slot] = std::move (img);
    ++imageVersion;
}

maya::ImagePtr MayaProcessor::getImage (int layer, int slot) const
{
    const juce::ScopedLock sl (imageLock);
    return images[(size_t) layer][(size_t) slot];
}

maya::ImageSet MayaProcessor::getImages() const
{
    maya::ImageSet s;
    const juce::ScopedLock sl (imageLock);
    s.slots = images;
    return s;
}

// ---- State ----------------------------------------------------------------------------------------
// Parameters as usual, plus <IMAGES>: per slot either a built-in index or the (downscaled) picture
// itself as base64, so an FL project opens with its images even if the original files are gone.
void MayaProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    auto xml = state.createXml();
    auto* imgs = xml->createNewChildElement ("IMAGES");
    const auto set = getImages();
    for (int l = 0; l < maya::kLayers; ++l)
        for (int s = 0; s < maya::kImages; ++s)
        {
            const auto& img = set.slots[(size_t) l][(size_t) s];
            auto* e = imgs->createNewChildElement ("IMG");
            e->setAttribute ("layer", l);
            e->setAttribute ("slot", s);
            if (img == nullptr)
                e->setAttribute ("empty", 1);
            else if (img->builtin >= 0)
                e->setAttribute ("builtin", img->builtin);
            else
            {
                e->setAttribute ("name", img->name);
                e->setAttribute ("data", img->encoded.toBase64Encoding());
            }
        }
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
    if (imgs == nullptr)
        return;
    for (auto* e : imgs->getChildIterator())
    {
        const int l = e->getIntAttribute ("layer", -1), s = e->getIntAttribute ("slot", -1);
        if (l < 0 || l >= maya::kLayers || s < 0 || s >= maya::kImages)
            continue;
        maya::ImagePtr img;
        if (e->hasAttribute ("builtin"))
            img = builtin (e->getIntAttribute ("builtin"));
        else if (e->hasAttribute ("data"))
        {
            juce::MemoryBlock mb;
            if (mb.fromBase64Encoding (e->getStringAttribute ("data")))
                img = maya::loadEncoded (mb, e->getStringAttribute ("name"));
        }
        setImage (l, s, img);
    }
}

juce::AudioProcessorEditor* MayaProcessor::createEditor() { return new MayaEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MayaProcessor(); }
