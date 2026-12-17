#include "PluginEditor.h"
#include "ClipExporter.h"

static const juce::Colour kPanel { 0xff1d2027 };
static const juce::Colour kAccent { 0xffffb347 };

SampleRRRRREditor::SampleRRRRREditor (SampleRRRRRProcessor& p)
    : AudioProcessorEditor (&p), processor (p), waveform (p)
{
    lookAndFeel.setColourScheme (juce::LookAndFeel_V4::getMidnightColourScheme());
    lookAndFeel.setColour (juce::Slider::thumbColourId, kAccent);
    lookAndFeel.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a6fd8));
    setLookAndFeel (&lookAndFeel);

    addAndMakeVisible (waveform);

    modeBox.addItemList ({ "Seconds", "Beats" }, 1);
    snapBox.addItemList ({ "Snap off", "Bar", "Beat", "1/2 Beat", "Step" }, 1);
    modeBox.setTooltip ("Length in seconds (10 s to 5 min) or in beats (4 beats to 8 bars) at the project tempo");
    snapBox.setTooltip ("Grid the selection snaps to. Hold Alt while dragging to toggle snap.");

    for (auto* s : { &secondsSlider, &beatsSlider })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 110, 22);
    }

    modeAttachment = std::make_unique<ComboAttachment> (p.params, ParamIDs::lengthMode, modeBox);
    snapAttachment = std::make_unique<ComboAttachment> (p.params, ParamIDs::snap, snapBox);
    secondsAttachment = std::make_unique<SliderAttachment> (p.params, ParamIDs::seconds, secondsSlider);
    beatsAttachment = std::make_unique<SliderAttachment> (p.params, ParamIDs::beats, beatsSlider);
    modeBox.setHostParam (p.params.getParameter (ParamIDs::lengthMode));
    snapBox.setHostParam (p.params.getParameter (ParamIDs::snap));
    secondsSlider.setHostParam (p.params.getParameter (ParamIDs::seconds));
    beatsSlider.setHostParam (p.params.getParameter (ParamIDs::beats));

    freezeButton.setClickingTogglesState (true);
    freezeButton.setToggleState (p.isFrozen(), juce::dontSendNotification);
    freezeButton.setTooltip ("Pause recording so the audio stops scrolling");
    freezeButton.onClick = [this] { processor.setFrozen (freezeButton.getToggleState()); };

    clearButton.setTooltip ("Forget everything recorded so far");
    clearButton.onClick = [this] { processor.clearHistory(); waveform.clearSelection(); };

    zoomOutButton.setTooltip ("Zoom all the way out to see the whole recording again");
    zoomOutButton.onClick = [this] { waveform.zoomToFit(); };

    clipsButton.setTooltip ("Every selection you drag out is also saved here as a WAV, because FL loads dropped audio from this file. Click to open the folder.");
    clipsButton.onClick = []
    {
        auto folder = ClipExporter::getCaptureFolder();
        folder.createDirectory();
        folder.startAsProcess();
    };

    hintLabel.setText ("Drag to select  |  drag the selection into FL  |  wheel: zoom  |  shift+wheel: scroll  |  Alt: toggle snap  |  double-click: all  |  right-click: more",
                       juce::dontSendNotification);
    hintLabel.setJustificationType (juce::Justification::centredRight);
    hintLabel.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.45f));
    hintLabel.setFont (juce::Font (juce::FontOptions (11.5f)));
    statusLabel.setFont (juce::Font (juce::FontOptions (12.5f)));

    for (auto* c : std::initializer_list<juce::Component*> { &modeBox, &snapBox, &secondsSlider, &beatsSlider, &freezeButton,
                                                             &clearButton, &zoomOutButton, &clipsButton, &lengthLabel, &snapLabel,
                                                             &statusLabel, &hintLabel })
        addAndMakeVisible (c);

    waveform.onClipSaved = [this] (const juce::File& file)
    {
        showMessage ("Saved " + file.getFileName() + " to " + file.getParentDirectory().getFullPathName());
    };

    setResizable (true, true);
    setResizeLimits (920, 260, 3000, 1400);
    setSize (1000, 380);

    timerCallback();
    startTimerHz (10);
}

