#pragma once
// Strand — editor: header (load / demo / play), the partial picture, a selection bar, two rows of
// controls. Look = the shared two-colour theme.
#include <juce_audio_processors/juce_audio_processors.h>
#include "PartialView.h"
#include "PluginProcessor.h"
#include "ui/Controls.h"

class StrandEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit StrandEditor (StrandProcessor&);
    ~StrandEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void fileDragEnter (const juce::StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dropHover = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    void timerCallback() override;
    void setPlaying (bool);
    pvst::ScrubBox& box (const char* id, const juce::String& label, int intDigits, int decimals, double step, const juce::String& help, std::vector<pvst::ScrubBox*>& row);

    StrandProcessor& proc;
    PartialView view;
    void setTool (PartialView::Tool);

    pvst::FlatButton loadBtn { "LOAD AUDIO" }, demoBtn { "DEMO VOICE" }, playBtn { "PLAY" }, snapBtn { "SNAP TO 12-EDO" };
    // v0.2.0
    pvst::FlatButton selectTool { "SELECT" }, melodyTool { "MELODY PEN" }, partialTool { "PARTIAL PEN" };
    pvst::FlatButton sclBtn { "LOAD .SCL" }, clearLineBtn { "CLEAR MELODY LINE" }, clearDrawnBtn { "DELETE DRAWN" };
    std::unique_ptr<pvst::ChoiceBox> scaleChoice;
    std::unique_ptr<pvst::SegmentedChoice> whatChoice;
    pvst::FlatButton muteBtn { "MUTE" }, soloBtn { "SOLO" }, quieterBtn { "QUIETER" }, louderBtn { "LOUDER" }, freeBtn { "NO SNAP" },
        resetBtn { "RESET" }, allBtn { "SELECT ALL" }, unmuteBtn { "UNMUTE ALL" }, zoomBtn { "RESET ZOOM" };
    std::unique_ptr<pvst::SegmentedChoice> modeChoice;
    std::unique_ptr<pvst::SegmentedToggle> loopToggle;
    juce::OwnedArray<pvst::ScrubBox> boxes;
    std::vector<pvst::ScrubBox*> snapRow, feelRow, samplerRow;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltipWindow { this, 600 };

    bool playing = false, dropHover = false;
    int playingNote = 60, playTicks = 0;
    juce::String headerText, selectionLine;
    int seenGeneration = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StrandEditor)
};
