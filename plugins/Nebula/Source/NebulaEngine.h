#pragma once
// Nebula — the sound engine: up to 8 voices, each a phase vocoder that READS the analysed sample (Analysis.h) at
// its own moving position and resynthesises it, one FFT frame (kH = 1024 samples) at a time.
//
// Per frame and voice, in this order:
//   1. Read position. p (in analysis frames) advances by  speed * 2^(curve depth * speed curve at p) per frame
//      (the time ring's curve: e.g. 0.25x at the start rising to 2x at the end). Loop wraps; otherwise the voice
//      fades out when the sample ends. Speed 0 = frozen in place (still sounding).
//   2. STRETCH paint: every frequency bin has its own LAG behind p. A painted bin's lag grows (it moves slower
//      than the rest; 100 % = frozen while the rest moves on) and springs back when the paint goes (that band
//      then rushes forward to catch up). So stretched bands trail behind like a spectral delay / freeze.
//   3. Magnitudes: interpolated between the two frames around each bin's position; CLOUD (+ stretch paint)
//      smooths them over time (up to ~2.5 s) = the washed, stationary Paulstretch texture.
//   4. Phases (the part that decides clear vs. smeared):
//      - phase vocoder with identity phase locking (Laroche & Dolson 1999): each spectral PEAK's phase advances
//        by its true frequency; the bins around it keep their analysed offset to the peak -> tones stay clean when
//        slowed down. At speed 1 / pitch 1 this reproduces the sample exactly (tested).
//      - transients (onset frames found at load) reset the phases to the analysed ones -> drums stay punchy.
//      - CLOUD randomises phases (100 % = fully random each frame = Paulstretch's smear).
//   5. Pitch: each peak's whole region is moved by (key + TUNE) * GRAVITY WELLS (Spiral.h: wells pull pitches
//      towards their pitch class / push them away), as an integer bin shift + the exact frequency in the phase.
//   6. BRIGHT / ERASE paint: gain per OUTPUT pitch (what you see on the spiral is what changes); bright also adds
//      a soft octave-up copy (sparkle).
//   7. Inverse FFT, Hann window, overlap-add. Latency = kN / 2 samples (reported to the host).
// Everything that can change while a note sounds is smoothed (paint ~80 ms, wells ~80 ms, speed and pitch per frame).
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>
#include "Analysis.h"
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
    bool loop = true;
    std::array<spiral::Well, kWells> wells {};
};

class Engine
{
public:
    static constexpr int kVoices = 8;

    Engine()
    {
        for (auto& d : display) d.store (0.0f);
        for (auto& p : playhead) p.store (-1.0f);
    }

    void prepare (double sampleRate)
    {
        hostSr = sampleRate;
        hopSec = (float) (kH / hostSr);
        for (auto& v : voices) v.allocate();
        mm.assign ((size_t) kBins, 0.0f);
        an.assign ((size_t) kBins, 0.0f);
        dv.assign ((size_t) kBins, 0.0f);
        cl.assign ((size_t) kBins, 0.0f);
        st.assign ((size_t) kBins, 0.0f);
        outRe.assign ((size_t) kBins, 0.0f);
        outIm.assign ((size_t) kBins, 0.0f);
        fftBuf.assign ((size_t) kN * 2, 0.0f);
        gainOut.assign ((size_t) kBins, 1.0f);
        excOut.assign ((size_t) kBins, 0.0f);
        sOut.assign ((size_t) kBins, -1.0f);
        dispIdx.assign ((size_t) kBins, -1);
        sSrc.assign ((size_t) kBins, -1.0f);
        peaks.reserve ((size_t) kBins);
        for (int j = 1; j < kBins; ++j)
        {
            sOut[(size_t) j] = (float) spiral::sOfHz (j * hostSr / kN);
            const int d = (int) (sOut[(size_t) j] * kDisplayBins / spiral::kOctaves);
            dispIdx[(size_t) j] = (d >= 0 && d < kDisplayBins) ? d : -1;
        }
        dispAcc.fill (0.0f);
        dispCount = 0;
        sinceDisplay = 0;
        smoothed = target;
        for (int c = 0; c < spiral::kCells; ++c) { toneSm[(size_t) c] = 0.0f; stretchSm[(size_t) c] = 0.0f; }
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
        v->start (note, velocity, ++ageCounter, target.tune);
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
                        const float* src = v.ola[(size_t) std::min (c, 1)].data() + v.olaPos;
                        float* d = out[c] + done;
                        for (int i = 0; i < take; ++i) d[i] += src[i];
                    }
                    v.olaPos += take;
                    done += take;
                }
            }
        // Display: publish ~every kH samples.
        sinceDisplay += n;
        if (sinceDisplay >= kH)
        {
            sinceDisplay = 0;
            const float norm = dispCount > 0 ? 1.0f / (float) dispCount : 0.0f;
            for (int d = 0; d < kDisplayBins; ++d)
                display[(size_t) d].store (std::sqrt (dispAcc[(size_t) d] * norm) / (kN / 4.0f), std::memory_order_relaxed);
            dispAcc.fill (0.0f);
            dispCount = 0;
        }
        for (int i = 0; i < kVoices; ++i)
        {
            const auto& v = voices[(size_t) i];
            playhead[(size_t) i].store (v.active ? (float) (v.p / loopFrames()) : -1.0f, std::memory_order_relaxed);
        }
    }

    // ---- for the editor (relaxed atomics) ----
    std::array<std::atomic<float>, kDisplayBins> display; // output spectrum on the spiral, linear (1 = full-scale sine)
    std::array<std::atomic<float>, kVoices> playhead;     // 0..1 position in the sample, -1 = voice off

