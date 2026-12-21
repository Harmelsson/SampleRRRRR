#pragma once
// Maya — what the picture should look like RIGHT NOW (computed once per video frame, render thread).
//
// Reads every parameter, runs the 4 listeners, applies the 16 modulation slots (in the parameters'
// normalised 0..1 space, so +100 % on any target = its whole range), smooths every value (~50 ms, so
// automation steps and audio jumps never make the picture jump), and integrates the things that
// "run" (time, flow, spin, orbit), so turning a speed knob changes the speed, never the position.
// Pure CPU, no OpenGL: the headless tests drive it directly.
#include <juce_audio_processors/juce_audio_processors.h>
#include "Analysis.h"
#include "MayaParams.h"

namespace maya
{
struct Frame
{
    float g[G_Count] {};
    float l[kLayers][L_Count] {};
    int segments[kLayers] {};
    int blend[kLayers] {};
    int morphStyle[kLayers] {};     // morphChoices(): 0 Fade, 1 Fly, 2 Crawl, 3 Swarm, 4 Melt, 5 Burst
    int moodA = 0, moodB = 3, quality = 0;
    float listener[kListeners] {};
    float sources[S_Count] {};
    // Integrated ("running") values.
    double time = 0.0;
    float flowPhase[kLayers] {};
    float spinAngle[kLayers] {};
    double videoTime[kLayers] {};   // seconds into the layer's videos
    int visibleMask[kLayers] {};    // which of the layer's 4 slots are on screen (bits)
    float orbitAngle = 0.0f, wavePhase = 0.0f, glitchSeed = 0.0f, shakeX = 0.0f, shakeY = 0.0f;
    float dt = 0.0f;
    uint32_t frameIndex = 0;
};

/// What each listener hears right now: 30 band energies per listener (null = silence). The processor
/// resolves each listener's input (this track / sidechain / an Ear by name) into these.
struct ListenerInputs
{
    const float* bands[kListeners] {};
};

class VisualState
{
public:
    void bind (juce::AudioProcessorValueTreeState& apvts)
    {
        for (int t = 0; t < kNumTargets; ++t)
        {
            targets[(size_t) t].param = apvts.getParameter (targetParamId (t));
            targets[(size_t) t].raw = apvts.getRawParameterValue (targetParamId (t));
            jassert (targets[(size_t) t].param != nullptr);
        }
        for (int l = 0; l < kLayers; ++l)
        {
            segments[(size_t) l] = apvts.getRawParameterValue (layerChoiceId (l, "segments"));
            blend[(size_t) l] = apvts.getRawParameterValue (layerChoiceId (l, "blend"));
            vclock[(size_t) l] = apvts.getRawParameterValue (layerChoiceId (l, "vclock"));
            morph[(size_t) l] = apvts.getRawParameterValue (layerChoiceId (l, "morph"));
        }
        moodA = apvts.getRawParameterValue ("G_moodA");
        moodB = apvts.getRawParameterValue ("G_moodB");
        quality = apvts.getRawParameterValue ("G_quality");
        for (int a = 0; a < kListeners; ++a)
        {
            auto& p = lp[(size_t) a];
            p.freq = apvts.getRawParameterValue (listenerId (a, "freq"));
            p.width = apvts.getRawParameterValue (listenerId (a, "width"));
            p.mode = apvts.getRawParameterValue (listenerId (a, "mode"));
            p.range = apvts.getRawParameterValue (listenerId (a, "range"));
            p.attack = apvts.getRawParameterValue (listenerId (a, "attack"));
            p.release = apvts.getRawParameterValue (listenerId (a, "release"));
        }
        for (int s = 0; s < kSlots; ++s)
        {
            slots[(size_t) s].src = apvts.getRawParameterValue (slotId (s, "src"));
            slots[(size_t) s].dst = apvts.getRawParameterValue (slotId (s, "dst"));
            slots[(size_t) s].amt = apvts.getRawParameterValue (slotId (s, "amt"));
        }
        bound = true;
    }

