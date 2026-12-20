#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace nebula;

NebulaProcessor::NebulaProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      juce::Thread ("Nebula loader"),
      apvts (*this, nullptr, "NebulaState", createParameterLayout())
{
    formats.registerBasicFormats();
    engine.setCanvas (&canvas);
    startThread();
    loadFile ({}); // the built-in sound, so Nebula plays before any sample is dropped in
}

NebulaProcessor::~NebulaProcessor()
{
    signalThreadShouldExit();
    notify();
    stopThread (4000);
}

bool NebulaProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void NebulaProcessor::prepareToPlay (double sampleRate, int)
{
    engine.setParams (readParams());
    engine.prepare (sampleRate);
    setLatencySamples (engine.latency()); // FL shifts the track so notes from the piano roll land in time
    outGain.reset (sampleRate, 0.03);
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (value (ids::out)));
    safety.prepare (sampleRate);
    // A sample may already have been analysed before the host started audio: (re)install it.
    const juce::SpinLock::ScopedLockType sl (handoff);
    if (pending == nullptr && uiAnalysis != nullptr) { pending = uiAnalysis; pendingFlag.store (true); }
}

void NebulaProcessor::setValue (const juce::String& id, float plain)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (plain));
        p->endChangeGesture();
    }
}

Params NebulaProcessor::readParams() const
{
    Params p;
    p.speed = value (ids::speed);
    p.curveDepth = value (ids::curve) / 100.0f;
    p.cloud = value (ids::cloud) / 100.0f;
    p.tune = value (ids::tune);
    p.paintDepth = value (ids::paint) / 100.0f;
    p.release = value (ids::release);
    p.loop = value (ids::loop) > 0.5f;
    p.start = value (ids::start) / 100.0f;
    p.end = value (ids::end) / 100.0f;
    p.drift = value (ids::drift) / 100.0f;
    for (int w = 0; w < kWells; ++w)
    {
        auto& wl = p.wells[(size_t) w];
        wl.x = value (ids::well (w, "x"));
        wl.y = value (ids::well (w, "y"));
        wl.force = value (ids::well (w, "force")) / 100.0f;
        wl.size = value (ids::well (w, "size")) / 100.0f;
    }
    return p;
}

void NebulaProcessor::installPendingAnalysis()
{
    if (! pendingFlag.load()) return;
    const juce::SpinLock::ScopedTryLockType sl (handoff);
    // `retired` still full = the loader thread hasn't freed the previous one yet: try again next block, so big
    // memory is never freed here on the audio thread.
    if (! sl.isLocked() || pending == nullptr || retired != nullptr) return;
    retired = engine.swapAnalysis (std::move (pending));
    pending.reset();
    pendingFlag.store (false);
    installed.store (true);
}

void NebulaProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int numCh = std::min (2, buffer.getNumChannels());
    buffer.clear();
    if (n == 0 || numCh == 0) return;

    installPendingAnalysis();
    engine.setParams (readParams());
    engine.setScrub (scrubPos.load());
    if (const int cmd = previewCmd.exchange (0); cmd == 1) engine.noteOn (60, 0.8f);
    else if (cmd == 2) engine.noteOff (60);

    float* ptr[2] = { buffer.getWritePointer (0), buffer.getWritePointer (numCh > 1 ? 1 : 0) };
    float mono[2048];
    int pos = 0;
    auto render = [&] (int upTo)
    {
        while (pos < upTo)
        {
            const int len = upTo - pos;
            if (numCh == 2)
            {
                float* p[2] = { ptr[0] + pos, ptr[1] + pos };
                engine.process (p, 2, len);
                pos = upTo;
            }
            else
            {
                // mono output: render stereo in chunks and fold down
                const int chunk = std::min (len, 1024);
                float* p[2] = { mono, mono + 1024 };
                engine.process (p, 2, chunk);
                for (int i = 0; i < chunk; ++i) ptr[0][pos + i] = 0.5f * (mono[i] + mono[1024 + i]);
                pos += chunk;
            }
        }
    };
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        render (std::clamp (meta.samplePosition, 0, n));
        if (m.isNoteOn()) engine.noteOn (m.getNoteNumber(), m.getFloatVelocity());
        else if (m.isNoteOff()) engine.noteOff (m.getNoteNumber());
        else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
    }
    render (n);

    outGain.setTargetValue (juce::Decibels::decibelsToGain (value (ids::out)));
    for (int i = 0; i < n; ++i)
    {
        const float g = outGain.getNextValue();
        for (int c = 0; c < numCh; ++c) buffer.getWritePointer (c)[i] *= g;
    }
    safety.process (buffer); // hearing safety: never bypassable
}

