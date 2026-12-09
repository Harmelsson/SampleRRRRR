#pragma once
// Strand — the analysed sound ("model") and the pitch maths shared by the audio engine and the view.
//
// A recording is taken apart into PARTIALS: single sine waves that live for a while, each with its
// own pitch curve and loudness curve over time (a voice has dozens at once: the overtones). The
// engine plays the sound back by running one sine oscillator per partial, which is what makes
// every overtone individually movable: retuning the sound is just changing numbers before the
// oscillators read them. What sine waves cannot describe (breath, consonants, hiss) is kept as a
// separate "residual" recording and mixed back in.
//
// Units: pitch is log2(Hz) ("octaves") everywhere, so transposing is an addition and a scale grid
// is a rounding.
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace strand
{
constexpr int kMaxTracks   = 4096; // partials kept per sound (the quietest are dropped beyond this)
constexpr int kMaxPerFrame = 128;  // partials sounding at the same moment (CPU bound per voice)
constexpr int kMaxDrawn    = 64;   // partials the user can draw by hand (v0.2.0, "draw the overtones")
/// Every partial has a SLOT number: detected partials are 0..tracks.size()-1, hand-drawn partial d
/// is kMaxTracks + d. Hand edits (move, level, mute) and the engine's oscillators are indexed by slot,
/// so drawn partials can be selected, moved, muted and snapped exactly like detected ones.
constexpr int kMaxSlots    = kMaxTracks + kMaxDrawn;
constexpr int kMaxScaleNotes = 256; // notes per period of an imported Scala scale

/// Where the scale grid is anchored: MIDI note 60. For 12-EDO this gives the normal A = 440 Hz grid.
inline const float kGridAnchor = std::log2 (261.6255653f);

/// One partial: a sine that exists from frame `start` for `pitch.size()` analysis frames.
struct Track
{
    int start = 0;
    std::vector<float> pitch; // log2(Hz) per frame
    std::vector<float> amp;   // linear amplitude per frame (1.0 = full scale sine)
    float centre = 0.0f;      // loudness-weighted average pitch: "which note is this partial on"
    float peakAmp = 0.0f;
    float phase0 = 0.0f;      // start phase (pseudo-random but fixed, so every playback is identical)
    int   bus = 0;            // 0/1: which side this partial goes to when WIDTH is turned up

    int length() const noexcept { return (int) pitch.size(); }
    int end() const noexcept { return start + length() - 1; }
    /// Amplitude at a frame; silent outside the partial's life (this is what fades it in and out).
    float ampAt (int frame) const noexcept
    {
        const int i = frame - start;
        return (i < 0 || i >= length()) ? 0.0f : amp[(size_t) i];
    }
    /// Pitch at a frame; holds the first/last value outside the partial's life.
    float pitchAt (int frame) const noexcept
    {
        const int i = frame - start;
        return pitch[(size_t) (i < 0 ? 0 : (i >= length() ? length() - 1 : i))];
    }
};

/// What the user did to single partials by hand. Written by the UI, read by the audio thread while
/// it plays, hence atomics (no locks on the audio thread).
struct Edits
{
    enum Flag : int { mute = 1, noSnap = 2 };
    std::array<std::atomic<float>, kMaxSlots> offset; // semitones (100 cents), moved before snapping
    std::array<std::atomic<float>, kMaxSlots> gain;   // linear loudness factor
    std::array<std::atomic<int>, kMaxSlots> flags;

    Edits() { clear(); }
    void clear()
    {
        for (auto& o : offset) o.store (0.0f);
        for (auto& g : gain) g.store (1.0f);
        for (auto& f : flags) f.store (0);
    }
    bool isEdited (int i) const
    {
        return std::abs (offset[(size_t) i].load()) > 1.0e-4f || std::abs (gain[(size_t) i].load() - 1.0f) > 1.0e-4f || flags[(size_t) i].load() != 0;
    }
};

/// A partial drawn by hand with the PARTIAL PEN (v0.2.0). It is written by the UI while the audio
/// thread plays it, so everything is atomic: the pen writes the pitch of each frame it crosses and
/// then widens start/end; the engine reads start/end first. Empty when start < 0.
struct DrawnPartial
{
    std::atomic<int> start { -1 }, end { -1 }; // frames (inclusive)
    std::atomic<float> level { 0.0f };         // linear amplitude before the hand-edit gain
    std::atomic<float> centre { 0.0f };        // average pitch (for "whole partial" snapping)
    std::unique_ptr<std::atomic<float>[]> pitch; // log2(Hz) per frame, numFrames entries

    bool live() const noexcept { const int s = start.load (std::memory_order_acquire); return s >= 0 && end.load (std::memory_order_acquire) >= s; }
    void clear() noexcept { start.store (-1); end.store (-1); }
};

/// Frames over which a drawn partial fades in / out (so drawing never clicks).
constexpr int kDrawnFade = 4;

struct Model
{
    std::string name;            // shown in the header
    std::string sourcePath;      // "" = the built-in demo sound
    double sampleRate = 44100.0; // of the analysed recording (the host may run at another rate)
    int hop = 256;               // samples between analysis frames
    int numFrames = 0;
    bool truncated = false;      // the file was longer than the limit and was cut

    std::vector<Track> tracks;
    // For frame f: the partials that sound somewhere between frame f and f+1 (CSR layout).
    std::vector<int> frameOffsets;         // numFrames + 1 entries
    std::vector<std::uint16_t> frameTracks;

    std::vector<float> residual; // the noisy rest (mono, at `sampleRate`), same length as the input
    float basePitch = std::log2 (220.0f); // rough fundamental of the sound: the pivot of SPREAD

    // Background picture: a plain spectrogram, specW columns x specH rows (row 0 = lowest pitch).
    int specW = 0, specH = 0;
    float specLo = std::log2 (40.0f), specHi = std::log2 (16000.0f);
    std::vector<std::uint8_t> spec;

    mutable Edits edits;

    // ---- the melody (v0.2.0) -----------------------------------------------------------------
    // f0[f]: the detected pitch of the sound's fundamental at frame f (log2 Hz). Gaps (breath,
    // silence, unclear moments) hold the nearest clear value, so it is always usable;
    // voiced[f] = 1 where it was actually clear (drawn bright in the picture).
    std::vector<float> f0;
    std::vector<std::uint8_t> voiced;
    float melodyCentre = std::log2 (220.0f); // median of f0 over the clear frames: the pivot of MELODY %
    // The MELODY PEN's line: where the user wants the fundamental to be (log2 Hz), 0 = not drawn
    // there. Written by the UI while playing, hence atomic. numFrames entries.
    std::unique_ptr<std::atomic<float>[]> tuneLine;
    // Hand-drawn partials (PARTIAL PEN), slots kMaxTracks + d.
    mutable std::array<DrawnPartial, kMaxDrawn> drawn;

    /// Call once numFrames is known (analysis thread): room for the pens.
    void allocateDrawing()
    {
        const int n = std::max (1, numFrames);
        tuneLine.reset (new std::atomic<float>[(size_t) n]);
        for (int f = 0; f < n; ++f) tuneLine[(size_t) f].store (0.0f);
        for (auto& d : drawn)
        {
            d.pitch.reset (new std::atomic<float>[(size_t) n]);
            for (int f = 0; f < n; ++f) d.pitch[(size_t) f].store (0.0f);
            d.clear();
        }
    }
    float tuneAt (int f) const noexcept { return (tuneLine && f >= 0 && f < numFrames) ? tuneLine[(size_t) f].load (std::memory_order_relaxed) : 0.0f; }
    float f0At (int f) const noexcept { return f0.empty() ? basePitch : f0[(size_t) std::clamp (f, 0, (int) f0.size() - 1)]; }

    // ---- one interface for detected AND drawn partials (by slot number) ------------------------
    static bool isDrawnSlot (int i) noexcept { return i >= kMaxTracks; }
    bool exists (int i) const noexcept { return isDrawnSlot (i) ? drawn[(size_t) (i - kMaxTracks)].live() : (i >= 0 && i < (int) tracks.size()); }
    int startOf (int i) const noexcept { return isDrawnSlot (i) ? drawn[(size_t) (i - kMaxTracks)].start.load() : tracks[(size_t) i].start; }
    int endOf (int i) const noexcept { return isDrawnSlot (i) ? drawn[(size_t) (i - kMaxTracks)].end.load() : tracks[(size_t) i].end(); }
    float pitchOf (int i, int f) const noexcept
    {
        if (! isDrawnSlot (i)) return tracks[(size_t) i].pitchAt (f);
        const auto& d = drawn[(size_t) (i - kMaxTracks)];
        const int s = d.start.load(), e = d.end.load();
        if (s < 0 || e < s || ! d.pitch) return 0.0f;
        return d.pitch[(size_t) std::clamp (f, s, std::min (e, numFrames - 1))].load (std::memory_order_relaxed);
    }
    float ampOf (int i, int f) const noexcept
    {
        if (! isDrawnSlot (i)) return tracks[(size_t) i].ampAt (f);
        const auto& d = drawn[(size_t) (i - kMaxTracks)];
        const int s = d.start.load(), e = d.end.load();
        if (s < 0 || f < s || f > e) return 0.0f;
        const int edge = std::min (f - s, e - f) + 1;
        return d.level.load (std::memory_order_relaxed) * std::min (1.0f, (float) edge / (float) kDrawnFade);
    }
    float centreOf (int i) const noexcept { return isDrawnSlot (i) ? drawn[(size_t) (i - kMaxTracks)].centre.load() : tracks[(size_t) i].centre; }
    float peakOf (int i) const noexcept { return isDrawnSlot (i) ? drawn[(size_t) (i - kMaxTracks)].level.load() : tracks[(size_t) i].peakAmp; }
    float phaseOf (int i) const noexcept { return isDrawnSlot (i) ? 0.7f * (float) (i - kMaxTracks) : tracks[(size_t) i].phase0; }
    int busOf (int i) const noexcept { return isDrawnSlot (i) ? (i & 1) : tracks[(size_t) i].bus; }
    /// Recompute a drawn partial's average pitch (after the pen moved).
    void updateDrawnCentre (int d) const
    {
        auto& dp = drawn[(size_t) d];
        const int s = dp.start.load(), e = dp.end.load();
        if (s < 0 || e < s) return;
        double sum = 0.0;
        for (int f = s; f <= e; ++f) sum += dp.pitch[(size_t) f].load();
        dp.centre.store ((float) (sum / (double) (e - s + 1)));
    }

    double frameSeconds() const noexcept { return (double) hop / sampleRate; }
    double lengthSeconds() const noexcept { return (double) numFrames * frameSeconds(); }
};

// =================================================================================================
// The melody chain (v0.2.0), for the RECORDED partials only (drawn partials have no melody):
//   detected fundamental f0 -> towards the MELODY PEN line (Drawn tune %) -> stretched around the
//   melody's centre (Melody %: 100 = as sung, 0 = one flat pitch, 200 = twice the intervals,
//   -100 = upside down). Every recorded partial is moved by (result - f0), so the whole voice
//   follows and its timbre stays (the overtones move together, like a real singer).
struct MelodySettings
{
    float tuneAmt = 1.0f; // 0..1: how much the drawn line is followed
    float scale = 1.0f;   // Melody %, /100
};

/// The melody at one frame: `detected` = f0, returned = where it should be.
inline float melodyTarget (const Model& m, int f, const MelodySettings& ms) noexcept
{
    const float m0 = m.f0At (f);
    const float drawnLine = m.tuneAt (f);
    const float m1 = drawnLine > 0.0f ? m0 + ms.tuneAmt * (drawnLine - m0) : m0;
    return m.melodyCentre + (m1 - m.melodyCentre) * ms.scale;
}

// =================================================================================================
// Pitch pipeline. For every partial at every moment:
//   analysed pitch -> + hand offset -> SPREAD around the sound's fundamental -> + key/tune
//   -> (if SNAP) pulled towards the nearest scale note.
// The same code runs in the audio engine and in the view, so the picture is what you hear.

/// What the snap pulls partials onto (the "Scale" choice).
enum GridKind : int
{
    gridEdo = 0,       // N equal steps per octave, anchored on C (MIDI 60): 12 = piano
    gridScala = 1,     // an imported .scl scale (from Scala's archive, or exported from Seed), anchored on C
    gridHarmVoice = 2, // the harmonic series of the sound's own melody, moment by moment (the voice becomes "pure")
    gridHarmKey = 3,   // the harmonic series of the key being played (any sound becomes that note's overtones)
};

struct Tuning
{
    bool  snapOn = false;
    float snapAmt = 1.0f;     // 0..1: how far partials are pulled onto the grid
    int   mode = 1;           // 0 = whole partial moves as one line, 1 = every moment is rounded
    int   edo = 12;           // equal steps per octave of the grid
    float motion = 1.0f;      // mode 0: how much of the partial's own movement survives (0 = flat line)
    float spread = 1.0f;      // distance between partials: 1 = as recorded
    float pivot = std::log2 (220.0f);
    float transpose = 0.0f;   // octaves (played key, tune, pitch bend)
    float glideCoef = 1.0f;   // mode 1: per-update smoothing towards a new note (1 = jump)
    int   grid = gridEdo;
    const float* scl = nullptr; // gridScala: notes of one period in octaves, scl[0] = 0, rising
    int   sclCount = 0;
    float sclPeriod = 1.0f;     // octaves (usually 1 = 2/1)
    float harmRoot = std::log2 (220.0f); // harmonic grids: the fundamental (log2 Hz), may change every update
};

/// Scala grid usable? (Otherwise the scale falls back to EDO so the snap never does nothing.)
inline bool scalaReady (const Tuning& t) noexcept { return t.scl != nullptr && t.sclCount >= 1 && t.sclPeriod > 1.0e-3f; }
inline int effectiveGrid (const Tuning& t) noexcept { return (t.grid == gridScala && ! scalaReady (t)) ? gridEdo : t.grid; }

/// Everything before the snap.
inline float prePitch (float analysed, float offsetSemis, const Tuning& t) noexcept
{
    const float p = analysed + offsetSemis * (1.0f / 12.0f);
    return t.pivot + (p - t.pivot) * t.spread + t.transpose;
}

/// Where a pitch sits on the grid as a continuous step number: whole numbers ARE grid notes, and
/// between two notes the number moves linearly in pitch. So rounding it gives the nearest note, and
/// "more than 0.6 away" (hysteresis) means the same thing on every kind of grid.
inline float gridPos (float pitch, const Tuning& t) noexcept
{
    switch (effectiveGrid (t))
    {
        case gridScala:
        {
            const int n = t.sclCount;
            const float rel = pitch - kGridAnchor;
            const float o = std::floor (rel / t.sclPeriod);
            const float r = rel - o * t.sclPeriod;
            int j = 0;
            while (j + 1 < n && t.scl[j + 1] <= r) ++j;
            const float lo = t.scl[j], hi = (j + 1 < n) ? t.scl[j + 1] : t.sclPeriod;
            return o * (float) n + (float) j + (hi > lo ? (r - lo) / (hi - lo) : 0.0f);
        }
        case gridHarmVoice:
        case gridHarmKey:
        {
            // Steps 1, 2, 3... = harmonics 1, 2, 3...; steps 0, -1, -2... = 1/2, 1/3, 1/4 of the root.
            const float lr = pitch - t.harmRoot;
            if (lr >= 0.0f)
            {
                const float h = std::exp2 (std::min (lr, 12.0f));
                const float n = std::floor (h);
                const float l0 = std::log2 (n), l1 = std::log2 (n + 1.0f);
                return n + (lr - l0) / (l1 - l0);
            }
            const float sub = std::exp2 (std::min (-lr, 12.0f));
            const float m = std::floor (sub);
            const float l0 = std::log2 (m), l1 = std::log2 (m + 1.0f);
            return (2.0f - m) - (-lr - l0) / (l1 - l0);
        }
        default:
            return (pitch - kGridAnchor) * (float) t.edo;
    }
}
/// Nearest grid note, as a step number (float holding an integer).
inline float gridStep (float pitch, const Tuning& t) noexcept { return std::round (gridPos (pitch, t)); }
/// Pitch of a (whole) step number.
inline float stepPitch (float step, const Tuning& t) noexcept
{
    switch (effectiveGrid (t))
    {
        case gridScala:
        {
            const int n = t.sclCount;
            const int k = (int) std::lround (step);
            const int o = (k >= 0) ? k / n : -((-k + n - 1) / n); // floor division
            const int j = k - o * n;
            return kGridAnchor + (float) o * t.sclPeriod + t.scl[j];
        }
        case gridHarmVoice:
        case gridHarmKey:
        {
            const float k = std::round (step);
            return k >= 1.0f ? t.harmRoot + std::log2 (k) : t.harmRoot - std::log2 (2.0f - k);
        }
        default:
            return kGridAnchor + step / (float) t.edo;
    }
}

/// How far one key moves the sound (octaves), `keys` = played note - ROOT KEY:
/// EDO = one step per key, Scala = one scale note per key, harmonic grids = one semitone per key.
inline float keyTranspose (int keys, const Tuning& t) noexcept
{
    switch (effectiveGrid (t))
    {
        case gridScala: return stepPitch ((float) keys, t) - kGridAnchor;
        case gridHarmVoice:
        case gridHarmKey: return (float) keys / 12.0f;
        default: return (float) keys / (float) std::max (1, t.edo);
    }
}

/// Per-partial memory for mode 1 ("every moment"): the note it currently sits on, and the glide.
struct StepState
{
    float step = 0.0f;   // current grid step
    float glided = 0.0f; // smoothed pitch heading for that step
    bool  valid = false;
};

/// Final pitch of one partial. `centrePre` = the partial's average pitch run through prePitch().
inline float tunedPitch (float pre, float centrePre, bool excluded, const Tuning& t, StepState& st) noexcept
{
    if (! t.snapOn || excluded || t.snapAmt <= 0.0f)
    {
        st.valid = false;
        return pre;
    }
    float target;
    if (t.mode == 0)
    {
        target = stepPitch (gridStep (centrePre, t), t) + t.motion * (pre - centrePre);
    }
    else
    {
        // Hysteresis: a pitch hovering exactly between two notes must not flutter between them.
        const float s = gridPos (pre, t);
        if (! st.valid)
        {
            st.step = std::round (s);
            st.glided = stepPitch (st.step, t);
            st.valid = true;
        }
        else if (std::abs (s - st.step) > 0.6f)
            st.step = std::round (s);
        const float want = stepPitch (st.step, t);
        st.glided += (want - st.glided) * t.glideCoef;
        target = st.glided;
    }
    return pre + t.snapAmt * (target - pre);
}

/// Smoothing coefficient for a one-pole that is updated every `dt` seconds and should settle in ~`ms`.
inline float glideCoefFor (float ms, double dt) noexcept
{
    if (ms <= 0.01f) return 1.0f;
    return 1.0f - (float) std::exp (-dt / ((double) ms * 0.001 / 3.0)); // ms = ~95 % of the way
}
} // namespace strand
