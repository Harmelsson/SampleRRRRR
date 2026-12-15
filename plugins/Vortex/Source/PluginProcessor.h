#pragma once
// Vortex — the plugin shell: parameters -> engine, output trim, safety stage, state.
// All the sound lives in VortexEngine.h; all the picture in PluginEditor.cpp.
#include <juce_audio_processors/juce_audio_processors.h>
#include "VortexEngine.h"
#include "VortexParams.h"
#include "dsp/SafetyStage.h"

class VortexProcessor : public juce::AudioProcessor
{
public:
    VortexProcessor();
    ~VortexProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Vortex"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.1; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    float value (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }
    vortex::Params readParams() const;

    vortex::Engine& getEngine() { return engine; }
    int safetyFaults() const { return safety.faultCount(); }
    int numActiveChannels() const { return numCh; }

private:
    vortex::Engine engine;
    int numCh = 2;
    juce::SmoothedValue<float> outGain;
    pvst::SafetyStage safety;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VortexProcessor)
};
