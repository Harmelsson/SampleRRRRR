#pragma once
// Maya — the plugin shell: audio passes through untouched; we only LISTEN (band analysis for the
// picture) and keep the images + parameters in the FL project.
//
// Safety: like SampleRRRRR (decided 2026-12-09 for pass-through plugins), Maya generates no sound and
// may sit on the master, where a limiter would change the user's mix. So only the part that can
// never colour normal audio runs: a non-finite sample (NaN / Inf) from upstream becomes silence.
#include <juce_audio_processors/juce_audio_processors.h>
#include "Analysis.h"
#include "ImageCloud.h"
#include "MayaParams.h"
#include "Renderer.h"

class MayaProcessor : public juce::AudioProcessor
{
public:
    MayaProcessor();
    ~MayaProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Maya"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // ---- Images (message thread writes, render thread reads a copy) ----
    void setImage (int layer, int slot, maya::ImagePtr img);
    maya::ImagePtr getImage (int layer, int slot) const;
    maya::ImageSet getImages() const;
    /// Bumped whenever an image changes (the UI refreshes its thumbnails).
    int imagesVersion() const { return imageVersion.load(); }
    void loadDefaultImages();
    static maya::ImagePtr builtin (int index); // generated once per process, shared by all instances

    // ---- Analysis, for the listeners (render thread) ----
    /// Copies the 6 inputs' band energies (this track, sidechain, send A..D) into `store` and points
    /// `in` at them (null = silent / stale send).
    void readBands (std::array<std::array<float, maya::kBands>, 6>& store, maya::ListenerInputs& in) const;

    int nanScrubbed() const { return scrubbed.load(); }
    bool hasSidechain() const;

private:
    maya::BandAnalyzer localAnalyzer, sideAnalyzer;
    maya::BandArray localBands {}, sideBands {};
    std::atomic<int64_t> lastProcessMs { 0 };
    std::atomic<int> scrubbed { 0 };
    std::atomic<float>* sendParam = nullptr;

    mutable juce::CriticalSection imageLock;
    std::array<std::array<maya::ImagePtr, maya::kImages>, maya::kLayers> images;
    std::atomic<int> imageVersion { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MayaProcessor)
};
