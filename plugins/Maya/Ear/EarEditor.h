#pragma once
// MAYA EAR's window: the name (what Maya lists), role buttons, a small spectrum, and whether a Maya
// is listening to it right now.
#include <juce_audio_processors/juce_audio_processors.h>
#include "EarProcessor.h"

class EarEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit EarEditor (EarProcessor&);
    ~EarEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    EarProcessor& proc;
    juce::TextEditor nameBox;
    juce::OwnedArray<juce::TextButton> roles;
    juce::TextButton trackButton { "USE TRACK NAME" };
    std::unique_ptr<juce::LookAndFeel_V4> lnf;
};
