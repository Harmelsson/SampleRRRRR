#pragma once
// Maya — one screen refresh of the picture, on the GL thread: advances the picture's state, draws it into
// the window and, while the VIDEO tab records, into the video file's frames (VideoExport.h).
// Lives outside the window class so the headless tests drive exactly the code the plugin runs.
//
//   not recording: draw into the window (letterboxed to the video's frame shape if SHOW FRAME is on);
//   live:          the picture runs on screen time; whenever the song reached a new video frame's moment,
//                  it is drawn at the video's size, read back and handed to the encoder; the window shows
//                  that image scaled;
//   offline (FL's song export): the picture runs on VIDEO time: one step of exactly 1/fps per frame the
//                  audio thread asks for, many frames per screen refresh, nothing in between.
#include <vector>
#include "Renderer.h"

class MayaProcessor;

namespace maya
{
class PictureDriver
{
public:
    explicit PictureDriver (MayaProcessor& p) : proc (p) {}
    /// GL context closing: frees the export buffer.
    void release();
    /// `dt` = seconds since the last refresh; the window's framebuffer and its size in pixels.
    void renderFrame (Renderer& renderer, float dt, unsigned int screenFbo, int screenW, int screenH);

    /// Where the picture sits in the window (letterbox), for tests.
    static void fitAspect (int screenW, int screenH, int picW, int picH, int& x, int& y, int& w, int& h);

private:
    void advance (float dt);
    void ensureExportTarget (int w, int h);
    void drawExport (Renderer& r, float dt);
    void readAndSubmit (int first, int last);
    void blitToScreen (unsigned int screenFbo, int screenW, int screenH);

    MayaProcessor& proc;
    std::array<std::array<float, kBands>, kListeners> bandStore {};
    unsigned int fbo = 0, tex = 0;
    int fw = 0, fh = 0;
    bool wasRecording = false, haveImage = false;
    int lastSubmitted = -1;
    float sinceDrawn = 0.0f;
    std::vector<uint8_t> pixels;
};
} // namespace maya
