#pragma once
// Nebula — the sound engine (v0.2): up to 8 voices. Each voice READS the analysed sample (Analysis.h) at its own
// moving position and resynthesises it in TWO layers; the CLOUD knob cross-fades between them (equal power).
//
// CLEAR layer: a phase vocoder, one 4096-point frame every kH = 1024 samples. Per frame and voice:
//   1. Read position p (analysis frames) advances by speed * 2^(curve depth * speed curve at p). START / END set the
//      played region; LOOP wraps inside it, otherwise the voice fades out after END. Speed 0 = frozen in place.
//      Grabbing a playhead on the time ring (scrub) moves p by hand instead.
//   2. STRETCH paint: every frequency bin has its own LAG behind p. A painted bin's lag grows (100 % = frozen while
//      the rest moves on) and springs back when the paint goes (the band rushes forward to catch up).
//   3. Magnitudes: interpolated between the two frames around each bin's position. Stretched bins are also smoothed
//      over time and get partly random phases = STRETCH's washed texture (unchanged since v0.1: Marc likes it).
//   4. Phases: identity phase locking (Laroche & Dolson 1999): each spectral PEAK's phase advances by its true
//      frequency; the bins around it keep their analysed offset to it -> tones stay clean when slowed down.
//      Transients (onset frames found at load) reset the phases -> drums stay punchy. Speed 1 / pitch 1 = the sample.
//   5. Pitch: each peak's region moves by (key + TUNE) and by the GRAVITY WELLS' bend: an integer bin shift + the
//      exact frequency in the phase. The wells bend TONAL peaks only (scaled by how much a peak stands out of its
//      neighbourhood), so breath and noise stay where they are; and the bend map glides (~0.25 s) when wells move.
//   6. Gain per OUTPUT pitch: BRIGHT / ERASE paint (bright also adds a soft octave-up copy = shimmer) and the wells'
//      own gain (a pull well's note blooms a little, a push well dims its note = a hole).
//   7. One inverse FFT for both channels (packed as one complex spectrum), Hann window, overlap-add.
//      Latency = kN / 2 samples (reported to the host).
//
// CLOUD layer (v0.2, replaces v0.1's smoothed-magnitude "cheap reverb"): Paulstretch. One 16384-point frame every
//   4096 samples, from the long-window analysis, with brand-new random phases every frame: fine frequency
//   resolution + slow random motion = a smooth, lush, stationary cloud. Pitch and wells move each bin's power to its
//   output bin; paint and wells' gain apply as in step 6. Frames are centred on the same sample positions as the
//   clear layer's, and a voice's cloud starts pre-filled (no fade-in lag).
//
// Phases are uint32 "turns" (2^32 = 2 pi), so wrapping is free; cos / sin come from one 65536-entry table.
// Shared tables (paint, wells) are rebuilt once per kH samples, not per host block (cheap at tiny buffers).
// Everything that can change while a note sounds glides (paint ~80 ms, well bend ~250 ms, speed + pitch per frame).
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>
#include "Analysis.h"
#include "FastFft.h"
#include "NebulaParams.h"
#include "Spiral.h"

namespace nebula
{
/// What is painted on the spiral + the speed curve. Written by the UI (and GROW), read by the audio thread:
/// plain relaxed atomics, no locks. The engine smooths whatever it reads, so any change glides.
struct Canvas
{
    static constexpr int kCurvePoints = 128;
    std::array<std::atomic<float>, spiral::kCells> tone;    // -1 erase .. 0 .. +1 bright
    std::array<std::atomic<float>, spiral::kCells> stretch; // 0 .. 1
    std::array<std::atomic<float>, kCurvePoints> curve;     // log2 of the speed multiplier, -2 (0.25x) .. +2 (4x)

    Canvas() { clearPaint(); setCurve ([] (float) { return 0.0f; }); }
    void clearPaint()
    {
        for (auto& t : tone) t.store (0.0f, std::memory_order_relaxed);
        for (auto& s : stretch) s.store (0.0f, std::memory_order_relaxed);
    }
    template <class Fn> void setCurve (Fn fn) // fn (0..1 along the sample) -> log2 multiplier
    {
        for (int i = 0; i < kCurvePoints; ++i)
            curve[(size_t) i].store (std::clamp ((float) fn ((float) i / (float) (kCurvePoints - 1)), -2.0f, 2.0f), std::memory_order_relaxed);
    }
    float curveAt (float t01) const
    {
        const float f = std::clamp (t01, 0.0f, 1.0f) * (float) (kCurvePoints - 1);
        const int i = std::min ((int) f, kCurvePoints - 2);
        const float a = curve[(size_t) i].load (std::memory_order_relaxed), b = curve[(size_t) i + 1].load (std::memory_order_relaxed);
        return a + (b - a) * (f - (float) i);
    }
    bool curveIsFlat() const
    {
        for (auto& c : curve) if (std::abs (c.load (std::memory_order_relaxed)) > 1.0e-3f) return false;
        return true;
    }
};

struct Params
{
    float speed = 1.0f, curveDepth = 1.0f, cloud = 0.0f, tune = 0.0f, paintDepth = 1.0f, release = 0.4f;
    float start = 0.0f, end = 1.0f; // the played region, 0..1 of the sample
    float drift = 0.0f;             // 0..1: the wells sway around where you put them
    bool loop = true;
    std::array<spiral::Well, kWells> wells {};
};

/// cos over one turn in 65536 steps. Angles are uint32 with 2^32 = one turn: index = (angle + 2^15) >> 16.
inline const float* cosTable()
{
    static const std::vector<float> t = [] {
        std::vector<float> v (65536);
        for (int i = 0; i < 65536; ++i) v[(size_t) i] = (float) std::cos (6.283185307179586 * i / 65536.0);
        return v;
    }();
    return t.data();
}

class Engine
{
public:
    static constexpr int kVoices = 8;
    // Random-phase frames: per-sample power = mean (window^2) * signal power = 0.375 P; Hann synthesis windows at 4x
    // overlap add up to 1.5 in power -> 0.5625 P -> amplitude 0.75. This makes the cloud exactly as loud as the clear
    // layer (tested).
    static constexpr float kCloudScale = 4.0f / 3.0f;

    Engine()
    {
        for (auto& d : display) d.store (0.0f);
        for (auto& p : playhead) p.store (-1.0f);
        for (auto& w : wellDrawX) w.store (0.0f);
        for (auto& w : wellDrawY) w.store (0.0f);
    }

