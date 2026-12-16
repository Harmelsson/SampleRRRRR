#pragma once
// Elegy — the plugin shell: parameters -> engine, MIDI (notes, sustain / sostenuto / soft pedal, pitch bend),
// tuning (files + hand-set keys), safety stage, state. The sound lives in GrandEngine.h, tuning in Tuning.h
// (the tuning side is the same as Ivory's, copied so Ivory stays untouched).
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include "ElegyParams.h"
#include "GrandEngine.h"
#include "Tuning.h"
#include "dsp/SafetyStage.h"

class ElegyProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    ElegyProcessor();
    ~ElegyProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Elegy"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 12.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    float value (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }
    elegy::EngineParams readParams() const;
    int safetyFaults() const { return safety.faultCount(); }

    // ---- tuning (message thread) ---------------------------------------------------------------------
    /// Loads a .scl, .kbm or .tun file (by extension). Returns an error text, empty on success.
    juce::String loadTuningFile (const juce::File& f);
    juce::String loadTuningText (const juce::String& fileName, const juce::String& text);
    void clearTuningFiles();
    void setKeyHz (int key, double hz);   // hand-set one key (hz <= 0 = back to the tuning)
    void clearAllKeys();
    double keyOverride (int key) const;
    juce::String sclName() const { return apvts.state.getProperty ("sclName").toString(); }
    juce::String kbmName() const { return apvts.state.getProperty ("kbmName").toString(); }
    juce::String tunName() const { return apvts.state.getProperty ("tunName").toString(); }
    juce::String sclDescription() const;
    /// v0.3: writes the tuning as it plays now to <name>.scl (the scale: for Seed / Strand / other synths) and
    /// <name>.tun (every key's exact frequency, hand-set keys included). Returns a message for the UI.
    juce::String exportTuning (const juce::File& f);
    /// The tuning as the audio thread uses it now (UI display): Hz per key (stretch not included).
    std::array<std::atomic<float>, 128> uiHz;
    std::array<std::atomic<bool>, 128> uiExact;

    // ---- for the UI ---------------------------------------------------------------------------------
    std::atomic<int> lastKey { -1 };                 // last key played from MIDI (key editor follows it)
    std::array<std::atomic<uint32_t>, 128> uiKeyHits; // note-on counter per key (keys flash)
    std::array<std::atomic<bool>, 128> uiKeyDown;
    std::atomic<int> uiVoices { 0 };
    std::atomic<float> uiPedal { 0.0f }, meterOut { 0.0f };
    juce::MidiKeyboardState uiKeys;                  // clicks on the editor's keyboard

    /// For tests: direct engine access.
    elegy::GrandEngine& engineForTests() { return engine; }

    // ---- message-thread services (a 10 Hz timer calls this; tests call it directly) -------------------
    /// Rebuilds the soundboard when the character / instrument # / microphones changed, recomputes the
    /// timbre-matched tuning when the stiffness / note count changed, frees retired soundboard data.
    void serviceMessageThread();
    /// The timbre-matched scale as computed last (for the UI): notes in cents + period.
    std::vector<double> timbreNotes() const;
    double timbrePeriod() const { return timbre.timbrePeriod; }
    elegy::TuningParams tuningParams() const;

    // ---- presets ----------------------------------------------------------------------------------------
    static juce::File userPresetFolder();
    void applyFactoryPreset (int index);
    bool saveUserPreset (const juce::File& f);
    bool loadUserPreset (const juce::File& f);
    juce::String presetName() const { return apvts.state.getProperty ("presetName").toString(); }

private:
    void rebuildSourceFromState();   // message thread: state properties -> TuningSource (+ publish)
    elegy::TuningSource sourceFromState() const;
    void publishSource (const elegy::TuningSource& s);
    void handleMidi (const juce::MidiMessage& m);
    void timerCallback() override { serviceMessageThread(); }
    void rebuildBoard (bool now);
    void setSoundValues (const std::map<juce::String, float>& values); // sound params only, others to default

    elegy::GrandEngine engine;
    pvst::SafetyStage safety;

    // Tuning hand-over: the message thread writes `pendingSource` under the lock and bumps the version;
    // the audio thread copies it when the version changed (try-lock: never blocks audio).
    juce::SpinLock sourceLock;
    elegy::TuningSource pendingSource, audioSource;
    std::atomic<int> sourceVersion { 1 };
    int audioSourceVersion = 0;
    elegy::TuningParams lastTp;
    bool tableValid = false;

    elegy::TuningSource timbre;          // timbre-matched scale (message thread), copied into every published source
    int timbreSteps = -1;
    float timbreStiff = -1.0f;
    int boardChar = -1, boardSeed = -1, boardMic = -1;
    double sampleRateNow = 48000.0;

    int pitchWheel = 8192;
    bool sostenuto = false, soft = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ElegyProcessor)
};
