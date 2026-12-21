#pragma once
// Maya — the OpenGL renderer (runs on the GL thread only).
//
// Why the GPU: the user wants it light on the computer AND fluid. All per-dot work (morph, relief,
// flow, swirl, glitch, explode, dissolve, mirror copies, colour) happens in the vertex shader; the CPU
// only sets ~40 numbers per layer per frame. Up to 3 layers x 131k dots stay cheap.
//
// One frame:
//   1. the 3 layers are drawn (back first) into their own buffer: dot cloud, scan lines, mesh
//      (additive "glow" or "solid");
//   2. FEEDBACK: last frame, faded (TRAILS), zoomed (TUNNEL), rotated (TWIST), rippled (MELT),
//      hue-shifted (RAINBOW), combined with the layers by max() -> liquid trails, tunnels, smoke
//      that never brighten a still picture;
//   3. BLOOM: bright parts, quarter resolution, blurred;
//   4. COMPOSITE to the screen: colour split (CHROMA), flash, exposure, soft tone curve, vignette, grain.
// The scene buffers are half-float, so stacked glowing dots never clip before the tone curve.
#include <juce_opengl/juce_opengl.h>
#include <array>
#include <vector>
#include "ImageCloud.h"
#include "VisualState.h"

namespace maya
{
/// The images the renderer should show (pointers are compared: a new pointer = upload again).
struct ImageSet
{
    std::array<std::array<ImagePtr, kImages>, kLayers> slots;
};

class Renderer
{
public:
    Renderer() = default;
    ~Renderer() = default;

    /// Call with the GL context current. Returns false (and sets `error`) if shaders fail.
    bool init();
    /// Frees every GL object (GL context current).
    void release();
    bool isReady() const { return ready; }

    /// Draws one frame, width x height pixels, into the framebuffer `targetFbo` (0 = window) at
    /// (offsetX, offsetY). The whole framebuffer is cleared to black first, so a picture smaller than the
    /// window (the VIDEO tab's frame shape, e.g. 9:16 in a wide window) gets black bars.
    void render (const Frame& f, const ImageSet& images, int width, int height, unsigned int targetFbo,
                 int offsetX = 0, int offsetY = 0);

    juce::String error;
    int lastPointsDrawn = 0; // for tests / stats

private:
    struct GpuImage
    {
        ImagePtr src;
        unsigned int vbo = 0, tex = 0;
    };
    struct Grid { int rows = 0, cols = 0; unsigned int vbo = 0, ibo = 0; int hCount = 0, vCount = 0; };
    struct Target { unsigned int fbo = 0, tex = 0; int w = 0, h = 0; };

    void syncImages (const ImageSet& images);
    void ensureTarget (Target& t, int w, int h);
    void ensureGrid (Grid& g, int rows);
    void drawLayer (int layer, const Frame& f, const float* mvp, const float* palette, int fboW, int fboH);
    void fullscreen();

    unsigned int progDots = 0, progLines = 0, progFeedback = 0, progBright = 0, progBlur = 0, progComposite = 0;
    unsigned int vao = 0;
    std::array<std::array<GpuImage, kImages>, kLayers> gpu {};
    std::array<Grid, kLayers> grids {};
    Target scene[2], layerBuf, bloomA, bloomB;
    int current = 0;
    bool ready = false;
};
} // namespace maya