    void prepare (double sampleRate)
    {
        hostSr = sampleRate;
        hopSec = (float) (kH / hostSr);
        cosT = cosTable();
        logT = logMagTable();
        (void) hann();
        (void) hann2();
        for (auto& v : voices) v.allocate();
        for (auto* vec : { &mm, &cl, &st, &outRe, &outIm, &gainOut, &excOut, &sOut, &sSrc, &pre })
            vec->assign ((size_t) kBins + 1, 0.0f);
        dv.assign ((size_t) kBins, 0.0f);
        an.assign ((size_t) kBins, 0);
        for (auto* vec : { &pw, &ex, &rr, &gainOut2, &excOut2, &sOut2, &sSrc2, &cmagOut })
            vec->assign ((size_t) kBins2 + 1, 0.0f);
        for (auto& s : spec) { s.re.assign ((size_t) kBins, 0.0f); s.im.assign ((size_t) kBins, 0.0f); }
        for (auto& s : spec2) { s.re.assign ((size_t) kBins2, 0.0f); s.im.assign ((size_t) kBins2, 0.0f); }
        dispIdx.assign ((size_t) kBins, -1);
        dispIdx2.assign ((size_t) kBins2, -1);
        peaks.reserve ((size_t) kBins);
        for (int j = 1; j < kBins; ++j)
        {
            sOut[(size_t) j] = (float) spiral::sOfHz (j * hostSr / kN);
            const int d = (int) (sOut[(size_t) j] * kDisplayBins / spiral::kOctaves);
            dispIdx[(size_t) j] = (d >= 0 && d < kDisplayBins) ? d : -1;
        }
        for (int j = 1; j < kBins2; ++j)
        {
            sOut2[(size_t) j] = (float) spiral::sOfHz (j * hostSr / kN2);
            const int d = (int) (sOut2[(size_t) j] * kDisplayBins / spiral::kOctaves);
            dispIdx2[(size_t) j] = (d >= 0 && d < kDisplayBins) ? d : -1;
        }
        sOut[0] = sOut2[0] = -1.0f;
        // STRETCH's own smoothing: time constant 0.02 + 2.5 c^2 s for cloudiness c = 0.8 * stretch (v0.1's values)
        for (int i = 0; i < 256; ++i)
        {
            const float c = (float) i / 255.0f, tau = 0.02f + 2.5f * c * c;
            smCoef[(size_t) i] = 1.0f - std::exp (-hopSec / tau);
        }
        dispAcc.fill (0.0f);
        dispCount = 0;
        sinceDisplay = 0;
        smoothed = target;
        toneSm.fill (0.0f);
        stretchSm.fill (0.0f);
        bendTab.fill (0.0f);
        wgainTab.fill (0.0f);
        bendActive = false;
        sinceTables = 0;
        rebuildTables (0.0f, true);
        allNotesOff (true);
        mapSourceBins();
    }

    /// Audio thread only (the processor hands analyses over safely). Stops all voices.
    std::shared_ptr<const Analysis> swapAnalysis (std::shared_ptr<const Analysis> a)
    {
        std::swap (analysis, a);
        allNotesOff (true);
        mapSourceBins();
        return a; // the previous one: the caller frees it off the audio thread
    }
    const Analysis* getAnalysis() const { return analysis.get(); }

    void setCanvas (const Canvas* c) { canvas = c; }
    void setParams (const Params& p) { target = p; }
    /// Scrub: 0..1 = a hand holds the playheads at this point of the sample; < 0 = let go.
    void setScrub (float pos01) { scrubAt = pos01; }
    /// The editor calls this while it is open; the display spectrum is only computed then.
    void requestDisplay() { displayRequests.store (40, std::memory_order_relaxed); }

    void noteOn (int note, float velocity)
    {
        if (analysis == nullptr || analysis->frames < 2) return;
        Voice* v = nullptr;
        for (auto& x : voices) if (! x.active) { v = &x; break; }
        if (v == nullptr) // steal: the quietest releasing voice, else the oldest
        {
            for (auto& x : voices) if (x.releasing && (v == nullptr || x.env < v->env)) v = &x;
            if (v == nullptr) for (auto& x : voices) if (v == nullptr || x.age < v->age) v = &x;
        }
        // where the note starts: START as it is set now (not the glided value, which may still be on its way)
        Params atStart = smoothed;
        atStart.start = target.start;
        atStart.end = target.end;
        v->start (note, velocity, ++ageCounter, target.tune, regionOf (atStart).rs);
    }
    void noteOff (int note)
    {
        for (auto& v : voices) if (v.active && v.note == note && ! v.releasing) v.releasing = true;
    }
    void allNotesOff (bool hard = false)
    {
        for (auto& v : voices)
        {
            if (hard) v.active = false;
            else v.releasing = true;
        }
    }
    int activeVoices() const { int n = 0; for (auto& v : voices) n += v.active ? 1 : 0; return n; }
    int latency() const { return kN / 2; }

    /// Renders n samples into out[0..numCh-1] (overwrites).
    void process (float* const* out, int numCh, int n)
    {
        for (int c = 0; c < numCh; ++c) std::fill (out[c], out[c] + n, 0.0f);
        updateShared (n);
        if (analysis != nullptr)
            for (auto& v : voices)
            {
                if (! v.active) continue;
                int done = 0;
                while (done < n && v.active)
                {
                    if (v.olaPos >= kH) synthFrame (v);
                    if (! v.active) break;
                    const int take = std::min (n - done, kH - v.olaPos);
                    for (int c = 0; c < numCh; ++c)
                    {
                        const int vc = std::min (c, 1);
                        const float* src = v.ola[(size_t) vc].data() + v.olaPos;
                        float* d = out[c] + done;
                        for (int i = 0; i < take; ++i) d[i] += src[i];
                        if (v.cloudLive)
                        {
                            const float* src2 = v.ola2[(size_t) vc].data() + v.olaPos;
                            for (int i = 0; i < take; ++i) d[i] += src2[i];
                        }
                    }
                    v.olaPos += take;
                    done += take;
                }
            }
        // Display: publish ~every kH samples, only while the editor asks for it.
        sinceDisplay += n;
        if (sinceDisplay >= kH)
        {
            sinceDisplay = 0;
            if (wantDisplay)
            {
                const float norm = dispCount > 0 ? 1.0f / (float) dispCount : 0.0f;
                for (int d = 0; d < kDisplayBins; ++d)
                    display[(size_t) d].store (std::sqrt (dispAcc[(size_t) d] * norm) / (kN / 4.0f), std::memory_order_relaxed);
            }
            dispAcc.fill (0.0f);
            dispCount = 0;
            const int req = displayRequests.load (std::memory_order_relaxed);
            wantDisplay = req > 0;
            if (req > 0) displayRequests.store (req - 1, std::memory_order_relaxed);
        }
        const double F = totalFrames();
        for (int i = 0; i < kVoices; ++i)
        {
            const auto& v = voices[(size_t) i];
            playhead[(size_t) i].store (v.active && ! v.dying ? (float) (v.p / F) : -1.0f, std::memory_order_relaxed);
        }
    }

