#include "MayaParams.h"

namespace maya
{
// NOTE: append-only (the target list order is saved in projects, see MayaParams.h).
static const ContDef kGlobal[G_Count] = {
    { "speed",    "SPEED",    0.0f, 3.0f,  1.0f,  1.0f, "How fast everything that moves on its own moves (flow, spin, orbit, glitch steps). 0 = frozen time." },
    { "trails",   "TRAILS",   0.0f, 1.0f,  0.0f, -1.f, "Every frame keeps a fading copy of the last one: smears, light trails, liquid smoke. 1 = almost never fades." },
    { "tunnel",   "TUNNEL",  -1.0f, 1.0f,  0.0f,  -2.f, "The trails zoom: right = they fly towards you (tunnel), left = they fall away into the centre. Needs TRAILS." },
    { "twist",    "TWIST",   -1.0f, 1.0f,  0.0f,  -2.f, "The trails rotate every frame: spirals. Needs TRAILS." },
    { "melt",     "MELT",     0.0f, 1.0f,  0.0f,  -1.f, "The trails ripple like liquid / heat haze: everything that leaves a trail melts. Needs TRAILS." },
    { "rainbow",  "RAINBOW",  0.0f, 1.0f,  0.0f,  -1.f, "The trails shift their colour every frame: rainbow echoes. Needs TRAILS." },
    { "bloom",    "BLOOM",    0.0f, 1.0f,  0.0f,  -1.f, "Glow around bright things." },
    { "chroma",   "CHROMA",   0.0f, 1.0f,  0.0f, -1.f, "Red / green / blue drift apart towards the edges (lens / VHS colour split)." },
    { "flash",    "FLASH",    0.0f, 1.0f,  0.0f,  -1.f, "Lights the whole picture up in the mood's brightest colour. Best driven by a kick listener." },
    { "shake",    "SHAKE",    0.0f, 1.0f,  0.0f,  -1.f, "Camera shake. Best driven by a kick listener." },
    { "orbit",    "ORBIT",   -1.0f, 1.0f,  0.0f,  -2.f, "The camera circles around the scene on its own (speed and direction). Shows the 3D depth." },
    { "camTilt",  "CAM TILT",-1.0f, 1.0f,  0.0f,  -2.f, "Camera looks from above (right) or below (left)." },
    { "zoom",     "ZOOM",     0.3f, 3.0f,  1.0f,  1.0f, "Camera zoom on the whole scene." },
    { "journey",  "JOURNEY",  0.0f, 1.0f,  0.0f,  -1.f, "Blends the colours from MOOD A (0) to MOOD B (1). Automate it across a track: dark -> light." },
    { "exposure", "EXPOSURE", 0.0f, 3.0f,  1.0f,  1.0f, "Overall brightness." },
    { "vignette", "VIGNETTE", 0.0f, 1.0f,  0.0f, -1.f, "Darkens the corners." },
    { "grain",    "GRAIN",    0.0f, 1.0f,  0.0f, -1.f, "Film grain / noise over the picture." },
};

static const ContDef kLayer[L_Count] = {
    { "image",    "IMAGE",    0.0f, 3.0f,  0.0f,  -1.f, "Which of the 4 images is shown. In between = the dots fly from one image to the next (morph). An empty slot = the dots scatter into nothing." },
    { "fly",      "FLY",      0.0f, 1.0f,  0.4f,  -1.f, "How far the dots swing out on their way while they morph between images (in every MORPH style)." },
    { "dots",     "DOTS",     0.0f, 1.0f,  1.0f,  -1.f, "Brightness of the dot cloud (the image re-built from points, more points on edges)." },
    { "lines",    "LINES",    0.0f, 1.0f,  0.0f,  -1.f, "Brightness of the scan lines: horizontal lines lifted by the image's brightness (3D relief)." },
    { "mesh",     "MESH",     0.0f, 1.0f,  0.0f,  -1.f, "Adds vertical lines to the scan lines: a wire mesh." },
    { "density",  "DENSITY",  0.0f, 1.0f,  0.55f, -1.f, "How many dots (2 000 .. 131 000) and how fine the lines. Lower = lighter on the computer." },
    { "size",     "SIZE",     0.0f, 1.0f,  0.3f,  -1.f, "Dot size." },
    { "depth",    "DEPTH",   -1.0f, 1.0f,  0.0f, -2.f, "3D relief: bright parts come towards you (right) or sink in (left)." },
    { "cut",      "DARK CUT", 0.0f, 1.0f,  0.0f, -1.f, "Hides the dark parts of the image: only the brighter shapes remain. Turn up to let a figure appear out of the dark." },
    { "flow",     "FLOW",     0.0f, 1.0f,  0.0f, -1.f, "Dots drift on a flowing liquid current." },
    { "liquid",   "LIQUID",   0.0f, 1.0f,  0.35f, -1.f, "Size of the current's swirls: left = big slow waves, right = fine turbulent detail." },
    { "swirl",    "SWIRL",   -1.0f, 1.0f,  0.0f,  -2.f, "Twists the image around its centre (more in the middle)." },
    { "wave",     "WAVE",     0.0f, 1.0f,  0.0f,  -1.f, "Ripples run out from the centre through the depth." },
    { "explode",  "EXPLODE",  0.0f, 1.0f,  0.0f,  -1.f, "Pushes every dot outwards in 3D. Driven by a kick = the image bursts on every hit." },
    { "dissolve", "DISSOLVE", 0.0f, 1.0f,  0.0f,  -1.f, "Dots break away one by one and drift off like smoke. 1 = gone; turn back = they come home." },
    { "glitch",   "GLITCH",   0.0f, 1.0f,  0.0f,  -1.f, "Slices jump sideways, blocks snap to a grid, depth jitters. Steps with SPEED." },
    { "mirror",   "MIRROR",   0.0f, 1.0f,  0.0f,  -1.f, "Kaleidoscope: the image folds into SEGMENTS mirrored copies. In between = the copies fade in." },
    { "scale",    "SIZE ALL", 0.1f, 4.0f,  1.0f,  1.0f, "Size of the whole layer." },
    { "x",        "MOVE X",  -2.0f, 2.0f,  0.0f,  -2.f, "Moves the layer left / right." },
    { "y",        "MOVE Y",  -2.0f, 2.0f,  0.0f,  -2.f, "Moves the layer down / up." },
    { "z",        "DISTANCE",-4.0f, 1.5f,  0.0f,  -2.f, "Moves the layer away (left) or towards you (right)." },
    { "tilt",     "TILT",    -1.0f, 1.0f,  0.0f,  -2.f, "Tilts the layer forward / back (up to 90 degrees): shows the depth relief." },
    { "turn",     "TURN",    -1.0f, 1.0f,  0.0f,  -2.f, "Turns the layer left / right (up to 90 degrees)." },
    { "spin",     "SPIN",    -1.0f, 1.0f,  0.0f,  -2.f, "Keeps rotating the layer (speed and direction)." },
    { "color",    "COLOUR",   0.0f, 1.0f,  0.0f,  -1.f, "0 = the image's own colours, 1 = fully painted with the MOOD colours (by brightness)." },
    { "hue",      "HUE",     -1.0f, 1.0f,  0.0f,  -2.f, "Shifts all colours around the colour wheel." },
    { "light",    "LIGHT",    0.0f, 2.0f,  1.0f,  1.0f, "Brightness of the whole layer. 0 = layer off (costs nothing)." },
    // ---- added in v0.2.0 (append only) ----
    { "vspeed",   "VID SPEED",-2.0f, 2.0f,  1.0f,  -2.f, "Playback speed of the layer's videos: 1 = normal, 0 = frozen frame, negative = backwards." },
    // ---- added in v0.4.0 (append only) ----
    { "morphTime","MORPH TIME",0.0f, 10.0f, 1.5f,  2.0f, "How long a change of IMAGE takes: the dots travel from one picture to the next over this time "
                                                         "(in the MORPH style). 0 = at once. Turning IMAGE slowly by hand or automation still works as before." },
};

const ContDef& globalDef (int i) { return kGlobal[i]; }
const ContDef& layerDef (int i) { return kLayer[i]; }

float layerDefault (int, int i)
{
    // User 2026-12-17: the plugin must open in its plain base form (no effect turned up, nothing
    // modulated), so every layer starts from the same neutral defaults.
    return kLayer[i].def;
}

juce::String globalId (int i) { return juce::String ("G_") + kGlobal[i].key; }
juce::String layerId (int layer, int i) { return "L" + juce::String (layer + 1) + "_" + kLayer[i].key; }
juce::String listenerId (int l, const char* key) { return "A" + juce::String (l + 1) + "_" + key; }
juce::String slotId (int s, const char* key) { return "M" + juce::String (s + 1) + "_" + key; }
juce::String layerChoiceId (int layer, const char* key) { return "L" + juce::String (layer + 1) + "_" + key; }

juce::StringArray segmentChoices() { return { "2", "3", "4", "5", "6", "8", "12" }; }
int segmentsForIndex (int index)
{
    static const int n[] = { 2, 3, 4, 5, 6, 8, 12 };
    return n[juce::jlimit (0, 6, index)];
}
juce::StringArray blendChoices() { return { "Glow", "Solid" }; }
juce::StringArray moodChoices()
{
    return { "Blood", "Ember", "Acid", "Holy", "Void", "Toxic", "Ultraviolet", "Mono", "Sunrise", "Rave" };
}
juce::StringArray qualityChoices() { return { "Full", "3/4", "1/2" }; }
juce::StringArray sendChoices() { return { "Off", "A", "B", "C", "D" }; }
juce::StringArray clockChoices() { return { "Free", "Song" }; }
juce::StringArray morphChoices() { return { "Fade", "Fly", "Crawl", "Swarm", "Melt", "Burst" }; }

namespace
{
// Layer-param blocks in release order (see MayaParams.h). Append a block for each release that adds
// layer params; never change an existing one.
struct Block { int start, end; };
constexpr Block kBlocks[] = { { 0, (int) L_CountV1 }, { (int) L_CountV1, (int) L_CountV2 }, { (int) L_CountV2, (int) L_Count } };
}

int targetIndex (int layer, int i)
{
    int base = (int) G_Count;
    for (const auto& b : kBlocks)
    {
        const int size = b.end - b.start;
        if (i >= b.start && i < b.end)
            return base + layer * size + (i - b.start);
        base += kLayers * size;
    }
    jassertfalse;
    return -1;
}

bool decodeTarget (int t, int& layer, int& param)
{
    layer = -1;
    if (t < G_Count) { param = t; return false; }
    t -= G_Count;
    for (const auto& b : kBlocks)
    {
        const int size = b.end - b.start;
        if (t < kLayers * size)
        {
            layer = t / size;
            param = b.start + t % size;
            return true;
        }
        t -= kLayers * size;
    }
    jassertfalse;
    layer = 0; param = 0;
    return true;
}
juce::StringArray legacyInputChoices() { return { "This track", "Sidechain", "Send A", "Send B", "Send C", "Send D" }; }
juce::StringArray listenerModeChoices() { return { "Level", "Hits" }; }
juce::StringArray sourceChoices()
{
    return { "Off", "Listener 1", "Listener 2", "Listener 3", "Listener 4", "Slow wave", "Drift" };
}

juce::Colour sourceColour (int source)
{
    switch (source)
    {
        case S_L1:    return juce::Colour (0xffff2a3c);   // blood red (the kick, usually)
        case S_L2:    return juce::Colour (0xffff9a2e);   // amber
        case S_L3:    return juce::Colour (0xffb45cff);   // violet
        case S_L4:    return juce::Colour (0xff2ee6d6);   // cyan
        case S_Wave:  return juce::Colour (0xff7cff5a);   // green
        case S_Drift: return juce::Colour (0xffe8e2d6);   // bone white
        default:      return juce::Colour (0xff6b6b6b);
    }
}

static juce::String capitalised (const char* label)
{
    auto s = juce::String (label).toLowerCase();
    return s.substring (0, 1).toUpperCase() + s.substring (1);
}

juce::String targetName (int t)
{
    int l, i;
    if (! decodeTarget (t, l, i))
        return "Look: " + capitalised (kGlobal[i].label);
    return "Layer " + juce::String (l + 1) + ": " + capitalised (kLayer[i].label);
}

juce::String targetParamId (int t)
{
    int l, i;
    if (! decodeTarget (t, l, i))
        return globalId (i);
    return layerId (l, i);
}

juce::StringArray targetChoices()
{
    juce::StringArray s { "(none)" };
    for (int t = 0; t < kNumTargets; ++t)
        s.add (targetName (t));
    return s;
}

// Palettes: dark -> bright. Linear-ish RGB. Picked for the user's art direction (2026-12-17):
// dark red techno (Blood, Ember), colourful psytrance (Acid, Ultraviolet, Rave), whitish sacred light (Holy).
static const Palette kMoods[] = {
    { { { 0.00f, 0.00f, 0.00f }, { 0.30f, 0.00f, 0.01f }, { 1.00f, 0.06f, 0.05f }, { 1.00f, 0.80f, 0.65f } } }, // Blood
    { { { 0.01f, 0.00f, 0.00f }, { 0.28f, 0.05f, 0.00f }, { 1.00f, 0.38f, 0.02f }, { 1.00f, 0.90f, 0.45f } } }, // Ember
    { { { 0.07f, 0.00f, 0.20f }, { 1.00f, 0.00f, 0.62f }, { 0.00f, 1.00f, 0.80f }, { 0.96f, 1.00f, 0.10f } } }, // Acid
    { { { 0.06f, 0.05f, 0.03f }, { 0.78f, 0.60f, 0.28f }, { 1.00f, 0.95f, 0.80f }, { 1.00f, 1.00f, 1.00f } } }, // Holy
    { { { 0.00f, 0.00f, 0.04f }, { 0.04f, 0.12f, 0.40f }, { 0.25f, 0.62f, 1.00f }, { 0.88f, 0.96f, 1.00f } } }, // Void
    { { { 0.00f, 0.03f, 0.00f }, { 0.04f, 0.35f, 0.10f }, { 0.42f, 1.00f, 0.22f }, { 0.92f, 1.00f, 0.70f } } }, // Toxic
    { { { 0.02f, 0.00f, 0.06f }, { 0.30f, 0.00f, 0.62f }, { 0.76f, 0.25f, 1.00f }, { 1.00f, 0.82f, 1.00f } } }, // Ultraviolet
    { { { 0.00f, 0.00f, 0.00f }, { 0.20f, 0.20f, 0.20f }, { 0.66f, 0.66f, 0.66f }, { 1.00f, 1.00f, 1.00f } } }, // Mono
    { { { 0.07f, 0.00f, 0.10f }, { 0.63f, 0.12f, 0.42f }, { 1.00f, 0.54f, 0.24f }, { 1.00f, 0.95f, 0.77f } } }, // Sunrise
    { { { 0.00f, 0.02f, 0.25f }, { 1.00f, 0.10f, 0.30f }, { 0.10f, 1.00f, 0.30f }, { 0.20f, 0.60f, 1.00f } } }, // Rave
};

const Palette& moodPalette (int mood)
{
    return kMoods[juce::jlimit (0, (int) std::size (kMoods) - 1, mood)];
}

static juce::NormalisableRange<float> rangeFor (const ContDef& d)
{
    juce::NormalisableRange<float> r (d.min, d.max);
    if (d.centre > d.min && d.centre < d.max)
        r.setSkewForCentre (d.centre);
    return r;
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    // Value text: "40 %" for 0..1 / -1..1 knobs, units where they have one, else 2 decimals.
    auto addFloat = [&] (const String& id, const String& name, NormalisableRange<float> r, float def, String unit = {})
    {
        const bool unitless = unit.isEmpty();
        const bool percent = unitless && r.start >= -1.0f && r.end <= 1.0f;
        auto toText = [percent, unit] (float v, int)
        {
            if (percent) return String (juce::roundToInt (v * 100.0f)) + " %";
            if (unit == "Hz") return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz" : String (juce::roundToInt (v)) + " Hz";
            if (unit.isNotEmpty()) return String (v, v < 10.0f ? 1 : 0) + " " + unit;
            return String (v, 2);
        };
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
                                                           AudioParameterFloatAttributes().withStringFromValueFunction (toText)));
    };
    auto addChoice = [&] (const String& id, const String& name, const StringArray& c, int def)
    { layout.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, c, def)); };

    for (int i = 0; i < G_Count; ++i)
        addFloat (globalId (i), capitalised (kGlobal[i].label), rangeFor (kGlobal[i]), kGlobal[i].def);
    addChoice ("G_moodA", "Mood A", moodChoices(), 0);   // Blood
    addChoice ("G_moodB", "Mood B", moodChoices(), 3);   // Holy
    addChoice ("G_quality", "Quality", qualityChoices(), 0);
    addChoice ("G_send", "Send this track to", sendChoices(), 0);

    for (int l = 0; l < kLayers; ++l)
    {
        const String pre = "Layer " + String (l + 1) + " ";
        for (int i = 0; i < L_Count; ++i)
            addFloat (layerId (l, i), pre + capitalised (kLayer[i].label), rangeFor (kLayer[i]), layerDefault (l, i));
        addChoice (layerChoiceId (l, "segments"), pre + "Segments", segmentChoices(), 2);
        addChoice (layerChoiceId (l, "blend"), pre + "Blend", blendChoices(), 0);
        addChoice (layerChoiceId (l, "vclock"), pre + "Video clock", clockChoices(), 0);
        addChoice (layerChoiceId (l, "morph"), pre + "Morph", morphChoices(), 2);   // Crawl
    }

    // Listeners start neutral: the whole spectrum of their input, LEVEL (user 2026-12-17: base form).
    static const float freq[] = { 630.0f, 630.0f, 630.0f, 630.0f };
    static const float width[] = { 10.0f, 10.0f, 10.0f, 10.0f };
    static const int mode[] = { 0, 0, 0, 0 };
    static const float release[] = { 250.0f, 250.0f, 250.0f, 250.0f };
    for (int a = 0; a < kListeners; ++a)
    {
        const String pre = "Listener " + String (a + 1) + " ";
        // (v0.1/v0.2 had a "Listener n Input" choice here; v0.3 keeps the input as a name in the state.)
        NormalisableRange<float> fr (20.0f, 18000.0f);
        fr.setSkewForCentre (600.0f);
        addFloat (listenerId (a, "freq"), pre + "Frequency", fr, freq[a], "Hz");
        addFloat (listenerId (a, "width"), pre + "Width", NormalisableRange<float> (0.33f, 10.0f, 0.0f, 0.5f), width[a], "oct");
        addChoice (listenerId (a, "mode"), pre + "Mode", listenerModeChoices(), mode[a]);
        addFloat (listenerId (a, "range"), pre + "Range", NormalisableRange<float> (6.0f, 48.0f), 24.0f, "dB");
        addFloat (listenerId (a, "attack"), pre + "Attack", NormalisableRange<float> (0.0f, 500.0f, 0.0f, 0.4f), 5.0f, "ms");
        addFloat (listenerId (a, "release"), pre + "Release", NormalisableRange<float> (10.0f, 3000.0f, 0.0f, 0.4f), release[a], "ms");
    }

    // Modulation slots: all empty at start (user 2026-12-17: "the initial preset should be just empty").
    struct Init { int src; int target; float amt; };
    Init init[kSlots];
    for (auto& i : init) i = { S_Off, -1, 0.0f };
    for (int s = 0; s < kSlots; ++s)
    {
        const String pre = "Mod " + String (s + 1) + " ";
        addChoice (slotId (s, "src"), pre + "Source", sourceChoices(), init[s].src);
        addChoice (slotId (s, "dst"), pre + "Target", targetChoices(), init[s].target + 1);
        addFloat (slotId (s, "amt"), pre + "Amount", NormalisableRange<float> (-1.0f, 1.0f), init[s].amt);
    }
    return layout;
}
} // namespace maya