// ================================================================================================
// Loading (background thread)

void NebulaProcessor::loadFile (const juce::File& f)
{
    {
        const juce::ScopedLock sl (requestLock);
        requestedFile = f;
    }
    requestPending.store (true);
    busy.store (true);
    notify();
}

std::shared_ptr<const Analysis> NebulaProcessor::getAnalysis() const
{
    const juce::SpinLock::ScopedLockType sl (handoff);
    return uiAnalysis;
}

juce::String NebulaProcessor::getProblem() const
{
    const juce::ScopedLock sl (requestLock);
    return problem;
}

void NebulaProcessor::run()
{
    while (! threadShouldExit())
    {
        {
            // free whatever the audio thread retired (big memory is never freed on the audio thread)
            std::shared_ptr<const Analysis> drop;
            const juce::SpinLock::ScopedLockType sl (handoff);
            if (retired != nullptr && retired != uiAnalysis) drop = std::move (retired);
            retired.reset();
        }
        if (! requestPending.load())
        {
            busy.store (false);
            wait (500);
            continue;
        }
        juce::File file;
        {
            const juce::ScopedLock sl (requestLock);
            file = requestedFile;
            requestPending.store (false);
        }
        busy.store (true);
        progress.store (0.0f);

        juce::AudioBuffer<float> audio;
        double sr = 48000.0;
        bool truncated = false, demo = false;
        juce::String why;
        if (file != juce::File())
        {
            std::unique_ptr<juce::AudioFormatReader> reader (file.existsAsFile() ? formats.createReaderFor (file) : nullptr);
            if (reader != nullptr && reader->lengthInSamples > 0 && reader->sampleRate > 1000.0)
            {
                sr = reader->sampleRate;
                const auto maxLen = (juce::int64) (kMaxSeconds * sr);
                truncated = reader->lengthInSamples > maxLen;
                const int len = (int) std::min (reader->lengthInSamples, maxLen);
                const int ch = (int) std::clamp<unsigned int> (reader->numChannels, 1u, 2u);
                audio.setSize (ch, len);
                reader->read (&audio, 0, len, 0, true, ch > 1);
            }
            else
                why = (file.existsAsFile() ? "Could not read " : "File not found: ") + file.getFileName() + " - playing the built-in sound.";
        }
        if (audio.getNumSamples() == 0)
        {
            audio = makeDemoSound (sr);
            demo = true;
        }
        auto a = analyse (audio, sr, [this] { return threadShouldExit() || requestPending.load(); },
                          [this] (float p) { progress.store (p); });
        if (a == nullptr) continue; // a newer request (or shutdown) came in
        a->name = demo ? "Built-in sound (drop a sample here)" : file.getFileName().toStdString();
        a->path = demo ? std::string() : file.getFullPathName().toStdString();
        a->truncated = truncated;
        a->isDemo = demo;
        {
            const juce::ScopedLock sl (requestLock);
            problem = why;
            loadedFile = demo ? juce::File() : file;
        }
        {
            const juce::SpinLock::ScopedLockType sl (handoff);
            uiAnalysis = a;
            pending = a;
            pendingFlag.store (true);
        }
        if (! requestPending.load()) busy.store (false);
    }
}

// ================================================================================================
// GROW

NebulaProcessor::Genome NebulaProcessor::capture() const
{
    Genome g;
    for (int w = 0; w < kWells; ++w)
    {
        g.wells[(size_t) (w * 4 + 0)] = value (ids::well (w, "x"));
        g.wells[(size_t) (w * 4 + 1)] = value (ids::well (w, "y"));
        g.wells[(size_t) (w * 4 + 2)] = value (ids::well (w, "force"));
        g.wells[(size_t) (w * 4 + 3)] = value (ids::well (w, "size"));
    }
    g.cloud = value (ids::cloud);
    g.speed = value (ids::speed);
    g.drift = value (ids::drift);
    for (auto& t : canvas.tone) g.tone.push_back (t.load());
    for (auto& s : canvas.stretch) g.stretch.push_back (s.load());
    for (auto& c : canvas.curve) g.curve.push_back (c.load());
    return g;
}