    /// Advances by `dt` seconds and fills `f`. `songSeconds` = the host's song position (video clock "Song").
    void update (float dt, const ListenerInputs& in, Frame& f, double songSeconds = 0.0)
    {
        jassert (bound);
        dt = std::clamp (dt, 0.0f, 0.25f);
        f.dt = dt;
        f.frameIndex = frameCounter++;

        // 1. Listeners.
        static const float silent[kBands] {};
        for (int a = 0; a < kListeners; ++a)
        {
            const auto& p = lp[(size_t) a];
            ListenerSettings s;
            s.freq = p.freq->load();
            s.width = p.width->load();
            s.mode = (int) p.mode->load();
            s.range = p.range->load();
            s.attackMs = p.attack->load();
            s.releaseMs = p.release->load();
            const float* b = in.bands[a] != nullptr ? in.bands[a] : silent;
            f.listener[a] = listeners[(size_t) a].update (b, s, dt);
        }

        // 2. Sources.
        const float speed = targets[G_speed].raw->load();
        f.sources[S_Off] = 0.0f;
        for (int a = 0; a < kListeners; ++a)
            f.sources[S_L1 + a] = f.listener[a];
        const double t = f.time;
        f.sources[S_Wave] = 0.5f + 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * t / 12.0);
        f.sources[S_Drift] = 0.5f + 0.5f * (float) (0.5 * std::sin (t * 0.31) + 0.3 * std::sin (t * 0.73 + 1.0) + 0.2 * std::sin (t * 1.37 + 2.0));

        // 3. Modulation sums (normalised space).
        std::array<float, kNumTargets> mod {};
        for (const auto& s : slots)
        {
            const int src = (int) s.src->load(), dst = (int) s.dst->load() - 1;
            const float amt = s.amt->load();
            if (src <= S_Off || src >= S_Count || dst < 0 || dst >= kNumTargets || std::abs (amt) < 1e-6f)
                continue;
            mod[(size_t) dst] += amt * f.sources[src];
        }

        // 4. Targets -> smoothed plain values.
        const float aFast = 1.0f - std::exp (-dt / 0.05f), aSlow = 1.0f - std::exp (-dt / 0.12f);
        for (int i = 0; i < kNumTargets; ++i)
        {
            auto& tg = targets[(size_t) i];
            const float base = tg.param->convertTo0to1 (tg.raw->load());
            const float goal = std::clamp (base + mod[(size_t) i], 0.0f, 1.0f);
            int tl, ti;
            const bool isLayer = decodeTarget (i, tl, ti);
            const bool isImage = isLayer && ti == L_image;
            if (first)
                tg.smoothed = goal;
            else if (isImage && f.l[tl][L_morphTime] > 0.05f)
            {
                // MORPH TIME: IMAGE travels at a fixed speed (one whole picture step per MORPH TIME), so a
                // jump from picture 1 to 2 (a click, automation step, a hit) becomes a journey the dots
                // can be watched on. Normalised 0..1 spans kImages-1 steps.
                const float step = dt / f.l[tl][L_morphTime] / (float) (kImages - 1);
                tg.smoothed += std::clamp (goal - tg.smoothed, -step, step);
            }
            else
                tg.smoothed += (goal - tg.smoothed) * (isImage ? aSlow : aFast);
            const float plain = tg.param->convertFrom0to1 (tg.smoothed);
            display[(size_t) i].store (tg.smoothed, std::memory_order_relaxed);
            if (! isLayer)
                f.g[ti] = plain;
            else
                f.l[tl][ti] = plain;
        }
        first = false;

        for (int l = 0; l < kLayers; ++l)
        {
            f.segments[l] = segmentsForIndex ((int) segments[(size_t) l]->load());
            f.blend[l] = (int) blend[(size_t) l]->load();
            f.morphStyle[l] = (int) morph[(size_t) l]->load();
        }
        f.moodA = (int) moodA->load();
        f.moodB = (int) moodB->load();
        f.quality = (int) quality->load();

