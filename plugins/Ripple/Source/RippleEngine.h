#pragma once
// Ripple — the sound. The water (RippleField.h) is a loudness map; this file turns it into audio.
//
// Everything runs in HOPS of 256 samples (~5 ms). At every hop:
//   1. queued events are applied (MIDI notes, mouse pebbles / finger / flicks),
//   2. the water takes 1-4 steps (more when the rings are fast, so it stays stable),
//   3. NOISE: one 2048-point spectrum is built for each channel: every FFT bin's magnitude = sqrt(loudness) of
//      the water at that frequency's point on the pitch spiral, times a pink tilt (BRIGHT), with a random
//      phase. Inverse FFT, Hann window, overlap-add (8 overlapping frames) = white noise filtered by the water.
//      Left and right get independent noise (wide, never phasey).
//   4. GLASS: one sine per semitone (C1 .. ~C10) whose amplitude = sqrt(loudness) at its spiral point; left and
//      right are detuned by +-2.5 cents for a slow shimmer. TONE crossfades noise -> glass at equal power.
//   5. SPACE: the outer (higher) part of the bowl is sent more and more into a soft, long, modulated hall
//      (the user's "sound space": centre = deep and dry, outside = higher, softer, further away).
//   6. a gentle leveller keeps big splashes from jumping out (the safety stage comes after, in the processor).
//
// Pebbles: a MIDI note / click pushes a soft round bump into the water over ~15 ms (soft attack). While a key or
// the mouse is held, STIR keeps a small oscillating source going there (continuous rings, like a finger
// tapping the surface). Dragging the mouse moves that source and leaves a wake; letting go while moving fast
// ("flick") launches a straight wave front in the drag direction. Along a ray every point is the same note in
// another octave, so a flick outward along a ray sounds like one note ringing through its octaves.
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include "RippleField.h"

namespace ripple
{
struct Params
{
    float thick = 0.3f, speed = 0.45f, walls = 0.7f, size = 0.4f, stir = 0.4f, tone = 0.2f, bright = 0.0f, space = 0.4f;
    int shape = 0;
};

/// A soft, long, modulated hall (8-line FDN, Hadamard mixing). Only for the outer part of the bowl.
class Hall
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        static constexpr double ms[8] = { 61.3, 67.9, 73.1, 79.7, 87.1, 93.7, 101.9, 109.3 };
        for (int i = 0; i < 8; ++i)
        {
            len[(size_t) i] = ms[i] * 0.001 * sr;
            buf[(size_t) i].assign ((size_t) (len[(size_t) i] + 64), 0.0f);
            w[(size_t) i] = 0;
            lp[(size_t) i] = 0.0f;
            lfo[(size_t) i] = 0.37 * i;
            lfoInc[(size_t) i] = 2.0 * juce::MathConstants<double>::pi * (0.07 + 0.023 * i) / sr;
        }
        static constexpr double apMs[4] = { 4.71, 3.59, 12.73, 9.31 };
        for (int i = 0; i < 4; ++i)
        {
            ap[(size_t) i].assign ((size_t) (apMs[i] * 0.001 * sr) + 1, 0.0f);
            apW[(size_t) i] = 0;
        }
        dampCoef = (float) std::exp (-2.0 * juce::MathConstants<double>::pi * 3500.0 / sr);
        setDecay (4.0);
    }
    void reset()
    {
        for (auto& b : buf) std::fill (b.begin(), b.end(), 0.0f);
        for (auto& b : ap) std::fill (b.begin(), b.end(), 0.0f);
        lp.fill (0.0f);
    }
    void setDecay (double t60)
    {
        for (size_t i = 0; i < 8; ++i)
            g[i] = (float) std::pow (10.0, -3.0 * len[i] / (t60 * sr));
    }
    void process (float in, float& outL, float& outR)
    {
        // Input diffusion (4 all-passes) so a splash enters the hall already smeared.
        float x = in;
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
            const double dl = len[i] - 12.0 - 10.0 * std::sin (lfo[i]); // slow pitch drift = lush, never metallic
            double rp = (double) w[i] - dl;
            const auto n = (double) buf[i].size();
            while (rp < 0) rp += n;
            const size_t i0 = (size_t) rp;
            const float f = (float) (rp - (double) i0);
            const float a0 = buf[i][i0], a1 = buf[i][(i0 + 1) % buf[i].size()];
            float v = a0 + (a1 - a0) * f;
            lp[i] = v + (lp[i] - v) * dampCoef; // soft: highs die first
            o[i] = lp[i] * g[i];
        }
        outL = 0.5f * (o[0] - o[2] + o[4] - o[6] + o[1]);
        outR = 0.5f * (o[1] - o[3] + o[5] - o[7] + o[2]);
        // Fast Walsh-Hadamard (orthogonal, lossless) mixing.
        for (size_t h = 1; h < 8; h <<= 1)
            for (size_t i = 0; i < 8; i += h << 1)
                for (size_t j = i; j < i + h; ++j)
                {
                    const float p = o[j], q = o[j + h];
                    o[j] = p + q; o[j + h] = p - q;
                }
        const float norm = 0.35355339f; // 1 / sqrt(8)
        for (size_t i = 0; i < 8; ++i)
        {
            buf[i][w[i]] = o[i] * norm + x * 0.35f;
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
    float dampCoef = 0.6f;
};

