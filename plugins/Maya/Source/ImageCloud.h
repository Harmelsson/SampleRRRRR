#pragma once
// Maya — turning an image into something the GPU can draw.
//
// For every image we keep:
//   * the pixels (RGBA, at most 512 px on the long side): the LINES / MESH styles sample them as a
//     texture on the GPU (brightness lifts the lines = 3D relief);
//   * a POINT CLOUD of exactly kMaxPoints dots, placed by importance sampling: more dots where the
//     image is bright or has edges (contours), none where it is transparent. Each dot keeps its
//     colour, how "edgy" its spot is, and a random number (used for dissolve / explode / stagger).
//
// The dots are stored in a special order so that two things hold for ANY image:
//   1. dot i of image A and dot i of image B sit at the same place along a Hilbert curve through the
//      picture -> when the IMAGE knob morphs A -> B, every dot travels a short way (v0.4; until v0.3
//      this was the brightness rank, which flew dots across the whole picture);
//   2. any first-M prefix is an even spread of all ranks -> DENSITY just draws fewer dots (glDrawArrays
//      0..M) and the image stays whole, only sparser.
// (Sort along the curve, then store sorted dot s at index bitReverse(s).)
#include <juce_graphics/juce_graphics.h>
#include <cstdint>
#include <memory>
#include <vector>

namespace maya
{
constexpr int kPointBits = 17;
constexpr int kMaxPoints = 1 << kPointBits; // 131072
constexpr int kMaxImageSide = 512;

#pragma pack(push, 1)
struct CloudPoint
{
    float x, y;              // position: y in [-1, 1], x in [-aspect, aspect]
    uint8_t r, g, b, edge;   // colour + edge strength (0..255)
    float rnd;               // uniform random 0..1, fixed per dot
};
#pragma pack(pop)
static_assert (sizeof (CloudPoint) == 16, "CloudPoint must be 16 bytes (GPU vertex layout)");

/// The finished, GPU-ready picture (one still image, or one video frame), after the conversion settings.
struct ImageData
{
    juce::String name;               // file name or built-in name, shown in the UI
    int builtin = -1;                // >= 0: a generated image
    int width = 0, height = 0;
    float aspect = 1.0f;             // width / height
    std::vector<uint8_t> rgba;       // width * height * 4 (after the conversion settings; alpha = keyed / faded)
    std::vector<CloudPoint> points;  // kMaxPoints for stills, kVideoPoints for video frames
    juce::MemoryBlock encoded;       // (convenience wrappers only) PNG / JPEG bytes of the source
    juce::Image thumbnail;           // small, for the UI
};

using ImagePtr = std::shared_ptr<const ImageData>;

// ---- Conversion settings ("ADJUST", per image slot) -----------------------------------------------
// How a picture becomes dots, tweakable per image until it looks right (user 2026-12-17: "some I don't
// want the background to be seen ... exposure or contrast tricks ... tweak the base conversion itself").
// Applied to the pixels before the dots are placed: brightness decides where dots go and how high the
// relief is; alpha 0 (KEY, FADE, transparent PNG) = no dots and no lines at all.
struct Adjust
{
    float exposure = 0.0f;     // stops, -3..3
    float contrast = 1.0f;     // 0..3, around mid grey
    float black = 0.0f;        // levels: this brightness and below -> black (0..1)
    float white = 1.0f;        // levels: this brightness and above -> white (0..1)
    float mid = 0.0f;          // midtones (gamma), -1..1: right = brighter midtones
    float saturation = 1.0f;   // 0..2
    int key = 0;               // background removal: 0 off, 1 dark, 2 light, 3 background colour (from the border)
    float keyAmount = 0.25f;   // how much counts as background (0..1)
    float keySoft = 0.15f;     // soft edge of the key (0..1)
    float fade = 0.0f;         // BORDER: dissolves the picture's edge (0..1), in the shape below
    int shape = 0;             // border shape: 0 oval (v0.2's EDGE FADE), 1 soft square, 2 circle, 3 torn, 4 smoke, 5 dust
    float rough = 0.5f;        // how irregular torn / smoke / dust borders are (0..1)
    float edges = 1.0f;        // dots on contours vs on bright areas: 0 = only brightness, 2 = mostly contours
    bool invert = false;
    int rotate = 0;            // ROTATE: quarter turns clockwise (0..3), exact, applied before everything else (v0.4.2)
    bool flipH = false, flipV = false;   // FLIP: mirror left-right / upside down

