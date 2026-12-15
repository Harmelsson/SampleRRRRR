#pragma once
// Vortex — the sound. A phase-vocoder (STFT) effect whose every decision comes from a picture:
//
//   THE FIELD   A unit circle. Its rim is the spectrum, log-spaced 20 Hz .. 20 kHz:
//               left channel on the TOP half (20 Hz at 9 o'clock -> 12 o'clock -> 20 kHz at 3 o'clock),
//               right channel mirrored on the BOTTOM half (20 Hz at 9 o'clock -> 6 -> 20 kHz at 3).
//               Every FFT bin is a "ray" from its rim point towards the CENTER; the louder the bin,
//               the further its tip reaches in (level 0 = tip on the rim, full = tip at the center).
//               This is what the editor draws, and the DSP below uses exactly these positions.
//
//   CENTER      (cx, cy) = the "point where nothing exists". d = distance rim point -> center
//               (1 everywhere when it sits in the middle). Gain = d^1.5 (closer = quieter, farther =
//               louder, max +6 dB). CRUSH distorts bins whose rim is near the center (spectral clip,
//               dB-step quantise, added 2nd/3rd harmonics); DISSOLVE scrambles their phase (noise / smear).
//
//   BLACK HOLES (x, y, mass, spin). v0.2 (user: "it just makes things quiet, the lines should bend
//               into the hole"): a hole's FREQUENCY is the rim frequency straight above / below it
//               (x only, see holeU). Its height picks the channels: on the horizontal center line it
//               works on both, moving up fades out the right channel, moving down the left (holeChannel).
//               Every bin within the hole's reach (in log-frequency, grows with mass) slides towards the
//               hole's frequency; inside the "event horizon" (pull >= 1) it lands EXACTLY on it, so at
//               ~60 % a 100 Hz hole turns 50..200 Hz into 100 Hz. Level is kept (power sum) until
//               mass 70 %; from 70 to 100 % the horizon starts swallowing, at 100 % it is silent (void).
//               Spin wobbles the captured bins around the hole's pitch. holePull() is shared with the
//               editor, which bends the drawn rays into the hole by the same amount.
//               FALL (v0.2.1, user's first description: "200 Hz would become SLOWLY 100 Hz"): with FALL > 0
//               the pull is not instant. Every bin carries how far it has fallen (0..1); NEW energy arriving
//               in a bin (a note, a hit) enters un-fallen at its own pitch and then accelerates into the hole
//               like gravity (falls all the way in FALL seconds). With mass > 70 % it is swallowed as it
//               arrives. FALL 0 = v0.2 behaviour (everything sits in the hole at once).
//
//   WHIRLPOOL   Every bin gets an angle offset that keeps turning at SPEED turns/s, faster the closer
//               its tip is to the center (= the loud stuff spins, the quiet edge barely moves).
//               Rotating past 9 / 3 o'clock carries a frequency into the other half = other channel.
//               WHIRL < 100 % springs the angles back (bounded swirl); 100 % = no spring, full chaos.
//
// Resynthesis: each source bin keeps a phase offset that accumulates (new freq - true freq) per hop,
// so a bin that stops moving keeps a constant offset (no phase jump) and with everything neutral the
// output is the input, sample-exact, delayed by the FFT size (reported as latency).
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace vortex
{
struct Params
{
    float cx = 0, cy = 0;          // -1..1
    float crush = 0, dissolve = 0; // 0..1
    float whirl = 0, speed = 0.25f;
    float fall = 0;                // s: how long sound takes to fall into the holes (0 = at once)
    std::array<float, 3> hx {}, hy {}, mass {}, spin {};
    float mix = 1;
};

class Engine
{
public:
    static constexpr int kMaxCh = 2;
    static constexpr int kBands = 128; // display rays per half circle

    // Geometry shared with the editor (so the picture and the sound agree).
    static double uOfFreq (double hz) { return juce::jlimit (0.0, 1.0, std::log (hz / 20.0) / std::log (1000.0)); }
    static double freqOfU (double u) { return 20.0 * std::pow (1000.0, u); }
    /// Angle (math convention, y up) of rim position u on half `ch` (0 = top / left channel).
    static double angleOf (int ch, double u) { return ch == 0 ? juce::MathConstants<double>::pi * (1.0 - u)
                                                              : juce::MathConstants<double>::pi * (1.0 + u); }
    /// A black hole's frequency position: the rim frequency straight above / below it.
    static double holeU (double x) { return 1.0 - std::acos (juce::jlimit (-1.0, 1.0, x)) / juce::MathConstants<double>::pi; }
    static double holeXForU (double u) { return std::cos ((1.0 - u) * juce::MathConstants<double>::pi); }
    /// How much a hole at height y acts on channel ch (top = left). 1 on the center line for both.
    static float holeChannel (int ch, float y)
    {
        const float side = ch == 0 ? -y : y; // > 0 = the hole is on the OTHER channel's half
        return juce::jlimit (0.0f, 1.0f, 1.0f - side / 0.45f);
    }
    struct HoleShape { float u = 0, width = 0.02f, strength = 0, swallow = 0, wobble = 0, y = 0; };
    static HoleShape holeShape (float x, float y, float mass01, float spinHz)
    {
        HoleShape H;
        const float m = juce::jlimit (0.0f, 1.0f, mass01);
        H.u = (float) holeU (x);
        H.y = y;
        H.width = 0.02f + 0.22f * m;                      // reach in u (1 u = 3 decades)
        H.strength = 2.2f * std::pow (m, 0.8f);           // pull >= 1 inside the event horizon
        const float sw = juce::jlimit (0.0f, 1.0f, (m - 0.7f) / 0.3f);
        H.swallow = sw * sw;                              // only above 70 % mass
        H.wobble = 0.04f * std::min (1.0f, spinHz);       // spin depth (u units, ~0.4 oct)
        return H;
    }
    /// Pull (0..1) of hole H on a bin at u in channel ch, and how deep inside it sits ("core", 0..1).
    static std::pair<float, float> holePull (const HoleShape& H, int ch, float u)
    {
        if (H.strength <= 0.0f)
            return { 0.0f, 0.0f };
        const float d = (u - H.u) / H.width;
        const float w = std::exp (-d * d) * holeChannel (ch, H.y);
        return { std::min (1.0f, H.strength * w), std::min (1.0f, 1.6f * w) };
    }

    /// The frequency position (u) a point inside the circle points at (its angle, mirrored halves).
    static double uOfPoint (double x, double y)
    {
        const double a = std::atan2 (y, x), pi = juce::MathConstants<double>::pi;
        return juce::jlimit (0.0, 1.0, y >= 0.0 ? (pi - a) / pi : (a + pi) / pi);
    }

    void prepare (double sampleRate, int numChannels)
    {
        sr = sampleRate;
        numCh = juce::jlimit (1, kMaxCh, numChannels);
        order = sampleRate > 60000.0 ? 12 : 11; // ~43 ms window at 44.1 / 48 kHz and at 88.2 / 96 kHz
        N = 1 << order;
        hop = N / 4;
        nb = N / 2 + 1;
        fft = std::make_unique<juce::dsp::FFT> (order);

        window.resize ((size_t) N);
        for (int i = 0; i < N; ++i) // periodic Hann: sums cleanly at 4x overlap (sum of w^2 = 1.5)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) N);
        olaScale = 1.0f / 1.5f;
        ref = (float) N / 4.0f; // FFT magnitude of a full-scale sine through the Hann window

        uBin.assign ((size_t) nb, 0.0);
        bandOf.assign ((size_t) nb, 0);
        for (int k = 0; k < nb; ++k)
        {
            const double hz = std::max (1.0, k * sr / N);
            uBin[(size_t) k] = uOfFreq (hz);
            bandOf[(size_t) k] = juce::jlimit (0, kBands - 1, (int) (uBin[(size_t) k] * kBands));
        }
        for (int c = 0; c < kMaxCh; ++c)
        {
            auto& s = st[(size_t) c];
            s.in.assign ((size_t) N, 0.0f);
            s.out.assign ((size_t) N, 0.0f);
            s.lastPhase.assign ((size_t) nb, 0.0f);
            s.offset.assign ((size_t) nb, 0.0f);
            s.level.assign ((size_t) nb, 0.0f);
            s.turn.assign ((size_t) nb, 0.0f);
            s.fallen.assign ((size_t) nb, 1.0f);
            s.fallV.assign ((size_t) nb, 0.0f);
            s.fallRef.assign ((size_t) nb, 0.0f);
            s.rimX.resize ((size_t) nb);
            s.rimY.resize ((size_t) nb);
            for (int k = 0; k < nb; ++k)
            {
                const double a = angleOf (c, uBin[(size_t) k]);
                s.rimX[(size_t) k] = (float) std::cos (a);
                s.rimY[(size_t) k] = (float) std::sin (a);
            }
        }
        work.assign ((size_t) (2 * N), 0.0f);
        mag.assign ((size_t) nb, 0.0f);
        binGain.assign ((size_t) nb, 0.0f);
        binHarm.assign ((size_t) nb, 0.0f);
        binShift.assign ((size_t) nb, 0.0f);
        binDissolve.assign ((size_t) nb, 0.0f);
        lockedOffset.assign ((size_t) nb, 0.0f);
        binDest.assign ((size_t) nb, 0);
        peakOf.assign ((size_t) nb, -1);
        phs.assign ((size_t) nb, 0.0f);
        for (auto& v : outPow) v.assign ((size_t) nb, 0.0f);
        for (auto& v : outBest) v.assign ((size_t) nb, 0.0f);
        for (auto& v : outPhase) v.assign ((size_t) nb, 0.0f);
        for (auto& v : dcNyq) v = { 0.0f, 0.0f };
        pos = 0;
        hopCount = 0;
        spinPhase.fill (0.0);
        cur = target;
        mixNow = target.mix;
        for (auto& half : display)
            for (auto& b : half)
                b.store (0.0f);
        for (auto& half : displayTurn)
            for (auto& b : half)
                b.store (0.0f);
        for (auto& half : displayFall)
            for (auto& b : half)
                b.store (1.0f);
    }

    void setParams (const Params& p) { target = p; }
    int latency() const { return N; }
    int fftSize() const { return N; }

    /// In place. Output = mix * vortex + (1 - mix) * dry, both delayed by latency().
    void process (float* const* ch, int n)
    {
        const float mixCoef = 1.0f - std::exp (-1.0f / (0.03f * (float) sr));
        for (int i = 0; i < n; ++i)
        {
            mixNow += (target.mix - mixNow) * mixCoef;
            for (int c = 0; c < numCh; ++c)
            {
                auto& s = st[(size_t) c];
                const float dry = s.in[(size_t) pos]; // written N samples ago = the delayed dry
                s.in[(size_t) pos] = ch[c][i];
                const float wet = s.out[(size_t) pos];
                s.out[(size_t) pos] = 0.0f;
                ch[c][i] = mixNow * wet + (1.0f - mixNow) * dry;
            }
            pos = (pos + 1) % N;
            if (++hopCount == hop)
            {
                hopCount = 0;
                processFrame();
            }
        }
    }

    /// Ray lengths for the editor (0..1), [half][band]; half 0 = top = left channel. INPUT levels:
    /// the editor bends each ray into the holes itself (holePull) and turns it by displayTurn.
    std::array<std::array<std::atomic<float>, kBands>, 2> display;
    /// Whirlpool angle of the loudest bin in each band (radians).
    std::array<std::array<std::atomic<float>, kBands>, 2> displayTurn;
    /// FALL: how far the loudest bin in each band has fallen into the holes (0..1; 1 when FALL is 0).
    std::array<std::array<std::atomic<float>, kBands>, 2> displayFall;

private:
    struct Channel
    {
        std::vector<float> in, out, lastPhase, offset, level, turn, rimX, rimY;
        std::vector<float> fallen, fallV, fallRef; // FALL: how far in (0..1), speed, held level
    };

    static float wrapPi (float a)
    {
        constexpr float pi = juce::MathConstants<float>::pi, twoPi = juce::MathConstants<float>::twoPi;
        a = std::fmod (a + pi, twoPi);
        if (a < 0.0f) a += twoPi;
        return a - pi;
    }

    float noise() // fast uniform -1..1 (audio thread, deterministic)
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (float) (rng & 0xffffff) / 8388608.0f - 1.0f;
    }

    void smoothParams()
    {
        const float a = 1.0f - std::exp (-(float) hop / (0.05f * (float) sr)); // ~50 ms glide
        auto ease = [a] (float& v, float t) { v += (t - v) * a; };
        ease (cur.cx, target.cx); ease (cur.cy, target.cy);
        ease (cur.crush, target.crush); ease (cur.dissolve, target.dissolve);
        ease (cur.whirl, target.whirl); ease (cur.speed, target.speed); ease (cur.fall, target.fall);
        for (size_t h = 0; h < 3; ++h)
        {
            ease (cur.hx[h], target.hx[h]); ease (cur.hy[h], target.hy[h]);
            ease (cur.mass[h], target.mass[h]); ease (cur.spin[h], target.spin[h]);
        }
        // Keep the center inside the circle (on the rim, d would hit 0 = total silence there).
        const float r = std::hypot (cur.cx, cur.cy);
        if (r > 0.97f) { cur.cx *= 0.97f / r; cur.cy *= 0.97f / r; }
    }

    void processFrame()
    {
        smoothParams();
        constexpr float twoPi = juce::MathConstants<float>::twoPi, pi = juce::MathConstants<float>::pi;
        const float hopSec = (float) hop / (float) sr;
        const float expect = twoPi * (float) hop / (float) N; // phase advance per hop per bin index
        const float levelRelease = std::exp (-hopSec / 0.3f);
        const float cx = cur.cx, cy = cur.cy;

        // Black holes this frame.
        struct Hole { HoleShape shape; float ph; };
        std::array<Hole, 3> holes {};
        int nHoles = 0;
        for (size_t h = 0; h < 3; ++h)
        {
            spinPhase[h] = std::fmod (spinPhase[h] + juce::MathConstants<double>::twoPi * cur.spin[h] * hopSec,
                                      juce::MathConstants<double>::twoPi);
            const float m = juce::jlimit (0.0f, 1.0f, cur.mass[h]);
            if (m < 1.0e-4f)
                continue;
            auto& H = holes[(size_t) nHoles++];
            H.shape = holeShape (cur.hx[h], cur.hy[h], m, cur.spin[h]);
            H.ph = (float) spinPhase[h];
        }
        const float whirlRate = twoPi * cur.speed * hopSec * cur.whirl;
        // FALL: constant acceleration g so a bin starting at rest is all the way in after FALL seconds
        // (f = g t^2 / 2 = 1). Below 5 ms: no fall (everything in at once), reached by a quick glide.
        const bool falling = cur.fall >= 0.005f;
        const float fallG = falling ? 2.0f / (cur.fall * cur.fall) : 0.0f;
        const float refDecay = std::exp (-hopSec / 0.25f); // a dip shorter than ~0.25 s is not a new note
        const float calm = 1.0f - cur.whirl;
        // Spring-back: v0.1 strength (0.05 x (1 - WHIRL)) plus a fast extra near WHIRL 0, so turning
        // WHIRL off brings every frequency home within ~0.5 s (and the sound back to exact).
        const float whirlRelax = 0.05f * calm + 0.15f * calm * calm * calm * calm;

        for (int c = 0; c < kMaxCh; ++c)
        {
            std::fill (outPow[(size_t) c].begin(), outPow[(size_t) c].end(), 0.0f);
            std::fill (outBest[(size_t) c].begin(), outBest[(size_t) c].end(), 0.0f);
        }

        for (int c = 0; c < numCh; ++c)
        {
            auto& s = st[(size_t) c];
            // Analysis: the last N input samples, oldest first.
            for (int i = 0; i < N; ++i)
                work[(size_t) i] = s.in[(size_t) ((pos + i) % N)] * window[(size_t) i];
            std::fill (work.begin() + N, work.end(), 0.0f);
            fft->performRealOnlyForwardTransform (work.data(), true);
            dcNyq[(size_t) c] = { work[0], work[(size_t) N] };

            for (int k = 1; k < nb - 1; ++k)
            {
                const float re = work[(size_t) (2 * k)], im = work[(size_t) (2 * k + 1)];
                mag[(size_t) k] = std::sqrt (re * re + im * im);
                phs[(size_t) k] = std::atan2 (im, re);
            }

            // Pass 1, per bin: true frequency, level, the center's gain / crush, and WHERE the bin goes.
            // v0.2.1: the destination is computed from the bin's TRUE frequency (tf), not from the bin's
            // centre. A sine lights up ~3 neighbouring bins (the window's main lobe) that all report the
            // same true frequency, so now they all move by the same amount and the tone stays ONE tone.
            // Before, each lobe bin was pulled by a different amount -> 3 tones a few Hz apart beating
            // against each other: 15-30 dB deep tremolo on a steady sine and ~3 dB lost (measured).
            for (int k = 1; k < nb - 1; ++k)
            {
                const auto kk = (size_t) k;
                // True frequency (in bins) from the phase advance since the last frame.
                const float dphi = wrapPi (phs[kk] - s.lastPhase[kk] - expect * (float) k);
                s.lastPhase[kk] = phs[kk];
                const float tf = (float) k + dphi / expect;
                const float uTrue = (float) uOfFreq (std::max (1.0, (double) tf * sr / N));

                // Ray: rim point R, tip T reaching towards the center by the (smoothed) level.
                const float db = 20.0f * std::log10 (mag[kk] / ref + 1.0e-9f);
                const float lv = juce::jlimit (0.0f, 1.0f, (db + 70.0f) / 60.0f);
                s.level[kk] = lv > s.level[kk] ? lv : s.level[kk] * levelRelease + lv * (1.0f - levelRelease);
                const float rx = s.rimX[kk], ry = s.rimY[kk];
                const float tx = rx + s.level[kk] * (cx - rx), ty = ry + s.level[kk] * (cy - ry);

                // --- CENTER: gain, crush, dissolve -------------------------------------------
                const float d = std::hypot (rx - cx, ry - cy);
                float m = mag[kk] * std::min (2.0f, std::pow (std::max (d, 0.03f), 1.5f));
                const float close = juce::jlimit (0.0f, 1.0f, 1.0f - d / 1.25f);
                const float crush = cur.crush * close;
                float harm = 0.0f;
                if (crush > 1.0e-3f && m > 1.0e-9f)
                {
                    // Spectral clip with partial make-up (quiet bins come up, loud ones flatten) ...
                    const float ceil = ref * std::pow (10.0f, -crush * 36.0f / 20.0f);
                    m = ceil * std::tanh (m / ceil) * std::pow (10.0f, crush * 12.0f / 20.0f);
                    // ... then dB-step quantisation (glitchy stair-stepping as levels move) ...
                    const float step = crush * 12.0f;
                    if (step > 0.5f)
                    {
                        const float mdb = 20.0f * std::log10 (m / ref + 1.0e-9f);
                        m = ref * std::pow (10.0f, std::round (mdb / step) * step / 20.0f);
                    }
                    harm = 0.6f * crush; // ... and real harmonics (2nd + 3rd), added below.
                }
                const bool dissolving = cur.dissolve > 1.0e-3f && close > 0.0f;

                // --- FALL: how far this bin's sound has fallen into the holes -----------------
                float& f = s.fallen[kk];
                float& fv = s.fallV[kk];
                float& fref = s.fallRef[kk];
                if (falling)
                {
                    if (mag[kk] > fref)
                    {
                        // New energy enters un-fallen: the bin's fall state becomes the energy-weighted
                        // mix of what was already there (fallen f) and what just arrived (0).
                        const float old = fref / mag[kk];
                        f *= old * old;
                        fv *= old * old;
                        fref = mag[kk];
                    }
                    else
                        fref = std::max (mag[kk], fref * refDecay);
                    fv += fallG * hopSec;
                    f = std::min (1.0f, f + fv * hopSec);
                }
                else
                {
                    f += (1.0f - f) * 0.5f; // FALL turned to 0: glide the rest of the way in (~30 ms)
                    if (f > 0.9999f) f = 1.0f;
                    fv = 0.0f;
                    fref = mag[kk];
                }

                // --- BLACK HOLES: pull towards their frequency, swallow -----------------------
                float du = 0.0f, pullSum = 0.0f, keep = 1.0f;
                for (int h = 0; h < nHoles; ++h)
                {
                    const auto& H = holes[(size_t) h];
                    const auto [pull, core] = holePull (H.shape, c, uTrue);
                    if (pull <= 0.0f)
                        continue;
                    du += pull * (H.shape.u - uTrue) + pull * H.shape.wobble * std::sin (H.ph + 7.0f * uTrue);
                    pullSum += pull;
                    keep *= 1.0f - H.shape.swallow * core * f;
                }
                if (pullSum > 1.0f)
                    du /= pullSum;
                du *= f;
                m *= keep;

                // --- WHIRLPOOL: angle offset turning faster near the center -------------------
                float& turn = s.turn[kk];
                if (std::abs (whirlRate) > 0.0f || std::abs (turn) > 0.0f)
                {
                    const float spinW = 0.1f + 0.9f * juce::jlimit (0.0f, 1.0f, 1.0f - std::hypot (tx - cx, ty - cy));
                    turn = wrapPi (turn + whirlRate * spinW);
                    turn -= turn * whirlRelax;
                    if (std::abs (turn) < 1.0e-4f) turn = 0.0f;
                }

                // Where does this bin land? (half, u) after pull + rotation.
                int dest = c;
                double u1 = juce::jlimit (0.0, 1.0, (double) uTrue + (double) du);
                if (std::abs (turn) > 0.0f)
                {
                    constexpr double dpi = juce::MathConstants<double>::pi;
                    double a = std::fmod (angleOf (c, u1) + (double) turn, 2.0 * dpi);
                    if (a < 0.0) a += 2.0 * dpi;
                    if (a <= dpi) { dest = 0; u1 = 1.0 - a / dpi; }
                    else          { dest = 1; u1 = a / dpi - 1.0; }
                    if (numCh == 1) dest = 0;
                }
                const double shiftU = u1 - (double) uTrue;
                const bool moved = std::abs (shiftU) >= 1.0e-6 || dest != c;
                const float ratio = moved ? (float) std::pow (1000.0, shiftU) : 1.0f;
                const float shift = tf * ratio - tf; // in bins
                s.offset[kk] = wrapPi (s.offset[kk] + expect * shift);
                // Back home (no shift, no dissolve): ease the leftover phase offset to 0 over ~0.1 s.
                // Without this every bin kept a random constant phase after DISSOLVE / WHIRL / a hole was
                // used once, which smeared transients forever (user 2026-12-15: "changes the sound with
                // nothing turned up, very apparent on a kick").
                if (! moved && ! dissolving)
                {
                    s.offset[kk] *= 0.8f;
                    if (std::abs (s.offset[kk]) < 1.0e-5f) s.offset[kk] = 0.0f;
                }
                binGain[kk] = m;
                binHarm[kk] = harm;
                binShift[kk] = shift;
                binDest[kk] = dest;
                binDissolve[kk] = dissolving ? cur.dissolve * close : 0.0f;
            }

            // Pass 2: PHASE LOCKING (Laroche & Dolson 1999). Every bin belongs to the spectral peak it sits
            // under (region = up to the lowest bin between two peaks) and moves WITH that peak: same
            // shift, same channel, same phase rotation. So a moved tone keeps its exact lobe shape and
            // the relation between its bins = a clean tone instead of a phasey, beating smear.
            // DISSOLVE deliberately breaks this (its job is to scramble phases), so dissolving bins keep
            // their own random-walking phase as before.
            int prevPeak = -1, regionStart = 1;
            auto assign = [&] (int from, int to, int p) { for (int k = from; k <= to; ++k) peakOf[(size_t) k] = p; };
            for (int k = 1; k < nb - 1; ++k)
            {
                const bool isPeak = mag[(size_t) k] > mag[(size_t) k - 1] && mag[(size_t) k] >= mag[(size_t) k + 1];
                if (! isPeak)
                    continue;
                if (prevPeak < 0)
                    assign (regionStart, k, k);
                else
                {
                    int lowest = prevPeak;
                    for (int q = prevPeak + 1; q < k; ++q)
                        if (mag[(size_t) q] < mag[(size_t) lowest]) lowest = q;
                    assign (prevPeak + 1, lowest, prevPeak);
                    assign (lowest + 1, k, k);
                }
                prevPeak = k;
                regionStart = k + 1;
            }
            assign (regionStart, nb - 2, prevPeak < 0 ? -1 : prevPeak);

            for (int k = 1; k < nb - 1; ++k)
            {
                const auto kk = (size_t) k;
                const int p = peakOf[kk] < 0 ? k : peakOf[kk];
                const auto pp = (size_t) p;
                if (binDissolve[kk] > 0.0f)
                    s.offset[kk] += noise() * 2.0f * pi * binDissolve[kk]; // at full: a fresh random phase each hop
                else
                    lockedOffset[kk] = s.offset[pp];
            }
            for (int k = 1; k < nb - 1; ++k)
            {
                const auto kk = (size_t) k;
                const int p = peakOf[kk] < 0 ? k : peakOf[kk];
                const auto pp = (size_t) p;
                const bool locked = binDissolve[kk] <= 0.0f;
                if (locked)
                    s.offset[kk] = lockedOffset[kk]; // the region carries its peak's rotation into the next frame
                const float m = binGain[kk];
                if (m <= 0.0f)
                    continue;
                const int j = k + (int) std::lround (locked ? binShift[pp] : binShift[kk]);
                if (j < 1 || j >= nb - 1)
                    continue;
                const float ph = phs[kk] + s.offset[kk];
                const int dest = locked ? binDest[pp] : binDest[kk];
                deposit (dest, j, m, ph);
                if (binHarm[kk] > 0.0f)
                {
                    deposit (dest, j * 2, m * binHarm[kk], 2.0f * ph);
                    deposit (dest, j * 3, m * binHarm[kk] * 0.5f, 3.0f * ph);
                }
            }
        }

        // Synthesis per output channel + display.
        for (int c = 0; c < numCh; ++c)
        {
            auto& s = st[(size_t) c];
            std::array<float, kBands> bands {}, turns {}, falls {};
            falls.fill (1.0f);
            for (int k = 1; k < nb - 1; ++k)
            {
                const auto b = (size_t) bandOf[(size_t) k];
                if (s.level[(size_t) k] > bands[b])
                {
                    bands[b] = s.level[(size_t) k];
                    turns[b] = s.turn[(size_t) k];
                    falls[b] = s.fallen[(size_t) k];
                }
            }
            work[0] = dcNyq[(size_t) c].first;
            work[1] = 0.0f;
            work[(size_t) N] = dcNyq[(size_t) c].second;
            work[(size_t) N + 1] = 0.0f;
            for (int j = 1; j < nb - 1; ++j)
            {
                const auto jj = (size_t) j;
                const float a = std::sqrt (outPow[(size_t) c][jj]);
                work[2 * jj] = a * std::cos (outPhase[(size_t) c][jj]);
                work[2 * jj + 1] = a * std::sin (outPhase[(size_t) c][jj]);
            }
            fft->performRealOnlyInverseTransform (work.data());
            for (int i = 0; i < N; ++i)
                s.out[(size_t) ((pos + i) % N)] += work[(size_t) i] * window[(size_t) i] * olaScale;

            for (int b = 0; b < kBands; ++b)
            {
                display[(size_t) c][(size_t) b].store (bands[(size_t) b]);
                displayTurn[(size_t) c][(size_t) b].store (turns[(size_t) b]);
                displayFall[(size_t) c][(size_t) b].store (falls[(size_t) b]);
            }
        }
    }

    void deposit (int c, int j, float m, float ph)
    {
        if (j < 1 || j >= nb - 1)
            return;
        auto& best = outBest[(size_t) c][(size_t) j];
        outPow[(size_t) c][(size_t) j] += m * m; // power sum: bins collapsing into one stay level-sane
        if (m > best)
        {
            best = m;
            outPhase[(size_t) c][(size_t) j] = ph;
        }
    }

    double sr = 48000.0;
    int numCh = 2, order = 11, N = 2048, hop = 512, nb = 1025;
    int pos = 0, hopCount = 0;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, work, mag, phs;
    // Per-frame scratch (one channel at a time): pass 1 results, then the phase-locked deposit.
    std::vector<float> binGain, binHarm, binShift, binDissolve, lockedOffset;
    std::vector<int> binDest, peakOf;
    std::vector<double> uBin;
    std::vector<int> bandOf;
    float olaScale = 1.0f, ref = 512.0f;
    std::array<Channel, kMaxCh> st;
    std::array<std::vector<float>, kMaxCh> outPow, outBest, outPhase;
    std::array<std::pair<float, float>, kMaxCh> dcNyq {};
    std::array<double, 3> spinPhase {};
    Params target, cur;
    float mixNow = 1.0f;
    uint32_t rng = 0x9e3779b9u;
};
} // namespace vortex
