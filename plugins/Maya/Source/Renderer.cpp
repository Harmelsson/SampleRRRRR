#include "Renderer.h"
#include <cmath>

using namespace juce::gl;

namespace maya
{
namespace
{
// ---- Tiny column-major 4x4 matrix helpers ----------------------------------------------------------
struct M4 { float m[16]; };
M4 identity() { M4 r {}; r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f; return r; }
M4 mul (const M4& a, const M4& b)
{
    M4 r {};
    for (int c = 0; c < 4; ++c)
        for (int rr = 0; rr < 4; ++rr)
        {
            float s = 0.0f;
            for (int k = 0; k < 4; ++k) s += a.m[k * 4 + rr] * b.m[c * 4 + k];
            r.m[c * 4 + rr] = s;
        }
    return r;
}
M4 translate (float x, float y, float z) { M4 r = identity(); r.m[12] = x; r.m[13] = y; r.m[14] = z; return r; }
M4 scale (float s) { M4 r = identity(); r.m[0] = r.m[5] = r.m[10] = s; return r; }
M4 rotX (float a) { M4 r = identity(); const float c = std::cos (a), s = std::sin (a); r.m[5] = c; r.m[6] = s; r.m[9] = -s; r.m[10] = c; return r; }
M4 rotY (float a) { M4 r = identity(); const float c = std::cos (a), s = std::sin (a); r.m[0] = c; r.m[2] = -s; r.m[8] = s; r.m[10] = c; return r; }
M4 rotZ (float a) { M4 r = identity(); const float c = std::cos (a), s = std::sin (a); r.m[0] = c; r.m[1] = s; r.m[4] = -s; r.m[5] = c; return r; }
M4 perspective (float fovY, float aspect, float zn, float zf)
{
    M4 r {};
    const float f = 1.0f / std::tan (fovY * 0.5f);
    r.m[0] = f / aspect; r.m[5] = f;
    r.m[10] = (zf + zn) / (zn - zf); r.m[11] = -1.0f;
    r.m[14] = 2.0f * zf * zn / (zn - zf);
    return r;
}

// Camera: 45 degree field of view; at distance 1/tan(22.5) = 2.414 an image of height 2 fills the view.
constexpr float kFov = 0.785398f;
constexpr float kCamDist = 2.4142f;

// ---- Shaders ----------------------------------------------------------------------------------------
const char* kCommon = R"(
#version 150
const float PI = 3.14159265;
float hash11 (float n) { return fract (sin (n * 12.9898 + 4.1414) * 43758.5453); }
mat2 rot2 (float a) { float c = cos (a), s = sin (a); return mat2 (c, s, -s, c); }
vec3 hueRotate (vec3 c, float a)
{
    // Rotation around the grey axis (keeps brightness roughly).
    const vec3 k = vec3 (0.57735);
    float ca = cos (a);
    return c * ca + cross (k, c) * sin (a) + k * dot (k, c) * (1.0 - ca);
}
// A cheap, smooth, swirling 3D current (two octaves of crossed sines, the second domain-warped).
vec3 flowField (vec3 p)
{
    vec3 a = vec3 (sin (p.y * 1.3 + p.z * 0.7 + 1.1) + 0.5 * sin (p.z * 2.7 + p.x * 1.9),
                   sin (p.z * 1.1 + p.x * 1.5 + 2.3) + 0.5 * sin (p.x * 2.3 - p.y * 2.1),
                   sin (p.x * 1.7 + p.y * 0.9 + 0.4) + 0.5 * sin (p.y * 2.9 + p.z * 1.3));
    p += a * 0.5;
    a += 0.5 * vec3 (sin (p.y * 3.1 + p.z * 2.3), sin (p.z * 2.9 + p.x * 3.3), sin (p.x * 3.7 + p.y * 2.7));
    return a * 0.5;
}
)";

// Shared by the dot cloud and the scan lines: everything that bends one point of a layer.
const char* kShape = R"(
uniform mat4 uMVP;
uniform float uDepth, uCut, uFlow, uLiquid, uSwirl, uWave, uExplode, uDissolve, uGlitch, uMirror;
uniform int uSegments;
uniform float uFlowPhase, uWavePhase, uGlitchSeed;
uniform float uColor, uHue, uGain;
uniform vec3 uPal[4];

vec3 palette (float x)
{
    x = clamp (x, 0.0, 1.0) * 3.0;
    if (x < 1.0) return mix (uPal[0], uPal[1], x);
    if (x < 2.0) return mix (uPal[1], uPal[2], x - 1.0);
    return mix (uPal[2], uPal[3], x - 2.0);
}

vec3 shape (vec3 q, float lum, float edge, float rnd, inout float alpha)
{
    // DARK CUT: dark parts fade out (contours survive a little longer).
    alpha *= smoothstep (uCut, uCut + 0.08, lum + edge * 0.12);
    // DEPTH: brightness becomes height.
    q.z += (lum - 0.35) * uDepth * 0.9;

    // MIRROR: fold into one half-wedge, then instance j draws it rotated / reflected.
    if (uMirror > 0.001)
    {
        float seg = 6.2831853 / float (uSegments);
        float a = atan (q.y, q.x), r = length (q.xy);
        float af = mod (a, seg);
        if (af > seg * 0.5) af = seg - af;
        int j = gl_InstanceID;
        float ang = float (j / 2) * seg + ((j % 2) == 1 ? seg - af : af);
        vec2 folded = r * vec2 (cos (ang), sin (ang));
        if (j == 0) q.xy = mix (q.xy, folded, uMirror);
        else { q.xy = folded; alpha *= uMirror; }
    }

    // SWIRL: twist, strongest in the middle.
    float r0 = length (q.xy);
    q.xy = rot2 (uSwirl * 3.0 * exp (-r0 * 0.8)) * q.xy;

    // FLOW / LIQUID: drift on a moving current.
    if (uFlow > 0.0005)
    {
        float fs = mix (0.5, 4.5, uLiquid);
        q += flowField (q * fs + vec3 (0.0, 0.0, uFlowPhase * (1.0 + 2.0 * uLiquid))) * uFlow * 0.55;
    }

    // WAVE: rings running out through the depth.
    q.z += uWave * 0.35 * sin (length (q.xy) * 7.0 - uWavePhase);

    // GLITCH: slices jump, blocks snap to a coarse grid, depth jitters. New pattern every step.
    if (uGlitch > 0.001)
    {
        float band = floor ((q.y + 4.0) * 13.0);
        float on = step (1.0 - uGlitch * 0.7, hash11 (band * 1.7 + uGlitchSeed * 13.1));
        q.x += on * (hash11 (band * 3.1 + uGlitchSeed * 7.7) - 0.5) * uGlitch * 1.4;
        float cell = floor (q.x * 3.0) + floor (q.y * 3.0) * 7.0;
        float snapOn = step (1.0 - uGlitch * 0.55, hash11 (cell + uGlitchSeed * 3.3));
        float g = mix (60.0, 7.0, uGlitch);
        q.xy = mix (q.xy, floor (q.xy * g + 0.5) / g, snapOn);
        q.z += (hash11 (rnd * 97.0 + uGlitchSeed) - 0.5) * uGlitch * 0.8 * on;
    }

    // EXPLODE: outwards in 3D, far dots fly further.
    vec3 dir = normalize (vec3 (q.xy, 0.25 + rnd) + vec3 (1e-4));
    q += dir * uExplode * (0.3 + 1.6 * rnd * rnd) * 1.2;

    // DISSOLVE: dots leave one by one (lowest random number first) and drift away like smoke.
    float d = smoothstep (rnd * 0.85, rnd * 0.85 + 0.15, uDissolve);
    if (d > 0.0)
    {
        vec3 drift = flowField (q * 1.3 + vec3 (rnd * 20.0, 0.0, uFlowPhase * 0.5)) + vec3 (0.0, 0.8, 0.6);
        q += drift * d * (1.0 + 2.5 * rnd);
        alpha *= 1.0 - d;
    }
    return q;
}

vec3 paint (vec3 c, float lum, float edge)
{
    vec3 pal = palette (lum * 1.1 + edge * 0.15);
    c = mix (c, pal, uColor);
    c = max (hueRotate (c, uHue * PI), vec3 (0.0));
    return c * uGain * (0.75 + 0.6 * edge);
}
)";

