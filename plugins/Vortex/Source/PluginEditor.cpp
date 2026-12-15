#include "PluginEditor.h"
#include "ui/Theme.h"

namespace th = pvst::theme;

namespace
{
constexpr int kW = 960, kH = 680;
constexpr int kPanelX = 590; // knob panel
const juce::Colour kLeftRay { 0xff9fb4ff }, kRightRay { 0xffffb38a };
const juce::Colour kHoleCol[3] = { juce::Colour (0xffe8923a), juce::Colour (0xff5ec8e8), juce::Colour (0xffd86ef0) };
const juce::Colour kAccent { 0xffb9a6ff };
const char* kIntro = "Drag the white cross (the center) or a numbered black hole. Turn a hole's MASS up to hear it. "
                     "Wheel over a hole = mass. Double-click = reset. Hover anything for help.";
} // namespace

namespace vortex
{
// ============================================================================ FieldView
FieldView::FieldView (VortexProcessor& p) : proc (p) {}

juce::Point<float> FieldView::toScreen (float x, float y) const
{
    const auto b = getLocalBounds().toFloat();
    const float r = std::min (b.getWidth(), b.getHeight()) * 0.5f - 46.0f;
    return { b.getCentreX() + x * r, b.getCentreY() - y * r };
}

juce::Point<float> FieldView::toField (juce::Point<float> s) const
{
    const auto b = getLocalBounds().toFloat();
    const float r = std::min (b.getWidth(), b.getHeight()) * 0.5f - 46.0f;
    return { (s.x - b.getCentreX()) / r, (b.getCentreY() - s.y) / r };
}

int FieldView::hitTarget (juce::Point<float> s) const
{
    int best = -1;
    float bestD = 16.0f;
    for (int h = 0; h < kHoles; ++h)
    {
        const float d = s.getDistanceFrom (toScreen (proc.value (ids::hole (h, "x")), proc.value (ids::hole (h, "y"))));
        if (d < bestD) { bestD = d; best = h; }
    }
    const float dc = s.getDistanceFrom (toScreen (proc.value (ids::cx), proc.value (ids::cy)));
    if (dc < bestD) best = 3;
    return best;
}

void FieldView::setParam (const juce::String& id, float v)
{
    if (auto* p = proc.apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (v));
}

void FieldView::gesture (int t, bool begin)
{
    juce::StringArray idsToTouch;
    if (t == 3) idsToTouch = { ids::cx, ids::cy };
    else if (t >= 0) idsToTouch = { ids::hole (t, "x"), ids::hole (t, "y") };
    for (auto& id : idsToTouch)
        if (auto* p = proc.apvts.getParameter (id))
            begin ? p->beginChangeGesture() : p->endChangeGesture();
}

juce::String FieldView::helpFor (int t) const
{
    if (t == 3)
        return "CENTER - the point where nothing exists. Frequencies whose rim point is close to it get quieter "
               "(and get CRUSHed / DISSOLVEd if those knobs are up); frequencies far from it get louder. Drag it. "
               "Double-click = back to the middle.";
    if (t >= 0)
    {
        const float u = (float) Engine::uOfPoint (proc.value (ids::hole (t, "x")), proc.value (ids::hole (t, "y")));
        const float hz = (float) Engine::freqOfU (u);
        return "BLACK HOLE " + juce::String (t + 1) + " (pulls towards " + (hz < 1000 ? juce::String (juce::roundToInt (hz)) + " Hz"
                                                                                    : juce::String (hz / 1000.0f, 1) + " kHz")
               + "). Its angle = the frequency it pulls to. Near the rim it grabs nearby frequencies; deeper inside it grabs "
                 "the LOUD stuff of a wider range. Wheel = mass. Mass 100 % swallows into silence. Double-click = on / off.";
    }
    return kIntro;
}

void FieldView::mouseMove (const juce::MouseEvent& e)
{
    if (onHelp) onHelp (helpFor (hitTarget (e.position)));
}

void FieldView::mouseDown (const juce::MouseEvent& e)
{
    dragging = e.mods.isLeftButtonDown() ? hitTarget (e.position) : -1;
    gesture (dragging, true);
}

void FieldView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0)
        return;
    auto f = toField (e.position);
    const float r = std::hypot (f.x, f.y), maxR = dragging == 3 ? 0.97f : 1.0f;
    if (r > maxR) f *= maxR / r;
    if (dragging == 3) { setParam (ids::cx, f.x); setParam (ids::cy, f.y); }
    else { setParam (ids::hole (dragging, "x"), f.x); setParam (ids::hole (dragging, "y"), f.y); }
    if (onHelp) onHelp (helpFor (dragging));
}

