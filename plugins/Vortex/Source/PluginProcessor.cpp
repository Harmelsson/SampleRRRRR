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
    sampleRateNow = sampleRate;
    inEnv = 0.0f;
    envHoldLeft = 0;
    safetyScale = 1.0f;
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
    p.fall = value (ids::fall);
    for (int h = 0; h < kHoles; ++h)
    {
        p.wx[(size_t) h] = value (ids::white (h, "x"));
        p.wy[(size_t) h] = value (ids::white (h, "y"));
        p.force[(size_t) h] = value (ids::white (h, "force")) / 100.0f;
    }
    p.worm = value (ids::worm) / 100.0f;
    p.transit = value (ids::transit);
    p.orbit = value (ids::orbit) / 100.0f;
    p.nova = value (ids::nova) / 100.0f;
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

    // Input peak envelope (before Vortex): held for the latency + 0.4 s, then released over 0.3 s.
    float blockPeak = 0.0f;
    for (int c = 0; c < ch; ++c)
        blockPeak = std::max (blockPeak, buffer.getMagnitude (c, 0, n));
    if (blockPeak >= inEnv)
    {
        inEnv = blockPeak;
        envHoldLeft = engine.latency() + (int) (0.4 * sampleRateNow);
    }
    else if (envHoldLeft > 0)
        envHoldLeft -= n;
    else
        inEnv *= std::exp (-(float) n / (0.3f * (float) sampleRateNow));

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

    // Hearing safety, level-matched (v0.2). The shared stage limits at -2 dBFS, which squashed loud
    // kicks passing through untouched (user 2026-12-15: "changes the sound with nothing turned up").
    // So the stage runs on a copy scaled so that the INPUT's own peak level sits at its threshold:
    // whatever is no louder than what came in passes bit-exact (except the 4 Hz DC blocker), and
    // anything Vortex makes louder than the input (or than -2 dBFS) is still limited. NaN scrub and
    // DC blocker as always; afterwards a hard ceiling at -0.1 dBFS. Never bypassable.
    const float allowance = std::max (pvst::SafetyStage::kThreshold, std::min (inEnv * 1.06f, 4.0f)); // +0.5 dB: the DC blocker can raise a peak a little
    const float newScale = pvst::SafetyStage::kThreshold / allowance;
    const float oldScale = safetyScale;
    safetyScale = newScale;
    auto ramp = [n, oldScale, newScale] (int i) { return oldScale + (newScale - oldScale) * (float) (i + 1) / (float) n; };
    for (int c = 0; c < ch; ++c)
    {
        auto* d = buffer.getWritePointer (c);
        for (int i = 0; i < n; ++i)
            d[i] *= ramp (i);
    }
    safety.process (buffer); // never bypassable (hearing safety)
    constexpr float kHardCeiling = 0.989f; // -0.1 dBFS
    for (int c = 0; c < ch; ++c)
    {
        auto* d = buffer.getWritePointer (c);
        for (int i = 0; i < n; ++i)
            d[i] = std::clamp (d[i] / ramp (i), -kHardCeiling, kHardCeiling);
    }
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

