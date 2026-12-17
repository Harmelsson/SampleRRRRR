#pragma once
// Maya — decoding a video file into small frames (all in memory, so playback can loop, run backwards
// and follow FL's song position without any seeking).
//
// Windows: Media Foundation (built into Windows: mp4 / mov with H.264, wmv, most avi; HEVC / VP9 only if
// the Windows codec extension is installed). No extra DLLs to ship.
// Linux (the agent's container, for tests and demos): the `ffmpeg` command-line tool if installed.
// Frames are shrunk to `maxSide` pixels; if the whole clip would not fit into `byteBudget`, frames are
// skipped evenly (lower frame rate) so it does.
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace maya
{
struct DecodedVideo
{
    int width = 0, height = 0;
    double fps = 0.0;                          // of the kept frames
    std::vector<std::vector<uint8_t>> frames;  // RGB, width * height * 3 each, top row first
    std::string error;                         // empty = fine
};

/// Blocking; call on a background thread. `progress` goes 0..1; set `cancel` to stop early.
bool decodeVideo (const std::string& utf8Path, int maxSide, size_t byteBudget,
                  std::atomic<bool>& cancel, std::atomic<float>& progress, DecodedVideo& out);

/// Box-filter downscale of one 4-byte-per-pixel frame (byte order given) into RGB. Shared by the decoders.
void shrinkToRGB (const uint8_t* src, int srcW, int srcH, long srcStride, int rIdx, int gIdx, int bIdx,
                  int dstW, int dstH, uint8_t* dst);
} // namespace maya
