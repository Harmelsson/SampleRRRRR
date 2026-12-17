#pragma once
// Beef — the editor: five big knobs (BEEF, SUB, GROWL, TONE, MELT), two small ones (MIX, OUTPUT),
// a help line that explains whatever the mouse is over, and three small meters.
// Deliberately simple (user: "really simple to tweak, just a few knobs, not much else").
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "ui/HostMenu.h"

namespace beef
{
/// Knob look: dark body, a thick "meat red" value arc, the value written under it.
class KnobLook : public juce::LookAndFeel_V4
{
public:
    KnobLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
};
} // namespace beef

class BeefEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit BeefEditor (BeefProcessor&);
    ~BeefEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        juce::String id, title, help;
        bool big = true;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void timerCallback() override;
    void mouseMove (const juce::MouseEvent&) override;
    void addKnob (const char* id, const char* title, const char* help, bool big);

    BeefProcessor& proc;
    beef::KnobLook look;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::String helpText;
    float shownIn = 0, shownOut = 0, shownGr = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BeefEditor)
};
