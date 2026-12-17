#include "ImageCloud.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>

namespace maya
{
namespace
{
constexpr float kPi = 3.14159265358979f;

float clamp01 (float v) { return std::clamp (v, 0.0f, 1.0f); }
float smooth (float a, float b, float x) { const float t = clamp01 ((x - a) / (b - a)); return t * t * (3.0f - 2.0f * t); }
float ring (float d, float r, float w) { const float q = (d - r) / w; return std::exp (-q * q); }

float hash2 (int x, int y)
{
    uint32_t h = (uint32_t) x * 374761393u + (uint32_t) y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float) ((h ^ (h >> 16)) & 0xffffff) / 16777215.0f;
}

float valueNoise (float x, float y)
{
    const int xi = (int) std::floor (x), yi = (int) std::floor (y);
    const float fx = x - (float) xi, fy = y - (float) yi;
    const float ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy);
    const float a = hash2 (xi, yi), b = hash2 (xi + 1, yi), c = hash2 (xi, yi + 1), d = hash2 (xi + 1, yi + 1);
    return a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy;
}

float fbm (float x, float y, int oct)
{
    float s = 0.0f, amp = 0.5f;
    for (int i = 0; i < oct; ++i)
    {
        s += amp * valueNoise (x, y);
        x = x * 2.03f + 17.1f;
        y = y * 2.03f - 9.7f;
        amp *= 0.5f;
    }
    return s;
}

struct RGBA { float r = 0, g = 0, b = 0, a = 1; };

// ---- Built-in images. p = (x, y) in [-1, 1], y up. -----------------------------------------------
RGBA mandala (float x, float y)
{
    const float r = std::hypot (x, y), a = std::atan2 (y, x);
    float v = 0.0f;
    // Flower of life: centre circle + two rings of six.
    const float R = 0.22f;
    v += ring (r, R, 0.006f);
    for (int k = 0; k < 6; ++k)
    {
        const float ang = (float) k * kPi / 3.0f;
        v += ring (std::hypot (x - R * std::cos (ang), y - R * std::sin (ang)), R, 0.006f);
        const float ang2 = ang + kPi / 6.0f, d2 = R * std::sqrt (3.0f);
        v += 0.8f * ring (std::hypot (x - d2 * std::cos (ang2), y - d2 * std::sin (ang2)), R, 0.006f) * (r < 0.62f ? 1.0f : 0.0f);
    }
    v += ring (r, 0.44f, 0.008f) + ring (r, 0.62f, 0.006f);
    // Petal ring.
    v += 1.2f * ring (r, 0.74f + 0.07f * std::cos (16.0f * a), 0.012f);
    v += 0.5f * ring (r, 0.74f - 0.05f * std::cos (16.0f * a), 0.008f);
    // Dot ring.
    const float seg = 2.0f * kPi / 36.0f;
    const float am = std::fmod (a + 2.0f * kPi, seg) - seg * 0.5f;
    v += 1.4f * std::exp (-(std::pow ((r - 0.88f) / 0.018f, 2.0f) + std::pow (am * 0.88f / 0.018f, 2.0f)));
    // Faint rays + centre glow.
    v += 0.25f * std::pow (0.5f + 0.5f * std::cos (24.0f * a), 30.0f) * smooth (0.95f, 0.6f, r) * smooth (0.05f, 0.25f, r);
    v += 1.5f * std::exp (-r * 14.0f);
    v = std::min (v, 1.6f);
    const float w = clamp01 (v - 0.8f);
    return { clamp01 (v * 1.0f + w), clamp01 (v * 0.8f + w), clamp01 (v * 0.5f + w), 1.0f };
}

