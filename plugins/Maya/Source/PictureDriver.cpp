#include "PictureDriver.h"
#include "PluginProcessor.h"
#include <cmath>

using namespace juce::gl;

namespace maya
{
void PictureDriver::release()
{
    if (fbo != 0) glDeleteFramebuffers (1, &fbo);
    if (tex != 0) glDeleteTextures (1, &tex);
    fbo = tex = 0;
    fw = fh = 0;
    haveImage = false;
}

void PictureDriver::fitAspect (int sw, int sh, int pw, int ph, int& x, int& y, int& w, int& h)
{
    const double a = (double) pw / juce::jmax (1, ph);
    if ((double) sw / juce::jmax (1, sh) > a) { h = sh; w = juce::jmin (sw, (int) std::lround (sh * a)); }
    else                                      { w = sw; h = juce::jmin (sh, (int) std::lround (sw / a)); }
    w = juce::jmax (1, w); h = juce::jmax (1, h);
    x = (sw - w) / 2;
    y = (sh - h) / 2;
}

void PictureDriver::advance (float dt)
{
    auto& frame = proc.visualFrame;
    ListenerInputs in;
    proc.readBands (bandStore, in);
    proc.visual.update (dt, in, frame, proc.songSeconds());
    for (int l = 0; l < kLayers; ++l)
        proc.media.setPlayback (l, frame.videoTime[l], frame.visibleMask[l]);
}

void PictureDriver::ensureExportTarget (int w, int h)
{
    if (fbo != 0 && fw == w && fh == h)
        return;
    if (tex == 0) glGenTextures (1, &tex);
    if (fbo == 0) glGenFramebuffers (1, &fbo);
    glBindTexture (GL_TEXTURE_2D, tex);
    glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindFramebuffer (GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glClearColor (0, 0, 0, 1);
    glClear (GL_COLOR_BUFFER_BIT);
    fw = w; fh = h;
    pixels.assign ((size_t) w * (size_t) h * 4, 0);
    haveImage = false;
}

void PictureDriver::drawExport (Renderer& r, float dt)
{
    // Always full resolution in the file (QUALITY only lightens the live window), and the feedback
    // effects (trails, tunnel...) step by the time since the last drawn picture.
    Frame f = proc.visualFrame;
    f.quality = 0;
    f.dt = dt;
    r.render (f, proc.getImages(), fw, fh, fbo);
    haveImage = true;
}

void PictureDriver::readAndSubmit (int first, int last)
{
    glBindFramebuffer (GL_READ_FRAMEBUFFER, fbo);
    glPixelStorei (GL_PACK_ALIGNMENT, 1);
    glReadPixels (0, 0, fw, fh, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glBindFramebuffer (GL_READ_FRAMEBUFFER, 0);
    proc.exporter.submitFrame (first, last, pixels.data());
    lastSubmitted = last;
}

void PictureDriver::blitToScreen (unsigned int screenFbo, int sw, int sh)
{
    int x, y, w, h;
    fitAspect (sw, sh, fw, fh, x, y, w, h);
    glBindFramebuffer (GL_DRAW_FRAMEBUFFER, screenFbo);
    glDisable (GL_SCISSOR_TEST);
    glClearColor (0, 0, 0, 1);
    glClear (GL_COLOR_BUFFER_BIT);
    if (haveImage)
    {
        glBindFramebuffer (GL_READ_FRAMEBUFFER, fbo);
        glBlitFramebuffer (0, 0, fw, fh, x, y, x + w, y + h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    }
    glBindFramebuffer (GL_FRAMEBUFFER, screenFbo);
}

void PictureDriver::renderFrame (Renderer& r, float dt, unsigned int screenFbo, int sw, int sh)
{
    auto& ex = proc.exporter;
    const auto job = ex.job();
    if (! job.active)
    {
        wasRecording = false;
        advance (dt);
        const auto s = ex.getSettings();
        int x = 0, y = 0, w = sw, h = sh;
        if (s.showFrame || ex.state() != VideoExporter::State::Idle)
            fitAspect (sw, sh, s.width(), s.height(), x, y, w, h);
        r.render (proc.visualFrame, proc.getImages(), w, h, screenFbo, x, y);
        return;
    }

    if (! wasRecording)
    {
        // A new recording: the feedback buffers start fresh at the video's size.
        wasRecording = true;
        lastSubmitted = -1;
        sinceDrawn = 0.0f;
        haveImage = false;
    }
    ensureExportTarget (job.width, job.height);

    if (! job.offline)
    {
        advance (dt);
        sinceDrawn += dt;
        const int due = ex.liveFramesDue() - 1;   // newest frame whose moment the song has reached
        if (due > lastSubmitted || ! haveImage)
        {
            drawExport (r, sinceDrawn);
            sinceDrawn = 0.0f;
            if (due > lastSubmitted)
                readAndSubmit (lastSubmitted + 1, due);
        }
    }
    else
    {
        // Draw every frame the audio thread asks for; keep the window alive (~6 refreshes a second at
        // worst) while FL renders.
        const double end = juce::Time::getMillisecondCounterHiRes() + 150.0;
        const float step = 1.0f / (float) juce::jmax (1, job.fps);
        for (int k = ex.pendingFrame(); k >= 0;)
        {
            advance (step);
            proc.media.waitForVisibleFrames (500);   // video slots: the picture for exactly this moment
            drawExport (r, step);
            readAndSubmit (k, k);
            if (juce::Time::getMillisecondCounterHiRes() > end)
                break;
            k = ex.waitForRequest (40);
        }
    }
    blitToScreen (screenFbo, sw, sh);
}
} // namespace maya
