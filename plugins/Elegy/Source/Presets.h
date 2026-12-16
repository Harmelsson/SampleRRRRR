#pragma once
// Elegy — factory sound presets. A preset sets the GRAND (character), microphones, hall and the sound knobs. It
// never touches the tuning (or hand-set keys), so any preset can be tried in any tuning. Values not listed go to
// their defaults. User presets are XML files in Documents/Partial/Elegy Presets (ElegyProcessor::saveUserPreset).
#include <utility>
#include <vector>
#include "ElegyParams.h"

namespace elegy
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
        { "Concert Grand", {} },
        { "Nocturne (Romantic, hall)", { { character, 1 }, { hardness, 38 }, { reverb, 40 }, { decay, 3.2f }, { bloom, 60 }, { lush, 40 } } },
        { "Brilliant Stage", { { character, 2 }, { hardness, 62 }, { lid, 95 }, { reverb, 26 }, { decay, 2.2f }, { distance, 20 } } },
        { "Salon Evening", { { character, 3 }, { reverb, 22 }, { size, 35 }, { decay, 1.4f }, { distance, 20 }, { hammerNoise, 40 } } },
        { "Close & Intimate", { { mic, 1 }, { hardness, 42 }, { lid, 60 }, { distance, 0 }, { reverb, 14 }, { size, 30 }, { decay, 1.2f }, { hammerNoise, 45 }, { mechanics, 40 } } },
        { "From the 10th Row", { { mic, 2 }, { distance, 75 }, { reverb, 50 }, { decay, 2.4f }, { size, 75 } } },
        { "Film Score Hall", { { character, 1 }, { hardness, 40 }, { reverb, 55 }, { size, 85 }, { decay, 4.5f }, { predelay, 40 }, { lush, 55 }, { width, 85 }, { bloom, 65 } } },
        { "Velvet Pianissimo", { { character, 1 }, { hardness, 25 }, { dynamics, 40 }, { lid, 45 }, { reverb, 36 }, { hallTone, 30 }, { hammerNoise, 15 } } },
        { "Cathedral", { { reverb, 65 }, { size, 100 }, { decay, 8.0f }, { predelay, 55 }, { hallTone, 35 }, { lush, 50 }, { distance, 55 } } },
        { "Angel Shimmer", { { character, 1 }, { hardness, 35 }, { reverb, 60 }, { size, 90 }, { decay, 6.0f }, { lush, 70 }, { shimmer, 55 }, { bloom, 70 } } },
        { "Endless Bloom", { { sustain, 85 }, { bloom, 95 }, { unison, 45 }, { reverb, 50 }, { decay, 5.0f }, { lush, 60 } } },
        { "Pure Strings (no beating)", { { unison, 0 }, { stretch, 0 }, { reverb, 30 } } },
        { "Bell Grand", { { stiffness, 380 }, { stretch, 0 }, { hardness, 60 }, { reverb, 45 }, { decay, 4.0f }, { lush, 50 } } },
        { "Dry Studio", { { reverb, 0 }, { distance, 10 }, { mic, 1 }, { lid, 85 } } },
    };
    return list;
}
} // namespace elegy
