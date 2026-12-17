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
