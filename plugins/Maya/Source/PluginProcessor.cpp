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
    for (int s = 0; s < maya::kSlots; ++s)
    {
        slotSrc[(size_t) s] = apvts.getRawParameterValue (maya::slotId (s, "src"));
        slotDst[(size_t) s] = apvts.getRawParameterValue (maya::slotId (s, "dst"));
        slotAmt[(size_t) s] = apvts.getRawParameterValue (maya::slotId (s, "amt"));
    }
    visual.bind (apvts);
    loadDefaultImages();
    startTimerHz (4);
}

MayaProcessor::~MayaProcessor()
{
    stopTimer();
    bus.release (sendOwner);
}

// Message thread, 4x a second: keeps this instance's SEND slot on the bus (claim / name / heartbeat).
void MayaProcessor::tickBus()
{
    const int send = juce::jlimit (0, 4, (int) sendParam->load());
    if (send == 0)
    {
        if (sendActive.exchange (0) != 0)
            bus.release (sendOwner);
        return;
    }
    if (bus.claim (sendOwner) < 0)
        return;
    if (sendActive.exchange (send) != send)
        bus.setName (sendOwner, "Send " + maya::sendChoices()[send]);
    bus.heartbeat (sendOwner);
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
    auto* sc = getBus (true, 1);
    return sc != nullptr && sc->isEnabled() && sc->getNumberOfChannels() > 0;
}

void MayaProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();

    // Read the inputs BEFORE anything is written: with in-place buses the sidechain may share channels
    // with the output (docs/LESSONS.md, "JUCE process buffer layout").
    auto mainIn = getBusBuffer (buffer, true, 0);
    const float* inL = mainIn.getNumChannels() > 0 ? mainIn.getReadPointer (0) : nullptr;
    const float* inR = mainIn.getNumChannels() > 1 ? mainIn.getReadPointer (1) : nullptr;
    const bool side = getBusCount (true) > 1 && hasSidechain() && getBusBuffer (buffer, true, 1).getNumChannels() > 0;
    auto sc = side ? getBusBuffer (buffer, true, 1) : juce::AudioBuffer<float>();
    const float* scL = side ? sc.getReadPointer (0) : nullptr;
    const float* scR = side && sc.getNumChannels() > 1 ? sc.getReadPointer (1) : nullptr;
    auto analyse = [&] (int start, int count)
    {
        if (count <= 0) return;
        if (inL != nullptr)
            localAnalyzer.process (inL + start, inR != nullptr ? inR + start : nullptr, count, localBands);
        if (scL != nullptr)
            sideAnalyzer.process (scL + start, scR != nullptr ? scR + start : nullptr, count, sideBands);
    };

    // Song position (videos with CLOCK = Song, and the export's frame moments).
    bool playing = false;
    double blockSecs = songPos.load();
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            playing = pos->getIsPlaying();
            if (auto secs = pos->getTimeInSeconds())
                blockSecs = *secs;
        }
    const double sr = getSampleRate() > 0 ? getSampleRate() : 48000.0;

    // VIDEO export: the analysis is cut at every video frame's moment, so each exported frame sees the
    // sound exactly up to its own instant (with FL's export the window draws it right there, while we wait).
    exporter.transport (playing, isNonRealtime(), sr);
    int done = 0;
    while (exporter.isRecording())
    {
        const int at = exporter.nextFrameOffset (n);
        if (at < 0) break;
        analyse (done, at - done);
        done = juce::jmax (done, at);
        songPos.store (blockSecs + done / sr);
        exporter.frameReached();
    }
    analyse (done, n - done);
    exporter.pushAudio (inL, inR, n);

    // Publish this track on the Ear bus if SEND is on (the timer claims and names the slot).
    const auto now = maya::nowMs();
    if (sendActive.load() != 0)
        if (auto* out = bus.bandsFor (sendOwner))
        {
            for (int k = 0; k < maya::kBands; ++k)
                (*out)[(size_t) k].store (localBands[(size_t) k].load (std::memory_order_relaxed), std::memory_order_relaxed);
            bus.touch (sendOwner, now);
        }
    lastProcessMs.store (now);
    songPos.store (blockSecs + n / sr);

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