const char* kDotsVS = R"(
in vec2 aPosA; in vec4 aColA; in float aRndA;
in vec2 aPosB; in vec4 aColB; in float aRndB;
uniform float uMorph, uFly, uHasA, uHasB, uPointPx, uSize;
uniform int uMorphStyle;
out vec4 vColor;

// How the dots travel from picture A to picture B while IMAGE is between two slots (MORPH choice).
// Dot i of A and dot i of B are neighbours along a space-filling curve in their pictures (ImageCloud:
// Hilbert order), so every style deforms one shape into the other instead of swapping them.
void main()
{
    float rnd = aRndA;
    float m = uMorph;
    vec2 pA = aPosA, pB = aPosB;
    vec4 cA = aColA, cB = aColB;
    float visA = 1.0, visB = 1.0;
    // An empty slot = the dots scatter out into nothing.
    vec2 scatter = (vec2 (hash11 (rnd * 91.0), hash11 (rnd * 37.0 + 5.0)) - 0.5) * 5.0;
    if (uHasA < 0.5) { pA = pB * 1.5 + scatter; cA = cB; visA = 0.0; }
    if (uHasB < 0.5) { pB = pA * 1.5 + scatter; cB = cA; visB = 0.0; }
    vec2 delta = pB - pA;
    float amp = 0.35 + uFly;          // FLY = how far they swing out on the way
    vec3 q;
    float st, alpha;
    vec4 col;

    if (uMorphStyle == 0)
    {
        // FADE: each dot fades out where it is and in where it goes (no travel).
        st = clamp ((m - rnd * 0.5) / 0.5, 0.0, 1.0);
        bool second = st >= 0.5;
        q = vec3 (second ? pB : pA, 0.0);
        col = second ? cB : cA;
        alpha = (second ? visB : visA) * abs (2.0 * st - 1.0);
    }
    else if (uMorphStyle == 2)
    {
        // CRAWL: a front sweeps across the picture; behind it the dots crawl over on wiggly paths.
        float k = clamp (0.5 + 0.22 * pA.x + 0.12 * pA.y + 0.25 * (rnd - 0.5), 0.0, 1.0);
        st = clamp ((m - k * 0.6) / 0.4, 0.0, 1.0);
        st = st * st * (3.0 - 2.0 * st);
        vec2 p = mix (pA, pB, st);
        float bump = sin (st * PI);
        vec2 perp = vec2 (-delta.y, delta.x) / max (length (delta), 1e-4);
        p += perp * bump * sin (st * PI * 3.0 + rnd * 6.2831) * (0.05 + 0.2 * length (delta)) * amp;
        p += bump * 0.018 * amp * vec2 (sin (uFlowPhase * 47.0 + rnd * 53.0), cos (uFlowPhase * 41.0 + rnd * 31.0));
        q = vec3 (p, bump * 0.12 * amp * (rnd - 0.3));
        col = mix (cA, cB, st);
        alpha = mix (visA, visB, st);
    }
    else if (uMorphStyle == 3)
    {
        // SWARM: the dots leave into a swirling cloud around the middle and land in the new shape.
        st = clamp ((m - rnd * 0.25) / 0.75, 0.0, 1.0);
        float a = rnd * 6.2831 * 3.0 + uFlowPhase * 5.0 + st * 4.0;
        vec2 via = vec2 (cos (a), sin (a)) * (0.25 + 0.75 * hash11 (rnd * 13.0)) * amp;
        float u = 1.0 - st;
        vec2 p = u * u * pA + 2.0 * u * st * via + st * st * pB;
        q = vec3 (p, sin (st * PI) * (hash11 (rnd * 7.0) - 0.5) * 1.6 * amp);
        col = mix (cA, cB, st);
        alpha = mix (visA, visB, st);
    }
    else if (uMorphStyle == 4)
    {
        // MELT: picture A drips down and away (top first), picture B grows up out of the drops.
        float k = clamp (0.5 - 0.35 * pA.y + 0.3 * (rnd - 0.5), 0.0, 1.0);
        st = clamp ((m - k * 0.5) / 0.5, 0.0, 1.0);
        bool second = st >= 0.5;
        float t = second ? (1.0 - st) * 2.0 : st * 2.0;          // 0 at the picture .. 1 at the floor
        vec2 base = second ? pB : pA;
        float fall = t * t * (1.2 + base.y + rnd * 0.8) * amp;
        vec2 p = base + vec2 (sin (rnd * 40.0 + t * 3.0) * 0.04 * t, -fall);
        q = vec3 (p, 0.0);
        col = second ? cB : cA;
        alpha = (second ? visB : visA) * (1.0 - smoothstep (0.6, 1.0, t));
    }
    else if (uMorphStyle == 5)
    {
        // BURST: A bursts outwards into the dark, B implodes in from all around.
        st = clamp ((m - rnd * 0.3) / 0.7, 0.0, 1.0);
        bool second = st >= 0.5;
        float t = second ? (1.0 - st) * 2.0 : st * 2.0;
        vec2 base = second ? pB : pA;
        vec2 dir = normalize (base + (vec2 (hash11 (rnd * 3.0), hash11 (rnd * 5.0)) - 0.5) * 0.6 + 1e-4);
        vec3 d3 = vec3 (dir, (hash11 (rnd * 17.0) - 0.5) * 2.0);
        q = vec3 (base, 0.0) + d3 * t * t * 2.5 * amp;
        col = second ? cB : cA;
        alpha = (second ? visB : visA) * (1.0 - 0.7 * t);
    }
    else
    {
        // FLY (v0.1-v0.3): each dot leaves at its own moment on an arc through 3D.
        st = clamp ((m - rnd * 0.35) / 0.65, 0.0, 1.0);
        st = st * st * (3.0 - 2.0 * st);
        vec2 p = mix (pA, pB, st);
        float arc = sin (st * PI);
        q = vec3 (p, 0.0);
        q.z += arc * uFly * (0.6 + 1.4 * rnd) * (rnd > 0.45 ? 1.2 : -0.5);
        q.xy += arc * uFly * 0.5 * vec2 (-delta.y, delta.x) * (rnd - 0.5);
        col = mix (cA, cB, st);
        alpha = mix (visA, visB, st);
    }

    float lum = dot (col.rgb, vec3 (0.2126, 0.7152, 0.0722));
    float edge = col.a;
    q = shape (q, lum, edge, rnd, alpha);

    gl_Position = uMVP * vec4 (q, 1.0);
    float w = max (gl_Position.w, 0.05);
    gl_PointSize = clamp (uPointPx * uSize * (0.7 + 0.6 * edge) / w, 1.0, 64.0);
    // Dots smaller than a pixel would flicker: keep their light by fading instead of shrinking.
    float sizeFade = clamp (uPointPx * uSize * (0.7 + 0.6 * edge) / w, 0.25, 1.0);
    vColor = vec4 (paint (col.rgb, lum, edge), alpha * sizeFade);
}
)";

