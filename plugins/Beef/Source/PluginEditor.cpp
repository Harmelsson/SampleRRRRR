#include "PluginEditor.h"
#include "ui/Theme.h"

namespace th = pvst::theme;

namespace
{
const juce::Colour kMeat { 0xffd8452e }; // Beef's one accent colour
constexpr int kW = 900, kH = 350;
constexpr int kRightX = kW - 200; // MIX / OUTPUT / meters column
const char* kIntro = "Hover a knob to see what it does.  Double-click a knob = back to default.  Drag up / down to turn.";
}

namespace beef
{
KnobLook::KnobLook()
{
    setColour (juce::Slider::textBoxTextColourId, th::text());
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
}

void KnobLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
{
    const auto area = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (6.0f);
    const float r = std::min (area.getWidth(), area.getHeight()) * 0.5f;
    const auto c = area.getCentre();
    const float thick = std::max (4.0f, r * 0.14f);
    const float angle = start + pos * (end - start);
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0; // TONE: arc grows from the top
    const float from = bipolar ? (start + end) * 0.5f : start;

    juce::Path track;
    track.addCentredArc (c.x, c.y, r - thick * 0.5f, r - thick * 0.5f, 0.0f, start, end, true);
    g.setColour (th::mix (0.16f));
    g.strokePath (track, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path value;
    value.addCentredArc (c.x, c.y, r - thick * 0.5f, r - thick * 0.5f, 0.0f, std::min (from, angle), std::max (from, angle), true);
    g.setColour (s.isMouseOverOrDragging() ? kMeat.brighter (0.25f) : kMeat);
    g.strokePath (value, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Body + pointer.
    const float br = r - thick * 1.6f;
    g.setColour (th::mix (0.07f));
    g.fillEllipse (c.x - br, c.y - br, 2.0f * br, 2.0f * br);
    g.setColour (th::frame());
    g.drawEllipse (c.x - br, c.y - br, 2.0f * br, 2.0f * br, 1.0f);
    const juce::Point<float> tip (c.x + std::sin (angle) * br * 0.82f, c.y - std::cos (angle) * br * 0.82f);
    const juce::Point<float> base (c.x + std::sin (angle) * br * 0.25f, c.y - std::cos (angle) * br * 0.25f);
    g.setColour (th::text());
    g.drawLine ({ base, tip }, std::max (2.0f, r * 0.05f));
}

juce::Label* KnobLook::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (th::mono (13.0f));
    l->setJustificationType (juce::Justification::centred);
    return l;
}
} // namespace beef

BeefEditor::BeefEditor (BeefProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    using namespace beef;
    addKnob (ids::beef, "BEEF",
             "BEEF - the main knob. Pushes the sound into a warm (tube-style) saturator and a glue compressor, and lifts the lows. "
             "0 = clean. 50 = thick. 100 = smashed and dense. Level is kept roughly constant, so you hear character, not just volume.", true);
    addKnob (ids::sub, "SUB",
             "SUB - adds a sub-bass one octave BELOW the sound (like an analog octave pedal), following its loudness. "
             "Above ~55 % a second sub two octaves down fades in. Works best on kicks, bass and voices; hats get almost none.", true);
    addKnob (ids::growl, "GROWL",
             "GROWL - a vocoder: the sound 'talks' through a fat buzzing synth that plays one and two octaves below it. "
             "On vocals = heavy bassy robot / monster voice. On drums = gnarly tonal hits. 100 = almost only the vocoder.", true);
    addKnob (ids::tone, "TONE",
             "TONE - left = DARK (huge lows, soft top, vocoder formants shifted down = bigger monster). "
             "Right = BITE (mids pushed into the saturator, open top, formants up). Middle = balanced.", true);
    addKnob (ids::melt, "MELT",
             "MELT - the weird one. First half: a wavefolder (buzzy, metallic overtones that move with the dynamics). "
             "Second half adds a feedback comb tuned to the octave below the sound: it rings, glides with the pitch and melts.", true);
    addKnob (ids::mix, "MIX", "MIX - blend between the original (0) and the beefed sound (100). Try 40-70 % on drum buses.", false);
    addKnob (ids::out, "OUTPUT", "OUTPUT - final level trim in dB (after everything). A safety limiter keeps the output below -1 dBFS.", false);

    helpText = kIntro;
    addMouseListener (this, true); // so hovering a knob (a child) reaches mouseMove
    setSize (kW, kH);
    startTimerHz (30);
}

BeefEditor::~BeefEditor()
{
    removeMouseListener (this);
    for (auto& k : knobs)
        k->slider->setLookAndFeel (nullptr);
}

void BeefEditor::addKnob (const char* id, const char* title, const char* help, bool big)
{
    auto k = std::make_unique<Knob>();
    k->id = id;
    k->title = title;
    k->help = help;
    k->big = big;
    // HostSlider: right-click opens FL's menu for this parameter (automation clip, link to controller...).
    auto hs = std::make_unique<pvst::HostSlider> (juce::Slider::RotaryVerticalDrag, juce::Slider::TextBoxBelow);
    hs->setHostParam (proc.apvts.getParameter (id));
    k->slider = std::move (hs);
    k->slider->setLookAndFeel (&look);
    k->slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 20);
    k->slider->setMouseDragSensitivity (big ? 260 : 200);
    k->slider->setVelocityBasedMode (false);
    addAndMakeVisible (*k->slider);
    k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, *k->slider);
    // Double-click = default (set after the attachment, which sets up the range).
    if (auto* prm = proc.apvts.getParameter (id))
        k->slider->setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    // Readable values (set after the attachment, which installs the parameter's own "50.0" text).
    const juce::String kid = k->id;
    k->slider->textFromValueFunction = [kid] (double v)
    {
        if (kid == beef::ids::out)
            return (v > 0.05 ? "+" : "") + juce::String (v, 1) + " dB";
        if (kid == beef::ids::tone)
        {
            const int t = juce::roundToInt (v);
            return t < 0 ? "dark " + juce::String (-t) : (t > 0 ? "bite " + juce::String (t) : juce::String ("neutral"));
        }
        return juce::String (juce::roundToInt (v)) + " %";
    };
    k->slider->valueFromTextFunction = [] (const juce::String& t)
    {
        const double v = t.retainCharacters ("-0123456789.").getDoubleValue();
        return t.containsIgnoreCase ("dark") ? -std::abs (v) : v;
    };
    k->slider->updateText();
    knobs.push_back (std::move (k));
}

