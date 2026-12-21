#include "Media.h"
#include <cmath>
#include <mutex>

namespace maya
{
StillPtr cachedBuiltin (int index)
{
    // Generated once per process (FL loads every instance into the same process) and shared.
    static std::mutex m;
    static std::array<StillPtr, 8> cache;
    const std::lock_guard<std::mutex> g (m);
    index = juce::jlimit (0, builtinNames().size() - 1, index);
    if (cache[(size_t) index] == nullptr)
        cache[(size_t) index] = builtinSource (index);
    return cache[(size_t) index];
}

MediaBank::MediaBank() : juce::Thread ("Maya media")
{
    for (auto& v : videoTime) v.store (0.0);
    for (auto& v : visible) v.store (0);
    startThread (juce::Thread::Priority::normal);
}

MediaBank::~MediaBank()
{
    {
        const juce::ScopedLock sl (lock);
        for (auto& layer : slots)
            for (auto& s : layer)
                cancelJob (s);
    }
    decoders.removeAllJobs (true, 10000);
    stopThread (4000);
}

void MediaBank::cancelJob (Slot& s)
{
    if (s.job != nullptr)
        s.job->cancel = true;
    s.job = nullptr;
}

void MediaBank::setStill (int l, int i, StillPtr source, const Adjust& adjust)
{
    const juce::ScopedLock sl (lock);
    auto& s = slots[(size_t) l][(size_t) i];
    cancelJob (s);
    s.video = nullptr;
    s.path.clear();
    s.error.clear();
    s.processed = nullptr;
    s.doneFrame = -1;
    s.kind = source != nullptr ? SlotInfo::Still : SlotInfo::Empty;
    s.still = std::move (source);
    s.name = s.still != nullptr ? s.still->name : juce::String();
    s.adjust = adjust;
    changed (s);
}

void MediaBank::clear (int l, int i) { setStill (l, i, nullptr); }

void MediaBank::loadVideo (int l, int i, const juce::File& file, const Adjust& adjust)
{
    auto job = std::make_shared<DecodeJob>();
    {
        const juce::ScopedLock sl (lock);
        auto& s = slots[(size_t) l][(size_t) i];
        cancelJob (s);
        s.kind = SlotInfo::Video;
        s.still = nullptr;
        s.video = nullptr;
        s.processed = nullptr;
        s.doneFrame = -1;
        s.name = file.getFileName();
        s.path = file.getFullPathName();
        s.error = file.existsAsFile() ? juce::String() : "file not found";
        s.adjust = adjust;
        s.job = file.existsAsFile() ? job : nullptr;
        changed (s);
        if (! file.existsAsFile())
            return;
    }
    ++busyDecodes;
    decoders.addJob ([this, l, i, job, file]
    {
        auto clip = std::make_shared<VideoClip>();
        DecodedVideo dv;
        const bool ok = decodeVideo (file.getFullPathName().toStdString(), kVideoMaxSide, kVideoBudget, job->cancel, job->progress, dv);
        {
            const juce::ScopedLock sl (lock);
            auto& s = slots[(size_t) l][(size_t) i];
            if (s.job == job && ! job->cancel)
            {
                if (! dv.frames.empty())
                {
                    clip->name = file.getFileName();
                    clip->path = file.getFullPathName();
                    clip->width = dv.width;
                    clip->height = dv.height;
                    clip->fps = dv.fps > 0.0 ? dv.fps : 30.0;
                    clip->frames = std::move (dv.frames);
                    s.video = clip;
                }
                s.error = ok || ! dv.frames.empty() ? juce::String() : juce::String (dv.error);
                s.job = nullptr;
                changed (s);
            }
            job->finished = true;
        }
        --busyDecodes;
    });
}

void MediaBank::setAdjust (int l, int i, const Adjust& adjust)
{
    const juce::ScopedLock sl (lock);
    auto& s = slots[(size_t) l][(size_t) i];
    s.adjust = adjust;
    changed (s);
}

Adjust MediaBank::getAdjust (int l, int i) const
{
    const juce::ScopedLock sl (lock);
    return slots[(size_t) l][(size_t) i].adjust;
}

SlotInfo MediaBank::info (int l, int i) const
{
    const juce::ScopedLock sl (lock);
    const auto& s = slots[(size_t) l][(size_t) i];
    SlotInfo r;
    r.kind = s.kind;
    r.name = s.name;
    r.path = s.path;
    r.adjust = s.adjust;
    r.processed = s.processed;
    r.error = s.error;
    r.decoding = s.job != nullptr;
    r.progress = s.job != nullptr ? s.job->progress.load() : 1.0f;
    if (s.video != nullptr)
    {
        r.frames = (int) s.video->frames.size();
        r.fps = s.video->fps;
        r.width = s.video->width;
        r.height = s.video->height;
    }
    else if (s.still != nullptr)
    {
        r.width = s.still->width;
        r.height = s.still->height;
    }
    return r;
}

ImageSet MediaBank::images() const
{
    ImageSet set;
    const juce::ScopedLock sl (lock);
    for (int l = 0; l < kLayers; ++l)
        for (int i = 0; i < kImages; ++i)
            set.slots[(size_t) l][(size_t) i] = slots[(size_t) l][(size_t) i].processed;
    return set;
}

void MediaBank::setPlayback (int layer, double seconds, int mask)
{
    videoTime[(size_t) layer].store (seconds);
    const int old = visible[(size_t) layer].exchange (mask);
    juce::ignoreUnused (old);
    notify();
}

int MediaBank::frameAt (double seconds, double fps, int n)
{
    if (n <= 1)
        return 0;
    const double f = std::floor (seconds * fps);
    const double m = std::fmod (f, (double) n);
    return (int) (m < 0.0 ? m + n : m) % n;
}

bool MediaBank::waitForVisibleFrames (int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
    for (;;)
    {
        bool ready = true;
        {
            const juce::ScopedLock sl (lock);
            for (int l = 0; l < kLayers && ready; ++l)
                for (int i = 0; i < kImages && ready; ++i)
                {
                    const auto& s = slots[(size_t) l][(size_t) i];
                    if (s.video != nullptr && ! s.video->frames.empty() && (visible[(size_t) l].load() >> i & 1) != 0
                        && s.doneFrame != frameAt (videoTime[(size_t) l].load(), s.video->fps, (int) s.video->frames.size()))
                        ready = false;
                }
        }
        if (ready)
            return true;
        if (juce::Time::getMillisecondCounterHiRes() > end)
            return false;
        juce::Thread::sleep (1);
    }
}

bool MediaBank::waitUntilIdle (int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (juce::Time::getMillisecondCounter() < end)
    {
        bool idle = busyDecodes.load() == 0;
        {
            const juce::ScopedLock sl (lock);
            for (int l = 0; l < kLayers; ++l)
                for (int i = 0; i < kImages; ++i)
                {
                    const auto& s = slots[(size_t) l][(size_t) i];
                    if (s.kind != SlotInfo::Empty && (s.done != s.want || s.job != nullptr))
                        idle = false;
                    // A visible video must show the frame for the current time.
                    if (s.video != nullptr && ! s.video->frames.empty() && (visible[(size_t) l].load() >> i & 1) != 0
                        && s.doneFrame != frameAt (videoTime[(size_t) l].load(), s.video->fps, (int) s.video->frames.size()))
                        idle = false;
                }
        }
        if (idle)
            return true;
        juce::Thread::sleep (5);
    }
    return false;
}

void MediaBank::run()
{
    while (! threadShouldExit())
    {
        bool didWork = false;
        for (int l = 0; l < kLayers && ! threadShouldExit(); ++l)
            for (int i = 0; i < kImages; ++i)
            {
                // Copy what's needed under the lock, process outside it.
                SlotInfo::Kind kind;
                StillPtr still;
                VideoPtr video;
                Adjust adjust;
                int want, done, doneFrame;
                {
                    const juce::ScopedLock sl (lock);
                    const auto& s = slots[(size_t) l][(size_t) i];
                    kind = s.kind; still = s.still; video = s.video; adjust = s.adjust;
                    want = s.want; done = s.done; doneFrame = s.doneFrame;
                }
                ImagePtr result;
                int frame = -1;
                bool clearResult = false;
                if (kind == SlotInfo::Still && still != nullptr)
                {
                    if (want == done) continue;
                    result = processStill (*still, adjust);
                }
                else if (kind == SlotInfo::Video && video != nullptr && ! video->frames.empty())
                {
                    const bool isVisible = (visible[(size_t) l].load() >> i & 1) != 0;
                    frame = isVisible || doneFrame < 0 ? frameAt (videoTime[(size_t) l].load(), video->fps, (int) video->frames.size())
                                                       : doneFrame;
                    if (want == done && frame == doneFrame) continue;
                    const auto& rgb = video->frames[(size_t) frame];
                    const size_t px = (size_t) video->width * (size_t) video->height;
                    std::vector<uint8_t> rgba (px * 4);
                    for (size_t k = 0; k < px; ++k)
                    {
                        rgba[k * 4] = rgb[k * 3]; rgba[k * 4 + 1] = rgb[k * 3 + 1]; rgba[k * 4 + 2] = rgb[k * 3 + 2]; rgba[k * 4 + 3] = 255;
                    }
                    // Fixed seed: the same sampling pattern every frame, so the dots stay put where the video does.
                    result = processPixels (video->name, -1, video->width, video->height, std::move (rgba), adjust,
                                            kVideoPointBits, false, 777u);
                }
                else
                {
                    if (want == done) continue;
                    clearResult = true;
                }
                const juce::ScopedLock sl (lock);
                auto& s = slots[(size_t) l][(size_t) i];
                if (s.want == want && (s.kind == kind))
                {
                    s.processed = clearResult ? nullptr : result;
                    const bool firstOrSettings = s.done != want;
                    s.done = want;
                    s.doneFrame = frame;
                    if (firstOrSettings) ++changeCounter; // video frames alone don't bother the UI
                }
                didWork = true;
            }
        if (! didWork)
            wait (20);
    }
}

// ---- State ------------------------------------------------------------------------------------------
// Per slot: a built-in index, the (downscaled) picture itself as base64, or a video's file path
// (videos are too big for a project: if the file moves, the slot shows "file not found").
void MediaBank::writeState (juce::XmlElement& imgs) const
{
    const juce::ScopedLock sl (lock);
    for (int l = 0; l < kLayers; ++l)
        for (int i = 0; i < kImages; ++i)
        {
            const auto& s = slots[(size_t) l][(size_t) i];
            auto* e = imgs.createNewChildElement ("IMG");
            e->setAttribute ("layer", l);
            e->setAttribute ("slot", i);
            if (s.kind == SlotInfo::Empty)
                e->setAttribute ("empty", 1);
            else if (s.kind == SlotInfo::Video)
            {
                e->setAttribute ("name", s.name);
                e->setAttribute ("video", s.path);
            }
            else if (s.still != nullptr && s.still->builtin >= 0)
                e->setAttribute ("builtin", s.still->builtin);
            else if (s.still != nullptr)
            {
                e->setAttribute ("name", s.still->name);
                e->setAttribute ("data", s.still->encoded.toBase64Encoding());
            }
            if (! s.adjust.isDefault())
                s.adjust.toXml (*e->createNewChildElement ("ADJUST"));
        }
}

void MediaBank::readState (const juce::XmlElement& imgs)
{
    for (auto* e : imgs.getChildIterator())
    {
        const int l = e->getIntAttribute ("layer", -1), i = e->getIntAttribute ("slot", -1);
        if (l < 0 || l >= kLayers || i < 0 || i >= kImages)
            continue;
        Adjust adjust;
        if (auto* a = e->getChildByName ("ADJUST"))
            adjust = Adjust::fromXml (*a);
        if (e->hasAttribute ("video"))
            loadVideo (l, i, juce::File (e->getStringAttribute ("video")), adjust);
        else if (e->hasAttribute ("builtin"))
            setStill (l, i, cachedBuiltin (e->getIntAttribute ("builtin")), adjust);
        else if (e->hasAttribute ("data"))
        {
            juce::MemoryBlock mb;
            StillPtr still;
            if (mb.fromBase64Encoding (e->getStringAttribute ("data")))
                still = stillFromEncoded (mb, e->getStringAttribute ("name"));
            setStill (l, i, still, adjust);
        }
        else
            clear (l, i);
    }
}
} // namespace maya

