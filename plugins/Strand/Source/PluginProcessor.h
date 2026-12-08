#pragma once
// Strand — the plugin shell: file loading + analysis on a background thread, handing the analysed
// sound to the audio thread without locks, parameters -> engine, MIDI, safety stage, state.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "StrandEngine.h"
#include "StrandModel.h"
#include "StrandParams.h"
#include "dsp/SafetyStage.h"

class StrandProcessor : public juce::AudioProcessor, private juce::Thread
{
public:
    static constexpr double kMaxSeconds = 60.0; // longer files are cut (analysis time + memory)

    StrandProcessor();
    ~StrandProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Strand"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 5.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::RangedAudioParameter& param (const juce::String& id) const { return *apvts.getParameter (id); }
    float value (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }
    strand::EngineParams readParams() const;

    // ---- the sound -----------------------------------------------------------------------------
    /// What the user did to one sound, as saved in the project: hand edits of partials, the drawn
    /// partials and the drawn melody line. Re-applied once the analysis of the file is done.
    struct SavedEdits
    {
        juce::String edits, drawn, tune;
        bool isEmpty() const { return edits.isEmpty() && drawn.isEmpty() && tune.isEmpty(); }
    };
    /// Load + analyse a file in the background ("" / non-existing file = the built-in demo sound).
    void loadFile (const juce::File& file, const SavedEdits& saved = {});
    void loadDemo() { loadFile ({}); }
    /// The current analysed sound (any thread except audio). Never null after the first analysis.
    std::shared_ptr<const strand::Model> getModel() const;
    /// Changes whenever a new sound was published (the editor polls this).
    int modelGeneration() const { return generation.load(); }
    /// 0..1 while analysing, -1 when idle.
    float analysisProgress() const { return progress.load(); }
    juce::String statusText() const;
    /// Blocks until no analysis is running (tests only).
    void waitForAnalysis();
    /// Frees a sound the audio thread has stopped using (called from the editor's timer).
    void collectGarbage();

    static juce::String editsToString (const strand::Model&);
    static void editsFromString (const strand::Model&, const juce::String&);
    static juce::String drawnToString (const strand::Model&);
    static void drawnFromString (const strand::Model&, const juce::String&);
    static juce::String tuneToString (const strand::Model&);
    static void tuneFromString (const strand::Model&, const juce::String&);

    // ---- Scala scale (Scale = "Scala file") --------------------------------------------------------
    /// Parse + use a .scl text (message thread). False (and nothing changes) if it is not a usable scale.
    bool setScala (const juce::String& sclText, const juce::String& name);
    juce::String scalaName() const { const juce::ScopedLock sl (sclLock); return sclName; }
    /// A copy of the scale for the view: notes in octaves (first = 0), and the period.
    void scalaNotes (std::vector<float>& notes, float& period) const;

    strand::Engine engine;
    juce::MidiKeyboardState uiKeys; // notes played from the editor's PLAY button
    int safetyFaults() const { return safety.faultCount(); }

private:
    void run() override; // the analysis thread
    void publish (std::shared_ptr<strand::Model>);
    void setStatus (const juce::String&);

    pvst::SafetyStage safety;
    juce::AudioBuffer<float> scratch;
    juce::AudioFormatManager formats;

    // Request for the analysis thread.
    juce::CriticalSection requestLock;
    juce::File requestedFile;
    SavedEdits requestedEdits;
    std::atomic<bool> requestPending { false };
    std::atomic<bool> busy { false };
    std::atomic<float> progress { -1.0f };
    std::atomic<int> generation { 0 };
    mutable juce::CriticalSection statusLock;
    juce::String status;

    // Handing the model over: the audio thread only ever SWAPS pointers under a try-lock, so it
    // never waits and never frees memory. `uiModel` is what everybody else reads.
    mutable juce::SpinLock modelLock;
    std::shared_ptr<strand::Model> uiModel, pendingModel, audioModel;
    std::atomic<bool> hasPending { false };

    // The Scala scale: written on the message thread, read by readParams() on the audio thread.
    // Count is set to 0 while the notes change, so a half-written scale is never used.
    std::array<std::atomic<float>, strand::kMaxScaleNotes> sclNotes;
    std::atomic<int> sclCount { 0 };
    std::atomic<float> sclPeriod { 1.0f };
    mutable juce::CriticalSection sclLock;
    juce::String sclText, sclName;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StrandProcessor)
};
