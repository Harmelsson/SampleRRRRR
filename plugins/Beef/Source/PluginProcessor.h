#pragma once
// Beef — the plugin shell: parameters -> engine, oversampling around the engine, output trim,
// safety stage, state. All the sound lives in BeefEngine.h.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "BeefEngine.h"
#include "BeefParams.h"
#include "dsp/SafetyStage.h"

class BeefProcessor : public juce::AudioProcessor
{
public:
    BeefProcessor();
    ~BeefProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Beef"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.5; } // MELT's comb rings out
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    float value (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }
    beef::Params readParams() const;

    /// Oversampling factor in use (4 at 44.1 / 48 kHz, 2 at 88.2 / 96, 1 above).
    int oversamplingFactor() const { return osFactor; }
    int safetyFaults() const { return safety.faultCount(); }

    // Meters for the editor (written by the audio thread, read by the UI).
    std::atomic<float> meterIn { 0.0f }, meterOut { 0.0f }, meterGr { 0.0f };

private:
    beef::Engine engine;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampler;
    int osFactor = 1;
    int numCh = 2;
    juce::SmoothedValue<float> outGain;
    pvst::SafetyStage safety;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BeefProcessor)
};