RGBA eye (float x, float y)
{
    const float r = std::hypot (x, y), a = std::atan2 (y, x);
    const float lid = 0.42f * (1.0f - (x / 0.95f) * (x / 0.95f));
    const float inside = lid > 0.0f ? smooth (lid, lid - 0.02f, std::abs (y)) : 0.0f;
    RGBA c;
    // Skin + lid line + brow.
    const float lidLine = lid > -0.05f ? ring (std::abs (y), std::max (lid, 0.0f), 0.012f) : 0.0f;
    const float brow = ring (y, 0.58f - 0.35f * x * x, 0.03f) * smooth (0.95f, 0.6f, std::abs (x));
    float skin = 0.06f + 0.05f * fbm (x * 6.0f, y * 6.0f, 3);
    c.r = skin * 1.2f + lidLine * 0.9f + brow * 0.5f;
    c.g = skin * 0.8f + lidLine * 0.8f + brow * 0.35f;
    c.b = skin * 0.7f + lidLine * 0.7f + brow * 0.3f;
    // Lashes along the upper lid.
    if (y > 0.0f && lid > 0.0f)
    {
        const float lx = x * 18.0f;
        const float lash = std::pow (std::abs (std::cos (lx * kPi * 0.5f + (y - lid) * 10.0f)), 40.0f) * smooth (0.12f, 0.0f, y - lid) * (y > lid ? 1.0f : 0.0f);
        c.r += lash * 0.6f; c.g += lash * 0.5f; c.b += lash * 0.5f;
    }
    // Sclera, iris, pupil.
    const float sclera = 0.75f - 0.4f * r + 0.08f * fbm (x * 9.0f, y * 9.0f, 3);
    float ir = 0, ig = 0, ib = 0;
    if (r < 0.37f)
    {
        const float fib = 0.5f + 0.5f * std::cos (a * 70.0f + 3.0f * fbm (a * 4.0f, r * 12.0f, 3));
        const float t = (r - 0.12f) / 0.25f;
        const float base = 0.35f + 0.65f * fib;
        ir = base * (0.85f - 0.5f * t) ; ig = base * (0.55f + 0.2f * t); ib = base * (0.25f + 0.55f * t);
        const float limbus = smooth (0.30f, 0.37f, r);
        ir *= 1.0f - limbus; ig *= 1.0f - limbus; ib *= 1.0f - limbus;
        const float pupil = smooth (0.135f, 0.115f, r);
        ir *= 1.0f - pupil; ig *= 1.0f - pupil; ib *= 1.0f - pupil;
        ir += ring (r, 0.13f, 0.01f) * 0.9f; ig += ring (r, 0.13f, 0.01f) * 0.6f; ib += ring (r, 0.13f, 0.01f) * 0.3f;
    }
    const float irisMask = smooth (0.375f, 0.36f, r);
    const float er = sclera * (1 - irisMask) + ir * irisMask, eg = sclera * 0.95f * (1 - irisMask) + ig * irisMask,
                eb = sclera * 0.92f * (1 - irisMask) + ib * irisMask;
    c.r = c.r * (1 - inside) + er * inside;
    c.g = c.g * (1 - inside) + eg * inside;
    c.b = c.b * (1 - inside) + eb * inside;
    // Highlight.
    const float hl = std::exp (-std::pow (std::hypot (x + 0.1f, y - 0.12f) / 0.035f, 2.0f)) * inside;
    c.r += hl; c.g += hl; c.b += hl;
    return { clamp01 (c.r), clamp01 (c.g), clamp01 (c.b), 1.0f };
}

float sdEllipse (float x, float y, float rx, float ry) { return (std::hypot (x / rx, y / ry) - 1.0f) * std::min (rx, ry); }
float sdCapsule (float x, float y, float ax, float ay, float bx, float by, float rad)
{
    const float px = x - ax, py = y - ay, vx = bx - ax, vy = by - ay;
    const float h = clamp01 ((px * vx + py * vy) / (vx * vx + vy * vy));
    return std::hypot (px - vx * h, py - vy * h) - rad;
}

