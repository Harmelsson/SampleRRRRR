#pragma once
// Maya — the plugin shell: audio passes through untouched; we only LISTEN (band analysis for the
// picture) and keep the images + parameters in the FL project.
//
// Safety: like SampleRRRRR (decided 2026-12-09 for pass-through plugins), Maya generates no sound and
// may sit on the master, where a limiter would change the user's mix. So only the part that can
// never colour normal audio runs: a non-finite sample (NaN / Inf) from upstream becomes silence.
#include <juce_audio_processors/juce_audio_processors.h>
#include "Analysis.h"
#include "EarBus.h"
#include "ImageCloud.h"
#include "Media.h"
#include "MayaParams.h"
#include "Renderer.h"
#include "VisualState.h"
#include "VideoExport.h"

class MayaProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    MayaProcessor();
    ~MayaProcessor() override;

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

    // ---- Images and videos (3 layers x 4 slots, with their conversion settings) ----
    maya::MediaBank media;
    /// The picture's running state (time, SPIN angles, orbit, video clocks, listener levels, smoothed knobs).
    /// Kept here, not in the window, so closing / reopening the window or FL re-creating it (moving it to
    /// another screen) continues where it was: until v0.4.1 a SPIN-turned picture jumped back to 0 degrees.
    /// Only the window's render thread uses them (one window at a time).
    maya::VisualState visual;
    maya::Frame visualFrame;
    /// VIDEO tab: records what Maya shows into an .mp4, following FL's play / export (VideoExport.h).
    maya::VideoExporter exporter;
    /// RESET POSITION: layer `l`'s X, Y, Z, SCALE, TILT, TURN, SPIN back to their defaults, SPIN angle to 0.
    void resetPosition (int l);
    maya::ImagePtr getImage (int layer, int slot) const { return media.info (layer, slot).processed; }
    maya::ImageSet getImages() const { return media.images(); }
    int imagesVersion() const { return media.version(); }
    void loadDefaultImages();

    /// FL's song position in seconds (for videos with CLOCK = Song).
    double songSeconds() const { return songPos.load(); }

    // ---- What each listener hears ----
    // A listener's input is a NAME (kept in the project, not a host parameter, because the list of
    // tracks is open-ended): "" = this track, kSideInput = the sidechain, anything else = the Maya Ear
    // (or Maya SEND) of that name. A name that isn't there right now = silence, and it comes back on
    // its own when the Ear does (e.g. the project is opened and the Ear's track is loaded later).
    static constexpr const char* kSideInput = "@sidechain";
    juce::String listenerSource (int listener) const;
    void setListenerSource (int listener, const juce::String& name);
    static juce::String sourceDisplayName (const juce::String& name);
    /// Names to offer: this track, sidechain, then every Ear / send that exists now.
    std::vector<maya::BusEntry> availableEars() const { return bus.list(); }

    /// Render thread: resolves the 4 listeners' inputs into band energies (`store`) and points `in` at them.
    void readBands (std::array<std::array<float, maya::kBands>, maya::kListeners>& store, maya::ListenerInputs& in);
    /// The last bands each listener heard (for the UI's spectrum).
    float listenerBand (int listener, int band) const { return heard[(size_t) listener][(size_t) band].load (std::memory_order_relaxed); }

    // ---- Modulation editing (message thread; used by drag-and-drop and the knobs' menus) ----
    /// Routes source -> target with `amount`: reuses the slot that already does it, else the first free one.
    /// Returns the slot index, or -1 if all slots are in use.
    int addModulation (int source, int target, float amount);
    void setModulationAmount (int slot, float amount);
    void removeModulation (int slot);
    /// Slots whose target is `target` (and that have a source).
    std::vector<int> modulationsOf (int target) const;
    int slotSource (int slot) const;
    int slotTarget (int slot) const;   // -1 = none
    float slotAmount (int slot) const;
    /// One click setup: listeners 1-4 onto the Ears that exist (by name: kick, bass, hats, snare...),
    /// with a routing per role. Replaces the listeners' slots (Slow wave / Drift slots stay).
    /// Returns a short description of what was done (shown in the panel).
    juce::String autoRouteEars();

    int nanScrubbed() const { return scrubbed.load(); }
    bool hasSidechain() const;

    /// Message-thread upkeep of this instance's SEND on the Ear bus (the timer calls it 4x a second).
    void tickBus();

private:
    void timerCallback() override { tickBus(); exporter.watchdog(); }
    void setParam (const juce::String& id, float value);

    maya::BandAnalyzer localAnalyzer, sideAnalyzer;
    maya::BandArray localBands {}, sideBands {};
    std::atomic<int64_t> lastProcessMs { 0 };
    std::atomic<int> scrubbed { 0 };
    std::atomic<float>* sendParam = nullptr;
    std::array<std::atomic<float>*, maya::kSlots> slotSrc {}, slotDst {}, slotAmt {};

    maya::EarBus bus;                       // Ears of other tracks (and this instance's SEND)
    const uint64_t sendOwner = maya::EarBus::newOwnerId();
    std::atomic<int> sendActive { 0 };      // which send this instance publishes now (0 = none)
    mutable juce::SpinLock sourceLock;
    std::array<juce::String, maya::kListeners> sources;
    std::array<std::array<std::atomic<float>, maya::kBands>, maya::kListeners> heard {};

    std::atomic<double> songPos { 0.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MayaProcessor)
};