void NebulaProcessor::applyGenome (const Genome& g)
{
    for (int w = 0; w < kWells; ++w)
    {
        setValue (ids::well (w, "x"), g.wells[(size_t) (w * 4 + 0)]);
        setValue (ids::well (w, "y"), g.wells[(size_t) (w * 4 + 1)]);
        setValue (ids::well (w, "force"), g.wells[(size_t) (w * 4 + 2)]);
        setValue (ids::well (w, "size"), g.wells[(size_t) (w * 4 + 3)]);
    }
    setValue (ids::cloud, g.cloud);
    setValue (ids::speed, g.speed);
    setValue (ids::drift, g.drift);
    for (size_t i = 0; i < canvas.tone.size() && i < g.tone.size(); ++i) canvas.tone[i].store (g.tone[i]);
    for (size_t i = 0; i < canvas.stretch.size() && i < g.stretch.size(); ++i) canvas.stretch[i].store (g.stretch[i]);
    for (size_t i = 0; i < canvas.curve.size() && i < g.curve.size(); ++i) canvas.curve[i].store (g.curve[i]);
}

NebulaProcessor::Genome NebulaProcessor::mutate (const Genome& parentGenome, float w, juce::Random& rng)
{
    Genome g = parentGenome;
    w = std::clamp (w, 0.0f, 1.0f);
    auto gauss = [&rng] { return (float) (std::sqrt (-2.0 * std::log (std::max (1.0e-9, rng.nextDouble()))) * std::cos (6.283185307 * rng.nextDouble())); };
    auto chance = [&rng] (float p) { return rng.nextFloat() < p; };

    // Wells: active ones wander, change strength, sometimes vanish; empty slots sometimes sprout a new well.
    // Every well stays well inside the spiral (v0.1 could put them at the very edge, outside what sounds).
    auto keepInside = [] (float* wl) {
        const float r = std::hypot (wl[0], wl[1]);
        const float lo = spiral::kInner + 0.03f, hi = spiral::kOuter - 0.05f;
        if (r < 1.0e-4f) { wl[0] = 0.0f; wl[1] = lo; return; }
        const float rc = std::clamp (r, lo, hi);
        wl[0] *= rc / r;
        wl[1] *= rc / r;
    };
    for (int i = 0; i < kWells; ++i)
    {
        float* wl = &g.wells[(size_t) (i * 4)];
        if (std::abs (wl[2]) > 1.0f)
        {
            wl[0] += gauss() * 0.22f * w;
            wl[1] += gauss() * 0.22f * w;
            keepInside (wl);
            wl[2] = std::clamp (wl[2] + gauss() * 45.0f * w, -100.0f, 100.0f);
            wl[3] = std::clamp (wl[3] + gauss() * 25.0f * w, 5.0f, 100.0f);
            if (chance (0.12f * w)) wl[2] = 0.0f;
        }
        else if (chance (0.1f + 0.4f * w))
        {
            const float s = 1.5f + rng.nextFloat() * 7.5f;
            wl[0] = spiral::xOf (s) + gauss() * 0.04f;
            wl[1] = spiral::yOf (s) + gauss() * 0.04f;
            wl[2] = (chance (0.6f) ? 1.0f : -1.0f) * (30.0f + 60.0f * rng.nextFloat());
            wl[3] = 15.0f + 50.0f * rng.nextFloat();
            keepInside (wl);
        }
    }
    if (chance (0.3f * w)) g.drift = std::clamp (g.drift + (rng.nextFloat() - 0.4f) * 60.0f * w, 0.0f, 100.0f);
    g.cloud = std::clamp (g.cloud + gauss() * 30.0f * w, 0.0f, 100.0f);
    if (chance (0.15f * w)) g.cloud = rng.nextFloat() * 100.0f;
    g.speed = std::clamp (g.speed * std::exp2 (gauss() * 0.6f * w), 0.05f, 4.0f);

    // Speed curve: blend towards a random smooth curve.
    {
        const float a1 = rng.nextFloat() * 6.28f, a2 = rng.nextFloat() * 6.28f, f1 = 0.5f + rng.nextFloat() * 2.0f, f2 = 2.0f + rng.nextFloat() * 4.0f;
        const float tilt = gauss() * 1.2f;
        const float mix = 0.75f * w;
        for (size_t i = 0; i < g.curve.size(); ++i)
        {
            const float t = (float) i / (float) std::max<size_t> (1, g.curve.size() - 1);
            const float rnd = tilt * (t - 0.5f) * 2.0f + 0.9f * std::sin (6.28f * f1 * t + a1) + 0.4f * std::sin (6.28f * f2 * t + a2);
            g.curve[i] = std::clamp (g.curve[i] * (1.0f - mix) + rnd * mix, -2.0f, 2.0f);
        }
    }

    // Paint: slide the whole painting up / down in pitch, fade it a little, add a few new blobs.
    const int n = (int) g.tone.size();
    if (n > 0)
    {
        const int shift = (int) std::lround (gauss() * 4.0f * w * 10.0f); // cells (10 per semitone)
        auto slide = [shift, n] (std::vector<float>& v) {
            std::vector<float> o ((size_t) n, 0.0f);
            for (int i = 0; i < n; ++i) { const int j = i + shift; if (j >= 0 && j < n) o[(size_t) j] = v[(size_t) i]; }
            v = std::move (o);
        };
        slide (g.tone);
        slide (g.stretch);
        const float fade = 1.0f - 0.35f * w * rng.nextFloat();
        for (auto& t : g.tone) t *= fade;
        for (auto& s : g.stretch) s *= fade;
        const int blobs = 1 + (int) std::lround (2.5f * w * rng.nextFloat());
        for (int b = 0; b < blobs; ++b)
        {
            const float kind = rng.nextFloat();
            const float centre = 1.0f + rng.nextFloat() * 8.5f, width = 0.02f + 0.1f * rng.nextFloat();
            const float amount = (0.35f + 0.65f * rng.nextFloat()) * (0.4f + 0.6f * w);
            const bool octaves = chance (0.5f);
            for (int i = 0; i < n; ++i)
            {
                const float s = spiral::cellS (i);
                float shape = std::exp (-std::pow ((s - centre) / width, 2.0f));
                if (octaves) shape += 0.5f * (std::exp (-std::pow ((s - centre - 1.0f) / width, 2.0f)) + std::exp (-std::pow ((s - centre + 1.0f) / width, 2.0f)));
                if (shape < 1.0e-3f) continue;
                if (kind < 0.45f) g.tone[(size_t) i] = std::clamp (g.tone[(size_t) i] + amount * shape, -1.0f, 1.0f);
                else if (kind < 0.75f) g.tone[(size_t) i] = std::clamp (g.tone[(size_t) i] - amount * shape, -1.0f, 1.0f);
                else g.stretch[(size_t) i] = std::clamp (g.stretch[(size_t) i] + amount * shape, 0.0f, 1.0f);
            }
        }
    }
    return g;
}