void FieldView::mouseUp (const juce::MouseEvent&)
{
    gesture (dragging, false);
    dragging = -1;
}

void FieldView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! e.mods.isLeftButtonDown())
        return;
    const int t = hitTarget (e.position);
    if (t == 3)
    {
        gesture (3, true);
        setParam (ids::cx, 0.0f);
        setParam (ids::cy, 0.0f);
        gesture (3, false);
    }
    else if (t >= 0)
    {
        const auto id = ids::hole (t, "mass");
        setParam (id, proc.value (id) > 0.5f ? 0.0f : 50.0f);
    }
}

void FieldView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int t = hitTarget (e.position);
    if (t < 0 || t > 2)
        return;
    const auto id = ids::hole (t, "mass");
    setParam (id, juce::jlimit (0.0f, 100.0f, proc.value (id) + (w.deltaY > 0 ? 4.0f : -4.0f)));
}

void FieldView::tick()
{
    auto& eng = proc.getEngine();
    for (size_t c = 0; c < 2; ++c)
        for (size_t b = 0; b < (size_t) Engine::kBands; ++b)
            rays[c][b] = std::max (eng.display[c][b].load(), rays[c][b] * 0.88f);
    animPhase += 1.0 / 30.0;
    repaint();
}

void FieldView::paint (juce::Graphics& g)
{
    constexpr float pi = juce::MathConstants<float>::pi;
    const auto mid = toScreen (0, 0);
    const float R = toScreen (1, 0).x - mid.x;
    const float cx = proc.value (ids::cx), cy = proc.value (ids::cy);
    const auto C = toScreen (cx, cy);

    // Whirlpool arms (behind everything): faint spirals around the center turning at SPEED.
    const float whirl = proc.value (ids::whirl) / 100.0f;
    if (whirl > 0.001f)
    {
        const float speed = proc.value (ids::speed);
        const float rot = (float) (animPhase * speed * juce::MathConstants<double>::twoPi);
        g.setColour (kAccent.withAlpha (0.10f + 0.25f * whirl));
        for (int arm = 0; arm < 4; ++arm)
        {
            juce::Path p;
            for (int i = 0; i <= 40; ++i)
            {
                const float t = (float) i / 40.0f;
                const float a = rot + (float) arm * pi * 0.5f + t * 2.6f * (speed >= 0 ? 1.0f : -1.0f);
                const auto pt = juce::Point<float> (C.x + std::cos (a) * t * R * 0.9f, C.y - std::sin (a) * t * R * 0.9f);
                i == 0 ? p.startNewSubPath (pt) : p.lineTo (pt);
            }
            g.strokePath (p, juce::PathStrokeType (1.5f));
        }
    }

    // Rays: from each band's rim point towards the center; length = output level of that band.
    const bool stereo = proc.numActiveChannels() > 1;
    for (int c = 0; c < (stereo ? 2 : 1); ++c)
    {
        const auto col = c == 0 ? kLeftRay : kRightRay;
        for (int b = 0; b < Engine::kBands; ++b)
        {
            const float len = rays[(size_t) c][(size_t) b];
            if (len < 0.01f)
                continue;
            const float a = (float) Engine::angleOf (c, (b + 0.5) / Engine::kBands);
            const auto rim = toScreen (std::cos (a), std::sin (a));
            const auto tip = rim + (C - rim) * len;
            g.setColour (col.withAlpha (0.25f + 0.6f * len));
            g.drawLine ({ rim, tip }, 1.6f);
        }
    }

    // Rim + frequency ticks (top = left channel, bottom = right channel).
    g.setColour (th::mix (0.75f));
    g.drawEllipse (mid.x - R, mid.y - R, 2 * R, 2 * R, 3.0f);
    g.setFont (th::mono (11.0f));
    const float marks[] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
    for (int c = 0; c < 2; ++c)
        for (float hz : marks)
        {
            const float a = (float) Engine::angleOf (c, Engine::uOfFreq (hz));
            const float ca = std::cos (a), sa = std::sin (a);
            const auto p0 = toScreen (ca * 0.97f, sa * 0.97f), p1 = toScreen (ca * 1.05f, sa * 1.05f);
            g.setColour (th::mix (0.75f));
            g.drawLine ({ p0, p1 }, 2.0f);
            if (hz <= 20 || hz >= 20000)
                continue; // the end labels are drawn once below
            const auto lp = toScreen (ca * 1.16f, sa * 1.16f);
            g.setColour (th::dim());
            g.drawText (hz >= 1000 ? juce::String ((int) (hz / 1000)) + "k" : juce::String ((int) hz),
                        juce::Rectangle<float> (lp.x - 20, lp.y - 7, 40, 14), juce::Justification::centred);
        }
    g.setColour (th::text());
    g.setFont (th::sans (13.0f, true));
    g.drawText ("20 Hz", juce::Rectangle<float> (mid.x - R - 48, mid.y - 8, 40, 16), juce::Justification::centredRight);
    g.drawText ("20 kHz", juce::Rectangle<float> (mid.x + R + 8, mid.y - 8, 50, 16), juce::Justification::centredLeft);
    g.setFont (th::sans (12.0f, true));
    g.setColour (kLeftRay);
    g.drawText ("TOP HALF = LEFT", 4, 2, 200, 16, juce::Justification::centredLeft);
    g.setColour (kRightRay);
    g.drawText ("BOTTOM HALF = RIGHT", 4, getHeight() - 18, 200, 16, juce::Justification::centredLeft);

    // Black holes: faint reach circle, dark core sized by mass, spin marks.
    for (int h = 0; h < kHoles; ++h)
    {
        const float m = proc.value (ids::hole (h, "mass")) / 100.0f;
        const float spin = proc.value (ids::hole (h, "spin"));
        const auto P = toScreen (proc.value (ids::hole (h, "x")), proc.value (ids::hole (h, "y")));
        const auto col = kHoleCol[h];
        if (m > 0.001f)
        {
            const float reach = (0.08f + 0.45f * m) * R;
            g.setColour (col.withAlpha (0.12f));
            g.fillEllipse (P.x - reach, P.y - reach, 2 * reach, 2 * reach);
            g.setColour (col.withAlpha (0.35f));
            g.drawEllipse (P.x - reach, P.y - reach, 2 * reach, 2 * reach, 1.0f);
        }
        const float core = 7.0f + 9.0f * m;
        g.setColour (juce::Colours::black);
        g.fillEllipse (P.x - core, P.y - core, 2 * core, 2 * core);
        g.setColour (m > 0.001f ? col : col.withAlpha (0.4f));
        g.drawEllipse (P.x - core, P.y - core, 2 * core, 2 * core, m > 0.001f ? 2.5f : 1.2f);
        if (spin > 0.001f && m > 0.001f)
        {
            const float a0 = (float) std::fmod (animPhase * spin * juce::MathConstants<double>::twoPi, juce::MathConstants<double>::twoPi);
            juce::Path arc;
            arc.addCentredArc (P.x, P.y, core + 5, core + 5, 0.0f, a0, a0 + 1.6f, true);
            arc.addCentredArc (P.x, P.y, core + 5, core + 5, 0.0f, a0 + pi, a0 + pi + 1.6f, true);
            g.strokePath (arc, juce::PathStrokeType (2.0f));
        }
        g.setColour (col);
        g.setFont (th::sans (12.0f, true));
        g.drawText (juce::String (h + 1), juce::Rectangle<float> (P.x - 8, P.y - 7, 16, 14), juce::Justification::centred);
    }

    // The center ("where nothing exists").
    g.setColour (juce::Colours::white);
    g.drawLine (C.x - 10, C.y, C.x + 10, C.y, 2.0f);
    g.drawLine (C.x, C.y - 10, C.x, C.y + 10, 2.0f);
    g.drawEllipse (C.x - 5, C.y - 5, 10, 10, 1.5f);
}