class Engine
{
public:
    static constexpr int kHop = 256, kOrder = 11, kN = 1 << kOrder, kBins = kN / 2;
    static constexpr int kSources = 17;      // 16 MIDI notes + the mouse finger (index 16)
    static constexpr int kFinger = 16;
    static constexpr int kMaxDrops = 48;
    static constexpr int kFirstSite = 24, kLastSite = 135; // glass sites: MIDI C1 .. ~C10

    Engine() : fft (kOrder) {}

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        hopSec = kHop / sr;
        field.clear();
        hall.prepare (sr);
        rngState = 0x9e3779b9u;
        window.resize (kN);
        for (int i = 0; i < kN; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * kPi * (float) i / (float) kN);
        for (auto& a : acc) a.assign (kN + kHop, 0.0f);
        fftBuf.assign (2 * kN, 0.0f);
        for (auto& c : chunk) c.assign (kHop, 0.0f);
        chunkPos = kHop; // first render call makes a chunk

        // JUCE's real inverse FFT may or may not scale by 1/N: measure once (one bin -> peak 2/N if scaled).
        std::fill (fftBuf.begin(), fftBuf.end(), 0.0f);
        fftBuf[20] = 1.0f;
        fft.performRealOnlyInverseTransform (fftBuf.data());
        float pk = 0.0f;
        for (int i = 0; i < kN; ++i) pk = std::max (pk, std::abs (fftBuf[(size_t) i]));
        const float scaleFound = pk * (float) kN / 2.0f; // 1 = scaled by 1/N
        // Random re/im uniform in [-1, 1] (E|X|^2 = 2/3), Hann OLA at hop H: output variance = 1 / (4 H) for a flat
        // magnitude 1. So 2 sqrt(H) makes a flat spectrum of magnitude 1 come out at RMS 1.
        noiseNorm = 2.0f * std::sqrt ((float) kHop) / std::max (1.0e-9f, scaleFound);