    // ---- for the editor (relaxed atomics) ----
    std::array<std::atomic<float>, kDisplayBins> display; // output spectrum on the spiral, linear (1 = full-scale sine)
    std::array<std::atomic<float>, kVoices> playhead;     // 0..1 position in the whole sample, -1 = voice off
    std::array<std::atomic<float>, kWells> wellDrawX, wellDrawY; // where the wells are now (DRIFT moves them)

private:
    struct Voice
    {
        bool active = false, releasing = false, fresh = true, lagActive = false, lagOn = false;
        bool clearOn = false, cloudLive = false, dying = false;
        int note = 60, olaPos = kH, cloudHop = 0, cloudQuiet = 0, drain = 0;
        float vel = 1.0f, env = 1.0f, rate = 1.0f, semis = 0.0f, maxLag = 0.0f;
        double p = 0.0;
        uint64_t age = 0;
        uint32_t rng = 1;
        std::array<std::vector<uint32_t>, 2> phase;
        std::array<std::vector<float>, 2> magSm, ola, ola2;
        std::vector<float> lag;
        std::array<float, kDisplayBins> cloudDisp {};

        void allocate()
        {
            for (int c = 0; c < 2; ++c)
            {
                phase[(size_t) c].assign ((size_t) kBins, 0u);
                magSm[(size_t) c].assign ((size_t) kBins, 0.0f);
                ola[(size_t) c].assign ((size_t) kN, 0.0f);
                ola2[(size_t) c].assign ((size_t) kN2, 0.0f);
            }
            lag.assign ((size_t) kBins, 0.0f);
            active = false;
        }
        void start (int n, float v, uint64_t a, float tune, double startPos)
        {
            active = true;
            releasing = dying = false;
            fresh = true;
            clearOn = cloudLive = false;
            cloudHop = cloudQuiet = drain = 0;
            note = n;
            vel = v;
            env = 1.0f;
            p = startPos;
            age = a;
            rng = 0x9e3779b9u * (uint32_t) (a + 1);
            semis = (float) (n - 60) + tune;
            olaPos = kH;
            for (auto& o : ola) std::fill (o.begin(), o.end(), 0.0f);
            for (auto& o : ola2) std::fill (o.begin(), o.end(), 0.0f);
            std::fill (lag.begin(), lag.end(), 0.0f);
            lagActive = lagOn = false;
            maxLag = 0.0f;
            cloudDisp.fill (0.0f);
        }
        uint32_t rndU()
        {
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            return rng;
        }
        float rnd() { return (float) (int32_t) rndU() / 2147483648.0f; } // -1..1
    };

    /// The played region in analysis frames. reEnd = where a one-shot finally stops: END, or with END at 100 % the
    /// very last frame (the sample's tail).
    struct Region
    {
        double rs = 0, re = 1, len = 1, reEnd = 1;
    };
    struct Loc
    {
        int f0 = 0, f1 = 0;
        float fr = 0.0f, w = 0.0f; // w: 1 = inside, fading to 0 just after the end of a one-shot
    };

    double totalFrames() const
    {
        return analysis != nullptr ? std::max (1.0, (double) analysis->lengthSamples / kH) : 1.0;
    }
    Region region() const { return regionOf (smoothed); }
    Region regionOf (const Params& P) const
    {
        Region r;
        const double F = totalFrames();
        double a = std::clamp ((double) P.start, 0.0, 1.0) * F, b = std::clamp ((double) P.end, 0.0, 1.0) * F;
        if (b < a) std::swap (a, b);
        const double minLen = std::min (2.0, F);
        if (b - a < minLen) { b = std::min (F, a + minLen); a = std::max (0.0, b - minLen); }
        r.rs = a;
        r.re = b;
        r.len = std::max (1.0e-6, b - a);
        r.reEnd = (P.end >= 0.999f && analysis != nullptr) ? (double) (analysis->frames - 1) : b;
        return r;
    }
    /// Wraps (loop) or clamps (one-shot) a read position q (in clear frames). Returns the weight (0 = past the end).
    static float place (double& q, const Region& R, bool loop)
    {
        if (loop)
        {
            if (q < R.rs || q >= R.re) q = R.rs + (q - R.rs) - R.len * std::floor ((q - R.rs) / R.len);
            return 1.0f;
        }
        if (q < R.rs) q = R.rs;
        if (q > R.reEnd + 1.0) return 0.0f;
        return (float) std::min (1.0, R.reEnd + 1.0 - q);
    }
    /// Clear-layer frames around read position q.
    static Loc locate (double q, const Region& R, bool loop, int frames)
    {
        Loc L;
        L.w = place (q, R, loop);
        if (L.w <= 0.0f) return L;
        L.f0 = (int) q;
        L.fr = (float) (q - L.f0);
        L.f1 = L.f0 + 1;
        if (loop && (double) L.f1 > R.re) L.f1 = (int) (R.rs + ((double) L.f1 - R.re)); // across the loop seam
        L.f0 = std::clamp (L.f0, 0, frames - 1);
        L.f1 = std::clamp (L.f1, 0, frames - 1);
        return L;
    }
    /// Cloud-layer frames (each spans 4 clear frames) around read position q (in clear frames).
    static Loc locate2 (double q, const Region& R, bool loop, int frames2)
    {
        Loc L;
        L.w = place (q, R, loop);
        if (L.w <= 0.0f) return L;
        const double q2 = q / 4.0;
        L.f0 = (int) q2;
        L.fr = (float) (q2 - L.f0);
        L.f1 = L.f0 + 1;
        if (loop && (double) L.f1 * 4.0 > R.re) L.f1 = (int) ((R.rs + ((double) L.f1 * 4.0 - R.re)) / 4.0);
        L.f0 = std::clamp (L.f0, 0, frames2 - 1);
        L.f1 = std::clamp (L.f1, 0, frames2 - 1);
        return L;
    }

