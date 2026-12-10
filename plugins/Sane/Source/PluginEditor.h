#pragma once
// Sane's window (mockup 3 for the v0.3 parts, 2026-10-18). One aligned grid, every border runs through:
//
//   header:  SANE · version/build · init · keys (Tuned | Kit later) · link (later) · window scale
//   row 1:   EXCITER (envelope, noise, tone) | LOOP (ring + 7 slots + core + time) | MODES
//   row 2:   STRIKE                          | SLOT EDITOR (incl. Dyn EQ)         | HIT / OUTPUT EQ (tabs)
//   row 3:   MODULATION: 11 source chips · the selected source's settings · what it drives
//   bottom:  keyboard strip (lights on press, fades on release)
#include "PluginProcessor.h"
#include "SaneViews.h"
#include "SaneModViews.h"

class SaneEditor : public juce::AudioProcessorEditor, public juce::DragAndDropContainer, public sane::ui::ModHost, private juce::Timer
{
public:
    explicit SaneEditor (SaneProcessor& p);
    ~SaneEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    static constexpr int kW = 1280, kH = 880;

    // ModHost
    bool modCanTake (const juce::String& id) override { return proc.isModulatable (id); }
    void modDrop (int src, const juce::String& id) override;
    std::vector<std::pair<int, float>> modLinksOf (const juce::String& id) override;
    float modLiveOffset (const juce::String& id) override { return proc.liveOffset (id); }
    int modSelected() override { return selectedSrc; }
    void modRemove (int src, const juce::String& id) override { proc.removeModLink (src, id); }

    /// For tests / screenshots: show a source in the modulation row, or the output EQ tab.
    void selectSource (int src);
    void showOutputEq (bool eq);

private:
    void timerCallback() override;
    void setUiScale (float s);
    void initPatch();
    void updateTimeKnob();

    SaneProcessor& proc;
    sane::look::LookAndFeel lnf;

    // header
    sane::ui::Button initBtn, kitBtn, tunedBtn, linkBtn, scaleDown, scaleUp;
    juce::TooltipWindow tooltips { this, 450 };
    // exciter
    sane::ui::Chips noiseChips;
    sane::ui::Button diceBtn;
    sane::ui::ExciterView exciter;
    sane::ui::ToneView tone;
    std::vector<std::unique_ptr<sane::ui::Knob>> excKnobs, excKnobs2, toneKnobs, loopKnobs, modeKnobs, eqKnobs;
    std::vector<std::unique_ptr<sane::ui::Bar>> strikeBars;
    // loop
    sane::ui::Chips coreChips, timeChips;
    std::unique_ptr<sane::ui::Knob> timeKnob, keyTrackKnob;
    int shownTimeMode = -1;
    sane::ui::LoopRing ring;
    // modes
    sane::ui::Chips tableChips, srcAChips, srcBChips;
    sane::ui::ModesView modes;
    sane::ui::Bar morphBar;
    // row 2
    sane::ui::StrikePad strike;
    sane::ui::SlotEditor slotEditor;
    sane::ui::HitView hit;
    sane::ui::Button hitTab, eqTab;
    sane::ui::EqView outEq;
    sane::ui::Chips eqOnChips;
    bool eqShown = false;
    // row 3: modulation
    std::vector<std::unique_ptr<sane::ui::ModChip>> modChips;
    sane::ui::ModEditor modEditor;
    sane::ui::LinkList linkList;
    int selectedSrc = sane::SrcVel;
    uint32_t seenLinks = 0;
    // keys
    sane::ui::KeyStrip keys;

    // grid geometry (filled in resized)
    juce::Rectangle<int> cExc, cLoop, cModes, cStrike, cSlot, cHit, cMod, cKeys;
    int toneY = 0;
    float uiScale = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SaneEditor)
};
