#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace sane;

SaneProcessor::SaneProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SANE", createParameterLayout())
{
    // Bind every float parameter that has a field in EngineParams (generic fill + modulation targets).
    EngineParams probe;
    for (auto* ap : getParameters())
    {
        auto* fp = dynamic_cast<juce::AudioParameterFloat*> (ap);
        if (fp == nullptr) continue;
        const auto id = fp->getParameterID();
        float* f = EngineParams::field (probe, id);
        if (f == nullptr) continue;
        Binding b;
        b.param = fp;
        b.raw = apvts.getRawParameterValue (id);
        b.offset = (int) (reinterpret_cast<char*> (f) - reinterpret_cast<char*> (&probe));
        b.global = id.startsWith ("oeq");
        b.ratio = id == ids::morph || id == ids::calcSeed;
        bindingOf[id] = (int) bindings.size();
        bindings.push_back (b);
    }
    setDefaultLinks();
}

bool SaneProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void SaneProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate);
    safety.prepare (sampleRate);
    scratch.setSize (2, std::max (1, samplesPerBlock));
}

EngineParams SaneProcessor::readParams() const
{
    EngineParams p;
    // every float parameter with a field, generically (see the bindings built in the constructor)
    for (auto& b : bindings)
        *reinterpret_cast<float*> (reinterpret_cast<char*> (&p) + b.offset) = b.raw->load (std::memory_order_relaxed);
    auto v = [this] (const juce::String& id) { return value (id); };
    p.core = (int) v (ids::core);
    p.table = (int) v (ids::table); p.srcA = (int) v (ids::srcA); p.srcB = (int) v (ids::srcB);
    p.loopMode = (int) v (ids::loopMode);
    p.loopBeatSec = (float) beatSeconds ((int) v (ids::loopBeat), hostBpm.load());
    p.exNoise = (int) v (ids::exNoise);
    p.exSeed = (int) v (ids::exSeed);
    p.oeqOn = v (ids::oeqOn) > 0.5f;
    for (int s = 0; s < kNumSlots; ++s)
    {
        p.slotType[(size_t) s] = (int) v (ids::slot (s + 1, "type"));
        p.slotPlace[(size_t) s] = (int) v (ids::slot (s + 1, "place"));
    }
    for (int l = 0; l < kNumLfos; ++l)
    {
        p.lfoShape[(size_t) l] = (int) v (ids::lfo (l + 1, "shape"));
        p.lfoSync[(size_t) l] = v (ids::lfo (l + 1, "sync")) > 0.5f;
        p.lfoRetrig[(size_t) l] = v (ids::lfo (l + 1, "retrig")) > 0.5f;
        p.lfoHz[(size_t) l] = p.lfoSync[(size_t) l] ? (float) (1.0 / beatSeconds ((int) v (ids::lfo (l + 1, "beat")), hostBpm.load()))
                                                    : p.lfoRate[(size_t) l];
    }
    return p;
}

void SaneProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    uiKeys.processNextMidiBuffer (midi, 0, n, true);
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm()) hostBpm.store (*bpm);

    const auto p = readParams();
    engine.setParams (p);

    // modulation links -> the engine (sorted by target, so links on one parameter are summed before conversion)
    int nl = 0;
    for (int i = 0; i < kMaxLinks; ++i)
    {
        const int bi = linkSlots[(size_t) i].binding.load (std::memory_order_acquire);
        if (bi < 0 || bi >= (int) bindings.size()) continue;
        const auto& b = bindings[(size_t) bi];
        ModLinkRT l;
        l.src = juce::jlimit (0, kNumModSources - 1, linkSlots[(size_t) i].src.load (std::memory_order_relaxed));
        l.offset = b.offset;
        l.amount = linkSlots[(size_t) i].amount.load (std::memory_order_relaxed) * 0.01f;
        l.baseNorm = b.param->getValue();
        l.param = b.param;
        l.global = b.global;
        l.ratio = b.ratio;
        l.index = i;
        int k = nl++;
        while (k > 0 && rtLinks[(size_t) k - 1].offset > l.offset) { rtLinks[(size_t) k] = rtLinks[(size_t) k - 1]; --k; }
        rtLinks[(size_t) k] = l;
    }
    engine.setLinks (rtLinks.data(), nl);

    if (scratch.getNumSamples() < n) scratch.setSize (2, n, false, false, true);
    scratch.clear();
    float* L = scratch.getWritePointer (0);
    float* R = scratch.getWritePointer (1);

    // Sample-accurate MIDI: render up to each event, then apply it.
    int pos = 0;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int at = juce::jlimit (0, n, meta.samplePosition);
        if (at > pos) { engine.render (L + pos, R + pos, at - pos); pos = at; }
        if (m.isNoteOn()) engine.noteOn (m.getNoteNumber(), m.getFloatVelocity());
        else if (m.isNoteOff()) engine.noteOff (m.getNoteNumber());
        else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
        else if (m.isPitchWheel()) engine.setPitchBend ((float) ((m.getPitchWheelValue() - 8192) / 8192.0) * p.bendRange);
        else if (m.isController() && m.getControllerNumber() == 1) engine.setModWheel ((float) m.getControllerValue() / 127.0f);
        else if (m.isChannelPressure()) engine.setPressure ((float) m.getChannelPressureValue() / 127.0f);
        else if (m.isAftertouch()) engine.setPolyPressure (m.getNoteNumber(), (float) m.getAfterTouchValue() / 127.0f);
    }
    if (pos < n) engine.render (L + pos, R + pos, n - pos);
    engine.processOutput (L, R, n);   // v0.3 output EQ

    if (buffer.getNumChannels() >= 2)
    {
        buffer.copyFrom (0, 0, scratch, 0, 0, n);
        buffer.copyFrom (1, 0, scratch, 1, 0, n);
    }
    else if (buffer.getNumChannels() == 1)
    {
        buffer.copyFromWithRamp (0, 0, scratch.getReadPointer (0), n, 0.5f, 0.5f);
        buffer.addFrom (0, 0, scratch, 1, 0, n, 0.5f);
    }
    safety.process (buffer); // hearing safety: never bypassable
}

juce::AudioProcessorEditor* SaneProcessor::createEditor() { return new SaneEditor (*this); }

void SaneProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("version", kVersion, nullptr);
    state.setProperty ("modLinks", linksToText (links), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}

void SaneProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            if (apvts.state.hasProperty ("modLinks")) loadLinksFromText (apvts.state.getProperty ("modLinks").toString());
            else { links.clear(); migrateLegacy(); commitLinks(); }   // a project saved before v0.3
        }
}

// ================================================================================================
// v0.3 modulation links
// ================================================================================================
juce::String SaneProcessor::linksToText (const std::vector<ModLink>& l)
{
    juce::StringArray parts;
    for (auto& k : l) parts.add (juce::String (k.src) + "|" + k.paramId + "|" + juce::String (k.amount, 3));
    return parts.joinIntoString (";");
}

void SaneProcessor::loadLinksFromText (const juce::String& text)
{
    links.clear();
    for (auto& part : juce::StringArray::fromTokens (text, ";", ""))
    {
        const auto f = juce::StringArray::fromTokens (part, "|", "");
        if (f.size() != 3) continue;
        const int s = f[0].getIntValue();
        if (s < 0 || s >= kNumModSources || ! isModulatable (f[1])) continue;
        links.push_back ({ s, f[1], juce::jlimit (-100.0f, 100.0f, f[2].getFloatValue()) });
    }
    commitLinks();
}

void SaneProcessor::commitLinks()
{
    if ((int) links.size() > kMaxLinks) links.resize ((size_t) kMaxLinks);
    for (size_t i = 0; i < linkSlots.size(); ++i)
    {
        auto& sl = linkSlots[i];
        sl.binding.store (-1, std::memory_order_relaxed);   // never let the audio thread see a half-written slot
        if (i >= links.size()) continue;
        auto it = bindingOf.find (links[i].paramId);
        if (it == bindingOf.end()) continue;
        sl.src.store (links[i].src, std::memory_order_relaxed);
        sl.amount.store (links[i].amount, std::memory_order_relaxed);
        sl.binding.store (it->second, std::memory_order_release);
    }
    apvts.state.setProperty ("modLinks", linksToText (links), nullptr);
    ++linksEpoch;
}

/// Every float parameter with an engine field can take modulation, except the modulators' own settings (an LFO
/// modulating an envelope would need a second pass) and the legacy knobs.
bool SaneProcessor::isModulatable (const juce::String& id) const
{
    if (bindingOf.find (id) == bindingOf.end()) return false;
    if (id.length() >= 2 && (id[0] == 'e' || id[0] == 'l') && juce::CharacterFunctions::isDigit (id[1])) return false;
    return true;
}