RGBA figure (float x, float y)
{
    // A seated, meditating "being of light".
    float d = sdEllipse (x, y - 0.42f, 0.115f, 0.14f);                          // head
    d = std::min (d, sdCapsule (x, y, 0.0f, 0.3f, 0.0f, 0.22f, 0.05f));          // neck
    d = std::min (d, sdEllipse (x, y - 0.02f, 0.23f, 0.27f));                    // torso
    d = std::min (d, sdCapsule (x, y, -0.19f, 0.2f, -0.33f, -0.18f, 0.055f));    // arms
    d = std::min (d, sdCapsule (x, y, 0.19f, 0.2f, 0.33f, -0.18f, 0.055f));
    d = std::min (d, sdEllipse (x, y + 0.3f, 0.5f, 0.12f));                      // crossed legs
    const float body = smooth (0.006f, -0.006f, d);
    const float outline = ring (d, 0.0f, 0.007f);
    const float aura = std::exp (-std::max (d, 0.0f) / 0.12f) * (1.0f - body) * 0.55f;
    const float halo = ring (std::hypot (x, y - 0.42f), 0.22f, 0.008f) + 0.4f * ring (std::hypot (x, y - 0.42f), 0.26f, 0.005f);
    const float a = std::atan2 (y - 0.42f, x);
    const float rays = std::pow (0.5f + 0.5f * std::cos (a * 18.0f), 24.0f) * smooth (0.25f, 0.3f, std::hypot (x, y - 0.42f))
                       * smooth (0.95f, 0.4f, std::hypot (x, y - 0.42f)) * 0.5f;
    // Inner light: brighter towards the spine, plus 7 chakra points.
    float inner = body * (0.35f + 0.4f * std::exp (-std::abs (x) * 6.0f) + 0.15f * fbm (x * 8.0f, y * 8.0f, 3));
    for (int k = 0; k < 7; ++k)
    {
        const float cy = -0.26f + (float) k * 0.125f;
        inner += 1.2f * std::exp (-std::pow (std::hypot (x, y - cy) / 0.025f, 2.0f));
    }
    const float v = inner + outline * 0.9f + aura + halo * 0.8f + rays;
    return { clamp01 (v * 1.0f), clamp01 (v * 0.92f), clamp01 (v * 0.75f + aura * 0.4f), 1.0f };
}

RGBA nebula (float x, float y)
{
    const float wx = fbm (x * 1.6f + 3.0f, y * 1.6f, 4), wy = fbm (x * 1.6f - 7.0f, y * 1.6f + 2.0f, 4);
    const float n = fbm (x * 2.2f + wx * 2.5f, y * 2.2f + wy * 2.5f, 6);
    const float m = fbm (x * 4.0f - wy * 2.0f, y * 4.0f + wx * 2.0f, 5);
    float v = std::pow (clamp01 (n * 1.6f - 0.35f), 1.6f);
    RGBA c { v * (0.5f + 0.6f * m), v * 0.25f + v * v * 0.6f, v * (0.9f - 0.5f * m), 1.0f };
    // Stars.
    const int sx = (int) std::floor ((x + 1.0f) * 160.0f), sy = (int) std::floor ((y + 1.0f) * 160.0f);
    const float h = hash2 (sx, sy);
    if (h > 0.985f)
    {
        const float cx = ((float) sx + 0.5f) / 160.0f - 1.0f, cy = ((float) sy + 0.5f) / 160.0f - 1.0f;
        const float s = std::exp (-std::pow (std::hypot (x - cx, y - cy) * 300.0f, 2.0f)) * (h - 0.985f) * 66.0f;
        c.r += s; c.g += s; c.b += s;
    }
    return { clamp01 (c.r), clamp01 (c.g), clamp01 (c.b), 1.0f };
}

RGBA tunnel (float x, float y)
{
    const float r = std::max (0.02f, std::hypot (x, y)), a = std::atan2 (y, x);
    const float depth = 0.35f / r;
    const float rings = std::pow (0.5f + 0.5f * std::cos (depth * 2.0f * kPi), 18.0f);
    const float spokes = std::pow (0.5f + 0.5f * std::cos (a * 16.0f), 40.0f);
    const float fog = smooth (0.05f, 0.9f, r);
    const float v = (rings + spokes * 0.8f + 0.15f * (0.5f + 0.5f * std::cos (depth * 2.0f * kPi) * std::cos (a * 16.0f))) * fog;
    return { clamp01 (v * 0.7f), clamp01 (v * 0.85f), clamp01 (v), 1.0f };
}

