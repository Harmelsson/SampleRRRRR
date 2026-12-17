// Video decoding on Linux / macOS through the `ffmpeg` command-line tool (see VideoDecoder.h).
// Used by the agent's headless tests and demo renders; the product itself targets Windows.
#if ! defined(_WIN32)
 #include <juce_core/juce_core.h>
 #include <cmath>
 #include "VideoDecoder.h"

namespace maya
{
bool decodeVideo (const std::string& utf8Path, int maxSide, size_t byteBudget,
                  std::atomic<bool>& cancel, std::atomic<float>& progress, DecodedVideo& out)
{
    out = {};
    progress = 0.0f;
    juce::ChildProcess probe;
    if (! probe.start (juce::StringArray { "ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
                                           "stream=width,height,r_frame_rate:format=duration", "-of", "default=nw=1", utf8Path }))
    {
        out.error = "ffprobe not found";
        return false;
    }
    const auto info = juce::StringArray::fromLines (probe.readAllProcessOutput());
    int w = 0, h = 0;
    double fps = 30.0, dur = 0.0;
    for (auto& line : info)
    {
        const auto k = line.upToFirstOccurrenceOf ("=", false, false), v = line.fromFirstOccurrenceOf ("=", false, false);
        if (k == "width") w = v.getIntValue();
        else if (k == "height") h = v.getIntValue();
        else if (k == "r_frame_rate") { const double a = v.upToFirstOccurrenceOf ("/", false, false).getDoubleValue(), b = v.fromFirstOccurrenceOf ("/", false, false).getDoubleValue(); if (a > 0 && b > 0) fps = a / b; }
        else if (k == "duration") dur = v.getDoubleValue();
    }
    if (w <= 0 || h <= 0) { out.error = "no video stream"; return false; }
    const double s = std::min (1.0, (double) maxSide / (double) std::max (w, h));
    const int ow = std::max (2, (int) std::lround (w * s) / 2 * 2), oh = std::max (2, (int) std::lround (h * s) / 2 * 2);
    const size_t frameBytes = (size_t) ow * (size_t) oh * 3;
    const size_t maxFrames = std::max<size_t> (1, byteBudget / frameBytes);
    double keepFps = fps;
    if (dur > 0.0 && dur * fps > (double) maxFrames)
        keepFps = (double) maxFrames / dur;

    juce::ChildProcess dec;
    if (! dec.start (juce::StringArray { "ffmpeg", "-v", "error", "-i", utf8Path, "-vf",
                                         "fps=" + juce::String (keepFps, 4) + ",scale=" + juce::String (ow) + ":" + juce::String (oh),
                                         "-f", "rawvideo", "-pix_fmt", "rgb24", "-" }))
    {
        out.error = "ffmpeg not found";
        return false;
    }
    out.width = ow;
    out.height = oh;
    out.fps = keepFps;
    std::vector<uint8_t> frame (frameBytes);
    size_t filled = 0;
    while (! cancel.load() && out.frames.size() < maxFrames)
    {
        const int got = dec.readProcessOutput (frame.data() + filled, (int) (frameBytes - filled));
        if (got <= 0) break;
        filled += (size_t) got;
        if (filled == frameBytes)
        {
            out.frames.push_back (frame);
            filled = 0;
            if (dur > 0.0) progress = (float) std::min (1.0, (double) out.frames.size() / (dur * keepFps));
        }
    }
    dec.kill();
    progress = 1.0f;
    if (out.frames.empty()) { out.error = "no frames could be decoded"; return false; }
    return ! cancel.load();
}
} // namespace maya
#endif
