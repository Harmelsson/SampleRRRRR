#pragma once
// SaneEngine — the voices. Every core is a bank of tunable delay LOOPS ("lines"):
//
//   Delay     1 line   : Karplus-Strong family. Harmonic (string-like) until an insert breaks it.
//   Membrane  8 lines  : a feedback delay network. Each line is tuned to one membrane mode; a
//                        Householder mix (`coupling`) lets them feed each other, so energy wanders
//                        between modes and each line's own harmonics add a dense, organic top.
//   Partials  16 lines : one line per mode, with a band-pass INSIDE each loop so it rings as one pure
//                        partial at exactly the position shown in Modes.
//
// Per sample, per line:  y = delay(L)  ->  coupling mix  ->  7 insert slots  ->  (band-pass)  ->
//                        damping low-pass  ->  loop gain  ->  guard (soft clip)  ->  + exciter  ->  delay
// Every parameter is read per block and smoothed per sample (delay lengths glide), so all changes are
// heard live on ringing notes. A retriggered note re-strikes its own ringing voice (physical: hitting a
// drum that still rings adds energy to it).
//
// Pitch = played note + tune + bend + drawn pitch envelope (pitchAmt, pitchTime) + TENSION
// (energy-dependent glide, Avanzini/Marogna/Bank: pitch rises with the energy still in the drum).
//
// v0.3 MODULATION: every voice owns a copy of the parameters (`Voice::vp`). At every control block (32 samples) the
// voice computes its source values (velocity, key, random, envelopes, LFOs, wheel, pressure) and adds each link's
// amount x source to the linked parameter's NORMALISED value, then converts back. So a link is heard live on ringing
// notes, and per-hit sources (velocity, random, envelopes) give every hit its own value. Parameters read only at the
// hit (exciter, strike position) take the value of that moment. Output-EQ parameters are global: they use the free
// LFOs / wheel / pressure and the LATEST hit's per-hit values.
#include <atomic>
#include <complex>
#include <juce_core/juce_core.h>
#include <memory>
#include "SaneDsp.h"
#include "SaneParams.h"
#include "dsp/Modulator.h"

namespace sane
{
inline constexpr int kMaxVoices = 12;
inline constexpr int kMaxLines = dsp::kMaxModes;    // 16
inline constexpr int kCtrl = 32;                    // control-rate block (samples)
inline constexpr int kScopeBins = 400;              // UI scope: bins over kScopeSeconds of the last hit
inline constexpr int kMaxLinks = 64;                // v0.3 modulation links
inline constexpr double kScopeSeconds = 1.2;

inline int linesForCore (int core) { return core == CoreDelay ? 1 : (core == CorePartials ? 16 : 8); }
inline constexpr double kMaxLoopSeconds = 2.1;     // longest loop (Delay core, ms / BPM modes)
// Calibration (measured, SaneTests --probe): a full-velocity hit reaches ~1.0 INSIDE every core's loops, so in-loop
// saturators / folders bite the same way in every core; the output makeup brings the cores back to similar loudness.
inline constexpr std::array<double, 3> kInMakeup { 10.2, 434.0, 4.1 };   // Membrane, Partials, Delay
inline constexpr float kStrikeRef = 0.5f;   // typical RMS weight before normalisation (keeps the calibration below)
inline constexpr std::array<float, 3> kOutMakeup { 0.55f, 1.3f, 0.6f };

/// Everything the engine needs from the parameters, read once per block.
struct EngineParams
{
    float exColor = 0.45f, exLength = 5.0f, exGrain = 0.15f, exLevelDb = 0.0f, exRandom = 0.35f, exVelRandom = 0.2f,
          exVelLength = -0.3f, exKeyColor = 0.4f, exSpread = 0.5f;
    float stBase = 0.4f, stVel = -0.35f, stKey = 0.4f, stRandom = 0.06f;
    int core = CoreMembrane;
    float feedback = 0.65f, damp = 0.4f, tension = 1.5f, coupling = 0.3f, width = 0.5f;
    int table = TabMembrane, srcA = SrcPhysical, srcB = SrcCalc;
    float morph = 0.0f, calcSeed = 2.0f, rolloff = 0.35f;
    float pitchAmt = 3.0f, pitchTime = 60.0f, lengthMs = kLengthOff;
    float tune = 0.0f, fine = 0.0f, bendRange = 2.0f, gainDb = -3.0f;
    // v0.2
    float exDirectDb = -30.0f;
    int loopMode = LoopKeys;
    float loopHz = 110.0f, loopMs = 10.0f, loopBeatSec = 0.25f, keyTrack = 0.0f;
    std::array<int, kNumSlots> slotPlace {};
    std::array<int, kNumSlots> slotType {};
    std::array<float, kNumSlots> slotA {}, slotB {}, slotC {};
    // v0.3
    float exAttack = 0.3f, exHold = 0.0f, exLow = 0.0f, exMid = 0.0f, exMidFreq = 1200.0f, exHigh = 0.0f;
    int exNoise = NoiseRandom, exSeed = 4127;
    std::array<std::array<dsp::EqBandP, kEqBands>, kNumSlots> slotEq {};
    bool oeqOn = true;
    float oeqThr = -24.0f, oeqSpeed = 40.0f;
    std::array<dsp::EqBandP, kEqBands> outEq {};
    std::array<float, kNumEnvs> envAtt { 2.0f, 150.0f }, envDec { 300.0f, 600.0f }, envCurve { 0.5f, 0.0f };
    std::array<int, kNumLfos> lfoShape {};
    std::array<float, kNumLfos> lfoHz { 2.0f, 3.0f, 4.0f, 5.0f };   // effective rate (sync already turned into Hz)
    std::array<float, kNumLfos> lfoRate { 2.0f, 3.0f, 4.0f, 5.0f }; // the Hz knob
    std::array<bool, kNumLfos> lfoSync {}, lfoRetrig {};