// ============================================================================ KnobLook
KnobLook::KnobLook()
{
    setColour (juce::Slider::textBoxTextColourId, th::text());
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
}

void KnobLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
{
    const auto area = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.0f);
    const float r = std::min (area.getWidth(), area.getHeight()) * 0.5f;
    const auto c = area.getCentre();
    const float thick = std::max (3.0f, r * 0.14f);
    const float angle = start + pos * (end - start);
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float from = bipolar ? (start + end) * 0.5f : start;
    const auto col = s.getProperties().contains ("col") ? juce::Colour ((juce::uint32) (juce::int64) s.getProperties()["col"]) : kAccent;

    juce::Path track, value;
    track.addCentredArc (c.x, c.y, r - thick * 0.5f, r - thick * 0.5f, 0.0f, start, end, true);
    g.setColour (th::mix (0.16f));
    g.strokePath (track, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    value.addCentredArc (c.x, c.y, r - thick * 0.5f, r - thick * 0.5f, 0.0f, std::min (from, angle), std::max (from, angle), true);
    g.setColour (s.isMouseOverOrDragging() ? col.brighter (0.25f) : col);
    g.strokePath (value, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const juce::Point<float> tip (c.x + std::sin (angle) * r * 0.6f, c.y - std::cos (angle) * r * 0.6f);
    g.setColour (th::text());
    g.drawLine ({ c, tip }, 2.0f);
}
} // namespace vortex