juce::Image renderBuiltin (int index, int size)
{
    juce::Image img (juce::Image::ARGB, size, size, true);
    juce::Image::BitmapData bd (img, juce::Image::BitmapData::writeOnly);
    for (int py = 0; py < size; ++py)
        for (int px = 0; px < size; ++px)
        {
            const float x = ((float) px + 0.5f) / (float) size * 2.0f - 1.0f;
            const float y = 1.0f - ((float) py + 0.5f) / (float) size * 2.0f;
            RGBA c;
            switch (index)
            {
                case 0: c = mandala (x, y); break;
                case 1: c = eye (x, y); break;
                case 2: c = figure (x, y); break;
                case 3: c = nebula (x, y); break;
                default: c = tunnel (x, y); break;
            }
            bd.setPixelColour (px, py, juce::Colour::fromFloatRGBA (c.r, c.g, c.b, c.a));
        }
    return img;
}

void toRGBA (const juce::Image& src, int& w, int& h, std::vector<uint8_t>& rgba)
{
    const auto img = src.convertedToFormat (juce::Image::ARGB);
    w = img.getWidth();
    h = img.getHeight();
    rgba.assign ((size_t) w * (size_t) h * 4, 0);
    const juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const auto c = bd.getPixelColour (x, y); // un-premultiplied
            auto* p = &rgba[((size_t) y * (size_t) w + (size_t) x) * 4];
            p[0] = c.getRed(); p[1] = c.getGreen(); p[2] = c.getBlue(); p[3] = c.getAlpha();
        }
}

/// Small preview (nearest sampling, transparent parts shown as a dark checkerboard).
juce::Image makeThumb (const std::vector<uint8_t>& rgba, int w, int h)
{
    const int tw = 96, th = std::max (1, 96 * h / std::max (1, w));
    juce::Image t (juce::Image::RGB, tw, th, false);
    juce::Image::BitmapData bd (t, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < th; ++y)
        for (int x = 0; x < tw; ++x)
        {
            const int sx = std::min (w - 1, x * w / tw), sy = std::min (h - 1, y * h / th);
            const auto* p = &rgba[((size_t) sy * (size_t) w + (size_t) sx) * 4];
            const float a = p[3] / 255.0f;
            const float bg = ((x / 6 + y / 6) & 1) ? 0.16f : 0.09f;
            bd.setPixelColour (x, y, juce::Colour::fromFloatRGBA (p[0] / 255.0f * a + bg * (1 - a), p[1] / 255.0f * a + bg * (1 - a),
                                                                  p[2] / 255.0f * a + bg * (1 - a), 1.0f));
        }
    return t;
}

juce::Image downscaled (const juce::Image& src)
{
    const int w = src.getWidth(), h = src.getHeight();
    const int side = std::max (w, h);
    if (side <= kMaxImageSide)
        return src;
    const float s = (float) kMaxImageSide / (float) side;
    return src.rescaled (std::max (1, (int) std::lround ((float) w * s)), std::max (1, (int) std::lround ((float) h * s)),
                         juce::Graphics::highResamplingQuality);
}

uint32_t bitReverse (uint32_t v, int bits)
{
    uint32_t r = 0;
    for (int i = 0; i < bits; ++i) { r = (r << 1) | (v & 1u); v >>= 1; }
    return r;
}
} // namespace

