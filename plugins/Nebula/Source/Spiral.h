#pragma once
// Nebula — the pitch spiral. ONE place for the geometry, so the picture and the sound always agree.
//
// The field is the unit disc (x right, y UP; the editor flips y). Pitch lives on an Archimedean spiral:
//   s      = octaves above C0 (16.35 Hz), 0 .. kOctaves (C0 .. C10 ~ 16.7 kHz)
//   angle  = 2*pi*s, measured clockwise from 12 o'clock  -> every C sits at 12 o'clock, every F# at 6 o'clock;
//            the same note in every octave lies on one ray from the centre (the "pitch-class spiral")
//   radius = kInner + (kOuter - kInner) * s / kOctaves  -> low notes near the centre, high notes outside
// Around the spiral, between kRingIn and kRingOut, is the TIME RING (the sample from 12 o'clock clockwise).
//
// Things that act "in the field" (paint brushes, gravity wells) act on whatever part of the spiral lies under
// them. A big brush or well therefore covers neighbouring turns too = the same notes in nearby octaves.
#include <algorithm>
#include <array>
#include <cmath>

namespace nebula::spiral
{
inline constexpr double kC0 = 16.351597831287414; // Hz
inline constexpr int kOctaves = 10;
inline constexpr float kInner = 0.13f, kOuter = 0.83f;
inline constexpr float kRingIn = 0.885f, kRingOut = 0.985f;
inline constexpr float kTwoPi = 6.283185307179586f;

// Painting resolution: 10 cells per semitone (120 per octave) over the whole spiral.
inline constexpr int kCellsPerOct = 120;
inline constexpr int kCells = kOctaves * kCellsPerOct; // 1200

inline float radiusOf (float s) { return kInner + (kOuter - kInner) * s / (float) kOctaves; }
inline float xOf (float s) { return radiusOf (s) * std::sin (kTwoPi * s); }
inline float yOf (float s) { return radiusOf (s) * std::cos (kTwoPi * s); }

inline double sOfHz (double hz) { return std::log2 (std::max (hz, 1.0e-3) / kC0); }
inline double hzOfS (double s) { return kC0 * std::exp2 (s); }

inline float cellS (int cell) { return ((float) cell + 0.5f) / (float) kCellsPerOct; }
inline float cellOfS (float s) { return s * (float) kCellsPerOct - 0.5f; } // fractional cell index

/// Pitch class 0..1 (0 = C) of a field point: its angle, clockwise from 12 o'clock.
inline float pitchClassAt (float x, float y)
{
    float a = std::atan2 (x, y) / kTwoPi;
    return a < 0.0f ? a + 1.0f : a;
}

/// The spiral position s nearest to a field point (the turn whose radius is closest at that angle).
inline float nearestS (float x, float y)
{
    const float pc = pitchClassAt (x, y);
    const float r = std::sqrt (x * x + y * y);
    const float sApprox = (r - kInner) / (kOuter - kInner) * (float) kOctaves;
    const float n = std::round (sApprox - pc);
    return std::clamp (pc + n, 0.0f, (float) kOctaves);
}

/// Signed distance (in octaves, -0.5..0.5) from s to the nearest copy of pitch class pc.
inline float toPitchClass (float s, float pc)
{
    float d = pc - (s - std::floor (s));
    if (d > 0.5f) d -= 1.0f;
    if (d < -0.5f) d += 1.0f;
    return d;
}

/// One gravity well as the engine and the editor see it (all in field / plain units).
struct Well
{
    float x = 0, y = 0;
    float force = 0; // -1 (push) .. +1 (pull); 0 = off
    float size = 0.35f; // 0..1 (the knob's %)
    float reach() const { return 0.035f + 0.40f * size * size + 0.10f * size; } // field units (gaussian radius)
};

/// How strongly a well acts on spiral position s (0..1, before its force): a flat-topped bump of the distance
/// between the well and s's point on the spiral, exp(-(d / 1.4R)^4): full inside ~R, gone past ~2R (the drawn glow
/// ends at 1.4R). So a well acts on what lies under its glow - including the same notes on neighbouring turns.
inline float wellReachAt (const Well& w, float s)
{
    const float dx = xOf (s) - w.x, dy = yOf (s) - w.y;
    const float R = 1.4f * w.reach();
    const float q = (dx * dx + dy * dy) / (R * R);
    return std::exp (-q * q);
}

/// Pitch shift (octaves) at spiral position s from all wells together.
///   PULL wells (force > 0) pull towards their pitch class (the note on the ray through the well), within s's own
///   octave; at force 1 everything under the glow snaps onto that note. Overlapping pull wells don't add up (that
///   overshoots): the pitch goes to the NEAREST of their notes (blended only within ~10 cents of a tie, so nothing
///   jumps) - several wells together act like snapping to a chord or scale.
///   PUSH wells (force < 0) push away from their note: a gap of up to 2 semitones opens (pushes add up).
template <size_t N>
inline float totalShift (const std::array<Well, N>& wells, float s)
{
    double num = 0.0, den = 0.0, keep = 1.0;
    float push = 0.0f;
    for (auto& w : wells)
    {
        if (std::abs (w.force) < 1.0e-4f) continue;
        const float g = wellReachAt (w, s);
        if (g < 1.0e-4f) continue;
        const float d = toPitchClass (s, pitchClassAt (w.x, w.y));
        if (w.force > 0.0f)
        {
            const double strength = std::min (1.0, 1.5 * (double) w.force * g); // force 100 %: snaps inside ~1.2R
            const double weight = strength * std::exp (-std::abs (d) / 0.01);  // the nearest note wins (blend within ~10 c)
            num += weight * d;
            den += weight;
            keep *= 1.0 - strength;
        }
        else
        {
            const float away = (d >= 0.0f ? -1.0f : 1.0f);
            push += away * (-w.force) * g * (2.0f / 12.0f) * (1.0f - std::abs (d) / 0.5f);
        }
    }
    const float pull = den > 0.0 ? (float) (num / den * (1.0 - keep)) : 0.0f;
    return std::clamp (pull + push, -0.5f, 0.5f);
}

/// One well alone (used by tests and the editor's help).
inline float wellShift (const Well& w, float s)
{
    return totalShift (std::array<Well, 1> { w }, s);
}

/// Linear lookup in a per-cell table at spiral position s (0 outside the spiral).
inline float lookup (const std::array<float, kCells>& t, float s)
{
    const float f = cellOfS (s);
    if (! (f > -0.5f) || f >= (float) kCells - 0.5f) return 0.0f;
    const int i = std::clamp ((int) std::floor (f), 0, kCells - 1);
    const int j = std::min (i + 1, kCells - 1);
    const float t01 = std::clamp (f - (float) i, 0.0f, 1.0f);
    return t[(size_t) i] + (t[(size_t) j] - t[(size_t) i]) * t01;
}
} // namespace nebula::spiral