    bool isDefault() const;
    /// True if only ROTATE / FLIP (or nothing) differ from the defaults: the pixel pass can be skipped.
    bool toneIsDefault() const;
    void toXml (juce::XmlElement&) const;
    static Adjust fromXml (const juce::XmlElement&);
};
juce::StringArray keyChoices(); // Off, Dark, Light, Background colour
juce::StringArray borderChoices(); // Oval, Soft square, Circle, Torn, Smoke, Dust

/// BORDER mask at (u, v) (-1..1 across the picture; px, py = pixel, for the dust grains): 1 = kept, 0 = gone.
float borderMask (float u, float v, float aspect, const Adjust&, int px, int py);

/// Turns / mirrors pixels (`channels` bytes each) exactly: quarter turns clockwise, then mirror. w / h swap on
/// odd turns. Used for ROTATE / FLIP and for a video's or photo's own orientation tag.
void orientPixels (std::vector<uint8_t>& px, int& width, int& height, int channels, int quarterTurns, bool flipH, bool flipV);

/// EXIF orientation of a JPEG file (1 = as stored .. 8), or 1 if there is none. Phones store photos
/// sideways / upside down and only set this tag; JUCE's loader ignores it.
int jpegExifOrientation (const void* data, size_t size);
/// The juce::Image turned the way an EXIF orientation says (1..8).
juce::Image applyExifOrientation (const juce::Image&, int orientation);

/// Applies the conversion settings to RGBA pixels in place.
void applyAdjust (std::vector<uint8_t>& rgba, int width, int height, const Adjust&);

/// A still picture as loaded (before conversion settings).
struct StillSource
{
    juce::String name;
    int builtin = -1;
    juce::MemoryBlock encoded;      // saved in the project (empty for built-ins)
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
};
using StillPtr = std::shared_ptr<const StillSource>;

constexpr int kVideoPointBits = 16;    // video frames: 65 536 dots (rebuilt every frame)

/// Pixels + settings -> finished picture (dots, texture, thumbnail).
/// `sortByRank`: stills yes (morphs pair dots by their place along a Hilbert curve); video frames no (faster, and a fixed
/// sampling pattern keeps the dots steady from frame to frame).
ImagePtr processPixels (const juce::String& name, int builtin, int width, int height, std::vector<uint8_t> rgba,
                        const Adjust& adjust, int pointBits, bool sortByRank, uint32_t seed);
ImagePtr processStill (const StillSource&, const Adjust&);

/// Built-in generated images (so the plugin shows something before the user loads a picture).
juce::StringArray builtinNames();
StillPtr builtinSource (int index);
/// From a decoded JUCE image: downscaled to 512 px, re-encoded for the project (PNG if transparent, else JPEG).
StillPtr stillFromImage (const juce::Image& source, const juce::String& name);
StillPtr stillFromFile (const juce::File& file);
StillPtr stillFromEncoded (const juce::MemoryBlock& bytes, const juce::String& name);

// Convenience (tests): source + default settings in one step.
ImagePtr makeBuiltin (int index);
ImagePtr makeFromImage (const juce::Image& source, const juce::String& name);

/// Exposed for tests.
void buildCloud (ImageData& img, uint32_t seed, int pointBits = kPointBits, bool sortByRank = true, float edgeWeight = 1.0f);
} // namespace maya