private:
    struct Voice
    {
        bool active = false, releasing = false, fresh = true, lagActive = false;
        int note = 60;
        float vel = 1.0f, env = 1.0f, rate = 1.0f, semis = 0.0f, maxLag = 0.0f;
        double p = 0.0;
        uint64_t age = 0;
        uint32_t rng = 1;
        int olaPos = kH;
        std::array<std::vector<float>, 2> phase, magSm, ola;
        std::vector<float> lag;

        void allocate()
        {
            for (int c = 0; c < 2; ++c)
            {
                phase[(size_t) c].assign ((size_t) kBins, 0.0f);
                magSm[(size_t) c].assign ((size_t) kBins, 0.0f);
                ola[(size_t) c].assign ((size_t) kN, 0.0f);
            }
            lag.assign ((size_t) kBins, 0.0f);
            active = false;
        }
        void start (int n, float v, uint64_t a, float tune)
        {
            active = true;
            releasing = false;
            fresh = true;
            note = n;
            vel = v;
            env = 1.0f;
            p = 0.0;
            age = a;
            rng = 0x9e3779b9u * (uint32_t) (a + 1);
            semis = (float) (n - 60) + tune;
            olaPos = kH;
            for (auto& o : ola) std::fill (o.begin(), o.end(), 0.0f);
            std::fill (lag.begin(), lag.end(), 0.0f);
            lagActive = false;
            maxLag = 0.0f;
        }
        float rnd() // -1..1
        {
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            return (float) (int32_t) rng / 2147483648.0f;
        }
    };

    double loopFrames() const
    {
        return analysis != nullptr ? std::max (1.0, (double) analysis->lengthSamples / kH) : 1.0;
    }

    void mapSourceBins()
    {
        if (analysis == nullptr || sSrc.empty()) return;
        for (int k = 1; k < kBins; ++k) sSrc[(size_t) k] = (float) spiral::sOfHz (k * analysis->sampleRate / kN);
        sSrc[0] = -1.0f;
    }

    // Smooth everything shared by the voices (paint, wells) and rebuild the per-bin tables.
    void updateShared (int n)
    {
        const float a = 1.0f - std::exp (-(float) n / (0.08f * (float) hostSr));
        smoothed.speed = target.speed;
        smoothed.curveDepth += (target.curveDepth - smoothed.curveDepth) * a;
        smoothed.cloud += (target.cloud - smoothed.cloud) * a;
        smoothed.tune = target.tune;
        smoothed.paintDepth += (target.paintDepth - smoothed.paintDepth) * a;
        smoothed.release = target.release;
        smoothed.loop = target.loop;
        anyWell = false;
        for (int w = 0; w < kWells; ++w)
        {
            auto& s = smoothed.wells[(size_t) w];
            const auto& t = target.wells[(size_t) w];
            auto glide = [a] (float& v, float to) { v += (to - v) * a; if (std::abs (to - v) < 1.0e-5f) v = to; };
            glide (s.x, t.x); glide (s.y, t.y); glide (s.force, t.force); glide (s.size, t.size);
            anyWell = anyWell || std::abs (s.force) > 1.0e-4f;
        }

        anyStretch = false;
        if (canvas != nullptr)
            for (int c = 0; c < spiral::kCells; ++c)
            {
                auto glide = [a] (float& v, float to) { v += (to - v) * a; if (std::abs (to - v) < 1.0e-5f) v = to; };
                glide (toneSm[(size_t) c], canvas->tone[(size_t) c].load (std::memory_order_relaxed));
                glide (stretchSm[(size_t) c], canvas->stretch[(size_t) c].load (std::memory_order_relaxed));
                anyStretch = anyStretch || stretchSm[(size_t) c] > 1.0e-4f;
            }
        const float depth = smoothed.paintDepth;
        gainOut[0] = 1.0f;
        for (int j = 1; j < kBins; ++j)
        {
            const float t = std::clamp (spiral::lookup (toneSm, sOut[(size_t) j]) * depth, -1.0f, 1.0f);
            gainOut[(size_t) j] = t < 0.0f ? (1.0f + t) * (1.0f + t) : 1.0f + 2.0f * t;
            excOut[(size_t) j] = t > 0.0f ? 0.6f * t : 0.0f;
        }
    }

    void readBin (const Analysis& A, int ch, double q, int k, bool loop, double F, float& m, float& ph, float& d) const
    {
        int f0, f1;
        float fr;
        if (loop)
        {
            q = std::fmod (q, F);
            if (q < 0.0) q += F;
            const int nF = std::max (1, (int) std::ceil (F));
            f0 = std::min ((int) q, nF - 1);
            fr = (float) (q - f0);
            f1 = f0 + 1 >= nF ? 0 : f0 + 1;
        }
        else
        {
            q = std::max (q, 0.0); // a band frozen at the very start: float lag vs. double p may dip a hair below 0
            if (q > (double) (A.frames - 1)) { m = 0.0f; ph = 0.0f; d = 0.0f; return; }
            f0 = (int) q;
            fr = (float) (q - f0);
            f1 = std::min (f0 + 1, A.frames - 1);
        }
        const size_t i0 = A.at (ch, f0) + (size_t) k, i1 = A.at (ch, f1) + (size_t) k;
        m = A.mag[i0] + (A.mag[i1] - A.mag[i0]) * fr;
        const int fn = fr < 0.5f ? f0 : f1; // nearest frame: phase + true frequency from there
        const int fa = fn == 0 ? std::min (1, A.frames - 1) : fn, fb = fa == 0 ? 0 : fa - 1;
        ph = (float) A.phase[A.at (ch, fn) + (size_t) k] / kPhaseScale;
        d = fa == fb ? 0.0f : trueBinOffset (&A.phase[A.at (ch, fa)], &A.phase[A.at (ch, fb)], k);
    }

    void synthFrame (Voice& v)
    {
        const Analysis& A = *analysis;
        const double F = loopFrames();
        const bool loop = smoothed.loop;
        constexpr float twoPi = 6.28318530717959f, pi = 3.14159265358979f;

        // ---- 1. read position ----------------------------------------------------------------------------
        const double srRatio = A.sampleRate / hostSr;
        bool reset = v.fresh;
        if (! v.fresh)
        {
            const double before = v.p;
            v.p += v.rate;
            // transients crossed since the last frame -> phase reset (only when the phases are still "clear")
            if (smoothed.cloud < 0.5f)
                for (int i = (int) std::floor (before) + 1, last = (int) std::floor (v.p), c = 0; i <= last && c < 8; ++i, ++c)
                {
                    int idx = loop ? i % std::max (1, (int) std::ceil (F)) : i;
                    if (idx >= 0 && idx < A.frames && A.onset[(size_t) idx] != 0) reset = true;
                }
            if (loop) { if (v.p >= F) v.p = std::fmod (v.p, F); }
            else if (v.p - v.maxLag > F + 2.0 && ! v.releasing) v.releasing = true; // the slowest (stretched) band ended too
        }
        const float curveMul = canvas != nullptr ? std::exp2 (smoothed.curveDepth * canvas->curveAt ((float) (v.p / F))) : 1.0f;
        const float rateTarget = (float) (smoothed.speed * curveMul * srRatio);
        v.rate = v.fresh ? rateTarget : v.rate + (rateTarget - v.rate) * 0.35f;
        const float semisTarget = (float) (v.note - 60) + smoothed.tune;
        v.semis = v.fresh ? semisTarget : v.semis + (semisTarget - v.semis) * 0.45f;
        const float transpose = std::exp2 (v.semis / 12.0f);
        const float sTrans = v.semis / 12.0f;

        // ---- 2. per-bin lag (stretch paint) --------------------------------------------------------------
        const bool useLag = anyStretch || v.lagActive;
        v.lagActive = false;
        v.maxLag = 0.0f;
        if (useLag)
        {
            constexpr float kReturn = 1.5f; // 1/s: how fast an un-painted band springs back
            const float r = std::abs (v.rate);
            for (int k = 1; k < kBins; ++k)
            {
                const float s = std::clamp (spiral::lookup (stretchSm, sSrc[(size_t) k] + sTrans) * smoothed.paintDepth, 0.0f, 1.0f);
                st[(size_t) k] = s;
                float& lag = v.lag[(size_t) k];
                const float back = std::min (lag * (1.0f - s) * kReturn * hopSec, 6.0f * r + 0.5f);
                lag = std::max (0.0f, lag + r * s - back);
                if (loop && lag > (float) F) lag -= (float) F;
                if (lag > 1.0e-3f) v.lagActive = true;
                if (s > 0.05f) v.maxLag = std::max (v.maxLag, lag);
            }
        }
        else
            std::fill (st.begin(), st.end(), 0.0f);

        // ---- release envelope ----------------------------------------------------------------------------
        if (v.releasing)
        {
            v.env *= std::exp (std::log (1.0e-3f) * hopSec / std::max (0.01f, smoothed.release));
            if (v.env < 1.0e-5f) { v.active = false; return; }
        }
        const float gain = v.env * (0.3f + 0.7f * v.vel);

        // shift the overlap-add buffers by one hop
        for (auto& o : v.ola)
        {
            std::copy (o.begin() + kH, o.end(), o.begin());
            std::fill (o.end() - kH, o.end(), 0.0f);
        }
        v.olaPos = 0;

        const auto& win = hann();
        const float olaScale = 2.0f / 3.0f; // Hann analysis x Hann synthesis at 4x overlap sums to 1.5
        for (int ch = 0; ch < 2; ++ch)
        {
            const int sc = std::min (ch, A.channels - 1);
            auto& phase = v.phase[(size_t) ch];
            auto& magSm = v.magSm[(size_t) ch];

            // ---- 3. magnitudes (+ cloud smoothing) -------------------------------------------------------
            for (int k = 0; k < kBins; ++k)
            {
                float m, ph, d;
                readBin (A, sc, v.p - (useLag ? (double) v.lag[(size_t) k] : 0.0), k, loop, F, m, ph, d);
                const float c = std::min (1.0f, smoothed.cloud + 0.8f * st[(size_t) k]);
                cl[(size_t) k] = c;
                if (c > 1.0e-3f && ! v.fresh)
                {
                    const float tau = 0.02f + 2.5f * c * c;
                    magSm[(size_t) k] += (m - magSm[(size_t) k]) * (1.0f - std::exp (-hopSec / tau));
                    m = magSm[(size_t) k];
                }
                else
                    magSm[(size_t) k] = m;
                mm[(size_t) k] = m;
                an[(size_t) k] = ph;
                dv[(size_t) k] = d;
            }
            if (reset)
                for (int k = 0; k < kBins; ++k) phase[(size_t) k] = an[(size_t) k];

            // ---- 4. + 5. peaks, regions, pitch, phases ---------------------------------------------------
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
            std::fill (outRe.begin(), outRe.end(), 0.0f);
            std::fill (outIm.begin(), outIm.end(), 0.0f);
            for (size_t pi_ = 0; pi_ < peaks.size(); ++pi_)
            {
                const int kp = peaks[pi_];
                const int lo = pi_ == 0 ? 0 : (peaks[pi_ - 1] + kp + 1) / 2;
                const int hi = pi_ + 1 == peaks.size() ? kBins : (kp + peaks[pi_ + 1] + 1) / 2;
                const float truePeak = (float) kp + dv[(size_t) kp];
                const float sPeakOut = (float) spiral::sOfHz (truePeak * A.sampleRate / kN) + sTrans;
                const float shiftOct = anyWell ? spiral::totalShift (smoothed.wells, sPeakOut) : 0.0f; // gravity wells
                const float R = transpose * std::exp2 (shiftOct) * (float) srRatio;
                const int delta = (int) std::lround (truePeak * (R - 1.0f));
                if (! reset)
                    for (int k = lo; k < hi; ++k)
                        phase[(size_t) k] = princarg (phase[(size_t) k] + twoPi * ((float) k + dv[(size_t) k]) / (float) kN * R * (float) kH);
                const float phPeak = phase[(size_t) kp], anPeak = an[(size_t) kp];
                for (int k = lo; k < hi; ++k)
                {
                    const int j = k + delta;
                    if (j < 0 || j >= kBins) continue;
                    float phi = phPeak + (an[(size_t) k] - anPeak);
                    if (cl[(size_t) k] > 1.0e-3f) phi += cl[(size_t) k] * pi * v.rnd();
                    const float m = mm[(size_t) k];
                    outRe[(size_t) j] += m * std::cos (phi);
                    outIm[(size_t) j] += m * std::sin (phi);
                }
            }

            // ---- 6. bright / erase at the output pitch, gain ---------------------------------------------
            std::fill (fftBuf.begin(), fftBuf.end(), 0.0f);
            for (int j = 0; j < kBins; ++j)
            {
                const float g = gainOut[(size_t) j] * gain;
                const float re = outRe[(size_t) j] * g, im = outIm[(size_t) j] * g;
                fftBuf[(size_t) (2 * j)] += re;
                fftBuf[(size_t) (2 * j + 1)] += im;
                const float e = excOut[(size_t) j];
                if (e > 1.0e-4f && j > 0 && 2 * j < kBins - 1)
                {
                    const float mag = std::sqrt (re * re + im * im);
                    if (mag > 1.0e-12f) // z^2 / |z|: same size, twice the phase = an octave up
                    {
                        fftBuf[(size_t) (4 * j)] += e * (re * re - im * im) / mag;
                        fftBuf[(size_t) (4 * j + 1)] += e * (2.0f * re * im) / mag;
                    }
                }
            }
            for (int j = 1; j < kBins - 1; ++j)
            {
                const int d = dispIdx[(size_t) j];
                if (d >= 0)
                {
                    const float re = fftBuf[(size_t) (2 * j)], im = fftBuf[(size_t) (2 * j + 1)];
                    dispAcc[(size_t) d] += re * re + im * im;
                }
            }

            // ---- 7. inverse FFT + overlap-add ------------------------------------------------------------
            fft.performRealOnlyInverseTransform (fftBuf.data());
            auto& o = v.ola[(size_t) ch];
            for (int i = 0; i < kN; ++i) o[(size_t) i] += fftBuf[(size_t) i] * win[(size_t) i] * olaScale;
        }
        ++dispCount;
        v.fresh = false;
    }

    std::shared_ptr<const Analysis> analysis;
    const Canvas* canvas = nullptr;
    Params target, smoothed;
    double hostSr = 48000.0;
    float hopSec = (float) kH / 48000.0f;
    std::array<Voice, kVoices> voices;
    uint64_t ageCounter = 0;
    juce::dsp::FFT fft { kOrder };
    std::vector<float> mm, an, dv, cl, st, outRe, outIm, fftBuf, gainOut, excOut, sOut, sSrc;
    std::vector<int> dispIdx, peaks;
    std::array<float, spiral::kCells> toneSm {}, stretchSm {};
    bool anyWell = false, anyStretch = false;
    std::array<float, kDisplayBins> dispAcc {};
    int dispCount = 0, sinceDisplay = 0;
};
} // namespace nebula
