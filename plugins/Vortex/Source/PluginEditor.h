#pragma once
// Vortex — the editor: the circular field on the left (rays = live spectrum, drag the center and the
// three black holes), knobs on the right, a help line at the bottom that explains whatever the mouse
// is over. Deliberately plain (user: "no crazy UI, just the simplest thing, see if it even works").
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "ui/HostMenu.h"

namespace vortex
{
/// The circle. Geometry comes from vortex::Engine so the picture and the sound agree.
class FieldView : public juce::Component
{
public:
    explicit FieldView (VortexProcessor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void tick(); // called by the editor's timer: pulls the rays, animates

    std::function<void (const juce::String&)> onHelp;

private:
    juce::Point<float> toScreen (float x, float y) const;
    juce::Point<float> toField (juce::Point<float> screen) const;
    int hitTarget (juce::Point<float> screen) const; // -1 none, 0..2 black hole, 3 center, 4..6 white hole
    void setParam (const juce::String& id, float v);
    void gesture (int target, bool begin);
    juce::String helpFor (int target) const;

    VortexProcessor& proc;
    std::array<std::array<float, Engine::kBands>, 2> rays {}, turns {}, falls {};
    std::array<juce::Point<float>, 6> holeAt {}; // v0.4: where the holes are drawn (field units; ORBIT moves them)
    float blast = 0.0f;                          // v0.4: NOVA flash
    juce::Point<float> paramPos (int i) const;   // a hole's own (un-orbited) position: 0..2 black, 3..5 white
    int dragging = -1;
    juce::Point<float> snapField (juce::Point<float> f, bool allowSnap) const; // snap y to the center line
    double animPhase = 0.0;
};

class KnobLook : public juce::LookAndFeel_V4
{
public:
    KnobLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
};
} // namespace vortex

class VortexEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit VortexEditor (VortexProcessor&);
    ~VortexEditor() override;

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
    void refreshPresetList();
    void presetChosen();
    void askPresetName();

    VortexProcessor& proc;
    vortex::KnobLook look;
    vortex::FieldView field;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::ComboBox presetBox;
    juce::TextButton saveButton { "SAVE" }, folderButton { "FOLDER" };
    juce::Array<juce::File> userPresets; // combo ids: factory 1..F, user 1001..
    std::unique_ptr<juce::AlertWindow> nameDialog;
    juce::String helpText;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VortexEditor)
};
