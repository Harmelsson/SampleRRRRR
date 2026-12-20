#include "PluginProcessor.h"
#include "PluginEditor.h"

RippleProcessor::RippleProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "RippleState", ripple::createParameterLayout())
{
}

bool RippleProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void RippleProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    monoScratch.assign ((size_t) std::max (samplesPerBlock, 4096), 0.0f);
    engine.setParams (readParams());
    engine.prepare (sampleRate);
    outGain.reset (sampleRate, 0.03);
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (value (ripple::ids::out)));
    safety.prepare (sampleRate);
    limiter.prepare (sampleRate);
    setLatencySamples (limiter.latency()); // 1.5 ms look-ahead; the host compensates
}

ripple::Params RippleProcessor::readParams() const
{
    using namespace ripple;
    Params p;
    p.thick = value (ids::thick) / 100.0f;
    p.speed = value (ids::speed) / 100.0f;
    p.walls = value (ids::walls) / 100.0f;
    p.shape = juce::roundToInt (value (ids::shape));
    p.size = value (ids::size) / 100.0f;
    p.stir = value (ids::stir) / 100.0f;
    p.tone = value (ids::tone) / 100.0f;
    p.bright = value (ids::bright) / 100.0f;
    p.space = value (ids::space) / 100.0f;
    p.rain = value (ids::rain) / 100.0f;
    p.swirl = value (ids::swirl) / 100.0f;
    p.freeze = value (ids::freeze) > 0.5f;
    p.organ = value (ids::organ) / 100.0f;
    p.halo = value (ids::halo) / 100.0f;
    p.notes = juce::roundToInt (value (ids::notes));
    return p;
}

void RippleProcessor::pushUiEvent (const UiEvent& e)
{
    const auto scope = uiFifo.write (1);
    if (scope.blockSize1 > 0) uiEvents[(size_t) scope.startIndex1] = e;
    else if (scope.blockSize2 > 0) uiEvents[(size_t) scope.startIndex2] = e;
    // (full = the event is dropped; 512 mouse events per audio block never happens)
}

void RippleProcessor::drainUiEvents()
{
    const auto scope = uiFifo.read (uiFifo.getNumReady());
    auto apply = [this] (const UiEvent& e)
    {
        switch (e.type)
        {
            case UiEventType::Drop: engine.dropAt (e.x, e.y, e.a); break;
            case UiEventType::FingerDown: engine.fingerDown (e.x, e.y, e.a); break;
            case UiEventType::FingerMove: engine.fingerMove (e.x, e.y); break;
            case UiEventType::FingerUp: engine.fingerUp (e.a, e.b); break;
        }
    };
    for (int i = 0; i < scope.blockSize1; ++i) apply (uiEvents[(size_t) (scope.startIndex1 + i)]);
    for (int i = 0; i < scope.blockSize2; ++i) apply (uiEvents[(size_t) (scope.startIndex2 + i)]);
}

void RippleProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn()) engine.noteOn (m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff()) engine.noteOff (m.getNoteNumber());
    else if (m.isSustainPedalOn()) engine.setPedal (true);
    else if (m.isSustainPedalOff()) engine.setPedal (false);
    else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
    else if (m.isPitchWheel()) engine.setPitchBend ((float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f);
}

void RippleProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int ch = buffer.getNumChannels();
    if (n == 0 || ch == 0)
        return;
    engine.setParams (readParams());
    drainUiEvents();

    // Render in pieces between MIDI events so a note lands where FL put it (to the next ~5 ms hop).
    float* L = buffer.getWritePointer (0);
    if (ch < 2 && (int) monoScratch.size() < n)
        monoScratch.resize ((size_t) n); // only if the host sends a bigger block than announced
    float* R = ch > 1 ? buffer.getWritePointer (1) : monoScratch.data();
    int at = 0;
    auto renderTo = [&] (int end)
    {
        if (end > at) engine.render (L + at, R + at, end - at);
        at = std::max (at, end);
    };
    for (const auto meta : midi)
    {
        renderTo (juce::jlimit (0, n, meta.samplePosition));
        handleMidi (meta.getMessage());
    }
    renderTo (n);
    for (int c = 2; c < ch; ++c)
        buffer.clear (c, 0, n);
    if (ch < 2) // mono: fold
        for (int i = 0; i < n; ++i) L[i] = 0.5f * (L[i] + R[i]);

    outGain.setTargetValue (juce::Decibels::decibelsToGain (value (ripple::ids::out)));
    for (int i = 0; i < n; ++i)
    {
        const float g = outGain.getNextValue();
        for (int c = 0; c < std::min (ch, 2); ++c)
            buffer.getWritePointer (c)[i] *= g;
    }
    limiter.process (L, ch > 1 ? buffer.getWritePointer (1) : nullptr, n); // clean look-ahead peaks (no crackle)
    safety.process (buffer); // never bypassable (hearing safety)
}

void RippleProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void RippleProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

// ---- Presets -------------------------------------------------------------------------------------
namespace
{
using Settings = std::vector<std::pair<juce::String, float>>;
struct Factory { const char* name; Settings s; };

const std::vector<Factory>& factory()
{
    using namespace ripple;
    static const std::vector<Factory> list = {
        { "Mystic organ", {} },
        { "Deep bass organ", { { ids::organ, 70.0f }, { ids::bright, -45.0f }, { ids::space, 45.0f }, { ids::tone, 80.0f }, { ids::halo, 10.0f } } },
        { "Cathedral glass", { { ids::tone, 92.0f }, { ids::organ, 15.0f }, { ids::halo, 60.0f }, { ids::space, 85.0f }, { ids::walls, 90.0f },
                               { ids::thick, 15.0f } } },
        { "Rain on the chord", { { ids::rain, 55.0f }, { ids::stir, 25.0f }, { ids::tone, 70.0f }, { ids::size, 20.0f }, { ids::halo, 40.0f } } },
        { "Swirling galaxy", { { ids::swirl, 25.0f }, { ids::notes, 0.0f }, { ids::tone, 75.0f }, { ids::space, 75.0f }, { ids::halo, 40.0f } } },
        { "Breathing air (noise)", { { ids::tone, 10.0f }, { ids::notes, 0.0f }, { ids::space, 60.0f }, { ids::bright, -20.0f } } },
        { "Whistling wind", { { ids::tone, 45.0f }, { ids::notes, 2.0f }, { ids::speed, 30.0f }, { ids::stir, 70.0f }, { ids::halo, 30.0f } } },
        { "Single whoosh (rim swallows the rings)", { { ids::walls, 0.0f }, { ids::thick, 20.0f }, { ids::stir, 0.0f }, { ids::tone, 30.0f } } },
        { "Honey", { { ids::thick, 85.0f }, { ids::speed, 25.0f }, { ids::size, 70.0f }, { ids::bright, -40.0f } } },
        { "Square tank (hard echoes)", { { ids::shape, 1.0f }, { ids::walls, 100.0f }, { ids::thick, 10.0f }, { ids::size, 20.0f } } },
        { "Flower fountain", { { ids::shape, 2.0f }, { ids::walls, 85.0f }, { ids::stir, 80.0f }, { ids::speed, 60.0f }, { ids::notes, 2.0f } } },
        { "Night pond (dark, far away)", { { ids::shape, 3.0f }, { ids::bright, -55.0f }, { ids::space, 90.0f }, { ids::thick, 35.0f },
                                           { ids::tone, 40.0f } } },
        { "Fast shimmer", { { ids::speed, 90.0f }, { ids::walls, 95.0f }, { ids::thick, 20.0f }, { ids::size, 10.0f }, { ids::tone, 75.0f },
                            { ids::bright, 30.0f }, { ids::halo, 50.0f } } },
        { "The whole spectrum (v0.1 style)", { { ids::notes, 0.0f }, { ids::tone, 20.0f }, { ids::organ, 0.0f }, { ids::halo, 0.0f },
                                               { ids::space, 40.0f }, { ids::stir, 40.0f } } },
    };
    return list;
}
} // namespace

juce::StringArray RippleProcessor::factoryPresetNames() const
{
    juce::StringArray names;
    for (auto& f : factory())
        names.add (f.name);
    return names;
}

void RippleProcessor::loadFactoryPreset (int index)
{
    if (index < 0 || index >= (int) factory().size())
        return;
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (rp->getParameterID() != ripple::ids::out)
                rp->setValueNotifyingHost (rp->getDefaultValue());
    for (auto& [id, v] : factory()[(size_t) index].s)
        if (auto* rp = apvts.getParameter (id))
            rp->setValueNotifyingHost (rp->convertTo0to1 (v));
    apvts.state.setProperty ("presetName", juce::String (factory()[(size_t) index].name), nullptr);
}

juce::AudioProcessorEditor* RippleProcessor::createEditor() { return new RippleEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new RippleProcessor(); }