    /// Where a FLOAT parameter lives in this struct (nullptr for parameters without a field: legacy ones, choices,
    /// bools). Used to fill the struct generically from the APVTS and to apply modulation to any field.
    static float* field (EngineParams& p, const juce::String& id)
    {
        static const std::pair<const char*, float EngineParams::*> top[] = {
            { ids::exColor, &EngineParams::exColor }, { ids::exLength, &EngineParams::exLength }, { ids::exGrain, &EngineParams::exGrain },
            { ids::exLevel, &EngineParams::exLevelDb }, { ids::exRandom, &EngineParams::exRandom }, { ids::exSpread, &EngineParams::exSpread },
            { ids::exDirect, &EngineParams::exDirectDb }, { ids::stBase, &EngineParams::stBase }, { ids::stRandom, &EngineParams::stRandom },
            { ids::feedback, &EngineParams::feedback }, { ids::damp, &EngineParams::damp }, { ids::tension, &EngineParams::tension },
            { ids::coupling, &EngineParams::coupling }, { ids::width, &EngineParams::width }, { ids::loopHz, &EngineParams::loopHz },
            { ids::loopMs, &EngineParams::loopMs }, { ids::keyTrack, &EngineParams::keyTrack }, { ids::morph, &EngineParams::morph },
            { ids::calcSeed, &EngineParams::calcSeed }, { ids::rolloff, &EngineParams::rolloff }, { ids::pitchAmt, &EngineParams::pitchAmt },
            { ids::pitchTime, &EngineParams::pitchTime }, { ids::length, &EngineParams::lengthMs }, { ids::tune, &EngineParams::tune },
            { ids::fine, &EngineParams::fine }, { ids::bendRange, &EngineParams::bendRange }, { ids::gain, &EngineParams::gainDb },
            { ids::exAttack, &EngineParams::exAttack }, { ids::exHold, &EngineParams::exHold }, { ids::exLow, &EngineParams::exLow },
            { ids::exMid, &EngineParams::exMid }, { ids::exMidFreq, &EngineParams::exMidFreq }, { ids::exHigh, &EngineParams::exHigh },
            { ids::oeqThr, &EngineParams::oeqThr }, { ids::oeqSpeed, &EngineParams::oeqSpeed },
        };
        for (auto& t : top) if (id == t.first) return &(p.*(t.second));
        auto band = [] (dsp::EqBandP& b, juce::juce_wchar f) -> float* {
            switch (f) { case 'f': return &b.freq; case 'g': return &b.gain; case 'q': return &b.q; case 'd': return &b.dyn; default: return nullptr; }
        };
        if (id.startsWith ("oeq") && id.length() == 5)
        {
            const int b = id[3] - '1';
            if (b >= 0 && b < kEqBands) return band (p.outEq[(size_t) b], id[4]);
        }
        for (int s = 1; s <= kNumSlots; ++s)
        {
            if (id == ids::slot (s, "a")) return &p.slotA[(size_t) s - 1];
            if (id == ids::slot (s, "b")) return &p.slotB[(size_t) s - 1];
            if (id == ids::slot (s, "c")) return &p.slotC[(size_t) s - 1];
            const auto pre = "s" + juce::String (s) + "eq";
            if (id.startsWith (pre) && id.length() == pre.length() + 2 && ! juce::CharacterFunctions::isDigit (id[pre.length() + 1]))
            {
                const int b = id[pre.length()] - '1';
                if (b >= 0 && b < kEqBands) return band (p.slotEq[(size_t) s - 1][(size_t) b], id[pre.length() + 1]);
            }
        }
        for (int e = 1; e <= kNumEnvs; ++e)
        {
            if (id == ids::env (e, "att")) return &p.envAtt[(size_t) e - 1];
            if (id == ids::env (e, "dec")) return &p.envDec[(size_t) e - 1];
            if (id == ids::env (e, "curve")) return &p.envCurve[(size_t) e - 1];
        }
        for (int l = 1; l <= kNumLfos; ++l)
            if (id == ids::lfo (l, "rate")) return &p.lfoRate[(size_t) l - 1];
        return nullptr;
    }
};

/// v0.3: one modulation link as the audio thread uses it (built per block by the processor, sorted by `offset` so links
/// on the same parameter sit next to each other and are summed before the value is converted back).
struct ModLinkRT
{
    int src = 0;                    // ModSource
    int offset = 0;                 // byte offset of the target field in EngineParams
    float amount = 0.0f;            // -1..1 of the parameter's full (normalised) range
    float baseNorm = 0.0f;          // the parameter's own normalised value this block
    const juce::RangedAudioParameter* param = nullptr;
    bool global = false;            // output-stage parameter (output EQ): evaluated once, not per voice
    bool ratio = false;             // changes the mode positions (morph / calc seed): voices recompute their ratios
    int index = 0;                  // position in the processor's link list (for the UI's live display)
};

/// Mode ratios after the A/B morph (shared by all voices).
inline std::array<double, kMaxLines> computeRatios (const EngineParams& p)
{
    std::array<double, kMaxLines> r {};
    for (int i = 0; i < kMaxLines; ++i)
        r[(size_t) i] = dsp::modes::morphed (dsp::modes::fromSource (p.srcA, p.table, p.calcSeed, i),
                                             dsp::modes::fromSource (p.srcB, p.table, p.calcSeed, i), p.morph);
    return r;
}

/// What the UI wants to know about the latest hit (written by the audio thread).
struct HitReport
{
    std::atomic<int> counter { 0 };
    std::atomic<int> note { 60 };
    std::atomic<float> velocity { 0.8f }, strikeR { 0.3f };
    std::atomic<uint32_t> seed { 1 };
    std::atomic<float> burstLength { 5.0f }, burstColor { 0.45f }, burstGrain { 0.15f };
    std::array<std::atomic<float>, kScopeBins> scope {};
    std::atomic<int> scopeFill { 0 };
    std::array<std::atomic<uint64_t>, 2> held {};
    std::atomic<int> activeVoices { 0 };
    std::atomic<float> burstAttack { 0.3f }, burstHold { 0.0f };
    // v0.3 modulation, for the UI: every source's value (latest hit for per-hit sources) and each link's live offset
    std::array<std::atomic<float>, kNumModSources> source {};
    std::array<std::atomic<float>, kMaxLinks> linkLive {};
    // output EQ: each band's current gain (static + dynamic), for the curve
    std::array<std::atomic<float>, kEqBands> outEqGain {};
};

/// v0.3 LFO value for a shape id (see lfoShapeNames), using the shared Modulator.
inline float lfoValue (pvst::Modulator& m, int shape, double hz, double dt)
{
    static constexpr int map[] = { 0, 1, 2, 2, 3, 4, 5, 6 };
    const int sh = map[juce::jlimit (0, 7, shape)];
    const double v = m.advance (sh, hz, dt);
    return (float) (shape == LfoSawDown ? -v : v);
}

class SaneEngine
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        // A line must hold one period of the lowest pitch (16 Hz) plus headroom for downward glides.
        lineSize = 1;
        while (lineSize < (int) (sr / 12.0) + 8) lineSize <<= 1;
        // line 0 can be LONG (v0.2: loop time in ms / BPM up to ~2 s, Delay core = echo-like feedback)
        longSize = 1;
        while (longSize < (int) (kMaxLoopSeconds * sr) + 8) longSize <<= 1;
        insSize = 1;
        while (insSize < (int) (0.012 * sr) + 8) insSize <<= 1;
        linePool.assign ((size_t) (kMaxVoices * kMaxLines * lineSize), 0.0f);
        longPool.assign ((size_t) (kMaxVoices * longSize), 0.0f);
        insPool.assign ((size_t) (kMaxVoices * (kMaxLines + 2) * kNumSlots * insSize), 0.0f);
        excPool.assign ((size_t) (kMaxVoices * lineSize), 0.0f);
        for (int v = 0; v < kMaxVoices; ++v)
        {
            auto& vc = voices[(size_t) v];
            vc.excBuf = excPool.data() + (size_t) (v * lineSize);
            for (int l = 0; l < kMaxLines; ++l)
            {
                auto& ln = vc.lines[(size_t) l];
                ln.buf = l == 0 ? longPool.data() + (size_t) (v * longSize) : linePool.data() + (size_t) ((v * kMaxLines + l) * lineSize);
                ln.mask = lineSize - 1;   // line 0 grows to its long buffer only when a voice needs it (growLine0)
                ln.spread = 0.0f;
                for (int s = 0; s < kNumSlots; ++s)
                {
                    auto& is = ln.ins[(size_t) s];
                    is.buf = insPool.data() + (size_t) (((v * (kMaxLines + 2) + l) * kNumSlots + s) * insSize);
                    is.mask = insSize - 1;
                    is.rng = dsp::Rng ((uint32_t) (v * 7919 + l * 104729 + s * 13 + 1));
                }
            }
            for (int c = 0; c < 2; ++c)   // after-loop slots: one state per output channel
                for (int s = 0; s < kNumSlots; ++s)
                {
                    auto& is = vc.post[(size_t) c][(size_t) s];
                    is.buf = insPool.data() + (size_t) (((v * (kMaxLines + 2) + kMaxLines + c) * kNumSlots + s) * insSize);
                    is.mask = insSize - 1;
                    is.rng = dsp::Rng ((uint32_t) (v * 31 + c * 977 + s * 7 + 5));
                }
            vc.reset (lineSize);
            vc.P = &prm;
            for (int l = 0; l < kNumLfos; ++l) vc.lfo[(size_t) l].reset ((uint32_t) (v * 17 + l * 101 + 3));
        }
        for (int l = 0; l < kNumLfos; ++l) globalLfo[(size_t) l].reset ((uint32_t) (l * 7 + 1));
        outEq.reset();
        scopeVoice = -1;
        envAtt = (float) (1.0 - std::exp (-1.0 / (0.001 * sr)));
        envRel = (float) std::exp (-1.0 / (0.03 * sr));
    }

    void setParams (const EngineParams& p) { prm = p; }
    const EngineParams& params() const { return prm; }

    /// v0.3: this block's modulation links (sorted by target offset, see ModLinkRT).
    void setLinks (const ModLinkRT* l, int n)
    {
        nLinks = std::min (n, kMaxLinks);
        voiceLinks = ratioLinks = false;
        for (int i = 0; i < nLinks; ++i)
        {
            links[(size_t) i] = l[i];
            voiceLinks |= ! l[i].global;
            ratioLinks |= l[i].ratio;
        }
    }
    void setModWheel (float v) { wheel = juce::jlimit (0.0f, 1.0f, v); }
    void setPressure (float v) { pressure = juce::jlimit (0.0f, 1.0f, v); }
    void setPolyPressure (int note, float v)
    {
        for (auto& vc : voices) if (vc.active && vc.note == note) vc.polyPress = juce::jlimit (0.0f, 1.0f, v);
    }

    void noteOn (int note, float velocity)
    {
        // Re-strike the voice already ringing this note, else a free one, else the quietest.
        int idx = -1;
        for (int i = 0; i < kMaxVoices; ++i)
            if (voices[(size_t) i].active && voices[(size_t) i].note == note && ! voices[(size_t) i].muting) { idx = i; break; }
        if (idx < 0)
            for (int i = 0; i < kMaxVoices; ++i)
                if (! voices[(size_t) i].active) { idx = i; break; }
        bool fresh = true;
        if (idx < 0)
        {
            float best = 1e9f;
            for (int i = 0; i < kMaxVoices; ++i)
                if (voices[(size_t) i].env < best) { best = voices[(size_t) i].env; idx = i; }
            voices[(size_t) idx].reset (lineSize);
        }
        else if (voices[(size_t) idx].active)
            fresh = false;
        auto& v = voices[(size_t) idx];
        if (fresh) v.reset (lineSize);
        strike (v, note, velocity, fresh);
        scopeVoice = idx;
        scopeN = 0;
        for (auto& b : report.scope) b.store (0.0f, std::memory_order_relaxed);
        report.scopeFill.store (0);
        setHeld (note, true);
    }

    void noteOff (int note)
    {
        setHeld (note, false);
        // Drums ring out on their own. Only a self-oscillating loop is stopped by note-off.
        for (auto& v : voices)
            if (v.active && v.note == note && feedbackSelfOsc (v.P->feedback)) v.muting = true;
    }

    void allNotesOff()
    {
        for (auto& v : voices) if (v.active) v.muting = true;
        report.held[0].store (0); report.held[1].store (0);
    }

    void setPitchBend (float semis) { bendSemis = semis; }

    /// Adds the voices into out (stereo). out must be cleared by the caller.
    /// Runs in chunks of at most one control block, so the free LFOs move smoothly (not once per host block).
    void render (float* outL, float* outR, int numSamples)
    {
        globalRatios = computeRatios (prm);
        nActive = nAfter = 0;
        for (int s = 0; s < kNumSlots; ++s)
        {
            if (prm.slotType[(size_t) s] == SlotOff) continue;
            if (prm.slotPlace[(size_t) s] == PlaceLoop) active[nActive++] = s; else after[nAfter++] = s;
        }
        for (int done = 0; done < numSamples;)
        {
            if (globalCtrlLeft <= 0)
            {
                for (int l = 0; l < kNumLfos; ++l)
                    globalLfoVal[(size_t) l] = lfoValue (globalLfo[(size_t) l], prm.lfoShape[(size_t) l], prm.lfoHz[(size_t) l], (double) kCtrl / sr);
                globalCtrlLeft = kCtrl;
            }
            const int n = std::min (numSamples - done, globalCtrlLeft);
            for (int vi = 0; vi < kMaxVoices; ++vi)
            {
                auto& v = voices[(size_t) vi];
                if (v.active) renderVoice (v, outL + done, outR + done, n, vi == scopeVoice);
            }
            globalCtrlLeft -= n;
            done += n;
        }
        report.activeVoices.store (activeVoices(), std::memory_order_relaxed);
        publishModulation();
    }

    /// v0.3: the output EQ (5 dynamic bands) on the summed voices. In place, stereo. Called after render().
    void processOutput (float* L, float* R, int numSamples)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            if (outCtrlLeft <= 0)
            {
                updateOutEq();
                outCtrlLeft = kCtrl;
            }
            --outCtrlLeft;
            if (! outEq.on) continue;
            L[i] = outEq.process (L[i], 0);
            R[i] = outEq.process (R[i], 1);
        }
    }

    HitReport report;

    // ---- for tests ----
    int activeVoices() const { int n = 0; for (auto& v : voices) n += v.active ? 1 : 0; return n; }
    double sampleRate() const { return sr; }
    float voiceLineLength (int voice, int line) const { return voices[(size_t) voice].lines[(size_t) line].L; }
    /// The value a voice currently uses for a parameter field (after modulation), e.g. offsetof-like via EngineParams::field.
    float voiceParam (int voice, const juce::String& id) const
    {
        auto copy = *voices[(size_t) voice].P;
        const float* f = EngineParams::field (copy, id);
        return f != nullptr ? *f : 0.0f;
    }
    int lastVoice() const { return scopeVoice; }
    juce::String debugVoice (int voice) const
    {
        const auto& v = voices[(size_t) voice];
        return "g " + juce::String (v.lines[0].g, 4) + " gov " + juce::String (v.gov, 3) + " mute " + juce::String (v.muteGain, 3)
             + " env " + juce::String (v.env, 4) + " L " + juce::String (v.lines[0].L, 2) + " comp " + juce::String (v.lines[0].lpComp, 3);
    }

