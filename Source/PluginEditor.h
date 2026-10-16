#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "WaveformView.h"

class SampleRRRRREditor : public juce::AudioProcessorEditor,
                          private juce::Timer
{
public:
    explicit SampleRRRRREditor (SampleRRRRRProcessor&);
    ~SampleRRRRREditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void showMessage (const juce::String& text);

    SampleRRRRRProcessor& processor;
    juce::String message;
    juce::uint32 messageUntil = 0;
    juce::LookAndFeel_V4 lookAndFeel;

    juce::TooltipWindow tooltips { this, 500 };
    WaveformView waveform;

    juce::ComboBox modeBox, snapBox;
    juce::Slider secondsSlider, beatsSlider;
    juce::TextButton freezeButton { "Freeze" }, clearButton { "Clear" }, zoomOutButton { "Zoom out" }, clipsButton { "Saved clips" };
    juce::Label lengthLabel { {}, "Length" }, snapLabel { {}, "Snap" }, statusLabel, hintLabel;

    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<ComboAttachment> modeAttachment, snapAttachment;
    std::unique_ptr<SliderAttachment> secondsAttachment, beatsAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleRRRRREditor)
};
