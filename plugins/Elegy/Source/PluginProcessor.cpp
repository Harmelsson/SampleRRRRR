#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <map>
#include "Presets.h"

using namespace elegy;

ElegyProcessor::ElegyProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "ElegyState", createParameterLayout())
{
    for (auto& h : uiHz) h.store (0.0f);
    for (auto& e : uiExact) e.store (false);
    for (auto& h : uiKeyHits) h.store (0);
    for (auto& d : uiKeyDown) d.store (false);
    serviceMessageThread(); // timbre-matched scale + first tuning table
    startTimerHz (10);
}

bool ElegyProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void ElegyProcessor::prepareToPlay (double sampleRate, int)
{
    sampleRateNow = sampleRate;
    engine.setParams (readParams());
    engine.prepare (sampleRate);
    rebuildBoard (true);
    safety.prepare (sampleRate);
    tableValid = false;
}

void ElegyProcessor::rebuildBoard (bool now)
{
    const int c = (int) value (ids::character), seed = (int) value (ids::seed), mic = (int) value (ids::mic);
    auto& conv = engine.boardConvolver();
    auto set = conv.build (makeBoardSet (characterSpec (c), seed, mic, sampleRateNow));
    if (now) conv.setNow (std::move (set));
    else conv.publish (std::move (set));
    boardChar = c;
    boardSeed = seed;
    boardMic = mic;
}

elegy::TuningParams ElegyProcessor::tuningParams() const
{
    TuningParams tp;
    tp.mode = (int) value (ids::tuneMode);
    tp.edoSteps = (int) value (ids::edoSteps);
    tp.period = value (ids::period);
    tp.refKey = (int) value (ids::refKey);
    tp.refHz = value (ids::refHz);
    tp.root = (int) value (ids::root);
    tp.generator = value (ids::generator);
    tp.harmonic = (int) value (ids::harmonic);
    tp.layout = (int) value (ids::layout);
    return tp;
}

void ElegyProcessor::serviceMessageThread()
{
    const int c = (int) value (ids::character), seed = (int) value (ids::seed), mic = (int) value (ids::mic);
    if (boardChar >= 0 && (c != boardChar || seed != boardSeed || mic != boardMic)) rebuildBoard (false);
    engine.boardConvolver().collectGarbage();
    // Timbre-matched tuning follows the stiffness (live: the notes glide to the new scale).
    const int steps = (int) value (ids::edoSteps);
    const float stiff = value (ids::stiffness);
    if (steps != timbreSteps || std::abs (stiff - timbreStiff) > 0.05f)
    {
        timbreSteps = steps; timbreStiff = stiff;
        computeTimbreScale (stiff / 100.0, steps, timbre);
        rebuildSourceFromState();
    }
}

std::vector<double> ElegyProcessor::timbreNotes() const
{
    std::vector<double> v;
    for (int i = 0; i < timbre.timbreCount; ++i) v.push_back (timbre.timbreCents[(size_t) i]);
    return v;
}

EngineParams ElegyProcessor::readParams() const
{
    EngineParams p;
    p.character = (int) value (ids::character);
    p.seed = (int) value (ids::seed);
    p.mic = (int) value (ids::mic);
    p.hardness = value (ids::hardness) / 100.0f;
    p.dynamics = value (ids::dynamics) / 100.0f;
    p.lid = value (ids::lid) / 100.0f;
    p.sustain = value (ids::sustain) / 100.0f;
    p.unison = value (ids::unison) / 100.0f;
    p.stiffness = value (ids::stiffness) / 100.0f;
    p.stretch = value (ids::stretch) / 100.0f;
    p.bloom = value (ids::bloom) / 100.0f;
    p.damper = value (ids::damper) / 100.0f;
    p.hammerNoise = value (ids::hammerNoise) / 100.0f;
    p.mechanics = value (ids::mechanics) / 100.0f;
    p.life = value (ids::life) / 100.0f;
    p.distance = value (ids::distance) / 100.0f;
    p.width = value (ids::width) / 100.0f;
    p.reverb = value (ids::reverb) / 100.0f;
    p.size = value (ids::size) / 100.0f;
    p.decay = value (ids::decay);
    p.predelay = value (ids::predelay);
    p.hallTone = value (ids::hallTone) / 100.0f;
    p.lush = value (ids::lush) / 100.0f;
    p.shimmer = value (ids::shimmer) / 100.0f;
    p.volumeDb = value (ids::volume);
    return p;
}

void ElegyProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn())
    {
        const int k = m.getNoteNumber();
        engine.noteOn (k, m.getFloatVelocity());
        lastKey.store (k);
        uiKeyHits[(size_t) k].fetch_add (1);
        uiKeyDown[(size_t) k].store (true);
    }
    else if (m.isNoteOff())
    {
        engine.noteOff (m.getNoteNumber());
        uiKeyDown[(size_t) m.getNoteNumber()].store (false);
    }
    else if (m.isController())
    {
        const int cc = m.getControllerNumber();
        const float v = (float) m.getControllerValue() / 127.0f;
        if (cc == 64) { engine.setPedal (v); uiPedal.store (v); }
        else if (cc == 66) { const bool on = v >= 0.5f; if (on != sostenuto) { sostenuto = on; engine.setSostenuto (on); } }
        else if (cc == 67) { soft = v >= 0.5f; engine.setSoftPedal (soft); }
        else if (cc == 120 || cc == 123)
        {
            engine.allNotesOff();
            for (auto& d : uiKeyDown) d.store (false);
        }
    }
    else if (m.isPitchWheel())
    {
        pitchWheel = m.getPitchWheelValue();
        engine.setBendCents ((pitchWheel - 8192) / 8192.0 * value (ids::bendRange) * 100.0);
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff())
        engine.allNotesOff();
}

void ElegyProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    if (n == 0) return;

    // Clicks on the editor's keyboard join the host's MIDI.
    uiKeys.processNextMidiBuffer (midi, 0, n, true);

    // Tuning: take a new source if the message thread published one; rebuild the table if anything changed.
    {
        const int ver = sourceVersion.load();
        if (ver != audioSourceVersion)
        {
            const juce::SpinLock::ScopedTryLockType lock (sourceLock);
            if (lock.isLocked())
            {
                audioSource = pendingSource;
                audioSourceVersion = ver;
                tableValid = false;
            }
        }
        const TuningParams tp = tuningParams();
        if (! tableValid || ! (tp == lastTp))
        {
            std::array<double, 128> hz {};
            std::array<bool, 128> exact {};
            buildTable (audioSource, tp, hz);
            for (size_t k = 0; k < 128; ++k)
            {
                exact[k] = audioSource.overrideHz[k] > 0.0;
                uiHz[k].store ((float) hz[k]);
                uiExact[k].store (exact[k]);
            }
            engine.setTuning (hz, exact);
            lastTp = tp;
            tableValid = true;
        }
    }
    engine.setParams (readParams());
    // Bend range is live too.
    engine.setBendCents ((pitchWheel - 8192) / 8192.0 * value (ids::bendRange) * 100.0);

    float* L = buffer.getWritePointer (0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    std::array<float, 512> tmpR {};
    int pos = 0;
    auto renderTo = [&] (int end)
    {
        while (pos < end)
        {
            const int m = std::min (end - pos, 512);
            engine.render (L + pos, R != nullptr ? R + pos : tmpR.data(), m);
            if (R == nullptr)
                for (int i = 0; i < m; ++i) L[pos + i] = 0.5f * (L[pos + i] + tmpR[(size_t) i]);
            pos += m;
        }
    };
    for (const auto meta : midi)
    {
        renderTo (std::clamp (meta.samplePosition, 0, n));
        handleMidi (meta.getMessage());
    }
    renderTo (n);

    safety.process (buffer); // never bypassable (hearing safety)
    meterOut.store (buffer.getMagnitude (0, n));
    uiVoices.store (engine.activeVoices());
}

// ---- tuning (message thread) -------------------------------------------------------------------------
void ElegyProcessor::publishSource (const TuningSource& s)
{
    {
        const juce::SpinLock::ScopedLockType lock (sourceLock);
        pendingSource = s;
    }
    sourceVersion.fetch_add (1);
}

TuningSource ElegyProcessor::sourceFromState() const
{
    TuningSource s;
    const auto scl = apvts.state.getProperty ("sclText").toString();
    if (scl.isNotEmpty()) loadScl (s, scl.toStdString());
    const auto kbm = apvts.state.getProperty ("kbmText").toString();
    if (kbm.isNotEmpty()) s.kbm = parseKbm (kbm.toStdString());
    const auto tun = apvts.state.getProperty ("tunText").toString();
    if (tun.isNotEmpty()) s.tunValid = parseTun (tun.toStdString(), s.tunHz);
    // Overrides: "key=hz;key=hz"
    juce::StringArray items;
    items.addTokens (apvts.state.getProperty ("keyHz").toString(), ";", "");
    for (auto& it : items)
    {
        const int k = it.upToFirstOccurrenceOf ("=", false, false).getIntValue();
        const double hz = it.fromFirstOccurrenceOf ("=", false, false).getDoubleValue();
        if (k >= 0 && k < 128 && hz > 0.0) s.overrideHz[(size_t) k] = hz;
    }
    s.timbreCount = timbre.timbreCount;
    s.timbreCents = timbre.timbreCents;
    s.timbrePeriod = timbre.timbrePeriod;
    return s;
}