        // Per-bin geometry: where each frequency sits on the spiral.
        for (int k = 0; k < kBins; ++k)
        {
            auto& b = bins[(size_t) k];
            b.hz = (float) (k * sr / kN);
            const double oct = Geo::octOf (std::max (1.0, (double) b.hz));
            const auto p = Geo::posOfOct (oct);
            b.gx = Geo::toGrid (p.x); b.gy = Geo::toGrid (p.y);
            b.r = Geo::radiusOfOct (oct);
            // Fade below ~22 Hz and above ~16 kHz (and well below Nyquist); the outer arms a little softer
            // ("outer = softer", user).
            const float lo = std::clamp ((b.hz - 16.0f) / 10.0f, 0.0f, 1.0f);
            const float hi = std::clamp ((std::min (17500.0f, 0.46f * (float) sr) - b.hz) / 2500.0f, 0.0f, 1.0f);
            b.fade = k == 0 ? 0.0f : lo * hi * (1.0f - 0.3f * b.r * b.r);
        }
        for (int s = 0; s < kNumSites; ++s)
        {
            auto& st = sites[(size_t) s];
            st.hz = (float) Geo::noteHz (kFirstSite + s);
            const auto p = Geo::pos (st.hz);
            st.gx = Geo::toGrid (p.x); st.gy = Geo::toGrid (p.y);
            st.r = Geo::radiusOfOct (Geo::octOf (st.hz));
            const float hi = std::clamp ((std::min (17500.0f, 0.46f * (float) sr) - st.hz) / 2500.0f, 0.0f, 1.0f);
            st.fade = hi * (1.0f - 0.3f * st.r * st.r);
            // Equal loudness to the noise in the same semitone: a pink band of one semitone holds
            // (bins per semitone) x mag^2 / kBins of power; a sine of amplitude a holds a^2 / 2.
            st.binsPerSemi = 0.0595f * st.hz / (float) (sr / kN);
            for (int c = 0; c < 2; ++c)
            {
                const double det = (c == 0 ? -2.5 : 2.5) / 1200.0;
                const double wv = 2.0 * juce::MathConstants<double>::pi * st.hz * std::pow (2.0, det) / sr;
                st.wr[(size_t) c] = (float) std::cos (wv); st.wi[(size_t) c] = (float) std::sin (wv);
                const double ph = (double) s * 2.399963 + c * 1.3; // golden-angle start phases: no common click
                st.zr[(size_t) c] = (float) std::cos (ph); st.zi[(size_t) c] = (float) std::sin (ph);
            }
            st.amp = 0.0f;
        }
        for (auto& s : src) s = {};
        drops.clear();
        drops.reserve (kMaxDrops);
        levelEnv = 0.0f;
        levelGain = 1.0f;
        smoothed = target;
        smoothedValid = true;
        cachedBright = cachedSpace = -9.0f;
        recomputeGains();
        field.setShape (target.shape, true);
    }

    void setParams (const Params& p) { target = p; }

    // ---- events (audio thread) ------------------------------------------------------------------
    void noteOn (int note, float velocity)
    {
        int slot = -1;
        for (int i = 0; i < 16; ++i) if (src[(size_t) i].note == note && src[(size_t) i].on) slot = i;
        if (slot < 0) for (int i = 0; i < 16; ++i) if (! src[(size_t) i].on && src[(size_t) i].env < 1.0e-3f) { slot = i; break; }
        if (slot < 0) // steal the quietest
        {
            float best = 1e9f;
            for (int i = 0; i < 16; ++i) if (src[(size_t) i].env < best) { best = src[(size_t) i].env; slot = i; }
        }
        auto& s = src[(size_t) slot];
        s.on = true; s.sustained = false; s.note = note; s.vel = velocity;
        s.pos = notePos (note);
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
    void setPitchBend (float semis)
    {
        bend = semis; // held notes glide along the spiral (everything is live)
        for (int i = 0; i < 16; ++i)
            if (src[(size_t) i].on || src[(size_t) i].env > 0.0f) src[(size_t) i].pos = notePos (src[(size_t) i].note);
    }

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
        f.on = true; f.vel = velocity; f.note = -1;
        f.pos = Geo::keepInside (target.shape, { x, y });
        dropAt (x, y, velocity);
    }
    void fingerMove (float x, float y)
    {
        auto& f = src[kFinger];
        if (! f.on) return;
        const auto p = Geo::keepInside (target.shape, { x, y });
        const float d = p.getDistanceFrom (f.pos);
        f.pos = p;
        // The finger pushes water as it moves: a small bump for every bit of distance (the wake).
        if (d > 1.0e-4f)
            wakeAmp += std::min (0.6f, d * 5.0f);
    }
    /// Let go. vx / vy = the finger's speed (field units per second). Fast = a "flick": a straight wave front
    /// launched in that direction.
    void fingerUp (float vx, float vy)
    {
        auto& f = src[kFinger];
        f.on = false;
        const float v = std::hypot (vx, vy);
        if (v > 0.4f)
            pendingFlick = { f.pos.x, f.pos.y, vx / v, vy / v, std::min (1.0f, v / 4.0f), true };
    }

    // ---- audio ------------------------------------------------------------------------------------
    /// Adds nothing; writes n samples of the instrument into L / R.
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
    /// Two display copies of the water: the UI reads `displayIndex`; the audio thread writes the other one.
    std::array<std::vector<float>, 2> dispU { std::vector<float> ((size_t) kS * kS), std::vector<float> ((size_t) kS * kS) };
    std::array<std::vector<float>, 2> dispE { std::vector<float> ((size_t) kS * kS), std::vector<float> ((size_t) kS * kS) };
    std::atomic<int> displayIndex { 0 };
    std::atomic<int> displayCounter { 0 };
    std::array<std::atomic<float>, kSources> srcX {}, srcY {}, srcEnv {};
    std::atomic<float> outLevel { 0.0f };

    // ---- for tests ------------------------------------------------------------------------------
    const Field& getField() const { return field; }
    static juce::Point<float> posOfNote (double note) { return Geo::pos (Geo::noteHz (note)); }
    double ringSpeedCellsPerSec() const { return cellsPerSec (smoothed.speed); }
    static double cellsPerSec (float speed) // the bowl's diameter (~123 cells) in 6 s .. 0.35 s
    {
        const double crossSec = 6.0 * std::pow (0.35 / 6.0, (double) speed);
        return 123.0 / crossSec;
    }
    static double t60Of (float thick) { return 14.0 * std::pow (0.25 / 14.0, (double) thick); }
    float noiseNormForTests() const { return noiseNorm; }