const char* kDotsFS = R"(
#version 150
in vec4 vColor;
out vec4 fragColor;
void main()
{
    vec2 d = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot (d, d);
    if (r2 > 1.0) discard;
    float a = 1.0 - r2;
    a *= a * vColor.a;
    fragColor = vec4 (vColor.rgb * a, a);
}
)";

const char* kLinesVS = R"(
in vec2 aUV;
uniform sampler2D uTexA, uTexB;
uniform float uMorph, uHasA, uHasB, uAspectA, uAspectB, uFly;
uniform int uMorphStyle;
out vec4 vColor;
void main()
{
    vec2 uv = aUV;
    vec4 cA = textureLod (uTexA, uv, 0.0), cB = textureLod (uTexB, uv, 0.0);
    if (uHasA < 0.5) { cA = vec4 (cB.rgb, 0.0); }
    if (uHasB < 0.5) { cB = vec4 (cA.rgb, 0.0); }
    // Lines change picture behind a moving front (except FADE): the front's shape follows the MORPH
    // style, and the lines wriggle and lift where it passes.
    float cpos = uv.x;                                                  // FLY / CRAWL: left -> right
    vec2 cc = uv * 2.0 - 1.0;
    if (uMorphStyle == 2) cpos = uv.x + 0.12 * sin (uv.y * 19.0 + 2.0) + 0.06 * sin (uv.y * 53.0);
    if (uMorphStyle == 3) cpos = fract (atan (cc.y, cc.x) / 6.2831 + 0.25) * 0.6 + length (cc) * 0.3;   // swirl
    if (uMorphStyle == 4) cpos = uv.y;                                   // MELT: top -> bottom
    if (uMorphStyle == 5) cpos = clamp (length (cc) * 0.75, 0.0, 1.0);  // BURST: centre outwards
    float ml = uMorphStyle == 0 ? uMorph : clamp ((uMorph - cpos * 0.6) / 0.4, 0.0, 1.0);
    ml = ml * ml * (3.0 - 2.0 * ml);
    float bump = uMorphStyle == 0 ? 0.0 : sin (ml * PI);
    vec4 c = mix (cA, cB, ml);
    float aspect = mix (uHasA > 0.5 ? uAspectA : uAspectB, uHasB > 0.5 ? uAspectB : uAspectA, uMorph);
    vec3 q = vec3 ((uv.x * 2.0 - 1.0) * aspect, 1.0 - 2.0 * uv.y, 0.0);
    q.y += bump * 0.05 * (0.35 + uFly) * sin (uv.x * 60.0 + uFlowPhase * 25.0);
    q.z += bump * 0.25 * (0.35 + uFly);
    float lum = dot (c.rgb, vec3 (0.2126, 0.7152, 0.0722));
    // Edge from the brightness slope along the line (cheap: one extra sample).
    vec4 cn = mix (textureLod (uTexA, uv + vec2 (0.004, 0.0), 0.0), textureLod (uTexB, uv + vec2 (0.004, 0.0), 0.0), ml);
    float edge = clamp (abs (dot (cn.rgb, vec3 (0.2126, 0.7152, 0.0722)) - lum) * 8.0, 0.0, 1.0);
    float rnd = hash11 (uv.x * 517.0 + uv.y * 7919.0);
    float alpha = c.a;
    q = shape (q, lum, edge, rnd, alpha);
    gl_Position = uMVP * vec4 (q, 1.0);
    vColor = vec4 (paint (c.rgb, lum, edge) * (0.35 + 0.65 * lum), alpha);
}
)";

