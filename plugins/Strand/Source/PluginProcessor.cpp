#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "StrandAnalysis.h"

using namespace strand;

StrandProcessor::StrandProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      juce::Thread ("Strand analysis"),
      apvts (*this, nullptr, "STRAND", createParameterLayout())
{
    formats.registerBasicFormats(); // WAV, AIFF, FLAC, OGG, MP3
    startThread (juce::Thread::Priority::low);
    loadDemo(); // so the plugin sounds and shows something before any file is loaded
}

StrandProcessor::~StrandProcessor()
{
    signalThreadShouldExit();
    notify();
    stopThread (5000);
}

bool StrandProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void StrandProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate);
    engine.setModel (audioModel.get());
    safety.prepare (sampleRate);
    scratch.setSize (2, std::max (1, samplesPerBlock));
}

EngineParams StrandProcessor::readParams() const
{
    EngineParams p;
    p.snapOn = value (ids::snap) > 0.5f;
    p.snapAmt = value (ids::snapAmt) * 0.01f;
    p.mode = (int) value (ids::snapMode);
    p.edo = (int) value (ids::edo);
    p.glideMs = value (ids::glide);
    p.motion = value (ids::motion) * 0.01f;
    p.spread = value (ids::spread) * 0.01f;
    p.start = value (ids::start) * 0.01f;
    p.end = value (ids::end) * 0.01f;
    p.loop = value (ids::loop) > 0.5f;
    p.speed = value (ids::speed) * 0.01f;
    p.rootKey = (int) value (ids::rootKey);
    p.tuneSemis = value (ids::tune);
    p.noise = value (ids::noise) * 0.01f;
    p.width = value (ids::width) * 0.01f;
    p.attackMs = value (ids::attack);
    p.releaseMs = value (ids::release);
    p.gainDb = value (ids::gain);
    return p;
}

void StrandProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();

    // A newly analysed sound is waiting: take it (swap only; the old one is freed elsewhere).
    if (hasPending.load (std::memory_order_acquire))
    {
        const juce::SpinLock::ScopedTryLockType lock (modelLock);
        if (lock.isLocked())
        {
            std::swap (audioModel, pendingModel);
            hasPending.store (false, std::memory_order_release);
            engine.setModel (audioModel.get());
        }
    }

    uiKeys.processNextMidiBuffer (midi, 0, n, true);
    engine.setParams (readParams());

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
        else if (m.isPitchWheel()) engine.setPitchBend ((float) ((m.getPitchWheelValue() - 8192) / 8192.0) * 2.0f);
    }
    if (pos < n) engine.render (L + pos, R + pos, n - pos);

    if (buffer.getNumChannels() >= 2)
    {
        buffer.copyFrom (0, 0, scratch, 0, 0, n);
        buffer.copyFrom (1, 0, scratch, 1, 0, n);
    }
    else if (buffer.getNumChannels() == 1)
    {
        buffer.copyFrom (0, 0, scratch.getReadPointer (0), n, 0.5f);
        buffer.addFrom (0, 0, scratch, 1, 0, n, 0.5f);
    }
    safety.process (buffer); // hearing safety: never bypassable
}

// ================================================================================================
// Loading + analysis (background thread)

void StrandProcessor::loadFile (const juce::File& file, const juce::String& edits)
{
    {
        const juce::ScopedLock sl (requestLock);
        requestedFile = file;
        requestedEdits = edits;
    }
    requestPending.store (true);
    busy.store (true);
    notify();
}

