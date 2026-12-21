// Maya — video export (see VideoExport.h for how recording follows FL and which thread does what).
#include "VideoExport.h"
#include "VideoEncoder.h"
#include <algorithm>
#include <cmath>

namespace maya
{
namespace
{
int64_t nowMs() { return (int64_t) juce::Time::getMillisecondCounter(); }

juce::String clock (double seconds)
{
    const int s = juce::jmax (0, (int) seconds);
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}
} // namespace

const std::vector<ExportFormat>& exportFormats()
{
    // Widths/heights are even (H.264 needs that). The names say what they're for, so nobody has to know
    // what "9:16" means.
    static const std::vector<ExportFormat> f {
        { "16:9  1920x1080 (YouTube HD)", 1920, 1080 },
        { "16:9  1280x720 (fast)", 1280, 720 },
        { "16:9  3840x2160 (4K, heavy)", 3840, 2160 },
        { "9:16  1080x1920 (Reels / TikTok / Shorts)", 1080, 1920 },
        { "1:1  1080x1080 (square post)", 1080, 1080 },
        { "4:5  1080x1350 (Instagram feed)", 1080, 1350 },
        { "21:9  2560x1080 (cinema wide)", 2560, 1080 },
    };
    return f;
}

juce::StringArray exportFpsChoices() { return { "24", "25", "30", "50", "60" }; }
juce::StringArray exportQualityChoices() { return { "Good (small file)", "High", "Max (big file)" }; }

int ExportSettings::width() const  { return exportFormats()[(size_t) juce::jlimit (0, (int) exportFormats().size() - 1, format)].width; }
int ExportSettings::height() const { return exportFormats()[(size_t) juce::jlimit (0, (int) exportFormats().size() - 1, format)].height; }

int ExportSettings::bitrate() const
{
    // Bits per pixel per frame. Maya's pictures are thousands of fine moving dots + glow: they compress
    // much worse than filmed video, so these are on the generous side (1080p30 High ~ 12 Mbit/s).
    static const double bpp[] = { 0.10, 0.20, 0.35 };
    const double b = bpp[juce::jlimit (0, 2, quality)] * width() * height() * fps;
    return (int) juce::jlimit (2.0e6, 100.0e6, b);
}

juce::File ExportSettings::folderOrDefault() const
{
    if (folder.isNotEmpty() && juce::File::isAbsolutePath (folder))
        return juce::File (folder);
    return juce::File::getSpecialLocation (juce::File::userMoviesDirectory).getChildFile ("Maya");
}

void ExportSettings::toXml (juce::XmlElement& e) const
{
    e.setAttribute ("format", format);
    e.setAttribute ("fps", fps);
    e.setAttribute ("quality", quality);
    e.setAttribute ("audio", audio ? 1 : 0);
    e.setAttribute ("frame", showFrame ? 1 : 0);
    e.setAttribute ("folder", folder);
}

ExportSettings ExportSettings::fromXml (const juce::XmlElement& e)
{
    ExportSettings s;
    s.format = juce::jlimit (0, (int) exportFormats().size() - 1, e.getIntAttribute ("format", 0));
    const int f = e.getIntAttribute ("fps", 30);
    s.fps = exportFpsChoices().contains (juce::String (f)) ? f : 30;
    s.quality = juce::jlimit (0, 2, e.getIntAttribute ("quality", 1));
    s.audio = e.getIntAttribute ("audio", 1) != 0;
    s.showFrame = e.getIntAttribute ("frame", 1) != 0;
    s.folder = e.getStringAttribute ("folder");
    return s;
}

// ---------------------------------------------------------------------------------------------------
VideoExporter::VideoExporter() : juce::Thread ("Maya video export") {}

VideoExporter::~VideoExporter()
{
    // Closing the project mid-recording: finish the file rather than leave a broken one.
    if (st.load() == State::Recording)
        st.store (State::Finishing);
    else if (st.load() == State::Armed)
        st.store (State::Idle);
    queueSpace.notify_all();
    stopThread (60000);   // finishing writes the remaining frames; give it time
}

void VideoExporter::setSettings (const ExportSettings& s)
{
    const std::lock_guard<std::mutex> l (settingsLock);
    settings = s;
}

ExportSettings VideoExporter::getSettings() const
{
    const std::lock_guard<std::mutex> l (settingsLock);
    return settings;
}

void VideoExporter::setStatus (const juce::String& s)
{
    const std::lock_guard<std::mutex> l (statusLock);
    status = s;
}

juce::File VideoExporter::lastFile() const
{
    const std::lock_guard<std::mutex> l (statusLock);
    return saved;
}

double VideoExporter::recordedSeconds() const { return (double) samples.load() / juce::jmax (1.0, rate.load()); }

void VideoExporter::arm()
{
    if (st.load() != State::Idle)
        return;
    if (isThreadRunning())
        stopThread (2000);   // the previous recording's thread has finished its work; let it exit
    {
        const std::lock_guard<std::mutex> l (settingsLock);
        active = settings;
    }
    if (audioL.empty())
    {
        audioL.assign ((size_t) audioFifo.getTotalSize(), 0.0f);
        audioR.assign ((size_t) audioFifo.getTotalSize(), 0.0f);
    }
    stopRequested.store (false);
    setStatus ({});
    st.store (State::Armed);
    startThread();
}

void VideoExporter::stop()
{
    State s = State::Armed;
    if (st.compare_exchange_strong (s, State::Idle))
        return;
    if (s == State::Recording)
    {
        stopRequested.store (true);
        frameDone.signal();
        // Nobody is calling processBlock (FL stopped, plugin disabled): finish from here.
        if (nowMs() - lastBlockMs.load() > 500)
        {
            State r = State::Recording;
            if (st.compare_exchange_strong (r, State::Finishing))
                queueSpace.notify_all();
        }
    }
}

void VideoExporter::watchdog()
{
    // FL may simply stop calling us after an export, without a "stopped" block: end the recording then.
    if (st.load() == State::Recording && nowMs() - lastBlockMs.load() > 2000)
    {
        State r = State::Recording;
        if (st.compare_exchange_strong (r, State::Finishing))
            queueSpace.notify_all();
    }
}

juce::String VideoExporter::statusText() const
{
    switch (st.load())
    {
        case State::Armed:
            return "ARMED. Press play in FL to record live, or export the song (File > Export) for a perfect render.";
        case State::Recording:
        {
            ExportSettings a;
            {
                const std::lock_guard<std::mutex> l (settingsLock);
                a = active;
            }
            juce::String t = (offlineMode.load() ? "RENDERING with FL's export  " : "REC  ") + clock (recordedSeconds())
                           + "   " + juce::String (a.width()) + "x" + juce::String (a.height()) + " " + juce::String (a.fps) + " fps";
            if (offlineMode.load() && consecutiveTimeouts.load() >= 3)
                t << "   Maya's window stopped drawing: the video froze. Keep the window open while exporting.";
            else if (const int m = missedFrames.load(); m > 0)
                t << "   (" << m << " frames shown twice: computer too slow for live; FL's export has no such limit)";
            return t;
        }
        case State::Finishing:
            return "Saving the video...";
        case State::Idle:
        default: break;
    }
    const std::lock_guard<std::mutex> l (statusLock);
    return status.isNotEmpty() ? status : juce::String ("Press REC ARM, then play or export the song in FL.");
}

// ---- audio thread ----------------------------------------------------------------------------------
void VideoExporter::transport (bool playing, bool offline, double sampleRate)
{
    lastBlockMs.store (nowMs());
    const State s = st.load();
    if (s == State::Armed && playing && ! stopRequested.load())
        startRecording (sampleRate, offline);
    else if (s == State::Recording && (! playing || stopRequested.load()))
        finishFromAudioThread();
}

void VideoExporter::startRecording (double sampleRate, bool offline)
{
    // Only touched by the audio thread while Armed: the encoder thread reads none of this yet.
    rate.store (sampleRate > 0 ? sampleRate : 48000.0);
    offlineMode.store (offline);
    samples.store (0);
    nextFrame.store (0);
    requested.store (-1);
    submitted.store (-1);
    encoded.store (0);
    missedFrames.store (0);
    consecutiveTimeouts.store (0);
    audioOverflow.store (false);
    audioFifo.reset();
    st.store (State::Recording);
}

void VideoExporter::finishFromAudioThread()
{
    State r = State::Recording;
    if (st.compare_exchange_strong (r, State::Finishing))
    {
        frameDone.signal();
        frameRequested.signal();
        queueSpace.notify_all();
    }
}

int VideoExporter::nextFrameOffset (int numSamples) const
{
    if (st.load() != State::Recording)
        return -1;
    int fps;
    {
        // The audio thread must not wait on a lock the message thread holds: `active` only changes in
        // arm(), never while Recording, so reading it without the lock is safe here.
        fps = active.fps;
    }
    // Frame k shows the moment k / fps seconds after the start: sample ceil (k * rate / fps).
    const double r = rate.load();
    const int64_t at = (int64_t) std::ceil ((double) nextFrame.load() * r / fps - 1.0e-9);
    const int64_t off = at - samples.load();
    return off >= 0 && off < numSamples ? (int) off : (off < 0 ? 0 : -1);
}

void VideoExporter::frameReached()
{
    const int k = nextFrame.load();
    if (offlineMode.load() && consecutiveTimeouts.load() < 3)
    {
        requested.store (k);
        frameRequested.signal();
        const int64_t start = nowMs();
        const int64_t limit = k == 0 ? 8000 : 3000;   // the first frame may wait for shaders / buffers
        bool timedOut = false;
        while (submitted.load() < k && ! stopRequested.load() && st.load() == State::Recording)
        {
            frameDone.wait (20);
            lastBlockMs.store (nowMs());   // still alive, just waiting (keeps the watchdog quiet)
            if (! rendererAlive.load() && nowMs() - start > 500) { timedOut = true; break; }
            if (nowMs() - start > limit) { timedOut = true; break; }
        }
        if (timedOut)
            consecutiveTimeouts.fetch_add (1);
        else
            consecutiveTimeouts.store (0);
    }
    nextFrame.store (k + 1);
}

void VideoExporter::pushAudio (const float* left, const float* right, int numSamples)
{
    if (st.load() != State::Recording)
        return;
    if (right == nullptr)
        right = left;
    int s1, n1, s2, n2;
    audioFifo.prepareToWrite (numSamples, s1, n1, s2, n2);
    if (n1 + n2 < numSamples)
        audioOverflow.store (true);   // encoder far behind: that audio is lost (never seen in practice)
    if (left != nullptr)
    {
        std::copy (left, left + n1, audioL.data() + s1);
        std::copy (right, right + n1, audioR.data() + s1);
        std::copy (left + n1, left + n1 + n2, audioL.data() + s2);
        std::copy (right + n1, right + n1 + n2, audioR.data() + s2);
    }
    else
    {
        std::fill_n (audioL.data() + s1, n1, 0.0f); std::fill_n (audioR.data() + s1, n1, 0.0f);
        std::fill_n (audioL.data() + s2, n2, 0.0f); std::fill_n (audioR.data() + s2, n2, 0.0f);
    }
    audioFifo.finishedWrite (n1 + n2);
    samples.fetch_add (numSamples);
}

// ---- GL thread -------------------------------------------------------------------------------------
VideoExporter::Job VideoExporter::job() const
{
    Job j;
    j.active = st.load() == State::Recording;
    j.offline = offlineMode.load();
    const std::lock_guard<std::mutex> l (settingsLock);
    j.width = active.width();
    j.height = active.height();
    j.fps = active.fps;
    return j;
}

int VideoExporter::pendingFrame() const
{
    if (! offlineMode.load() || st.load() != State::Recording)
        return -1;
    const int r = requested.load();
    return r > submitted.load() ? r : -1;
}

int VideoExporter::waitForRequest (int ms)
{
    const int64_t end = nowMs() + ms;
    for (;;)
    {
        if (const int f = pendingFrame(); f >= 0)
            return f;
        const int64_t left = end - nowMs();
        if (left <= 0 || st.load() != State::Recording)
            return -1;
        frameRequested.wait ((int) juce::jmin<int64_t> (left, 5));
    }
}

int VideoExporter::liveFramesDue() const { return st.load() == State::Recording ? nextFrame.load() : 0; }

void VideoExporter::submitFrame (int first, int last, const uint8_t* rgbaBottomUp)
{
    const State s = st.load();
    if ((s != State::Recording && s != State::Finishing) || last < first)
        return;
    size_t bytes;
    {
        const std::lock_guard<std::mutex> l (settingsLock);
        bytes = (size_t) active.width() * (size_t) active.height() * 4;
    }
    std::unique_lock<std::mutex> lock (queueLock);
    if (offlineMode.load())
        queueSpace.wait (lock, [&] { return frames.size() < maxQueued || st.load() == State::Idle; });
    else if (frames.size() >= maxQueued)
    {
        // Live and the encoder is behind: drop this picture; the file shows the previous one again.
        lock.unlock();
        submitted.store (juce::jmax (submitted.load(), last));
        frameDone.signal();
        return;
    }
    std::vector<uint8_t> px;
    if (! spare.empty()) { px = std::move (spare.back()); spare.pop_back(); }
    px.assign (rgbaBottomUp, rgbaBottomUp + bytes);
    frames.push_back ({ first, last, std::move (px) });
    lock.unlock();
    submitted.store (juce::jmax (submitted.load(), last));
    frameDone.signal();
}

// ---- encoder thread --------------------------------------------------------------------------------
void VideoExporter::run()
{
    // Wait for FL to start (or for a disarm).
    while (st.load() == State::Armed && ! threadShouldExit())
        wait (20);
    if (st.load() != State::Recording && st.load() != State::Finishing)
        return;

    ExportSettings a;
    {
        const std::lock_guard<std::mutex> l (settingsLock);
        a = active;
    }
    const double inRate = rate.load();
    // AAC in Windows takes 44.1 / 48 kHz only: other rates (88.2, 96 ...) are resampled to 48 kHz.
    const bool resample = std::abs (inRate - 44100.0) > 0.5 && std::abs (inRate - 48000.0) > 0.5;
    const int outRate = resample ? 48000 : (int) std::lround (inRate);

    const auto folder = a.folderOrDefault();
    folder.createDirectory();
    const auto out = folder.getChildFile ("Maya " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S") + ".mp4")
                         .getNonexistentSibling (false);
    EncoderSettings es;
    es.path = out.getFullPathName().toStdString();
    es.width = a.width();
    es.height = a.height();
    es.fps = a.fps;
    es.videoBitrate = a.bitrate();
    es.audio = a.audio;
    es.sampleRate = outRate;

    auto enc = createVideoEncoder();
    std::string err;
    if (! enc->open (es, err))
    {
        setStatus ("Couldn't start the video file (" + juce::String (err) + ") in " + folder.getFullPathName());
        st.store (State::Idle);
        queueSpace.notify_all();
        frameDone.signal();
        const std::lock_guard<std::mutex> l (queueLock);
        frames.clear();
        return;
    }

    const size_t bytes = (size_t) es.width * (size_t) es.height * 4, row = (size_t) es.width * 4;
    std::vector<uint8_t> picture (bytes, 0);   // the current picture, top row first (black until frame 0)
    int written = 0;
    bool failed = false;
    auto writeUpTo = [&] (int lastFrame)   // frames written..lastFrame all show `picture`
    {
        while (! failed && written <= lastFrame)
        {
            failed = ! enc->addFrame (picture.data());
            ++written;
        }
    };

    std::vector<int16_t> pcm;
    double resPos = 0.0;            // resampler: position in input samples, relative to `prevL/prevR`
    float prevL = 0.0f, prevR = 0.0f;
    auto pumpAudio = [&]
    {
        const int avail = audioFifo.getNumReady();
        if (avail <= 0)
            return;
        int s1, n1, s2, n2;
        audioFifo.prepareToRead (avail, s1, n1, s2, n2);
        if (a.audio)
        {
            auto toPcm = [] (float v) { return (int16_t) std::lround (juce::jlimit (-1.0f, 1.0f, std::isfinite (v) ? v : 0.0f) * 32767.0f); };
            pcm.clear();
            auto take = [&] (int start, int count)
            {
                for (int i = 0; i < count; ++i)
                {
                    const float l = audioL[(size_t) (start + i)], r = audioR[(size_t) (start + i)];
                    if (! resample)
                    {
                        pcm.push_back (toPcm (l)); pcm.push_back (toPcm (r));
                        continue;
                    }
                    // Linear interpolation between the previous and this sample (good enough for 88.2/96k down
                    // to 48k: the music's highs above 20 kHz fold back very quietly).
                    while (resPos <= 1.0)
                    {
                        const float t = (float) resPos;
                        pcm.push_back (toPcm (prevL + (l - prevL) * t));
                        pcm.push_back (toPcm (prevR + (r - prevR) * t));
                        resPos += inRate / outRate;
                    }
                    resPos -= 1.0;
                    prevL = l; prevR = r;
                }
            };
            take (s1, n1);
            take (s2, n2);
            if (! pcm.empty() && ! failed)
                failed = ! enc->addAudio (pcm.data(), (int) pcm.size() / 2);
        }
        audioFifo.finishedRead (n1 + n2);
    };

    for (;;)
    {
        // Frames from the window.
        std::deque<PendingFrame> got;
        {
            const std::lock_guard<std::mutex> l (queueLock);
            got.swap (frames);
        }
        queueSpace.notify_all();
        for (auto& f : got)
        {
            if (f.last >= written)
            {
                if (f.first > written)
                    missedFrames.fetch_add (f.first - written);   // picture came late: the old one repeats
                writeUpTo (f.first - 1);
                for (size_t y = 0; y < (size_t) es.height; ++y)   // GL rows are bottom-up
                    std::memcpy (picture.data() + y * row, f.rgba.data() + ((size_t) es.height - 1 - y) * row, row);
                writeUpTo (f.last);
            }
            const std::lock_guard<std::mutex> l (queueLock);
            if (spare.size() < 4)
                spare.push_back (std::move (f.rgba));
        }
        encoded.store (written);
        pumpAudio();

        if (st.load() == State::Finishing)
        {
            bool empty;
            {
                const std::lock_guard<std::mutex> l (queueLock);
                empty = frames.empty();
            }
            if (empty)
                break;
            continue;
        }
        if (got.empty())
            wait (4);
    }

    // The video is exactly as long as the recorded audio: every frame whose moment was reached.
    writeUpTo (nextFrame.load() - 1);
    pumpAudio();
    encoded.store (written);
    const bool finished = enc->finish (err);
    enc.reset();
    {
        const std::lock_guard<std::mutex> l (statusLock);
        if (finished && ! failed)
        {
            saved = out;
            status = "Saved: " + out.getFileName() + "  (" + clock ((double) written / es.fps) + ")";
            if (audioOverflow.load())
                status << "  Some audio was lost (computer too busy).";
        }
        else
        {
            status = "The video could not be written" + (err.empty() ? juce::String() : " (" + juce::String (err) + ")") + ".";
        }
    }
    {
        const std::lock_guard<std::mutex> l (queueLock);
        frames.clear();
    }
    st.store (State::Idle);
}
} // namespace maya