const char* kLinesFS = R"(
#version 150
in vec4 vColor;
out vec4 fragColor;
void main() { fragColor = vec4 (vColor.rgb * vColor.a, vColor.a); }
)";

// Full-screen triangle from gl_VertexID (no vertex buffer).
const char* kQuadVS = R"(
#version 150
out vec2 vUV;
void main()
{
    vec2 p = vec2 ((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);
    vUV = p * 0.5 + 0.5;
    gl_Position = vec4 (p, 0.0, 1.0);
}
)";

const char* kFeedbackFS = R"(
in vec2 vUV;
uniform sampler2D uPrev, uLayers;
uniform float uKeep, uTunnel, uTwist, uMelt, uRainbow, uAspect, uTime;
out vec4 fragColor;
void main()
{
    vec2 c = vUV - 0.5;
    c.x *= uAspect;
    c *= exp (-uTunnel * 0.035);
    c = rot2 (uTwist * 0.04) * c;
    c += uMelt * 0.01 * vec2 (sin (c.y * 9.0 + uTime * 1.7) + sin (c.y * 23.0 - uTime * 2.3) * 0.4,
                              cos (c.x * 8.0 + uTime * 1.3) + cos (c.x * 19.0 + uTime * 2.9) * 0.4);
    c.x /= uAspect;
    vec2 uv = c + 0.5;
    vec3 col = texture (uPrev, uv).rgb;
    float inside = step (0.0, uv.x) * step (uv.x, 1.0) * step (0.0, uv.y) * step (uv.y, 1.0);
    col = max (hueRotate (col, uRainbow * 0.2), vec3 (0.0));
    // max(), not +: a still picture keeps its brightness whatever TRAILS is; only what moves leaves
    // fading copies behind (adding would brighten everything 5x at TRAILS 50 % and blow it out).
    vec3 now = texture (uLayers, vUV).rgb;
    fragColor = vec4 (min (max (col * uKeep * inside, now), vec3 (64.0)), 1.0);
}
)";

const char* kBrightFS = R"(
in vec2 vUV;
uniform sampler2D uSrc;
uniform vec2 uTexel;
out vec4 fragColor;
void main()
{
    // 4 taps (box-filtered downsample), keep what is brighter than 0.7.
    vec3 c = texture (uSrc, vUV + uTexel * vec2 (-1.0, -1.0)).rgb + texture (uSrc, vUV + uTexel * vec2 (1.0, -1.0)).rgb
           + texture (uSrc, vUV + uTexel * vec2 (-1.0, 1.0)).rgb + texture (uSrc, vUV + uTexel * vec2 (1.0, 1.0)).rgb;
    c *= 0.25;
    fragColor = vec4 (max (c - vec3 (0.7), vec3 (0.0)), 1.0);
}
)";

const char* kBlurFS = R"(
in vec2 vUV;
uniform sampler2D uSrc;
uniform vec2 uDir;
out vec4 fragColor;
void main()
{
    const float w0 = 0.227027, w1 = 0.1945946, w2 = 0.1216216, w3 = 0.054054, w4 = 0.016216;
    vec3 c = texture (uSrc, vUV).rgb * w0;
    c += (texture (uSrc, vUV + uDir).rgb + texture (uSrc, vUV - uDir).rgb) * w1;
    c += (texture (uSrc, vUV + uDir * 2.0).rgb + texture (uSrc, vUV - uDir * 2.0).rgb) * w2;
    c += (texture (uSrc, vUV + uDir * 3.0).rgb + texture (uSrc, vUV - uDir * 3.0).rgb) * w3;
    c += (texture (uSrc, vUV + uDir * 4.0).rgb + texture (uSrc, vUV - uDir * 4.0).rgb) * w4;
    fragColor = vec4 (c, 1.0);
}
)";

const char* kCompositeFS = R"(
in vec2 vUV;
uniform sampler2D uScene, uBloom;
uniform float uBloomAmt, uChroma, uFlash, uExposure, uVignette, uGrain, uAspect, uTime;
uniform vec3 uFlashColor;
out vec4 fragColor;
vec3 sampleBoth (vec2 uv) { return texture (uScene, uv).rgb + texture (uBloom, uv).rgb * uBloomAmt; }
float tone (float x) { return x < 0.6 ? x : 0.6 + 0.4 * (1.0 - exp (-(x - 0.6) / 0.4)); }
void main()
{
    vec2 d = vUV - 0.5;
    float ca = uChroma * 0.02;
    vec3 c;
    c.r = sampleBoth (vUV + d * ca).r;
    c.g = sampleBoth (vUV).g;
    c.b = sampleBoth (vUV - d * ca).b;
    c += uFlashColor * uFlash * 0.8;
    c *= uExposure;
    c = vec3 (tone (c.r), tone (c.g), tone (c.b));
    float v = length (d * vec2 (uAspect, 1.0)) / length (vec2 (uAspect, 1.0) * 0.5);
    c *= 1.0 - uVignette * smoothstep (0.35, 1.05, v);
    c += (hash11 (dot (gl_FragCoord.xy, vec2 (1.0, 157.0)) + fract (uTime) * 311.0) - 0.5) * uGrain * 0.09;
    fragColor = vec4 (clamp (c, 0.0, 1.0), 1.0);
}
)";