        // 5. Running values (speed changes the rate, never the position).
        const float sdt = dt * f.g[G_speed];
        f.time += sdt;
        juce::ignoreUnused (speed);
        constexpr float twoPi = juce::MathConstants<float>::twoPi;
        for (int l = 0; l < kLayers; ++l)
        {
            f.flowPhase[l] = std::fmod (f.flowPhase[l] + sdt * 0.35f, 1000.0f);
            if (resetSpin[(size_t) l].exchange (false))
                f.spinAngle[l] = 0.0f;   // RESET POSITION: back to the picture's own angle
            f.spinAngle[l] = std::fmod (f.spinAngle[l] + sdt * f.l[l][L_spin] * twoPi / 6.0f, twoPi);
        }
        // Videos: Free = own clock at VID SPEED (not SPEED: playback is not "motion"), Song = FL's position.
        for (int l = 0; l < kLayers; ++l)
        {
            const float vs = f.l[l][L_vspeed];
            if ((int) vclock[(size_t) l]->load() == 1)
                f.videoTime[l] = songSeconds * vs;
            else
                f.videoTime[l] = std::fmod (f.videoTime[l] + (double) dt * vs, 86400.0);
            const float img = std::clamp (f.l[l][L_image], 0.0f, (float) kImages - 1.0f);
            const int ia = std::min ((int) img, kImages - 2);
            const float frac = img - (float) ia;
            int mask = 0;
            if (f.l[l][L_light] > 0.001f)
            {
                if (frac < 0.999f) mask |= 1 << ia;
                if (frac > 0.001f) mask |= 1 << (ia + 1);
            }
            f.visibleMask[l] = mask;
        }
        f.orbitAngle = std::fmod (f.orbitAngle + sdt * f.g[G_orbit] * twoPi / 12.0f, twoPi);
        f.wavePhase = std::fmod (f.wavePhase + sdt * 4.0f, 1000.0f);
        f.glitchSeed = (float) std::floor (f.time * 11.0);
        // Shake: a new random offset every frame, scaled by SHAKE.
        const auto h = [] (uint32_t x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return (float) (x & 0xffff) / 65535.0f - 0.5f; };
        f.shakeX = h (f.frameIndex * 2u + 1u) * f.g[G_shake] * 0.12f;
        f.shakeY = h (f.frameIndex * 2u + 7u) * f.g[G_shake] * 0.12f;
    }

    /// RESET POSITION (message thread): the SPIN angle of layer l goes back to 0 on the next frame. A flag,
    /// because the angle belongs to the render thread.
    void resetSpinAngle (int l) { resetSpin[(size_t) l].store (true); }

    /// The modulated + smoothed value of target t, normalised 0..1 (for the knobs' outer ring).
    float displayed (int t) const { return display[(size_t) t].load (std::memory_order_relaxed); }

private:
    struct Target { juce::RangedAudioParameter* param = nullptr; std::atomic<float>* raw = nullptr; float smoothed = 0.0f; };
    struct LP { std::atomic<float>* freq, * width, * mode, * range, * attack, * release; };
    struct Slot { std::atomic<float>* src, * dst, * amt; };
    std::array<Target, kNumTargets> targets {};
    std::array<std::atomic<float>, kNumTargets> display {};
    std::array<std::atomic<float>*, kLayers> segments {}, blend {}, vclock {}, morph {};
    std::atomic<float>* moodA = nullptr, * moodB = nullptr, * quality = nullptr;
    std::array<LP, kListeners> lp {};
    std::array<Slot, kSlots> slots {};
    std::array<Listener, kListeners> listeners {};
    std::array<std::atomic<bool>, kLayers> resetSpin {};
    bool bound = false, first = true;
    uint32_t frameCounter = 0;
};
} // namespace maya
