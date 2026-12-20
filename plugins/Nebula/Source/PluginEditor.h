#pragma once
// Nebula — the editor. Left: the FIELD (pitch spiral + time ring), where everything happens: the sound glows on
// the spiral as it plays, you paint on it, drop gravity wells, draw the speed curve on the ring, pick GROW
// children in the corners. Right: a narrow panel with the few knobs, the tools and a help text that explains
// whatever the mouse is over.
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "ui/HostMenu.h"

namespace nebula
{
enum class Tool { stretch, bright, erase, pull, push };

class FieldView : public juce::Component
{
public:
    explicit FieldView (NebulaProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    /// Called by the editor's timer: pulls the engine's spectrum, animates. Returns true while something moves
    /// (sound, a drag): the editor then ticks at 30 Hz, otherwise slower (saves CPU when idle).
    bool tick (float dt);

    Tool tool = Tool::bright;
    float brush = 0.07f; // field units
    std::function<void (const juce::String&)> onHelp;

private:
    enum class Drag { none, well, paint, wipe, curve, handleStart, handleEnd, scrub };
    juce::Point<float> toScreen (float x, float y) const;
    juce::Point<float> toScreen (juce::Point<float> f) const { return toScreen (f.x, f.y); }
    juce::Point<float> toField (juce::Point<float> screen) const;
    float pxPerUnit() const;
    juce::Point<float> wellAt (int w) const; // where well w is drawn now (DRIFT sways it around its home)
    int hitWell (juce::Point<float> screen) const;
    int hitSeed (juce::Point<float> screen) const;
    int hitHandle (juce::Point<float> screen) const; // 0 = START, 1 = END, -1 = none
    bool hitPlayhead (juce::Point<float> screen) const;
    juce::Rectangle<float> seedBounds (int i) const;
    bool onRing (juce::Point<float> field) const;
    void applyBrush (juce::Point<float> field, bool wipe);
    void brushStroke (juce::Point<float> from, juce::Point<float> to, bool wipe);
    void drawCurve (juce::Point<float> field);
    void dragHandle (int which, juce::Point<float> field);
    void wellGesture (int w, bool begin);
    void paramGesture (const juce::String& id, bool begin);
    juce::String helpAt (juce::Point<float> screen) const;
    void drawSpiralGuide (juce::Graphics&); // rays, note names, spiral (static, into the background)
    void drawWellEffects (juce::Graphics&); // where the wells move pitches to (streaks) and dim them (push holes)
    void drawGlow (juce::Graphics&);        // the sound, live
    void drawWells (juce::Graphics&);
    void drawRing (juce::Graphics&);
    void drawSeeds (juce::Graphics&);
    void rebuildBackground();
    void rebuildPaintLayer();   // only when the painting changed
    void rebuildStaticLayers(); // average spectrum + ring background: only when the sample changed

    NebulaProcessor& proc;
    juce::Image background, paintLayer, averageLayer, ringLayer;
    juce::Image composite; // all of the above flattened into one opaque image: one cheap copy per frame
    bool compositeDirty = true;
    const Analysis* layersFor = nullptr;
    std::array<float, spiral::kCells> lastTone {}, lastStretch {};
    bool paintDirty = true;
    std::array<float, kDisplayBins> level {};
    std::array<juce::Point<float>, spiral::kCells> cellPos {}; // field units
    struct Particle { juce::Point<float> p, v; float life = 0, maxLife = 1; };
    std::vector<Particle> particles;
    juce::Random rng { 7 };
    Drag drag = Drag::none;
    int dragWell = -1;
    bool scrubPreview = false; // a scrub started with no note playing holds PLAY until the mouse lets go
    juce::Point<float> lastField, mouseField;
    bool mouseInside = false;
    float lastCurveT = -1.0f, lastCurveV = 0.0f;
    double anim = 0.0;
    std::array<std::vector<float>, Engine::kVoices> tails;
    float loudness = 0.0f;
};

class Look : public juce::LookAndFeel_V4
{
public:
    Look();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawTickBox (juce::Graphics&, juce::Component&, float x, float y, float w, float h, bool ticked, bool enabled, bool over, bool down) override;
};
} // namespace nebula

class NebulaEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit NebulaEditor (NebulaProcessor&);
    ~NebulaEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    struct Knob
    {
        juce::String id, title, help;
        std::unique_ptr<pvst::HostSlider> slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };
    void timerCallback() override;
    void mouseMove (const juce::MouseEvent&) override;
    void addKnob (const juce::String& id, const juce::String& title, const juce::String& help);
    void setHelp (const juce::String&);
    void selectTool (nebula::Tool);
    int timerRate = 30;

    NebulaProcessor& proc;
    nebula::Look look;
    nebula::FieldView field;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::TextButton loadButton { "LOAD" }, playButton { "PLAY" }, clearButton { "CLEAR PAINT" };
    juce::TextButton growButton { "GROW" }, backButton { "ORIGIN" };
    std::array<juce::TextButton, 5> toolButtons;
    pvst::HostToggleButton loopButton { "LOOP" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> loopAttachment;
    std::unique_ptr<juce::FileChooser> chooser;
    std::map<juce::Component*, juce::String> helpFor;
    juce::String helpText, sampleLine;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NebulaEditor)
};