unsigned int compile (unsigned int type, const juce::String& src, juce::String& err)
{
    const unsigned int s = glCreateShader (type);
    const char* text = src.toRawUTF8();
    glShaderSource (s, 1, &text, nullptr);
    glCompileShader (s);
    GLint ok = 0;
    glGetShaderiv (s, GL_COMPILE_STATUS, &ok);
    if (ok == 0)
    {
        char log[4096] {};
        glGetShaderInfoLog (s, sizeof (log) - 1, nullptr, log);
        err << "shader: " << log << "\n";
        glDeleteShader (s);
        return 0;
    }
    return s;
}

unsigned int link (const juce::String& vs, const juce::String& fs, std::initializer_list<const char*> attribs, juce::String& err)
{
    const auto v = compile (GL_VERTEX_SHADER, vs, err), f = compile (GL_FRAGMENT_SHADER, fs, err);
    if (v == 0 || f == 0)
        return 0;
    const unsigned int p = glCreateProgram();
    glAttachShader (p, v);
    glAttachShader (p, f);
    int i = 0;
    for (auto* a : attribs)
        glBindAttribLocation (p, (GLuint) i++, a);
    glBindFragDataLocation (p, 0, "fragColor");
    glLinkProgram (p);
    glDeleteShader (v);
    glDeleteShader (f);
    GLint ok = 0;
    glGetProgramiv (p, GL_LINK_STATUS, &ok);
    if (ok == 0)
    {
        char log[4096] {};
        glGetProgramInfoLog (p, sizeof (log) - 1, nullptr, log);
        err << "link: " << log << "\n";
        glDeleteProgram (p);
        return 0;
    }
    return p;
}

GLint U (unsigned int prog, const char* name) { return glGetUniformLocation (prog, name); }
} // namespace

bool Renderer::init()
{
    error.clear();
    const juce::String common (kCommon), shapeSrc (kShape);
    progDots = link (common + shapeSrc + kDotsVS, kDotsFS, { "aPosA", "aColA", "aRndA", "aPosB", "aColB", "aRndB" }, error);
    progLines = link (common + shapeSrc + kLinesVS, kLinesFS, { "aUV" }, error);
    progFeedback = link (kQuadVS, common + kFeedbackFS, {}, error);
    progBright = link (kQuadVS, common + kBrightFS, {}, error);
    progBlur = link (kQuadVS, common + kBlurFS, {}, error);
    progComposite = link (kQuadVS, common + kCompositeFS, {}, error);
    glGenVertexArrays (1, &vao);
    ready = progDots != 0 && progLines != 0 && progFeedback != 0 && progBright != 0 && progBlur != 0 && progComposite != 0;
    if (! ready)
    {
        DBG ("Maya renderer: " << error);
    }
    return ready;
}

void Renderer::release()
{
    for (auto* p : { &progDots, &progLines, &progFeedback, &progBright, &progBlur, &progComposite })
        if (*p != 0) { glDeleteProgram (*p); *p = 0; }
    if (vao != 0) { glDeleteVertexArrays (1, &vao); vao = 0; }
    for (auto& layer : gpu)
        for (auto& g : layer)
        {
            if (g.vbo != 0) glDeleteBuffers (1, &g.vbo);
            if (g.tex != 0) glDeleteTextures (1, &g.tex);
            g = {};
        }
    for (auto& g : grids)
    {
        if (g.vbo != 0) glDeleteBuffers (1, &g.vbo);
        if (g.ibo != 0) glDeleteBuffers (1, &g.ibo);
        g = {};
    }
    for (auto* t : { &scene[0], &scene[1], &layerBuf, &bloomA, &bloomB })
    {
        if (t->fbo != 0) glDeleteFramebuffers (1, &t->fbo);
        if (t->tex != 0) glDeleteTextures (1, &t->tex);
        *t = {};
    }
    ready = false;
}

void Renderer::syncImages (const ImageSet& images)
{
    for (int l = 0; l < kLayers; ++l)
        for (int s = 0; s < kImages; ++s)
        {
            auto& g = gpu[(size_t) l][(size_t) s];
            const auto& src = images.slots[(size_t) l][(size_t) s];
            if (g.src == src)
                continue;
            g.src = src;
            if (src == nullptr)
                continue;
            if (g.vbo == 0) glGenBuffers (1, &g.vbo);
            glBindBuffer (GL_ARRAY_BUFFER, g.vbo);
            glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (src->points.size() * sizeof (CloudPoint)), src->points.data(),
                          src->points.size() < (size_t) kMaxPoints ? GL_STREAM_DRAW : GL_STATIC_DRAW); // video frames change every frame
            if (g.tex == 0) glGenTextures (1, &g.tex);
            glBindTexture (GL_TEXTURE_2D, g.tex);
            glPixelStorei (GL_UNPACK_ALIGNMENT, 1);
            glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA8, src->width, src->height, 0, GL_RGBA, GL_UNSIGNED_BYTE, src->rgba.data());
            glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
    glBindBuffer (GL_ARRAY_BUFFER, 0);
}

