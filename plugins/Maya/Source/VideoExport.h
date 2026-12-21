#pragma once
// Maya — EXPORT: turns what Maya shows into a video file, frame-exact with the song (v0.5).
//
// The picture is driven by FL's automation and the music, so the "timeline" is FL's. Recording follows FL:
// press REC ARM, then
//   * press play in FL: Maya records while the song plays ("live"). The window draws the export frames as
//     fast as it can; if the computer can't keep up, a frame is shown twice (the file stays in sync).
//   * or export the song in FL (File > Export > WAV/MP3): FL then renders faster or slower than real time
//     ("offline"), and Maya renders EVERY video frame at exactly its moment of the song: for each frame the
//     audio thread waits until the window has drawn it. Perfect sync, any resolution, any computer speed.
//     The Maya window must stay open (the drawing happens there).
// Recording stops when FL stops (or STOP). The file gets the track's audio (what Maya hears = the master).
//
// Threads:
//   audio thread  -> transport(), frame boundaries, audio into a FIFO, (offline) waits for frames
//   GL thread     -> asks which frames are due, renders them, hands the pixels over (submitFrame)
//   encoder thread-> pulls frames + audio, writes the file (VideoEncoder), finishes it
//   message thread-> settings, ARM / STOP, status for the UI
#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <vector>

namespace maya
{
struct ExportFormat { const char* name; int width, height; };
/// The frame sizes offered (index = ExportSettings::format).
const std::vector<ExportFormat>& exportFormats();
juce::StringArray exportFpsChoices();     // "24", "25", "30", "50", "60"
juce::StringArray exportQualityChoices(); // Good, High, Max

struct ExportSettings
{
    int format = 0;       // index into exportFormats()
    int fps = 30;
    int quality = 1;      // 0 good, 1 high, 2 max
    bool audio = true;
    bool showFrame = true; // the window shows the video's frame shape (black bars), also when not recording
    juce::String folder;  // empty = Videos/Maya

    int width() const;
    int height() const;
    int bitrate() const;  // bits per second
    juce::File folderOrDefault() const;
    void toXml (juce::XmlElement&) const;
    static ExportSettings fromXml (const juce::XmlElement&);
};

class VideoExporter : private juce::Thread
{
public:
    enum class State { Idle, Armed, Recording, Finishing };

    VideoExporter();
    ~VideoExporter() override;

    // ---- message thread ----
    void setSettings (const ExportSettings&);   // ignored while recording
    ExportSettings getSettings() const;
    void arm();          // waits for FL to play / export
    void stop();         // disarm, or end the recording now (the file is finished)
    State state() const { return st.load(); }
    /// One line for the UI: what is happening, or what was saved / went wrong.
    juce::String statusText() const;
    juce::File lastFile() const;
    double recordedSeconds() const;
    /// Called a few times a second (processor timer): ends a recording when the host stopped calling us.
    void watchdog();

    // ---- audio thread ----
    /// Start of every processBlock. `playing` = FL plays or renders. Starts / stops a recording.
    void transport (bool playing, bool offline, double sampleRate);
    bool isRecording() const { return st.load() == State::Recording; }
    /// Sample offset (in this block of `numSamples`) of the next video frame's moment, or -1 if none in it.
    int nextFrameOffset (int numSamples) const;
    /// The audio has reached the next frame's moment. Live: just counts. Offline: asks the window to draw it
    /// and waits (up to a few seconds) until it did.
    void frameReached();
    /// The block's audio (after all of its frames), into the video's sound track.
    void pushAudio (const float* left, const float* right, int numSamples);

    // ---- GL thread ----
    struct Job { bool active = false, offline = false; int width = 0, height = 0, fps = 30; };
    Job job() const;
    /// Offline: the frame the audio thread is waiting for (-1 = none). Live: -1.
    int pendingFrame() const;
    /// Live: how many frames are due by now (frames 0 .. due-1 should exist).
    int liveFramesDue() const;
    /// Frames [first, last] all show this picture (RGBA, BOTTOM row first, as glReadPixels gives it).
    /// Live: dropped if the encoder is behind (that frame repeats). Offline: waits for room.
    void submitFrame (int first, int last, const uint8_t* rgbaBottomUp);
    /// The window tells whether it can draw right now (offline export needs it open).
    void setRendererAlive (bool alive) { rendererAlive.store (alive); }
    /// Offline: wait up to `ms` for the audio thread to ask for a frame (lets the window draw many export
    /// frames per screen refresh). Returns the frame (-1 = none came).
    int waitForRequest (int ms);

private:
    void run() override;
    void startRecording (double sampleRate, bool offline);
    void finishFromAudioThread();
    void setStatus (const juce::String&);

    mutable std::mutex settingsLock;
    ExportSettings settings, active;
    std::atomic<State> st { State::Idle };
    std::atomic<bool> offlineMode { false }, rendererAlive { false }, stopRequested { false };
    std::atomic<double> rate { 48000.0 };
    std::atomic<int64_t> samples { 0 };          // recorded so far
    std::atomic<int> nextFrame { 0 };            // next frame whose moment the audio hasn't reached
    std::atomic<int> requested { -1 }, submitted { -1 };
    std::atomic<int64_t> lastBlockMs { 0 };
    std::atomic<int> missedFrames { 0 };         // frames the file shows twice because the picture came late
    std::atomic<int> consecutiveTimeouts { 0 };  // offline: the window stopped drawing -> stop waiting for it
    juce::WaitableEvent frameDone, frameRequested;
    std::atomic<int> encoded { 0 };              // frames written to the file

    // Frames waiting for the encoder.
    struct PendingFrame { int first, last; std::vector<uint8_t> rgba; };
    std::mutex queueLock;
    std::deque<PendingFrame> frames;
    std::vector<std::vector<uint8_t>> spare;     // recycled pixel buffers (a 1080p frame is 8 MB)
    std::condition_variable queueSpace;
    size_t maxQueued = 6;

    // Audio waiting for the encoder (stereo float, lock-free single producer / single consumer).
    juce::AbstractFifo audioFifo { 1 << 21 };   // ~43 s at 48 kHz; the encoder drains it every few ms
    std::vector<float> audioL, audioR;
    std::atomic<bool> audioOverflow { false };

    mutable std::mutex statusLock;
    juce::String status;
    juce::File file, saved;
};
} // namespace maya