void NebulaProcessor::grow()
{
    // Breed from what you hear now; it becomes the ORIGIN you can go back to.
    parent = capture();
    children.clear();
    const float w = value (ids::wild) / 100.0f;
    for (int i = 0; i < 4; ++i) children.push_back (mutate (*parent, w * (0.6f + 0.25f * (float) i), growRng));
    adopted = -1;
}

void NebulaProcessor::rememberCurrentSlot()
{
    // whatever you changed while on a slot stays with that slot
    if (adopted >= 0 && adopted < (int) children.size()) children[(size_t) adopted] = capture();
    else if (parent) parent = capture();
}

void NebulaProcessor::adopt (int i)
{
    if (i < 0 || i >= (int) children.size() || i == adopted) return; // the slot you're on: nothing changes
    rememberCurrentSlot();
    applyGenome (children[(size_t) i]);
    adopted = i;
}

void NebulaProcessor::backToParent()
{
    if (! parent || adopted < 0) return;
    rememberCurrentSlot();
    applyGenome (*parent);
    adopted = -1;
}

// ================================================================================================
// Speed curve shapes

juce::StringArray NebulaProcessor::curveShapeNames()
{
    return { "Flat (1x everywhere)", "Slow -> fast (0.25x rising to 2x)", "Fast -> slow (2x falling to 0.25x)",
             "Swell (slow - fast - slow)", "Breathing (3 waves)", "Stutter (steps)", "Random" };
}