void Renderer::ensureTarget (Target& t, int w, int h)
{
    if (t.fbo != 0 && t.w == w && t.h == h)
        return;
    if (t.tex == 0) glGenTextures (1, &t.tex);
    if (t.fbo == 0) glGenFramebuffers (1, &t.fbo);
    glBindTexture (GL_TEXTURE_2D, t.tex);
    glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer (GL_FRAMEBUFFER, t.fbo);
    glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.tex, 0);
    glClearColor (0, 0, 0, 1);
    glClear (GL_COLOR_BUFFER_BIT);
    t.w = w;
    t.h = h;
}

void Renderer::ensureGrid (Grid& g, int rows)
{
    const int cols = rows * 2;
    if (g.vbo != 0 && g.rows == rows)
        return;
    std::vector<float> uv;
    uv.reserve ((size_t) (rows * cols * 2));
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c)
        {
            uv.push_back (((float) c + 0.5f) / (float) cols);
            uv.push_back (((float) r + 0.5f) / (float) rows);
        }
    std::vector<unsigned int> idx;
    idx.reserve ((size_t) (rows * cols * 4));
    for (int r = 0; r < rows; ++r) // horizontal segments (LINES)
        for (int c = 0; c + 1 < cols; ++c)
        {
            idx.push_back ((unsigned int) (r * cols + c));
            idx.push_back ((unsigned int) (r * cols + c + 1));
        }
    g.hCount = (int) idx.size();
    for (int c = 0; c < cols; c += 2) // vertical segments (MESH), every other column = square cells
        for (int r = 0; r + 1 < rows; ++r)
        {
            idx.push_back ((unsigned int) (r * cols + c));
            idx.push_back ((unsigned int) ((r + 1) * cols + c));
        }
    g.vCount = (int) idx.size() - g.hCount;
    if (g.vbo == 0) glGenBuffers (1, &g.vbo);
    if (g.ibo == 0) glGenBuffers (1, &g.ibo);
    glBindBuffer (GL_ARRAY_BUFFER, g.vbo);
    glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (uv.size() * sizeof (float)), uv.data(), GL_STATIC_DRAW);
    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, g.ibo);
    glBufferData (GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr) (idx.size() * sizeof (unsigned int)), idx.data(), GL_STATIC_DRAW);
    g.rows = rows;
    g.cols = cols;
}

void Renderer::fullscreen()
{
    glBindVertexArray (vao);
    glDrawArrays (GL_TRIANGLES, 0, 3);
}

