#include "EarProcessor.h"
#include "EarEditor.h"

EarProcessor::EarProcessor (const juce::File& busFile)
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      bus (busFile)
{
    tick();
    startTimerHz (4);
}

EarProcessor::~EarProcessor()
{
    stopTimer();
    bus.release (owner);
}

bool EarProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void EarProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int chans = getMainBusNumInputChannels();
    if (chans > 0)
        analyzer.process (buffer.getReadPointer (0), chans > 1 ? buffer.getReadPointer (1) : nullptr, n, local);
    if (auto* out = bus.bandsFor (owner))
    {
        for (int k = 0; k < maya::kBands; ++k)
            (*out)[(size_t) k].store (local[(size_t) k].load (std::memory_order_relaxed), std::memory_order_relaxed);
        bus.touch (owner, maya::nowMs());
    }
    // Output = input; only non-finite samples become silence.
    for (int ch = 0; ch < getMainBusNumOutputChannels(); ++ch)
    {
        if (ch >= chans) { buffer.clear (ch, 0, n); continue; }
        auto* d = buffer.getWritePointer (ch);
        for (int i = 0; i < n; ++i)
            if (! std::isfinite (d[i])) d[i] = 0.0f;
    }
}

void EarProcessor::tick()
{
    const int slot = bus.claim (owner);
    if (slot < 0)
        return;
    auto n = getEarName();
    if (n.isEmpty())
    {
        // No name yet (FL didn't tell us the track's name): "Ear <slot>" so it is still unique.
        n = "Ear " + juce::String (slot + 1);
        const juce::SpinLock::ScopedLockType sl (nameLock);
        name = n;
    }
    // Published every tick (cheap): if the slot was lost and re-claimed, the name comes back with it.
    bus.setName (owner, n);
    bus.heartbeat (owner);
}

juce::String EarProcessor::getEarName() const
{
    const juce::SpinLock::ScopedLockType sl (nameLock);
    return name;
}

juce::String EarProcessor::trackName() const
{
    const juce::SpinLock::ScopedLockType sl (nameLock);
    return track;
}

void EarProcessor::setEarName (const juce::String& n, bool byUser)
{
    {
        const juce::SpinLock::ScopedLockType sl (nameLock);
        name = n.trim().substring (0, maya::kBusNameLen - 1);
    }
    typed.store (byUser);
    tick();
}

void EarProcessor::updateTrackProperties (const TrackProperties& p)
{
    // May come from any thread: only store here; the name is published by tick() on the message thread.
    const juce::String t = p.name.has_value() ? *p.name : juce::String();
    const juce::SpinLock::ScopedLockType sl (nameLock);
    track = t.trim();
    if (! typed.load() && track.isNotEmpty())
        name = track.substring (0, maya::kBusNameLen - 1);
}

void EarProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement x ("MAYAEAR");
    x.setAttribute ("name", getEarName());
    x.setAttribute ("typed", typed.load());
    copyXmlToBinary (x, dest);
}

void EarProcessor::setStateInformation (const void* data, int size)
{
    if (auto x = getXmlFromBinary (data, size))
        if (x->hasTagName ("MAYAEAR"))
        {
            const bool t = x->getBoolAttribute ("typed");
            // A name that came from FL's track name is not forced back: FL tells us the current one.
            if (t || trackName().isEmpty())
                setEarName (x->getStringAttribute ("name"), t);
        }
}

juce::AudioProcessorEditor* EarProcessor::createEditor() { return new EarEditor (*this); }