void ElegyProcessor::rebuildSourceFromState()
{
    const TuningSource s = sourceFromState();
    publishSource (s);
    // Show the table right away, even before audio runs (UI before playback, tests).
    const TuningParams tp = tuningParams();
    std::array<double, 128> hz {};
    buildTable (s, tp, hz);
    for (size_t k = 0; k < 128; ++k) { uiHz[k].store ((float) hz[k]); uiExact[k].store (s.overrideHz[k] > 0.0); }
}

juce::String ElegyProcessor::exportTuning (const juce::File& f)
{
    // Tunings found here (calculated ones especially) should be usable elsewhere: Seed and Strand read .scl,
    // most microtonal synths read .scl or .tun. Keys set by hand only exist per key, so they go into the .tun.
    const TuningSource src = sourceFromState();
    const TuningParams tp = tuningParams();
    const auto name = f.getFileNameWithoutExtension();
    juce::StringArray written;
    juce::String scl;
    if (tp.mode == ScalaFile && apvts.state.getProperty ("sclText").toString().isNotEmpty())
        scl = apvts.state.getProperty ("sclText").toString();
    else
    {
        ScaleDef sc;
        if (scaleFor (src, tp, sc) && sc.count > 0)
        {
            scl << "! " << name << ".scl\n!\n"
                << "Elegy export: " << tuneModeNames()[tp.mode] << ", " << sc.count << " notes, period "
                << juce::String (sc.period, 3) << " c\n " << sc.count << "\n!\n";
            for (int i = 1; i < sc.count; ++i) scl << " " << juce::String (sc.notes[(size_t) i], 6) << "\n";
            scl << " " << juce::String (sc.period, 6) << "\n";
        }
    }
    if (scl.isNotEmpty() && f.withFileExtension ("scl").replaceWithText (scl)) written.add (name + ".scl");
    std::array<double, 128> hz {};
    buildTable (src, tp, hz);
    juce::String tun;
    tun << "; " << name << ".tun - exported by Elegy " << kVersion << " (every key's frequency, hand-set keys included)\n"
        << "[Tuning]\n";
    for (int k = 0; k < 128; ++k)
        if (hz[(size_t) k] > 0.0) tun << "note " << k << " = " << juce::String (1200.0 * std::log2 (hz[(size_t) k] / 8.1757989156), 4) << "\n";
    tun << "\n[Exact Tuning]\nbasefreq = 8.1757989156\n";
    for (int k = 0; k < 128; ++k)
        if (hz[(size_t) k] > 0.0) tun << "note " << k << " = " << juce::String (hz[(size_t) k], 6) << "\n";
    if (f.withFileExtension ("tun").replaceWithText (tun)) written.add (name + ".tun");
    if (written.isEmpty()) return "Could not write to " + f.getParentDirectory().getFullPathName();
    return "Exported " + written.joinIntoString (" + ") + " to " + f.getParentDirectory().getFullPathName();
}

juce::String ElegyProcessor::loadTuningFile (const juce::File& f)
{
    if (! f.existsAsFile()) return "File not found.";
    if (f.getSize() > 2 * 1024 * 1024) return "File too big for a tuning file.";
    return loadTuningText (f.getFileName(), f.loadFileAsString());
}

juce::String ElegyProcessor::loadTuningText (const juce::String& fileName, const juce::String& text)
{
    const auto ext = fileName.fromLastOccurrenceOf (".", false, false).toLowerCase();
    auto* mode = apvts.getParameter (ids::tuneMode);
    if (ext == "scl")
    {
        TuningSource t;
        if (! loadScl (t, text.toStdString())) return "Not a usable .scl scale.";
        apvts.state.setProperty ("sclText", text, nullptr);
        apvts.state.setProperty ("sclName", fileName, nullptr);
        mode->setValueNotifyingHost (mode->convertTo0to1 ((float) ScalaFile));
    }
    else if (ext == "kbm")
    {
        if (! parseKbm (text.toStdString()).valid) return "Not a usable .kbm keyboard mapping.";
        apvts.state.setProperty ("kbmText", text, nullptr);
        apvts.state.setProperty ("kbmName", fileName, nullptr);
    }
    else if (ext == "tun")
    {
        std::array<double, 128> hz {};
        if (! parseTun (text.toStdString(), hz)) return "Not a usable .tun file (needs [Tuning] or [Exact Tuning] notes).";
        apvts.state.setProperty ("tunText", text, nullptr);
        apvts.state.setProperty ("tunName", fileName, nullptr);
        mode->setValueNotifyingHost (mode->convertTo0to1 ((float) TunFile));
    }
    else
        return "Unknown file type (use .scl, .kbm or .tun).";
    rebuildSourceFromState();
    return {};
}

