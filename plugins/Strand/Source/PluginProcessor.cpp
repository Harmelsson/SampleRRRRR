#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "StrandAnalysis.h"
#include "xen/Scala.h"

using namespace strand;

StrandProcessor::StrandProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      juce::Thread ("Strand analysis"),
      apvts (*this, nullptr, "STRAND", createParameterLayout())
{
    formats.registerBasicFormats(); // WAV, AIFF, FLAC, OGG, MP3
    for (auto& n : sclNotes) n.store (0.0f);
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
    p.grid = (int) value (ids::scale);
    p.sclCount = sclCount.load (std::memory_order_acquire);
    for (int i = 0; i < p.sclCount; ++i) p.scl[(size_t) i] = sclNotes[(size_t) i].load (std::memory_order_relaxed);
    if (p.sclCount != sclCount.load (std::memory_order_acquire)) p.sclCount = 0; // changed while copying: skip one block
    p.sclPeriod = sclPeriod.load();
    p.snapWhat = (int) value (ids::snapWhat);
    p.tuneAmt = value (ids::tuneAmt) * 0.01f;
    p.melody = value (ids::melody) * 0.01f;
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
        else if (m.isSustainPedalOn()) engine.setSustain (true);
        else if (m.isSustainPedalOff()) engine.setSustain (false);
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

void StrandProcessor::loadFile (const juce::File& file, const SavedEdits& saved)
{
    {
        const juce::ScopedLock sl (requestLock);
        requestedFile = file;
        requestedEdits = saved;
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
        SavedEdits edits;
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
        if (! edits.isEmpty() && problem.isEmpty())
        {
            drawnFromString (*model, edits.drawn); // first: edits may refer to drawn partials
            editsFromString (*model, edits.edits);
            tuneFromString (*model, edits.tune);
        }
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
    for (int i = 0; i < kMaxSlots; ++i)
        if (m.exists (i) && m.edits.isEdited (i)) // detected partials, then drawn ones (slot kMaxTracks + d)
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
        // Drawn partials are restored first (see run()), so their slots exist here too.
        if (i < 0 || i >= kMaxSlots || ! m.exists (i)) continue;
        m.edits.offset[(size_t) i].store (juce::jlimit (-96.0f, 96.0f, f[1].getFloatValue()));
        m.edits.gain[(size_t) i].store (juce::jlimit (0.0f, 8.0f, f[2].getFloatValue()));
        m.edits.flags[(size_t) i].store (f[3].getIntValue() & 3);
    }
}

namespace
{
// Float arrays <-> text (base64 of the raw 32-bit floats; same byte order on every PC we target).
juce::String floatsToText (const std::vector<float>& v)
{
    return juce::MemoryBlock (v.data(), v.size() * sizeof (float)).toBase64Encoding();
}
std::vector<float> textToFloats (const juce::String& t)
{
    juce::MemoryBlock mb;
    if (! mb.fromBase64Encoding (t)) return {};
    std::vector<float> v (mb.getSize() / sizeof (float));
    if (! v.empty()) std::memcpy (v.data(), mb.getData(), v.size() * sizeof (float));
    return v;
}
bool plausiblePitch (float p) { return std::isfinite (p) && p > 3.0f && p < 15.0f; } // log2: 8 Hz .. 32 kHz
}

// Drawn partials: "d:start:level:base64(pitches);..."
juce::String StrandProcessor::drawnToString (const Model& m)
{
    juce::String s;
    for (int d = 0; d < kMaxDrawn; ++d)
    {
        const auto& dp = m.drawn[(size_t) d];
        if (! dp.live()) continue;
        const int a = dp.start.load(), b = std::min (dp.end.load(), m.numFrames - 1);
        std::vector<float> v;
        for (int f = a; f <= b; ++f) v.push_back (dp.pitch[(size_t) f].load());
        s << d << ':' << a << ':' << juce::String (dp.level.load(), 6) << ':' << floatsToText (v) << ';';
    }
    return s;
}

void StrandProcessor::drawnFromString (const Model& m, const juce::String& s)
{
    if (! m.tuneLine) return;
    for (const auto& item : juce::StringArray::fromTokens (s, ";", ""))
    {
        const auto f = juce::StringArray::fromTokens (item, ":", "");
        if (f.size() < 4) continue;
        const int d = f[0].getIntValue(), a = f[1].getIntValue();
        const auto v = textToFloats (f[3]);
        if (d < 0 || d >= kMaxDrawn || a < 0 || v.empty() || a + (int) v.size() > m.numFrames) continue;
        auto& dp = m.drawn[(size_t) d];
        bool ok = true;
        for (size_t k = 0; k < v.size(); ++k) { ok = ok && plausiblePitch (v[k]); dp.pitch[(size_t) a + k].store (v[k]); }
        if (! ok) continue;
        dp.level.store (juce::jlimit (0.0f, 1.0f, f[2].getFloatValue()));
        dp.start.store (a);
        dp.end.store (a + (int) v.size() - 1);
        m.updateDrawnCentre (d);
    }
}

// Drawn melody line: runs of drawn frames, "start:base64(pitches);..."
juce::String StrandProcessor::tuneToString (const Model& m)
{
    juce::String s;
    if (! m.tuneLine) return s;
    int f = 0;
    while (f < m.numFrames)
    {
        if (m.tuneAt (f) <= 0.0f) { ++f; continue; }
        const int a = f;
        std::vector<float> v;
        while (f < m.numFrames && m.tuneAt (f) > 0.0f) v.push_back (m.tuneAt (f++));
        s << a << ':' << floatsToText (v) << ';';
    }
    return s;
}

void StrandProcessor::tuneFromString (const Model& m, const juce::String& s)
{
    if (! m.tuneLine) return;
    for (const auto& item : juce::StringArray::fromTokens (s, ";", ""))
    {
        const auto f = juce::StringArray::fromTokens (item, ":", "");
        if (f.size() < 2) continue;
        const int a = f[0].getIntValue();
        const auto v = textToFloats (f[1]);
        if (a < 0 || a + (int) v.size() > m.numFrames) continue;
        for (size_t k = 0; k < v.size(); ++k)
            if (plausiblePitch (v[k])) m.tuneLine[(size_t) a + k].store (v[k]);
    }
}

bool StrandProcessor::setScala (const juce::String& text, const juce::String& name)
{
    const auto scl = xen::parseScl (text.toStdString());
    if (! scl.valid()) return false;
    // Notes of one period, rising, the unison first; anything outside (0, period) is dropped.
    std::vector<float> notes { 0.0f };
    const double period = scl.period();
    for (size_t i = 0; i + 1 < scl.cents.size(); ++i)
        if (scl.cents[i] > 0.5 && scl.cents[i] < period - 0.5) notes.push_back ((float) (scl.cents[i] / 1200.0));
    std::sort (notes.begin(), notes.end());
    notes.erase (std::unique (notes.begin(), notes.end(), [] (float a, float b) { return std::abs (a - b) < 1.0e-6f; }), notes.end());
    if ((int) notes.size() > kMaxScaleNotes) notes.resize ((size_t) kMaxScaleNotes);

    sclCount.store (0, std::memory_order_release); // the audio thread ignores the scale while it changes
    for (size_t i = 0; i < notes.size(); ++i) sclNotes[i].store (notes[i], std::memory_order_relaxed);
    sclPeriod.store ((float) (period / 1200.0));
    sclCount.store ((int) notes.size(), std::memory_order_release);
    const juce::ScopedLock sl (sclLock);
    sclText = text;
    sclName = name.isNotEmpty() ? name : juce::String (scl.description);
    return true;
}

void StrandProcessor::scalaNotes (std::vector<float>& notes, float& period) const
{
    const int n = sclCount.load (std::memory_order_acquire);
    notes.resize ((size_t) n);
    for (int i = 0; i < n; ++i) notes[(size_t) i] = sclNotes[(size_t) i].load();
    period = sclPeriod.load();
}

void StrandProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("version", kVersion, nullptr);
    // A load that has not finished yet (FL often asks for the state right after restoring a
    // project): save what was REQUESTED, not the previous sound, or the file + edits would be lost.
    bool pending = false;
    {
        const juce::ScopedLock sl (requestLock);
        if (requestPending.load() || busy.load())
        {
            pending = true;
            state.setProperty ("file", requestedFile == juce::File() ? juce::String() : requestedFile.getFullPathName(), nullptr);
            state.setProperty ("edits", requestedEdits.edits, nullptr);
            state.setProperty ("drawn", requestedEdits.drawn, nullptr);
            state.setProperty ("tune", requestedEdits.tune, nullptr);
        }
    }
    if (! pending)
        if (auto m = getModel())
        {
            state.setProperty ("file", juce::String (m->sourcePath), nullptr);
            state.setProperty ("edits", editsToString (*m), nullptr);
            state.setProperty ("drawn", drawnToString (*m), nullptr);
            state.setProperty ("tune", tuneToString (*m), nullptr);
        }
    {
        const juce::ScopedLock sl (sclLock);
        state.setProperty ("scl", sclText, nullptr);
        state.setProperty ("sclName", sclName, nullptr);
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
            const auto scl = apvts.state.getProperty ("scl").toString();
            if (scl.isNotEmpty()) setScala (scl, apvts.state.getProperty ("sclName").toString());
            SavedEdits saved { apvts.state.getProperty ("edits").toString(), apvts.state.getProperty ("drawn").toString(),
                               apvts.state.getProperty ("tune").toString() };
            loadFile (path.isEmpty() ? juce::File() : juce::File (path), saved);
        }
}

juce::AudioProcessorEditor* StrandProcessor::createEditor() { return new StrandEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new StrandProcessor(); }
