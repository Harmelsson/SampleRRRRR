#pragma once
// Ivory — the plugin shell: parameters -> engine, MIDI (notes, sustain / sostenuto / soft pedal, pitch bend),
// tuning (files + hand-set keys), safety stage, state. The sound lives in PianoEngine.h, tuning in Tuning.h.
#include <juce_audio_processors/juce_audio_processors.h>
#include "IvoryParams.h"
#include "PianoEngine.h"
#include "Tuning.h"
#include "dsp/SafetyStage.h"

class IvoryProcessor : public juce::AudioProcessor
{
public:
    IvoryProcessor();
    ~IvoryProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Ivory"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    float value (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }
    ivory::EngineParams readParams() const;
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
    /// The tuning as the audio thread uses it now (UI display): Hz per key (stretch not included).
    std::array<std::atomic<float>, 128> uiHz;
    std::array<std::atomic<bool>, 128> uiExact;

    // ---- for the UI ---------------------------------------------------------------------------------
    std::atomic<int> lastKey { -1 };                 // last key played from MIDI (key editor follows it)
    std::array<std::atomic<uint32_t>, 128> uiKeyHits; // note-on counter per key (keys flash)
    std::array<std::atomic<bool>, 128> uiKeyDown;
    std::atomic<int> uiVoices { 0 };
    std::atomic<float> uiPedal { 0.0f }, meterOut { 0.0f }, meterGr { 0.0f };
    juce::MidiKeyboardState uiKeys;                  // clicks on the editor's keyboard

    /// For tests: direct engine access.
    ivory::PianoEngine& engineForTests() { return engine; }

private:
    void rebuildSourceFromState();   // message thread: state properties -> TuningSource (+ publish)
    void publishSource (const ivory::TuningSource& s);
    void handleMidi (const juce::MidiMessage& m);

    ivory::PianoEngine engine;
    pvst::SafetyStage safety;

    // Tuning hand-over: the message thread writes `pendingSource` under the lock and bumps the version;
    // the audio thread copies it when the version changed (try-lock: never blocks audio).
    juce::SpinLock sourceLock;
    ivory::TuningSource pendingSource, audioSource;
    std::atomic<int> sourceVersion { 1 };
    int audioSourceVersion = 0;
    ivory::TuningParams lastTp;
    bool tableValid = false;

    int pitchWheel = 8192;
    bool sostenuto = false, soft = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (IvoryProcessor)
};
