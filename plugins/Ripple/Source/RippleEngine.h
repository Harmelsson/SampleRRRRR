#pragma once
// Ripple — the sound. The water (RippleField.h) is a loudness map; this file turns it into audio.
//
// v0.2 (user's test of v0.1, 2026-12-20: "artificial, lots of artifacts, not clean", "dry, no post-processing";
// loved: TONE up = "a magical organ", "ambient, universal, mystical"). What changed and why:
//   - NOISE is no longer random-phase FFT frames. That gave only ~4 FFT bins for the whole lowest octaves (a C2
//     pebble was two beating bins, not a note) and per-frame grain. Now: one band-pass resonator per semitone
//     (C1 .. B9) on continuous white noise, a CONSTANT-Q filter bank: every octave as detailed as the next.
//     TONE now also narrows the bands (Q 4 -> ~150): noise turns into whistling, pitched air before the glass
//     takes over. Clean, no frames.
//   - Each semitone hears a whole ARC of the spiral (5 points across +-0.4 semitone), not one point: no spot of
//     the spiral is deaf any more, and a ring crossing the arm fades in and out instead of flickering.
//   - GLASS can become an ORGAN (harmonics 2-5) and a HALO (octave-up shimmer sent only into the hall).
//   - NOTES: "Held notes" lets the water sing only the pitch classes you play (in every octave): chords bloom
//     into pure harmony instead of chromatic clusters. "All notes" = v0.1's whole spectrum.
//   - Level: the leveller + soft-knee waveshaper (it distorted dense chords: demos peaked at -3 dBFS, i.e. in the
//     knee) are gone; a gentle RMS compressor keeps big splashes in check without distortion.
//   - SPACE is a lush hall for everything (pre-delay, soft highs), still more for the outer part of the bowl.
//   - Stereo: each note sits where it is in the bowl (left half of the bowl = left).
//   - New to try: RAIN (pebbles falling on the held chord by themselves), SWIRL (the spiral turns under the
//     water: sounds glide through the notes and circle in stereo), FREEZE (time stops, the water holds its sound).
//
// Runs in HOPS of 256 samples (~5 ms): events, water steps, then 256 samples of sound with every gain ramped.
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include "RippleField.h"

namespace ripple
{
struct Params
{
    float thick = 0.3f, speed = 0.45f, walls = 0.7f, size = 0.4f, stir = 0.5f, tone = 0.55f, bright = 0.0f, space = 0.55f;
    float rain = 0.0f, swirl = 0.0f, organ = 0.35f, halo = 0.25f;
    int shape = 0, notes = 1;
    bool freeze = false;
};

/// A soft, long, slowly moving hall (8-line FDN, Hadamard mixing, pre-delay, input diffusion).
class Hall
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        static constexpr double ms[8] = { 61.3, 67.9, 73.1, 79.7, 87.1, 93.7, 101.9, 109.3 };
        for (size_t i = 0; i < 8; ++i)
        {
            len[i] = ms[i] * 0.001 * sr;
            buf[i].assign ((size_t) (len[i] + 64), 0.0f);
            w[i] = 0;
            lp[i] = 0.0f;
            lfo[i] = 0.37 * (double) i;
            lfoInc[i] = 2.0 * juce::MathConstants<double>::pi * (0.07 + 0.023 * (double) i) / sr;
        }
        static constexpr double apMs[4] = { 4.71, 3.59, 12.73, 9.31 };
        for (size_t i = 0; i < 4; ++i)
        {
            ap[i].assign ((size_t) (apMs[i] * 0.001 * sr) + 1, 0.0f);
            apW[i] = 0;
        }
        pre.assign ((size_t) (0.03 * sr) + 1, 0.0f); // 30 ms pre-delay: the dry note stays clear, the hall blooms after
        preW = 0;
        inLp = 0.0f;
        inLpCoef = (float) std::exp (-2.0 * juce::MathConstants<double>::pi * 7000.0 / sr);
        dampCoef = (float) std::exp (-2.0 * juce::MathConstants<double>::pi * 4500.0 / sr);
        setDecay (4.0);
    }
    void setDecay (double t60)
    {
        for (size_t i = 0; i < 8; ++i)
            g[i] = (float) std::pow (10.0, -3.0 * len[i] / (t60 * sr));
    }
    void process (float in, float& outL, float& outR)
    {
        // Pre-delay, then a gentle low-pass (a far-away room has soft highs), then 4 diffusing all-passes.
        float x = pre[preW];
        pre[preW] = in;
        if (++preW >= pre.size()) preW = 0;
        inLp = x + (inLp - x) * inLpCoef;
        x = inLp;
        for (size_t i = 0; i < 4; ++i)
        {
            auto& b = ap[i];
            const float d = b[apW[i]];
            const float v = x + 0.62f * d;
            b[apW[i]] = v;
            x = d - 0.62f * v;
            if (++apW[i] >= b.size()) apW[i] = 0;
        }
        std::array<float, 8> o {};
        for (size_t i = 0; i < 8; ++i)
        {
            lfo[i] += lfoInc[i];
            if (lfo[i] > 6.283185307) lfo[i] -= 6.283185307;
            const double dl = len[i] - 12.0 - 10.0 * std::sin (lfo[i]); // slow drift = lush, never metallic
            double rp = (double) w[i] - dl;
            const auto n = (double) buf[i].size();
            while (rp < 0) rp += n;
            const size_t i0 = (size_t) rp;
            const float f = (float) (rp - (double) i0);
            const float a0 = buf[i][i0], a1 = buf[i][(i0 + 1) % buf[i].size()];
            const float v = a0 + (a1 - a0) * f;
            lp[i] = v + (lp[i] - v) * dampCoef;
            o[i] = lp[i] * g[i];
        }
        // Two different sign patterns of all 8 lines = two decorrelated (wide) outputs.
        outL = 0.35f * (o[0] + o[1] - o[2] - o[3] + o[4] - o[5] + o[6] - o[7]);
        outR = 0.35f * (o[0] - o[1] + o[2] - o[3] - o[4] - o[5] + o[6] + o[7]);
        for (size_t h = 1; h < 8; h <<= 1) // fast Walsh-Hadamard: orthogonal, lossless mixing
            for (size_t i = 0; i < 8; i += h << 1)
                for (size_t j = i; j < i + h; ++j)
                {
                    const float p = o[j], q = o[j + h];
                    o[j] = p + q; o[j + h] = p - q;
                }
        for (size_t i = 0; i < 8; ++i)
        {
            buf[i][w[i]] = o[i] * 0.35355339f + x * 0.35f;
            if (++w[i] >= buf[i].size()) w[i] = 0;
        }
    }

