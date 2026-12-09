#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "RollingBuffer.h"

namespace ParamIDs
{
    inline constexpr auto lengthMode = "lengthMode";   // 0 = seconds, 1 = beats
    inline constexpr auto seconds    = "seconds";      // 10 .. 300
    inline constexpr auto beats      = "beats";        // 4 .. 32
    inline constexpr auto snap       = "snap";         // see SnapMode
}

// Shown in the window together with the CI build number, so the user can check that FL Studio
// loaded the newest build. Bump on every change (and VERSION in CMakeLists.txt with it).
inline constexpr const char* kVersion = "0.2.0";

enum class SnapMode { off = 0, bar, beat, halfBeat, step };

// Tempo information used to draw the beat grid and snap selections.
// ppq (quarter notes) at any absolute sample is extrapolated from one anchor.
struct GridInfo
{
    int64_t anchorSample = 0;
    double anchorPpq = 0.0;
    double bpm = 120.0;
    int numerator = 4, denominator = 4;
    double sampleRate = 44100.0;

    double samplesPerQuarter() const noexcept { return sampleRate * 60.0 / bpm; }
    double quartersPerBar() const noexcept    { return numerator * 4.0 / denominator; }

    double sampleToPpq (double sample) const noexcept { return anchorPpq + (sample - (double) anchorSample) / samplesPerQuarter(); }
    double ppqToSample (double ppq) const noexcept    { return (double) anchorSample + (ppq - anchorPpq) * samplesPerQuarter(); }

    // Length in quarter notes of one grid step for a snap mode (0 for off).
    double stepQuarters (SnapMode mode) const noexcept
    {
        switch (mode)
        {
            case SnapMode::bar:      return quartersPerBar();
            case SnapMode::beat:     return 1.0;
            case SnapMode::halfBeat: return 0.5;
            case SnapMode::step:     return 0.25;
            case SnapMode::off:      break;
        }
        return 0.0;
    }
};

class SampleRRRRRProcessor : public juce::AudioProcessor
{
public:
    static constexpr double kMaxSeconds = 300.0;

    SampleRRRRRProcessor();
    ~SampleRRRRRProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SampleRRRRR"; } // not JucePlugin_Name: tests compile this file without the plugin target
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

    //==============================================================================
    // UI-facing API. Callers on the message thread hold getBufferLock() while
    // reading the buffer so prepareToPlay can't reallocate underneath them.
    const RollingBuffer& getBuffer() const noexcept { return ring; }
    juce::CriticalSection& getBufferLock() noexcept { return bufferLock; }

    double getRecordingSampleRate() const noexcept { return currentSampleRate.load(); }
    int64_t getWindowLengthSamples() const;
    // Oldest absolute sample the UI should show (respects the window and Clear).
    int64_t getVisibleStart() const;
    GridInfo getGridInfo() const;

    void setFrozen (bool shouldFreeze) noexcept { frozen.store (shouldFreeze); }
    bool isFrozen() const noexcept { return frozen.load(); }
    void clearHistory() noexcept { visibleFloor.store (ring.getTotalWritten()); }

    SnapMode getSnapMode() const noexcept;
    juce::String describeWindow() const;

    /// How many non-finite samples (NaN / Inf) arrived from upstream and were replaced by silence.
    int scrubbedSamples() const noexcept { return scrubbed.load(); }

    juce::AudioProcessorValueTreeState params;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    RollingBuffer ring;
    juce::CriticalSection bufferLock;

    std::atomic<double> currentSampleRate { 44100.0 };
    std::atomic<double> hostBpm { 120.0 };
    std::atomic<int> sigNumerator { 4 }, sigDenominator { 4 };
    std::atomic<bool> frozen { false };
    std::atomic<int64_t> visibleFloor { 0 };
    std::atomic<int> scrubbed { 0 };

    // Grid anchor, written by the audio thread when it can take the lock without waiting.
    juce::SpinLock anchorLock;
    int64_t anchorSample = 0;
    double anchorPpq = 0.0, anchorBpm = 120.0;
    bool hasAnchor = false;

    std::atomic<float>* lengthModeParam = nullptr;
    std::atomic<float>* secondsParam = nullptr;
    std::atomic<float>* beatsParam = nullptr;
    std::atomic<float>* snapParam = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleRRRRRProcessor)
};
