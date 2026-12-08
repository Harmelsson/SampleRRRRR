#pragma once
// Strand — analysis: recording -> partials (+ residual + background spectrogram).
//
// Classic sinusoidal modelling (McAulay/Quatieri):
//   1. Short overlapping windows of the sound are turned into spectra (FFT).
//   2. In every spectrum the peaks are found, with their exact frequency (parabola through the
//      three bins around the maximum) and amplitude.
//   3. Peaks of neighbouring windows that are close in pitch are joined into tracks = partials.
//      Short-lived tracks are mostly noise and are dropped.
//   4. Residual: the spectra are re-synthesised with the bins around every kept partial removed,
//      leaving breath / consonants / hiss as ordinary audio.
// Runs on a background thread (never the audio thread); `shouldStop` lets a newer request cancel it.
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <functional>
#include <numeric>
#include "StrandModel.h"

namespace strand
{
struct AnalysisOptions
{
    float floorDb = -62.0f;       // peaks this far below the loudest partial are ignored
    float frameFloorDb = -48.0f;  // ...and this far below the loudest peak of the same moment
    int   maxPeaks = 72;          // per moment
    float minSeconds = 0.045f;    // shorter tracks are treated as noise
    float linkSemitones = 0.5f;   // how far a partial may move between two frames and stay "the same"
    int   maxSleep = 2;           // frames a partial may vanish and still be continued
    float minHz = 45.0f, maxHz = 16000.0f;
};

/// The melody (v0.2.0): the fundamental's pitch at every frame, found from the partials with a
/// "harmonic sieve". Candidates are the low partials themselves and 1/2, 1/3 of them (a missing
/// fundamental, as in a phone voice). Each candidate scores the loudness of all partials that sit
/// near one of its whole-number multiples. Lower candidates match just as well (every harmonic of
/// 200 Hz is also a harmonic of 100 Hz), so the HIGHEST candidate within 85 % of the best score
/// wins: that avoids "an octave too low" mistakes. Unclear frames hold the nearest clear value.
inline void detectMelody (Model& m, const std::vector<std::vector<std::uint16_t>>& lists)
{
    const int n = m.numFrames;
    m.f0.assign ((size_t) n, m.basePitch);
    m.voiced.assign ((size_t) n, 0);
    std::vector<float> raw ((size_t) n, 0.0f);
    struct P { float pitch, amp; };
    std::vector<P> ps;
    std::vector<float> cands;
    const float tolOct = 0.035f; // ~40 cents
    for (int f = 0; f < n; ++f)
    {
        ps.clear();
        float total = 0.0f, mx = 0.0f;
        for (auto i : lists[(size_t) f])
        {
            const float a = m.tracks[i].ampAt (f);
            if (a <= 0.0f) continue;
            ps.push_back ({ m.tracks[i].pitchAt (f), a });
            total += a; mx = std::max (mx, a);
        }
        if (ps.size() < 1 || mx <= 0.0f) continue;
        std::sort (ps.begin(), ps.end(), [] (const P& a, const P& b) { return a.pitch < b.pitch; });
        cands.clear();
        int taken = 0;
        for (const auto& p : ps)
        {
            if (p.amp < 0.1f * mx) continue;
            for (int div = 1; div <= 3; ++div)
            {
                const float c = p.pitch - std::log2 ((float) div);
                if (c >= std::log2 (40.0f)) cands.push_back (c);
            }
            if (++taken >= 6) break;
        }
        float best = 0.0f;
        std::vector<std::pair<float, float>> scored; // candidate, score
        for (float c : cands)
        {
            float sc = 0.0f;
            for (const auto& p : ps)
            {
                const float r = std::exp2 (p.pitch - c);
                const float h = std::round (r);
                if (h < 1.0f || h > 24.0f) continue;
                const float dev = std::abs (std::log2 (r / h));
                if (dev < tolOct) sc += p.amp * (1.0f - dev / tolOct);
            }
            scored.push_back ({ c, sc });
            best = std::max (best, sc);
        }
        if (best < 0.45f * total) continue; // no clear pitch (noise, chord, breath)
        float pick = -1.0f;
        for (auto& [c, sc] : scored)
            if (sc >= 0.85f * best && c > pick) pick = c;
        raw[(size_t) f] = pick;
        m.voiced[(size_t) f] = 1;
    }
    // A "pitch" that lasts only a few frames is a breath or click that happened to look harmonic:
    // pitched stretches shorter than ~25 ms are treated as unclear.
    {
        const int minRun = std::max (3, (int) std::ceil (0.025 * m.sampleRate / m.hop));
        for (int f = 0; f < n;)
        {
            if (! m.voiced[(size_t) f]) { ++f; continue; }
            int e = f;
            while (e < n && m.voiced[(size_t) e]) ++e;
            if (e - f < minRun) std::fill (m.voiced.begin() + f, m.voiced.begin() + e, (std::uint8_t) 0);
            f = e;
        }
    }
    // Remove single-frame octave jumps: median of 5 over the voiced frames.
    for (int f = 0; f < n; ++f)
    {
        if (! m.voiced[(size_t) f]) continue;
        float w[5]; int k = 0;
        for (int d = -2; d <= 2; ++d)
        {
            const int g = f + d;
            if (g >= 0 && g < n && m.voiced[(size_t) g]) w[k++] = raw[(size_t) g];
        }
        for (int x = 1; x < k; ++x) // insertion sort (at most 5 values)
            for (int y = x; y > 0 && w[y - 1] > w[y]; --y) std::swap (w[y - 1], w[y]);
        m.f0[(size_t) f] = w[k / 2];
    }
    // Fill unclear frames with the nearest clear value (held before / after).
    int lastVoiced = -1;
    for (int f = 0; f < n; ++f)
    {
        if (m.voiced[(size_t) f]) { lastVoiced = f; continue; }
        if (lastVoiced >= 0) m.f0[(size_t) f] = m.f0[(size_t) lastVoiced];
    }
    // Centre of the melody (pivot of MELODY %): median over the clear frames.
    {
        std::vector<float> v;
        for (int f = 0; f < n; ++f) if (m.voiced[(size_t) f]) v.push_back (m.f0[(size_t) f]);
        if (! v.empty()) { std::nth_element (v.begin(), v.begin() + (long) (v.size() / 2), v.end()); m.melodyCentre = v[v.size() / 2]; }
        else m.melodyCentre = m.basePitch;
    }
    int firstVoiced = -1;
    for (int f = 0; f < n; ++f) if (m.voiced[(size_t) f]) { firstVoiced = f; break; }
    if (firstVoiced > 0)
        for (int f = 0; f < firstVoiced; ++f) m.f0[(size_t) f] = m.f0[(size_t) firstVoiced];
}

inline std::shared_ptr<Model> analyse (const float* x, int n, double sampleRate,
                                       const AnalysisOptions& opt = {},
                                       const std::function<bool()>& shouldStop = {},
                                       const std::function<void (float)>& progress = {})
{
    auto model = std::make_shared<Model>();
    model->sampleRate = sampleRate;

    // Window ~46 ms: long enough to separate the overtones of a low voice (~90 Hz), short enough
    // to follow speech. The FFT is twice as long (zero padding) for more precise peak positions.
    // (1024 samples at 22 kHz, 2048 at 44.1/48 kHz, 4096 at 88/96 kHz.)
    const int W = 1 << std::clamp ((int) std::round (std::log2 (sampleRate * 0.0445)), 9, 13);
    const int M = W * 2;
    const int hop = W / 8;
    const int order = (int) std::round (std::log2 ((double) M));
    const int numFrames = std::max (1, n / hop + 1);
    model->hop = hop;
    model->numFrames = numFrames;
    model->residual.assign ((size_t) std::max (0, n), 0.0f);

    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) W);
    double windowSum = 0.0;
    for (int i = 0; i < W; ++i)
    {
        // Blackman window: its side lobes are 58 dB down. (A Hann window's are only 31 dB down and
        // were picked up as phantom partials next to every loud real one.)
        const float ph = juce::MathConstants<float>::twoPi * (float) i / (float) W;
        window[(size_t) i] = 0.42f - 0.5f * std::cos (ph) + 0.08f * std::cos (2.0f * ph);
        windowSum += window[(size_t) i];
    }
    const float ampScale = (float) (2.0 / windowSum); // |bin| -> amplitude of the sine behind it
    const double binHz = sampleRate / (double) M;

    auto loadFrame = [&] (int frame, std::vector<float>& buf)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        const int first = frame * hop - W / 2; // frame is centred on sample frame*hop
        for (int i = 0; i < W; ++i)
        {
            const int s = first + i;
            if (s >= 0 && s < n) buf[(size_t) i] = x[s] * window[(size_t) i];
        }
    };

    // ---- spectrogram picture ---------------------------------------------------------------
    const int specW = std::min (numFrames, 1100), specH = 220;
    model->specW = specW; model->specH = specH;
    model->specHi = std::log2 ((float) std::min (16000.0, sampleRate * 0.47));
    std::vector<float> specF ((size_t) (specW * specH), 0.0f);
    std::vector<int> rowBin0 ((size_t) specH), rowBin1 ((size_t) specH);
    for (int r = 0; r < specH; ++r)
    {
        const float p0 = model->specLo + (model->specHi - model->specLo) * (float) r / (float) specH;
        const float p1 = model->specLo + (model->specHi - model->specLo) * (float) (r + 1) / (float) specH;
        rowBin0[(size_t) r] = std::clamp ((int) (std::exp2 (p0) / binHz), 1, M / 2 - 1);
        rowBin1[(size_t) r] = std::clamp ((int) (std::exp2 (p1) / binHz), rowBin0[(size_t) r], M / 2 - 1);
    }

    // ---- pass 1: peaks per frame -----------------------------------------------------------
    struct Peak { float pitch, amp; };
    std::vector<std::vector<Peak>> peaks ((size_t) numFrames);
    std::vector<float> buf ((size_t) (2 * M));
    float globalMax = 1.0e-9f;
    const int kLo = std::max (2, (int) (opt.minHz / binHz));
    const int kHi = std::min (M / 2 - 2, (int) (std::min ((double) opt.maxHz, sampleRate * 0.45) / binHz));

    for (int f = 0; f < numFrames; ++f)
    {
        if (shouldStop && shouldStop()) return nullptr;
        if (progress && (f & 63) == 0) progress (0.6f * (float) f / (float) numFrames);
        loadFrame (f, buf);
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        const float* mag = buf.data();

        const int col = std::min (specW - 1, (int) ((long long) f * specW / numFrames));
        for (int r = 0; r < specH; ++r)
        {
            float m = 0.0f;
            for (int k = rowBin0[(size_t) r]; k <= rowBin1[(size_t) r]; ++k) m = std::max (m, mag[k]);
            auto& cell = specF[(size_t) (r * specW + col)];
            cell = std::max (cell, m * ampScale);
        }

        auto& out = peaks[(size_t) f];
        float frameMax = 0.0f;
        for (int k = kLo; k <= kHi; ++k)
        {
            const float m = mag[k];
            if (m > mag[k - 1] && m >= mag[k + 1] && m * ampScale > 1.0e-5f)
            {
                // Parabola through the three points in dB: the true peak sits between bins.
                const float a = 20.0f * std::log10 (std::max (mag[k - 1], 1.0e-12f));
                const float b = 20.0f * std::log10 (m);
                const float c = 20.0f * std::log10 (std::max (mag[k + 1], 1.0e-12f));
                const float denom = a - 2.0f * b + c;
                const float d = std::abs (denom) > 1.0e-9f ? std::clamp (0.5f * (a - c) / denom, -0.5f, 0.5f) : 0.0f;
                const float peakDb = b - 0.25f * (a - c) * d;
                const float amp = std::pow (10.0f, peakDb / 20.0f) * ampScale;
                out.push_back ({ (float) std::log2 (((double) k + (double) d) * binHz), amp });
                frameMax = std::max (frameMax, amp);
            }
        }
        const float frameFloor = frameMax * std::pow (10.0f, opt.frameFloorDb / 20.0f);
        out.erase (std::remove_if (out.begin(), out.end(), [&] (const Peak& p) { return p.amp < frameFloor; }), out.end());
        if ((int) out.size() > opt.maxPeaks)
        {
            std::nth_element (out.begin(), out.begin() + opt.maxPeaks, out.end(), [] (const Peak& p, const Peak& q) { return p.amp > q.amp; });
            out.resize ((size_t) opt.maxPeaks);
        }
        std::sort (out.begin(), out.end(), [] (const Peak& p, const Peak& q) { return p.pitch < q.pitch; });
        globalMax = std::max (globalMax, frameMax);
    }

    // Picture: dB relative to the loudest partial, 0..255 over an 80 dB range.
    model->spec.resize (specF.size());
    for (size_t i = 0; i < specF.size(); ++i)
    {
        const float db = 20.0f * std::log10 (std::max (specF[i], 1.0e-9f) / globalMax);
        model->spec[i] = (std::uint8_t) std::clamp ((db + 80.0f) / 80.0f * 255.0f, 0.0f, 255.0f);
    }

    // ---- tracking: join peaks into partials ---------------------------------------------------
    const float floorAmp = globalMax * std::pow (10.0f, opt.floorDb / 20.0f);
    const float tol = opt.linkSemitones / 12.0f;
    const int minFrames = std::max (3, (int) std::ceil (opt.minSeconds * sampleRate / hop));

    struct Live { Track t; int sleep = 0; };
    std::vector<Live> live;
    std::vector<Track> done;
    auto finish = [&] (Live& l)
    {
        if (l.t.length() >= minFrames)
        {
            float peak = 0.0f;
            for (float a : l.t.amp) peak = std::max (peak, a);
            if (peak >= floorAmp * 2.0f) { l.t.peakAmp = peak; done.push_back (std::move (l.t)); }
        }
    };

    struct Pair { float dist; int li, pi; };
    std::vector<Pair> pairs;
    std::vector<char> peakUsed, liveUsed;
    for (int f = 0; f < numFrames; ++f)
    {
        if (shouldStop && shouldStop()) return nullptr;
        auto& pk = peaks[(size_t) f];
        pk.erase (std::remove_if (pk.begin(), pk.end(), [&] (const Peak& p) { return p.amp < floorAmp; }), pk.end());

        // All (live partial, peak) pairs within reach, nearest first; each side is used once.
        pairs.clear();
        for (int li = 0; li < (int) live.size(); ++li)
        {
            const float last = live[(size_t) li].t.pitch.back();
            auto lo = std::lower_bound (pk.begin(), pk.end(), last - tol, [] (const Peak& p, float v) { return p.pitch < v; });
            for (auto it = lo; it != pk.end() && it->pitch <= last + tol; ++it)
                pairs.push_back ({ std::abs (it->pitch - last), li, (int) (it - pk.begin()) });
        }
        std::sort (pairs.begin(), pairs.end(), [] (const Pair& a, const Pair& b) { return a.dist < b.dist; });
        peakUsed.assign (pk.size(), 0);
        liveUsed.assign (live.size(), 0);
        for (const auto& pr : pairs)
        {
            if (liveUsed[(size_t) pr.li] || peakUsed[(size_t) pr.pi]) continue;
            liveUsed[(size_t) pr.li] = 1; peakUsed[(size_t) pr.pi] = 1;
            auto& l = live[(size_t) pr.li];
            const Peak& p = pk[(size_t) pr.pi];
            // The partial was missing for a few frames: bridge the hole with a straight line.
            const float p0 = l.t.pitch.back(), a0 = l.t.amp.back();
            for (int g = 1; g <= l.sleep; ++g)
            {
                const float w = (float) g / (float) (l.sleep + 1);
                l.t.pitch.push_back (p0 + (p.pitch - p0) * w);
                l.t.amp.push_back (a0 + (p.amp - a0) * w);
            }
            l.sleep = 0;
            l.t.pitch.push_back (p.pitch);
            l.t.amp.push_back (p.amp);
        }
        for (int li = (int) live.size() - 1; li >= 0; --li)
            if (! liveUsed[(size_t) li] && ++live[(size_t) li].sleep > opt.maxSleep)
            {
                finish (live[(size_t) li]);
                live.erase (live.begin() + li);
            }
        for (int pi = 0; pi < (int) pk.size(); ++pi)
            if (! peakUsed[(size_t) pi])
            {
                Live l;
                l.t.start = f;
                l.t.pitch.push_back (pk[(size_t) pi].pitch);
                l.t.amp.push_back (pk[(size_t) pi].amp);
                live.push_back (std::move (l));
            }
    }
    for (auto& l : live) finish (l);
    peaks.clear();

    // Too many partials: keep the ones carrying the most energy.
    if ((int) done.size() > kMaxTracks)
    {
        auto energy = [] (const Track& t) { double e = 0.0; for (float a : t.amp) e += (double) a * a; return e; };
        std::vector<std::pair<double, int>> order2;
        for (int i = 0; i < (int) done.size(); ++i) order2.push_back ({ energy (done[(size_t) i]), i });
        std::nth_element (order2.begin(), order2.begin() + kMaxTracks, order2.end(), [] (auto& a, auto& b) { return a.first > b.first; });
        std::vector<Track> kept;
        for (int i = 0; i < kMaxTracks; ++i) kept.push_back (std::move (done[(size_t) order2[(size_t) i].second]));
        done = std::move (kept);
    }
    // A fixed order (start time, then pitch), so "partial number 17" means the same thing every
    // time the same file is analysed: hand edits are stored by this number.
    std::sort (done.begin(), done.end(), [] (const Track& a, const Track& b)
    {
        return a.start != b.start ? a.start < b.start : a.pitch.front() < b.pitch.front();
    });
    for (int i = 0; i < (int) done.size(); ++i)
    {
        auto& t = done[(size_t) i];
        double wsum = 0.0, psum = 0.0;
        for (int k = 0; k < t.length(); ++k) { wsum += t.amp[(size_t) k]; psum += (double) t.amp[(size_t) k] * t.pitch[(size_t) k]; }
        t.centre = wsum > 0.0 ? (float) (psum / wsum) : t.pitch.front();
        const std::uint32_t h = (std::uint32_t) i * 2654435761u + 12345u;
        t.phase0 = (float) (h >> 8) / (float) (1u << 24) * juce::MathConstants<float>::twoPi;
        t.bus = i & 1;
    }
    model->tracks = std::move (done);

    // ---- who sounds when ------------------------------------------------------------------
    {
        std::vector<std::vector<std::uint16_t>> lists ((size_t) numFrames);
        for (int i = 0; i < (int) model->tracks.size(); ++i)
        {
            const auto& t = model->tracks[(size_t) i];
            for (int f = std::max (0, t.start - 1); f <= std::min (numFrames - 1, t.end()); ++f)
                lists[(size_t) f].push_back ((std::uint16_t) i);
        }
        model->frameOffsets.assign ((size_t) numFrames + 1, 0);
        for (int f = 0; f < numFrames; ++f)
        {
            auto& l = lists[(size_t) f];
            if ((int) l.size() > kMaxPerFrame)
            {
                std::nth_element (l.begin(), l.begin() + kMaxPerFrame, l.end(), [&] (std::uint16_t a, std::uint16_t b)
                {
                    return model->tracks[a].peakAmp > model->tracks[b].peakAmp;
                });
                l.resize ((size_t) kMaxPerFrame);
            }
            model->frameOffsets[(size_t) f] = (int) model->frameTracks.size();
            model->frameTracks.insert (model->frameTracks.end(), l.begin(), l.end());
        }
        model->frameOffsets[(size_t) numFrames] = (int) model->frameTracks.size();

        // Rough fundamental: at each moment the lowest partial that is reasonably loud; then the
        // loudness-weighted median over time.
        std::vector<std::pair<float, float>> lows; // pitch, weight
        for (int f = 0; f < numFrames; ++f)
        {
            float mx = 0.0f;
            for (auto i : lists[(size_t) f]) mx = std::max (mx, model->tracks[i].ampAt (f));
            if (mx <= 0.0f) continue;
            float low = 1.0e9f;
            for (auto i : lists[(size_t) f])
                if (model->tracks[i].ampAt (f) >= 0.2f * mx) low = std::min (low, model->tracks[i].pitchAt (f));
            if (low < 1.0e8f) lows.push_back ({ low, mx });
        }
        if (! lows.empty())
        {
            std::sort (lows.begin(), lows.end());
            double total = 0.0, acc = 0.0;
            for (auto& l : lows) total += l.second;
            for (auto& l : lows) { acc += l.second; if (acc >= total * 0.5) { model->basePitch = l.first; break; } }
        }

        detectMelody (*model, lists);
    }
    model->allocateDrawing();

    // ---- pass 2: residual = the sound with every kept partial cut out of the spectrum --------------
    {
        std::vector<float> mask ((size_t) (M / 2 + 1));
        std::vector<float> norm (model->residual.size(), 0.0f);
        for (int f = 0; f < numFrames; ++f)
        {
            if (shouldStop && shouldStop()) return nullptr;
            if (progress && (f & 63) == 0) progress (0.6f + 0.4f * (float) f / (float) numFrames);
            loadFrame (f, buf);
            fft.performRealOnlyForwardTransform (buf.data(), false);
            std::fill (mask.begin(), mask.end(), 1.0f);
            for (int q = model->frameOffsets[(size_t) f]; q < model->frameOffsets[(size_t) f + 1]; ++q)
            {
                const auto& t = model->tracks[model->frameTracks[(size_t) q]];
                if (f < t.start || f > t.end()) continue;
                const int centreBin = (int) std::round (std::exp2 ((double) t.pitchAt (f)) / binHz);
                for (int d = -7; d <= 7; ++d) // Blackman main lobe with 2x zero padding = +-6 bins
                {
                    const int k = centreBin + d;
                    if (k >= 0 && k <= M / 2) mask[(size_t) k] = std::min (mask[(size_t) k], std::abs (d) == 7 ? 0.5f : 0.0f);
                }
            }
            for (int k = 0; k <= M / 2; ++k)
            {
                const float m = mask[(size_t) k];
                buf[(size_t) (2 * k)] *= m; buf[(size_t) (2 * k + 1)] *= m;
                if (k > 0 && k < M / 2) { buf[(size_t) (2 * (M - k))] *= m; buf[(size_t) (2 * (M - k) + 1)] *= m; }
            }
            fft.performRealOnlyInverseTransform (buf.data());
            const int first = f * hop - W / 2;
            for (int i = 0; i < W; ++i)
            {
                const int s = first + i;
                if (s < 0 || s >= n) continue;
                model->residual[(size_t) s] += buf[(size_t) i] * window[(size_t) i];
                norm[(size_t) s] += window[(size_t) i] * window[(size_t) i];
            }
        }
        for (size_t i = 0; i < norm.size(); ++i)
            model->residual[i] = norm[i] > 0.05f ? model->residual[i] / norm[i] : 0.0f;
    }
    if (progress) progress (1.0f);
    return model;
}