void Renderer::drawLayer (int l, const Frame& f, const float* mvp, const float* pal, int fboW, int fboH)
{
    juce::ignoreUnused (fboW);
    const float* p = f.l[l];
    const float light = p[L_light];
    if (light <= 0.001f)
        return;

    const float img = std::clamp (p[L_image], 0.0f, (float) kImages - 1.0f);
    const int ia = std::min ((int) std::floor (img), kImages - 2);
    const float morph = img - (float) ia;
    const auto& A = gpu[(size_t) l][(size_t) ia];
    const auto& B = gpu[(size_t) l][(size_t) ia + 1];
    const bool hasA = A.src != nullptr, hasB = B.src != nullptr;
    if (! hasA && ! hasB)
        return;
    if ((! hasA && morph < 0.001f) || (! hasB && morph > 0.999f))
        return;

    const int copies = p[L_mirror] > 0.001f ? 2 * f.segments[l] : 1;
    if (f.blend[l] == 0) glBlendFunc (GL_ONE, GL_ONE);                 // glow: light adds up
    else glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA);                 // solid: painter's order

    auto setShapeUniforms = [&] (unsigned int prog, float gain)
    {
        glUniformMatrix4fv (U (prog, "uMVP"), 1, GL_FALSE, mvp);
        glUniform1f (U (prog, "uDepth"), p[L_depth]);
        glUniform1f (U (prog, "uCut"), p[L_cut]);
        glUniform1f (U (prog, "uFlow"), p[L_flow]);
        glUniform1f (U (prog, "uLiquid"), p[L_liquid]);
        glUniform1f (U (prog, "uSwirl"), p[L_swirl]);
        glUniform1f (U (prog, "uWave"), p[L_wave]);
        glUniform1f (U (prog, "uExplode"), p[L_explode]);
        glUniform1f (U (prog, "uDissolve"), p[L_dissolve]);
        glUniform1f (U (prog, "uGlitch"), p[L_glitch]);
        glUniform1f (U (prog, "uMirror"), p[L_mirror]);
        glUniform1i (U (prog, "uSegments"), f.segments[l]);
        glUniform1f (U (prog, "uFlowPhase"), f.flowPhase[l]);
        glUniform1f (U (prog, "uWavePhase"), f.wavePhase);
        glUniform1f (U (prog, "uGlitchSeed"), f.glitchSeed);
        glUniform1f (U (prog, "uColor"), p[L_color]);
        glUniform1f (U (prog, "uHue"), p[L_hue]);
        glUniform1f (U (prog, "uGain"), gain);
        glUniform3fv (U (prog, "uPal"), 4, pal);
        glUniform1f (U (prog, "uMorph"), morph);
        glUniform1f (U (prog, "uHasA"), hasA ? 1.0f : 0.0f);
        glUniform1f (U (prog, "uHasB"), hasB ? 1.0f : 0.0f);
        glUniform1i (U (prog, "uMorphStyle"), f.morphStyle[l]);
        glUniform1f (U (prog, "uFly"), p[L_fly]);
    };

    // ---- Dot cloud ----
    const float dots = p[L_dots];
    if (dots > 0.001f)
    {
        const float dens = p[L_density];
        // Stills have 131k dots, video frames 65k: never draw past the smaller of the two.
        const int avail = (int) std::min (hasA ? A.src->points.size() : B.src->points.size(), hasB ? B.src->points.size() : A.src->points.size());
        const int count = std::min (avail, 2000 + (int) ((float) (kMaxPoints - 2000) * dens * dens));
        // Keep the total light roughly the same when the dot count changes.
        const float gain = light * dots * 0.32f * std::sqrt (40000.0f / (float) count);
        glUseProgram (progDots);
        setShapeUniforms (progDots, gain);
        glUniform1f (U (progDots, "uFly"), p[L_fly]);
        glUniform1f (U (progDots, "uPointPx"), (float) fboH / 1080.0f * kCamDist);
        glUniform1f (U (progDots, "uSize"), 1.0f + 28.0f * p[L_size] * p[L_size]);
        glBindVertexArray (vao);
        auto bindPoints = [] (unsigned int vbo, GLuint base)
        {
            glBindBuffer (GL_ARRAY_BUFFER, vbo);
            glEnableVertexAttribArray (base);
            glEnableVertexAttribArray (base + 1);
            glEnableVertexAttribArray (base + 2);
            glVertexAttribPointer (base, 2, GL_FLOAT, GL_FALSE, 16, (void*) 0);
            glVertexAttribPointer (base + 1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 16, (void*) 8);
            glVertexAttribPointer (base + 2, 1, GL_FLOAT, GL_FALSE, 16, (void*) 12);
        };
        bindPoints (hasA ? A.vbo : B.vbo, 0);
        bindPoints (hasB ? B.vbo : A.vbo, 3);
        glDrawArraysInstanced (GL_POINTS, 0, count, copies);
        lastPointsDrawn += count * copies;
        for (GLuint a = 0; a < 6; ++a)
            glDisableVertexAttribArray (a);
    }

    // ---- Scan lines + mesh ----
    const float lines = p[L_lines], mesh = p[L_mesh];
    if (lines > 0.001f || mesh > 0.001f)
    {
        auto& g = grids[(size_t) l];
        const int rows = 24 + (int) std::lround (p[L_density] * 176.0f);
        ensureGrid (g, rows);
        glUseProgram (progLines);
        glActiveTexture (GL_TEXTURE0);
        glBindTexture (GL_TEXTURE_2D, hasA ? A.tex : B.tex);
        glActiveTexture (GL_TEXTURE1);
        glBindTexture (GL_TEXTURE_2D, hasB ? B.tex : A.tex);
        glActiveTexture (GL_TEXTURE0);
        glUniform1i (U (progLines, "uTexA"), 0);
        glUniform1i (U (progLines, "uTexB"), 1);
        glUniform1f (U (progLines, "uAspectA"), hasA ? A.src->aspect : 1.0f);
        glUniform1f (U (progLines, "uAspectB"), hasB ? B.src->aspect : 1.0f);
        glBindVertexArray (vao);
        glBindBuffer (GL_ARRAY_BUFFER, g.vbo);
        glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, g.ibo);
        glEnableVertexAttribArray (0);
        glVertexAttribPointer (0, 2, GL_FLOAT, GL_FALSE, 8, (void*) 0);
        const float lineGain = light * 0.75f * std::sqrt (120.0f / (float) rows);
        if (lines > 0.001f)
        {
            setShapeUniforms (progLines, lineGain * lines);
            glDrawElementsInstanced (GL_LINES, g.hCount, GL_UNSIGNED_INT, (void*) 0, copies);
        }
        if (mesh > 0.001f)
        {
            setShapeUniforms (progLines, lineGain * mesh);
            glDrawElementsInstanced (GL_LINES, g.vCount, GL_UNSIGNED_INT, (void*) ((size_t) g.hCount * sizeof (unsigned int)), copies);
        }
        glDisableVertexAttribArray (0);
        glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, 0);
    }
    glBindBuffer (GL_ARRAY_BUFFER, 0);
}