private:
    double sr = 48000.0;
    std::array<std::vector<float>, 8> buf;
    std::array<double, 8> len {}, lfo {}, lfoInc {};
    std::array<size_t, 8> w {};
    std::array<float, 8> g {}, lp {};
    std::array<std::vector<float>, 4> ap;
    std::array<size_t, 4> apW {};
    std::vector<float> pre;
    size_t preW = 0;
    float inLp = 0.0f, inLpCoef = 0.5f, dampCoef = 0.6f;
};

class Engine
{
public:
    static constexpr int kHop = 256;
    static constexpr int kSources = 17;      // 16 MIDI notes + the mouse finger (index 16)
    static constexpr int kFinger = 16;
    static constexpr int kMaxDrops = 64;
    static constexpr int kFirstSite = 24, kLastSite = 131; // one site per semitone: MIDI C1 .. B9
    static constexpr int kNumSites = kLastSite - kFirstSite + 1;
    static constexpr int kHarm = 5;          // glass partials per site (1 = the note, 2..5 = ORGAN / HALO)
    static constexpr int kArc = 5;           // points each site listens to along the spiral

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        hopSec = kHop / sr;
        field.clear();
        hall.prepare (sr);
        rngState = 0x9e3779b9u;
        for (auto& c : chunk) c.assign (kHop, 0.0f);
        noiseL.assign (kHop, 0.0f); noiseR.assign (kHop, 0.0f);
        chunkPos = kHop;
        for (int s = 0; s < kNumSites; ++s)
        {
            auto& st = sites[(size_t) s];
            st = {};
            st.pc = s % 12;
            st.hz = (float) Geo::noteHz (kFirstSite + s);
            st.oct = (float) Geo::octOf (st.hz);
            st.r = Geo::radiusOfOct (st.oct);
            for (int a = 0; a < kArc; ++a)
                st.arc[(size_t) a] = Geo::posOfOct (st.oct + (a - (kArc - 1) * 0.5) * 0.2 / 12.0);
            const float hi = std::clamp ((std::min (17000.0f, 0.45f * (float) sr) - st.hz) / 2500.0f, 0.0f, 1.0f);
            st.fade = hi * (1.0f - 0.25f * st.r * st.r); // the outer arms a little softer ("outer = softer", user)
            for (int h = 0; h < kHarm; ++h)
            {
                const float fh = st.hz * (float) (h + 1);
                st.hFade[(size_t) h] = std::clamp ((std::min (17000.0f, 0.45f * (float) sr) - fh) / 2500.0f, 0.0f, 1.0f);
                for (int c = 0; c < 2; ++c)
                {
                    const double det = (c == 0 ? -2.5 : 2.5) / 1200.0; // L / R detuned: a slow, wide shimmer
                    const double wv = 2.0 * juce::MathConstants<double>::pi * fh * std::pow (2.0, det) / sr;
                    auto& o = st.osc[(size_t) h][(size_t) c];
                    o.wr = (float) std::cos (wv); o.wi = (float) std::sin (wv);
                    const double ph = (double) s * 2.399963 + c * 1.3 + h * 0.7; // golden-angle phases: no common click
                    o.zr = (float) std::cos (ph); o.zi = (float) std::sin (ph);
                }
            }
        }
        for (auto& s : src) s = {};
        drops.clear();
        drops.reserve (kMaxDrops);
        comp = {};
        {   // 30 Hz high-pass (Butterworth, RBJ): the lowest noise bands (C1 = 32.7 Hz, Q 4) leak rumble below 30 Hz
            // that nobody hears but that eats headroom and makes the compressor pump (v0.2 demo analysis: -18 dB of
            // 10-30 Hz energy in the noise presets).
            const double w0 = 2.0 * juce::MathConstants<double>::pi * 30.0 / sr, al = std::sin (w0) / (2.0 * 0.7071), cs = std::cos (w0);
            const double a0 = 1.0 + al;
            hpB0 = (float) ((1.0 + cs) / 2.0 / a0); hpB1 = (float) (-(1.0 + cs) / a0); hpB2 = hpB0;
            hpA1 = (float) (-2.0 * cs / a0); hpA2 = (float) ((1.0 - al) / a0);
            hpS.fill (0.0f);
        }
        smoothed = target;
        swirlAngle = 0.0;
        cachedTone = cachedBright = cachedSpace = -9.0f;
        maskGain.fill (1.0f);
        heldSet.fill (false);
        updateNoteMask (true);
        recomputeFilters();
        recomputeGains();
        field.setShape (target.shape, true);
    }

    void setParams (const Params& p) { target = p; }

    // ---- events (audio thread) ------------------------------------------------------------------
    void noteOn (int note, float velocity)
    {
        bool anyHeld = false;
        for (int i = 0; i < kSources; ++i) anyHeld |= src[(size_t) i].on;
        if (! anyHeld) heldSet.fill (false); // a new chord after silence replaces the remembered one
        heldSet[(size_t) (((note % 12) + 12) % 12)] = true;

        int slot = -1;
        for (int i = 0; i < 16; ++i) if (src[(size_t) i].note == note && src[(size_t) i].on) slot = i;
        if (slot < 0) for (int i = 0; i < 16; ++i) if (! src[(size_t) i].on && src[(size_t) i].env < 1.0e-3f) { slot = i; break; }
        if (slot < 0)
        {
            float best = 1e9f;
            for (int i = 0; i < 16; ++i) if (src[(size_t) i].env < best) { best = src[(size_t) i].env; slot = i; }
        }
        auto& s = src[(size_t) slot];
        s.on = true; s.sustained = false; s.note = note; s.vel = velocity;
        s.pos = notePos ((double) note);
        dropAt (s.pos.x, s.pos.y, velocity);
    }
    void noteOff (int note)
    {
        for (int i = 0; i < 16; ++i)
            if (src[(size_t) i].on && src[(size_t) i].note == note)
            {
                if (pedal) src[(size_t) i].sustained = true;
                else src[(size_t) i].on = false;
            }
    }
    void setPedal (bool down)
    {
        pedal = down;
        if (! down)
            for (int i = 0; i < 16; ++i)
                if (src[(size_t) i].sustained) { src[(size_t) i].on = false; src[(size_t) i].sustained = false; }
    }
    void allNotesOff() { for (int i = 0; i < 16; ++i) src[(size_t) i].on = false; pedal = false; }
    void setPitchBend (float semis) { bend = semis; } // held notes glide along the spiral (positions follow every hop)

    /// A pebble anywhere in the bowl (field units), velocity 0..1.
    void dropAt (float x, float y, float velocity)
    {
        const auto p = Geo::keepInside (target.shape, { x, y });
        if ((int) drops.size() >= kMaxDrops) drops.erase (drops.begin());
        drops.push_back ({ p.x, p.y, velocity, 0.0f });
    }
    void fingerDown (float x, float y, float velocity = 0.8f)
    {
        auto& f = src[kFinger];
        bool anyHeld = false;
        for (int i = 0; i < kSources; ++i) anyHeld |= src[(size_t) i].on;
        if (! anyHeld) heldSet.fill (false);
        f.on = true; f.vel = velocity; f.note = -1;
        f.pos = Geo::keepInside (target.shape, { x, y });
        fingerPc = pcAt (f.pos);
        heldSet[(size_t) fingerPc] = true; // a click "plays" the note under the finger (for NOTES = Held notes)
        dropAt (x, y, velocity);
    }
    void fingerMove (float x, float y)
    {
        auto& f = src[kFinger];
        if (! f.on) return;
        const auto p = Geo::keepInside (target.shape, { x, y });
        const float d = p.getDistanceFrom (f.pos);
        f.pos = p;
        const int pc = pcAt (p);
        if (pc != fingerPc) { heldSet[(size_t) pc] = true; fingerPc = pc; } // dragging across notes adds them
        if (d > 1.0e-4f)
            wakeAmp += std::min (0.6f, d * 5.0f);
    }
    void fingerUp (float vx, float vy)
    {
        auto& f = src[kFinger];
        f.on = false;
        const float v = std::hypot (vx, vy);
        if (v > 0.4f)
            pendingFlick = { f.pos.x, f.pos.y, vx / v, vy / v, std::min (1.0f, v / 4.0f), true };
    }

    // ---- audio ------------------------------------------------------------------------------------
    void render (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            if (chunkPos >= kHop) { makeChunk(); chunkPos = 0; }
            L[i] = chunk[0][(size_t) chunkPos];
            R[i] = chunk[1][(size_t) chunkPos];
            ++chunkPos;
        }
    }

    // ---- for the editor (written by the audio thread, read by the UI) ---------------------------
    std::array<std::vector<float>, 2> dispU { std::vector<float> ((size_t) kS * kS), std::vector<float> ((size_t) kS * kS) };
    std::array<std::vector<float>, 2> dispE { std::vector<float> ((size_t) kS * kS), std::vector<float> ((size_t) kS * kS) };
    std::atomic<int> displayIndex { 0 };
    std::atomic<int> displayCounter { 0 };
    std::array<std::atomic<float>, kSources> srcX {}, srcY {}, srcEnv {};
    std::array<std::atomic<float>, 12> noteMaskOut {};      // how much each pitch class is allowed to sound (NOTES)
    std::array<std::atomic<float>, kNumSites> siteLevel {}; // what each semitone is playing right now
    std::atomic<float> swirlOut { 0.0f };                   // the spiral's turn (radians)
    std::atomic<float> outLevel { 0.0f };

    // ---- for tests ------------------------------------------------------------------------------
    const Field& getField() const { return field; }
    static juce::Point<float> posOfNote (double note) { return Geo::pos (Geo::noteHz (note)); }
    static double cellsPerSec (float speed) // the bowl's diameter in 6 s .. 0.35 s
    {
        const double crossSec = 6.0 * std::pow (0.35 / 6.0, (double) speed);
        return 123.0 * kCellScale / crossSec;
    }
    static float makeupGain (float speed, float size, float thick)
    {
        // Level of one pebble (0.35-0.6 s) relative to SIZE 40, measured at SPEED 45 (v0.2 tests --trace).
        static constexpr float sz[5] = { 0.0f, 0.2f, 0.4f, 0.7f, 1.0f }, rel[5] = { -11.1f, -4.3f, 0.0f, 4.1f, 6.8f };
        float r = rel[4];
        for (int i = 0; i < 4; ++i)
            if (size <= sz[i + 1]) { r = rel[i] + (rel[i + 1] - rel[i]) * (size - sz[i]) / (sz[i + 1] - sz[i]); break; }
        const float dbUp = 0.8f * (24.5f * (speed - 0.45f) - r) + 7.0f * thick * thick; // thick water fades fast: a little help

        return std::pow (10.0f, dbUp / 20.0f);
    }
    static double t60Of (float thick) { return 14.0 * std::pow (0.25 / 14.0, (double) thick); }
    float compressionDb() const { return juce::Decibels::gainToDecibels (comp.gain); }
    static juce::Point<float> rotate (juce::Point<float> p, double a)
    {
        const float c = (float) std::cos (a), s = (float) std::sin (a);
        return { p.x * c + p.y * s, -p.x * s + p.y * c }; // positive = clockwise on screen (y up)
    }