    void mapSourceBins()
    {
        if (analysis == nullptr || sSrc.empty()) return;
        for (int k = 1; k < kBins; ++k) sSrc[(size_t) k] = (float) spiral::sOfHz (k * analysis->sampleRate / kN);
        for (int k = 1; k < kBins2; ++k) sSrc2[(size_t) k] = (float) spiral::sOfHz (k * analysis->sampleRate / kN2);
        sSrc[0] = sSrc2[0] = -1.0f;
    }

    // Per host block: glide the cheap scalars and the wells; once per kH samples: the tables.
    void updateShared (int n)
    {
        const float a = 1.0f - std::exp (-(float) n / (0.08f * (float) hostSr));
        auto glide = [a] (float& v, float to) { v += (to - v) * a; if (std::abs (to - v) < 1.0e-5f) v = to; };
        smoothed.speed = target.speed;
        glide (smoothed.curveDepth, target.curveDepth);
        glide (smoothed.cloud, target.cloud);
        smoothed.tune = target.tune;
        glide (smoothed.paintDepth, target.paintDepth);
        smoothed.release = target.release;
        smoothed.loop = target.loop;
        if (activeVoices() == 0) { smoothed.start = target.start; smoothed.end = target.end; } // nothing to glide for
        glide (smoothed.start, target.start);
        glide (smoothed.end, target.end);
        glide (smoothed.drift, target.drift);
        for (int w = 0; w < kWells; ++w)
        {
            auto& s = smoothed.wells[(size_t) w];
            const auto& t = target.wells[(size_t) w];
            glide (s.x, t.x); glide (s.y, t.y); glide (s.force, t.force); glide (s.size, t.size);
        }
        scrubbing = scrubAt >= 0.0f;
        sinceTables += n;
        if (sinceTables >= kH)
        {
            rebuildTables ((float) sinceTables, false);
            sinceTables = 0;
        }
    }

    void rebuildTables (float elapsed, bool snap)
    {
        const float aPaint = snap ? 1.0f : 1.0f - std::exp (-elapsed / (0.08f * (float) hostSr));
        const float aBend = snap ? 1.0f : 1.0f - std::exp (-elapsed / (0.25f * (float) hostSr));
        driftClock += elapsed / hostSr;

        // 1. The wells as they sound now: DRIFT sways each one around where you put it (up to +-1 semitone around
        //    the circle, a little in and out), each at its own slow rate.
        std::array<spiral::Well, kWells> wd = smoothed.wells;
        bool wellsOn = false;
        for (int w = 0; w < kWells; ++w)
        {
            auto& W = wd[(size_t) w];
            if (smoothed.drift > 1.0e-4f)
            {
                const double t = driftClock, fw = (double) w;
                const float ang = smoothed.drift * (spiral::kTwoPi / 12.0f)
                                  * (float) (0.75 * std::sin (6.2832 * 0.045 * (1.0 + 0.37 * fw) * t + 1.7 * fw)
                                             + 0.25 * std::sin (6.2832 * 0.13 * (1.0 + 0.23 * fw) * t + 0.6 + 2.3 * fw));
                const float rad = 1.0f + 0.06f * smoothed.drift * (float) std::sin (6.2832 * 0.07 * (1.0 + 0.29 * fw) * t + 0.9 * fw);
                const float c = std::cos (ang), s = std::sin (ang);
                const float x = W.x * c + W.y * s, y = W.y * c - W.x * s; // clockwise = up in pitch
                W.x = x * rad;
                W.y = y * rad;
            }
            wellDrawX[(size_t) w].store (W.x, std::memory_order_relaxed);
            wellDrawY[(size_t) w].store (W.y, std::memory_order_relaxed);
            wellsOn = wellsOn || std::abs (W.force) > 1.0e-4f;
        }

        // 2. Bend + gain per spiral cell. The bend glides slowly (~0.25 s): notes fall into a new well instead of
        //    jumping.
        if (wellsOn || bendActive)
        {
            bendActive = false;
            for (int c = 0; c < spiral::kCells; ++c)
            {
                const auto e = wellsOn ? spiral::wellEffect (wd, spiral::cellS (c)) : spiral::WellEffect {};
                float& b = bendTab[(size_t) c];
                float& g = wgainTab[(size_t) c];
                b += (e.shift - b) * aBend;
                g += ((e.gain - 1.0f) - g) * aPaint;
                if (std::abs (b) < 1.0e-6f && ! (std::abs (e.shift) > 0.0f)) b = 0.0f;
                if (std::abs (g) < 1.0e-6f && ! (std::abs (e.gain - 1.0f) > 0.0f)) g = 0.0f;
                bendActive = bendActive || std::abs (b) > 0.0f || std::abs (g) > 0.0f;
            }
        }
        anyBend = bendActive;

        // 3. Paint.
        anyStretch = false;
        bool anyTone = false;
        if (canvas != nullptr)
            for (int c = 0; c < spiral::kCells; ++c)
            {
                auto glideTo = [aPaint] (float& v, float to) { v += (to - v) * aPaint; if (std::abs (to - v) < 1.0e-5f) v = to; };
                glideTo (toneSm[(size_t) c], canvas->tone[(size_t) c].load (std::memory_order_relaxed));
                glideTo (stretchSm[(size_t) c], canvas->stretch[(size_t) c].load (std::memory_order_relaxed));
                anyStretch = anyStretch || stretchSm[(size_t) c] > 1.0e-4f;
                anyTone = anyTone || std::abs (toneSm[(size_t) c]) > 0.0f;
            }

        // 4. Gain per output bin (clear layer now, cloud layer lazily when a cloud frame needs it).
        const float depth = smoothed.paintDepth;
        gainOut[0] = 1.0f;
        excOut[0] = 0.0f;
        if (! anyTone && ! bendActive)
        {
            std::fill (gainOut.begin(), gainOut.end(), 1.0f);
            std::fill (excOut.begin(), excOut.end(), 0.0f);
        }
        else
            for (int j = 1; j < kBins; ++j) toneAt (sOut[(size_t) j], depth, gainOut[(size_t) j], excOut[(size_t) j]);
        gain2Stale = true;
        flatGain = ! anyTone && ! bendActive;
    }

