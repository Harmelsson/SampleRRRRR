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
//   1. dot i of image A and dot i of image B have the same brightness RANK -> when the IMAGE knob
//      morphs A -> B, dark dots fly to dark places and bright dots to bright places;
//   2. any first-M prefix is an even spread of all ranks -> DENSITY just draws fewer dots (glDrawArrays
//      0..M) and the image stays whole, only sparser.
// (Sort by brightness, then store sorted dot s at index bitReverse(s).)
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

struct ImageData
{
    juce::String name;               // file name or built-in name, shown in the UI
    int builtin = -1;                // >= 0: a generated image (not stored in the project)
    int width = 0, height = 0;
    float aspect = 1.0f;             // width / height
    std::vector<uint8_t> rgba;       // width * height * 4
    std::vector<CloudPoint> points;  // kMaxPoints
    juce::MemoryBlock encoded;       // PNG / JPEG bytes saved in the FL project (empty for built-ins)
    juce::Image thumbnail;           // small, for the UI
};

using ImagePtr = std::shared_ptr<const ImageData>;

/// Built-in generated images (so the plugin shows something before the user loads a picture).
juce::StringArray builtinNames();
ImagePtr makeBuiltin (int index);

/// From any JUCE image (file already decoded): downscales, re-encodes for the project, builds the cloud.
ImagePtr makeFromImage (const juce::Image& source, const juce::String& name);
/// From a file on disk (png, jpg, gif). Null if it can't be read.
ImagePtr loadImageFile (const juce::File& file);
/// From bytes saved in a project.
ImagePtr loadEncoded (const juce::MemoryBlock& bytes, const juce::String& name);

/// Exposed for tests.
void buildCloud (ImageData& img, uint32_t seed);
} // namespace maya