void buildCloud (ImageData& d, uint32_t seed, int pointBits, bool sortByRank, float edgeWeight)
{
    const int numPoints = 1 << pointBits;
    const int w = d.width, h = d.height;
    const size_t n = (size_t) w * (size_t) h;
    std::vector<float> lum (n), alpha (n), edge (n, 0.0f);
    for (size_t i = 0; i < n; ++i)
    {
        const auto* p = &d.rgba[i * 4];
        lum[i] = (0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2]) / 255.0f;
        alpha[i] = p[3] / 255.0f;
    }
    // Edges: Sobel on brightness (alpha-weighted so a cut-out's outline counts as an edge).
    auto L = [&] (int x, int y) { x = std::clamp (x, 0, w - 1); y = std::clamp (y, 0, h - 1); const size_t i = (size_t) y * (size_t) w + (size_t) x; return lum[i] * 0.7f + alpha[i] * 0.3f; };
    std::vector<float> sorted;
    sorted.reserve (n);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const float gx = (L (x + 1, y - 1) + 2 * L (x + 1, y) + L (x + 1, y + 1)) - (L (x - 1, y - 1) + 2 * L (x - 1, y) + L (x - 1, y + 1));
            const float gy = (L (x - 1, y + 1) + 2 * L (x, y + 1) + L (x + 1, y + 1)) - (L (x - 1, y - 1) + 2 * L (x, y - 1) + L (x + 1, y - 1));
            const float m = std::sqrt (gx * gx + gy * gy);
            edge[(size_t) y * (size_t) w + (size_t) x] = m;
            sorted.push_back (m);
        }
    // Normalise by the 97th percentile, so a few hard edges don't make every other edge invisible.
    const size_t k = std::min (n - 1, (size_t) ((double) n * 0.97));
    std::nth_element (sorted.begin(), sorted.begin() + (long) k, sorted.end());
    const float norm = std::max (0.05f, sorted[k]);
    for (auto& e : edge) e = std::min (1.0f, e / norm);

    // Importance: brightness + edges, nothing where transparent.
    std::vector<double> cdf (n);
    double total = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        const float wgt = alpha[i] * (0.04f + 0.9f * lum[i] * std::sqrt (lum[i]) + 1.6f * edgeWeight * edge[i]);
        total += wgt;
        cdf[i] = total;
    }
    std::mt19937 rng (seed);
    std::uniform_real_distribution<float> uni (0.0f, 1.0f);

    struct Tmp { CloudPoint p; float key; };
    std::vector<Tmp> tmp ((size_t) numPoints);
    const float ax = d.aspect;
    for (int i = 0; i < numPoints; ++i)
    {
        size_t pix;
        if (total > 0.0)
        {
            // Stratified: one sample per 1/N slice of the total weight -> even coverage, no clumps.
            const double u = ((double) i + uni (rng)) / (double) numPoints * total;
            pix = (size_t) (std::lower_bound (cdf.begin(), cdf.end(), u) - cdf.begin());
            pix = std::min (pix, n - 1);
        }
        else
        {
            pix = (size_t) (uni (rng) * (float) (n - 1));
        }
        const int px = (int) (pix % (size_t) w), py = (int) (pix / (size_t) w);
        const float fx = ((float) px + uni (rng)) / (float) w, fy = ((float) py + uni (rng)) / (float) h;
        const auto* c = &d.rgba[pix * 4];
        CloudPoint p;
        p.x = (fx * 2.0f - 1.0f) * ax;
        p.y = 1.0f - fy * 2.0f;
        const bool visible = total > 0.0;
        p.r = visible ? c[0] : 0; p.g = visible ? c[1] : 0; p.b = visible ? c[2] : 0;
        p.edge = (uint8_t) std::lround (edge[pix] * 255.0f);
        p.rnd = uni (rng);
        tmp[(size_t) i] = { p, lum[pix] + p.rnd * 1e-4f };
    }
    if (sortByRank)
        std::sort (tmp.begin(), tmp.end(), [] (const Tmp& a, const Tmp& b) { return a.key < b.key; });
    d.points.resize ((size_t) numPoints);
    for (uint32_t s = 0; s < (uint32_t) numPoints; ++s)
        d.points[bitReverse (s, pointBits)] = tmp[s].p;
}

juce::StringArray builtinNames() { return { "Mandala", "Eye", "Light being", "Nebula", "Tunnel" }; }

juce::StringArray keyChoices() { return { "Off", "Dark", "Light", "Background colour" }; }

bool Adjust::isDefault() const
{
    const Adjust d;
    return std::abs (exposure - d.exposure) < 1e-4f && std::abs (contrast - d.contrast) < 1e-4f && std::abs (black - d.black) < 1e-4f
        && std::abs (white - d.white) < 1e-4f && std::abs (mid - d.mid) < 1e-4f && std::abs (saturation - d.saturation) < 1e-4f
        && key == d.key && std::abs (fade - d.fade) < 1e-4f && std::abs (edges - d.edges) < 1e-4f && invert == d.invert;
}

void Adjust::toXml (juce::XmlElement& e) const
{
    e.setAttribute ("exposure", exposure); e.setAttribute ("contrast", contrast);
    e.setAttribute ("black", black); e.setAttribute ("white", white); e.setAttribute ("mid", mid);
    e.setAttribute ("saturation", saturation); e.setAttribute ("key", key);
    e.setAttribute ("keyAmount", keyAmount); e.setAttribute ("keySoft", keySoft);
    e.setAttribute ("fade", fade); e.setAttribute ("edges", edges); e.setAttribute ("invert", invert ? 1 : 0);
}

