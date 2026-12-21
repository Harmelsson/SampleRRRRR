#include "VideoDecoder.h"
#include <algorithm>

namespace maya
{
void shrinkToRGB (const uint8_t* src, int sw, int sh, long stride, int ri, int gi, int bi, int dw, int dh, uint8_t* dst)
{
    // Box filter: every output pixel averages the source pixels it covers (no aliasing shimmer when a
    // 1080p video becomes 384 px).
    for (int y = 0; y < dh; ++y)
    {
        const int y0 = y * sh / dh, y1 = std::max (y0 + 1, (y + 1) * sh / dh);
        for (int x = 0; x < dw; ++x)
        {
            const int x0 = x * sw / dw, x1 = std::max (x0 + 1, (x + 1) * sw / dw);
            unsigned r = 0, g = 0, b = 0, n = 0;
            for (int yy = y0; yy < y1; ++yy)
            {
                const uint8_t* row = src + (long) yy * stride;
                for (int xx = x0; xx < x1; ++xx)
                {
                    const uint8_t* p = row + xx * 4;
                    r += p[ri]; g += p[gi]; b += p[bi]; ++n;
                }
            }
            uint8_t* o = dst + ((size_t) y * (size_t) dw + (size_t) x) * 3;
            o[0] = (uint8_t) (r / n); o[1] = (uint8_t) (g / n); o[2] = (uint8_t) (b / n);
        }
    }
}
} // namespace maya

#include "VideoEncoder.h"
namespace maya
{
void rgbaToNV12 (const uint8_t* rgba, int w, int h, uint8_t* nv12)
{
    // BT.709, video range (Y 16..235, U/V 16..240): what H.264 players assume for HD material.
    uint8_t* yPlane = nv12;
    uint8_t* uv = nv12 + (size_t) w * (size_t) h;
    for (int y = 0; y < h; ++y)
    {
        const uint8_t* row = rgba + (size_t) y * (size_t) w * 4;
        uint8_t* out = yPlane + (size_t) y * (size_t) w;
        for (int x = 0; x < w; ++x)
        {
            const int r = row[x * 4], g = row[x * 4 + 1], b = row[x * 4 + 2];
            out[x] = (uint8_t) ((47 * r + 157 * g + 16 * b + 128) / 256 + 16);
        }
    }
    for (int y = 0; y < h; y += 2)
    {
        const uint8_t* r0 = rgba + (size_t) y * (size_t) w * 4;
        const uint8_t* r1 = r0 + (size_t) w * 4;
        uint8_t* out = uv + (size_t) (y / 2) * (size_t) w;
        for (int x = 0; x < w; x += 2)
        {
            int r = 0, g = 0, b = 0;
            for (const uint8_t* p : { r0 + x * 4, r0 + x * 4 + 4, r1 + x * 4, r1 + x * 4 + 4 })
            {
                r += p[0]; g += p[1]; b += p[2];
            }
            // Averages of the 2x2 block (r, g, b are 4x the mean).
            const int u = (-26 * r - 87 * g + 112 * b) / 1024 + 128;
            const int v = (112 * r - 102 * g - 10 * b) / 1024 + 128;
            out[x] = (uint8_t) std::clamp (u, 16, 240);
            out[x + 1] = (uint8_t) std::clamp (v, 16, 240);
        }
    }
}
} // namespace maya
