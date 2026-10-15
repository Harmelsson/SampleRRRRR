#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "WaveformView.h"

// A grab handle that drags the current selection out as a WAV file.
class DragTile : public juce::Component
{
public:
    explicit DragTile (WaveformView& v) : view (v) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { dragged = false; }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragged && e.getDistanceFromDragStart() > 3 && view.hasSelection())
        {
            dragged = true;
            view.startExternalDrag (this);
        }
    }

private:
    WaveformView& view;
    bool dragged = false;
};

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

    SampleRRRRRProcessor& processor;
    juce::LookAndFeel_V4 lookAndFeel;

    WaveformView waveform;
    DragTile dragTile;

    juce::ComboBox modeBox, snapBox;
    juce::Slider secondsSlider, beatsSlider;
    juce::TextButton freezeButton { "Freeze" }, clearButton { "Clear" }, fitButton { "Fit" }, folderButton { "Folder" };
    juce::Label lengthLabel { {}, "Length" }, snapLabel { {}, "Snap" }, statusLabel, hintLabel;

    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<ComboAttachment> modeAttachment, snapAttachment;
    std::unique_ptr<SliderAttachment> secondsAttachment, beatsAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleRRRRREditor)
};
