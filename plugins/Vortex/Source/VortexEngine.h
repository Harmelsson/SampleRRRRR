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
//   WHITE HOLES (v0.4, user: "something that pushes away frequencies from itself"). Same placement as a black
//               hole (x = pitch, y = channel), FORCE instead of mass. Frequencies near its pitch are pushed
//               AWAY: those above go up, those below go down, so a gap opens at its pitch. A tone sitting right
//               on it is torn into two tones (one above, one below; power split, so the level is kept).
//               Both branches are monotone maps (push <= reach), so frequencies never cross over.
//   WORMHOLE    (v0.4) Black hole n and white hole n are the two ends of a tunnel: the deep core of black hole
//               n (and anything it swallows above 70 % mass) leaves through white hole n, transposed by the
//               pitch ratio between them, on the white hole's channel. TRANSIT delays it (a ring of FFT
//               frames): a transposed spectral echo.
//   ORBIT       (v0.4) every hole circles around the spot it was placed on (own rate + direction each):
//               pitch and channel drift on their own. The editor draws the holes where the engine has them.
//   NOVA        (v0.4) every hit (onset detector on the input) fires a blast: each partial is flung up or down
//               by a random amount, then glides back home as the blast decays. Phase-locked per peak, so each
//               partial stays a clean (sliding) tone.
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
    std::array<float, 3> wx {}, wy {}, force {}; // v0.4 white holes (force 0..1)
    float worm = 0, transit = 0, orbit = 0, nova = 0; // v0.4 (0..1, s, 0..1, 0..1)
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

    /// v0.4 white hole: reach (u) and strength grow with FORCE. Push at its pitch = strength x width.
    /// Strength <= 1 keeps both branches monotone (d/du (u +- P) >= 1 - 0.86 x strength > 0).
    struct WhiteShape { float u = 0, width = 0.03f, strength = 0, y = 0; };
    static WhiteShape whiteShape (float x, float y, float force01)
    {
        WhiteShape W;
        const float f = juce::jlimit (0.0f, 1.0f, force01);
        W.u = (float) holeU (x);
        W.y = y;
        W.width = 0.03f + 0.15f * f;                   // at 100 %: ~1.8 octaves either side
        W.strength = std::min (1.0f, 1.15f * std::pow (f, 0.7f));
        return W;
    }
    /// Push of white hole W on a bin at u: { P = how far it is pushed (u units, >= 0), up = share pushed UP }.
    static std::pair<float, float> whitePush (const WhiteShape& W, int ch, float u)
    {
        if (W.strength <= 0.0f)
            return { 0.0f, 1.0f };
        const float x = (u - W.u) / W.width;
        const float P = W.strength * W.width * std::exp (-x * x) * holeChannel (ch, W.y);
        return { P, 0.5f + 0.5f * std::tanh (4.0f * x) };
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
            s.offset2.assign ((size_t) nb, 0.0f);
            s.offsetT.assign ((size_t) nb, 0.0f);
            s.novaDir.assign ((size_t) nb, 0.0f);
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
        lockedOffset2.assign ((size_t) nb, 0.0f);
        lockedOffsetT.assign ((size_t) nb, 0.0f);
        binUp.assign ((size_t) nb, 1.0f);
        binShift2.assign ((size_t) nb, 0.0f);
        binTGain.assign ((size_t) nb, 0.0f);
        binTShift.assign ((size_t) nb, 0.0f);
        binDest2.assign ((size_t) nb, 0);
        binTDest.assign ((size_t) nb, 0);
        // Wormhole transit ring: up to 1.5 s of frames (+1 so a delay of exactly 1.5 s fits).
        ringLen = (int) std::ceil (1.5 * sr / hop) + 2;
        ringAmp.assign ((size_t) ringLen, {});
        ringPh.assign ((size_t) ringLen, {});
        for (int r = 0; r < ringLen; ++r)
            for (int c = 0; c < kMaxCh; ++c)
            {
                ringAmp[(size_t) r][(size_t) c].assign ((size_t) nb, 0.0f);
                ringPh[(size_t) r][(size_t) c].assign ((size_t) nb, 0.0f);
            }
        ringPos = 0;
        ringLive = 0;
        for (auto& v : tpPow) v.assign ((size_t) nb, 0.0f);
        for (auto& v : tpBest) v.assign ((size_t) nb, 0.0f);
        for (auto& v : tpPhase) v.assign ((size_t) nb, 0.0f);
        orbitPhase.fill (0.0);
        novaRefract = 0; novaPending = 0; novaHist = 0; hopHist.fill (0.0); blast = 0.0f; novaAge = 1.0e9f; novaLen = 1.0f;
        displayBlast.store (0.0f);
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
    /// v0.4: where the holes really are (ORBIT moves them): 0..2 black holes, 3..5 white holes.
    std::array<std::atomic<float>, 6> displayHoleX {}, displayHoleY {};
    /// v0.4: NOVA blast envelope (1 at a hit, decays to 0).
    std::atomic<float> displayBlast { 0.0f };

private:
    struct Channel
    {
        std::vector<float> in, out, lastPhase, offset, level, turn, rimX, rimY;
        std::vector<float> fallen, fallV, fallRef; // FALL: how far in (0..1), speed, held level
        std::vector<float> offset2, offsetT;       // v0.4 phase offsets: white holes' DOWN branch, wormhole
        std::vector<float> novaDir;                // v0.4 NOVA: this blast's random direction per bin (-1..1)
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
            ease (cur.wx[h], target.wx[h]); ease (cur.wy[h], target.wy[h]); ease (cur.force[h], target.force[h]);
        }
        ease (cur.worm, target.worm); ease (cur.transit, target.transit);
        ease (cur.orbit, target.orbit); ease (cur.nova, target.nova);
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

        // ORBIT (v0.4): every hole (black 0..2, white 3..5) circles around the spot it was put on, each at its
        // own rate and direction. The offset shrinks to 0 with ORBIT, so turning it off brings them home.
        {
            const float o = juce::jlimit (0.0f, 1.0f, cur.orbit);
            const float radius = 0.3f * o, rate = 0.05f + 0.6f * o * o; // field units, turns / s
            constexpr float mul[6] = { 1.0f, -1.27f, 0.81f, -1.13f, 0.69f, -1.41f };
            for (size_t i = 0; i < 6; ++i)
            {
                orbitPhase[i] = std::fmod (orbitPhase[i] + juce::MathConstants<double>::twoPi * rate * mul[i] * hopSec,
                                           juce::MathConstants<double>::twoPi);
                float x = i < 3 ? cur.hx[i] : cur.wx[i - 3], y = i < 3 ? cur.hy[i] : cur.wy[i - 3];
                if (radius > 1.0e-5f)
                {
                    x += radius * (float) std::cos (orbitPhase[i]);
                    y += radius * (float) std::sin (orbitPhase[i]);
                    const float r = std::hypot (x, y);
                    if (r > 1.0f) { x /= r; y /= r; }
                }
                holePos[i] = { x, y };
                displayHoleX[i].store (x);
                displayHoleY[i].store (y);
            }
        }

        // Black holes this frame (index kept: black hole h pairs with white hole h for the WORMHOLE).
        struct Hole { HoleShape shape; float ph; int index; };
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
            H.shape = holeShape (holePos[h].first, holePos[h].second, m, cur.spin[h]);
            H.ph = (float) spinPhase[h];
            H.index = (int) h;
        }
        // White holes this frame.
        std::array<WhiteShape, 3> whites {};
        int nWhites = 0;
        for (size_t h = 0; h < 3; ++h)
            if (cur.force[h] >= 1.0e-4f)
                whites[(size_t) nWhites++] = whiteShape (holePos[3 + h].first, holePos[3 + h].second, cur.force[h]);
        // Wormhole exits: every white hole's position (its FORCE does not matter: the exit is always open).
        std::array<WhiteShape, 3> exits {};
        for (size_t h = 0; h < 3; ++h)
            exits[h] = whiteShape (holePos[3 + h].first, holePos[3 + h].second, 0.0f);
        const float worm = juce::jlimit (0.0f, 1.0f, cur.worm);
        const bool wormOn = worm > 1.0e-4f && nHoles > 0;

        // NOVA (v0.4): a hit = the newest hop of input (~10 ms, all channels, high-passed by a first difference)
        // is at least 3x (+4.8 dB) as loud as the 4 hops before it (~43 ms), above ~-60 dBFS (for a 1 kHz tone),
        // at least 60 ms after the last hit. Time domain on purpose: in the FFT, bass below ~60 Hz leaks into the DC
        // bin depending on its phase, so the per-frame spectral energy wobbles on any bass line and spectral flux
        // "found" hits every few frames.
        // The blast fires 2 hops later, when the hit sits in the middle of the analysis window. Each blast draws
        // a fresh random direction per bin and lasts NOVA-dependent seconds; its envelope (1 - t/len)^3 lands
        // exactly on 0, so the flung partials glide back home and then the sound is exact again.
        {
            double e = 0.0;
            for (int c = 0; c < numCh; ++c)
                for (int i = N - hop; i < N; ++i)
                {
                    // First difference = +6 dB / octave: hits (clicks, snaps, noise) count, bass does not. A bass
                    // note's energy per 10 ms swings with its phase and fired false hits between the real ones.
                    const float v = st[(size_t) c].in[(size_t) ((pos + i) % N)] - st[(size_t) c].in[(size_t) ((pos + i - 1) % N)];
                    e += (double) v * v;
                }
            const double hopE = e / (double) (hop * numCh);
            const double before = 0.25 * (hopHist[0] + hopHist[1] + hopHist[2] + hopHist[3]);
            hopHist[(size_t) novaHist] = hopE;
            novaHist = (novaHist + 1) % 4;
            if (novaRefract > 0) --novaRefract;
            if (cur.nova > 1.0e-3f && novaRefract <= 0 && hopE > 8.5e-9 && hopE > 3.0 * before)
            {
                novaPending = 2;
                novaRefract = (int) std::ceil (0.06f / hopSec);
            }
            if (novaPending > 0 && --novaPending == 0)
            {
                novaAge = 0.0f;
                novaLen = 0.1f + 1.4f * juce::jlimit (0.0f, 1.0f, cur.nova);
                for (int c = 0; c < kMaxCh; ++c)
                    for (auto& d : st[(size_t) c].novaDir)
                        d = noise();
            }
            else
                novaAge += hopSec;
            const float t = novaAge / novaLen;
            blast = (t < 1.0f && cur.nova > 1.0e-3f) ? (1.0f - t) * (1.0f - t) * (1.0f - t) : 0.0f;
            displayBlast.store (blast);
        }
        const float novaDepth = blast * (0.04f + 0.2f * juce::jlimit (0.0f, 1.0f, cur.nova)); // u units (0.24 u = 2.4 oct)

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
            std::fill (tpPow[(size_t) c].begin(), tpPow[(size_t) c].end(), 0.0f);
            std::fill (tpBest[(size_t) c].begin(), tpBest[(size_t) c].end(), 0.0f);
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
                float du = 0.0f, pullSum = 0.0f, keep = 1.0f, coreDom = 0.0f;
                int domHole = -1;
                for (int h = 0; h < nHoles; ++h)
                {
                    const auto& H = holes[(size_t) h];
                    const auto [pull, core] = holePull (H.shape, c, uTrue);
                    if (pull <= 0.0f)
                        continue;
                    du += pull * (H.shape.u - uTrue) + pull * H.shape.wobble * std::sin (H.ph + 7.0f * uTrue);
                    pullSum += pull;
                    keep *= 1.0f - H.shape.swallow * core * f;
                    if (core > coreDom) { coreDom = core; domHole = h; }
                }
                if (pullSum > 1.0f)
                    du /= pullSum;
                du *= f;

                // --- WORMHOLE (v0.4): the deep core of black hole h (and whatever it swallows) leaves
                // through white hole h, transposed by the pitch ratio between the two (it lands on the
                // white hole's pitch). Energy is split, not copied: stay^2 + gone^2 = what came in.
                float mT = 0.0f, uT = 0.0f;
                int destT = c;
                if (wormOn && domHole >= 0)
                {
                    const float tau = worm * coreDom * f;
                    const float stay = m * std::sqrt (1.0f - tau);
                    mT = m * std::sqrt (tau + worm * (1.0f - tau) * (1.0f - keep * keep));
                    m = stay;
                    const auto& H = holes[(size_t) domHole];
                    const auto& X = exits[(size_t) H.index];
                    uT = juce::jlimit (0.0f, 1.0f, uTrue + du + (X.u - H.shape.u));
                    if (numCh > 1 && holeChannel (c, X.y) < 0.5f)
                        destT = 1 - c; // the exit sits on the other channel's half
                }
                m *= keep;

                // --- NOVA: on a hit every partial is flung by a random amount, then glides home ---
                if (novaDepth > 0.0f)
                    du += novaDepth * s.novaDir[kk];

                // --- WHITE HOLES (v0.4): push away from their pitch. Each bin goes UP by the push P
                // (share `up`) and DOWN by P (share 1 - up). Far above a hole up = 1, far below up = 0,
                // right on it 50 / 50: a tone sitting on a white hole is torn into two tones.
                float pushU = 0.0f, pushD = 0.0f, up = 1.0f;
                if (nWhites > 0)
                {
                    const float uIn = uTrue + du;
                    float bestP = 0.0f, bestUp = 1.0f, softSum = 0.0f;
                    for (int w = 0; w < nWhites; ++w)
                    {
                        const auto [P, wu] = whitePush (whites[(size_t) w], c, uIn);
                        if (P > bestP)
                        {
                            softSum += bestP * (2.0f * bestUp - 1.0f); // the previous best becomes "another" hole
                            bestP = P; bestUp = wu;
                        }
                        else
                            softSum += P * (2.0f * wu - 1.0f);
                    }
                    if (bestP > 1.0e-7f)
                    {
                        pushU = softSum + bestP;
                        pushD = softSum - bestP;
                        up = bestUp;
                    }
                    else
                        pushU = pushD = softSum;
                }

                // --- WHIRLPOOL: angle offset turning faster near the center -------------------
                float& turn = s.turn[kk];
                if (std::abs (whirlRate) > 0.0f || std::abs (turn) > 0.0f)
                {
                    const float spinW = 0.1f + 0.9f * juce::jlimit (0.0f, 1.0f, 1.0f - std::hypot (tx - cx, ty - cy));
                    turn = wrapPi (turn + whirlRate * spinW);
                    turn -= turn * whirlRelax;
                    if (std::abs (turn) < 1.0e-4f) turn = 0.0f;
                }

                // Where does a branch land? (half, u) after pull + push + rotation -> shift in bins.
                auto land = [&] (float duTotal, int& dest) -> float
                {
                    dest = c;
                    double u1 = juce::jlimit (0.0, 1.0, (double) uTrue + (double) duTotal);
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
                    const bool movedHere = std::abs (shiftU) >= 1.0e-6 || dest != c;
                    const float ratio = movedHere ? (float) std::pow (1000.0, shiftU) : 1.0f;
                    return tf * ratio - tf; // in bins
                };
                int dest = c, dest2 = c;
                const float shift = land (du + pushU, dest);
                const bool moved = std::abs (shift) > 0.0f || dest != c;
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
                // The DOWN branch of the white holes (own phase offset so it stays a clean tone too).
                float shift2 = 0.0f;
                if (nWhites > 0)
                {
                    shift2 = land (du + pushD, dest2);
                    s.offset2[kk] = wrapPi (s.offset2[kk] + expect * shift2);
                }
                else
                    s.offset2[kk] *= 0.8f;
                // The wormhole branch.
                float shiftT = 0.0f;
                if (mT > 0.0f)
                {
                    shiftT = tf * (float) std::pow (1000.0, (double) uT - (double) uTrue) - tf;
                    s.offsetT[kk] = wrapPi (s.offsetT[kk] + expect * shiftT);
                }
                else
                    s.offsetT[kk] *= 0.8f;

                binGain[kk] = m;
                binHarm[kk] = harm;
                binShift[kk] = shift;
                binDest[kk] = dest;
                binUp[kk] = up;
                binShift2[kk] = shift2;
                binDest2[kk] = dest2;
                binTGain[kk] = mT;
                binTShift[kk] = shiftT;
                binTDest[kk] = destT;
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
                lockedOffset2[kk] = s.offset2[pp];
                lockedOffsetT[kk] = s.offsetT[pp];
            }
            for (int k = 1; k < nb - 1; ++k)
            {
                const auto kk = (size_t) k;
                const int p = peakOf[kk] < 0 ? k : peakOf[kk];
                const auto pp = (size_t) p;
                const bool locked = binDissolve[kk] <= 0.0f;
                if (locked)
                    s.offset[kk] = lockedOffset[kk]; // the region carries its peak's rotation into the next frame
                s.offset2[kk] = lockedOffset2[kk];
                s.offsetT[kk] = lockedOffsetT[kk];
                const auto q = locked ? pp : kk; // whose move this bin follows

                // Wormhole: what left through the white hole (to the transit delay, see below).
                if (binTGain[kk] > 0.0f)
                {
                    const int jt = k + (int) std::lround (binTShift[pp]);
                    depositTo (tpPow, tpBest, tpPhase, binTDest[pp], jt, binTGain[kk], phs[kk] + s.offsetT[kk]);
                }
                const float m = binGain[kk];
                if (m <= 0.0f)
                    continue;
                const float upShare = binUp[q];
                // UP branch (the only one without white holes).
                if (upShare > 1.0e-6f)
                {
                    const float mu = upShare >= 1.0f ? m : m * std::sqrt (upShare);
                    const int j = k + (int) std::lround (binShift[q]);
                    const float ph = phs[kk] + s.offset[kk];
                    const int dest = binDest[q];
                    deposit (dest, j, mu, ph);
                    if (binHarm[kk] > 0.0f)
                    {
                        deposit (dest, j * 2, mu * binHarm[kk], 2.0f * ph);
                        deposit (dest, j * 3, mu * binHarm[kk] * 0.5f, 3.0f * ph);
                    }
                }
                // DOWN branch (white holes only).
                if (upShare < 1.0f - 1.0e-6f)
                {
                    const float md = m * std::sqrt (1.0f - upShare);
                    const int j = k + (int) std::lround (binShift2[q]);
                    const float ph = phs[kk] + s.offset2[kk];
                    const int dest = binDest2[q];
                    deposit (dest, j, md, ph);
                    if (binHarm[kk] > 0.0f)
                    {
                        deposit (dest, j * 2, md * binHarm[kk], 2.0f * ph);
                        deposit (dest, j * 3, md * binHarm[kk] * 0.5f, 3.0f * ph);
                    }
                }
            }
        }

        // Wormhole transit: what left through the white holes this frame goes into a ring of frames and
        // comes out TRANSIT seconds later (0 = now). Frames keep their order, so a steady tone stays steady.
        if (wormOn)
            ringLive = ringLen;
        if (ringLive > 0)
        {
            --ringLive;
            const int delay = juce::jlimit (0, ringLen - 1, (int) std::lround (cur.transit * sr / hop));
            for (int c = 0; c < numCh; ++c)
            {
                auto& slotA = ringAmp[(size_t) ringPos][(size_t) c];
                auto& slotP = ringPh[(size_t) ringPos][(size_t) c];
                for (int j = 1; j < nb - 1; ++j)
                {
                    slotA[(size_t) j] = std::sqrt (tpPow[(size_t) c][(size_t) j]);
                    slotP[(size_t) j] = tpPhase[(size_t) c][(size_t) j];
                }
                const int readPos = (ringPos - delay + ringLen) % ringLen;
                const auto& rA = ringAmp[(size_t) readPos][(size_t) c];
                const auto& rP = ringPh[(size_t) readPos][(size_t) c];
                for (int j = 1; j < nb - 1; ++j)
                    if (rA[(size_t) j] > 0.0f)
                        deposit (c, j, rA[(size_t) j], rP[(size_t) j]);
            }
            ringPos = (ringPos + 1) % ringLen;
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

    void deposit (int c, int j, float m, float ph) { depositTo (outPow, outBest, outPhase, c, j, m, ph); }

    using Spec = std::array<std::vector<float>, kMaxCh>;
    void depositTo (Spec& pow, Spec& bestOf, Spec& phase, int c, int j, float m, float ph)
    {
        if (j < 1 || j >= nb - 1)
            return;
        auto& best = bestOf[(size_t) c][(size_t) j];
        pow[(size_t) c][(size_t) j] += m * m; // power sum: bins collapsing into one stay level-sane
        if (m > best)
        {
            best = m;
            phase[(size_t) c][(size_t) j] = ph;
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
    // v0.4: white holes' DOWN branch, wormhole branch (per bin), their locked offsets.
    std::vector<float> binUp, binShift2, binTGain, binTShift, lockedOffset2, lockedOffsetT;
    std::vector<int> binDest2, binTDest;
    std::array<std::pair<float, float>, 6> holePos {}; // effective (orbiting) positions this frame
    std::array<double, 6> orbitPhase {};
    // Wormhole: this frame's teleported spectrum (deposit scratch) + the transit ring of frames.
    std::array<std::vector<float>, kMaxCh> tpPow, tpBest, tpPhase;
    std::vector<std::array<std::vector<float>, kMaxCh>> ringAmp, ringPh;
    int ringLen = 1, ringPos = 0, ringLive = 0;
    // NOVA onset detector + blast.
    float blast = 0.0f, novaAge = 1.0e9f, novaLen = 1.0f;
    int novaRefract = 0, novaPending = 0, novaHist = 0;
    std::array<double, 4> hopHist {}; // input energy of the last 4 hops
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