    /// Gain + shimmer amount at output pitch s: BRIGHT (+ up to +9.5 dB and an octave-up copy) / ERASE (down to
    /// silence) paint, times the wells' gain.
    void toneAt (float s, float depth, float& g, float& e) const
    {
        const float t = std::clamp (spiral::lookup (toneSm, s) * depth, -1.0f, 1.0f);
        g = (t < 0.0f ? (1.0f + t) * (1.0f + t) : 1.0f + 2.0f * t) * (1.0f + spiral::lookup (wgainTab, s));
        e = t > 0.0f ? 0.6f * t : 0.0f;
    }
    void ensureGain2()
    {
        if (! gain2Stale) return;
        gain2Stale = false;
        if (flatGain)
        {
            std::fill (gainOut2.begin(), gainOut2.end(), 1.0f);
            std::fill (excOut2.begin(), excOut2.end(), 0.0f);
            return;
        }
        for (int j = 1; j < kBins2; ++j) toneAt (sOut2[(size_t) j], smoothed.paintDepth, gainOut2[(size_t) j], excOut2[(size_t) j]);
    }

    // ---- one hop of one voice ------------------------------------------------------------------------------
    void synthFrame (Voice& v)
    {
        // shift the overlap-add buffers by one hop
        for (auto& o : v.ola)
        {
            std::copy (o.begin() + kH, o.end(), o.begin());
            std::fill (o.end() - kH, o.end(), 0.0f);
        }
        if (v.cloudLive)
            for (auto& o : v.ola2)
            {
                std::copy (o.begin() + kH, o.end(), o.begin());
                std::fill (o.end() - kH, o.end(), 0.0f);
            }
        v.olaPos = 0;
        if (v.dying) // the note has faded: let the cloud frames already in flight play out, then stop
        {
            if (--v.drain <= 0) v.active = false;
            return;
        }

        cur = region();
        const bool reset = advance (v);
        if (! v.active || v.dying) return;
        const float gain = v.env * (0.3f + 0.7f * v.vel);
        const float c = std::clamp (smoothed.cloud, 0.0f, 1.0f);
        const float clearG = std::cos (c * 1.5707963f), cloudG = std::sin (c * 1.5707963f);

        if (clearG > 1.0e-3f)
        {
            renderClear (v, reset || ! v.clearOn, gain * clearG);
            v.clearOn = true;
        }
        else
            v.clearOn = false;

        if (cloudG > 1.0e-3f)
        {
            if (! v.cloudLive)
            {
                // pre-fill: the frames that would already be overlapping now, so the cloud is there at once
                v.cloudLive = true;
                for (auto& o : v.ola2) std::fill (o.begin(), o.end(), 0.0f);
                v.cloudDisp.fill (0.0f);
                for (int i = 3; i >= 0; --i) renderCloudFrame (v, kN2 / 2 - i * kH2, gain * cloudG);
                v.cloudHop = 0;
            }
            else if (++v.cloudHop >= kH2 / kH)
            {
                v.cloudHop = 0;
                renderCloudFrame (v, kN2 / 2, gain * cloudG);
            }
            v.cloudQuiet = 0;
        }
        else if (v.cloudLive && ++v.cloudHop >= kH2 / kH)
        {
            v.cloudHop = 0;
            v.cloudDisp.fill (0.0f);
            if (++v.cloudQuiet > kN2 / kH2) v.cloudLive = false; // nothing left in flight
        }
        if (wantDisplay)
        {
            if (v.cloudLive)
                for (int d = 0; d < kDisplayBins; ++d) dispAcc[(size_t) d] += v.cloudDisp[(size_t) d];
            ++dispCount;
        }
        v.fresh = false;
    }

    /// Moves a voice one hop on: position (speed, curve, region, scrub), pitch, per-bin lag, release.
    /// Returns true when the clear layer's phases should restart from the analysed ones (note start, transient).
    bool advance (Voice& v)
    {
        const Analysis& A = *analysis;
        const double F = totalFrames();
        const bool loop = smoothed.loop;
        const double srRatio = A.sampleRate / hostSr;
        bool reset = v.fresh;
        if (! v.fresh)
        {
            if (scrubbing)
            {
                // a hand holds the playhead: glide towards it (time moves, pitch stays: it's a phase vocoder)
                const double to = std::clamp ((double) scrubAt * F, cur.rs, cur.re);
                const double step = std::clamp ((to - v.p) * 0.45, -12.0, 12.0);
                v.p += step;
                v.rate = (float) step;
            }
            else
            {
                const double before = v.p;
                v.p += v.rate;
                // transients crossed since the last frame -> phase reset (only while the clear layer is clear)
                if (smoothed.cloud < 0.5f && v.rate > 0.0f)
                    for (int i = (int) std::floor (before) + 1, last = (int) std::floor (v.p), n = 0; i <= last && n < 8; ++i, ++n)
                    {
                        double qi = (double) i;
                        if (place (qi, cur, loop) <= 0.0f) break;
                        const int idx = (int) qi;
                        if (idx >= 0 && idx < A.frames && A.onset[(size_t) idx] != 0) reset = true;
                    }
                if (loop) place (v.p, cur, true);
                else
                {
                    if (v.p < cur.rs) v.p = cur.rs;
                    if (v.p - v.maxLag > cur.reEnd + 2.0 && ! v.releasing) v.releasing = true; // the slowest band ended too
                }
            }
        }
        if (! scrubbing || v.fresh)
        {
            const float curveMul = canvas != nullptr ? std::exp2 (smoothed.curveDepth * canvas->curveAt ((float) (v.p / F))) : 1.0f;
            const float rateTarget = (float) (smoothed.speed * curveMul * srRatio);
            v.rate = v.fresh ? rateTarget : v.rate + (rateTarget - v.rate) * 0.35f;
        }
        const float semisTarget = (float) (v.note - 60) + smoothed.tune;
        v.semis = v.fresh ? semisTarget : v.semis + (semisTarget - v.semis) * 0.45f;

        // per-bin lag (STRETCH paint)
        v.lagOn = anyStretch || v.lagActive;
        v.lagActive = false;
        v.maxLag = 0.0f;
        if (v.lagOn)
        {
            constexpr float kReturn = 1.5f; // 1/s: how fast an un-painted band springs back
            const float r = std::abs (v.rate);
            const float sTrans = v.semis / 12.0f;
            for (int k = 1; k < kBins; ++k)
            {
                const float s = std::clamp (spiral::lookup (stretchSm, sSrc[(size_t) k] + sTrans) * smoothed.paintDepth, 0.0f, 1.0f);
                st[(size_t) k] = s;
                float& lag = v.lag[(size_t) k];
                const float back = std::min (lag * (1.0f - s) * kReturn * hopSec, 6.0f * r + 0.5f);
                lag = std::max (0.0f, lag + r * s - back);
                if (loop && lag > (float) cur.len) lag -= (float) cur.len;
                if (lag > 1.0e-3f) v.lagActive = true;
                if (s > 0.05f) v.maxLag = std::max (v.maxLag, lag);
            }
            st[0] = 0.0f;
        }

        // release
        if (v.releasing)
        {
            v.env *= std::exp (std::log (1.0e-3f) * hopSec / std::max (0.01f, smoothed.release));
            if (v.env < 1.0e-5f)
            {
                if (v.cloudLive) { v.dying = true; v.drain = kN2 / kH; }
                else v.active = false;
            }
        }
        return reset;
    }

