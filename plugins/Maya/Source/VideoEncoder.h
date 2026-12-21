#pragma once
// Maya — writing the picture (and the track's audio) into a video file (v0.5, "export").
//
// Windows: Media Foundation's Sink Writer (built into Windows): H.264 video + AAC audio in an .mp4. No extra
// DLLs to ship. We hand it NV12 frames (converted here, BT.709), because YUV frames are always top-down in
// Media Foundation: no row-order surprises like the RGB ones that turned decoded videos upside down.
// Linux (the agent's container, for tests and demos): the `ffmpeg` command-line tool.
//
// Frames and audio are added in order; frame i is shown at i / fps seconds, audio sample s at s / rate.
// Blocking calls: use them from one background thread (VideoExporter's encoder thread).
#include <cstdint>
#include <memory>
#include <string>

namespace maya
{
struct EncoderSettings
{
    std::string path;          // .mp4, UTF-8
    int width = 1920, height = 1080, fps = 30;
    int videoBitrate = 12000000;   // bits per second
    bool audio = true;
    int sampleRate = 48000;    // 44100 or 48000 (the AAC encoder takes nothing else; VideoExporter resamples)
};

class VideoEncoder
{
public:
    virtual ~VideoEncoder() = default;
    virtual bool open (const EncoderSettings&, std::string& error) = 0;
    /// One frame, RGBA (alpha ignored), top row first, width * height * 4 bytes.
    virtual bool addFrame (const uint8_t* rgba) = 0;
    /// Stereo audio, interleaved 16-bit.
    virtual bool addAudio (const int16_t* interleaved, int numFrames) = 0;
    /// Finishes the file. Returns false (with `error`) if it could not be written.
    virtual bool finish (std::string& error) = 0;
};

std::unique_ptr<VideoEncoder> createVideoEncoder();

/// RGBA (top row first) -> NV12 (Y plane, then interleaved U/V at half resolution), BT.709, video range.
/// Width and height must be even. Shared, and exposed for tests.
void rgbaToNV12 (const uint8_t* rgba, int width, int height, uint8_t* nv12);
} // namespace maya