void StrandProcessor::run()
{
    while (! threadShouldExit())
    {
        if (! requestPending.load())
        {
            busy.store (false);
            wait (-1);
            continue;
        }
        juce::File file;
        juce::String edits;
        {
            const juce::ScopedLock sl (requestLock);
            file = requestedFile;
            edits = requestedEdits;
            requestPending.store (false);
        }
        busy.store (true);
        progress.store (0.0f);

        // ---- get mono audio ------------------------------------------------------------------
        std::vector<float> mono;
        double sr = 44100.0;
        bool truncated = false;
        juce::String name = "Demo voice (built in)", path, problem;
        if (file != juce::File())
        {
            std::unique_ptr<juce::AudioFormatReader> reader (file.existsAsFile() ? formats.createReaderFor (file) : nullptr);
            if (reader != nullptr && reader->lengthInSamples > 0 && reader->sampleRate > 1000.0)
            {
                sr = reader->sampleRate;
                const auto maxLen = (juce::int64) (kMaxSeconds * sr);
                truncated = reader->lengthInSamples > maxLen;
                const int len = (int) std::min (reader->lengthInSamples, maxLen);
                juce::AudioBuffer<float> buf ((int) reader->numChannels, len);
                reader->read (&buf, 0, len, 0, true, true);
                mono.assign ((size_t) len, 0.0f);
                for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                    for (int i = 0; i < len; ++i)
                        mono[(size_t) i] += buf.getSample (ch, i) / (float) buf.getNumChannels();
                name = file.getFileName();
                path = file.getFullPathName();
            }
            else
                problem = (file.existsAsFile() ? "Could not read " : "File not found: ") + file.getFileName() + " (showing the demo voice)";
        }
        if (mono.empty()) mono = makeDemoSound (sr);

        auto model = analyse (mono.data(), (int) mono.size(), sr, {},
                              [this] { return threadShouldExit() || requestPending.load(); },
                              [this] (float p) { progress.store (p); });
        if (model == nullptr) continue; // cancelled by a newer request (or shutdown)

        model->name = name.toStdString();
        model->sourcePath = path.toStdString();
        model->truncated = truncated;
        if (edits.isNotEmpty() && problem.isEmpty()) editsFromString (*model, edits);
        setStatus (problem);
        publish (std::move (model));
        progress.store (-1.0f);
    }
}

void StrandProcessor::publish (std::shared_ptr<Model> m)
{
    std::shared_ptr<Model> old1, old2; // freed here (outside the lock), never on the audio thread
    {
        const juce::SpinLock::ScopedLockType lock (modelLock);
        old1 = std::move (uiModel);
        // If the audio thread has not picked up the previous one yet, that one is simply replaced.
        old2 = std::move (pendingModel);
        uiModel = m;
        pendingModel = std::move (m);
        hasPending.store (true, std::memory_order_release);
    }
    generation.fetch_add (1);
}

void StrandProcessor::collectGarbage()
{
    std::shared_ptr<Model> old;
    {
        const juce::SpinLock::ScopedLockType lock (modelLock);
        if (! hasPending.load()) old = std::move (pendingModel); // what the audio thread swapped out
    }
}

std::shared_ptr<const Model> StrandProcessor::getModel() const
{
    const juce::SpinLock::ScopedLockType lock (modelLock);
    return uiModel;
}

void StrandProcessor::waitForAnalysis()
{
    while (busy.load() || requestPending.load()) juce::Thread::sleep (5);
}

void StrandProcessor::setStatus (const juce::String& s)
{
    const juce::ScopedLock sl (statusLock);
    status = s;
}

juce::String StrandProcessor::statusText() const
{
    const juce::ScopedLock sl (statusLock);
    return status;
}

// ================================================================================================
// State. Saved: all parameters, the file's path (the audio itself is NOT stored in the project),
// and the hand edits as "index:offset:gain:flags;..." (only edited partials).

juce::String StrandProcessor::editsToString (const Model& m)
{
    juce::String s;
    for (int i = 0; i < (int) m.tracks.size(); ++i)
        if (m.edits.isEdited (i))
            s << i << ':' << juce::String (m.edits.offset[(size_t) i].load(), 4) << ':' << juce::String (m.edits.gain[(size_t) i].load(), 4)
              << ':' << m.edits.flags[(size_t) i].load() << ';';
    return s;
}

void StrandProcessor::editsFromString (const Model& m, const juce::String& s)
{
    for (const auto& item : juce::StringArray::fromTokens (s, ";", ""))
    {
        const auto f = juce::StringArray::fromTokens (item, ":", "");
        if (f.size() < 4) continue;
        const int i = f[0].getIntValue();
        if (i < 0 || i >= (int) m.tracks.size()) continue;
        m.edits.offset[(size_t) i].store (juce::jlimit (-96.0f, 96.0f, f[1].getFloatValue()));
        m.edits.gain[(size_t) i].store (juce::jlimit (0.0f, 8.0f, f[2].getFloatValue()));
        m.edits.flags[(size_t) i].store (f[3].getIntValue() & 3);
    }
}

void StrandProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("version", kVersion, nullptr);
    if (auto m = getModel())
    {
        state.setProperty ("file", juce::String (m->sourcePath), nullptr);
        state.setProperty ("edits", editsToString (*m), nullptr);
    }
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}

void StrandProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            const auto path = apvts.state.getProperty ("file").toString();
            loadFile (path.isEmpty() ? juce::File() : juce::File (path), apvts.state.getProperty ("edits").toString());
        }
}

juce::AudioProcessorEditor* StrandProcessor::createEditor() { return new StrandEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new StrandProcessor(); }
