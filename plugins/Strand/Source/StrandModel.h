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
    std::array<std::atomic<float>, kMaxTracks> offset; // semitones (100 cents), moved before snapping
    std::array<std::atomic<float>, kMaxTracks> gain;   // linear loudness factor
    std::array<std::atomic<int>, kMaxTracks> flags;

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

    double frameSeconds() const noexcept { return (double) hop / sampleRate; }
    double lengthSeconds() const noexcept { return (double) numFrames * frameSeconds(); }
};

// =================================================================================================
// Pitch pipeline. For every partial at every moment:
//   analysed pitch -> + hand offset -> SPREAD around the sound's fundamental -> + key/tune
//   -> (if SNAP) pulled towards the nearest scale note.
// The same code runs in the audio engine and in the view, so the picture is what you hear.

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
};

/// Everything before the snap.
inline float prePitch (float analysed, float offsetSemis, const Tuning& t) noexcept
{
    const float p = analysed + offsetSemis * (1.0f / 12.0f);
    return t.pivot + (p - t.pivot) * t.spread + t.transpose;
}

/// Nearest grid note, as a step number (float holding an integer).
inline float gridStep (float pitch, const Tuning& t) noexcept
{
    return std::round ((pitch - kGridAnchor) * (float) t.edo);
}
inline float stepPitch (float step, const Tuning& t) noexcept { return kGridAnchor + step / (float) t.edo; }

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
        const float s = (pre - kGridAnchor) * (float) t.edo;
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
