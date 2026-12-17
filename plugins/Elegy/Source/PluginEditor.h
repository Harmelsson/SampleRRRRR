#pragma once
// Elegy — the editor (layout and key editor from Ivory).
//   Top:     knob groups (PIANO, RESONANCE & TOUCH, MICROPHONES, HALL, OUT) and the TUNING panel on the right
//            (mode, steps, period, reference key + Hz, bend range, load .scl / .kbm / .tun).
//   Bottom:  the KEY EDITOR: a keyboard (scrollable over all 128 MIDI keys) with a curve above it that shows
//            how far each key is from normal 12-tone tuning. Click a key (or play one from MIDI with FOLLOW on)
//            to select it, then type a frequency for exactly that key (user: "manually attach different
//            frequencies to different keys on MIDI"). Hand-set keys are orange.
//   A help line explains whatever the mouse is over.
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "ui/Controls.h"
#include "ui/HostMenu.h"

namespace elegy
{
/// Knob look: dark body, an ivory value arc, the value written under it.
class KnobLook : public juce::LookAndFeel_V4
{
public:
    KnobLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
};

/// The keyboard of the key editor, with the tuning curve above it.
class KeyEditorStrip : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit KeyEditorStrip (ElegyProcessor&);
    ~KeyEditorStrip() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    std::function<void (int)> onSelect;
    int selected = 60;
    int firstKey = 21; // A0; 88 keys are shown
    static constexpr int kShown = 88;
    static constexpr int kCurveH = 46;

private:
    void timerCallback() override;
    static bool isBlack (int key) { const int n = key % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }
    int whiteBefore (int key) const; // white keys from firstKey up to (not incl.) key
    juce::Rectangle<float> keyRect (int key) const;
    int keyAt (juce::Point<float>) const;
    float whiteW() const;
    ElegyProcessor& proc;
    std::array<float, 128> light {};
    std::array<uint32_t, 128> hitsSeen {};
    std::array<float, 128> shownHz {};
    std::array<bool, 128> shownExact {};
    int downKey = -1;
};
} // namespace elegy

class ElegyEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ElegyEditor (ElegyProcessor&);
    ~ElegyEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        juce::String id, title, help;
        int group = 0;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };
    struct Field // a small horizontal number bar in the tuning panel
    {
        juce::String id, title, help;
        bool shown = true;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void timerCallback() override;
    void mouseMove (const juce::MouseEvent&) override;
    void addKnob (const char* id, const char* title, int group, const char* help);
    void addField (const char* id, const char* title, const char* help);
    void selectKey (int key);
    void applyKeyText();
    void nudgeKey (double cents);
    void refreshKeyPanel();
    void chooseFile();
    void exportTuning();
    void buildTuneMenu();
    void buildPresetMenu();
    void presetStep (int delta);
    void savePreset();
    void updateTuningVisibility();
    juce::String scaleSummary() const;
    juce::String helpFor (juce::Component*) const;

    ElegyProcessor& proc;
    elegy::KnobLook look;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<Field>> fields;
    // Parameter boxes: right-click = the host's menu for that parameter (FL: automation clip, link to controller).
    pvst::HostComboBox modeBox, modelBox, micBox, layoutBox;
    juce::ComboBox presetBox;
    std::unique_ptr<juce::ParameterAttachment> modeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modelAttachment, micAttachment, layoutAttachment;
    pvst::FlatButton prevPreset { "<" }, nextPreset { ">" }, savePresetBtn { "SAVE" };
    juce::Array<juce::File> userPresets;
    int shownMode = -1;
    juce::String summary; // scaleSummary(), cached (refreshed by the timer)
    pvst::FlatButton loadBtn { "LOAD .scl / .kbm / .tun" }, clearFilesBtn { "CLEAR FILES" }, exportBtn { "EXPORT" };
    pvst::FlatButton resetKeyBtn { "RESET KEY" }, resetAllBtn { "RESET ALL KEYS" }, followBtn { "FOLLOW MIDI" };
    pvst::FlatButton minus10 { u8"-10 c" }, minus1 { u8"-1 c" }, plus1 { "+1 c" }, plus10 { "+10 c" };
    juce::TextEditor hzEdit;
    elegy::KeyEditorStrip strip;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String helpText, fileMessage;
    int selectedKey = 60, lastSeenMidiKey = -1;
    bool follow = true;
    float lastHz = -1.0f;
    static juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ElegyEditor)
};