Adjust Adjust::fromXml (const juce::XmlElement& e)
{
    Adjust a;
    a.exposure = (float) e.getDoubleAttribute ("exposure", a.exposure);
    a.contrast = (float) e.getDoubleAttribute ("contrast", a.contrast);
    a.black = (float) e.getDoubleAttribute ("black", a.black);
    a.white = (float) e.getDoubleAttribute ("white", a.white);
    a.mid = (float) e.getDoubleAttribute ("mid", a.mid);
    a.saturation = (float) e.getDoubleAttribute ("saturation", a.saturation);
    a.key = e.getIntAttribute ("key", a.key);
    a.keyAmount = (float) e.getDoubleAttribute ("keyAmount", a.keyAmount);
    a.keySoft = (float) e.getDoubleAttribute ("keySoft", a.keySoft);
    a.fade = (float) e.getDoubleAttribute ("fade", a.fade);
    a.edges = (float) e.getDoubleAttribute ("edges", a.edges);
    a.invert = e.getIntAttribute ("invert", 0) != 0;
    return a;
}

void applyAdjust (std::vector<uint8_t>& rgba, int w, int h, const Adjust& a)
{
    if (a.isDefault())
        return;
    const size_t n = (size_t) w * (size_t) h;
    // Background colour = median of the border pixels (per channel), measured BEFORE any change.
    float bg[3] = { 0, 0, 0 };
    if (a.key == 3)
    {
        std::vector<uint8_t> ch[3];
        auto take = [&] (int x, int y) { const auto* p = &rgba[((size_t) y * (size_t) w + (size_t) x) * 4]; for (int c = 0; c < 3; ++c) ch[c].push_back (p[c]); };
        for (int x = 0; x < w; ++x) { take (x, 0); take (x, h - 1); }
        for (int y = 1; y < h - 1; ++y) { take (0, y); take (w - 1, y); }
        for (int c = 0; c < 3; ++c)
        {
            std::nth_element (ch[c].begin(), ch[c].begin() + (long) ch[c].size() / 2, ch[c].end());
            bg[c] = ch[c][ch[c].size() / 2] / 255.0f;
        }
    }
    const float gain = std::exp2 (a.exposure);
    const float range = std::max (0.01f, a.white - a.black);
    const float gamma = std::exp2 (-a.mid * 1.5f);
    const float t = a.keyAmount, soft = std::max (0.01f, a.keySoft);
    for (size_t i = 0; i < n; ++i)
    {
        auto* p = &rgba[i * 4];
        float c[3] = { p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f };
        const float orig[3] = { c[0], c[1], c[2] };
        float alpha = p[3] / 255.0f;
        for (auto& v : c)
        {
            if (a.invert) v = 1.0f - v;
            v *= gain;
            v = clamp01 ((v - a.black) / range);
            v = std::pow (v, gamma);
            v = clamp01 ((v - 0.5f) * a.contrast + 0.5f);
        }
        const float lum = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
        for (auto& v : c)
            v = clamp01 (lum + (v - lum) * a.saturation);
        // Background removal (alpha): dark / light parts, or everything close to the border's colour.
        if (a.key == 1) alpha *= smooth (t, t + soft, lum);
        else if (a.key == 2) alpha *= 1.0f - smooth (1.0f - t - soft, 1.0f - t, lum);
        else if (a.key == 3)
        {
            const float d = std::sqrt (((orig[0] - bg[0]) * (orig[0] - bg[0]) + (orig[1] - bg[1]) * (orig[1] - bg[1])
                                        + (orig[2] - bg[2]) * (orig[2] - bg[2])) / 3.0f);
            alpha *= smooth (t * 0.6f, t * 0.6f + soft * 0.6f, d);
        }
        // Border fade: an ellipse that shrinks as FADE grows.
        if (a.fade > 0.001f)
        {
            const size_t x = i % (size_t) w, y = i / (size_t) w;
            const float u = ((float) x + 0.5f) / (float) w * 2.0f - 1.0f, v = ((float) y + 0.5f) / (float) h * 2.0f - 1.0f;
            const float r = std::sqrt (u * u + v * v) / 1.41421356f;
            const float outer = 1.0f - a.fade * 0.55f;
            alpha *= smooth (outer, outer - 0.15f - a.fade * 0.3f, r);
        }
        p[0] = (uint8_t) std::lround (c[0] * 255.0f);
        p[1] = (uint8_t) std::lround (c[1] * 255.0f);
        p[2] = (uint8_t) std::lround (c[2] * 255.0f);
        p[3] = (uint8_t) std::lround (clamp01 (alpha) * 255.0f);
    }
}

