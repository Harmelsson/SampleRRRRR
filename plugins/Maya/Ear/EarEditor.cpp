#include "EarEditor.h"
#include "ui/Theme.h"

namespace theme = pvst::theme;

namespace
{
const juce::Colour kAccent { 0xffff2a3c };
const char* kRoles[] = { "Kick", "Snare", "Hats", "Bass", "Lead", "Pad", "Vocal", "FX" };
}

EarEditor::EarEditor (EarProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    lnf = std::make_unique<juce::LookAndFeel_V4> (juce::LookAndFeel_V4::getMidnightColourScheme());
    lnf->setColour (juce::TextButton::buttonColourId, theme::boxFill());
    lnf->setColour (juce::TextButton::textColourOffId, theme::text());
    lnf->setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff050505));
    lnf->setColour (juce::TextEditor::outlineColourId, theme::frame());
    lnf->setColour (juce::TextEditor::focusedOutlineColourId, kAccent);
    lnf->setColour (juce::TextEditor::textColourId, theme::text());
    setLookAndFeel (lnf.get());

    nameBox.setFont (theme::sans (20.0f, true));
    nameBox.setJustification (juce::Justification::centredLeft);
    nameBox.setText (p.getEarName(), false);
    nameBox.setTooltip ("The name Maya lists this track under. Type and press Enter.");
    nameBox.onReturnKey = [this] { proc.setEarName (nameBox.getText(), true); nameBox.giveAwayKeyboardFocus(); };
    nameBox.onFocusLost = [this] { if (nameBox.getText().trim() != proc.getEarName()) proc.setEarName (nameBox.getText(), true); };
    addAndMakeVisible (nameBox);

    for (auto* r : kRoles)
    {
        auto* b = roles.add (new juce::TextButton (juce::String (r).toUpperCase()));
        b->setTooltip ("Name this Ear \"" + juce::String (r) + "\". Maya's AUTO-ROUTE gives each role its own routing.");
        b->onClick = [this, r] { proc.setEarName (r, true); nameBox.setText (r, false); };
        addAndMakeVisible (b);
    }
    trackButton.setTooltip ("Use FL's mixer track name again (if FL tells it to plugins).");
    trackButton.onClick = [this]
    {
        const auto t = proc.trackName();
        proc.setEarName (t, false);
        nameBox.setText (proc.getEarName(), false);
    };
    addAndMakeVisible (trackButton);
    setSize (420, 250);
    startTimerHz (20);
}

EarEditor::~EarEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void EarEditor::timerCallback()
{
    if (! nameBox.hasKeyboardFocus (true) && nameBox.getText() != proc.getEarName())
        nameBox.setText (proc.getEarName(), false);
    trackButton.setEnabled (proc.trackName().isNotEmpty());
    repaint();
}

void EarEditor::resized()
{
    auto b = getLocalBounds().reduced (12);
    b.removeFromTop (30);
    auto row = b.removeFromTop (36);
    trackButton.setBounds (row.removeFromRight (120).reduced (0, 4));
    row.removeFromRight (8);
    nameBox.setBounds (row);
    b.removeFromTop (8);
    for (int line = 0; line < 2; ++line)
    {
        auto r = b.removeFromTop (26);
        const int w = r.getWidth() / 4;
        for (int i = 0; i < 4; ++i)
            roles[line * 4 + i]->setBounds (r.removeFromLeft (w).reduced (2, 1));
        b.removeFromTop (2);
    }
}

void EarEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg);
    auto b = getLocalBounds().reduced (12);
    auto head = b.removeFromTop (26);
    g.setColour (theme::text());
    g.setFont (theme::sans (15.0f, true).withExtraKerningFactor (0.3f));
    g.drawText ("MAYA EAR", head, juce::Justification::centredLeft);
    g.setColour (theme::dim());
    g.setFont (theme::mono (10.0f));
    g.drawText (juce::String ("v") + mayaear::kVersion + "  build " + PVST_BUILD_NUMBER, head, juce::Justification::centredRight);

    // Spectrum + status at the bottom.
    auto bottom = getLocalBounds().reduced (12).removeFromBottom (64);
    auto status = bottom.removeFromBottom (18);
    auto spec = bottom.reduced (0, 4);
    g.setColour (juce::Colours::black);
    g.fillRect (spec);
    const float bw = (float) spec.getWidth() / (float) maya::kBands;
    for (int k = 0; k < maya::kBands; ++k)
    {
        const float db = 10.0f * std::log10 (proc.band (k) + 1e-10f);
        const float h = juce::jlimit (0.0f, 1.0f, (db + 70.0f) / 70.0f) * (float) spec.getHeight();
        g.setColour (kAccent.withAlpha (0.85f));
        g.fillRect (juce::Rectangle<float> ((float) spec.getX() + (float) k * bw + 1.0f, (float) spec.getBottom() - h, bw - 2.0f, h));
    }
    g.setColour (theme::frame());
    g.drawRect (spec);

    juce::String s;
    juce::Colour c = theme::dim();
    if (! proc.isOnBus()) s = "Can't reach the Ear bus (too many Ears?): Maya won't see this one.";
    else if (proc.isHeard()) { s = juce::String::fromUTF8 ("\xe2\x97\x8f  Maya is listening to \"") + proc.getEarName() + "\""; c = juce::Colour (0xff7cff5a); }
    else if (proc.isMayaOpen()) s = "Maya is open: pick \"" + proc.getEarName() + "\" as a listener's input there (or AUTO-ROUTE EARS).";
    else s = "Waiting for Maya (open Maya's window to see the picture).";
    g.setColour (c);
    g.setFont (theme::sans (11.5f));
    g.drawFittedText (s, status, juce::Justification::centredLeft, 1, 0.9f);
}