juce::String MayaProcessor::listenerSource (int l) const
{
    const juce::SpinLock::ScopedLockType sl (sourceLock);
    return sources[(size_t) juce::jlimit (0, maya::kListeners - 1, l)];
}

void MayaProcessor::setListenerSource (int l, const juce::String& name)
{
    const juce::SpinLock::ScopedLockType sl (sourceLock);
    sources[(size_t) juce::jlimit (0, maya::kListeners - 1, l)] = name;
}

juce::String MayaProcessor::sourceDisplayName (const juce::String& name)
{
    if (name.isEmpty()) return "This track";
    if (name == kSideInput) return "Sidechain";
    return name;
}

void MayaProcessor::readBands (std::array<std::array<float, maya::kBands>, maya::kListeners>& store, maya::ListenerInputs& in)
{
    const auto now = maya::nowMs();
    bus.markViewer();
    // When the host stops calling processBlock (FL "smart disable"), our own bands would freeze: fade them.
    const bool live = now - lastProcessMs.load() < 300;
    std::array<juce::String, maya::kListeners> names;
    {
        const juce::SpinLock::ScopedLockType sl (sourceLock);
        names = sources;
    }
    for (int a = 0; a < maya::kListeners; ++a)
    {
        auto& dst = store[(size_t) a];
        const auto& n = names[(size_t) a];
        if (n.isEmpty() || n == kSideInput)
        {
            const auto& src = n.isEmpty() ? localBands : sideBands;
            for (int k = 0; k < maya::kBands; ++k)
                dst[(size_t) k] = live ? src[(size_t) k].load (std::memory_order_relaxed) : 0.0f;
        }
        else
        {
            bus.read (n, dst.data());   // silence if that Ear isn't there (yet)
        }
        for (int k = 0; k < maya::kBands; ++k)
            heard[(size_t) a][(size_t) k].store (dst[(size_t) k], std::memory_order_relaxed);
        in.bands[a] = dst.data();
    }
}