void Renderer::render (const Frame& f, const ImageSet& images, int width, int height, unsigned int targetFbo,
                       int offsetX, int offsetY)
{
    if (! ready || width <= 0 || height <= 0)
        return;
    lastPointsDrawn = 0;
    syncImages (images);

    static const float scales[] = { 1.0f, 0.75f, 0.5f };
    const float rs = scales[std::clamp (f.quality, 0, 2)];
    const int w = std::max (16, (int) std::lround ((float) width * rs)), h = std::max (16, (int) std::lround ((float) height * rs));
    ensureTarget (scene[0], w, h);
    ensureTarget (scene[1], w, h);
    ensureTarget (layerBuf, w, h);
    ensureTarget (bloomA, std::max (4, w / 4), std::max (4, h / 4));
    ensureTarget (bloomB, std::max (4, w / 4), std::max (4, h / 4));
    const float aspect = (float) w / (float) h;

    // Palette = mood A -> mood B by JOURNEY.
    float pal[12];
    {
        const auto& a = moodPalette (f.moodA);
        const auto& b = moodPalette (f.moodB);
        const float t = std::clamp (f.g[G_journey], 0.0f, 1.0f);
        for (int i = 0; i < 4; ++i)
            for (int c = 0; c < 3; ++c)
                pal[i * 3 + c] = a.c[i][c] + (b.c[i][c] - a.c[i][c]) * t;
    }

    glDisable (GL_DEPTH_TEST);
    glDisable (GL_CULL_FACE);
    glDisable (GL_SCISSOR_TEST);

    Target& prev = scene[current];
    Target& cur = scene[1 - current];

    // ---- 1. layers (back first) into their own buffer ----
    glBindFramebuffer (GL_FRAMEBUFFER, layerBuf.fbo);
    glViewport (0, 0, w, h);
    glClearColor (0, 0, 0, 0);
    glClear (GL_COLOR_BUFFER_BIT);
    glEnable (GL_BLEND);
    glEnable (GL_PROGRAM_POINT_SIZE);
    const M4 proj = perspective (kFov, aspect, 0.05f, 60.0f);
    const float dist = kCamDist / std::max (0.05f, f.g[G_zoom]);
    const M4 view = mul (translate (f.shakeX, f.shakeY, -dist), mul (rotX (f.g[G_camTilt] * 1.0f), rotY (f.orbitAngle)));
    const M4 pv = mul (proj, view);
    for (int l = 0; l < kLayers; ++l)
    {
        const float* p = f.l[l];
        const float halfPi = juce::MathConstants<float>::halfPi;
        const M4 model = mul (translate (p[L_x], p[L_y], p[L_z]),
                              mul (rotZ (f.spinAngle[l]), mul (rotY (p[L_turn] * halfPi), mul (rotX (-p[L_tilt] * halfPi), scale (p[L_scale])))));
        const M4 mvp = mul (pv, model);
        drawLayer (l, f, mvp.m, pal, w, h);
    }
    glDisable (GL_PROGRAM_POINT_SIZE);
    glDisable (GL_BLEND);

    // ---- 2. feedback: last frame (faded, zoomed, twisted, melted, hue-shifted) combined with the layers ----
    glBindFramebuffer (GL_FRAMEBUFFER, cur.fbo);
    glViewport (0, 0, w, h);
    const float trails = f.g[G_trails];
    const float keepPerFrame = 0.985f * (1.0f - std::pow (1.0f - trails, 2.2f));
    const float keep = trails > 0.001f ? std::pow (keepPerFrame, std::max (0.001f, f.dt) * 60.0f) : 0.0f;
    {
        glUseProgram (progFeedback);
        glActiveTexture (GL_TEXTURE1);
        glBindTexture (GL_TEXTURE_2D, layerBuf.tex);
        glActiveTexture (GL_TEXTURE0);
        glBindTexture (GL_TEXTURE_2D, prev.tex);
        glUniform1i (U (progFeedback, "uPrev"), 0);
        glUniform1i (U (progFeedback, "uLayers"), 1);
        const float fr = std::max (0.001f, f.dt) * 60.0f; // per-frame amounts scaled to 60 fps
        glUniform1f (U (progFeedback, "uKeep"), keep);
        glUniform1f (U (progFeedback, "uTunnel"), f.g[G_tunnel] * fr);
        glUniform1f (U (progFeedback, "uTwist"), f.g[G_twist] * fr);
        glUniform1f (U (progFeedback, "uMelt"), f.g[G_melt] * std::sqrt (fr));
        glUniform1f (U (progFeedback, "uRainbow"), f.g[G_rainbow] * fr);
        glUniform1f (U (progFeedback, "uAspect"), aspect);
        glUniform1f (U (progFeedback, "uTime"), (float) std::fmod (f.time, 1000.0));
        fullscreen();
    }

    // ---- 3. bloom ----
    const float bloom = f.g[G_bloom];
    if (bloom > 0.001f)
    {
        glBindFramebuffer (GL_FRAMEBUFFER, bloomA.fbo);
        glViewport (0, 0, bloomA.w, bloomA.h);
        glUseProgram (progBright);
        glBindTexture (GL_TEXTURE_2D, cur.tex);
        glUniform1i (U (progBright, "uSrc"), 0);
        glUniform2f (U (progBright, "uTexel"), 1.0f / (float) w, 1.0f / (float) h);
        fullscreen();
        glUseProgram (progBlur);
        glUniform1i (U (progBlur, "uSrc"), 0);
        for (int pass = 0; pass < 2; ++pass)
        {
            const float spread = pass == 0 ? 1.0f : 2.0f;
            glBindFramebuffer (GL_FRAMEBUFFER, bloomB.fbo);
            glBindTexture (GL_TEXTURE_2D, bloomA.tex);
            glUniform2f (U (progBlur, "uDir"), spread / (float) bloomA.w, 0.0f);
            fullscreen();
            glBindFramebuffer (GL_FRAMEBUFFER, bloomA.fbo);
            glBindTexture (GL_TEXTURE_2D, bloomB.tex);
            glUniform2f (U (progBlur, "uDir"), 0.0f, spread / (float) bloomA.h);
            fullscreen();
        }
    }
    else
    {
        glBindFramebuffer (GL_FRAMEBUFFER, bloomA.fbo);
        glClearColor (0, 0, 0, 1);
        glClear (GL_COLOR_BUFFER_BIT);
    }

    // ---- 4. composite ----
    glBindFramebuffer (GL_FRAMEBUFFER, targetFbo);
    // Clear the WHOLE window first (glClear ignores the viewport): if the GL window is ever bigger than
    // the picture (screen-scale change, v0.4.1 second-screen report), the rest is black, not stale frames.
    glClearColor (0, 0, 0, 1);
    glClear (GL_COLOR_BUFFER_BIT);
    glViewport (offsetX, offsetY, width, height);
    glUseProgram (progComposite);
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, cur.tex);
    glActiveTexture (GL_TEXTURE1);
    glBindTexture (GL_TEXTURE_2D, bloomA.tex);
    glActiveTexture (GL_TEXTURE0);
    glUniform1i (U (progComposite, "uScene"), 0);
    glUniform1i (U (progComposite, "uBloom"), 1);
    glUniform1f (U (progComposite, "uBloomAmt"), bloom);
    glUniform1f (U (progComposite, "uChroma"), f.g[G_chroma]);
    glUniform1f (U (progComposite, "uFlash"), f.g[G_flash]);
    glUniform1f (U (progComposite, "uExposure"), f.g[G_exposure]);
    glUniform1f (U (progComposite, "uVignette"), f.g[G_vignette]);
    glUniform1f (U (progComposite, "uGrain"), f.g[G_grain]);
    glUniform1f (U (progComposite, "uAspect"), aspect);
    glUniform1f (U (progComposite, "uTime"), (float) std::fmod (f.time, 1000.0));
    glUniform3f (U (progComposite, "uFlashColor"), pal[9], pal[10], pal[11]);
    fullscreen();

    glBindVertexArray (0);
    glUseProgram (0);
    current = 1 - current;
}
} // namespace maya
