#pragma once
// Maya — the 3 x 4 image slots: what is loaded (still picture or video), its conversion settings
// (ADJUST), and the finished, GPU-ready result the renderer draws.
//
// A background thread ("media worker") turns sources into finished pictures:
//   * a still: once, and again whenever its ADJUST settings change (~20 ms);
//   * a video: every time the frame that should be on screen changes (~5 ms per frame, 65k dots,
//     no sorting). Only frames of slots that are visible right now are built, and only while the
//     picture is being rendered (the render thread reports each layer's video time + visible slots),
//     so a closed window costs nothing.
// Decoding a video file runs on its own thread (seconds), with progress for the UI.
#include <juce_core/juce_core.h>
#include <array>
#include <memory>
#include "ImageCloud.h"
#include "MayaParams.h"
#include "Renderer.h"
#include "VideoDecoder.h"

namespace maya
{
struct VideoClip
{
    juce::String name, path;
    int width = 0, height = 0;
    double fps = 30.0;
    std::vector<std::vector<uint8_t>> frames; // RGB
};
using VideoPtr = std::shared_ptr<const VideoClip>;

/// Built-in pictures, generated once per process and shared by all instances.
StillPtr cachedBuiltin (int index);

/// What the UI shows about one slot.
struct SlotInfo
{
    enum Kind { Empty, Still, Video };
    Kind kind = Empty;
    juce::String name, path;
    Adjust adjust;
    ImagePtr processed;      // what is on screen (null while a video decodes)
    bool decoding = false;
    float progress = 0.0f;
    juce::String error;
    int frames = 0, width = 0, height = 0;
    double fps = 0.0;
};

class MediaBank : private juce::Thread
{
public:
    /// Videos are shrunk to this many pixels on the long side and kept under this many bytes each.
    static constexpr int kVideoMaxSide = 384;
    static constexpr size_t kVideoBudget = (size_t) 240 << 20;

    MediaBank();
    ~MediaBank() override;

    void setStill (int layer, int slot, StillPtr source, const Adjust& adjust = {});
    void loadVideo (int layer, int slot, const juce::File& file, const Adjust& adjust = {});
    void clear (int layer, int slot);
    void setAdjust (int layer, int slot, const Adjust& adjust);
    Adjust getAdjust (int layer, int slot) const;
    SlotInfo info (int layer, int slot) const;

    /// Finished pictures for the renderer.
    ImageSet images() const;
    /// Bumped whenever something the UI shows changed.
    int version() const { return changeCounter.load(); }

    /// Render thread, every frame: the layer's video time (seconds) and which slots are visible (bit mask).
    void setPlayback (int layer, double videoSeconds, int visibleMask);
    /// Frame index of a clip at a time (loops; negative time plays backwards). Public for tests.
    static int frameAt (double seconds, double fps, int numFrames);

    /// Video export (render thread): waits until every VISIBLE video shows the frame for its current time
    /// (the worker builds it in a few ms), so an exported frame never shows a stale video picture.
    /// Videos still decoding are not waited for. Returns false on timeout.
    bool waitForVisibleFrames (int timeoutMs);
    /// Tests: waits until every slot is finished (no decode, no pending rebuild).
    bool waitUntilIdle (int timeoutMs);

    void writeState (juce::XmlElement& imagesElement) const;
    void readState (const juce::XmlElement& imagesElement);

private:
    void run() override;
    struct DecodeJob
    {
        std::atomic<bool> cancel { false };
        std::atomic<float> progress { 0.0f };
        std::atomic<bool> finished { false };
    };
    struct Slot
    {
        SlotInfo::Kind kind = SlotInfo::Empty;
        StillPtr still;
        VideoPtr video;
        juce::String name, path, error;
        Adjust adjust;
        int want = 0, done = -1, doneFrame = -1;
        ImagePtr processed;
        std::shared_ptr<DecodeJob> job;
    };
    void changed (Slot& s) { ++s.want; ++changeCounter; notify(); }
    void cancelJob (Slot& s);

    mutable juce::CriticalSection lock;
    std::array<std::array<Slot, kImages>, kLayers> slots;
    std::array<std::atomic<double>, kLayers> videoTime {};
    std::array<std::atomic<int>, kLayers> visible {};
    std::atomic<int> changeCounter { 0 };
    std::atomic<int> busyDecodes { 0 };
    juce::ThreadPool decoders { juce::ThreadPoolOptions{}.withNumberOfThreads (1) };
};
} // namespace maya
