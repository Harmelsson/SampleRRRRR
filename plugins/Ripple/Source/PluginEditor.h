#pragma once
// Ripple — the editor: the bowl on the left (the water, the pitch spiral, the notes being held), knobs on the
// right, a help line at the bottom that explains whatever the mouse is over. Sci-fi / galaxy look (user: like
// Vortex, soft and magical).
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "ui/HostMenu.h"

namespace ripple
{
/// The bowl. Click = pebble, hold = stir, drag = draw through the water, flick = a wave in that direction.
class BowlView : public juce::Component
{
public:
    explicit BowlView (RippleProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void tick(); // editor timer: pull the water, repaint

    std::function<void (const juce::String&)> onHelp;
    static juce::String noteName (double hz);

private:
    juce::Point<float> toScreen (juce::Point<float> f) const;
    juce::Point<float> toField (juce::Point<float> s) const;
    void rebuildBackground();
    void rebuildRim (int shape);
    void updateWaterImage();

    RippleProcessor& proc;
    juce::Image background, water { juce::Image::ARGB, kG, kG, true };
    juce::Path rim, spiral;
    int rimShape = -1;
    int lastCounter = -1;
    float displayMax = 1.0e-3f;
    std::array<float, Engine::kNumSites> siteGlow {};
    float siteMax = 1.0e-4f;
    struct TrailPoint { juce::Point<float> p; double t; };
    std::vector<TrailPoint> trail;
    bool dragging = false;
    double animPhase = 0.0;
};

class KnobLook : public juce::LookAndFeel_V4
{
public:
    KnobLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
};
} // namespace ripple

class RippleEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit RippleEditor (RippleProcessor&);
    ~RippleEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        juce::String id, title, help;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void timerCallback() override;
    void mouseMove (const juce::MouseEvent&) override;
    void addKnob (const juce::String& id, const juce::String& title, const juce::String& help);
    void setHelp (const juce::String&);

    RippleProcessor& proc;
    ripple::KnobLook look;
    ripple::BowlView bowl;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::array<std::unique_ptr<pvst::HostTextButton>, 4> shapeButtons;
    std::array<std::unique_ptr<pvst::HostTextButton>, 3> notesButtons;
    std::unique_ptr<pvst::HostTextButton> freezeButton;
    juce::ComboBox presetBox;
    juce::String helpText;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RippleEditor)
};