    // ---- the clear layer ----------------------------------------------------------------------------------
    void renderClear (Voice& v, bool reset, float gain)
    {
        const Analysis& A = *analysis;
        const bool loop = smoothed.loop;
        const double srRatio = A.sampleRate / hostSr;
        const float transpose = std::exp2 (v.semis / 12.0f), sTrans = v.semis / 12.0f;
        const bool useLag = v.lagOn;
        const bool freshMag = v.fresh || reset;
        // A mono sample with no stretch randomness sounds the same on both sides: render once, copy.
        const int nch = (A.channels > 1 || useLag) ? 2 : 1;
        const Loc L0 = locate (v.p, cur, loop, A.frames);

        for (int ch = 0; ch < nch; ++ch)
        {
            const int sc = std::min (ch, A.channels - 1);
            auto& ph = v.phase[(size_t) ch];
            auto& msm = v.magSm[(size_t) ch];

            // ---- 1. read magnitudes, phases, true frequencies ------------------------------------------------
            auto readBin = [&] (int k, const Loc& L)
            {
                if (L.w <= 0.0f) { mm[(size_t) k] = 0.0f; an[(size_t) k] = 0; dv[(size_t) k] = 0.0f; return; }
                const float m0 = A.mag[A.at (sc, L.f0) + (size_t) k], m1 = A.mag[A.at (sc, L.f1) + (size_t) k];
                float m = (m0 + (m1 - m0) * L.fr) * L.w;
                const int fn = L.fr < 0.5f ? L.f0 : L.f1; // nearest frame: phase + true frequency from there
                const int fa = fn == 0 ? std::min (1, A.frames - 1) : fn, fb = fa == 0 ? 0 : fa - 1;
                an[(size_t) k] = A.phase[A.at (sc, fn) + (size_t) k];
                dv[(size_t) k] = fa == fb ? 0.0f : trueBinOffset (&A.phase[A.at (sc, fa)], &A.phase[A.at (sc, fb)], k);
                mm[(size_t) k] = m;
            };
            if (useLag)
            {
                for (int k = 0; k < kBins; ++k)
                {
                    readBin (k, locate (v.p - (double) v.lag[(size_t) k], cur, loop, A.frames));
                    // STRETCH's washed texture: magnitudes smoothed over time, partly random phases (below)
                    const float c = 0.8f * st[(size_t) k];
                    cl[(size_t) k] = c;
                    float& sm = msm[(size_t) k];
                    if (c > 1.0e-3f && ! freshMag)
                    {
                        sm += (mm[(size_t) k] - sm) * smCoef[(size_t) std::min (255, (int) (c * 255.0f + 0.5f))];
                        mm[(size_t) k] = sm;
                    }
                    else
                        sm = mm[(size_t) k];
                }
            }
            else if (L0.w > 0.0f)
            {
                // fast path: every bin reads the same two frames
                const float* M0 = &A.mag[A.at (sc, L0.f0)];
                const float* M1 = &A.mag[A.at (sc, L0.f1)];
                const int fn = L0.fr < 0.5f ? L0.f0 : L0.f1;
                const int fa = fn == 0 ? std::min (1, A.frames - 1) : fn, fb = fa == 0 ? 0 : fa - 1;
                const uint16_t* P = &A.phase[A.at (sc, fn)];
                const uint16_t* Pa = &A.phase[A.at (sc, fa)];
                const uint16_t* Pb = &A.phase[A.at (sc, fb)];
                const float fr = L0.fr, w = L0.w;
                for (int k = 0; k < kBins; ++k)
                {
                    mm[(size_t) k] = (M0[k] + (M1[k] - M0[k]) * fr) * w;
                    an[(size_t) k] = P[k];
                    dv[(size_t) k] = fa == fb ? 0.0f : trueBinOffset (Pa, Pb, k);
                }
            }
            else
            {
                std::fill (mm.begin(), mm.begin() + kBins, 0.0f);
                std::fill (dv.begin(), dv.end(), 0.0f);
            }
            if (! useLag) std::fill (cl.begin(), cl.begin() + kBins, 0.0f);
            if (reset)
                for (int k = 0; k < kBins; ++k) ph[(size_t) k] = (uint32_t) an[(size_t) k] << 16;

            // ---- 2. peaks (+ how tonal each one is, for the wells) -------------------------------------------
            peaks.clear();
            float maxM = 0.0f;
            for (int k = 0; k < kBins; ++k) maxM = std::max (maxM, mm[(size_t) k]);
            const float floorM = maxM * 1.0e-5f + 1.0e-9f;
            for (int k = 2; k < kBins - 2; ++k)
            {
                const float m = mm[(size_t) k];
                if (m > floorM && m > mm[(size_t) k - 1] && m >= mm[(size_t) k + 1] && m > mm[(size_t) k - 2] && m >= mm[(size_t) k + 2])
                    peaks.push_back (k);
            }
            if (anyBend)
            {
                pre[0] = 0.0f;
                for (int k = 0; k < kBins; ++k) pre[(size_t) k + 1] = pre[(size_t) k] + mm[(size_t) k];
            }

            // ---- 3. phases + pitch, per peak region ----------------------------------------------------------
            std::fill (outRe.begin(), outRe.begin() + kBins, 0.0f);
            std::fill (outIm.begin(), outIm.begin() + kBins, 0.0f);
            for (size_t pi_ = 0; pi_ < peaks.size(); ++pi_)
            {
                const int kp = peaks[pi_];
                const int lo = pi_ == 0 ? 0 : (peaks[pi_ - 1] + kp + 1) / 2;
                const int hi = pi_ + 1 == peaks.size() ? kBins : (kp + peaks[pi_ + 1] + 1) / 2;
                const float truePeak = (float) kp + dv[(size_t) kp];
                float R = transpose * (float) srRatio;
                if (anyBend)
                {
                    const float sPeakOut = (float) spiral::sOfHz (truePeak * A.sampleRate / kN) + sTrans;
                    float bend = spiral::lookup (bendTab, sPeakOut);
                    if (std::abs (bend) > 0.0f)
                    {
                        // tonality: how far the peak stands out of its +-8 bin neighbourhood. A clean sine is
                        // ~18 dB over that mean, noise peaks ~6-9 dB: bend sines fully, leave noise alone.
                        const int a0 = std::max (0, kp - 8), a1 = std::min (kBins, kp + 9);
                        const float mean = (pre[(size_t) a1] - pre[(size_t) a0]) / (float) (a1 - a0);
                        const float ratioDb = 20.0f * std::log10 (mm[(size_t) kp] / std::max (mean, 1.0e-12f));
                        bend *= std::clamp ((ratioDb - 9.0f) / 6.0f, 0.0f, 1.0f);
                        R *= std::exp2 (bend);
                    }
                }
                const int delta = (int) std::lround (truePeak * (R - 1.0f));
                if (! reset)
                {
                    const double scale = (double) R * 1073741824.0; // (k + dev) / 4 turn per hop, * R; 2^32 = turn
                    for (int k = lo; k < hi; ++k)
                        ph[(size_t) k] += (uint32_t) (int64_t) (((double) k + (double) dv[(size_t) k]) * scale);
                }
                const uint32_t base = ph[(size_t) kp];
                const uint16_t anP = an[(size_t) kp];
                for (int k = lo; k < hi; ++k)
                {
                    const int j = k + delta;
                    if (j < 0 || j >= kBins) continue;
                    uint32_t ang = base + ((uint32_t) (uint16_t) (an[(size_t) k] - anP) << 16);
                    if (cl[(size_t) k] > 1.0e-3f) ang += (uint32_t) (int32_t) (cl[(size_t) k] * v.rnd() * 2147483000.0f);
                    const uint32_t idx = (ang + 0x8000u) >> 16;
                    const float m = mm[(size_t) k];
                    outRe[(size_t) j] += m * cosT[idx];
                    outIm[(size_t) j] += m * cosT[(idx - 16384u) & 0xffffu];
                }
            }

            // ---- 4. gain per output pitch (paint, wells), shimmer ------------------------------------------
            auto& S = spec[(size_t) ch];
            std::fill (S.re.begin(), S.re.end(), 0.0f);
            std::fill (S.im.begin(), S.im.end(), 0.0f);
            for (int j = 0; j < kBins; ++j)
            {
                const float g = gainOut[(size_t) j] * gain;
                const float re = outRe[(size_t) j] * g, im = outIm[(size_t) j] * g;
                S.re[(size_t) j] += re;
                S.im[(size_t) j] += im;
                const float e = excOut[(size_t) j];
                if (e > 1.0e-4f && j > 0 && 2 * j < kBins - 1)
                {
                    const float mag = std::sqrt (re * re + im * im);
                    if (mag > 1.0e-12f) // z^2 / |z|: same size, twice the phase = an octave up
                    {
                        S.re[(size_t) (2 * j)] += e * (re * re - im * im) / mag;
                        S.im[(size_t) (2 * j)] += e * (2.0f * re * im) / mag;
                    }
                }
            }
            S.im[0] = 0.0f;
            S.im[(size_t) kBins - 1] = 0.0f;
            if (wantDisplay)
                for (int j = 1; j < kBins - 1; ++j)
                    if (const int d = dispIdx[(size_t) j]; d >= 0)
                        dispAcc[(size_t) d] += (S.re[(size_t) j] * S.re[(size_t) j] + S.im[(size_t) j] * S.im[(size_t) j]) * (nch == 1 ? 2.0f : 1.0f);
        }
        if (nch == 1)
        {
            spec[1].re = spec[0].re;
            spec[1].im = spec[0].im;
            std::copy (v.phase[0].begin(), v.phase[0].end(), v.phase[1].begin());
        }

        // ---- 5. both channels in one inverse FFT, window, overlap-add ----------------------------------------
        packStereo (spec[0], spec[1], ifft);
        ifft.run();
        const float* yl = ifft.real();
        const float* yr = ifft.imag();
        const auto& win = hann();
        // Hann analysis x Hann synthesis at 4x overlap sums to 1.5; the inverse FFT is not scaled by 1/kN
        constexpr float olaScale = 2.0f / 3.0f / (float) kN;
        float* o0 = v.ola[0].data();
        float* o1 = v.ola[1].data();
        for (int i = 0; i < kN; ++i)
        {
            const float w = win[(size_t) i] * olaScale;
            o0[i] += yl[i] * w;
            o1[i] += yr[i] * w;
        }
    }