void BeefEditor::paint (juce::Graphics& g)
{
    g.fillAll (th::bg);

    // Header.
    g.setColour (kMeat);
    g.setFont (th::sans (40.0f, true).withExtraKerningFactor (0.12f));
    g.drawText ("BEEF", 24, 12, 200, 46, juce::Justification::centredLeft);
    g.setColour (th::dim());
    g.setFont (th::sans (14.0f));
    g.drawText ("sample beefer", 150, 26, 200, 24, juce::Justification::centredLeft);
    g.setFont (th::mono (12.0f));
    g.drawText (juce::String ("v") + beef::kVersion + th::dot() + "build " + PVST_BUILD_NUMBER + th::dot() + PVST_GIT_HASH
                    + th::dot() + juce::String (proc.oversamplingFactor()) + "x oversampling",
                kW - 470, 22, 446, 24, juce::Justification::centredRight);

    g.setColour (th::frame());
    g.drawHorizontalLine (66, 16.0f, (float) kW - 16.0f);

    // Knob titles.
    for (auto& k : knobs)
    {
        const auto b = k->slider->getBounds();
        g.setColour (th::text());
        g.setFont (th::sans (k->big ? 17.0f : 13.0f, true).withExtraKerningFactor (0.18f));
        g.drawText (k->title, b.getX(), b.getY() - (k->big ? 28 : 22), b.getWidth(), 22, juce::Justification::centred);
    }
    // TONE end labels.
    for (auto& k : knobs)
        if (k->id == beef::ids::tone)
        {
            const auto b = k->slider->getBounds();
            g.setColour (th::dim());
            g.setFont (th::sans (11.0f));
            g.drawText ("DARK", b.getX() - 4, b.getBottom() - 42, 40, 14, juce::Justification::centredLeft);
            g.drawText ("BITE", b.getRight() - 36, b.getBottom() - 42, 40, 14, juce::Justification::centredRight);
        }

    // Meters (right column, under MIX / OUTPUT): input, output, compressor squash.
    auto meter = [&g] (juce::Rectangle<int> r, const char* label, float v01, juce::Colour col)
    {
        g.setColour (th::dim());
        g.setFont (th::sans (10.5f).withExtraKerningFactor (0.15f));
        g.drawText (label, r.removeFromLeft (52), juce::Justification::centredLeft);
        g.setColour (th::boxFill());
        g.fillRect (r);
        g.setColour (th::frame());
        g.drawRect (r, 1);
        g.setColour (col);
        g.fillRect (r.reduced (2).withWidth ((int) std::round ((float) (r.getWidth() - 4) * juce::jlimit (0.0f, 1.0f, v01))));
    };
    auto toMeter = [] (float lin) { return juce::jmap (juce::Decibels::gainToDecibels (lin, -60.0f), -60.0f, 0.0f, 0.0f, 1.0f); };
    const int mx = kRightX + 4, my = 238;
    meter ({ mx, my, 176, 12 }, "IN", toMeter (shownIn), th::mix (0.6f));
    meter ({ mx, my + 18, 176, 12 }, "OUT", toMeter (shownOut), th::mix (0.85f));
    meter ({ mx, my + 36, 176, 12 }, "SQUASH", shownGr / 18.0f, kMeat);

    // Help line.
    auto help = juce::Rectangle<int> (16, kH - 58, kW - 32, 46);
    g.setColour (th::frame());
    g.drawRect (help, 1);
    g.setColour (th::text());
    g.setFont (th::sans (13.0f));
    g.drawFittedText (helpText, help.reduced (10, 4), juce::Justification::centredLeft, 2);
}

void BeefEditor::resized()
{
    // Five big knobs in a row, MIX + OUTPUT stacked on the right.
    const int bigW = 128, bigY = 104, bigH = 150, x0 = 20, gap = 4;
    int x = x0;
    int small = 0;
    for (auto& k : knobs)
    {
        if (k->big)
        {
            k->slider->setBounds (x, bigY, bigW, bigH);
            k->slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 20);
            x += bigW + gap;
        }
        else
        {
            k->slider->setBounds (kRightX + small * 92, 104, 88, 110);
            k->slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
            ++small;
        }
    }
}

void BeefEditor::timerCallback()
{
    shownIn = std::max (proc.meterIn.load(), shownIn * 0.85f);
    shownOut = std::max (proc.meterOut.load(), shownOut * 0.85f);
    shownGr = th::ease (shownGr, proc.meterGr.load(), 0.3f);
    repaint (kRightX, 230, 200, 60);
}

void BeefEditor::mouseMove (const juce::MouseEvent& e)
{
    juce::String wanted = kIntro;
    for (auto& k : knobs)
        if (e.eventComponent == k->slider.get() || k->slider->isParentOf (e.eventComponent))
            wanted = k->help;
    if (wanted != helpText)
    {
        helpText = wanted;
        repaint (0, kH - 60, kW, 60);
    }
}