ImagePtr processPixels (const juce::String& name, int builtin, int width, int height, std::vector<uint8_t> rgba,
                        const Adjust& adjust, int pointBits, bool sortByRank, uint32_t seed)
{
    if (width <= 0 || height <= 0 || rgba.size() < (size_t) width * (size_t) height * 4)
        return nullptr;
    auto d = std::make_shared<ImageData>();
    d->name = name;
    d->builtin = builtin;
    d->width = width;
    d->height = height;
    d->aspect = (float) width / (float) height;
    applyAdjust (rgba, width, height, adjust);
    d->rgba = std::move (rgba);
    buildCloud (*d, seed, pointBits, sortByRank, adjust.edges);
    d->thumbnail = makeThumb (d->rgba, width, height);
    return d;
}

ImagePtr processStill (const StillSource& s, const Adjust& a)
{
    const uint32_t seed = s.builtin >= 0 ? 1234u + (uint32_t) s.builtin : (uint32_t) s.name.hashCode() ^ 0x9e3779b9u;
    return processPixels (s.name, s.builtin, s.width, s.height, s.rgba, a, kPointBits, true, seed);
}

StillPtr builtinSource (int index)
{
    auto d = std::make_shared<StillSource>();
    d->builtin = index;
    d->name = builtinNames()[index];
    toRGBA (renderBuiltin (index, 384), d->width, d->height, d->rgba);
    return d;
}

static bool hasTransparency (const juce::Image& img)
{
    if (! img.hasAlphaChannel())
        return false;
    const juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < img.getHeight(); y += 2)
        for (int x = 0; x < img.getWidth(); x += 2)
            if (bd.getPixelColour (x, y).getAlpha() < 250)
                return true;
    return false;
}

StillPtr stillFromImage (const juce::Image& source, const juce::String& name)
{
    if (! source.isValid())
        return nullptr;
    const auto img = downscaled (source.convertedToFormat (juce::Image::ARGB));
    auto d = std::make_shared<StillSource>();
    d->name = name;
    toRGBA (img, d->width, d->height, d->rgba);
    // Keep the downscaled picture in the project: PNG if it has transparency (cut-outs!), else JPEG.
    juce::MemoryOutputStream out (d->encoded, false);
    if (hasTransparency (img))
        juce::PNGImageFormat().writeImageToStream (img, out);
    else
    {
        juce::JPEGImageFormat jpg;
        jpg.setQuality (0.92f);
        jpg.writeImageToStream (img, out);
    }
    out.flush();
    return d;
}

StillPtr stillFromFile (const juce::File& file)
{
    const auto img = juce::ImageFileFormat::loadFrom (file);
    if (! img.isValid())
        return nullptr;
    return stillFromImage (img, file.getFileName());
}

StillPtr stillFromEncoded (const juce::MemoryBlock& bytes, const juce::String& name)
{
    const auto img = juce::ImageFileFormat::loadFrom (bytes.getData(), bytes.getSize());
    if (! img.isValid())
        return nullptr;
    // Already downscaled when it was saved: decode, keep the same bytes (no re-encoding loss).
    auto d = std::make_shared<StillSource>();
    d->name = name;
    toRGBA (downscaled (img.convertedToFormat (juce::Image::ARGB)), d->width, d->height, d->rgba);
    d->encoded = bytes;
    return d;
}

ImagePtr makeBuiltin (int index) { return processStill (*builtinSource (index), {}); }

ImagePtr makeFromImage (const juce::Image& source, const juce::String& name)
{
    auto s = stillFromImage (source, name);
    if (s == nullptr)
        return nullptr;
    auto img = processStill (*s, {});
    auto copy = std::make_shared<ImageData> (*img);
    copy->encoded = s->encoded;
    return copy;
}
} // namespace maya
