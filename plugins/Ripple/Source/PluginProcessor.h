#pragma once
// Ripple — the plugin shell: MIDI + mouse events -> engine, parameters -> engine, output trim, safety stage,
// state, presets. All the sound lives in RippleEngine.h (+ the water in RippleField.h); the picture in
// PluginEditor.cpp.
#include <juce_audio_processors/juce_audio_processors.h>
#include "RippleEngine.h"
#include "CleanLimiter.h"
#include "RippleParams.h"
#include "dsp/SafetyStage.h"

class RippleProcessor : public juce::AudioProcessor
{
public:
    RippleProcessor();
    ~RippleProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Ripple"; }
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
    ripple::Params readParams() const;

    ripple::Engine& getEngine() { return engine; }
    int safetyFaults() const { return safety.faultCount(); }

    // ---- mouse -> audio thread (lock-free, the editor is the only writer) ------------------------
    enum class UiEventType { Drop, FingerDown, FingerMove, FingerUp };
    struct UiEvent { UiEventType type; float x, y, a, b; };
    void pushUiEvent (const UiEvent& e);

    // Built-in presets (all parameters glide to the preset's values).
    juce::StringArray factoryPresetNames() const;
    void loadFactoryPreset (int index);
    juce::String currentPresetName() const { return apvts.state.getProperty ("presetName", "Mystic organ").toString(); }

private:
    void handleMidi (const juce::MidiMessage&);
    void drainUiEvents();

    ripple::Engine engine;
    juce::SmoothedValue<float> outGain;
    ripple::CleanLimiter limiter;
    pvst::SafetyStage safety;
    std::vector<float> monoScratch;
    juce::AbstractFifo uiFifo { 512 };
    std::array<UiEvent, 512> uiEvents {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RippleProcessor)
};