void ElegyProcessor::clearTuningFiles()
{
    for (auto id : { "sclText", "sclName", "kbmText", "kbmName", "tunText", "tunName" })
        apvts.state.removeProperty (id, nullptr);
    auto* mode = apvts.getParameter (ids::tuneMode);
    mode->setValueNotifyingHost (mode->convertTo0to1 ((float) Equal));
    rebuildSourceFromState();
}

juce::String ElegyProcessor::sclDescription() const
{
    const auto t = apvts.state.getProperty ("sclText").toString();
    if (t.isEmpty()) return {};
    return juce::String (xen::parseScl (t.toStdString()).description).trim();
}

double ElegyProcessor::keyOverride (int key) const
{
    juce::StringArray items;
    items.addTokens (apvts.state.getProperty ("keyHz").toString(), ";", "");
    for (auto& it : items)
        if (it.upToFirstOccurrenceOf ("=", false, false).getIntValue() == key)
            return it.fromFirstOccurrenceOf ("=", false, false).getDoubleValue();
    return 0.0;
}

void ElegyProcessor::setKeyHz (int key, double hz)
{
    if (key < 0 || key > 127) return;
    std::map<int, double> m;
    juce::StringArray items;
    items.addTokens (apvts.state.getProperty ("keyHz").toString(), ";", "");
    for (auto& it : items)
    {
        const int k = it.upToFirstOccurrenceOf ("=", false, false).getIntValue();
        const double h = it.fromFirstOccurrenceOf ("=", false, false).getDoubleValue();
        if (it.isNotEmpty() && k >= 0 && k < 128 && h > 0.0) m[k] = h;
    }
    if (hz > 0.0) m[key] = std::clamp (hz, 1.0, 20000.0);
    else m.erase (key);
    juce::String out;
    for (auto& [k, h] : m) out << k << "=" << juce::String (h, 6) << ";";
    apvts.state.setProperty ("keyHz", out, nullptr);
    rebuildSourceFromState();
}

void ElegyProcessor::clearAllKeys()
{
    apvts.state.removeProperty ("keyHz", nullptr);
    rebuildSourceFromState();
}

// ---- presets -------------------------------------------------------------------------------------------
juce::File ElegyProcessor::userPresetFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Partial").getChildFile ("Elegy Presets");
}

void ElegyProcessor::setSoundValues (const std::map<juce::String, float>& values)
{
    // Sound parameters only: the tuning (and hand-set keys) stays, so presets can be browsed in any tuning.
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            const auto id = rp->getParameterID();
            if (isTuningParam (id)) continue;
            const auto it = values.find (id);
            const float plain = it != values.end() ? it->second : rp->convertFrom0to1 (rp->getDefaultValue());
            rp->setValueNotifyingHost (rp->convertTo0to1 (plain));
        }
}

void ElegyProcessor::applyFactoryPreset (int index)
{
    const auto& list = factoryPresets();
    if (index < 0 || index >= (int) list.size()) return;
    std::map<juce::String, float> v;
    for (auto& kv : list[(size_t) index].values) v[kv.first] = kv.second;
    setSoundValues (v);
    apvts.state.setProperty ("presetName", list[(size_t) index].name, nullptr);
}

bool ElegyProcessor::saveUserPreset (const juce::File& f)
{
    juce::XmlElement x ("ElegyPreset");
    x.setAttribute ("version", kVersion);
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
            if (! isTuningParam (rp->getParameterID()))
            {
                auto* e = x.createNewChildElement ("PARAM");
                e->setAttribute ("id", rp->getParameterID());
                e->setAttribute ("value", rp->convertFrom0to1 (rp->getValue()));
            }
    f.getParentDirectory().createDirectory();
    if (! x.writeTo (f)) return false;
    apvts.state.setProperty ("presetName", f.getFileNameWithoutExtension(), nullptr);
    return true;
}

bool ElegyProcessor::loadUserPreset (const juce::File& f)
{
    const auto x = juce::XmlDocument::parse (f);
    if (x == nullptr || ! x->hasTagName ("ElegyPreset")) return false;
    std::map<juce::String, float> v;
    for (auto* e : x->getChildWithTagNameIterator ("PARAM"))
        v[e->getStringAttribute ("id")] = (float) e->getDoubleAttribute ("value");
    setSoundValues (v);
    apvts.state.setProperty ("presetName", f.getFileNameWithoutExtension(), nullptr);
    return true;
}

// ---- state ---------------------------------------------------------------------------------------------
void ElegyProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void ElegyProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            rebuildSourceFromState();
        }
}

juce::AudioProcessorEditor* ElegyProcessor::createEditor() { return new ElegyEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ElegyProcessor(); }