    struct Spectrum
    {
        std::vector<float> re, im;
    };
    /// Two real signals' spectra (bins 0..n/2) -> one complex spectrum whose inverse FFT is left + i * right.
    /// (Bins 0 and n/2 must be real in both: the callers zero their imaginary parts.)
    static void packStereo (const Spectrum& L, const Spectrum& R, InverseFft& f)
    {
        const int n = f.size(), half = n / 2;
        for (int j = 0; j <= half; ++j)
            f.put (j, L.re[(size_t) j] - R.im[(size_t) j], L.im[(size_t) j] + R.re[(size_t) j]);
        for (int j = half + 1; j < n; ++j)
        {
            const int m = n - j;
            f.put (j, L.re[(size_t) m] + R.im[(size_t) m], R.re[(size_t) m] - L.im[(size_t) m]);
        }
    }

    // ---- the cloud layer ----------------------------------------------------------------------------------
    /// One Paulstretch frame, centred at output offset T (samples from the voice's current hop start).
    void renderCloudFrame (Voice& v, int T, float gain)
    {
        const Analysis& A = *analysis;
        if (A.frames2 < 1) return;
        ensureGain2();
        const bool loop = smoothed.loop;
        const double srRatio = A.sampleRate / hostSr;
        const float sTrans = v.semis / 12.0f;
        const float Rbase = std::exp2 (sTrans) * (float) srRatio;
        // the sample position under this frame's centre (the clear layer's frame is centred at kN / 2)
        const double q = v.p + (double) v.rate * (double) (T - kN / 2) / (double) kH;
        const bool move = anyBend || std::abs (Rbase - 1.0f) > 1.0e-6f;
        if (move)
            for (int k = 1; k < kBins2; ++k)
            {
                const float b = anyBend ? spiral::lookup (bendTab, sSrc2[(size_t) k] + sTrans) : 0.0f;
                rr[(size_t) k] = std::abs (b) > 0.0f ? Rbase * std::exp2 (b) : Rbase;
            }
        const bool useLag = v.lagOn;
        const Loc L0 = locate2 (q, cur, loop, A.frames2);
        v.cloudDisp.fill (0.0f);

        for (int ch = 0; ch < 2; ++ch)
        {
            const int sc = std::min (ch, A.channels - 1);
            // Magnitudes -> power at the output bins. A mono sample reads once; the two sides still get their own
            // random phases (a wide cloud).
            if (ch == 0 || A.channels > 1)
            {
                std::fill (pw.begin(), pw.end(), 0.0f);
                for (int k = 1; k < kBins2 - 1; ++k)
                {
                    const Loc L = useLag ? locate2 (q - (double) v.lag[(size_t) (k >> 2)], cur, loop, A.frames2) : L0;
                    if (L.w <= 0.0f) continue;
                    const uint16_t c0 = A.cmag[A.at2 (sc, L.f0) + (size_t) k], c1 = A.cmag[A.at2 (sc, L.f1) + (size_t) k];
                    if ((c0 | c1) == 0) continue;
                    const float m = (logT[c0] + (logT[c1] - logT[c0]) * L.fr) * L.w;
                    const float p2 = m * m;
                    if (! move) { pw[(size_t) k] += p2; continue; }
                    const float y = (float) k * rr[(size_t) k];
                    const int i = (int) y;
                    if (i >= kBins2 - 1) continue;
                    const float f = y - (float) i;
                    pw[(size_t) i] += p2 * (1.0f - f);
                    pw[(size_t) i + 1] += p2 * f;
                }
                // gain per output pitch + shimmer (an octave-up copy of the power)
                std::fill (ex.begin(), ex.end(), 0.0f);
                for (int j = 1; j < kBins2 - 1; ++j)
                {
                    const float a = std::sqrt (pw[(size_t) j]) * gainOut2[(size_t) j];
                    cmagOut[(size_t) j] = a;
                    const float e = excOut2[(size_t) j];
                    if (e > 1.0e-4f && 2 * j < kBins2 - 1) ex[(size_t) (2 * j)] += e * e * a * a;
                }
                if (! flatGain)
                    for (int j = 1; j < kBins2 - 1; ++j)
                        if (ex[(size_t) j] > 0.0f) cmagOut[(size_t) j] = std::sqrt (cmagOut[(size_t) j] * cmagOut[(size_t) j] + ex[(size_t) j]);
            }
            auto& S = spec2[(size_t) ch];
            std::fill (S.re.begin(), S.re.end(), 0.0f);
            std::fill (S.im.begin(), S.im.end(), 0.0f);
            for (int j = 1; j < kBins2 - 1; ++j)
            {
                const float a = cmagOut[(size_t) j] * gain;
                if (a <= 0.0f) continue;
                const uint32_t idx = v.rndU() >> 16; // a brand-new random phase
                S.re[(size_t) j] = a * cosT[idx];
                S.im[(size_t) j] = a * cosT[(idx - 16384u) & 0xffffu];
                if (wantDisplay)
                    if (const int d = dispIdx2[(size_t) j]; d >= 0) v.cloudDisp[(size_t) d] += a * a * (1.0f / 16.0f);
            }
        }

        packStereo (spec2[0], spec2[1], ifft2);
        ifft2.run();
        const float* yl = ifft2.real();
        const float* yr = ifft2.imag();
        const auto& win = hann2();
        float* o0 = v.ola2[0].data();
        float* o1 = v.ola2[1].data();
        const int off = T - kN2 / 2;
        constexpr float scale = kCloudScale / (float) kN2; // the inverse FFT is not scaled by 1/kN2
        for (int i = std::max (0, -off); i < kN2 && off + i < kN2; ++i)
        {
            const float w = win[(size_t) i] * scale;
            o0[off + i] += yl[i] * w;
            o1[off + i] += yr[i] * w;
        }
    }