/// The built-in demo sound, so the plugin makes sound (and can be tested) before any file is
/// loaded: ~3.5 s of a synthetic "voice" singing a slow glide through a few vowels, with vibrato
/// and a breathy start. Pulse train -> three moving formant filters.
inline std::vector<float> makeDemoSound (double sr)
{
    const int n = (int) (sr * 3.5);
    std::vector<float> out ((size_t) n, 0.0f);
    struct Formants { float f1, f2, f3; };
    const Formants vowels[] = { { 730, 1090, 2440 }, { 530, 1840, 2480 }, { 270, 2290, 3010 }, { 570, 840, 2410 }, { 300, 870, 2240 } };
    struct Reson { float y1 = 0, y2 = 0; };
    Reson rs[3];
    double phase = 0.0;
    std::uint32_t rng = 22222u;
    for (int i = 0; i < n; ++i)
    {
        const double t = (double) i / sr;
        const double u = t / 3.5;
        // Pitch: starts on ~A2, slides up a fifth-and-a-bit, deliberately BETWEEN the piano keys.
        const double semis = 0.35 + 7.3 * (0.5 - 0.5 * std::cos (u * juce::MathConstants<double>::pi)) + 0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.2 * t) * std::min (1.0, t);
        const double f0 = 110.0 * std::exp2 (semis / 12.0);
        phase += f0 / sr;
        if (phase >= 1.0) phase -= 1.0;
        // Band-limited-ish glottal pulse: a few dozen harmonics with a -12 dB/oct roll-off.
        double src = 0.0;
        const int harmonics = std::min (40, (int) (sr * 0.4 / f0));
        for (int h = 1; h <= harmonics; ++h) src += std::sin (2.0 * juce::MathConstants<double>::pi * phase * h) / (double) h;
        rng = rng * 1664525u + 1013904223u;
        const double noise = ((double) (rng >> 8) / (double) (1u << 24) - 0.5);
        const double breath = t < 0.12 ? 1.0 : 0.06;
        const double voiced = std::clamp ((t - 0.06) / 0.08, 0.0, 1.0);
        double s = 0.25 * src * voiced + noise * breath * 0.5;

        const double vp = u * 4.0;
        const int v0 = std::min (3, (int) vp);
        const float vf = (float) (vp - v0);
        const float fs[3] = { vowels[v0].f1 + (vowels[v0 + 1].f1 - vowels[v0].f1) * vf,
                              vowels[v0].f2 + (vowels[v0 + 1].f2 - vowels[v0].f2) * vf,
                              vowels[v0].f3 + (vowels[v0 + 1].f3 - vowels[v0].f3) * vf };
        double y = 0.0;
        for (int k = 0; k < 3; ++k)
        {
            const double bw = 70.0 + 40.0 * k;
            const double r = std::exp (-juce::MathConstants<double>::pi * bw / sr);
            const double c = 2.0 * r * std::cos (2.0 * juce::MathConstants<double>::pi * fs[k] / sr);
            const double v = s * (1.0 - r) + c * rs[k].y1 - r * r * rs[k].y2;
            rs[k].y2 = rs[k].y1; rs[k].y1 = (float) v;
            y += v * (k == 0 ? 1.0 : 0.6);
        }
        const double env = std::min (1.0, t / 0.03) * std::min (1.0, (3.5 - t) / 0.25);
        out[(size_t) i] = (float) (y * env);
    }
    float peak = 1.0e-6f;
    for (float v : out) peak = std::max (peak, std::abs (v));
    for (float& v : out) v *= 0.5f / peak;
    return out;
}
} // namespace strand