private:
    struct Line
    {
        float* buf = nullptr;
        int w = 0;
        float L = 100.0f, Lstep = 0.0f;      // current delay (samples) and per-sample ramp
        float g = 0.9f, gStep = 0.0f;        // loop gain
        float lpCoef = 1.0f, lpState = 0.0f, lpComp = 1.0f;
        float hpR = 0.9995f, hpX1 = 0.0f, hpY1 = 0.0f;  // DC guard inside the loop
        float bpB0 = 0.0f, bpA1 = 0.0f, bpA2 = 0.0f, bpX1 = 0.0f, bpX2 = 0.0f, bpY1 = 0.0f, bpY2 = 0.0f;
        float exX1 = 0.0f, exX2 = 0.0f, exY1 = 0.0f, exY2 = 0.0f;  // Partials: the hit's own band-pass (same coefficients)
        float inj = 0.0f, panL = 0.707f, panR = 0.707f;
        float inc = 0.0f;                    // line frequency as cycles/sample (ring mod "follow")
        int mask = 0;                        // buffer size - 1 (line 0 has a long buffer)
        float spread = 0.0f;                 // -1..+1 across the lines (slots with SPREAD detune each line differently)
        bool live = true;                    // v0.3: false = the mode is above Nyquist (silent): skipped entirely
        float cF = -1.0f, cDamp = -1.0f;     // v0.3: cache key of the filter maths in control()
        int cCore = -1;
        double cPhase = 0.0, cT60 = -1.0, cL = -1.0, cG = 0.0;
        std::array<dsp::InsertState, kNumSlots> ins;
    };

    struct Voice
    {
        bool active = false, muting = false, jump = true;
        int note = 60;
        float vel = 0.8f, strikeR = 0.3f;
        double t = 0.0;                       // seconds since the last strike
        float env = 0.0f, peak = 1e-6f;       // output envelope follower, its max since the strike
        float muteGain = 1.0f, gov = 1.0f;
        int quietCtrl = 0;
        std::array<float, kMaxLines> weights {};
        dsp::BurstGen burst;
        float* excBuf = nullptr;              // strike comb delay line (mono)
        int excW = 0;
        float combDelay = 0.0f;
        int ctrlLeft = 0;
        float f0 = 100.0f;                    // current loop frequency (after-loop slots use it for "follow pitch")
        std::array<std::array<dsp::InsertState, kNumSlots>, 2> post;
        // output high-pass (2nd-order Butterworth, half an octave+ below the lowest mode): removes sub-bass outside the loop
        float ob0 = 1.0f, ob1 = 0.0f, ob2 = 0.0f, oa1 = 0.0f, oa2 = 0.0f;
        std::array<float, 2> ox1 {}, ox2 {}, oy1 {}, oy2 {};
        std::array<Line, kMaxLines> lines;
        // ---- v0.3 ----
        EngineParams vp;                      // this voice's (modulated) parameters
        const EngineParams* P = nullptr;      // = &vp when links touch this voice, else the shared parameters
        std::array<float, kNumModSources> src {};
        float randVal = 0.0f, polyPress = 0.0f;
        std::array<pvst::Modulator, kNumLfos> lfo;   // "every hit" LFOs (restarted by each strike)
        std::array<float, kNumLfos> lfoVal {};
        std::array<dsp::SlotCoeffs, kNumSlots> sc {};
        std::array<float, kNumSlots> dynLvl {};      // Dyn EQ: smoothed level (dB) per slot
        std::array<std::array<float, 4>, kNumSlots> scKey {}; // last (type, a, b, c) the coefficients were made from
        std::array<double, kMaxLines> ratios {};
        dsp::Tone3 tone;
        float norm = 1.0f, direct = 0.0f, rc = 1.0f, rs = 0.0f, outGain = 1.0f;
        int nLines = 8, nLive = 0;
        std::array<int, kMaxLines> liveIdx {};
        bool longLine = false;                // line 0 uses the long (2 s) buffer (Delay core with a fixed loop time)

        void reset (int lineSize)
        {
            active = muting = false;
            jump = true;
            env = 0.0f; peak = 1e-6f; muteGain = 1.0f; gov = 1.0f; quietCtrl = 0; t = 0.0; ctrlLeft = 0;
            nLive = 0;
            longLine = false;
            for (auto& ln : lines)
            {
                // (v0.3 CPU) only the part of the buffer the line uses: line 0's 2-second buffer is wiped only when a
                // voice actually used it as a long echo loop (that wipe was ~0.5 MB of memset on every new note)
                if (ln.buf != nullptr) std::fill (ln.buf, ln.buf + ln.mask + 1, 0.0f);
                ln.mask = std::min (ln.mask, lineSize - 1);
                ln.cF = -1.0f;
                ln.w = 0; ln.lpState = 0.0f; ln.hpX1 = ln.hpY1 = 0.0f; ln.bpX1 = ln.bpX2 = ln.bpY1 = ln.bpY2 = 0.0f; ln.exX1 = ln.exX2 = ln.exY1 = ln.exY2 = 0.0f; ln.Lstep = 0.0f; ln.gStep = 0.0f;
                for (auto& is : ln.ins) is.clear();
            }
            if (excBuf != nullptr) std::fill (excBuf, excBuf + lineSize, 0.0f);
            excW = 0;
            ox1.fill (0.0f); ox2.fill (0.0f); oy1.fill (0.0f); oy2.fill (0.0f);
            for (auto& ch : post) for (auto& is : ch) is.clear();
            tone.reset();
            dynLvl.fill (-120.0f);
            for (auto& k : scKey) k.fill (-1.0f);
            polyPress = 0.0f;
        }
    };

    /// v0.3 output EQ: 5 bands, each with its own level detector (band-pass at the band's frequency), so a band moves
    /// when ITS part of the sound gets loud (a real dynamic EQ). Coefficients are recomputed every control block.
    struct OutEq
    {
        std::array<pvst::eq::Section, kEqBands> sec {}, det {};
        std::array<std::array<pvst::eq::State, kEqBands>, 2> st {}, dst {};
        std::array<float, kEqBands> lvl {};   // detector envelope (linear peak)
        std::array<bool, kEqBands> act {};
        float rel = 0.999f;
        bool on = false;
        void reset() { for (auto& c : st) for (auto& x : c) x = {}; for (auto& c : dst) for (auto& x : c) x = {}; lvl.fill (0.0f); }
        float process (float x, int ch)
        {
            for (int b = 0; b < kEqBands; ++b)
            {
                if (! act[(size_t) b]) continue;
                const float d = std::abs (pvst::eq::tick (det[(size_t) b], dst[(size_t) ch][(size_t) b], x));
                auto& l = lvl[(size_t) b];
                l = d > l ? d : l * rel;
                x = pvst::eq::tick (sec[(size_t) b], st[(size_t) ch][(size_t) b], x);
            }
            return x;
        }
    };

    void setHeld (int note, bool on)
    {
        if (note < 0 || note > 127) return;
        auto& a = report.held[(size_t) (note >> 6)];
        const uint64_t bit = 1ull << (note & 63);
        if (on) a.fetch_or (bit); else a.fetch_and (~bit);
    }

    // ---------------------------------------------------------------------------------------------------------
    // v0.3 modulation
    // ---------------------------------------------------------------------------------------------------------
    /// The source values of a voice right now (per-hit ones from its strike, the rest shared).
    void voiceSources (Voice& v)
    {
        auto& s = v.src;
        s[SrcVel] = v.vel;
        s[SrcKey] = juce::jlimit (-1.0f, 1.0f, (float) (v.note - 60) / 36.0f);   // C4 = 0, C1 = -1, C7 = +1
        s[SrcRand] = v.randVal;
        for (int e = 0; e < kNumEnvs; ++e)
            s[(size_t) (SrcEnv1 + e)] = dsp::envShape (v.t, prm.envAtt[(size_t) e], prm.envDec[(size_t) e], prm.envCurve[(size_t) e]);
        for (int l = 0; l < kNumLfos; ++l)
            s[(size_t) (SrcLfo1 + l)] = prm.lfoRetrig[(size_t) l] ? v.lfoVal[(size_t) l] : globalLfoVal[(size_t) l];
        s[SrcWheel] = wheel;
        s[SrcPress] = std::max (pressure, v.polyPress);
    }

    /// Applies the links to a parameter copy. `global` = output-stage links only, else voice links only.
    void applyLinks (EngineParams& dst, const std::array<float, kNumModSources>& src, bool global) const
    {
        for (int i = 0; i < nLinks;)
        {
            const auto& l = links[(size_t) i];
            float norm = l.baseNorm;
            int j = i;
            for (; j < nLinks && links[(size_t) j].offset == l.offset; ++j) norm += links[(size_t) j].amount * src[(size_t) links[(size_t) j].src];
            if (l.global == global && l.param != nullptr)
                *reinterpret_cast<float*> (reinterpret_cast<char*> (&dst) + l.offset) = l.param->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, norm));
            i = j;
        }
    }

    void evalVoiceParams (Voice& v)
    {
        voiceSources (v);
        if (! voiceLinks) { v.P = &prm; return; }
        v.vp = prm;
        applyLinks (v.vp, v.src, false);
        v.P = &v.vp;
    }

    /// Source values for the global (output EQ) stage: the latest hit's per-hit values, the free LFOs, wheel, pressure.
    std::array<float, kNumModSources> globalSources()
    {
        std::array<float, kNumModSources> s {};
        if (scopeVoice >= 0) s = voices[(size_t) scopeVoice].src;
        if (scopeVoice < 0 || ! voices[(size_t) scopeVoice].active)
            for (int e = 0; e < kNumEnvs; ++e) s[(size_t) (SrcEnv1 + e)] = 0.0f;
        for (int l = 0; l < kNumLfos; ++l)
            if (! prm.lfoRetrig[(size_t) l] || scopeVoice < 0) s[(size_t) (SrcLfo1 + l)] = globalLfoVal[(size_t) l];
        s[SrcWheel] = wheel;
        s[SrcPress] = pressure;
        return s;
    }

    void publishModulation()
    {
        const auto s = globalSources();
        for (int k = 0; k < kNumModSources; ++k) report.source[(size_t) k].store (s[(size_t) k], std::memory_order_relaxed);
        for (int i = 0; i < nLinks; ++i)
        {
            const auto& l = links[(size_t) i];
            if (l.index >= 0 && l.index < kMaxLinks) report.linkLive[(size_t) l.index].store (l.amount * s[(size_t) l.src], std::memory_order_relaxed);
        }
    }

    void updateOutEq()
    {
        const EngineParams* P = &prm;
        bool anyGlobal = false;
        for (int i = 0; i < nLinks; ++i) anyGlobal |= links[(size_t) i].global;
        if (anyGlobal)
        {
            gp = prm;
            applyLinks (gp, globalSources(), true);
            P = &gp;
        }
        outEq.on = P->oeqOn;
        outEq.rel = (float) std::exp (-1.0 / (std::max (1.0f, P->oeqSpeed) * 0.001 * sr));
        for (int b = 0; b < kEqBands; ++b)
        {
            const auto& band = P->outEq[(size_t) b];
            const bool act = std::abs (band.gain) > 0.01f || std::abs (band.dyn) > 0.01f;
            if (act && ! outEq.act[(size_t) b]) { for (auto& c : outEq.st) c[(size_t) b] = {}; for (auto& c : outEq.dst) c[(size_t) b] = {}; outEq.lvl[(size_t) b] = 0.0f; }
            outEq.act[(size_t) b] = act;
            float g = band.gain;
            if (act)
            {
                const float lvlDb = 20.0f * std::log10 (outEq.lvl[(size_t) b] + 1e-9f);
                g += band.dyn * dynAmount (lvlDb, P->oeqThr);
                outEq.sec[(size_t) b] = pvst::eq::makeSection (dsp::eqBandType (b, kEqBands), band.freq, band.q, g, sr);
                outEq.det[(size_t) b] = pvst::eq::makeSection (pvst::eq::BandPass, band.freq, std::max (0.5f, band.q), 0.0, sr);
            }
            report.outEqGain[(size_t) b].store (act && outEq.on ? g : 0.0f, std::memory_order_relaxed);
        }
    }

    // ---------------------------------------------------------------------------------------------------------
    void strike (Voice& v, int note, float velocity, bool fresh)
    {
        v.active = true;
        v.muting = false;
        v.muteGain = 1.0f;
        v.note = note;
        v.vel = velocity;
        v.t = 0.0;
        v.peak = std::max (1e-6f, v.env);
        v.quietCtrl = 0;
        v.randVal = rng.next();
        for (int l = 0; l < kNumLfos; ++l)
            if (prm.lfoRetrig[(size_t) l]) { v.lfo[(size_t) l].restart(); v.lfoVal[(size_t) l] = lfoValue (v.lfo[(size_t) l], prm.lfoShape[(size_t) l], prm.lfoHz[(size_t) l], 0.0); }
        if (fresh) { v.ctrlLeft = 0; v.jump = true; }
        evalVoiceParams (v);   // the parameters at the moment of the hit (velocity / key / random links apply here)
        const auto& p = *v.P;

        // ---- strike position: base + random (velocity / key now come from modulation links) ----
        float r = p.stBase + p.stRandom * rng.next();
        r = std::clamp (r, 0.0f, 0.96f);
        v.strikeR = r;
        // strike position changes the TIMBRE (which modes get the energy), velocity the LOUDNESS: the weights are
        // RMS-normalised over the core's lines, so a rim hit (many modes) isn't louder than a centre hit (few modes).
        double sumSq = 0.0;
        const int nl = linesForCore (p.core);
        const auto ratios = computeRatios (p);
        for (int i = 0; i < kMaxLines; ++i)
        {
            v.weights[(size_t) i] = (float) dsp::modes::strikeWeight (p.table, i, r);
            // (Partials: include the band-pass capture factor 1/ratio that the injection applies, see control())
            const double cap = p.core == CorePartials ? std::pow (std::max (0.25, ratios[(size_t) i]), 2.0) : 1.0;
            if (i < nl) sumSq += (double) v.weights[(size_t) i] * v.weights[(size_t) i] * std::pow (i + 1.0, -2.0 * p.rolloff) * cap;
        }
        const float wn = (float) (1.0 / std::sqrt (std::max (1e-9, sumSq / nl)) * kStrikeRef);
        for (auto& w : v.weights) w *= wn;

        // ---- the burst: RANDOM = new noise on every note, varied by the amount; LOCK = the very same burst every hit ----
        const bool lock = p.exNoise == NoiseLock;
        const float rnd = lock ? 0.0f : std::clamp (p.exRandom, 0.0f, 1.0f);
        dsp::BurstSettings b;
        b.seed = lock ? (uint32_t) std::max (1, p.exSeed) * 2654435761u | 1u : rng.bits() | 1u;
        b.lengthMs = p.exLength * (1.0f + rnd * 0.8f * rng.next());
        b.lengthMs = std::clamp (b.lengthMs, 0.2f, 200.0f);
        b.color = std::clamp (p.exColor + rnd * 0.3f * rng.next(), 0.0f, 1.0f);
        b.grain = std::clamp (p.exGrain * (1.0f + rnd * rng.next()), 0.0f, 1.0f);
        b.attackMs = p.exAttack;
        b.holdMs = p.exHold;
        b.level = (float) std::pow (10.0, p.exLevelDb / 20.0) * (0.15f + 0.85f * velocity * velocity) * (1.0f + rnd * 0.25f * rng.next());
        // the envelope changes the character (stick .. brush .. push), not the loudness: keep the burst's energy constant
        b.level /= std::sqrt (std::max (0.05f, dsp::burstEnergy (b.attackMs, b.holdMs, b.lengthMs)));
        b.spread = p.exSpread;
        v.burst.start (b, sr);
        v.tone.set (p.exLow, p.exMid, p.exMidFreq, p.exHigh, sr);
        // pluck-position comb on the exciter (Delay core): delay = r/2 of the fundamental's period
        v.combDelay = 0.0f;

        report.note.store (note);
        report.velocity.store (velocity);
        report.strikeR.store (r);
        report.seed.store (b.seed);
        report.burstLength.store (b.lengthMs);
        report.burstColor.store (b.color);
        report.burstGrain.store (b.grain);
        report.burstAttack.store (b.attackMs);
        report.burstHold.store (b.holdMs);
        report.counter.fetch_add (1);
    }

    /// Per-voice slot coefficients (v0.3: slot knobs can be modulated per voice, and Dyn EQ follows the voice's level).
    void updateSlots (Voice& v, int n)
    {
        const auto& p = *v.P;
        for (int k = 0; k < nActive + nAfter; ++k)
        {
            const int s = k < nActive ? active[k] : after[k - nActive];
            const int type = p.slotType[(size_t) s];
            const bool inLoop = p.slotPlace[(size_t) s] == PlaceLoop;
            auto& key = v.scKey[(size_t) s];
            const float kt = (float) (type * 2 + (inLoop ? 0 : 1));
            if (type != SlotDynEq && dsp::sameValue (key[0], kt) && dsp::sameValue (key[1], p.slotA[(size_t) s]) && dsp::sameValue (key[2], p.slotB[(size_t) s]) && dsp::sameValue (key[3], p.slotC[(size_t) s]))
                continue;   // unchanged: keep the coefficients (saves the tan / pow per control block)
            key = { kt, p.slotA[(size_t) s], p.slotB[(size_t) s], p.slotC[(size_t) s] };
            v.sc[(size_t) s] = dsp::makeSlotCoeffs (type, p.slotA[(size_t) s], p.slotB[(size_t) s], p.slotC[(size_t) s], sr, inLoop);
            if (type == SlotDynEq)
            {
                // level of this voice before the output knob (so OUTPUT doesn't move the threshold)
                const float lvl = 20.0f * std::log10 (v.env / std::max (1e-6f, v.outGain) + 1e-9f);
                const float coef = std::exp (-(float) n / (dynEqSpeedMs (p.slotB[(size_t) s]) * 0.001f * (float) sr));
                auto& d = v.dynLvl[(size_t) s];
                d = lvl > d ? lvl + (d - lvl) * coef * 0.5f : lvl + (d - lvl) * coef;   // rises a bit faster than it falls
                const float x = dynAmount (d, dynEqThresholdDb (p.slotA[(size_t) s]));
                const float loopScale = inLoop ? (float) std::clamp (1.0 / (std::max (1.0f, v.f0) * 0.05), 0.0, 1.0) : 1.0f;
                dsp::setDynEq (v.sc[(size_t) s], p.slotEq[(size_t) s].data(), kEqBands, x, loopScale, p.slotC[(size_t) s], sr);
            }
        }
    }

    /// Control-rate update: pitch, delay targets, gains, filters. Runs every kCtrl samples per voice.
    void control (Voice& v, int n)
    {
        // v0.3: advance this voice's "every hit" LFOs, then its modulated parameters
        for (int l = 0; l < kNumLfos; ++l)
            if (prm.lfoRetrig[(size_t) l]) v.lfoVal[(size_t) l] = lfoValue (v.lfo[(size_t) l], prm.lfoShape[(size_t) l], prm.lfoHz[(size_t) l], (double) n / sr);
        evalVoiceParams (v);
        const auto& p = *v.P;
        const auto& ratios = (ratioLinks && v.P == &v.vp) ? (v.ratios = computeRatios (p)) : globalRatios;
        const int nLines = linesForCore (p.core);
        v.nLines = nLines;
        // ---- pitch ----
        const double drawn = p.pitchAmt * std::exp (-v.t / std::max (0.002, (double) p.pitchTime * 0.001));
        const double e = std::clamp ((double) (v.env / std::max (1e-6f, v.peak)), 0.0, 1.0);
        const double tens = p.tension * v.vel * e * e;
        const double offset = p.tune + p.fine * 0.01 + bendSemis + drawn + tens;
        // LOOP TIME: Keys = the played key sets the loop (pitched drum). Hz / ms / BPM = a fixed loop length (like a
        // delay); KEY TRACK bends it with the keys around C4 (100 % = semitones).
        double fBase;
        switch (p.loopMode)
        {
            case LoopHz:  fBase = p.loopHz * std::pow (2.0, p.keyTrack * (v.note - 60) / 12.0); break;
            case LoopMs:  fBase = 1000.0 / std::max (0.05f, p.loopMs) * std::pow (2.0, p.keyTrack * (v.note - 60) / 12.0); break;
            case LoopBpm: fBase = 1.0 / std::max (0.001f, p.loopBeatSec) * std::pow (2.0, p.keyTrack * (v.note - 60) / 12.0); break;
            default:      fBase = 440.0 * std::pow (2.0, (v.note - 69) / 12.0); break;
        }
        // Only the Delay core's single loop may be long (echo); Membrane / Partials stay pitched (>= 16 Hz).
        const double fMin = p.core == CoreDelay ? 1.0 / (kMaxLoopSeconds - 0.05) : 16.0;
        const double f0 = std::clamp (fBase * std::pow (2.0, offset / 12.0), fMin, 0.45 * sr);
        v.f0 = (float) f0;
        if (! v.longLine && sr / f0 + 16.0 > (double) lineSize) growLine0 (v);

        // ---- per-voice output values (v0.3: modulatable) ----
        const bool partials = p.core == CorePartials;
        const float theta = (float) (nLines > 1 ? p.coupling * (partials ? 0.15 : 1.0) * dsp::kPi * 0.25 : 0.0);
        v.rc = std::cos (theta); v.rs = std::sin (theta);
        v.outGain = (float) std::pow (10.0, p.gainDb / 20.0);
        // output level: lines add up, so normalise gently (N^0.25) — keeps the three cores at similar loudness
        v.norm = v.outGain / std::sqrt (std::sqrt ((float) nLines)) * kOutMakeup[(size_t) juce::jlimit (0, 2, p.core)];
        v.direct = p.exDirectDb <= -59.9f ? 0.0f : (float) std::pow (10.0, p.exDirectDb / 20.0) * 0.5f;
        if (v.burst.isActive()) v.tone.set (p.exLow, p.exMid, p.exMidFreq, p.exHigh, sr);
        updateSlots (v, n);

        // ---- decay ----
        double t60 = feedbackToT60 (p.feedback);
        const double over = feedbackOverdrive (p.feedback);
        const bool selfOsc = feedbackSelfOsc (p.feedback);

        // ---- length / mute: a hand on the skin (fast extra damping) ----
        if (p.lengthMs < kLengthOff - 0.5f && v.t * 1000.0 > p.lengthMs) v.muting = true;
        if (v.muting) v.muteGain *= 0.82f; // ~ -60 dB in ~35 control blocks (~25 ms at 48k)

        // Delay core only (Membrane / Partials get the position from real mode shapes): a "pluck point" comb on the hit.
        // Drum logic: centre = half the period (full fundamental, odd overtones), rim = a short delay (thin, many overtones).
        v.combDelay = (p.core != CoreDelay) ? 0.0f : (float) std::clamp ((0.5 - 0.4 * v.strikeR) * sr / f0, 0.0, (double) lineSize - 4.0);

        {
            double minRatio = 1.0;
            if (p.core != CoreDelay) for (int i = 0; i < nLines; ++i) minRatio = std::min (minRatio, ratios[(size_t) i]);
            const double fc = std::clamp (0.5 * f0 * minRatio, 10.0, 0.2 * sr);
            const double w0 = 2.0 * dsp::kPi * fc / sr, al = std::sin (w0) / (2.0 * 0.70710678), cw = std::cos (w0), a0 = 1.0 + al;
            v.ob0 = (float) ((1.0 + cw) * 0.5 / a0); v.ob1 = (float) (-(1.0 + cw) / a0); v.ob2 = v.ob0;
            v.oa1 = (float) (-2.0 * cw / a0); v.oa2 = (float) ((1.0 - al) / a0);
        }

        // the damping cutoff and DC guard depend only on the core / damp setting: computed once per block, not per line
        const double dampRel = 1.0 + std::pow (1.0 - p.damp, 2.0) * 40.0;
        const double dampLongFc = 300.0 + 18000.0 * std::pow (1.0 - p.damp, 2.0);
        const double makeup = kInMakeup[(size_t) juce::jlimit (0, 2, p.core)];
        for (int i = 0; i < kMaxLines; ++i)
        {
            auto& ln = v.lines[(size_t) i];
            if (i >= nLines) { ln.inj = 0.0f; ln.gStep = (0.0f - ln.g) / (float) n; ln.live = false; continue; }
            const double ratio = (p.core == CoreDelay) ? 1.0 : ratios[(size_t) i];
            const double f = f0 * ratio;
            const bool ok = f < 0.42 * sr;
            const double w = 2.0 * dsp::kPi * std::min (f, 0.42 * sr) / sr;
            // a mode above Nyquist is silent: skip the line entirely once its loop has rung down (CPU)
            ln.live = ok || std::abs (ln.g) > 1e-4f;

            // (v0.3 CPU) the filters below depend only on (f, damp, core): a steady note reuses last block's results
            const bool same = dsp::sameValue (ln.cF, (float) f) && dsp::sameValue (ln.cDamp, p.damp) && ln.cCore == p.core;
            double lpPhaseDelay = ln.cPhase;
            if (! same)
            {
                ln.cF = (float) f; ln.cDamp = p.damp; ln.cCore = p.core;
                // damping low-pass (Delay / Membrane): cutoff tied to the line's frequency. Its gain and phase
                // at f are compensated, so the mode itself keeps its pitch and decay; only the line's harmonics die.
                double comp = 1.0, a = 1.0;
                lpPhaseDelay = 0.0;
                if (! partials)
                {
                    // long (echo) loops: tie the damping to an absolute cutoff instead (else a 2 Hz loop would be muffled)
                    const double fc = std::min (0.45 * sr, f < 40.0 ? dampLongFc : f * dampRel);
                    a = 1.0 - std::exp (-2.0 * dsp::kPi * fc / sr);
                    const double re = 1.0 - (1.0 - a) * std::cos (w), im = (1.0 - a) * std::sin (w);
                    const double mag = a / std::sqrt (re * re + im * im);
                    comp = 1.0 / std::max (0.05, mag);
                    lpPhaseDelay = std::atan2 (im, re) / std::max (1e-9, w);
                }
                // DC guard inside the loop: a gentle one-pole high-pass far below f (max 5 Hz). Without it a loop gain > 1
                // (self-oscillation, biased saturation) latches onto DC. Its tiny gain loss and phase lead at f are compensated.
                // (Any high-pass in a loop also creates a weak "phantom" mode far below the pitch; the per-voice output
                // high-pass below removes it, outside the loop, where it can't touch tuning or stability.)
                {
                    const double fc = std::min (5.0, f * 0.03);
                    const double R = std::exp (-2.0 * dsp::kPi * fc / sr);
                    const std::complex<double> z1 = std::polar (1.0, -w);
                    const auto h = (1.0 - z1) / (1.0 - R * z1);
                    comp /= std::max (0.5, std::abs (h));
                    lpPhaseDelay -= std::arg (h) / std::max (1e-9, w);
                    ln.hpR = (float) R;
                }
                ln.lpCoef = (float) a;
                ln.lpComp = (float) comp;

                // band-pass inside the loop (Partials): zero phase at f, so no pitch error.
                if (partials && ok)
                {
                    const double q = 9.0;
                    const double alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
                    ln.bpB0 = (float) (alpha / a0);
                    ln.bpA1 = (float) (-2.0 * std::cos (w) / a0);
                    ln.bpA2 = (float) ((1.0 - alpha) / a0);
                }
            ln.cPhase = lpPhaseDelay;
            }

            const double Ltarget = std::clamp (sr / f - lpPhaseDelay, 2.5, (double) ln.mask - 6.0);
            ln.Lstep = (float) ((Ltarget - ln.L) / n);
            if (v.jump) { ln.L = (float) Ltarget; ln.Lstep = 0.0f; } // first block of a fresh voice: jump

            // per-line decay: higher modes die faster with DAMP
            const double t60i = t60 / (1.0 + p.damp * 2.5 * std::max (0.0, ratio - 1.0));
            double g;
            if (selfOsc) g = over;
            else if (same && dsp::sameValue (ln.cT60, t60i) && dsp::sameValue (ln.cL, Ltarget)) g = ln.cG;   // steady: no pow
            else { g = std::pow (10.0, -3.0 * (Ltarget / sr) / std::max (0.005, t60i)); ln.cT60 = t60i; ln.cL = Ltarget; ln.cG = g; }
            g *= v.gov * v.muteGain;
            if (! ok) g = 0.0;
            ln.gStep = (float) ((g - ln.g) / n);
            if (v.jump) { ln.g = (float) g; ln.gStep = 0.0f; }

            // injection: strike weight x rolloff, normalised by line count
            const double roll = std::pow ((double) (i + 1), -(double) p.rolloff);
            const double w8 = (p.core == CoreDelay) ? 1.0 : v.weights[(size_t) i] * roll;
            // Partials: a constant-Q band-pass catches noise energy in proportion to its frequency; 1/sqrt(ratio) evens that
            // out, so high modes aren't louder just because they are high (and rim hits aren't louder than centre hits).
            const double capture = partials ? 1.0 / std::sqrt (std::max (0.25, ratio)) : 1.0;
            ln.inj = ok ? (float) (makeup * w8 * capture / std::sqrt ((double) nLines)) : 0.0f;
            ln.inc = (float) (f / sr);
            ln.spread = nLines > 1 ? (float) (2.0 * i / (nLines - 1) - 1.0) : 0.0f;

            // stereo: lines alternate left / right, spread by WIDTH
            const double side = nLines == 1 ? 0.0 : ((i % 2 == 0) ? -1.0 : 1.0) * (0.35 + 0.65 * (double) (i + 1) / nLines);
            const double pan = 0.5 + 0.5 * p.width * side;
            ln.panL = (float) std::cos (pan * dsp::kPi * 0.5);
            ln.panR = (float) std::sin (pan * dsp::kPi * 0.5);
        }
        v.nLive = 0;
        for (int i = 0; i < nLines; ++i) if (v.lines[(size_t) i].live) v.liveIdx[(size_t) v.nLive++] = i;
        v.t += (double) n / sr;
        v.jump = false;
    }

    /// Line 0 switches from its short ring to the long (2 s) buffer when a loop longer than the short ring is asked for
    /// (Delay core, Hz / ms / BPM). The audio already in the short ring is kept in place (positions are remapped), so
    /// switching while a note rings doesn't click. Back to short only when the voice is reset.
    void growLine0 (Voice& v)
    {
        auto& ln = v.lines[0];
        const int w = ln.w;
        for (int i = 0; i <= w; ++i) ln.buf[i + lineSize] = ln.buf[i];
        std::fill (ln.buf, ln.buf + w + 1, 0.0f);
        std::fill (ln.buf + w + lineSize + 1, ln.buf + longSize, 0.0f);
        ln.w = w + lineSize;
        ln.mask = longSize - 1;
        v.longLine = true;
    }

    /// One in-loop slot over all live lines of a voice: the slot type is decided once here (v0.3 CPU work).
    template <int T>
    static void runSlotT (Voice& v, int slot, float* s)
    {
        const auto& c = v.sc[(size_t) slot];
        for (int q = 0; q < v.nLive; ++q)
        {
            const int l = v.liveIdx[(size_t) q];
            auto& ln = v.lines[(size_t) l];
            s[l] = ln.ins[(size_t) slot].template proc<T> (s[l], c, ln.L, ln.inc, ln.spread);
        }
    }
    static void runSlot (Voice& v, int slot, float* s)
    {
        switch (v.sc[(size_t) slot].type)
        {
            case 1: runSlotT<1> (v, slot, s); break;
            case 2: runSlotT<2> (v, slot, s); break;
            case 3: runSlotT<3> (v, slot, s); break;
            case 4: runSlotT<4> (v, slot, s); break;
            case 5: runSlotT<5> (v, slot, s); break;
            case 6: runSlotT<6> (v, slot, s); break;
            case 7: runSlotT<7> (v, slot, s); break;
            case 8: runSlotT<8> (v, slot, s); break;
            case 9: runSlotT<9> (v, slot, s); break;
            case 10: runSlotT<10> (v, slot, s); break;
            default: break;
        }
    }

    void renderVoice (Voice& v, float* outL, float* outR, int numSamples, bool scope)
    {
        const int mask = lineSize - 1;
        float y[kMaxLines];
        float linePeak = 0.0f;
        struct PeakOut { float& dst; float& src; ~PeakOut() { dst = std::max (dst, src); } } peakOut { dbgLinePeak, linePeak };

        for (int i = 0; i < numSamples; ++i)
        {
            if (v.ctrlLeft <= 0)
            {
                control (v, kCtrl);
                v.ctrlLeft = kCtrl;
            }
            --v.ctrlLeft;
            const int nLines = v.nLines;
            const bool partials = v.P->core == CorePartials;

            // exciter (+ v0.3 tone + pluck comb)
            float eL, eR;
            const bool burstLive = v.burst.isActive();
            if (burstLive)
            {
                v.burst.next (eL, eR);
                v.tone.process (eL, eR);
            }
            else eL = eR = 0.0f;
            if (v.combDelay >= 1.0f)
            {
                const float m = 0.5f * (eL + eR);
                v.excBuf[v.excW] = m;
                const int di = (int) v.combDelay;
                const float fr = v.combDelay - (float) di;
                const float d0 = v.excBuf[(v.excW - di) & mask], d1 = v.excBuf[(v.excW - di - 1) & mask];
                const float del = d0 + fr * (d1 - d0);
                v.excW = (v.excW + 1) & mask;
                eL -= 0.8f * del;
                eR -= 0.8f * del;
            }

            // read all lines (3rd-order Lagrange fractional delay); a silent line (mode above Nyquist) reads 0
            for (int l = 0; l < nLines; ++l) y[l] = 0.0f;
            for (int q = 0; q < v.nLive; ++q)
            {
                const int l = v.liveIdx[(size_t) q];
                auto& ln = v.lines[(size_t) l];
                ln.L += ln.Lstep;
                const float D = ln.L;
                const int di = (int) D;
                const float p = D - (float) di + 1.0f; // position relative to tap (di - 1)
                const int lm = ln.mask;
                const float x0 = ln.buf[(ln.w - (di - 1)) & lm], x1 = ln.buf[(ln.w - di) & lm];
                const float x2 = ln.buf[(ln.w - (di + 1)) & lm], x3 = ln.buf[(ln.w - (di + 2)) & lm];
                const float pm1 = p - 1.0f, pm2 = p - 2.0f, pm3 = p - 3.0f;
                const float out = -x0 * pm1 * pm2 * pm3 * (1.0f / 6.0f) + x1 * p * pm2 * pm3 * 0.5f
                                  - x2 * p * pm1 * pm3 * 0.5f + x3 * p * pm1 * pm2 * (1.0f / 6.0f);
                y[l] = out;
            }
            // coupling = lossless mixing: Givens rotations between neighbouring lines, in two staggered stages
            // ((0,1),(2,3)... then (1,2),(3,4)...,(N-1,0)). Orthogonal, so it only MOVES energy between modes, never removes it
            // (a plain I - c*Householder mix would leak energy for 0 < c < 1 and kill the ring).
            if (nLines > 1 && std::abs (v.rs) > 1e-9f)
            {
                const float rc = v.rc, rs = v.rs;
                for (int l = 0; l + 1 < nLines; l += 2)
                {
                    const float a = y[l], b = y[l + 1];
                    y[l] = rc * a - rs * b; y[l + 1] = rs * a + rc * b;
                }
                for (int l = 1; l < nLines; l += 2)
                {
                    const int m = (l + 1) % nLines;
                    const float a = y[l], b = y[m];
                    y[l] = rc * a - rs * b; y[m] = rs * a + rc * b;
                }
            }

            // v0.3 (CPU): three passes over the live lines instead of one long per-line chain: (1) the hit enters,
            // (2) every in-loop slot runs over all lines with its type decided ONCE (no switch per line per sample),
            // (3) DC guard, the loop's filter, gain, guard, write back.
            float s[kMaxLines];
            const int nLive = v.nLive;
            for (int q = 0; q < nLive; ++q)
            {
                const int l = v.liveIdx[(size_t) q];
                auto& ln = v.lines[(size_t) l];
                // the hit enters HERE, before the in-loop slots and the loop's filter: the effects shape it from the very
                // first pass, so the raw noise is never heard (only via DIRECT); the output is tapped after the filter.
                float ex = (l % 2 == 0) ? eL : eR;
                if (partials && (burstLive || std::abs (ln.exY1) + std::abs (ln.exY2) > 1e-9f)) // Partials: shape this line's share of the hit with its band-pass first, so the slots only ever
                {             // see a mode-sized signal (not the raw burst x 400 makeup, which crushed every saturator)
                    const float b = ln.bpB0 * (ex - ln.exX2) - ln.bpA1 * ln.exY1 - ln.bpA2 * ln.exY2;
                    ln.exX2 = ln.exX1; ln.exX1 = ex; ln.exY2 = ln.exY1; ln.exY1 = b;
                    ex = b;
                }
                s[l] = y[l] + ex * ln.inj;
            }
            for (int k = 0; k < nActive; ++k) runSlot (v, active[k], s);

            float oL = 0.0f, oR = 0.0f;
            for (int q = 0; q < nLive; ++q)
            {
                const int l = v.liveIdx[(size_t) q];
                auto& ln = v.lines[(size_t) l];
                float x = s[l];
                {
                    const float hp = x - ln.hpX1 + ln.hpR * ln.hpY1;
                    ln.hpX1 = x; ln.hpY1 = hp;
                    x = hp;
                }
                if (partials)
                {
                    const float b = ln.bpB0 * (x - ln.bpX2) - ln.bpA1 * ln.bpY1 - ln.bpA2 * ln.bpY2;
                    ln.bpX2 = ln.bpX1; ln.bpX1 = x; ln.bpY2 = ln.bpY1; ln.bpY1 = b;
                    x = b * ln.lpComp;
                }
                else
                {
                    ln.lpState += ln.lpCoef * (x - ln.lpState);
                    x = ln.lpState * ln.lpComp;
                }
                const float tap = x;
                ln.g += ln.gStep;
                x = dsp::guard (x * ln.g);
                ln.buf[ln.w] = x;
                linePeak = std::max (linePeak, std::abs (x));
                ln.w = (ln.w + 1) & ln.mask;
                oL += tap * ln.panL;
                oR += tap * ln.panR;
            }
            oL *= v.norm; oR *= v.norm;
            // per-voice output high-pass on the LOOP signal (removes the phantom sub mode; outside the loop)
            {
                auto hp = [&v] (float x, int c) {
                    const float o = v.ob0 * x + v.ob1 * v.ox1[(size_t) c] + v.ob2 * v.ox2[(size_t) c] - v.oa1 * v.oy1[(size_t) c] - v.oa2 * v.oy2[(size_t) c];
                    v.ox2[(size_t) c] = v.ox1[(size_t) c]; v.ox1[(size_t) c] = x; v.oy2[(size_t) c] = v.oy1[(size_t) c]; v.oy1[(size_t) c] = o;
                    return o;
                };
                oL = hp (oL, 0); oR = hp (oR, 1);
            }
            // DIRECT: the dry hit (stick attack) straight to the output, bypassing the loop
            oL += eL * v.direct; oR += eR * v.direct;
            // AFTER-LOOP slots: once, on this voice's output (normal effects, with a real dry/wet mix). Last in the chain,
            // so nothing after them reshapes what they did.
            if (nAfter > 0)
            {
                const float period = (float) (sr / std::max (1.0f, v.f0)), inc = v.f0 / (float) sr;
                for (int k = 0; k < nAfter; ++k)
                {
                    const auto& c = v.sc[(size_t) after[k]];
                    oL = v.post[0][(size_t) after[k]].process (oL, c, period, inc, -0.5f);
                    oR = v.post[1][(size_t) after[k]].process (oR, c, period, inc, 0.5f);
                }
            }
            outL[i] += oL;
            outR[i] += oR;

            const float a = std::max (std::abs (oL), std::abs (oR));
            v.env = a > v.env ? v.env + (a - v.env) * envAtt : v.env * envRel;
            v.peak = std::max (v.peak, v.env);

            if (scope)
            {
                const int bin = (int) ((double) scopeN / (kScopeSeconds * sr) * kScopeBins);
                if (bin < kScopeBins)
                {
                    auto& sb = report.scope[(size_t) bin];
                    if (a > sb.load (std::memory_order_relaxed)) sb.store (a, std::memory_order_relaxed);
                    report.scopeFill.store (bin + 1, std::memory_order_relaxed);
                }
                ++scopeN;
            }

            // end of a control block: governor + end-of-voice check
            if (v.ctrlLeft == 0)
            {
                // governor: a voice may not stay louder than ~0.85 at the output. Pulls the loop gain down gently
                // (never below 0.6, or a self-oscillating loop would die instead of settling) and recovers slowly.
                if (v.env > 0.85f) v.gov = std::max (0.6f, v.gov * 0.995f);
                else if (v.env < 0.6f) v.gov = std::min (1.0f, v.gov + 0.001f);
                const bool quiet = v.env < 1e-5f && ! v.burst.isActive();
                v.quietCtrl = quiet ? v.quietCtrl + 1 : 0;
                // "quiet" must last longer than one loop pass: a long (echo) loop is silent between its repeats
                const int needQuiet = (int) ((0.05 * sr + 1.5 * v.lines[0].L) / kCtrl);
                if (v.quietCtrl > needQuiet || (v.muting && v.muteGain < 1e-5f))
                {
                    v.active = false;
                    return;
                }
            }
        }
    }

    double sr = 48000.0;
    int lineSize = 4096, insSize = 1024;
    std::vector<float> linePool, longPool, insPool, excPool;
    int longSize = 1 << 17;
    std::array<Voice, kMaxVoices> voices;
    EngineParams prm, gp;
    dsp::Rng rng { 0xC0FFEEu };
    float bendSemis = 0.0f;
    float envAtt = 0.2f, envRel = 0.9995f;
    int scopeVoice = -1;
    long scopeN = 0;
    // per-block slot routing (slot type / place are not modulatable, so it is the same for every voice)
    int active[kNumSlots] {}, nActive = 0, after[kNumSlots] {}, nAfter = 0;
    std::array<double, kMaxLines> globalRatios {};
    // v0.3 modulation
    std::array<ModLinkRT, kMaxLinks> links {};
    int nLinks = 0;
    bool voiceLinks = false, ratioLinks = false;
    std::array<pvst::Modulator, kNumLfos> globalLfo;
    std::array<float, kNumLfos> globalLfoVal {};
    int globalCtrlLeft = 0, outCtrlLeft = 0;
    float wheel = 0.0f, pressure = 0.0f;
    OutEq outEq;
public:
    float dbgLinePeak = 0.0f; // tests: loudest loop-internal sample (calibration of the saturators)
};
} // namespace sane