private:
    struct Osc { float zr = 1, zi = 0, wr = 1, wi = 0; };
    struct Site
    {
        int pc = 0;
        float hz = 0, oct = 0, r = 0, fade = 0, gain = 0, dry = 1, wet = 0;
        float amp = 0;                                 // smoothed water level here (ramped per hop)
        float noiseNorm = 1, b0 = 0, a1 = 0, a2 = 0;   // band-pass (constant 0 dB peak), shared by L and R
        std::array<float, 2> s1 {}, s2 {};             // its state, L / R
        bool noiseActive = false;
        std::array<juce::Point<float>, kArc> arc {};
        std::array<float, kHarm> hFade {};
        std::array<std::array<Osc, 2>, kHarm> osc {};
    };
    struct Source
    {
        bool on = false, sustained = false;
        int note = -1;
        float vel = 0.0f, env = 0.0f;
        double phase = 0.0;
        juce::Point<float> pos;
    };
    struct Drop { float x, y, vel, age; };
    struct Flick { float x = 0, y = 0, dx = 0, dy = 0, amp = 0; bool pending = false; };
    struct Comp { float env = 0.0f, gain = 1.0f; };

    juce::Point<float> notePos (double note) const
    {
        return Geo::keepInside (target.shape, rotate (Geo::pos (Geo::noteHz (note + bend)), swirlAngle));
    }
    int pcAt (juce::Point<float> p) const
    {
        const auto q = rotate (p, -swirlAngle);
        const double hz = Geo::nearestHz (q.x, q.y);
        return (int) (((std::lround (12.0 * std::log2 (hz / Geo::fLo))) % 12 + 12) % 12);
    }

    void recomputeFilters()
    {
        // TONE narrows every band: Q 4 (airy noise, bands overlap ~4 semitones) .. ~150 (a whistle).
        cachedTone = smoothed.tone;
        const float q = 4.0f + 150.0f * std::pow (smoothed.tone, 2.5f);
        for (auto& st : sites)
        {
            const double w0 = 2.0 * juce::MathConstants<double>::pi * std::min ((double) st.hz, 0.49 * sr) / sr;
            const double alpha = std::sin (w0) / (2.0 * q);
            st.b0 = (float) (alpha / (1.0 + alpha));
            st.a1 = (float) (-2.0 * std::cos (w0) / (1.0 + alpha));
            st.a2 = (float) ((1.0 - alpha) / (1.0 + alpha));
            // A 2-pole band-pass passes ~ pi f / (Q fs) of white noise's power: normalise every band to unit power,
            // then x sqrt(1/2) so a band is exactly as loud as a glass sine of the same amplitude.
            // Wide bands (low Q) overlap their neighbours and, fed by the same noise, add up partly coherently: about
            // 17.3 / Q semitones of overlap. Scale that back so TONE 0 is not ~8 dB louder than TONE 100.
            const double overlap = 1.0 + 17.3 / q;
            st.noiseNorm = (float) std::sqrt (q * sr / (juce::MathConstants<double>::pi * st.hz) * 0.5 / overlap);
        }
    }

    void recomputeGains()
    {
        // Equal power per semitone (= pink, soft) by default; BRIGHT tilts it (dark .. airy).
        const float expo = 0.5f * smoothed.bright;
        cachedBright = smoothed.bright;
        cachedSpace = smoothed.space;
        for (auto& st : sites)
        {
            st.gain = st.fade * std::pow (st.hz / 1000.0f, expo);
            // SPACE: everything gets some hall, the outer (higher) part far more (user: "outer = more distant").
            const float t = std::clamp ((st.r - 0.15f) / 0.75f, 0.0f, 1.0f);
            const float send = smoothed.space * (0.3f + 0.7f * t * t * (3 - 2 * t));
            st.dry = std::sqrt (1.0f - 0.55f * send);
            st.wet = std::sqrt (send);
        }
    }

    void updateNoteMask (bool instant)
    {
        // Which pitch classes may sound. 0 All notes, 1 Held notes (the last chord you played / clicked, in every
        // octave), 2 Held + fifths (each held note also brings the fifth above it: open, organ-like).
        std::array<bool, 12> allow {};
        bool any = false;
        for (bool b : heldSet) any |= b;
        if (target.notes == 0 || ! any) allow.fill (true); // nothing played yet = the whole spectrum
        else
            for (int pc = 0; pc < 12; ++pc)
                if (heldSet[(size_t) pc])
                {
                    allow[(size_t) pc] = true;
                    if (target.notes == 2) allow[(size_t) ((pc + 7) % 12)] = true;
                }
        const float k = instant ? 1.0f : 0.06f; // ~90 ms crossfade when the chord changes
        for (size_t pc = 0; pc < 12; ++pc)
        {
            maskGain[pc] += ((allow[pc] ? 1.0f : 0.0f) - maskGain[pc]) * k;
            noteMaskOut[pc].store (maskGain[pc], std::memory_order_relaxed);
        }
    }

    float rand01() { rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5; return (float) (rngState >> 8) * (1.0f / 16777216.0f); }
    float randGauss() { return (rand01() + rand01() + rand01() + rand01() - 2.0f) * 1.7320508f; } // unit variance

    void makeChunk()
    {
        // ---- parameters, smoothed per hop (~60 ms) so every knob glides --------------------------
        const float k = 0.08f;
        auto sm = [k] (float& v, float t) { v += (t - v) * k; };
        sm (smoothed.thick, target.thick); sm (smoothed.speed, target.speed); sm (smoothed.walls, target.walls);
        sm (smoothed.size, target.size); sm (smoothed.stir, target.stir); sm (smoothed.tone, target.tone);
        sm (smoothed.bright, target.bright); sm (smoothed.space, target.space); sm (smoothed.rain, target.rain);
        sm (smoothed.swirl, target.swirl); sm (smoothed.organ, target.organ); sm (smoothed.halo, target.halo);
        smoothed.shape = target.shape;
        field.setShape (target.shape);
        if (std::abs (smoothed.tone - cachedTone) > 0.001f) recomputeFilters();
        if (std::abs (smoothed.bright - cachedBright) > 0.002f || std::abs (smoothed.space - cachedSpace) > 0.002f) recomputeGains();
        hall.setDecay (2.5 + 6.0 * smoothed.space);
        updateNoteMask (false);

        // SWIRL: the spiral turns under the water (up to a quarter turn per second either way).
        swirlAngle += (double) smoothed.swirl * 0.25 * 2.0 * juce::MathConstants<double>::pi * hopSec;
        if (swirlAngle > 1000.0 || swirlAngle < -1000.0) swirlAngle = std::fmod (swirlAngle, 2.0 * juce::MathConstants<double>::pi);
        const float sa = (float) std::sin (swirlAngle), ca = (float) std::cos (swirlAngle);
        auto rot = [sa, ca] (juce::Point<float> p) { return juce::Point<float> (p.x * ca + p.y * sa, -p.x * sa + p.y * ca); };
        for (int i = 0; i < 16; ++i) // held notes follow the turning spiral and the pitch bend
            if (src[(size_t) i].note >= 0 && (src[(size_t) i].on || src[(size_t) i].env > 0.0f))
                src[(size_t) i].pos = notePos ((double) src[(size_t) i].note);

        // RAIN: pebbles fall by themselves on the notes being held (same notes, random octaves).
        if (smoothed.rain > 0.001f)
        {
            const float rate = 14.0f * smoothed.rain * smoothed.rain; // drops per second
            if (rand01() < rate * (float) hopSec)
            {
                int held[kSources]; int nh = 0;
                for (int i = 0; i < kSources; ++i) if (src[(size_t) i].on) held[nh++] = i;
                if (nh > 0)
                {
                    const auto& s = src[(size_t) held[std::min (nh - 1, (int) (rand01() * (float) nh))]];
                    const float v = (0.2f + 0.5f * rand01()) * std::max (0.3f, s.vel);
                    if (s.note >= 0)
                    {
                        const int oct = (int) std::floor (rand01() * 5.0f) - 2; // -2 .. +2 octaves
                        const int n = juce::jlimit (kFirstSite, kLastSite - 12, s.note + 12 * oct);
                        const auto p = notePos ((double) n);
                        dropAt (p.x, p.y, v);
                    }
                    else // the finger: drops land around it
                        dropAt (s.pos.x + 0.12f * (rand01() - 0.5f), s.pos.y + 0.12f * (rand01() - 0.5f), v);
                }
            }
        }

        // ---- water steps ---------------------------------------------------------------------
        const double cps = cellsPerSec (smoothed.speed);
        // Step count: the leapfrog with the viscosity term is stable only while c^2 + 2 visc <= 0.5 (von Neumann at the
        // checkerboard mode, lap = -8). v0.1 sat right at that edge and the 160 grid (v0.2) pushed thick water over it
        // (THICKNESS 70+ at SPEED ~45 exploded). Both c and visc grow with dt, so more, smaller steps always fix it.
        const double viscPerSec = (1.5 + 22.0 * smoothed.thick) * kCellScale * kCellScale;
        int steps = std::max (1, (int) std::ceil (cps * hopSec / 0.5));
        while (steps < 64)
        {
            const double c = cps * hopSec / steps, v = viscPerSec * hopSec / steps;
            if (c * c + 2.0 * v <= 0.42) break;
            ++steps;
        }
        const double dt = hopSec / steps;
        const float sigma = (1.4f + 6.0f * smoothed.size) * kCellScale;   // pebble radius in cells
        const float lambda = std::max (6.0f * kCellScale, 3.6f * sigma);  // typical ripple wavelength in cells
        Field::StepParams sp;
        sp.c = (float) (cps * dt);
        const double a = 6.907755 / t60Of (smoothed.thick);
        sp.keep = (float) std::exp (-2.0 * a * dt); // the leapfrog keeps sqrt(keep) of the amplitude per step
        sp.visc = (float) (viscPerSec * dt);
        sp.sponge = (float) ((1.0 - smoothed.walls) * 0.5 * sp.c); // ~-20 dB per bounce at WALLS 0, any SPEED
        sp.omega = 2.0f * kPi * sp.c / lambda;
        sp.eCoef = (float) (1.0 - std::exp (-dt / 0.04));
        sp.morph = (float) (1.0 - std::exp (-dt / 0.15));
        const float dropLen = 0.015f;
        const float ampScale = 3.0f * kCellScale; // splash heights were tuned on the 128 grid

        if (pendingFlick.pending)
        {
            const float amp = 1.6f * pendingFlick.amp / sigma * ampScale;
            field.addDirected (pendingFlick.x, pendingFlick.y, pendingFlick.dx, pendingFlick.dy, amp, std::max (2.0f * kCellScale, sigma),
                               0.17f * kG * 0.5f, sp.c);
            pendingFlick.pending = false;
        }
        if (wakeAmp > 0.0f)
        {
            const auto& f = src[kFinger];
            field.addGauss (f.pos.x, f.pos.y, 0.45f * wakeAmp / sigma * ampScale * (float) (dt / 0.005), sigma);
            wakeAmp = 0.0f;
        }

        if (target.freeze)
        {
            // Frozen: nothing moves or fades; a new pebble lands at once as a still, bright spot.
            for (auto& d : drops) field.addGauss (d.x, d.y, 1.2f * d.vel / sigma * ampScale, sigma);
            drops.clear();
            for (auto& so : src) so.env = 0.0f;
            field.freezeStep (sp);
        }
        else
            for (int s = 0; s < steps; ++s)
            {
                for (auto& d : drops) // a soft push over ~15 ms (raised cosine): soft attack
                {
                    const float w = (float) (dt / dropLen) * (1.0f - std::cos (2.0f * kPi * std::min (1.0f, d.age / dropLen)));
                    field.addGauss (d.x, d.y, d.vel / sigma * ampScale * w, sigma);
                    d.age += (float) dt;
                }
                drops.erase (std::remove_if (drops.begin(), drops.end(), [dropLen] (const Drop& d) { return d.age >= dropLen; }), drops.end());

                const double stirHz = cps / lambda; // held keys / finger keep tapping the water (STIR)
                for (auto& so : src)
                {
                    const float tgt = so.on ? so.vel * smoothed.stir : 0.0f;
                    so.env += (tgt - so.env) * (float) (1.0 - std::exp (-dt / (so.on ? 0.03 : 0.08)));
                    if (so.env < 1.0e-5f) { so.env = 0.0f; continue; }
                    so.phase += 2.0 * juce::MathConstants<double>::pi * stirHz * dt;
                    if (so.phase > 6.283185307) so.phase -= 6.283185307;
                    field.addGauss (so.pos.x, so.pos.y, 0.08f * so.env / sigma * ampScale * (float) std::sin (so.phase) * sp.c * 2.0f / kCellScale, sigma);
                }
                field.step (sp);
            }

        // ---- what each semitone hears: the mean loudness along its arc of the spiral --------------
        const float tone = smoothed.tone;
        const float noiseG = std::cos (tone * 0.5f * kPi), glassG = std::sin (tone * 0.5f * kPi);
        // ORGAN: harmonic weights (like 8' + 4' + 2 2/3' + 2' + 1 3/5' organ stops), power-normalised.
        std::array<float, kHarm> hw { 1.0f, 0.75f * smoothed.organ, 0.55f * smoothed.organ, 0.45f * smoothed.organ, 0.3f * smoothed.organ };
        float hpow = 0.0f;
        for (float v : hw) hpow += v * v;
        for (auto& v : hw) v /= std::sqrt (hpow);
        const float halo = smoothed.halo;
        for (int i = 0; i < kHop; ++i) { noiseL[(size_t) i] = randGauss(); noiseR[(size_t) i] = randGauss(); }
        auto& dl = chunk[0]; auto& dr = chunk[1]; auto& wt = chunk[2];
        std::fill (dl.begin(), dl.end(), 0.0f); std::fill (dr.begin(), dr.end(), 0.0f); std::fill (wt.begin(), wt.end(), 0.0f);
        const float invHop = 1.0f / (float) kHop;
        // Loudness makeup: fast water and small pebbles spread a splash thinner (measured: ~28 dB between SIZE 100 /
        // SPEED 10 and SIZE 0 / SPEED 90). Undo ~80 % of that so turning SPEED or PEBBLE changes the character, not
        // mainly the volume. Smoothed params -> glides.
        const float makeup = makeupGain (smoothed.speed, smoothed.size, smoothed.thick);

        for (size_t si = 0; si < sites.size(); ++si)
        {
            auto& st = sites[si];
            float e = 0.0f;
            for (const auto& p0 : st.arc)
            {
                const auto p = rot (p0);
                e += field.energyAt (Geo::toGrid (p.x), Geo::toGrid (p.y));
            }
            if (! std::isfinite (e)) { blewUp = true; e = 0.0f; }
            const float tgt = std::sqrt (std::max (0.0f, e / (float) kArc)) * st.gain * maskGain[(size_t) st.pc] * makeup;
            const float a0 = st.amp, da = (tgt - a0) * invHop;
            st.amp = tgt;
            siteLevel[si].store (tgt, std::memory_order_relaxed);
            if (std::max (a0, tgt) < 1.0e-6f)
            {
                if (st.noiseActive) { st.s1.fill (0.0f); st.s2.fill (0.0f); st.noiseActive = false; }
                continue;
            }
            // Stereo: where the note sits in the bowl (left half = left), up to ~70 / 30.
            const auto c = rot (st.arc[(size_t) kArc / 2]);
            const float pan = 0.5f + 0.32f * c.x / std::max (0.05f, st.r);
            const float panL = std::cos (pan * 0.5f * kPi) * 1.41421356f, panR = std::sin (pan * 0.5f * kPi) * 1.41421356f;
            const float gL = panL * st.dry, gR = panR * st.dry, gW = st.wet * 0.7071f;

            // Noise band (constant-Q resonator on white noise), L and R from independent noise.
            if (noiseG > 1.0e-4f)
            {
                st.noiseActive = true;
                const float nn = st.noiseNorm * noiseG;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float* in = ch == 0 ? noiseL.data() : noiseR.data();
                    auto& out = chunk[(size_t) ch];
                    const float g = ch == 0 ? gL : gR;
                    float s1 = st.s1[(size_t) ch], s2 = st.s2[(size_t) ch];
                    float aa = a0;
                    for (int i = 0; i < kHop; ++i)
                    {
                        const float x = in[i];
                        const float y = st.b0 * x + s1;
                        s1 = -st.a1 * y + s2;
                        s2 = -st.b0 * x - st.a2 * y;
                        aa += da;
                        const float v = y * aa * nn;
                        out[(size_t) i] += v * g;
                        wt[(size_t) i] += v * gW;
                    }
                    st.s1[(size_t) ch] = s1; st.s2[(size_t) ch] = s2;
                }
            }

            // Glass (+ ORGAN harmonics) and HALO (octave and two octaves up, hall only).
            for (int h = 0; h < kHarm; ++h)
            {
                const float dryW = glassG * hw[(size_t) h] * st.hFade[(size_t) h];
                const float haloW = (h == 1 || h == 3) ? halo * (h == 1 ? 0.7f : 0.45f) * st.hFade[(size_t) h] : 0.0f;
                if (dryW < 1.0e-5f && haloW < 1.0e-5f) continue;
                for (int ch = 0; ch < 2; ++ch)
                {
                    auto& o = st.osc[(size_t) h][(size_t) ch];
                    auto& out = chunk[(size_t) ch];
                    const float g = (ch == 0 ? gL : gR) * dryW, gw = gW * dryW + haloW * 0.9f;
                    float zr = o.zr, zi = o.zi, aa = a0;
                    for (int i = 0; i < kHop; ++i)
                    {
                        const float nr = zr * o.wr - zi * o.wi;
                        zi = zr * o.wi + zi * o.wr;
                        zr = nr;
                        aa += da;
                        out[(size_t) i] += aa * g * zi;
                        wt[(size_t) i] += aa * gw * zi;
                    }
                    const float m = 1.0f / std::sqrt (zr * zr + zi * zi); // stay on the unit circle
                    o.zr = zr * m; o.zi = zi * m;
                }
            }
        }

        // Last-resort guard: should the water ever blow up (it must not; the tests hunt for it), calm it at once
        // instead of going silent forever with NaNs in the grid.
        if (blewUp) { field.clear(); blewUp = false; }

        // ---- hall, gain, gentle compressor (no waveshaping: v0.1's soft knee distorted chords) ------
        const float atk = 1.0f - std::exp (-1.0f / (0.012f * (float) sr)), rel = 1.0f - std::exp (-1.0f / (0.30f * (float) sr));
        const float rmsCoef = 1.0f - std::exp (-1.0f / (0.015f * (float) sr));
        float peak = 0.0f;
        for (int i = 0; i < kHop; ++i)
        {
            float hl, hr;
            hall.process (wt[(size_t) i], hl, hr);
            float l = (dl[(size_t) i] + hl) * kOut, r = (dr[(size_t) i] + hr) * kOut;
            l = highPass (l, 0); r = highPass (r, 1);
            comp.env += (0.5f * (l * l + r * r) - comp.env) * rmsCoef;
            // Above -20 dBFS RMS: 3:1 with a 6 dB soft knee.
            const float over = 10.0f * std::log10 (comp.env + 1.0e-12f) - kCompThrDb;
            float grDb = 0.0f;
            if (over > 3.0f) grDb = over * (2.0f / 3.0f);
            else if (over > -3.0f) grDb = (over + 3.0f) * (over + 3.0f) / 12.0f * (2.0f / 3.0f);
            const float want = std::pow (10.0f, -grDb / 20.0f);
            comp.gain += (want - comp.gain) * (want < comp.gain ? atk : rel);
            dl[(size_t) i] = l * comp.gain;
            dr[(size_t) i] = r * comp.gain;
            peak = std::max ({ peak, std::abs (dl[(size_t) i]), std::abs (dr[(size_t) i]) });
        }
        outLevel.store (std::max (peak, outLevel.load() * 0.93f));
        swirlOut.store ((float) swirlAngle, std::memory_order_relaxed);
        publishDisplay();
    }

    float highPass (float x, int ch)
    {
        float& s1 = hpS[(size_t) ch * 2];
        float& s2 = hpS[(size_t) ch * 2 + 1];
        const float y = hpB0 * x + s1;
        s1 = hpB1 * x - hpA1 * y + s2;
        s2 = hpB2 * x - hpA2 * y;
        return y;
    }

    void publishDisplay()
    {
        if (++hopsSinceDisplay < 3) return; // ~60 per second is plenty for the eye
        hopsSinceDisplay = 0;
        const int next = 1 - displayIndex.load (std::memory_order_relaxed);
        std::copy (field.surface(), field.surface() + (size_t) kS * kS, dispU[(size_t) next].begin());
        std::copy (field.energy(), field.energy() + (size_t) kS * kS, dispE[(size_t) next].begin());
        displayIndex.store (next, std::memory_order_release);
        displayCounter.fetch_add (1, std::memory_order_relaxed);
        for (size_t i = 0; i < (size_t) kSources; ++i)
        {
            srcX[i].store (src[i].pos.x, std::memory_order_relaxed);
            srcY[i].store (src[i].pos.y, std::memory_order_relaxed);
            srcEnv[i].store (src[i].on ? std::max (0.15f, src[i].vel) : src[i].env, std::memory_order_relaxed);
        }
    }

    // Overall level: one pebble at full velocity with default settings peaks around -10 dBFS (tests check it).
    static constexpr float kOut = 0.063f;
    static constexpr float kCompThrDb = -20.0f;

    double sr = 48000.0, hopSec = kHop / 48000.0;
    Field field;
    Hall hall;
    Params target, smoothed;
    float cachedTone = -9.0f, cachedBright = -9.0f, cachedSpace = -9.0f;
    std::array<Site, kNumSites> sites {};
    std::array<Source, kSources> src {};
    std::array<bool, 12> heldSet {};
    std::array<float, 12> maskGain {};
    int fingerPc = 0;
    std::vector<Drop> drops;
    Flick pendingFlick;
    float wakeAmp = 0.0f;
    bool blewUp = false;
    float hpB0 = 1, hpB1 = 0, hpB2 = 0, hpA1 = 0, hpA2 = 0;
    std::array<float, 4> hpS {};
    bool pedal = false;
    float bend = 0.0f;
    double swirlAngle = 0.0;
    std::vector<float> noiseL, noiseR;
    std::array<std::vector<float>, 3> chunk;
    int chunkPos = kHop;
    uint32_t rngState = 0x9e3779b9u;
    Comp comp;
    int hopsSinceDisplay = 0;
};
} // namespace ripple