// ============================================================================ Editor
VortexEditor::VortexEditor (VortexProcessor& p) : AudioProcessorEditor (p), proc (p), field (p)
{
    using namespace vortex;
    addAndMakeVisible (field);
    field.onHelp = [this] (const juce::String& t) { setHelp (t); };

    addKnob (ids::crush, "CRUSH",
             "CRUSH - distorts the frequencies whose rim point is CLOSE to the center: flattens their level, steps it in "
             "dB stairs (glitchy) and adds 2nd/3rd harmonics. With the center in the middle it acts a little on everything; "
             "drag the center towards a frequency to crush that region hard.");
    addKnob (ids::dissolve, "DISSOLVE",
             "DISSOLVE - scrambles the phase of frequencies close to the center: tones turn into breathy noise / smear. "
             "Drag the center towards the bass to dissolve the bass, towards the top to dissolve the air.");
    addKnob (ids::mix, "MIX", "MIX - 0 = dry, 100 = only Vortex.");
    addKnob (ids::whirl, "WHIRL",
             "WHIRL - the whirlpool. Every frequency starts turning around the circle; the LOUD ones (rays reaching the center) "
             "turn fastest. Turning past 9 or 3 o'clock carries a sound into the other channel. Below 100 % the swirl springs "
             "back (a wobble); at 100 % it never comes back = full tornado / jumble.");
    addKnob (ids::speed, "SPEED",
             "SPEED - how fast the whirlpool turns, in turns per second. Minus = the other way round. Does nothing while WHIRL is 0.");
    addKnob (ids::out, "OUTPUT", "OUTPUT - final level in dB.");
    for (int h = 0; h < kHoles; ++h)
        addKnob (ids::hole (h, "mass"), "MASS " + juce::String (h + 1),
                 "MASS of black hole " + juce::String (h + 1) + " - pull strength AND size of its reach. Low = gentle bend of nearby "
                 "frequencies towards it. High = a wide range collapses into its frequency. 100 % = everything it reaches is "
                 "swallowed into silence (the void).");
    for (int h = 0; h < kHoles; ++h)
        addKnob (ids::hole (h, "spin"), "SPIN " + juce::String (h + 1),
                 "SPIN of black hole " + juce::String (h + 1) + " - the frequencies it holds orbit around it (wobble up and down "
                 "in pitch) this many times per second. 0 = still.");
    for (int h = 0; h < kHoles; ++h)
        for (auto& k : knobs)
            if (k->id == ids::hole (h, "mass") || k->id == ids::hole (h, "spin"))
                k->slider->getProperties().set ("col", (juce::int64) kHoleCol[h].getARGB());

    helpText = kIntro;
    setSize (kW, kH);
    startTimerHz (30);
}

VortexEditor::~VortexEditor()
{
    for (auto& k : knobs)
        k->slider->setLookAndFeel (nullptr);
}