private:
    struct Bin { float hz = 0, gx = 0, gy = 0, r = 0, fade = 0, gain = 0, dry = 1, wet = 0, curMag = 0; };
    static constexpr int kNumSites = kLastSite - kFirstSite + 1;
    struct Site
    {
        float hz = 0, gx = 0, gy = 0, r = 0, fade = 0, binsPerSemi = 1, gain = 0, dry = 1, wet = 0, amp = 0;
        std::array<float, 2> wr {}, wi {}, zr {}, zi {};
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

    juce::Point<float> notePos (int note) const
    {
        return Geo::keepInside (target.shape, Geo::pos (Geo::noteHz ((double) note + bend)));
    }

    void recomputeGains()
    {
        // Pink by default (equal power per octave = soft); BRIGHT tilts it from brown (-100) to white (+100).
        const float expo = -0.5f + 0.5f * smoothed.bright;
        cachedBright = smoothed.bright;
        cachedSpace = smoothed.space;
        auto wetShare = [this] (float r) { const float t = std::clamp ((r - 0.2f) / 0.75f, 0.0f, 1.0f); return smoothed.space * t * t * (3 - 2 * t); };
        for (auto& b : bins)
        {
            b.gain = b.fade * std::pow (std::max (b.hz, 10.0f) / 1000.0f, expo);
            const float w = wetShare (b.r);
            b.dry = std::sqrt (1.0f - 0.85f * w); b.wet = std::sqrt (w);
        }
        for (auto& s : sites)
        {
            // The noise is normalised so a flat magnitude 1 over ALL kBins bins is RMS 1, i.e. each bin carries 1 / kBins
            // of the power: hence the / kBins here (without it the glass was 30 dB louder than the noise).
            s.gain = s.fade * std::sqrt (2.0f * s.binsPerSemi / (float) kBins) * std::pow (s.hz / 1000.0f, expo);
            const float w = wetShare (s.r);
            s.dry = std::sqrt (1.0f - 0.85f * w); s.wet = std::sqrt (w);
        }
    }

    void makeChunk()
    {
        // ---- parameters, smoothed per hop (~60 ms) so every knob glides --------------------------
        const float k = 0.08f;
        auto sm = [k] (float& v, float t) { v += (t - v) * k; };
        sm (smoothed.thick, target.thick); sm (smoothed.speed, target.speed); sm (smoothed.walls, target.walls);
        sm (smoothed.size, target.size); sm (smoothed.stir, target.stir); sm (smoothed.tone, target.tone);
        sm (smoothed.bright, target.bright); sm (smoothed.space, target.space);
        smoothed.shape = target.shape;
        field.setShape (target.shape);
        if (std::abs (smoothed.bright - cachedBright) > 0.002f || std::abs (smoothed.space - cachedSpace) > 0.002f)
            recomputeGains();
        hall.setDecay (2.5 + 5.0 * smoothed.space);

        // ---- water steps ---------------------------------------------------------------------
        const double cps = cellsPerSec (smoothed.speed);
        const int steps = std::max (1, (int) std::ceil (cps * hopSec / 0.5));
        const double dt = hopSec / steps;
        const float sigma = 1.4f + 6.0f * smoothed.size;             // pebble radius in cells
        const float lambda = std::max (6.0f, 3.6f * sigma);           // typical ripple wavelength in cells
        Field::StepParams sp;
        sp.c = (float) (cps * dt);
        const double a = 6.907755 / t60Of (smoothed.thick);           // amplitude decay rate (1/s) for that T60
        sp.keep = (float) std::exp (-2.0 * a * dt); // the leapfrog keeps sqrt(keep) of the amplitude per step
        sp.visc = (float) std::min (0.2, (1.5 + 22.0 * smoothed.thick) * dt);
        // Loss per step proportional to the ring's step length, so one trip through the band always loses the same
        // (~-20 dB in and back out at WALLS 0) whatever the SPEED.
        sp.sponge = (float) ((1.0 - smoothed.walls) * 0.5 * sp.c);
        sp.omega = 2.0f * kPi * sp.c / lambda;
        sp.eCoef = (float) (1.0 - std::exp (-dt / 0.04));
        sp.morph = (float) (1.0 - std::exp (-dt / 0.15));
        const float dropLen = 0.015f;

        if (pendingFlick.pending)
        {
            const float amp = 1.6f * pendingFlick.amp / sigma * 3.0f;
            field.addDirected (pendingFlick.x, pendingFlick.y, pendingFlick.dx, pendingFlick.dy, amp, std::max (2.0f, sigma),
                               0.17f * kG * 0.5f, sp.c);
            pendingFlick.pending = false;
        }
        if (wakeAmp > 0.0f)
        {
            const auto& f = src[kFinger];
            field.addGauss (f.pos.x, f.pos.y, 0.9f * wakeAmp / sigma * 3.0f * (float) (dt / 0.005) * 0.5f, sigma);
            wakeAmp = 0.0f;
        }

        for (int s = 0; s < steps; ++s)
        {
            // Pebbles: a soft push over ~15 ms (raised cosine), total height ~ velocity / sigma (equal energy per size).
            for (auto& d : drops)
            {
                const float w = (float) (dt / dropLen) * (1.0f - std::cos (2.0f * kPi * std::min (1.0f, d.age / dropLen)));
                field.addGauss (d.x, d.y, 3.0f * d.vel / sigma * w, sigma);
                d.age += (float) dt;
            }
            drops.erase (std::remove_if (drops.begin(), drops.end(), [dropLen] (const Drop& d) { return d.age >= dropLen; }), drops.end());

            // Held keys / finger: STIR keeps a small source tapping at the ripple frequency.
            const double stirHz = cps / lambda;
            for (auto& so : src)
            {
                const float tgt = so.on ? so.vel * smoothed.stir : 0.0f;
                so.env += (tgt - so.env) * (float) (1.0 - std::exp (-dt / (so.on ? 0.03 : 0.08)));
                if (so.env < 1.0e-5f) { so.env = 0.0f; continue; }
                so.phase += 2.0 * juce::MathConstants<double>::pi * stirHz * dt;
                if (so.phase > 6.283185307) so.phase -= 6.283185307;
                field.addGauss (so.pos.x, so.pos.y, 0.12f * so.env / sigma * 3.0f * (float) std::sin (so.phase) * sp.c * 2.0f, sigma);
            }
            field.step (sp);
        }

        // ---- noise: water -> spectrum -> overlap-add ------------------------------------------
        const float tone = smoothed.tone;
        const float noiseG = std::cos (tone * 0.5f * kPi), glassG = std::sin (tone * 0.5f * kPi);
        for (auto& b : bins)
            b.curMag = std::sqrt (std::max (0.0f, field.energyAt (b.gx, b.gy))) * b.gain;
        // Three buses: dry L, dry R, wet (mono into the hall).
        for (int bus = 0; bus < 3; ++bus)
        {
            if (noiseG < 1.0e-4f) break;
            std::fill (fftBuf.begin(), fftBuf.end(), 0.0f);
            bool any = false;
            for (int kb = 1; kb < kBins; ++kb)
            {
                const auto& b = bins[(size_t) kb];
                const float m = b.curMag * (bus < 2 ? b.dry : b.wet);
                if (m < 1.0e-7f) continue;
                any = true;
                fftBuf[(size_t) (2 * kb)] = m * fastUniform();
                fftBuf[(size_t) (2 * kb + 1)] = m * fastUniform();
            }
            if (! any) continue;
            fft.performRealOnlyInverseTransform (fftBuf.data());
            auto& ac = acc[(size_t) bus];
            const float g = noiseNorm * noiseG;
            for (int i = 0; i < kN; ++i)
                ac[(size_t) i] += fftBuf[(size_t) i] * window[(size_t) i] * g;
        }

        // Take the finished hop out of the accumulators.
        auto& dl = chunk[0]; auto& dr = chunk[1]; auto& wt = chunk[2];
        for (int i = 0; i < kHop; ++i)
        {
            dl[(size_t) i] = acc[0][(size_t) i];
            dr[(size_t) i] = acc[1][(size_t) i];
            wt[(size_t) i] = acc[2][(size_t) i];
        }
        for (auto& ac : acc)
        {
            std::copy (ac.begin() + kHop, ac.end(), ac.begin());
            std::fill (ac.end() - kHop, ac.end(), 0.0f);
        }

        // ---- glass: one sine per semitone --------------------------------------------------------
        for (auto& st : sites)
        {
            const float tgt = glassG * std::sqrt (std::max (0.0f, field.energyAt (st.gx, st.gy))) * st.gain;
            if (tgt < 1.0e-6f && st.amp < 1.0e-6f) { st.amp = 0.0f; continue; }
            const float a0 = st.amp, da = (tgt - a0) / (float) kHop;
            const float wetL = st.wet * 0.5f;
            for (int c = 0; c < 2; ++c)
            {
                float zr = st.zr[(size_t) c], zi = st.zi[(size_t) c];
                const float wr = st.wr[(size_t) c], wi = st.wi[(size_t) c];
                auto& out = chunk[(size_t) c];
                float aa = a0;
                for (int i = 0; i < kHop; ++i)
                {
                    const float nr = zr * wr - zi * wi;
                    zi = zr * wi + zi * wr;
                    zr = nr;
                    aa += da;
                    out[(size_t) i] += aa * st.dry * zi;
                    wt[(size_t) i] += aa * wetL * zi;
                }
                const float m = 1.0f / std::sqrt (zr * zr + zi * zi); // keep the rotator on the unit circle
                st.zr[(size_t) c] = zr * m; st.zi[(size_t) c] = zi * m;
            }
            st.amp = tgt;
        }

        // ---- hall + output level ---------------------------------------------------------------
        const float atk = 1.0f - std::exp (-1.0f / (0.005f * (float) sr)), rel = 1.0f - std::exp (-1.0f / (0.35f * (float) sr));
        float peak = 0.0f;
        for (int i = 0; i < kHop; ++i)
        {
            float hl, hr;
            hall.process (wt[(size_t) i], hl, hr);
            float l = (dl[(size_t) i] + hl * 0.9f) * kOut;
            float r = (dr[(size_t) i] + hr * 0.9f) * kOut;
            // Gentle leveller: above -8 dBFS the level is ridden down smoothly (no squash below).
            const float m = std::max (std::abs (l), std::abs (r));
            levelEnv += (m - levelEnv) * (m > levelEnv ? atk : rel);
            const float want = levelEnv > kLevelThr ? kLevelThr / levelEnv : 1.0f;
            levelGain += (want - levelGain) * (want < levelGain ? 0.02f : 0.0005f);
            // Noise has sharp single peaks the leveller is too slow for: round them off softly above -6 dBFS
            // (x / (1 + x^2)-style knee, transparent below), so the hard safety limiter almost never acts.
            dl[(size_t) i] = softKnee (l * levelGain);
            dr[(size_t) i] = softKnee (r * levelGain);
            peak = std::max (peak, m * levelGain);
        }
        outLevel.store (std::max (peak, outLevel.load() * 0.93f));

        publishDisplay();
    }

    static float softKnee (float x)
    {
        constexpr float knee = 0.5f, room = 0.35f; // starts bending at -6 dBFS, never exceeds 0.85
        const float a = std::abs (x);
        if (a <= knee) return x;
        const float over = (a - knee) / room;
        return std::copysign (knee + room * over / (1.0f + over), x);
    }

    float fastUniform()
    {
        rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
        return (float) (int32_t) rngState * (1.0f / 2147483648.0f);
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
    static constexpr float kOut = 1.6f;
    static constexpr float kLevelThr = 0.4f; // -8 dBFS

    double sr = 48000.0, hopSec = kHop / 48000.0;
    juce::dsp::FFT fft;
    Field field;
    Hall hall;
    Params target, smoothed;
    bool smoothedValid = false;
    float cachedBright = -9.0f, cachedSpace = -9.0f;
    std::array<Bin, kBins> bins {};
    std::array<Site, kNumSites> sites {};
    std::array<Source, kSources> src {};
    std::vector<Drop> drops;
    Flick pendingFlick;
    float wakeAmp = 0.0f;
    bool pedal = false;
    float bend = 0.0f;
    std::vector<float> window, fftBuf;
    std::array<std::vector<float>, 3> acc, chunk;
    int chunkPos = kHop;
    float noiseNorm = 1.0f;
    uint32_t rngState = 0x9e3779b9u;
    float levelEnv = 0.0f, levelGain = 1.0f;
    int hopsSinceDisplay = 0;
};
} // namespace ripple