// ---- Modulation editing -----------------------------------------------------------------------------
void MayaProcessor::setParam (const juce::String& id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

int MayaProcessor::slotSource (int s) const { return juce::roundToInt (slotSrc[(size_t) s]->load()); }
int MayaProcessor::slotTarget (int s) const { return juce::roundToInt (slotDst[(size_t) s]->load()) - 1; }
float MayaProcessor::slotAmount (int s) const { return slotAmt[(size_t) s]->load(); }

std::vector<int> MayaProcessor::modulationsOf (int target) const
{
    std::vector<int> out;
    for (int s = 0; s < maya::kSlots; ++s)
        if (slotTarget (s) == target && slotSource (s) != maya::S_Off)
            out.push_back (s);
    return out;
}

int MayaProcessor::addModulation (int source, int target, float amount)
{
    int slot = -1;
    for (int s = 0; s < maya::kSlots && slot < 0; ++s)
        if (slotSource (s) == source && slotTarget (s) == target)
            slot = s;
    // A free slot: no source or no target.
    for (int s = 0; s < maya::kSlots && slot < 0; ++s)
        if (slotSource (s) == maya::S_Off || slotTarget (s) < 0)
            slot = s;
    if (slot < 0)
        return -1;
    setParam (maya::slotId (slot, "src"), (float) source);
    setParam (maya::slotId (slot, "dst"), (float) (target + 1));
    setParam (maya::slotId (slot, "amt"), amount);
    return slot;
}

void MayaProcessor::setModulationAmount (int s, float amount)
{
    setParam (maya::slotId (s, "amt"), juce::jlimit (-1.0f, 1.0f, amount));
}

void MayaProcessor::removeModulation (int s)
{
    setParam (maya::slotId (s, "src"), (float) maya::S_Off);
    setParam (maya::slotId (s, "dst"), 0.0f);
    setParam (maya::slotId (s, "amt"), 0.0f);
}

juce::String MayaProcessor::autoRouteEars()
{
    using namespace maya;
    // Roles by name. Order = priority when there are more Ears than listeners.
    struct Role { const char* name; juce::StringArray words; };
    static const Role roles[] = {
        { "kick",  { "kick", "bd", "bassdrum", "bass drum", "kck" } },
        { "bass",  { "bass", "sub", "808", "reese" } },
        { "hats",  { "hat", "hh", "hihat", "ride", "shaker", "cymbal", "perc", "top" } },
        { "snare", { "snare", "clap", "sd", "rim" } },
        { "vocal", { "vox", "vocal", "voice", "voc" } },
        { "lead",  { "lead", "synth", "arp", "pluck", "acid", "303" } },
        { "pad",   { "pad", "atmo", "drone", "chord", "string" } },
    };
    auto roleOf = [&] (const juce::String& n) -> int
    {
        const auto low = n.toLowerCase();
        for (int r = 0; r < (int) std::size (roles); ++r)
            for (auto& w : roles[r].words)
            {
                // 2-letter ones ("bd", "sd", "hh") only as whole words, longer ones anywhere ("Kick 2", "SubBass", "Hats").
                if (w.length() <= 2 ? juce::StringArray::fromTokens (low, " _-.0123456789", "").contains (w) : low.contains (w))
                    return r;
            }
        return -1;
    };
    // "bass drum" must count as kick, not bass: roles are checked in order, kick first.
    std::vector<std::pair<int, juce::String>> found;   // (role, name)
    for (auto& e : bus.list())
        if (! e.name.startsWith ("Send "))
            found.push_back ({ roleOf (e.name), e.name });
    if (found.empty())
        return "No Maya Ear found. Put MAYA EAR on the tracks (kick, bass, hats...) first.";
    std::stable_sort (found.begin(), found.end(), [] (auto& a, auto& b)
                      { return (a.first < 0 ? 99 : a.first) < (b.first < 0 ? 99 : b.first); });
    if (found.size() > (size_t) kListeners)
        found.resize ((size_t) kListeners);

    // Clear every listener slot (keep Slow wave / Drift routes).
    for (int s = 0; s < kSlots; ++s)
        if (const int src = slotSource (s); src >= S_L1 && src <= S_L4)
            removeModulation (s);

    juce::StringArray done;
    for (size_t i = 0; i < found.size(); ++i)
    {
        const int a = (int) i, src = S_L1 + a, role = found[i].first;
        setListenerSource (a, found[i].second);
        // The Ear's track is already just that sound: listen to all of it.
        setParam (listenerId (a, "freq"), 630.0f);
        setParam (listenerId (a, "width"), 10.0f);
        setParam (listenerId (a, "range"), 24.0f);
        setParam (listenerId (a, "attack"), 2.0f);
        struct R { int target; float amt; };
        std::vector<R> routes;
        int mode = 0;
        float release = 250.0f;
        juce::String what;
        switch (role)
        {
            case 0: mode = 1; release = 180.0f; what = "pumps the picture";
                routes = { { targetIndex (1, L_size), 0.25f }, { G_zoom, 0.12f }, { G_flash, 0.08f }, { targetIndex (1, L_explode), 0.06f } }; break;
            case 1: mode = 0; release = 350.0f; what = "brings light and dark";
                routes = { { G_exposure, 0.30f }, { G_bloom, 0.25f }, { targetIndex (0, L_flow), 0.40f }, { targetIndex (0, L_light), 0.30f } }; break;
            case 2: mode = 1; release = 90.0f; what = "throws the front layer + glitches on top";
                routes = { { targetIndex (2, L_light), 0.70f }, { targetIndex (1, L_glitch), 0.30f }, { G_chroma, 0.30f } }; break;
            case 3: mode = 1; release = 150.0f; what = "explodes + shakes";
                routes = { { targetIndex (1, L_explode), 0.18f }, { G_shake, 0.25f } }; break;
            case 4: mode = 0; release = 400.0f; what = "swirls + colours";
                routes = { { targetIndex (1, L_swirl), 0.30f }, { targetIndex (1, L_hue), 0.20f } }; break;
            case 5: mode = 0; release = 250.0f; what = "liquid + rainbow";
                routes = { { targetIndex (1, L_liquid), 0.30f }, { G_rainbow, 0.25f } }; break;
            case 6: mode = 0; release = 800.0f; what = "trails + journey";
                routes = { { G_trails, 0.25f }, { G_journey, 0.30f } }; break;
            default: mode = 0; release = 250.0f; what = "swirls";
                routes = { { targetIndex (1, L_swirl), 0.20f } }; break;
        }
        setParam (listenerId (a, "mode"), (float) mode);
        setParam (listenerId (a, "release"), release);
        for (auto& r : routes)
            addModulation (src, r.target, r.amt);
        done.add (found[i].second + " " + what);
    }
    return "Listeners: " + done.joinIntoString (", ") + ".";
}

void MayaProcessor::resetPosition (int l)
{
    using namespace maya;
    for (int p : { L_x, L_y, L_z, L_scale, L_tilt, L_turn, L_spin })
        if (auto* prm = apvts.getParameter (layerId (l, p)))
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->getDefaultValue());
            prm->endChangeGesture();
        }
    visual.resetSpinAngle (l);
}

