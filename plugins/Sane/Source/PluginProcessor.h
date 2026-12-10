#pragma once
// Sane — the plugin shell: parameters -> SaneEngine, MIDI, the shared safety stage, state save/load.
// The editor reads `engine.report` (latest hit, scope, held keys) and can play notes through `uiKeys`.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "SaneEngine.h"
#include "SaneParams.h"
#include "dsp/SafetyStage.h"
#include <map>

class SaneProcessor : public juce::AudioProcessor
{
public:
    SaneProcessor();
    ~SaneProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Sane"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }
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

    /// The engine's current parameter snapshot built from the APVTS (also used by the UI for drawing).
    sane::EngineParams readParams() const;

    sane::SaneEngine engine;
    /// Notes played from the editor's on-screen keyboard (merged into the MIDI stream).
    juce::MidiKeyboardState uiKeys;

    int safetyFaults() const { return safety.faultCount(); }
    /// Host tempo (BPM mode of the loop time). 120 until the host tells us.
    std::atomic<double> hostBpm { 120.0 };

    // ---- v0.3 modulation links (message thread, except the audio-thread mirror) -------------------------------
    // A source (velocity, key, random, env 1-2, LFO 1-4, wheel, pressure) is linked to any number of FLOAT parameters
    // (drag a source chip onto a knob). Each link has its own amount (-100..+100 % of the parameter's range). Stored in
    // the plugin state ("modLinks" property) and mirrored into a lock-free table for the audio thread.
    struct ModLink { int src = 0; juce::String paramId; float amount = 50.0f; };
    std::vector<ModLink> modLinks() const { return links; }
    bool isModulatable (const juce::String& paramId) const;
    /// False if not modulatable, already linked or the table is full.
    bool addModLink (int src, const juce::String& paramId, float amountPercent = 50.0f);
    void removeModLink (int src, const juce::String& paramId);
    void setModLinkAmount (int src, const juce::String& paramId, float amountPercent);
    void clearModLinks();
    void setDefaultLinks();   // the fresh-instance links (velocity / key -> strike position, key -> colour)
    /// Changes whenever the links change (the UI rebuilds its link list / rings).
    uint32_t linksVersion() const { return linksEpoch.load(); }
    /// The links that target a parameter (for the knob rings).
    std::vector<ModLink> linksFor (const juce::String& paramId) const;
    /// Live offset (normalised) a parameter gets right now from all its links (latest hit), for the UI.
    float liveOffset (const juce::String& paramId) const;

private:
    pvst::SafetyStage safety;
    juce::AudioBuffer<float> scratch;

    // Generic parameter -> EngineParams binding for every float parameter that has a field (see EngineParams::field).
    struct Binding { juce::RangedAudioParameter* param = nullptr; std::atomic<float>* raw = nullptr; int offset = 0; bool global = false, ratio = false; };
    std::vector<Binding> bindings;
    std::map<juce::String, int> bindingOf;            // paramId -> index into bindings (message thread)
    // choices / ints / bools read explicitly
    std::atomic<float>* rawOf (const char* id) const { return apvts.getRawParameterValue (id); }

    std::vector<ModLink> links;                        // the truth (message thread)
    struct LinkSlot { std::atomic<int> binding { -1 }, src { 0 }; std::atomic<float> amount { 0.0f }; };
    std::array<LinkSlot, sane::kMaxLinks> linkSlots;
    std::atomic<uint32_t> linksEpoch { 1 };
    void commitLinks();
    void loadLinksFromText (const juce::String& text);
    static juce::String linksToText (const std::vector<ModLink>& l);
    void migrateLegacy();                              // v0.1/v0.2 "velocity -> X" knobs -> links (old projects)
    std::array<sane::ModLinkRT, sane::kMaxLinks> rtLinks {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SaneProcessor)
};
