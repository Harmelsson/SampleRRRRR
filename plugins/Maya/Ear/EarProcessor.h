#pragma once
// MAYA EAR — the tiny companion of Maya. Put it on a single mixer track (kick, bass, hats...): it lets
// the sound through untouched, splits it into the same 30 bands Maya uses, and publishes them on the
// Ear bus (../Source/EarBus.h) under a NAME. The Maya that shows the picture (usually on the master)
// lists every Ear by name, so each listener can hear exactly one track.
//
// The name: FL's mixer track name when the host tells us (VST3 track info), until the user types one or
// presses a role button (KICK, BASS, ...). Roles matter: Maya's AUTO-ROUTE picks a routing per role.
//
// Safety: like Maya / SampleRRRRR (pass-through plugins), only non-finite samples are scrubbed.
#include <juce_audio_processors/juce_audio_processors.h>
#include "Analysis.h"
#include "EarBus.h"

namespace mayaear { constexpr const char* kVersion = "0.3.0"; }

class EarProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    /// `busFile`: tests use their own bus; plugins use the default one.
    explicit EarProcessor (const juce::File& busFile = {});
    ~EarProcessor() override;

    void prepareToPlay (double sampleRate, int) override { analyzer.prepare (sampleRate); }
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Maya Ear"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    void updateTrackProperties (const TrackProperties&) override;

    /// The name Maya sees. `typed` = chosen by the user (then FL's track name no longer replaces it).
    juce::String getEarName() const;
    void setEarName (const juce::String& name, bool typed);
    bool isNameTyped() const { return typed.load(); }
    juce::String trackName() const;

    bool isHeard() const { return bus.isHeard (owner); }
    bool isMayaOpen() const { return bus.isViewerOpen(); }
    bool isOnBus() const { return bus.holdsSlot (owner); }
    float band (int k) const { return local[(size_t) k].load (std::memory_order_relaxed); }

    /// Message-thread work (claim the bus slot, publish the name, heartbeat). Called by the timer;
    /// tests call it directly.
    void tick();

private:
    void timerCallback() override { tick(); }

    maya::EarBus bus;
    const uint64_t owner = maya::EarBus::newOwnerId();
    maya::BandAnalyzer analyzer;
    maya::BandArray local {};             // also kept here for the Ear's own little spectrum
    mutable juce::SpinLock nameLock;
    juce::String name, track;
    std::atomic<bool> typed { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EarProcessor)
};