// ---- Images -----------------------------------------------------------------------------------------
void MayaProcessor::loadDefaultImages()
{
    // Plain start (user 2026-12-17): one picture on layer 1 so the window shows that it works, every
    // other slot empty. The built-ins stay one click away in each slot's menu.
    for (int l = 0; l < maya::kLayers; ++l)
        for (int s = 0; s < maya::kImages; ++s)
            media.clear (l, s);
    media.setStill (0, 0, maya::cachedBuiltin (2));
}

// ---- State ----------------------------------------------------------------------------------------
// Parameters as usual, plus <IMAGES> (see MediaBank::writeState): pictures travel inside the project,
// videos by file path, each with its ADJUST settings.
void MayaProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    auto xml = state.createXml();
    media.writeState (*xml->createNewChildElement ("IMAGES"));
    exporter.getSettings().toXml (*xml->createNewChildElement ("EXPORT"));
    auto* ls = xml->createNewChildElement ("LISTENERS");
    for (int a = 0; a < maya::kListeners; ++a)
    {
        auto* e = ls->createNewChildElement ("L");
        e->setAttribute ("i", a);
        e->setAttribute ("src", listenerSource (a));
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
    if (auto* e = xml->getChildByName ("EXPORT"))
    {
        exporter.setSettings (maya::ExportSettings::fromXml (*e));
        xml->removeChildElement (e, true);
    }
    std::unique_ptr<juce::XmlElement> ls;
    if (auto* e = xml->getChildByName ("LISTENERS"))
    {
        ls = std::make_unique<juce::XmlElement> (*e);
        xml->removeChildElement (e, true);
    }
    // Listener inputs. v0.1/v0.2 projects stored them as a parameter "A<n>_input" (0 this track,
    // 1 sidechain, 2-5 send A-D): translate those into names.
    for (int a = 0; a < maya::kListeners; ++a)
    {
        juce::String src;
        if (ls != nullptr)
        {
            for (auto* e : ls->getChildIterator())
                if (e->getIntAttribute ("i", -1) == a)
                    src = e->getStringAttribute ("src");
        }
        else
        {
            for (auto* e : xml->getChildIterator())
                if (e->getStringAttribute ("id") == maya::listenerId (a, "input"))
                {
                    const int v = juce::roundToInt (e->getDoubleAttribute ("value"));
                    src = v == 1 ? juce::String (kSideInput) : v >= 2 && v <= 5 ? "Send " + maya::sendChoices()[v - 1] : juce::String();
                }
        }
        setListenerSource (a, src);
    }
    // Projects from before v0.4 have no MORPH / MORPH TIME: give them the old behaviour (Fly, IMAGE follows at
    // once) instead of the new defaults (Crawl, 1.5 s), so their IMAGE automation looks as it did.
    bool hasMorph = false;
    for (auto* e : xml->getChildIterator())
        hasMorph = hasMorph || e->getStringAttribute ("id") == maya::layerId (0, maya::L_morphTime);
    if (! hasMorph && xml->hasTagName (apvts.state.getType()))
        for (int l = 0; l < maya::kLayers; ++l)
        {
            auto* t = xml->createNewChildElement ("PARAM");
            t->setAttribute ("id", maya::layerId (l, maya::L_morphTime));
            t->setAttribute ("value", 0.0);
            auto* m = xml->createNewChildElement ("PARAM");
            m->setAttribute ("id", maya::layerChoiceId (l, "morph"));
            m->setAttribute ("value", 1.0);   // Fly
        }
    if (xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
    if (imgs != nullptr)
        media.readState (*imgs);
}

juce::AudioProcessorEditor* MayaProcessor::createEditor() { return new MayaEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MayaProcessor(); }