    std::shared_ptr<const Analysis> analysis;
    const Canvas* canvas = nullptr;
    Params target, smoothed;
    Region cur;
    double hostSr = 48000.0, driftClock = 0.0;
    float hopSec = (float) kH / 48000.0f;
    float scrubAt = -1.0f;
    bool scrubbing = false;
    std::array<Voice, kVoices> voices;
    uint64_t ageCounter = 0;
    InverseFft ifft { kOrder }, ifft2 { kOrder2 };
    const float* cosT = nullptr;
    const float* logT = nullptr;
    std::vector<float> mm, dv, cl, st, outRe, outIm, gainOut, excOut, sOut, sSrc, pre;
    std::vector<uint16_t> an;
    std::vector<float> pw, ex, rr, gainOut2, excOut2, sOut2, sSrc2, cmagOut;
    std::array<Spectrum, 2> spec, spec2;
    std::vector<int> dispIdx, dispIdx2, peaks;
    std::array<float, spiral::kCells> toneSm {}, stretchSm {}, bendTab {}, wgainTab {};
    std::array<float, 256> smCoef {};
    bool anyBend = false, bendActive = false, anyStretch = false, gain2Stale = true, flatGain = true;
    int sinceTables = 0;
    std::array<float, kDisplayBins> dispAcc {};
    int dispCount = 0, sinceDisplay = 0;
    std::atomic<int> displayRequests { 0 };
    bool wantDisplay = false;
};
} // namespace nebula