void VortexEditor::addKnob (const juce::String& id, const juce::String& title, const juce::String& help)
{
    auto k = std::make_unique<Knob>();
    k->id = id;
    k->title = title;
    k->help = help;
    k->slider = std::make_unique<juce::Slider> (juce::Slider::RotaryVerticalDrag, juce::Slider::TextBoxBelow);
    k->slider->setLookAndFeel (&look);
    k->slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 18);
    k->slider->setMouseDragSensitivity (220);
    addAndMakeVisible (*k->slider);
    k->slider->addMouseListener (this, true);
    k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, *k->slider);
    if (auto* prm = proc.apvts.getParameter (id))
        k->slider->setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    const juce::String kid = id;
    k->slider->textFromValueFunction = [kid] (double v)
    {
        if (kid == vortex::ids::out)
            return (v > 0.05 ? "+" : "") + juce::String (v, 1) + " dB";
        if (kid == vortex::ids::speed)
            return juce::String (v, 2) + " turns/s";
        if (kid.endsWith ("spin"))
            return juce::String (v, 2) + " Hz";
        return juce::String (juce::roundToInt (v)) + " %";
    };
    k->slider->valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("-0123456789.").getDoubleValue(); };
    k->slider->updateText();
    knobs.push_back (std::move (k));
}

void VortexEditor::setHelp (const juce::String& t)
{
    if (t != helpText)
    {
        helpText = t;
        repaint (0, kH - 64, kW, 64);
    }
}

void VortexEditor::paint (juce::Graphics& g)
{
    g.fillAll (th::bg);
    g.setColour (kAccent);
    g.setFont (th::sans (36.0f, true).withExtraKerningFactor (0.12f));
    g.drawText ("VORTEX", 22, 10, 240, 44, juce::Justification::centredLeft);
    g.setColour (th::dim());
    g.setFont (th::sans (14.0f));
    g.drawText ("circular frequency field", 210, 22, 240, 24, juce::Justification::centredLeft);
    g.setFont (th::mono (12.0f));
    g.drawText (juce::String ("v") + vortex::kVersion + th::dot() + "build " + PVST_BUILD_NUMBER + th::dot() + PVST_GIT_HASH,
                kW - 420, 20, 400, 24, juce::Justification::centredRight);
    g.setColour (th::frame());
    g.drawHorizontalLine (62, 16.0f, (float) kW - 16.0f);

    // Knob section titles + knob names.
    g.setColour (th::dim());
    g.setFont (th::sans (11.5f).withExtraKerningFactor (0.22f));
    g.drawText ("CENTER  +  MIX", kPanelX, 74, 300, 16, juce::Justification::centredLeft);
    g.drawText ("WHIRLPOOL  +  OUTPUT", kPanelX, 214, 300, 16, juce::Justification::centredLeft);
    g.drawText ("BLACK HOLES", kPanelX, 354, 300, 16, juce::Justification::centredLeft);
    for (auto& k : knobs)
    {
        const auto b = k->slider->getBounds();
        g.setColour (th::text());
        g.setFont (th::sans (12.5f, true).withExtraKerningFactor (0.12f));
        g.drawText (k->title, b.getX(), b.getY() - 18, b.getWidth(), 16, juce::Justification::centred);
    }

    auto help = juce::Rectangle<int> (16, kH - 60, kW - 32, 48);
    g.setColour (th::frame());
    g.drawRect (help, 1);
    g.setColour (th::text());
    g.setFont (th::sans (13.0f));
    g.drawFittedText (helpText, help.reduced (10, 4), juce::Justification::centredLeft, 2);
}

void VortexEditor::resized()
{
    field.setBounds (10, 66, 570, kH - 66 - 66);
    // 3 columns x 4 rows: CRUSH DISSOLVE MIX / WHIRL SPEED OUTPUT / MASS 1-3 / SPIN 1-3.
    const int colW = 118, rowH = 126, knobH = 96;
    const int rowY[4] = { 114, 254, 394, 518 };
    const int smallH = 84;
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const int row = (int) i / 3, col = (int) i % 3;
        const int h = row == 3 ? smallH : knobH;
        knobs[i]->slider->setBounds (kPanelX + col * colW, rowY[row], colW - 8, h);
    }
    juce::ignoreUnused (rowH);
}

void VortexEditor::timerCallback() { field.tick(); }

void VortexEditor::mouseMove (const juce::MouseEvent& e)
{
    juce::String wanted = kIntro;
    for (auto& k : knobs)
        if (e.eventComponent == k->slider.get() || k->slider->isParentOf (e.eventComponent))
            wanted = k->help;
    setHelp (wanted);
}
