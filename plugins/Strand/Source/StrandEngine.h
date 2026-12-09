#pragma once
// Strand — the playing engine: a polyphonic bank of sine oscillators, one per partial per voice.
//
// A voice has a play position inside the analysed sound (in analysis frames, fractional). Every
// kSub samples it looks up which partials sound there, asks the pitch pipeline (StrandModel.h) for
// each partial's frequency NOW, and ramps each oscillator's loudness to its new value. Because
// pitch and time are separate numbers here, SPEED (even 0 = frozen, or negative = backwards) never
// changes the pitch, and retuning never changes the timing. Every parameter is read on every
// update, so all changes are heard live on held notes (project rule).
//
// The oscillators are "rotating pointers" (c, s): one 2D rotation per sample instead of a sin()
// call. The residual (breath/noise) is played by two overlapping grains that follow the same play
// position, so it also survives stretching.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>
#include "StrandModel.h"

namespace strand
{
struct EngineParams
{
    bool  snapOn = false;
    float snapAmt = 1.0f;   // 0..1
    int   mode = 1;
    int   edo = 12;
    float glideMs = 15.0f;
    float motion = 1.0f;    // 0..1
    float spread = 1.0f;
    float start = 0.0f, end = 1.0f; // 0..1 of the sound
    bool  loop = false;
    float speed = 1.0f;     // 1 = as recorded, 0 = frozen, negative = backwards
    int   rootKey = 60;
    float tuneSemis = 0.0f;
    float noise = 0.7f;     // residual level, linear
    float width = 0.0f;     // 0..1
    float attackMs = 5.0f, releaseMs = 80.0f;
    float gainDb = 0.0f;
    // v0.2.0
    int   grid = gridEdo;                       // GridKind
    std::array<float, kMaxScaleNotes> scl {};   // gridScala: one period, octaves, scl[0] = 0
    int   sclCount = 0;
    float sclPeriod = 1.0f;
    int   snapWhat = 0;                         // 0 = every overtone on its own, 1 = the melody (whole voice moves)
    float tuneAmt = 1.0f;                       // Drawn tune, 0..1
    float melody = 1.0f;                        // Melody %, /100
};

class Engine
{
public:
    static constexpr int kVoices = 8;
    static constexpr int kSub = 32; // samples between partial updates (0.7 ms at 44.1 kHz)

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& v : voices) v.allocate();
        allNotesOff (true);
    }

    /// Audio thread. The engine does not own the model; the processor keeps it alive.
    void setModel (const Model* m)
    {
        model = m;
        for (auto& v : voices) v.hardReset();
    }

    void setParams (const EngineParams& p) { params = p; }
    void setPitchBend (float semis) { bendSemis = semis; }

    void noteOn (int note, float velocity)
    {
        if (model == nullptr || model->numFrames < 2) return;
        Voice* pick = nullptr;
        for (auto& v : voices) if (! v.active) { pick = &v; break; }
        if (pick == nullptr) // steal the oldest
        {
            pick = &voices[0];
            for (auto& v : voices) if (v.age < pick->age) pick = &v;
        }
        // A stolen voice's old partials fade out by themselves (they are simply not in the new
        // position's list), so no click.
        pick->active = true;
        pick->releasing = false;
        pick->sustained = false;
        pick->melState.valid = false;
        pick->note = note;
        pick->velocity = 0.25f + 0.75f * velocity;
        pick->age = ++ageCounter;
        const float a = regionStart(), b = regionEnd();
        pick->pos = params.speed < 0.0f ? b : a;
        pick->ended = false;
        pick->grainPhase = 0;
        pick->grainStart[1] = -1.0e12; // the second grain has nothing to play until its first start
        newest = pick;
    }

    void noteOff (int note)
    {
        for (auto& v : voices)
            if (v.active && v.note == note)
            {
                if (sustainDown) v.sustained = true; // the sustain pedal holds it
                else v.releasing = true;
            }
    }

    /// Sustain pedal (MIDI CC 64): while down, released keys keep sounding.
    void setSustain (bool down)
    {
        sustainDown = down;
        if (! down)
            for (auto& v : voices)
                if (v.active && v.sustained) { v.sustained = false; v.releasing = true; }
    }

    void allNotesOff (bool immediately = false)
    {
        for (auto& v : voices)
        {
            if (immediately) v.hardReset();
            else if (v.active) v.releasing = true;
        }
    }

    /// Play position of the newest sounding voice, 0..1 of the sound, or -1 (for the view).
    std::atomic<float> uiPlayhead { -1.0f };
    std::atomic<int> uiActivePartials { 0 };

    void render (float* L, float* R, int n)
    {
        if (model == nullptr || model->numFrames < 2) { uiPlayhead.store (-1.0f); return; }
        int done = 0;
        while (done < n)
        {
            const int len = std::min (kSub, n - done);
            renderSub (L + done, R + done, len);
            done += len;
        }
        if (newest != nullptr && newest->active)
            uiPlayhead.store ((float) (newest->pos / (double) (model->numFrames - 1)));
        else
            uiPlayhead.store (-1.0f);
    }