SampleRRRRREditor::~SampleRRRRREditor()
{
    setLookAndFeel (nullptr);
}

void SampleRRRRREditor::timerCallback()
{
    const bool beatsMode = modeBox.getSelectedItemIndex() == 1;
    secondsSlider.setVisible (! beatsMode);
    beatsSlider.setVisible (beatsMode);

    const bool frozen = processor.isFrozen();
    if (freezeButton.getToggleState() != frozen)
        freezeButton.setToggleState (frozen, juce::dontSendNotification);

    if (juce::Time::getMillisecondCounter() < messageUntil)
    {
        statusLabel.setText (message, juce::dontSendNotification);
        statusLabel.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.8f));
        return;
    }

    const auto grid = processor.getGridInfo();
    statusLabel.setText (juce::String (frozen ? "FROZEN" : "REC")
                             + "   " + processor.describeWindow()
                             + "   " + juce::String (grid.numerator) + "/" + juce::String (grid.denominator),
                         juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, frozen ? juce::Colour (0xff6fa8ff) : juce::Colour (0xffff6b6b));
}

void SampleRRRRREditor::showMessage (const juce::String& text)
{
    message = text;
    messageUntil = juce::Time::getMillisecondCounter() + 5000;
    timerCallback();
}

void SampleRRRRREditor::paint (juce::Graphics& g)
{
    g.fillAll (kPanel);

    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
    g.drawText ("SampleRRRRR", 12, 8, 140, 28, juce::Justification::centredLeft);

    // Version + build label (factory rule): the user compares the build number with BUILD.txt to be
    // sure FL Studio loaded the newest copy. "\xc2\xb7" is a middle dot (UTF-8; JUCE reads plain
    // const char* as Latin-1, so it has to go through fromUTF8).
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    g.setColour (juce::Colours::white.withAlpha (0.35f));
    g.setFont (juce::Font (juce::FontOptions (10.5f)));
    g.drawText (juce::String ("v") + kVersion + dot + "build " + PVST_BUILD_NUMBER + dot + PVST_GIT_HASH,
                getLocalBounds().reduced (10, 3).withTrimmedRight (16).removeFromBottom (13), juce::Justification::bottomRight, false); // clear of the resize corner
}

void SampleRRRRREditor::resized()
{
    auto area = getLocalBounds().reduced (8);

    auto top = area.removeFromTop (28);
    area.removeFromTop (8);
    top.removeFromLeft (140);

    lengthLabel.setBounds (top.removeFromLeft (52));
    modeBox.setBounds (top.removeFromLeft (92));
    top.removeFromLeft (6);
    const auto sliderArea = top.removeFromLeft (std::max (230, top.getWidth() - 470));
    secondsSlider.setBounds (sliderArea);
    beatsSlider.setBounds (sliderArea);
    top.removeFromLeft (10);

    snapLabel.setBounds (top.removeFromLeft (40));
    snapBox.setBounds (top.removeFromLeft (100));
    top.removeFromLeft (10);

    for (auto [b, w] : { std::pair { &freezeButton, 60 }, { &clearButton, 60 }, { &zoomOutButton, 74 }, { &clipsButton, 90 } })
    {
        b->setBounds (top.removeFromLeft (w));
        top.removeFromLeft (4);
    }

    auto bottom = area.removeFromBottom (34);
    area.removeFromBottom (6);

    statusLabel.setBounds (bottom.removeFromLeft (std::max (300, bottom.getWidth() / 2)));
    hintLabel.setBounds (bottom.withTrimmedBottom (12)); // the version label sits under it (paint)

    waveform.setBounds (area);
}
