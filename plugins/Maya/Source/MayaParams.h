#pragma once
// Maya — every parameter in one table.
//
// Three kinds of host parameters:
//   * LOOK (global, prefix "G_") and LAYER (prefix "L1_".."L3_") values: continuous, all can be
//     modulated by the audio listeners (they are the "targets" of the modulation slots);
//   * a few choices (mirror segments, blend, moods, quality, send);
//   * the AUDIO side: 4 listeners ("A1_".."A4_": which frequencies, level or hits; WHICH TRACK they hear
//     is not a parameter but a name kept in the project state, see MayaProcessor::listenerSource) and
//     16 modulation slots ("M1_".."M16_": source -> target, amount).
//
// The target list (what a modulation slot can move) is built from the tables below. Its ORDER IS
// SAVED IN PROJECTS (a choice is stored as its index): only ever APPEND new entries at the end of
// a table, never reorder or delete.
#include <juce_audio_processors/juce_audio_processors.h>

namespace maya
{
constexpr int kLayers = 3;     // back, middle, front
constexpr int kImages = 4;     // image slots per layer (the IMAGE knob morphs through them)
constexpr int kListeners = 4;  // audio listeners
constexpr int kSlots = 16;     // modulation slots (12 in v0.1/v0.2; M13..M16 appended in v0.3)
constexpr int kBands = 30;     // analysis bands, 1/3 octave from 25 Hz

/// A continuous parameter: range, default, and the help text shown in the UI.
struct ContDef
{
    const char* key;    // id suffix, e.g. "explode" -> "L2_explode"
    const char* label;  // knob caption
    float min, max, def;
    float centre;       // value shown at the middle of the knob (skew); NaN-free: <= min means linear
    const char* help;
};

// ---- Global LOOK parameters ("G_<key>") -------------------------------------------------------
enum GlobalParam
{
    G_speed, G_trails, G_tunnel, G_twist, G_melt, G_rainbow, G_bloom, G_chroma, G_flash, G_shake,
    G_orbit, G_camTilt, G_zoom, G_journey, G_exposure, G_vignette, G_grain,
    G_Count
};

// ---- Per-layer parameters ("L<n>_<key>") ------------------------------------------------------
enum LayerParam
{
    L_image, L_fly, L_dots, L_lines, L_mesh, L_density, L_size, L_depth, L_cut, L_flow, L_liquid,
    L_swirl, L_wave, L_explode, L_dissolve, L_glitch, L_mirror, L_scale, L_x, L_y, L_z, L_tilt,
    L_turn, L_spin, L_color, L_hue, L_light,
    L_CountV1,                 // v0.1.0 had exactly these (their target indices are saved in projects)
    L_vspeed = L_CountV1,      // v0.2.0: video playback speed
    L_CountV2,
    L_morphTime = L_CountV2,   // v0.4.0: how long a change of IMAGE takes (the dots crawl over)
    L_Count
};

const ContDef& globalDef (int i);
const ContDef& layerDef (int i);
/// Layer defaults differ a little per layer (the back layer starts further away and bigger).
float layerDefault (int layer, int i);

juce::String globalId (int i);
juce::String layerId (int layer, int i);
juce::String listenerId (int listener, const char* key); // "A1_freq"
juce::String slotId (int slot, const char* key);         // "M1_src"
juce::String layerChoiceId (int layer, const char* key); // "L1_segments", "L1_blend"

// ---- Choices -----------------------------------------------------------------------------------
juce::StringArray segmentChoices();  // mirror segments: 2 3 4 5 6 8 12
int segmentsForIndex (int index);
juce::StringArray blendChoices();    // Glow (additive), Solid
juce::StringArray moodChoices();     // colour palettes
juce::StringArray qualityChoices();  // render resolution
juce::StringArray sendChoices();     // Off, A..D
juce::StringArray clockChoices();    // video clock: Free, Song
juce::StringArray morphChoices();    // how IMAGE changes travel: Fade, Fly, Crawl, Swarm, Melt, Burst
juce::StringArray legacyInputChoices(); // v0.1/v0.2 listener INPUT values (only read from old projects)
juce::StringArray listenerModeChoices(); // Level, Hits
juce::StringArray sourceChoices();   // Off, Listener 1..4, Slow wave, Drift

/// Modulation sources (index of the M<n>_src choice).
enum Source { S_Off, S_L1, S_L2, S_L3, S_L4, S_Wave, S_Drift, S_Count };

// ---- Modulation targets --------------------------------------------------------------------------
// Target index t (saved in projects as a choice index, so only ever extend at the END):
//   [0, G_Count)                          global params
//   then one block per release that added layer params, each block = all 3 layers of that release's
//   params:  v0.1 [0, L_CountV1) | v0.2 [L_CountV1, L_CountV2) | v0.4 [L_CountV2, L_Count) | ...
//   (A new release appends a new block; never grow an old one: that would shift every later index.)
constexpr int kNumTargets = (int) G_Count + kLayers * (int) L_Count;
int targetIndex (int layer, int layerParam);
/// Decodes a target: returns true for a layer param (layer, param set), false for a global one (param set).
bool decodeTarget (int t, int& layer, int& param);
juce::String targetName (int t);   // "Look: Trails", "Layer 2: Explode"
juce::String targetParamId (int t);
juce::StringArray targetChoices(); // "(none)" first, then every target: choice index = t + 1

/// Colour palettes, dark -> bright, 4 stops each (linear RGB 0..1).
struct Palette { float c[4][3]; };
const Palette& moodPalette (int mood);

/// Each modulation source has its own colour (side panel cards, knob rings).
juce::Colour sourceColour (int source);

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
} // namespace maya
