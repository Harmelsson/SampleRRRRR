#pragma once
// Nebula — the plugin shell: loading + analysing samples (background thread), MIDI -> engine, GROW (breeding
// variations), state, output trim and the safety stage. Sound: NebulaEngine.h. Picture: PluginEditor.cpp.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "NebulaEngine.h"
#include "NebulaParams.h"
#include "dsp/SafetyStage.h"

class NebulaProcessor : public juce::AudioProcessor, private juce::Thread
{
public:
    NebulaProcessor();
    ~NebulaProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Nebula"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    nebula::Canvas canvas; // painted cells + speed curve (UI writes, audio reads)
    float value (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }
    void setValue (const juce::String& id, float plain); // host-notifying, with a gesture
    nebula::Params readParams() const;
    nebula::Engine& getEngine() { return engine; }
    int safetyFaults() const { return safety.faultCount(); }

    // ---- samples ----
    void loadFile (const juce::File& f); // empty File = the built-in demo sound
    std::shared_ptr<const nebula::Analysis> getAnalysis() const;
    bool isLoading() const { return busy.load(); }
    float loadProgress() const { return progress.load(); }
    juce::String getProblem() const;
    /// True once the analysis that was last loaded is playing (tests wait for this).
    bool analysisInstalled() const { return installed.load() && ! busy.load() && ! pendingFlag.load(); }

    // ---- preview (the PLAY button: holds C4) ----
    void setPreview (bool on) { previewCmd.store (on ? 1 : 2); previewOn.store (on); }
    bool isPreviewing() const { return previewOn.load(); }

    // ---- scrub (grab a playhead on the time ring) ----
    void setScrub (float pos01) { scrubPos.store (pos01); } // < 0 = let go

    // ---- GROW: breed variations ----
    // v0.2: the four seeds A-D and the ORIGIN behave like stable preset slots. Clicking the slot you are on does
    // nothing; leaving a slot remembers what you changed there, so you can flip A -> C -> A and get your A back.
    struct Genome
    {
        std::array<float, nebula::kWells * 4> wells {}; // x, y, force, size per well (plain values)
        float cloud = 0, speed = 1, drift = 0;
        std::vector<float> tone, stretch, curve;
    };
    Genome capture() const;
    void applyGenome (const Genome&);
    static Genome mutate (const Genome& parent, float wild01, juce::Random& rng);
    void grow();               // 4 children of the current sound (the current one becomes their ORIGIN)
    void adopt (int child);    // switch to seed 0..3 (A..D; glides there)
    void backToParent();       // switch to the ORIGIN
    int numChildren() const { return (int) children.size(); }
    int adoptedChild() const { return adopted; } // -1 = on the origin
    bool hasParent() const { return parent.has_value(); }
    const Genome& child (int i) const { return children[(size_t) i]; }

    // ---- speed curve shapes (right-click on the time ring); fitted into the START..END region ----
    static juce::StringArray curveShapeNames();
    void setCurveShape (int index);

private:
    void run() override; // loader thread
    void rememberCurrentSlot();
    void installPendingAnalysis();

    nebula::Engine engine;
    pvst::SafetyStage safety;
    juce::SmoothedValue<float> outGain;
    juce::AudioFormatManager formats;

    // loading: requested file -> loader thread -> pending -> audio thread installs it
    juce::CriticalSection requestLock;
    juce::File requestedFile;
    std::atomic<bool> requestPending { false }, busy { false }, installed { false }, pendingFlag { false };
    std::atomic<float> progress { 0.0f };
    juce::SpinLock handoff; // guards pending / retired / uiAnalysis (never held long)
    std::shared_ptr<const nebula::Analysis> pending, retired, uiAnalysis;
    juce::String problem;
    juce::File loadedFile; // what is loaded now (empty = demo)

    std::atomic<int> previewCmd { 0 };
    std::atomic<float> scrubPos { -1.0f };
    std::atomic<bool> previewOn { false };

    std::vector<Genome> children;
    std::optional<Genome> parent;
    int adopted = -1;
    juce::Random growRng;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NebulaProcessor)
};