// ---- Presets -------------------------------------------------------------------------------------
namespace
{
using Settings = std::vector<std::pair<juce::String, float>>;
struct Factory { const char* name; Settings s; };

// Hole x for a frequency (holes take their pitch from the rim straight above / below them).
float hx (double hz) { return (float) vortex::Engine::holeXForU (vortex::Engine::uOfFreq (hz)); }

const std::vector<Factory>& factory()
{
    using namespace vortex;
    static const std::vector<Factory> list = {
        { "Init", {} },
        { "Bass collapse (all lows -> 100 Hz)", { { ids::hole (0, "x"), hx (100) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 65.0f } } },
        { "Into the void (hole 1 at 100 %)", { { ids::hole (0, "x"), hx (150) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 100.0f } } },
        { "Mid magnet (1 kHz, spinning)", { { ids::hole (1, "x"), hx (1000) }, { ids::hole (1, "y"), 0.0f }, { ids::hole (1, "mass"), 55.0f },
                                            { ids::hole (1, "spin"), 1.5f } } },
        { "Two pitches, split L / R", { { ids::hole (0, "x"), hx (220) }, { ids::hole (0, "y"), 0.6f }, { ids::hole (0, "mass"), 70.0f },
                                        { ids::hole (1, "x"), hx (330) }, { ids::hole (1, "y"), -0.6f }, { ids::hole (1, "mass"), 70.0f } } },
        { "Three-hole chord", { { ids::hole (0, "x"), hx (110) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 45.0f },
                                { ids::hole (1, "x"), hx (330) }, { ids::hole (1, "y"), 0.0f }, { ids::hole (1, "mass"), 45.0f },
                                { ids::hole (2, "x"), hx (1320) }, { ids::hole (2, "y"), 0.0f }, { ids::hole (2, "mass"), 45.0f } } },
        { "Crushed mids (center at 1 kHz)", { { ids::cx, 0.15f }, { ids::cy, 0.5f }, { ids::crush, 80.0f } } },
        { "Dissolved air", { { ids::cx, 0.6f }, { ids::cy, 0.0f }, { ids::dissolve, 85.0f } } },
        { "Whirlpool wobble", { { ids::whirl, 60.0f }, { ids::speed, 0.5f } } },
        { "Tornado", { { ids::whirl, 100.0f }, { ids::speed, 0.8f } } },
        // v0.3 FALL presets: every hit / note starts at its own pitch and then drops into the hole.
        { "Gravity drop (hits dive to 55 Hz)", { { ids::hole (0, "x"), hx (55) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 65.0f },
                                                 { ids::fall, 0.35f } } },
        { "Event horizon (notes fall in and vanish)", { { ids::hole (1, "x"), hx (300) }, { ids::hole (1, "y"), 0.0f }, { ids::hole (1, "mass"), 100.0f },
                                                        { ids::fall, 1.2f } } },
        // v0.4: white holes (push away), wormholes, orbit, nova.
        { "White hole: tear the chords apart", { { ids::white (0, "x"), hx (300) }, { ids::white (0, "y"), 0.0f }, { ids::white (0, "force"), 60.0f } } },
        { "Repel the bass (white hole at 60 Hz)", { { ids::white (0, "x"), hx (60) }, { ids::white (0, "y"), 0.0f }, { ids::white (0, "force"), 75.0f } } },
        { "Wormhole: bass reborn as air", { { ids::hole (0, "x"), hx (90) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 80.0f },
                                            { ids::white (0, "x"), hx (1800) }, { ids::white (0, "y"), 0.0f }, { ids::worm, 100.0f } } },
        { "Wormhole echo (dotted 8th, up an octave + fifth)", { { ids::hole (1, "x"), hx (330) }, { ids::hole (1, "y"), 0.0f }, { ids::hole (1, "mass"), 60.0f },
                                                               { ids::white (1, "x"), hx (990) }, { ids::white (1, "y"), 0.0f }, { ids::worm, 60.0f },
                                                               { ids::transit, 0.375f } } },
        { "Ping-pong wormholes (L -> R)", { { ids::hole (0, "x"), hx (200) }, { ids::hole (0, "y"), 0.6f }, { ids::hole (0, "mass"), 60.0f },
                                           { ids::white (0, "x"), hx (300) }, { ids::white (0, "y"), -0.6f }, { ids::worm, 80.0f }, { ids::transit, 0.25f } } },
        { "Orbiting holes", { { ids::hole (0, "x"), hx (110) }, { ids::hole (0, "y"), 0.0f }, { ids::hole (0, "mass"), 50.0f },
                              { ids::hole (1, "x"), hx (700) }, { ids::hole (1, "y"), 0.0f }, { ids::hole (1, "mass"), 40.0f },
                              { ids::hole (2, "x"), hx (4000) }, { ids::hole (2, "y"), 0.0f }, { ids::hole (2, "mass"), 40.0f }, { ids::orbit, 45.0f } } },
        { "Binary star (black + white hole circling)", { { ids::hole (1, "x"), hx (800) }, { ids::hole (1, "y"), 0.0f }, { ids::hole (1, "mass"), 55.0f },
                                                         { ids::white (1, "x"), hx (1300) }, { ids::white (1, "y"), 0.0f }, { ids::white (1, "force"), 55.0f },
                                                         { ids::orbit, 35.0f } } },
        { "Supernova drums", { { ids::nova, 55.0f } } },
    };
    return list;
}
} // namespace

juce::File VortexProcessor::userPresetFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Partial").getChildFile ("Vortex Presets");
}

juce::StringArray VortexProcessor::factoryPresetNames() const
{
    juce::StringArray names;
    for (auto& f : factory())
        names.add (f.name);
    return names;
}

void VortexProcessor::loadFactoryPreset (int index)
{
    if (index < 0 || index >= (int) factory().size())
        return;
    // Every parameter back to its default first, then the preset's own values (all glide, ~50 ms).
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            rp->setValueNotifyingHost (rp->getDefaultValue());
    for (auto& [id, v] : factory()[(size_t) index].s)
        if (auto* rp = apvts.getParameter (id))
            rp->setValueNotifyingHost (rp->convertTo0to1 (v));
    apvts.state.setProperty ("presetName", juce::String (factory()[(size_t) index].name), nullptr);
}

bool VortexProcessor::saveUserPreset (const juce::String& rawName)
{
    const auto name = juce::File::createLegalFileName (rawName.trim());
    if (name.isEmpty())
        return false;
    auto folder = userPresetFolder();
    if (! folder.createDirectory())
        return false;
    apvts.state.setProperty ("presetName", name, nullptr);
    auto xml = apvts.copyState().createXml();
    return xml != nullptr && xml->writeTo (folder.getChildFile (name + ".xml"));
}

bool VortexProcessor::loadUserPreset (const juce::File& f)
{
    auto xml = juce::XmlDocument::parse (f);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return false;
    // Set parameter by parameter (not replaceState) so the host sees each change and FL's undo /
    // automation stay in step.
    const auto tree = juce::ValueTree::fromXml (*xml);
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto child = tree.getChildWithProperty ("id", rp->getParameterID());
            const float v = child.isValid() ? (float) child.getProperty ("value") : rp->convertFrom0to1 (rp->getDefaultValue());
            rp->setValueNotifyingHost (rp->convertTo0to1 (v));
        }
    apvts.state.setProperty ("presetName", f.getFileNameWithoutExtension(), nullptr);
    return true;
}

juce::AudioProcessorEditor* VortexProcessor::createEditor() { return new VortexEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VortexProcessor(); }