void NebulaProcessor::setCurveShape (int index)
{
    juce::Random r;
    const float a = r.nextFloat() * 6.28f, b = r.nextFloat() * 6.28f;
    // The shape spans the played region (START..END), so "slow -> fast" means from START to END.
    float lo = value (ids::start) / 100.0f, hi = value (ids::end) / 100.0f;
    if (hi < lo) std::swap (lo, hi);
    const float span = std::max (1.0e-3f, hi - lo);
    auto fit = [lo, span] (auto fn) { return [lo, span, fn] (float t) { return fn (std::clamp ((t - lo) / span, 0.0f, 1.0f)); }; };
    switch (index)
    {
        case 1: canvas.setCurve (fit ([] (float t) { return -2.0f + 3.0f * t; })); break;
        case 2: canvas.setCurve (fit ([] (float t) { return 1.0f - 3.0f * t; })); break;
        case 3: canvas.setCurve (fit ([] (float t) { return -1.5f + 2.5f * std::sin (3.14159f * t); })); break;
        case 4: canvas.setCurve (fit ([] (float t) { return std::sin (6.28318f * 3.0f * t); })); break;
        case 5: canvas.setCurve (fit ([] (float t) { return ((int) (t * 12.0f) % 2 == 0) ? -1.5f : 0.8f; })); break;
        case 6: canvas.setCurve (fit ([a, b] (float t) { return 1.1f * std::sin (6.28f * 1.3f * t + a) + 0.6f * std::sin (6.28f * 3.7f * t + b); })); break;
        default: canvas.setCurve ([] (float) { return 0.0f; }); break;
    }
}

// ================================================================================================
// State

namespace
{
juce::String floatsToString (const std::vector<float>& v)
{
    return juce::MemoryBlock (v.data(), v.size() * sizeof (float)).toBase64Encoding();
}
std::vector<float> stringToFloats (const juce::String& s)
{
    juce::MemoryBlock mb;
    if (s.isEmpty() || ! mb.fromBase64Encoding (s)) return {};
    std::vector<float> v (mb.getSize() / sizeof (float));
    std::memcpy (v.data(), mb.getData(), v.size() * sizeof (float));
    for (auto& x : v) if (! std::isfinite (x)) x = 0.0f;
    return v;
}
} // namespace

void NebulaProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("version", kVersion, nullptr);
    {
        // A load still running (FL asks for the state right after restoring a project): save what was REQUESTED.
        const juce::ScopedLock sl (requestLock);
        const auto f = (requestPending.load() || busy.load()) ? requestedFile : loadedFile;
        state.setProperty ("file", f == juce::File() ? juce::String() : f.getFullPathName(), nullptr);
    }
    const auto g = capture();
    state.setProperty ("tone", floatsToString (g.tone), nullptr);
    state.setProperty ("stretch", floatsToString (g.stretch), nullptr);
    state.setProperty ("speedCurve", floatsToString (g.curve), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}

void NebulaProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    apvts.replaceState (juce::ValueTree::fromXml (*xml));
    const auto tone = stringToFloats (apvts.state.getProperty ("tone").toString());
    const auto stretch = stringToFloats (apvts.state.getProperty ("stretch").toString());
    const auto curve = stringToFloats (apvts.state.getProperty ("speedCurve").toString());
    canvas.clearPaint();
    for (size_t i = 0; i < canvas.tone.size() && i < tone.size(); ++i) canvas.tone[i].store (std::clamp (tone[i], -1.0f, 1.0f));
    for (size_t i = 0; i < canvas.stretch.size() && i < stretch.size(); ++i) canvas.stretch[i].store (std::clamp (stretch[i], 0.0f, 1.0f));
    for (size_t i = 0; i < canvas.curve.size(); ++i) canvas.curve[i].store (i < curve.size() ? std::clamp (curve[i], -2.0f, 2.0f) : 0.0f);
    const auto path = apvts.state.getProperty ("file").toString();
    loadFile (path.isEmpty() ? juce::File() : juce::File (path));
}

juce::AudioProcessorEditor* NebulaProcessor::createEditor() { return new NebulaEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new NebulaProcessor(); }
