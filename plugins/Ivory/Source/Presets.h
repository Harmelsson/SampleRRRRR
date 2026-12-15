#pragma once
// Ivory — factory sound presets (v0.2, user: "an option to save presets"; "I can't create diverse sounds").
// A preset sets the PIANO TYPE and the sound knobs. It never touches the tuning (or hand-set keys), so any preset
// can be tried in any tuning. Values not listed go to their defaults. User presets are XML files in
// Documents/Partial/Ivory Presets (IvoryProcessor::saveUserPreset).
#include <utility>
#include <vector>
#include "IvoryParams.h"

namespace ivory
{
struct FactoryPreset
{
    const char* name;
    std::vector<std::pair<const char*, float>> values; // parameter id -> plain value
};

inline const std::vector<FactoryPreset>& factoryPresets()
{
    using namespace ids;
    static const std::vector<FactoryPreset> list {
        { "Concert Grand", { { model, 0 } } },
        { "Bright Pop Grand", { { model, 0 }, { hardness, 74 }, { tone, 28 }, { comp, 50 }, { reverb, 14 }, { stretch, 75 }, { dynamics, 45 } } },
        { "Warm Ballad Grand", { { model, 0 }, { hardness, 34 }, { tone, -18 }, { reverb, 42 }, { room, 62 }, { resonance, 65 }, { warmth, 22 }, { body, 72 } } },
        { "Dream Hall", { { model, 0 }, { hardness, 38 }, { sustain, 78 }, { resonance, 90 }, { reverb, 78 }, { room, 95 }, { width, 90 }, { life, 45 } } },
        { "Studio Upright", { { model, 1 } } },
        { "Felt Diary", { { model, 2 }, { reverb, 16 }, { room, 25 }, { mechanics, 60 }, { release, 45 }, { warmth, 25 }, { width, 45 } } },
        { "Honky-Tonk Saloon", { { model, 3 }, { age, 55 }, { reverb, 18 }, { room, 30 } } },
        { "Lo-Fi Tape Upright", { { model, 1 }, { age, 70 }, { warmth, 75 }, { tone, -42 }, { width, 22 }, { comp, 45 }, { reverb, 20 } } },
        { "Tine Electric", { { model, 4 }, { warmth, 35 }, { comp, 30 }, { reverb, 18 }, { width, 70 } } },
        { "Tine Bark", { { model, 4 }, { hardness, 80 }, { strike, 85 }, { warmth, 70 }, { comp, 55 }, { dynamics, 75 } } },
        { "Toy Box", { { model, 5 }, { reverb, 22 }, { room, 20 } } },
        { "Celesta", { { model, 6 }, { reverb, 42 }, { room, 60 } } },
        { "Prepared (bolts, rubber, screws)", { { model, 7 }, { reverb, 20 } } },
        { "Glass Piano", { { model, 8 }, { reverb, 55 }, { room, 82 }, { width, 85 } } },
        { "Cimbalom", { { model, 9 }, { reverb, 30 } } },
        { "Bell Piano", { { model, 0 }, { stiffness, 600 }, { reverb, 45 }, { room, 70 }, { unison, 55 } } },
        { "Gamelan Glass", { { model, 8 }, { stiffness, 260 }, { unison, 70 }, { reverb, 50 }, { room, 75 } } },
        { "Harmonic Strings (no stiffness)", { { model, 0 }, { stiffness, 0 }, { stretch, 0 } } },
    };
    return list;
}
} // namespace ivory