bool SaneProcessor::addModLink (int src, const juce::String& paramId, float amountPercent)
{
    if (src < 0 || src >= kNumModSources || (int) links.size() >= kMaxLinks || ! isModulatable (paramId)) return false;
    for (auto& l : links) if (l.src == src && l.paramId == paramId) return false;
    links.push_back ({ src, paramId, juce::jlimit (-100.0f, 100.0f, amountPercent) });
    commitLinks();
    return true;
}

void SaneProcessor::removeModLink (int src, const juce::String& paramId)
{
    links.erase (std::remove_if (links.begin(), links.end(), [&] (const ModLink& l) { return l.src == src && l.paramId == paramId; }), links.end());
    commitLinks();
}

void SaneProcessor::setModLinkAmount (int src, const juce::String& paramId, float amountPercent)
{
    for (auto& l : links)
        if (l.src == src && l.paramId == paramId) l.amount = juce::jlimit (-100.0f, 100.0f, amountPercent);
    commitLinks();
}

void SaneProcessor::clearModLinks() { links.clear(); commitLinks(); }

void SaneProcessor::setDefaultLinks()
{
    // What the fixed v0.2 "velocity -> position / key -> position / key -> colour" knobs did by default, as links:
    // hard hits land nearer the centre (like a drummer), high keys nearer the rim and a bit brighter.
    links = { { SrcVel, ids::stBase, -35.0f }, { SrcKey, ids::stBase, 42.0f }, { SrcKey, ids::exColor, 20.0f } };
    commitLinks();
}

std::vector<SaneProcessor::ModLink> SaneProcessor::linksFor (const juce::String& paramId) const
{
    std::vector<ModLink> r;
    for (auto& l : links) if (l.paramId == paramId) r.push_back (l);
    return r;
}

float SaneProcessor::liveOffset (const juce::String& paramId) const
{
    float o = 0.0f;
    for (size_t i = 0; i < links.size() && i < (size_t) kMaxLinks; ++i)
        if (links[i].paramId == paramId) o += engine.report.linkLive[i].load (std::memory_order_relaxed);
    return o;
}

/// v0.1 / v0.2 projects: the per-note "velocity -> X / key -> X" knobs become links with the same effect.
/// (Velocity was used as vel - 0.5 there; a link uses vel 0..1, so the base value shifts by half the old amount.)
void SaneProcessor::migrateLegacy()
{
    auto get = [this] (const char* id) { return value (id); };
    auto set = [this] (const char* id, float v) {
        auto& p = param (id);
        p.setValueNotifyingHost (p.convertTo0to1 (v));
    };
    const float stVel = get (ids::stVel), stKey = get (ids::stKey), keyCol = get (ids::exKeyColor);
    const float velRnd = get (ids::exVelRandom), velLen = get (ids::exVelLength);
    if (std::abs (stVel) > 1e-4f)
    {
        links.push_back ({ SrcVel, ids::stBase, juce::jlimit (-100.0f, 100.0f, stVel / 0.96f * 100.0f) });
        set (ids::stBase, juce::jlimit (0.0f, 0.96f, get (ids::stBase) - 0.5f * stVel));
    }
    if (std::abs (stKey) > 1e-4f) links.push_back ({ SrcKey, ids::stBase, juce::jlimit (-100.0f, 100.0f, stKey / 0.96f * 100.0f) });
    if (std::abs (keyCol) > 1e-4f) links.push_back ({ SrcKey, ids::exColor, keyCol * 50.0f });
    if (std::abs (velRnd) > 1e-4f)
    {
        links.push_back ({ SrcVel, ids::exRandom, juce::jlimit (-100.0f, 100.0f, velRnd * 200.0f) });
        set (ids::exRandom, juce::jlimit (0.0f, 1.0f, get (ids::exRandom) - velRnd));
    }
    if (std::abs (velLen) > 1e-4f) links.push_back ({ SrcVel, ids::exLength, velLen * 25.0f });   // approximate (the old one was x2^(..))
    for (auto* id : { ids::stVel, ids::stKey, ids::exKeyColor, ids::exVelRandom, ids::exVelLength }) set (id, 0.0f);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SaneProcessor(); }