private:
    struct Voice
    {
        bool active = false, releasing = false, ended = false, sustained = false;
        int note = 60;
        float velocity = 1.0f;
        unsigned age = 0;
        double pos = 0.0;
        float env = 0.0f;
        // Per partial (index = track number).
        std::vector<float> c, s, lastAmp, lastW;
        std::vector<StepState> step;
        StepState melState; // the melody's note (snap mode "The melody")
        std::vector<unsigned> stamp;
        std::vector<std::uint16_t> activeList, nextList;
        unsigned counter = 1;
        // Residual grains: two Hann grains, half a grain apart.
        int grainPhase = 0;
        double grainStart[2] = { 0.0, 0.0 };
        std::uint32_t rng = 777u;

        void allocate()
        {
            c.assign (kMaxSlots, 1.0f); s.assign (kMaxSlots, 0.0f);
            lastAmp.assign (kMaxSlots, 0.0f); lastW.assign (kMaxSlots, 0.0f);
            step.assign (kMaxSlots, {});
            stamp.assign (kMaxSlots, 0u);
            activeList.clear(); activeList.reserve (kMaxSlots);
            nextList.clear(); nextList.reserve (kMaxSlots);
        }
        void hardReset()
        {
            active = releasing = ended = sustained = false;
            melState.valid = false;
            env = 0.0f;
            std::fill (lastAmp.begin(), lastAmp.end(), 0.0f);
            std::fill (stamp.begin(), stamp.end(), 0u);
            for (auto& st : step) st.valid = false;
            activeList.clear();
            counter = 1;
        }
    };

    float regionStart() const
    {
        const float last = (float) (model->numFrames - 1);
        return std::clamp (std::min (params.start, params.end), 0.0f, 1.0f) * last;
    }
    float regionEnd() const
    {
        const float last = (float) (model->numFrames - 1);
        const float a = regionStart();
        return std::max (a + 1.0f, std::clamp (std::max (params.start, params.end), 0.0f, 1.0f) * last);
    }

    void renderSub (float* L, float* R, int len)
    {
        const Model& m = *model;
        const float flen = (float) len;

        // Smooth the few values whose jumps would click or zip (about 20 ms).
        const float sm = 1.0f - std::exp (-flen / (0.007f * (float) sr));
        const float snapTarget = params.snapOn ? params.snapAmt : 0.0f;
        snapSm += (snapTarget - snapSm) * sm;
        if (std::abs (snapSm - snapTarget) < 1.0e-4f) snapSm = snapTarget;
        spreadSm += (params.spread - spreadSm) * sm;
        motionSm += (params.motion - motionSm) * sm;
        const float gainTarget = std::pow (10.0f, params.gainDb / 20.0f);
        const float gain0 = gainSm;
        gainSm += (gainTarget - gainSm) * sm;
        noiseSm += (params.noise - noiseSm) * sm;
        widthSm += (params.width - widthSm) * sm;

        Tuning t;
        t.snapOn = snapSm > 0.0f;
        t.snapAmt = snapSm;
        t.mode = params.mode;
        t.edo = std::clamp (params.edo, 1, 400);
        t.motion = motionSm;
        t.spread = spreadSm;
        t.pivot = m.basePitch;
        t.glideCoef = glideCoefFor (params.glideMs, (double) len / sr);
        t.grid = params.grid;
        t.scl = params.scl.data();
        t.sclCount = std::clamp (params.sclCount, 0, kMaxScaleNotes);
        t.sclPeriod = params.sclPeriod;
        tuneAmtSm += (params.tuneAmt - tuneAmtSm) * sm;
        melodySm += (params.melody - melodySm) * sm;
        const MelodySettings ms { tuneAmtSm, melodySm };
        // "The melody" mode: the voice's fundamental is snapped and every partial moves with it.
        // Drawn partials have no melody, so they always snap one by one.
        const bool melodySnap = params.snapWhat == 1;

        const double framesPerSample = m.sampleRate / ((double) m.hop * sr); // at speed 1
        const float a = regionStart(), b = regionEnd();
        const float nyquistW = 0.45f * juce_twoPi;
        const float wPerHz = juce_twoPi / (float) sr;
        const float attackStep = flen / std::max (1.0f, params.attackMs * 0.001f * (float) sr);
        const float releaseCoef = 1.0f - std::exp (-flen / std::max (1.0f, params.releaseMs * 0.001f * (float) sr / 4.0f));

        int activeCount = 0;
        for (auto& v : voices)
        {
            if (! v.active) continue;

            // ---- move the play position ----------------------------------------------------
            if (std::abs (params.speed) < 1.0e-3f)
                v.pos += ((double) a - v.pos) * 0.08; // frozen: sit on START (moving START scrubs)
            else
                v.pos += (double) params.speed * framesPerSample * len;
            if (params.loop)
            {
                const double span = (double) (b - a);
                if (v.pos > b) v.pos = a + std::fmod (v.pos - a, span);
                if (v.pos < a) v.pos = b - std::fmod (a - v.pos, span);
            }
            else if (v.pos >= b || v.pos < a)
            {
                v.pos = std::clamp (v.pos, (double) a, (double) b);
                if (std::abs (params.speed) >= 1.0e-3f) v.ended = true; // ran off the end: fade out
            }

            // ---- envelope --------------------------------------------------------------------
            const float env0 = v.env;
            if (v.releasing || v.ended) v.env -= v.env * releaseCoef;
            else v.env = std::min (1.0f, v.env + attackStep);
            const bool dying = (v.releasing || v.ended) && v.env < 1.0e-5f;
            if (dying) v.env = 0.0f;

            std::fill (busA, busA + len, 0.0f);
            std::fill (busB, busB + len, 0.0f);

            // ---- partials at this position -----------------------------------------------------
            const int f0 = std::clamp ((int) v.pos, 0, m.numFrames - 2);
            const float frac = (float) std::clamp (v.pos - f0, 0.0, 1.0);
            t.transpose = keyTranspose (v.note - params.rootKey, t) + (params.tuneSemis + bendSemis) / 12.0f;
            ++v.counter;
            v.nextList.clear();

            // ---- the melody at this position (moves every recorded partial together) --------------
            const float mDet = m.f0At (f0) + (m.f0At (f0 + 1) - m.f0At (f0)) * frac;
            const float mWant = melodyTarget (m, f0, ms) + (melodyTarget (m, f0 + 1, ms) - melodyTarget (m, f0, ms)) * frac;
            const float voiceShift = mWant - mDet;   // octaves, added to every recorded partial
            const float melPre = prePitch (mWant, 0.0f, t);
            // Harmonic grids: the fundamental the overtones are pulled onto.
            if (t.grid == gridHarmVoice) t.harmRoot = melPre;
            else if (t.grid == gridHarmKey) t.harmRoot = std::log2 (440.0f) + ((float) (v.note - 69) + params.tuneSemis + bendSemis) / 12.0f;
            float melSnapShift = 0.0f;
            if (melodySnap)
            {
                Tuning tm = t;
                tm.mode = 1; // the melody is always snapped moment by moment (GLIDE smooths the steps)
                melSnapShift = tunedPitch (melPre, melPre, false, tm, v.melState) - melPre;
            }
            else
                v.melState.valid = false;

            for (int q = m.frameOffsets[(size_t) f0]; q < m.frameOffsets[(size_t) f0 + 1]; ++q)
            {
                const int i = m.frameTracks[(size_t) q];
                const Track& tr = m.tracks[(size_t) i];
                const size_t ui = (size_t) i;
                v.stamp[ui] = v.counter;

                const int flags = m.edits.flags[ui].load (std::memory_order_relaxed);
                float amp = tr.ampAt (f0) + (tr.ampAt (f0 + 1) - tr.ampAt (f0)) * frac;
                amp *= (flags & Edits::mute) ? 0.0f : m.edits.gain[ui].load (std::memory_order_relaxed);

                const float raw = tr.pitchAt (f0) + (tr.pitchAt (f0 + 1) - tr.pitchAt (f0)) * frac + voiceShift;
                const float off = m.edits.offset[ui].load (std::memory_order_relaxed);
                const float pre = prePitch (raw, off, t);
                const float centrePre = prePitch (tr.centre + voiceShift, off, t);
                if (v.lastAmp[ui] <= 0.0f) v.step[ui].valid = false; // a new start: no glide from an old note
                const bool excluded = (flags & Edits::noSnap) != 0;
                const float pitch = melodySnap ? (excluded ? pre : pre + melSnapShift)
                                               : tunedPitch (pre, centrePre, excluded, t, v.step[ui]);
                playPartial (v, ui, pitch, amp, tr.phase0, tr.bus, wPerHz, nyquistW, len);
            }

            // ---- hand-drawn partials (PARTIAL PEN) --------------------------------------------------
            for (int d = 0; d < kMaxDrawn; ++d)
            {
                const auto& dp = m.drawn[(size_t) d];
                const int s0 = dp.start.load (std::memory_order_acquire), e0 = dp.end.load (std::memory_order_acquire);
                if (s0 < 0 || e0 < s0 || f0 + 1 < s0 || f0 > e0 + 1) continue;
                const int i = kMaxTracks + d;
                const size_t ui = (size_t) i;
                v.stamp[ui] = v.counter;
                const int flags = m.edits.flags[ui].load (std::memory_order_relaxed);
                float amp = m.ampOf (i, f0) + (m.ampOf (i, f0 + 1) - m.ampOf (i, f0)) * frac;
                amp *= (flags & Edits::mute) ? 0.0f : m.edits.gain[ui].load (std::memory_order_relaxed);
                const float raw = m.pitchOf (i, f0) + (m.pitchOf (i, f0 + 1) - m.pitchOf (i, f0)) * frac;
                const float off = m.edits.offset[ui].load (std::memory_order_relaxed);
                const float pre = prePitch (raw, off, t);
                const float centrePre = prePitch (dp.centre.load (std::memory_order_relaxed), off, t);
                if (v.lastAmp[ui] <= 0.0f) v.step[ui].valid = false;
                Tuning td = t;
                if (td.grid == gridHarmVoice) td.harmRoot = melPre;
                const float pitch = tunedPitch (pre, centrePre, (flags & Edits::noSnap) != 0, td, v.step[ui]);
                playPartial (v, ui, pitch, amp, m.phaseOf (i), m.busOf (i), wPerHz, nyquistW, len);
            }
            // Partials that sounded a moment ago but are not at the new position (loop jump, end
            // of life, voice re-used): fade them out over this update instead of cutting them.
            for (auto idx : v.activeList)
            {
                const size_t ui = idx;
                if (v.stamp[ui] == v.counter || v.lastAmp[ui] <= 0.0f) continue;
                runOsc (v, ui, v.lastW[ui], 0.0f, m.busOf ((int) ui) == 0 ? busA : busB, len);
            }
            std::swap (v.activeList, v.nextList);
            activeCount += (int) v.activeList.size();

            // ---- residual (breath / noise) -------------------------------------------------------
            std::fill (resBuf, resBuf + len, 0.0f);
            if (noiseSm > 1.0e-4f && ! m.residual.empty())
                renderResidual (v, m, len);

            // ---- mix: buses -> stereo, envelope, velocity, gain -----------------------------------
            const float cross = 1.0f - widthSm; // 1 = mono, 0 = bus A left / bus B right
            const float norm = 1.0f + 0.41421356f * widthSm; // each side gets half the partials when wide: keep the loudness
            for (int k = 0; k < len; ++k)
            {
                const float x = (float) k / flen;
                const float g = (env0 + (v.env - env0) * x) * v.velocity * (gain0 + (gainSm - gain0) * x);
                const float res = resBuf[k] * noiseSm;
                L[k] += g * ((busA[k] + cross * busB[k]) * norm + res);
                R[k] += g * ((busB[k] + cross * busA[k]) * norm + res);
            }
            if (dying)
            {
                v.active = false;
                std::fill (v.lastAmp.begin(), v.lastAmp.end(), 0.0f);
                v.activeList.clear();
            }
        }
        uiActivePartials.store (activeCount, std::memory_order_relaxed);
    }

    /// One partial for this update: frequency from its final pitch, silent above Nyquist.
    void playPartial (Voice& v, size_t ui, float pitch, float amp, float phase0, int bus, float wPerHz, float nyquistW, int len) noexcept
    {
        float w = std::exp2 (pitch) * wPerHz;
        if (w > nyquistW || w < 1.0e-4f || ! std::isfinite (w)) { amp = 0.0f; w = std::isfinite (w) ? std::clamp (w, 0.0f, nyquistW) : 0.0f; }
        if (amp <= 0.0f && v.lastAmp[ui] <= 0.0f) return;
        if (v.lastAmp[ui] <= 0.0f) { v.c[ui] = std::cos (phase0); v.s[ui] = std::sin (phase0); }
        runOsc (v, ui, w, amp, bus == 0 ? busA : busB, len);
        if (amp > 0.0f) v.nextList.push_back ((std::uint16_t) ui);
    }

    /// One oscillator for `len` samples: fixed frequency, loudness ramped from its last value.
    static void runOsc (Voice& v, size_t ui, float w, float amp, float* out, int len) noexcept
    {
        const float cw = std::cos (w), sw = std::sin (w);
        float c = v.c[ui], s = v.s[ui];
        float a = v.lastAmp[ui];
        const float da = (amp - a) / (float) len;
        for (int k = 0; k < len; ++k)
        {
            out[k] += s * a;
            a += da;
            const float nc = c * cw - s * sw;
            s = s * cw + c * sw;
            c = nc;
        }
        // The rotation drifts in length by rounding; pull it back to exactly 1.
        const float fix = 1.5f - 0.5f * (c * c + s * s);
        v.c[ui] = c * fix; v.s[ui] = s * fix;
        v.lastAmp[ui] = amp;
        v.lastW[ui] = w;
    }

    void renderResidual (Voice& v, const Model& m, int len)
    {
        const int grain = std::max (64, (int) (0.04 * sr)) & ~1;
        const int half = grain / 2;
        const double rate = m.sampleRate / sr;           // file samples per output sample
        const double posSamples = v.pos * (double) m.hop; // where the voice is, in file samples
        const int total = (int) m.residual.size();
        // Slower than recorded: successive grains would repeat the same audio (a buzz), so their
        // start is scattered. At normal speed there is no scatter and the grains add up to the
        // exact original.
        const float jitter = std::clamp (1.0f - std::abs (params.speed), 0.0f, 1.0f);
        for (int k = 0; k < len; ++k)
        {
            if (v.grainPhase % half == 0)
            {
                const int g = (v.grainPhase / half) & 1;
                v.rng = v.rng * 1664525u + 1013904223u;
                const double r = ((double) (v.rng >> 8) / (double) (1u << 24) - 0.5) * 2.0;
                // The voice position was already advanced for this block; aim the grain at where
                // the play position is at sample k.
                const double here = posSamples - (double) (len - k) * rate * (double) params.speed;
                v.grainStart[g] = here + r * jitter * (double) half * rate;
            }
            float out = 0.0f;
            for (int g = 0; g < 2; ++g)
            {
                const int ph = (v.grainPhase + (g == 0 ? 0 : half)) % grain; // samples into this grain
                const double p = v.grainStart[g] + (double) ph * rate;
                const int i0 = (int) std::floor (p);
                if (i0 < 0 || i0 + 1 >= total) continue;
                const float fr = (float) (p - i0);
                const float x = m.residual[(size_t) i0] + (m.residual[(size_t) i0 + 1] - m.residual[(size_t) i0]) * fr;
                const float win = 0.5f - 0.5f * std::cos (juce_twoPi * (float) ph / (float) grain);
                out += x * win;
            }
            resBuf[k] = out;
            v.grainPhase = (v.grainPhase + 1) % grain;
        }
    }

    static constexpr float juce_twoPi = 6.283185307179586f;

    double sr = 48000.0;
    const Model* model = nullptr;
    EngineParams params;
    float bendSemis = 0.0f;
    bool sustainDown = false;
    float tuneAmtSm = 1.0f, melodySm = 1.0f;
    std::array<Voice, kVoices> voices;
    Voice* newest = nullptr;
    unsigned ageCounter = 0;
    float snapSm = 0.0f, spreadSm = 1.0f, motionSm = 1.0f, gainSm = 1.0f, noiseSm = 0.7f, widthSm = 0.0f;
    float busA[kSub] {}, busB[kSub] {}, resBuf[kSub] {};
};
} // namespace strand
