#include "PluginEditor.h"
#include "GLWindowCheck.h"
#include "ui/HostMenu.h"
#include "ui/Theme.h"

using namespace maya;
namespace theme = pvst::theme;

namespace
{
const juce::Colour kAccent { 0xffff2a3c };   // Maya's one accent: blood red (user's dark-red techno direction)
constexpr int kPanelW = 430;
constexpr int kHeaderH = 34;
constexpr int kRailW = 244;

// ---- Mouse wheel: scrolling the page must never grab a knob or a menu under the moving mouse. --------
// (User 2026-12-17: "scrolling up n down can stop because the scroll starts to mess with knobs".)
// Knobs never take the wheel. The few things that do (mod targets, rings, route chips, listener
// windows) only take it when the mouse has rested on them for a moment and the page hasn't just
// been scrolled; otherwise the wheel goes on to the page.
struct WheelGate
{
    static double& lastPageScroll() { static double t = 0.0; return t; }
    static double now() { return juce::Time::getMillisecondCounterHiRes(); }
    static void pageScrolled() { lastPageScroll() = now(); }
    /// `enteredMs`: when the mouse entered the control.
    static bool allows (double enteredMs) { return now() - enteredMs > 350.0 && now() - lastPageScroll() > 450.0; }
};

/// A viewport that tells the gate when the page scrolls.
class PageViewport : public juce::Viewport
{
public:
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        WheelGate::pageScrolled();
        Viewport::mouseWheelMove (e, w);
    }
};

/// A combo box that steps with the wheel only when the gate allows it.
class GatedCombo : public juce::ComboBox
{
public:
    GatedCombo() { setScrollWheelEnabled (true); }
    void mouseEnter (const juce::MouseEvent& e) override { entered = WheelGate::now(); ComboBox::mouseEnter (e); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (WheelGate::allows (entered)) ComboBox::mouseWheelMove (e, w);
        else Component::mouseWheelMove (e, w);   // on to the page
    }

private:
    double entered = 0.0;
};

// ---- Look and feel: ArtHar-dark knobs, the modulated value as a red dot on the ring. ---------------
class MayaLnf : public juce::LookAndFeel_V4
{
public:
    MayaLnf()
    {
        setColour (juce::ComboBox::backgroundColourId, theme::boxFill());
        setColour (juce::ComboBox::outlineColourId, theme::frame());
        setColour (juce::ComboBox::textColourId, theme::text());
        setColour (juce::ComboBox::arrowColourId, theme::dim());
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff141414));
        setColour (juce::PopupMenu::textColourId, theme::text());
        setColour (juce::PopupMenu::highlightedBackgroundColourId, kAccent.withAlpha (0.35f));
        setColour (juce::PopupMenu::headerTextColourId, theme::dim());
        setColour (juce::TextButton::buttonColourId, theme::boxFill());
        setColour (juce::TextButton::buttonOnColourId, theme::selected());
        setColour (juce::TextButton::textColourOffId, theme::dim());
        setColour (juce::TextButton::textColourOnId, theme::text());
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff1a1a1a));
        setColour (juce::TooltipWindow::textColourId, theme::text());
        setColour (juce::TooltipWindow::outlineColourId, theme::frame());
        setColour (juce::Slider::trackColourId, theme::text());
        setColour (juce::Slider::backgroundColourId, theme::frame());
        setColour (juce::Slider::thumbColourId, theme::text());
        setColour (juce::ScrollBar::thumbColourId, theme::frame());
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override
    {
        const auto b = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (3.0f);
        const float r = std::min (b.getWidth(), b.getHeight()) * 0.5f;
        const auto c = b.getCentre();
        juce::Path track;
        track.addCentredArc (c.x, c.y, r - 2, r - 2, 0.0f, a0, a1, true);
        g.setColour (theme::frame());
        g.strokePath (track, juce::PathStrokeType (2.0f));
        // Bipolar knobs fill from the middle.
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
        const float from = bipolar ? (a0 + a1) * 0.5f : a0;
        const float to = a0 + pos * (a1 - a0);
        juce::Path val;
        val.addCentredArc (c.x, c.y, r - 2, r - 2, 0.0f, std::min (from, to), std::max (from, to), true);
        g.setColour (theme::text());
        g.strokePath (val, juce::PathStrokeType (2.4f));
        const juce::Point<float> tip (c.x + (r - 7) * std::sin (to), c.y - (r - 7) * std::cos (to));
        g.drawLine ({ c, tip }, 1.6f);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return theme::sans (12.5f); }
    juce::Font getPopupMenuFont() override { return theme::sans (13.5f); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return theme::sans (11.5f).withExtraKerningFactor (0.12f); }
};


// ---- A knob with caption and value. Modulation lives ON the knob (like Serum / Vital):
//   * drop a source (dragged from the side panel) on it = route that source here;
//   * a coloured arc per routed source, in the source's colour, shows how far it can push the knob;
//     drag that outer ring up / down = change the amount (of the last-touched route);
//   * right-click = menu: every route with its amount, remove, invert;
//   * the white dot on the ring = where the music has pushed the knob right now.
juce::String sourceName (MayaProcessor& p, int src)
{
    if (src >= S_L1 && src <= S_L4)
    {
        const auto n = MayaProcessor::sourceDisplayName (p.listenerSource (src - S_L1));
        return "Listener " + juce::String (src - S_L1 + 1) + " (" + n + ")";
    }
    return sourceChoices()[src];
}

juce::String shortTargetName (int t)
{
    int l, i;
    if (decodeTarget (t, l, i))
        return "L" + juce::String (l + 1) + " " + juce::String (layerDef (i).label);
    return juce::String (globalDef (i).label);
}

juce::String percent (float a) { return (a >= 0 ? "+" : "") + juce::String (juce::roundToInt (a * 100.0f)) + " %"; }

class Knob : public juce::Component, public juce::DragAndDropTarget
{
public:
    Knob (MayaEditor& e, const juce::String& paramId, const juce::String& caption, const juce::String& tip, int target)
        : ed (e), label (caption), targetIndex (target), slider (*this)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setTooltip (target >= 0 ? tip + "\n\nDrag a listener (side panel) onto this knob to let the music move it. "
                                              "Then drag the coloured outer ring to set how much. Right-click = its routes."
                                        : tip);
        slider.setMouseDragSensitivity (180);
        slider.setScrollWheelEnabled (false);   // the wheel scrolls the page (see WheelGate)
        addAndMakeVisible (slider);
        att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (e.proc.apvts, paramId, slider);
        if (auto* p = e.proc.apvts.getParameter (paramId))
            slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
        param = e.proc.apvts.getParameter (paramId);
    }

    void resized() override
    {
        auto b = getLocalBounds();
        b.removeFromBottom (28);
        const int side = std::min (b.getWidth(), b.getHeight()) - 10;   // room for the modulation rings
        slider.setBounds (b.withSizeKeepingCentre (side, side).translated (0, 3));
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds();
        auto text = b.removeFromBottom (28);
        g.setColour (theme::text());
        g.setFont (theme::sans (10.5f).withExtraKerningFactor (0.1f));
        g.drawText (label, text.removeFromTop (13), juce::Justification::centred);
        g.setColour (theme::dim());
        g.setFont (theme::mono (10.5f));
        g.drawText (param != nullptr ? param->getCurrentValueAsText() : juce::String(), text, juce::Justification::centred);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        if (targetIndex < 0)
            return;
        const auto rp = slider.getRotaryParameters();
        const auto sb = slider.getBounds().toFloat().reduced (3.0f);
        const float r = std::min (sb.getWidth(), sb.getHeight()) * 0.5f - 2.0f;
        const auto c = sb.getCentre();
        auto angle = [&] (float v) { return rp.startAngleRadians + juce::jlimit (0.0f, 1.0f, v) * (rp.endAngleRadians - rp.startAngleRadians); };
        const float base = param != nullptr ? param->getValue() : 0.0f;

        if (dragHover >= 0)
        {
            g.setColour (sourceColour (dragHover).withAlpha (0.9f));
            g.drawEllipse (juce::Rectangle<float> (2 * (r + 6.0f), 2 * (r + 6.0f)).withCentre (c), 2.0f);
        }
        // One arc per route: from the knob's value to value + amount (what the source can add at full).
        const auto mods = ed.proc.modulationsOf (targetIndex);
        float ringR = r + 4.0f;
        for (int s : mods)
        {
            const float amt = ed.proc.slotAmount (s);
            juce::Path arc;
            const float a0 = angle (base), a1 = angle (base + amt);
            arc.addCentredArc (c.x, c.y, ringR, ringR, 0.0f, std::min (a0, a1), std::max (a0, a1) + 0.001f, true);
            const bool active = s == activeSlot;
            g.setColour (sourceColour (ed.proc.slotSource (s)).withAlpha (active || mods.size() == 1 ? 1.0f : 0.65f));
            g.strokePath (arc, juce::PathStrokeType (active ? 3.0f : 2.2f));
            ringR += 3.2f;
        }
        // Live value (after the music) as a white dot on the knob's own ring.
        if (! mods.empty() && ed.view.fps() > 0.0f)
        {
            const float v = ed.view.displayed (targetIndex);
            const float a = angle (v);
            g.setColour (juce::Colours::white);
            g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ c.x + (r - 2.0f) * std::sin (a), c.y - (r - 2.0f) * std::cos (a) }));
        }
    }

    void refresh() { if (targetIndex >= 0) repaint(); }

    // ---- The outer ring (only when routed): drag = amount of the active route. ----
    bool inRing (juce::Point<int> p) const
    {
        if (targetIndex < 0 || ed.proc.modulationsOf (targetIndex).empty())
            return false;
        const auto sb = slider.getBounds().toFloat();
        const float r = std::min (sb.getWidth(), sb.getHeight()) * 0.5f;
        const float d = p.toFloat().getDistanceFrom (sb.getCentre());
        return d > r * 0.72f && d < r + 16.0f;
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { showMenu(); return; }
        ringDrag = inRing (e.getPosition()) ? pickActive() : -1;
        if (ringDrag >= 0) startAmount = ed.proc.slotAmount (ringDrag);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (ringDrag < 0) return;
        const float fine = e.mods.isShiftDown() ? 0.2f : 1.0f;
        ed.proc.setModulationAmount (ringDrag, startAmount - (float) e.getDistanceFromDragStartY() / 150.0f * fine);
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { ringDrag = -1; }
    void mouseEnter (const juce::MouseEvent&) override { entered = WheelGate::now(); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (inRing (e.getPosition()) && WheelGate::allows (entered))
            if (const int s = pickActive(); s >= 0)
            {
                ed.proc.setModulationAmount (s, ed.proc.slotAmount (s) + (w.deltaY > 0 ? 0.02f : -0.02f));
                repaint();
                return;
            }
        Component::mouseWheelMove (e, w);
    }

    // Right-click: Maya's own routing items, then the host's items for this parameter (FL: "Create
    // automation clip", "Link to controller..."), so nothing needs "Multilink to controllers" any more.
    void showMenu()
    {
        juce::Component::SafePointer<Knob> safe (this);
        if (targetIndex < 0) { pvst::showParamMenu (*this, param); return; }
        juce::PopupMenu m;
        m.addSectionHeader (label + ": what moves it");
        const auto mods = ed.proc.modulationsOf (targetIndex);
        if (mods.empty())
            m.addItem (-1, "Nothing yet: drag a listener from the side panel onto this knob", false);
        for (int s : mods)
        {
            juce::PopupMenu sub;
            sub.addItem (1000 + s, "Make it the one the ring edits", true, s == activeSlot);
            sub.addItem (2000 + s, "Invert (" + percent (-ed.proc.slotAmount (s)) + ")");
            sub.addItem (3000 + s, "Remove");
            m.addSubMenu (sourceName (ed.proc, ed.proc.slotSource (s)) + "   " + percent (ed.proc.slotAmount (s)), sub);
        }
        m.addSeparator();
        juce::PopupMenu add;
        for (int src = S_L1; src < S_Count; ++src)
            add.addItem (4000 + src, sourceName (ed.proc, src));
        m.addSubMenu ("Add a source", add);
        pvst::showParamMenu (*this, param, std::move (m), [safe] (int r)
        {
            if (safe == nullptr || r <= 0) return;
            auto& k = *safe;
            if (r >= 4000) k.route (r - 4000);
            else if (r >= 3000) k.ed.proc.removeModulation (r - 3000);
            else if (r >= 2000) k.ed.proc.setModulationAmount (r - 2000, -k.ed.proc.slotAmount (r - 2000));
            else if (r >= 1000) k.activeSlot = r - 1000;
            k.repaint();
        });
    }

    // ---- Drop target for sources dragged from the side panel ("src:<n>"). ----
    static int sourceFromDrag (const SourceDetails& d)
    {
        const auto s = d.description.toString();
        return s.startsWith ("src:") ? s.substring (4).getIntValue() : -1;
    }
    bool isInterestedInDragSource (const SourceDetails& d) override { return targetIndex >= 0 && sourceFromDrag (d) > S_Off; }
    void itemDragEnter (const SourceDetails& d) override { dragHover = sourceFromDrag (d); repaint(); }
    void itemDragExit (const SourceDetails&) override { dragHover = -1; repaint(); }
    void itemDropped (const SourceDetails& d) override
    {
        dragHover = -1;
        route (sourceFromDrag (d));
    }

    void route (int src)
    {
        // Start at +30 % (or -30 % when the knob is already near its top, so the music can be seen).
        const float base = param != nullptr ? param->getValue() : 0.0f;
        const int s = ed.proc.addModulation (src, targetIndex, base > 0.75f ? -0.3f : 0.3f);
        if (s < 0)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Maya",
                                                    "All " + juce::String (kSlots) + " modulation slots are in use. Remove one (right-click a knob, "
                                                    "or the AUDIO tab) and try again.");
        else
            activeSlot = s;
        repaint();
    }

    int target() const { return targetIndex; }

private:
    struct KSlider : juce::Slider
    {
        explicit KSlider (Knob& k) : owner (k) {}
        // The ring around the knob belongs to the Knob (amount drag), the middle to the slider.
        bool hitTest (int x, int y) override { return ! owner.inRing (juce::Point<int> (x, y) + getPosition()) && Slider::hitTest (x, y); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { owner.showMenu(); return; }
            Slider::mouseDown (e);
        }
        Knob& owner;
    };

    int pickActive()
    {
        const auto mods = ed.proc.modulationsOf (targetIndex);
        if (mods.empty()) return -1;
        if (std::find (mods.begin(), mods.end(), activeSlot) == mods.end())
            activeSlot = mods.front();
        return activeSlot;
    }

    MayaEditor& ed;
    juce::String label;
    int targetIndex;
    KSlider slider;
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    int dragHover = -1, ringDrag = -1, activeSlot = -1;
    float startAmount = 0.0f;
    double entered = 0.0;
};

// ---- A choice (combo box) with a caption. ---------------------------------------------------------
class Choice : public juce::Component
{
public:
    Choice (MayaEditor& e, const juce::String& paramId, const juce::String& caption, const juce::String& tip)
        : label (caption)
    {
        if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (e.proc.apvts.getParameter (paramId)))
            box.addItemList (p->choices, 1);
        box.setTooltip (tip);
        addAndMakeVisible (box);
        att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (e.proc.apvts, paramId, box);
        box.setHostParam (e.proc.apvts.getParameter (paramId));
    }
    void resized() override
    {
        auto b = getLocalBounds().reduced (3, 0);
        b.removeFromBottom (16);
        box.setBounds (b.removeFromBottom (24));
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::text());
        g.setFont (theme::sans (10.5f).withExtraKerningFactor (0.1f));
        g.drawText (label, getLocalBounds().removeFromBottom (15), juce::Justification::centred);
    }
    pvst::HostComboBox box;   // right-click = the host's automation menu

private:
    juce::String label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

// ---- Section title. ---------------------------------------------------------------------------------
class Header : public juce::Component
{
public:
    explicit Header (juce::String t, juce::String sub = {}) : title (std::move (t)), subtitle (std::move (sub)) {}
    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().reduced (6, 0);
        g.setColour (theme::frame());
        g.drawHorizontalLine (b.getBottom() - 2, (float) b.getX(), (float) b.getRight());
        theme::drawSectionTitle (g, title, b.removeFromLeft (180));
        g.setColour (theme::dim());
        g.setFont (theme::sans (11.0f));
        g.drawText (subtitle, b, juce::Justification::centredRight);
    }

private:
    juce::String title, subtitle;
};

// ---- A page: items flow into 4 columns; headers and wide items take a full row. -------------------
class Page : public juce::Component
{
public:
    void addHeader (const juce::String& t, const juce::String& sub = {}) { add (new Header (t, sub), 0, 26); }
    void addCell (juce::Component* c) { add (c, 1, 0); }
    void addWide (juce::Component* c, int height) { add (c, 0, height); }
    void newRow() { items.push_back ({ nullptr, -1, 0 }); }

    std::vector<Knob*> knobs;
    Knob* knob (MayaEditor& e, const juce::String& id, const ContDef& d, int target)
    {
        auto* k = new Knob (e, id, d.label, d.help, target);
        knobs.push_back (k);
        addCell (k);
        return k;
    }

    /// Lays the items out for `width` and returns the height needed.
    int layout (int width)
    {
        const int cols = 4, cellW = (width - 8) / cols, cellH = 82;
        int x = 0, y = 6;
        for (auto& it : items)
        {
            if (it.cells == -1) { if (x > 0) { x = 0; y += cellH; } continue; }
            if (it.cells == 0)
            {
                if (x > 0) { x = 0; y += cellH; }
                if (it.comp) it.comp->setBounds (4, y, width - 8, it.height);
                y += it.height + 2;
                continue;
            }
            it.comp->setBounds (4 + x * cellW, y, cellW, cellH);
            if (++x == cols) { x = 0; y += cellH; }
        }
        if (x > 0) y += cellH;
        return y + 10;
    }

private:
    struct Item { juce::Component* comp; int cells; int height; };
    void add (juce::Component* c, int cells, int height)
    {
        owned.add (c);
        addAndMakeVisible (c);
        items.push_back ({ c, cells, height });
    }
    std::vector<Item> items;
    juce::OwnedArray<juce::Component> owned;
};

// ---- One image slot of a layer: thumbnail, click = select (menu on a second click), drop a file = load.
const char* kImageExt = "png;jpg;jpeg;gif;bmp";
const char* kVideoExt = "mp4;mov;m4v;wmv;avi;mkv;webm;mpg;mpeg";

class ImageStrip;

class ImageSlot : public juce::Component, public juce::FileDragAndDropTarget, public juce::SettableTooltipClient
{
public:
    ImageSlot (MayaEditor& e, ImageStrip& st, int l, int s);

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (3.0f);
        g.setColour (juce::Colours::black);
        g.fillRect (b);
        const auto info = ed.proc.media.info (layer, slot);
        auto pic = b.reduced (2.0f).withTrimmedBottom (14.0f);
        if (info.processed != nullptr && info.processed->thumbnail.isValid())
            g.drawImage (info.processed->thumbnail, pic, juce::RectanglePlacement::centred);
        g.setFont (theme::sans (11.0f));
        if (info.decoding)
        {
            g.setColour (theme::dim());
            g.drawText ("decoding...", pic.withTrimmedBottom (14.0f), juce::Justification::centred);
            auto bar = pic.removeFromBottom (6.0f).reduced (6.0f, 0.0f);
            g.setColour (theme::frame());
            g.fillRect (bar);
            g.setColour (kAccent);
            g.fillRect (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, info.progress)));
        }
        else if (info.error.isNotEmpty())
        {
            g.setColour (kAccent);
            g.drawFittedText (info.error, pic.toNearestInt().reduced (4), juce::Justification::centred, 3);
        }
        else if (info.kind == SlotInfo::Empty)
        {
            g.setColour (theme::dim());
            g.drawText ("empty", pic, juce::Justification::centred);
        }
        if (info.kind == SlotInfo::Video)
        {
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.fillRect (pic.getX(), pic.getY(), 34.0f, 13.0f);
            g.setColour (theme::text());
            g.setFont (theme::sans (9.5f, true));
            g.drawText ("VIDEO", juce::Rectangle<float> (pic.getX(), pic.getY(), 34.0f, 13.0f), juce::Justification::centred);
        }
        if (! info.adjust.isDefault())
        {
            g.setColour (kAccent);
            g.fillEllipse (pic.getRight() - 8.0f, pic.getY() + 3.0f, 5.0f, 5.0f);
        }
        // How much this slot is showing right now (IMAGE knob position), and the selection (ADJUST).
        const float v = imageParam->load();
        const float weight = std::max (0.0f, 1.0f - std::abs (v - (float) slot));
        g.setColour (weight > 0.0f ? kAccent.withAlpha (0.35f + 0.65f * weight) : theme::frame());
        g.drawRect (b, weight > 0.0f ? 2.0f : 1.0f);
        if (isSelected())
        {
            g.setColour (theme::text());
            g.drawRect (b.reduced (-2.0f).withTrimmedBottom (-1.0f), 1.0f);
        }
        g.setColour (dragOver ? kAccent : isSelected() ? theme::text() : theme::dim());
        g.setFont (theme::sans (10.0f));
        g.drawText (juce::String (slot + 1) + "  " + info.name, b.removeFromBottom (14.0f).reduced (3.0f, 0.0f),
                    juce::Justification::centredLeft, true);
    }

    void mouseUp (const juce::MouseEvent& e) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        return files.size() > 0 && (juce::File (files[0]).hasFileExtension (kImageExt) || juce::File (files[0]).hasFileExtension (kVideoExt));
    }
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override
    {
        dragOver = false;
        load (juce::File (files[0]));
    }

private:
    bool isSelected() const;
    void showMenu()
    {
        juce::PopupMenu m, builtins;
        m.addItem (1, "Load image file...");
        m.addItem (3, "Load video file...");
        const auto names = builtinNames();
        for (int i = 0; i < names.size(); ++i)
            builtins.addItem (100 + i, names[i]);
        m.addSubMenu ("Built-in", builtins);
        m.addSeparator();
        m.addItem (2, "Empty (dots scatter into nothing)");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this] (int r)
        {
            if (r == 1) choose (false);
            else if (r == 3) choose (true);
            else if (r == 2) ed.proc.media.clear (layer, slot);
            else if (r >= 100) ed.proc.media.setStill (layer, slot, cachedBuiltin (r - 100));
        });
    }
    void choose (bool video)
    {
        const juce::String ext = video ? kVideoExt : kImageExt;
        chooser = std::make_unique<juce::FileChooser> (video ? "Pick a video" : "Pick an image", juce::File(), "*." + ext.replace (";", ";*."));
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) load (fc.getResult()); });
    }
    void load (const juce::File& f)
    {
        if (f.hasFileExtension (kVideoExt))
            ed.proc.media.loadVideo (layer, slot, f);
        else if (auto img = stillFromFile (f))
            ed.proc.media.setStill (layer, slot, img);
        repaint();
    }

    MayaEditor& ed;
    ImageStrip& strip;
    int layer, slot;
    std::atomic<float>* imageParam;
    bool dragOver = false;
    std::unique_ptr<juce::FileChooser> chooser;
};

// ---- ADJUST: the selected slot's conversion settings (not host parameters: they belong to the picture).
class AdjustKnob : public juce::Component
{
public:
    AdjustKnob (const juce::String& caption, const juce::String& tip, double lo, double hi, double def, std::function<juce::String (double)> fmt)
        : label (caption), format (std::move (fmt))
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setRange (lo, hi, 0.0);
        slider.setDoubleClickReturnValue (true, def);
        slider.setTooltip (tip);
        slider.setMouseDragSensitivity (180);
        slider.setScrollWheelEnabled (false);
        if (lo < 0.0 && hi > 0.0) slider.getProperties().set ("bipolar", true);
        addAndMakeVisible (slider);
    }
    void resized() override
    {
        auto b = getLocalBounds();
        b.removeFromBottom (28);
        const int side = std::min (b.getWidth(), b.getHeight());
        slider.setBounds (b.withSizeKeepingCentre (side, side));
    }
    void paint (juce::Graphics& g) override
    {
        auto text = getLocalBounds().removeFromBottom (28);
        g.setColour (theme::text());
        g.setFont (theme::sans (10.5f).withExtraKerningFactor (0.1f));
        g.drawText (label, text.removeFromTop (13), juce::Justification::centred);
        g.setColour (theme::dim());
        g.setFont (theme::mono (10.5f));
        g.drawText (format (slider.getValue()), text, juce::Justification::centred);
    }
    juce::Slider slider;

private:
    juce::String label;
    std::function<juce::String (double)> format;
};

class AdjustPanel : public juce::Component
{
public:
    AdjustPanel (MayaEditor& e, int l) : ed (e), layer (l)
    {
        auto pct = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + " %"; };
        auto num = [] (double v) { return juce::String (v, 2); };
        auto stops = [] (double v) { return (v > 0 ? "+" : "") + juce::String (v, 1) + " st"; };
        add (exposure = new AdjustKnob ("EXPOSURE", "Brightness before the dots are placed (stops). Brighter = more dots, higher relief.", -3, 3, 0, stops));
        add (contrast = new AdjustKnob ("CONTRAST", "Contrast around mid grey: up = darks darker, brights brighter.", 0, 3, 1, num));
        add (black = new AdjustKnob ("BLACK", "Everything this dark or darker becomes black (few dots, no relief). Up = a dark background disappears.", 0, 1, 0, pct));
        add (white = new AdjustKnob ("WHITE", "Everything this bright or brighter becomes full white.", 0, 1, 1, pct));
        add (mid = new AdjustKnob ("MIDTONES", "Brighter (right) or darker (left) middle tones.", -1, 1, 0, pct));
        add (saturation = new AdjustKnob ("SATURATION", "Colour strength (0 = grey).", 0, 2, 1, pct));
        add (edges = new AdjustKnob ("CONTOURS", "Where the dots go: left = only by brightness (filled shapes), right = mostly on edges (line drawing).", 0, 2, 1, pct));
        add (fade = new AdjustKnob ("BORDER", "Dissolves the picture's square edge, in the SHAPE chosen on the left: the bigger, the more of the edge "
                                               "is gone. Hides the frame of square pictures and videos.", 0, 1, 0, pct));
        add (rough = new AdjustKnob ("ROUGH", "How irregular a Torn, Smoke or Dust border is.", 0, 1, 0.5, pct));
        borderBox.addItemList (borderChoices(), 1);
        borderBox.setTooltip ("Shape of the BORDER: Oval, Soft square, Circle, Torn (ragged paper edge), Smoke (wisps), "
                              "Dust (the edge breaks into scattered grains).");
        addAndMakeVisible (borderBox);
        keyBox.addItemList (keyChoices(), 1);
        keyBox.setTooltip ("Background removal: Dark = dark parts vanish, Light = bright parts vanish, "
                           "Background colour = everything like the colour along the picture's border vanishes (green screen, white wall, sky).");
        addAndMakeVisible (keyBox);
        add (keyAmount = new AdjustKnob ("KEY AMOUNT", "How much counts as background (KEY must be on).", 0, 1, 0.25, pct));
        add (keySoft = new AdjustKnob ("KEY SOFT", "Soft or hard edge between kept and removed parts.", 0, 1, 0.15, pct));
        invert.setButtonText ("INVERT");
        invert.setClickingTogglesState (true);
        invert.setTooltip ("Negative: dark becomes bright (dots move to the dark parts).");
        addAndMakeVisible (invert);
        rotateButton.setButtonText ("ROTATE 90");
        rotateButton.setTooltip ("Turns the picture exactly a quarter turn clockwise (click again for 180, 270, back to 0). "
                                 "For pictures or videos that load sideways or upside down.");
        rotateButton.onClick = [this] { rotation = (rotation + 1) % 4; push(); };
        addAndMakeVisible (rotateButton);
        flipH.setButtonText ("FLIP <>");
        flipH.setClickingTogglesState (true);
        flipH.setTooltip ("Mirrors the picture left-right.");
        addAndMakeVisible (flipH);
        flipV.setButtonText ("FLIP UP/DN");
        flipV.setClickingTogglesState (true);
        flipV.setTooltip ("Mirrors the picture upside down.");
        addAndMakeVisible (flipV);
        reset.setButtonText ("RESET");
        reset.setTooltip ("All conversion settings of this picture back to default.");
        addAndMakeVisible (reset);
        for (auto* k : knobs)
            k->slider.onValueChange = [this] { push(); };
        keyBox.onChange = [this] { push(); };
        borderBox.onChange = [this] { push(); };
        invert.onClick = [this] { push(); };
        flipH.onClick = [this] { push(); };
        flipV.onClick = [this] { push(); };
        reset.onClick = [this] { ed.proc.media.setAdjust (layer, selected, {}); pull(); };
    }

    void select (int slot) { selected = slot; pull(); }
    int selectedSlot() const { return selected; }

    /// Called ~30x / s: follows changes from elsewhere (loading a project) and refreshes the preview.
    void refresh()
    {
        const int v = ed.proc.media.version();
        if (v != seenVersion) { seenVersion = v; pull(); }
    }

    void resized() override
    {
        auto b = getLocalBounds();
        b.removeFromTop (18);
        preview = b.removeFromTop (116).reduced (6, 2);
        const int cw = b.getWidth() / 4, ch = 82;
        auto cell = [&] (int idx) { return juce::Rectangle<int> (b.getX() + (idx % 4) * cw, b.getY() + (idx / 4) * ch, cw, ch); };
        // Rows: tone | tone + contours + invert/reset | key | border.
        int idx = 0;
        for (auto* k : { exposure, contrast, black, white, mid, saturation, edges })
            k->setBounds (cell (idx++));
        auto last = cell (idx++).reduced (6, 10);
        invert.setBounds (last.removeFromTop (last.getHeight() / 2).reduced (0, 3));
        reset.setBounds (last.reduced (0, 3));
        keyBox.setBounds (cell (idx++).reduced (3, 0).withTrimmedBottom (16).removeFromBottom (24));
        keyAmount->setBounds (cell (idx++));
        keySoft->setBounds (cell (idx++));
        {
            auto r = cell (idx++).reduced (6, 10);
            rotateButton.setBounds (r.removeFromTop (r.getHeight() / 2).reduced (0, 3));
            rotationLabelArea = r;
        }
        borderBox.setBounds (cell (idx++).reduced (3, 0).withTrimmedBottom (16).removeFromBottom (24));
        fade->setBounds (cell (idx++));
        rough->setBounds (cell (idx++));
        {
            auto r = cell (idx++).reduced (6, 10);
            flipH.setBounds (r.removeFromTop (r.getHeight() / 2).reduced (0, 3));
            flipV.setBounds (r.reduced (0, 3));
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto info = ed.proc.media.info (layer, selected);
        g.setColour (theme::text());
        g.setFont (theme::sans (11.5f).withExtraKerningFactor (0.22f));
        g.drawText ("ADJUST IMAGE " + juce::String (selected + 1), getLocalBounds().removeFromTop (18).reduced (6, 0), juce::Justification::centredLeft);
        g.setColour (theme::dim());
        g.setFont (theme::sans (11.0f));
        juce::String what;
        if (info.kind == SlotInfo::Video)
            what = "video  " + juce::String (info.frames) + " frames  " + juce::String (info.fps, 1) + " fps  " + juce::String (info.width) + "x" + juce::String (info.height);
        else if (info.kind == SlotInfo::Still)
            what = "image  " + juce::String (info.width) + "x" + juce::String (info.height);
        else
            what = "empty slot";
        g.drawText (what, getLocalBounds().removeFromTop (18).reduced (6, 0), juce::Justification::centredRight);
        // Preview: the converted picture (transparent = removed = checkerboard).
        g.setColour (juce::Colours::black);
        g.fillRect (preview);
        if (info.processed != nullptr)
        {
            if (info.processed.get() != lastPreviewSource)
            {
                lastPreviewSource = info.processed.get();
                previewImage = makePreview (*info.processed);
            }
            g.drawImage (previewImage, preview.toFloat(), juce::RectanglePlacement::centred);
        }
        g.setColour (theme::frame());
        g.drawRect (preview);
        g.setColour (theme::text());
        g.setFont (theme::sans (10.5f).withExtraKerningFactor (0.1f));
        g.drawText ("KEY", keyBox.getBounds().translated (0, 26).withHeight (14), juce::Justification::centred);
        g.drawText ("SHAPE", borderBox.getBounds().translated (0, 26).withHeight (14), juce::Justification::centred);
        g.setColour (theme::dim());
        g.setFont (theme::mono (10.5f));
        g.drawText (juce::String (rotation * 90) + juce::String::fromUTF8 ("\xc2\xb0"), rotationLabelArea, juce::Justification::centred);
    }

private:
    void add (AdjustKnob* k) { knobs.add (k); addAndMakeVisible (k); }

    void push()
    {
        if (pulling) return;
        Adjust a;
        a.exposure = (float) exposure->slider.getValue();
        a.contrast = (float) contrast->slider.getValue();
        a.black = (float) black->slider.getValue();
        a.white = (float) white->slider.getValue();
        a.mid = (float) mid->slider.getValue();
        a.saturation = (float) saturation->slider.getValue();
        a.edges = (float) edges->slider.getValue();
        a.fade = (float) fade->slider.getValue();
        a.shape = std::max (0, borderBox.getSelectedId() - 1);
        a.rough = (float) rough->slider.getValue();
        a.key = std::max (0, keyBox.getSelectedId() - 1);
        a.keyAmount = (float) keyAmount->slider.getValue();
        a.keySoft = (float) keySoft->slider.getValue();
        a.invert = invert.getToggleState();
        a.rotate = rotation;
        a.flipH = flipH.getToggleState();
        a.flipV = flipV.getToggleState();
        ed.proc.media.setAdjust (layer, selected, a);
        repaint();
        for (auto* k : knobs) k->repaint();
    }

    void pull()
    {
        const auto a = ed.proc.media.getAdjust (layer, selected);
        const juce::ScopedValueSetter<bool> svs (pulling, true);
        exposure->slider.setValue (a.exposure, juce::dontSendNotification);
        contrast->slider.setValue (a.contrast, juce::dontSendNotification);
        black->slider.setValue (a.black, juce::dontSendNotification);
        white->slider.setValue (a.white, juce::dontSendNotification);
        mid->slider.setValue (a.mid, juce::dontSendNotification);
        saturation->slider.setValue (a.saturation, juce::dontSendNotification);
        edges->slider.setValue (a.edges, juce::dontSendNotification);
        fade->slider.setValue (a.fade, juce::dontSendNotification);
        borderBox.setSelectedId (a.shape + 1, juce::dontSendNotification);
        rough->slider.setValue (a.rough, juce::dontSendNotification);
        keyBox.setSelectedId (a.key + 1, juce::dontSendNotification);
        keyAmount->slider.setValue (a.keyAmount, juce::dontSendNotification);
        keySoft->slider.setValue (a.keySoft, juce::dontSendNotification);
        invert.setToggleState (a.invert, juce::dontSendNotification);
        rotation = a.rotate;
        flipH.setToggleState (a.flipH, juce::dontSendNotification);
        flipV.setToggleState (a.flipV, juce::dontSendNotification);
        for (auto* k : knobs) k->repaint();
        repaint();
    }

    static juce::Image makePreview (const ImageData& d)
    {
        juce::Image img (juce::Image::RGB, d.width, d.height, false);
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < d.height; ++y)
            for (int x = 0; x < d.width; ++x)
            {
                const auto* p = &d.rgba[((size_t) y * (size_t) d.width + (size_t) x) * 4];
                const float a = p[3] / 255.0f, bg = ((x / 8 + y / 8) & 1) ? 0.2f : 0.1f;
                bd.setPixelColour (x, y, juce::Colour::fromFloatRGBA (p[0] / 255.0f * a + bg * (1 - a), p[1] / 255.0f * a + bg * (1 - a),
                                                                      p[2] / 255.0f * a + bg * (1 - a), 1.0f));
            }
        return img;
    }

    MayaEditor& ed;
    int layer, selected = 0, seenVersion = -1;
    bool pulling = false;
    juce::OwnedArray<AdjustKnob> knobs;
    AdjustKnob* exposure, * contrast, * black, * white, * mid, * saturation, * edges, * fade, * rough, * keyAmount, * keySoft;
    juce::ComboBox keyBox, borderBox;
    juce::TextButton invert, reset, rotateButton, flipH, flipV;
    int rotation = 0;
    juce::Rectangle<int> rotationLabelArea;
    juce::Rectangle<int> preview;
    juce::Image previewImage;
    const ImageData* lastPreviewSource = nullptr;
};

class ImageStrip : public juce::Component
{
public:
    ImageStrip (MayaEditor& e, int layer, AdjustPanel& p) : panel (p)
    {
        for (int s = 0; s < kImages; ++s)
            addAndMakeVisible (slots.add (new ImageSlot (e, *this, layer, s)));
    }
    void resized() override
    {
        auto b = getLocalBounds();
        const int w = b.getWidth() / kImages;
        for (auto* s : slots)
            s->setBounds (b.removeFromLeft (w));
    }
    void refresh()
    {
        for (auto* s : slots) s->repaint();
        panel.refresh();
        panel.repaint();
    }
    void select (int s) { panel.select (s); for (auto* sl : slots) sl->repaint(); }
    int selected() const { return panel.selectedSlot(); }
    juce::OwnedArray<ImageSlot> slots;

private:
    AdjustPanel& panel;
};

ImageSlot::ImageSlot (MayaEditor& e, ImageStrip& st, int l, int s) : ed (e), strip (st), layer (l), slot (s)
{
    setTooltip ("Image " + juce::String (s + 1) + ": click to select it (ADJUST below shows its conversion), click again for the menu: "
                "load a picture or a VIDEO, or a built-in one. Or drag an image / video file here. Transparent PNG cut-outs work best for figures.");
    imageParam = e.proc.apvts.getRawParameterValue (layerId (l, L_image));
}

bool ImageSlot::isSelected() const { return strip.selected() == slot; }

void ImageSlot::mouseUp (const juce::MouseEvent& e)
{
    const bool wasSelected = isSelected();
    strip.select (slot);
    if (wasSelected || e.mods.isPopupMenu() || ed.proc.media.info (layer, slot).kind == SlotInfo::Empty)
        showMenu();
}

// ---- Mood strip: the two palettes and the JOURNEY blend. -------------------------------------------
class MoodStrip : public juce::Component
{
public:
    explicit MoodStrip (MayaEditor& e) : ed (e)
    {
        a = e.proc.apvts.getRawParameterValue ("G_moodA");
        b = e.proc.apvts.getRawParameterValue ("G_moodB");
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().reduced (6, 4).toFloat();
        const auto& pa = moodPalette ((int) a->load());
        const auto& pb = moodPalette ((int) b->load());
        const float j = ed.view.displayed (G_journey);
        const int n = (int) r.getWidth();
        for (int x = 0; x < n; ++x)
        {
            const float t = (float) x / (float) std::max (1, n - 1) * 3.0f;
            const int i = std::min (2, (int) t);
            const float f = t - (float) i;
            float c[3];
            for (int k = 0; k < 3; ++k)
            {
                const float ca = pa.c[i][k] + (pa.c[i + 1][k] - pa.c[i][k]) * f;
                const float cb = pb.c[i][k] + (pb.c[i + 1][k] - pb.c[i][k]) * f;
                c[k] = ca + (cb - ca) * j;
            }
            g.setColour (juce::Colour::fromFloatRGBA (c[0], c[1], c[2], 1.0f));
            g.fillRect (r.getX() + (float) x, r.getY(), 1.0f, r.getHeight());
        }
        g.setColour (theme::frame());
        g.drawRect (r);
    }

private:
    MayaEditor& ed;
    std::atomic<float>* a, * b;
};

// ---- Listener scope: the spectrum this listener hears, its frequency window, and its output meter.
// Drag inside = move the window (left / right = frequency, up / down = width); wheel = width.
class ListenerScope : public juce::Component, public juce::SettableTooltipClient
{
public:
    ListenerScope (MayaEditor& e, int l) : ed (e), index (l)
    {
        freqP = e.proc.apvts.getParameter (listenerId (l, "freq"));
        widthP = e.proc.apvts.getParameter (listenerId (l, "width"));
        setTooltip ("What this listener hears (30 bands). The bright part is its window: drag left / right = which frequencies, "
                    "up / down = how wide; mouse wheel = width. The bar on the right = its output (what it sends to the knobs).");
    }
    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().reduced (0, 1);
        auto meter = b.removeFromRight (10);
        b.removeFromRight (4);
        g.setColour (juce::Colours::black);
        g.fillRect (b);
        const float bw = (float) b.getWidth() / (float) kBands;
        const float f = freqP->convertFrom0to1 (freqP->getValue()), w = widthP->convertFrom0to1 (widthP->getValue());
        auto xOf = [&] (float hz) { return (float) b.getX() + (std::log2 (hz / 25.0f) * 3.0f + 0.5f) * bw; };
        const float x0 = juce::jlimit ((float) b.getX(), (float) b.getRight(), xOf (f * std::pow (2.0f, -w * 0.5f)));
        const float x1 = juce::jlimit ((float) b.getX(), (float) b.getRight(), xOf (f * std::pow (2.0f, w * 0.5f)));
        const auto col = sourceColour (S_L1 + index);
        g.setColour (col.withAlpha (0.16f));
        g.fillRect (juce::Rectangle<float> (x0, (float) b.getY(), std::max (2.0f, x1 - x0), (float) b.getHeight()));
        for (int k = 0; k < kBands; ++k)
        {
            const float db = 10.0f * std::log10 (ed.proc.listenerBand (index, k) + 1e-10f);
            const float h = juce::jlimit (0.0f, 1.0f, (db + 70.0f) / 70.0f) * (float) b.getHeight();
            const float x = (float) b.getX() + (float) k * bw;
            const bool inWin = x + bw * 0.5f >= x0 && x + bw * 0.5f <= x1;
            g.setColour (inWin ? theme::text() : theme::dim().withAlpha (0.5f));
            g.fillRect (juce::Rectangle<float> (x + 0.5f, (float) b.getBottom() - h, std::max (1.0f, bw - 1.0f), h));
        }
        g.setColour (theme::frame());
        g.drawRect (b);
        const float v = ed.view.listenerValue (index);
        g.setColour (juce::Colours::black);
        g.fillRect (meter);
        g.setColour (col);
        g.fillRect (meter.withTop (meter.getBottom() - (int) std::lround (v * (float) meter.getHeight())));
        g.setColour (theme::frame());
        g.drawRect (meter);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        // Right-click: the host's menus for the window's two parameters (frequency, width).
        dragging = ! e.mods.isPopupMenu();
        if (! dragging)
        {
            pvst::showMultiParamMenu (*this, { { "Frequency", freqP }, { "Width", widthP } });
            return;
        }
        startF = freqP->getValue(); startW = widthP->getValue();
        freqP->beginChangeGesture(); widthP->beginChangeGesture();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging) return;
        const float span = (float) std::max (40, getWidth() - 14);
        // Frequency moves on a log scale: the whole width of the scope = 25 Hz .. 20 kHz.
        const float hz0 = freqP->convertFrom0to1 (startF);
        const float hz = hz0 * std::pow (2.0f, (float) e.getDistanceFromDragStartX() / span * 9.7f);
        freqP->setValueNotifyingHost (freqP->convertTo0to1 (juce::jlimit (20.0f, 18000.0f, hz)));
        widthP->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, startW - (float) e.getDistanceFromDragStartY() / 120.0f));
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging) { freqP->endChangeGesture(); widthP->endChangeGesture(); }
        dragging = false;
    }
    void mouseEnter (const juce::MouseEvent&) override { entered = WheelGate::now(); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (! WheelGate::allows (entered)) { Component::mouseWheelMove (e, w); return; }
        widthP->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, widthP->getValue() + (w.deltaY > 0 ? 0.04f : -0.04f)));
    }

private:
    MayaEditor& ed;
    int index;
    juce::RangedAudioParameter* freqP, * widthP;
    float startF = 0, startW = 0;
    double entered = 0.0;
    bool dragging = false;
};

// ---- A route chip in the side panel: "-> L2 SIZE  +25 %". Drag sideways / wheel = amount,
// click = show that knob's tab, right-click or double-click = remove.
class RouteChip : public juce::Component, public juce::SettableTooltipClient
{
public:
    RouteChip (MayaEditor& e, int s) : ed (e), slot (s)
    {
        setTooltip ("Drag left / right or scroll = how much. Click = show the knob. Double-click or right-click = remove.");
    }
    void paint (juce::Graphics& g) override
    {
        const int src = ed.proc.slotSource (slot), t = ed.proc.slotTarget (slot);
        if (src == S_Off || t < 0) return;
        const float amt = ed.proc.slotAmount (slot);
        auto b = getLocalBounds().toFloat().reduced (0.5f, 1.0f);
        g.setColour (theme::boxFill());
        g.fillRoundedRectangle (b, 3.0f);
        // Amount as a bar from the middle.
        const auto col = sourceColour (src);
        auto bar = b.reduced (2.0f).removeFromBottom (3.0f);
        const float mid = bar.getCentreX(), half = bar.getWidth() * 0.5f;
        g.setColour (col.withAlpha (0.85f));
        g.fillRect (juce::Rectangle<float> (std::min (mid, mid + amt * half), bar.getY(), std::abs (amt * half) + 1.0f, bar.getHeight()));
        g.setColour (theme::text());
        g.setFont (theme::sans (11.0f));
        auto tb = b.reduced (6.0f, 0.0f).withTrimmedBottom (3.0f);
        g.drawText (juce::String::fromUTF8 ("\xe2\x86\x92 ") + shortTargetName (t), tb, juce::Justification::centredLeft);
        g.setColour (theme::dim());
        g.setFont (theme::mono (10.5f));
        g.drawText (percent (amt), tb, juce::Justification::centredRight);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { ed.proc.removeModulation (slot); return; }
        start = ed.proc.slotAmount (slot);
        moved = false;
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (std::abs (e.getDistanceFromDragStartX()) > 2) moved = true;
        const float fine = e.mods.isShiftDown() ? 0.2f : 1.0f;
        ed.proc.setModulationAmount (slot, start + (float) e.getDistanceFromDragStartX() / 160.0f * fine);
        repaint();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! moved && ! e.mods.isPopupMenu() && e.getNumberOfClicks() == 1)
            ed.showTargetTab (ed.proc.slotTarget (slot));
    }
    void mouseDoubleClick (const juce::MouseEvent&) override { ed.proc.removeModulation (slot); }
    void mouseEnter (const juce::MouseEvent&) override { entered = WheelGate::now(); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (! WheelGate::allows (entered)) { Component::mouseWheelMove (e, w); return; }
        ed.proc.setModulationAmount (slot, ed.proc.slotAmount (slot) + (w.deltaY > 0 ? 0.02f : -0.02f));
        repaint();
    }

private:
    MayaEditor& ed;
    double entered = 0.0;

public:
    const int slot;

private:
    float start = 0;
    bool moved = false;
};

// ---- A source card in the side panel: a draggable handle (drop it on any knob), what it listens to,
// and the list of knobs it moves. Listeners 1-4 have their input + window; Slow wave / Drift don't.
class SourceCard : public juce::Component, public juce::SettableTooltipClient
{
public:
    SourceCard (MayaEditor& e, int source) : ed (e), src (source)
    {
        if (isListener())
        {
            const int a = src - S_L1;
            input.setTooltip ("Which audio this listener hears: this track, the sidechain, or a MAYA EAR on another track (by its name).");
            input.onClick = [this] { showInputMenu(); };
            addAndMakeVisible (input);
            scope = std::make_unique<ListenerScope> (e, a);
            addAndMakeVisible (*scope);
            for (int m = 0; m < 2; ++m)
            {
                auto& b = modeButtons[(size_t) m];
                b.setButtonText (m == 0 ? "LEVEL" : "HITS");
                b.setClickingTogglesState (false);
                b.setTooltip (m == 0 ? "LEVEL: follows the loudness (smooth: swells, bass lines)."
                                     : "HITS: only sudden jumps (kicks, snares, hats): a pulse per hit.");
                b.onClick = [this, m] { setParam (listenerId (src - S_L1, "mode"), (float) m); };
                b.setHostParam (e.proc.apvts.getParameter (listenerId (a, "mode")));
                addAndMakeVisible (b);
            }
            static const char* keys[] = { "range", "attack", "release" };
            static const char* shortNames[] = { "RNG", "ATK", "REL" };
            static const char* tips[] = { "RANGE: contrast. How many dB below the recent peak count as 0. Small = only the loudest moments move things.",
                                          "ATTACK: how fast it rises (ms).", "RELEASE: how fast it falls back (ms). HITS: how long one hit lasts." };
            for (int i = 0; i < 3; ++i)
            {
                auto& sl = mini[(size_t) i];
                sl.setSliderStyle (juce::Slider::LinearBar);
                sl.setScrollWheelEnabled (false);
                sl.setTextBoxStyle (juce::Slider::TextBoxLeft, true, 60, 20);   // LinearBar: the text sits on the bar
                sl.setTooltip (tips[i]);
                sl.setColour (juce::Slider::trackColourId, theme::frame());
                sl.setColour (juce::Slider::textBoxTextColourId, theme::text());
                sl.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
                addAndMakeVisible (sl);
                miniAtt[(size_t) i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (e.proc.apvts, listenerId (a, keys[i]), sl);
                sl.setHostParam (e.proc.apvts.getParameter (listenerId (a, keys[i])));
                if (auto* p = e.proc.apvts.getParameter (listenerId (a, keys[i])))
                {
                    sl.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
                    const juce::String nm (shortNames[i]);
                    sl.textFromValueFunction = [p, nm] (double v) { return nm + " " + p->getText (p->convertTo0to1 ((float) v), 12); };
                    sl.updateText();
                }
            }
            modeP = e.proc.apvts.getRawParameterValue (listenerId (a, "mode"));
        }
        setTooltip ("Drag the coloured handle onto any knob: the music moves that knob.");
    }

    bool isListener() const { return src >= S_L1 && src <= S_L4; }

    /// Height for the current routes.
    int wantedHeight() const
    {
        const int routes = (int) chips.size();
        return 26 + (isListener() ? 44 + 24 + 22 : 0) + std::max (1, routes) * 20 + 8;
    }

    /// Rebuilds the route chips if the routing changed. Returns true if the height changed.
    bool sync()
    {
        std::vector<int> want;
        for (int s = 0; s < kSlots; ++s)
            if (ed.proc.slotSource (s) == src && ed.proc.slotTarget (s) >= 0)
                want.push_back (s);
        std::vector<int> have;
        for (auto* c : chips) have.push_back (c->slot);
        if (want != have)
        {
            chips.clear();
            for (int s : want)
                addAndMakeVisible (chips.add (new RouteChip (ed, s)));
            resized();
            return true;
        }
        for (auto* c : chips) c->repaint();
        if (isListener())
        {
            const int m = juce::roundToInt (modeP->load());
            for (int i = 0; i < 2; ++i) modeButtons[(size_t) i].setToggleState (i == m, juce::dontSendNotification);
            input.setButtonText (MayaProcessor::sourceDisplayName (ed.proc.listenerSource (src - S_L1)));
            scope->repaint();
        }
        repaint (handleArea());
        return false;
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (6, 4);
        auto top = b.removeFromTop (22);
        top.removeFromLeft (26 + 84);
        if (isListener())
            input.setBounds (top);
        b.removeFromTop (4);
        if (isListener())
        {
            scope->setBounds (b.removeFromTop (40));
            b.removeFromTop (4);
            auto row = b.removeFromTop (20);
            modeButtons[0].setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (0, 0).withTrimmedRight (1));
            modeButtons[1].setBounds (row.withTrimmedLeft (1));
            b.removeFromTop (2);
            row = b.removeFromTop (20);
            const int mw = row.getWidth() / 3;
            for (auto& m : mini) m.setBounds (row.removeFromLeft (mw).reduced (1, 0));
            b.removeFromTop (4);
        }
        for (auto* c : chips)
            c->setBounds (b.removeFromTop (20));
    }

    void paint (juce::Graphics& g) override
    {
        const auto col = sourceColour (src);
        auto b = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (juce::Colour (0xff101010));
        g.fillRoundedRectangle (b, 4.0f);
        g.setColour (col.withAlpha (0.35f));
        g.drawRoundedRectangle (b, 4.0f, 1.0f);
        // Handle: a glowing dot (pulses with the source).
        auto h = handleArea().toFloat();
        const float v = ed.view.sourceValue (src);
        g.setColour (col.withAlpha (0.25f + 0.75f * v));
        g.fillEllipse (h.withSizeKeepingCentre (16.0f, 16.0f));
        g.setColour (col);
        g.drawEllipse (h.withSizeKeepingCentre (18.0f, 18.0f), 1.4f);
        g.setColour (theme::text());
        g.setFont (theme::sans (11.5f, true).withExtraKerningFactor (0.1f));
        const auto title = isListener() ? "LISTENER " + juce::String (src - S_L1 + 1) : sourceChoices()[src].toUpperCase();
        g.drawText (title, juce::Rectangle<int> (6 + 26, 4, 84, 22), juce::Justification::centredLeft);
        if (chips.isEmpty())
        {
            g.setColour (theme::dim());
            g.setFont (theme::sans (11.0f));
            auto r = getLocalBounds().reduced (8, 4).removeFromBottom (22);
            g.drawText (juce::String::fromUTF8 ("drag \xe2\x97\x8f onto a knob"), r, juce::Justification::centredLeft);
        }
        if (! isListener())
        {
            g.setColour (theme::dim());
            g.setFont (theme::sans (10.5f));
            g.drawText (src == S_Wave ? "slow sine, 12 s" : "random drift", juce::Rectangle<int> (6 + 26 + 84, 4, getWidth() - 120, 22), juce::Justification::centredRight);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override { dragging = handleArea().expanded (4).contains (e.getPosition()); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging || e.getDistanceFromDragStart() < 4) return;
        if (auto* c = juce::DragAndDropContainer::findParentDragContainerFor (this))
            if (! c->isDragAndDropActive())
            {
                juce::Image img (juce::Image::ARGB, 120, 24, true);
                {
                    juce::Graphics g (img);
                    g.setColour (sourceColour (src));
                    g.fillEllipse (2.0f, 4.0f, 16.0f, 16.0f);
                    g.setColour (juce::Colours::white);
                    g.setFont (theme::sans (12.0f, true));
                    g.drawText (isListener() ? "Listener " + juce::String (src - S_L1 + 1) : sourceChoices()[src], 22, 0, 98, 24, juce::Justification::centredLeft);
                }
                c->startDragging ("src:" + juce::String (src), this, juce::ScaledImage (img), true);
            }
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (handleArea().expanded (4).contains (e.getPosition()) ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }

private:
    juce::Rectangle<int> handleArea() const { return { 6, 4, 22, 22 }; }

    void setParam (const juce::String& id, float v)
    {
        if (auto* p = ed.proc.apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (v));
    }

    void showInputMenu()
    {
        const int a = src - S_L1;
        const auto cur = ed.proc.listenerSource (a);
        juce::PopupMenu m;
        m.addItem (1, "This track (what Maya sits on)", true, cur.isEmpty());
        m.addItem (2, "Sidechain input", true, cur == MayaProcessor::kSideInput);
        m.addSectionHeader ("MAYA EARS on other tracks");
        const auto ears = ed.proc.availableEars();
        bool curFound = cur.isEmpty() || cur == MayaProcessor::kSideInput;
        for (size_t i = 0; i < ears.size(); ++i)
        {
            m.addItem (100 + (int) i, ears[i].name + (ears[i].live ? "" : "   (silent)"), true, ears[i].name == cur);
            curFound = curFound || ears[i].name == cur;
        }
        if (ears.empty())
            m.addItem (-1, "none found: put MAYA EAR on a track", false);
        if (! curFound)
            m.addItem (3, cur + "   (not found now)", true, true);
        juce::Component::SafePointer<SourceCard> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&input), [safe, ears, a] (int r)
        {
            if (safe == nullptr || r <= 0 || r == 3) return;
            auto& c = *safe;
            if (r == 1) c.ed.proc.setListenerSource (a, {});
            else if (r == 2) c.ed.proc.setListenerSource (a, MayaProcessor::kSideInput);
            else if (r >= 100 && (size_t) (r - 100) < ears.size())
            {
                c.ed.proc.setListenerSource (a, ears[(size_t) (r - 100)].name);
                // An Ear's track is already just that sound: open the window to everything.
                c.setParam (listenerId (a, "freq"), 630.0f);
                c.setParam (listenerId (a, "width"), 10.0f);
            }
            c.sync();
        });
    }

    MayaEditor& ed;
    int src;
    juce::TextButton input;
    std::unique_ptr<ListenerScope> scope;
    std::array<pvst::HostTextButton, 2> modeButtons;   // right-click = host menu for the listener's MODE
    std::array<pvst::HostSlider, 3> mini;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 3> miniAtt;
    std::atomic<float>* modeP = nullptr;
    juce::OwnedArray<RouteChip> chips;
    bool dragging = false;
};

// ---- The side panel ("MODULATORS"): Ears found + auto-route, then one card per source. -------------
class ModRail : public juce::Component
{
public:
    explicit ModRail (MayaEditor& e) : ed (e)
    {
        for (int s = S_L1; s < S_Count; ++s)
            content.addAndMakeVisible (cards.add (new SourceCard (e, s)));
        auto_.setButtonText ("AUTO-ROUTE EARS");
        auto_.setTooltip ("One click: listeners 1-4 onto the Maya Ears found (by name: kick, bass, hats, snare, vocal...), each with "
                          "a starting routing for its role (kick pumps, bass brings light and dark, hats throw the front layer and "
                          "glitches on top). Replaces the listeners' current routes.");
        auto_.onClick = [this] { status = ed.proc.autoRouteEars(); sync (true); };
        content.addAndMakeVisible (auto_);
        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (true, false);
        viewport.setScrollBarThickness (6);
        addAndMakeVisible (viewport);
    }

    void sync (bool force = false)
    {
        bool changed = force;
        for (auto* c : cards) changed = c->sync() || changed;
        const auto ears = ed.proc.availableEars();
        juce::StringArray names;
        for (auto& e : ears) names.add (e.name);
        if (names != earNames) { earNames = names; changed = true; }
        if (changed) layoutContent();
        content.repaint (0, 0, content.getWidth(), 64);
    }

    void resized() override
    {
        viewport.setBounds (getLocalBounds().withTrimmedTop (kHeaderH));
        layoutContent();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff0b0b0b));
        g.setColour (theme::frame());
        g.drawVerticalLine (0, 0.0f, (float) getHeight());
        g.setColour (theme::text());
        g.setFont (theme::sans (12.5f, true).withExtraKerningFactor (0.3f));
        g.drawText ("MODULATORS", getLocalBounds().removeFromTop (kHeaderH).reduced (10, 0), juce::Justification::centredLeft);
    }

    void layoutContent()
    {
        const int w = std::max (100, viewport.getWidth() - 8);
        int y = 4;
        earsLine = { 6, y, w - 12, 30 };
        y += 32;
        auto_.setBounds (6, y, w - 12, 22);
        y += 26;
        statusArea = { 6, y, w - 12, status.isEmpty() ? 0 : 42 };
        y += statusArea.getHeight() + 4;
        for (auto* c : cards)
        {
            c->setBounds (2, y, w - 4, c->wantedHeight());
            y += c->getHeight() + 6;
        }
        content.setSize (w, y + 8);
        content.earsLine = earsLine;
        content.statusArea = statusArea;
        content.text = earNames.isEmpty() ? juce::String ("No MAYA EAR found yet. Put MAYA EAR on the tracks that should move the picture (kick, bass, hats...).")
                                          : "Ears: " + earNames.joinIntoString (juce::String::fromUTF8 (" \xc2\xb7 "));
        content.status = status;
        content.repaint();
    }

private:
    struct Content : juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            g.setColour (text.startsWith ("No ") ? theme::dim() : theme::text());
            g.setFont (theme::sans (11.0f));
            g.drawFittedText (text, earsLine, juce::Justification::centredLeft, 2, 1.0f);
            if (status.isNotEmpty())
            {
                g.setColour (theme::dim());
                g.drawFittedText (status, statusArea, juce::Justification::topLeft, 3, 1.0f);
            }
        }
        juce::Rectangle<int> earsLine, statusArea;
        juce::String text, status;
    };

    MayaEditor& ed;
    PageViewport viewport;
    Content content;
    juce::OwnedArray<SourceCard> cards;
    juce::TextButton auto_;
    juce::StringArray earNames;
    juce::String status;
    juce::Rectangle<int> earsLine, statusArea;
};

// ---- One modulation slot row (AUDIO tab): source, target, amount, live bar.
// Mouse wheel over SOURCE or TARGET = step through the choices: scroll through the targets and watch
// what each one does, live.
class ModRow : public juce::Component
{
public:
    ModRow (MayaEditor& e, int s) : ed (e), slot (s)
    {
        auto& ap = e.proc.apvts;
        src.addItemList (sourceChoices(), 1);
        src.setTooltip ("What moves it: a listener (audio), a slow wave (12 s) or a random drift. Mouse wheel = next / previous.");
        addAndMakeVisible (src);
        srcAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (ap, slotId (s, "src"), src);

        // Targets grouped in sub-menus (Look, Layer 1-3); item ids = choice index + 1.
        auto* menu = dst.getRootMenu();
        menu->addItem (1, "(none)");
        juce::PopupMenu look, layers[kLayers];
        for (int t = 0; t < kNumTargets; ++t)
        {
            const auto name = targetName (t).fromFirstOccurrenceOf (": ", false, false);
            int tl, ti;
            if (! decodeTarget (t, tl, ti)) look.addItem (t + 2, name);
            else layers[tl].addItem (t + 2, name);
        }
        menu->addSubMenu ("Look", look);
        for (int l = 0; l < kLayers; ++l)
            menu->addSubMenu ("Layer " + juce::String (l + 1), layers[l]);
        dst.setTooltip ("What it moves: any knob of LOOK or of a layer. Rest the mouse here a moment, then the wheel flips through every knob: watch each one live.");
        addAndMakeVisible (dst);
        dstAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (ap, slotId (s, "dst"), dst);

        amt.setSliderStyle (juce::Slider::LinearBar);
        amt.setScrollWheelEnabled (false);
        amt.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        amt.setDoubleClickReturnValue (true, 0.0);
        amt.setTooltip ("How much (-100 % .. +100 % of the target's whole range). Double-click = 0.");
        addAndMakeVisible (amt);
        amtAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (ap, slotId (s, "amt"), amt);
        src.setHostParam (ap.getParameter (slotId (s, "src")));
        dst.setHostParam (ap.getParameter (slotId (s, "dst")));
        amt.setHostParam (ap.getParameter (slotId (s, "amt")));
    }
    void resized() override
    {
        auto b = getLocalBounds().reduced (2, 2);
        b.removeFromLeft (18);
        src.setBounds (b.removeFromLeft (96));
        b.removeFromLeft (4);
        dst.setBounds (b.removeFromLeft (168));
        b.removeFromLeft (4);
        b.removeFromRight (8);
        amt.setBounds (b);
    }
    void paint (juce::Graphics& g) override
    {
        const int s = ed.proc.slotSource (slot);
        g.setColour (s > S_Off ? sourceColour (s) : theme::dim());
        g.setFont (theme::mono (10.5f));
        g.drawText (juce::String (slot + 1), getLocalBounds().removeFromLeft (18), juce::Justification::centred);
        const float v = s > 0 && s < S_Count ? ed.view.sourceValue (s) * ed.proc.slotAmount (slot) : 0.0f;
        auto bar = getLocalBounds().removeFromRight (6).reduced (0, 3);
        g.setColour (juce::Colours::black);
        g.fillRect (bar);
        const int h = (int) std::lround (std::abs (v) * (float) bar.getHeight());
        g.setColour (s > S_Off ? sourceColour (s) : kAccent);
        g.fillRect (bar.withTop (bar.getBottom() - h));
    }

private:
    MayaEditor& ed;
    int slot;
    pvst::WithHostMenu<GatedCombo> src, dst;   // right-click = host menu (automate a route's source / target)
    pvst::HostSlider amt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> srcAtt, dstAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> amtAtt;
};

class HelpText : public juce::Component
{
public:
    explicit HelpText (juce::String t) : text (std::move (t)) {}
    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::dim());
        g.setFont (theme::sans (11.5f));
        g.drawFittedText (text, getLocalBounds().reduced (6, 0), juce::Justification::topLeft, 6, 1.0f);
    }

private:
    juce::String text;
};

// ---- A button in a page cell (RESET POSITION, the VIDEO tab's toggles). ----------------------------
class ButtonCell : public juce::Component
{
public:
    ButtonCell (const juce::String& text, const juce::String& tip, bool toggle = false)
    {
        button.setButtonText (text);
        button.setTooltip (tip);
        button.setClickingTogglesState (toggle);
        if (toggle)   // on = red, so ON / OFF is obvious at a glance
            button.setColour (juce::TextButton::buttonOnColourId, kAccent.withMultipliedBrightness (0.7f));
        addAndMakeVisible (button);
    }
    void resized() override
    {
        auto b = getLocalBounds().reduced (6, 0);
        b.removeFromBottom (16);
        button.setBounds (b.removeFromBottom (28));
    }
    juce::TextButton button;
};

// ---- VIDEO tab: a setting of the export (kept in the project, not automatable: not a host parameter).
class ExportChoice : public juce::Component
{
public:
    ExportChoice (const juce::String& caption, const juce::StringArray& items, int selectedIndex, const juce::String& tip,
                  std::function<void (int)> changed)
        : label (caption), onPick (std::move (changed))
    {
        box.addItemList (items, 1);
        box.setSelectedItemIndex (selectedIndex, juce::dontSendNotification);
        box.setTooltip (tip);
        box.onChange = [this] { if (onPick) onPick (box.getSelectedItemIndex()); };
        addAndMakeVisible (box);
    }
    void resized() override
    {
        auto b = getLocalBounds().reduced (3, 0);
        b.removeFromBottom (16);
        box.setBounds (b.removeFromBottom (24));
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::text());
        g.setFont (theme::sans (10.5f).withExtraKerningFactor (0.1f));
        g.drawText (label, getLocalBounds().removeFromBottom (15), juce::Justification::centred);
    }
    juce::ComboBox box;

private:
    juce::String label;
    std::function<void (int)> onPick;
};

/// VIDEO tab: where the files go.
class ExportFolder : public juce::Component
{
public:
    explicit ExportFolder (MayaEditor& e) : ed (e)
    {
        choose.setButtonText ("CHOOSE...");
        choose.setTooltip ("Pick the folder the videos are saved in.");
        choose.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Folder for Maya's videos", ed.proc.exporter.getSettings().folderOrDefault());
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      const auto f = fc.getResult();
                                      if (f == juce::File()) return;
                                      auto s = ed.proc.exporter.getSettings();
                                      s.folder = f.getFullPathName();
                                      ed.proc.exporter.setSettings (s);
                                      repaint();
                                  });
        };
        addAndMakeVisible (choose);
        open.setButtonText ("OPEN");
        open.setTooltip ("Opens the folder in Explorer.");
        open.onClick = [this]
        {
            const auto f = ed.proc.exporter.getSettings().folderOrDefault();
            f.createDirectory();
            f.startAsProcess();
        };
        addAndMakeVisible (open);
    }
    void resized() override
    {
        auto b = getLocalBounds().reduced (6, 2);
        open.setBounds (b.removeFromRight (56));
        b.removeFromRight (4);
        choose.setBounds (b.removeFromRight (84));
    }
    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().reduced (6, 2).withTrimmedRight (150);
        g.setColour (theme::dim());
        g.setFont (theme::sans (10.5f));
        g.drawText ("SAVED IN", b.removeFromTop (12), juce::Justification::centredLeft);
        g.setColour (theme::text());
        g.setFont (theme::sans (12.0f));
        g.drawFittedText (ed.proc.exporter.getSettings().folderOrDefault().getFullPathName(), b, juce::Justification::centredLeft, 1, 0.7f);
    }

private:
    MayaEditor& ed;
    juce::TextButton choose, open;
    std::unique_ptr<juce::FileChooser> chooser;
};

/// VIDEO tab: REC ARM / STOP, what is happening, the last file.
class RecordPanel : public juce::Component, private juce::Timer
{
public:
    explicit RecordPanel (MayaEditor& e) : ed (e)
    {
        arm.setButtonText ("REC ARM");
        arm.setTooltip ("Get ready to record. Then press play in FL (records live) or export the song in FL "
                        "(File > Export: every frame rendered perfectly, keep Maya's window open).");
        arm.setColour (juce::TextButton::buttonOnColourId, kAccent);
        arm.onClick = [this] { ed.proc.exporter.arm(); refresh(); };
        addAndMakeVisible (arm);
        stop.setButtonText ("STOP");
        stop.setTooltip ("Disarm, or end the recording now (the file is saved). Stopping FL does the same.");
        stop.onClick = [this] { ed.proc.exporter.stop(); refresh(); };
        addAndMakeVisible (stop);
        show.setButtonText ("SHOW FILE");
        show.setTooltip ("Shows the last saved video in Explorer.");
        show.onClick = [this] { if (auto f = ed.proc.exporter.lastFile(); f.existsAsFile()) f.revealToUser(); };
        addAndMakeVisible (show);
        startTimerHz (8);
        refresh();
    }
    void resized() override
    {
        auto b = getLocalBounds().reduced (6, 4);
        auto row = b.removeFromTop (34);
        arm.setBounds (row.removeFromLeft (130));
        row.removeFromLeft (6);
        stop.setBounds (row.removeFromLeft (80));
        show.setBounds (row.removeFromRight (100));
        text = b.withTrimmedTop (6);
    }
    void paint (juce::Graphics& g) override
    {
        using S = maya::VideoExporter::State;
        const auto st = ed.proc.exporter.state();
        g.setColour (st == S::Recording ? kAccent : st == S::Armed ? kAccent.withAlpha (0.75f) : theme::text());
        g.setFont (theme::sans (12.5f, st == S::Recording));
        g.drawFittedText (status, text, juce::Justification::topLeft, 4, 1.0f);
    }

private:
    void timerCallback() override { refresh(); }
    void refresh()
    {
        using S = maya::VideoExporter::State;
        const auto st = ed.proc.exporter.state();
        arm.setToggleState (st == S::Armed || st == S::Recording, juce::dontSendNotification);
        arm.setEnabled (st == S::Idle);
        stop.setEnabled (st == S::Armed || st == S::Recording);
        show.setEnabled (st == S::Idle && ed.proc.exporter.lastFile().existsAsFile());
        const auto t = ed.proc.exporter.statusText();
        if (t != status) { status = t; repaint(); }
        // Blink while recording.
        if (st == S::Recording)
            arm.setColour (juce::TextButton::buttonOnColourId, (juce::Time::getMillisecondCounter() / 500) % 2 ? kAccent : kAccent.darker (0.6f));
    }

    MayaEditor& ed;
    juce::TextButton arm, stop, show;
    juce::Rectangle<int> text;
    juce::String status;
};

// ---- Page builders --------------------------------------------------------------------------------
Page* buildLayerPage (MayaEditor& e, int l)
{
    auto* p = new Page();
    auto K = [&] (int i) { p->knob (e, layerId (l, i), layerDef (i), targetIndex (l, i)); };
    p->addHeader ("Images", l == 0 ? "back layer" : l == 1 ? "middle layer" : "front layer");
    auto* adjust = new AdjustPanel (e, l);
    p->addWide (new ImageStrip (e, l, *adjust), 104);
    K (L_image); K (L_light);
    p->addCell (new Choice (e, layerChoiceId (l, "morph"), "MORPH", "How the dots travel when IMAGE changes: Fade (fade out / in), Fly (arcs through 3D), "
                                                                  "Crawl (a front sweeps over, dots crawl on wiggly paths), Swarm (through a swirling cloud), "
                                                                  "Melt (drips down, the new picture grows up), Burst (bursts out, implodes into the new one)."));
    K (L_morphTime);
    K (L_fly);
    K (L_vspeed);
    p->addCell (new Choice (e, layerChoiceId (l, "vclock"), "VID CLOCK", "Free = videos run on their own (loop). Song = they follow FL's song position: "
                                                                       "scrub the playlist and the video scrubs too, every render is the same."));
    p->addWide (adjust, 18 + 116 + 4 * 82 + 4);
    p->addHeader ("Draw");
    K (L_dots); K (L_lines); K (L_mesh); K (L_density);
    K (L_size);
    p->addCell (new Choice (e, layerChoiceId (l, "blend"), "BLEND", "Glow = light adds up (bright, psychedelic). Solid = this layer covers what is behind it."));
    p->addHeader ("Form");
    K (L_depth); K (L_cut); K (L_scale); K (L_z);
    K (L_x); K (L_y); K (L_tilt); K (L_turn);
    K (L_spin);
    {
        auto* r = new ButtonCell ("RESET POSITION", "Puts this layer back in the middle: X, Y, Z, SCALE, TILT, TURN and SPIN to their "
                                                    "defaults, and a SPIN-turned picture back upright (it glides there).");
        r->button.onClick = [&e, l] { e.proc.resetPosition (l); };
        p->addCell (r);
    }
    p->addHeader ("Motion");
    K (L_flow); K (L_liquid); K (L_swirl); K (L_wave);
    K (L_explode); K (L_dissolve); K (L_glitch); K (L_mirror);
    p->addCell (new Choice (e, layerChoiceId (l, "segments"), "SEGMENTS", "How many mirrored copies MIRROR makes (x2: each segment is a mirrored pair)."));
    p->addHeader ("Colour");
    K (L_color); K (L_hue);
    return p;
}

Page* buildLookPage (MayaEditor& e)
{
    auto* p = new Page();
    auto K = [&] (int i) { p->knob (e, globalId (i), globalDef (i), i); };
    p->addHeader ("Mood", "colours of every layer's COLOUR");
    p->addCell (new Choice (e, "G_moodA", "MOOD A", "Colour palette at JOURNEY 0."));
    p->addCell (new Choice (e, "G_moodB", "MOOD B", "Colour palette at JOURNEY 1."));
    K (G_journey);
    p->addWide (new MoodStrip (e), 26);
    p->addHeader ("Trails", "the picture's memory");
    K (G_trails); K (G_tunnel); K (G_twist); K (G_melt);
    K (G_rainbow);
    p->addHeader ("Camera");
    K (G_zoom); K (G_orbit); K (G_camTilt); K (G_shake);
    K (G_speed);
    p->addHeader ("Lens");
    K (G_bloom); K (G_chroma); K (G_flash); K (G_exposure);
    K (G_vignette); K (G_grain);
    p->addCell (new Choice (e, "G_quality", "QUALITY", "Render resolution. 3/4 or 1/2 = much lighter on the graphics card, slightly softer."));
    return p;
}

Page* buildVideoPage (MayaEditor& e)
{
    auto* p = new Page();
    auto& ex = e.proc.exporter;
    const auto s = ex.getSettings();
    auto change = [&ex] (std::function<void (maya::ExportSettings&)> f)
    {
        auto st = ex.getSettings();
        f (st);
        ex.setSettings (st);
    };
    p->addHeader ("Video file", "what REC writes (.mp4, H.264 + AAC)");
    juce::StringArray formats;
    for (auto& f : maya::exportFormats())
        formats.add (f.name);
    p->addWide (new ExportChoice ("FRAME", formats, s.format, "The video's shape and size. 16:9 = YouTube / screens, 9:16 = phone (Reels, "
                                                                "TikTok, Shorts), 1:1 / 4:5 = Instagram posts. The window shows this shape.",
                                  [change] (int i) { change ([i] (maya::ExportSettings& x) { x.format = i; }); }), 46);
    const auto fpsList = maya::exportFpsChoices();
    p->addCell (new ExportChoice ("FPS", fpsList, juce::jmax (0, fpsList.indexOf (juce::String (s.fps))),
                                  "Frames per second. 30 = standard, 60 = extra smooth (heavier live), 24/25 = film look.",
                                  [change, fpsList] (int i) { change ([&] (maya::ExportSettings& x) { x.fps = fpsList[i].getIntValue(); }); }));
    p->addCell (new ExportChoice ("QUALITY", maya::exportQualityChoices(), s.quality,
                                  "How much data the video gets. Maya's fine dots need a lot: High is good for YouTube, Max for archiving.",
                                  [change] (int i) { change ([i] (maya::ExportSettings& x) { x.quality = i; }); }));
    {
        auto* a = new ButtonCell ("AUDIO", "On: the video has the song in it (what Maya hears; put Maya on the master). "
                                            "Off: picture only, to put under the audio in a video editor.", true);
        a->button.setToggleState (s.audio, juce::dontSendNotification);
        a->button.onClick = [change, a] { const bool on = a->button.getToggleState(); change ([on] (maya::ExportSettings& x) { x.audio = on; }); };
        p->addCell (a);
    }
    {
        auto* f = new ButtonCell ("SHOW FRAME", "On: the window shows the video's frame shape (black bars), so you see exactly what "
                                                 "will be in the file. Off: the picture fills the window (while recording it's always on).", true);
        f->button.setToggleState (s.showFrame, juce::dontSendNotification);
        f->button.onClick = [change, f] { const bool on = f->button.getToggleState(); change ([on] (maya::ExportSettings& x) { x.showFrame = on; }); };
        p->addCell (f);
    }
    p->addWide (new ExportFolder (e), 40);
    p->addHeader ("Record", "follows FL's transport");
    p->addWide (new RecordPanel (e), 96);
    p->addWide (new HelpText ("1. Press REC ARM.\n"
                              "2a. LIVE: press play in FL. Maya records while the song plays and saves when you stop. Twist knobs, "
                              "switch pictures: it all goes in. If the computer can't keep up, a frame shows twice.\n"
                              "2b. PERFECT: export the song in FL (File > Export > WAV). Maya draws every frame at exactly its moment, "
                              "in any size, however slow. Keep Maya's window OPEN while FL exports.\n"
                              "Your automation, the music and the listeners decide what happens: the song is the timeline."), 120);
    return p;
}

Page* buildAudioPage (MayaEditor& e)
{
    // Listeners live in the side panel (MODULATORS); this tab = the full routing list + SEND.
    auto* p = new Page();
    p->addHeader ("Modulation", "source -> target, amount");
    p->addWide (new HelpText ("Quickest: drag a coloured handle from the side panel onto any knob. Here: every route in one list. "
                              "Scroll the mouse wheel over a TARGET to flip through all knobs and watch each one live."), 32);
    for (int s = 0; s < kSlots; ++s)
        p->addWide (new ModRow (e, s), 28);
    p->addHeader ("Send", "Maya on another track");
    p->addCell (new Choice (e, "G_send", "SEND TO", "Only for a Maya on another track: publishes that track as 'Send A-D' so the Maya you watch can "
                                                    "listen to it. MAYA EAR does the same job and is much lighter."));
    p->addWide (new HelpText ("Single tracks: put MAYA EAR (comes in the same download) on the kick, bass, hats... tracks. They appear by name in "
                              "each listener's input menu in the side panel, or press AUTO-ROUTE EARS."), 40);
    return p;
}
} // namespace

// ==== VisualView =====================================================================================
VisualView::VisualView (MayaProcessor& p) : proc (p), driver (p), state (p.visual), frame (p.visualFrame)
{
    context.setRenderer (this);
    context.setOpenGLVersionRequired (juce::OpenGLContext::openGL3_2);
    context.setComponentPaintingEnabled (false);
    context.setContinuousRepainting (true);
    context.attachTo (*this);
}

VisualView::~VisualView() { shutdownGL(); }

void VisualView::shutdownGL()
{
    if (context.isAttached())
        context.detach();
}

void VisualView::reattachGL()
{
    if (context.isAttached())
        context.detach();
    wrongFrames = 0;
    context.attachTo (*this);
}

void VisualView::newOpenGLContextCreated()
{
    if (! renderer.init())
    {
        const juce::ScopedLock sl (errLock);
        error = renderer.error;
    }
    lastMs = juce::Time::getMillisecondCounterHiRes();
    proc.exporter.setRendererAlive (renderer.isReady());
}

void VisualView::openGLContextClosing()
{
    proc.exporter.setRendererAlive (false);
    driver.release();
    renderer.release();
}

void VisualView::renderOpenGL()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const float dt = (float) std::clamp ((now - lastMs) * 0.001, 0.0, 0.1);
    lastMs = now;
    if (dt > 0.0f)
    {
        fpsSmooth += (1.0f / dt - fpsSmooth) * 0.05f;
        fpsOut.store (fpsSmooth);
    }

    const double scale = context.getRenderingScale();
    const int w = juce::roundToInt (scale * getWidth()), h = juce::roundToInt (scale * getHeight());
    driver.renderFrame (renderer, dt, context.getFrameBufferID(), w, h);
    for (int a = 0; a < kListeners; ++a)
        listenerOut[(size_t) a].store (frame.listener[a]);
    for (int s = 0; s < S_Count; ++s)
        sourceOut[(size_t) s].store (frame.sources[s]);


    // Is the GL window as big as it should be? (Windows: see GLWindowCheck.h.) A clear mismatch for
    // ~1/2 s = the window kept an old screen's scale: ask the editor to re-create it.
    int rw = 0, rh = 0;
    const int ew = expectedW.load(), eh = expectedH.load();
    if (ew > 0 && eh > 0 && maya::currentGLWindowSize (rw, rh))
    {
        const bool wrong = std::abs (rw - ew) > std::max (4, ew / 10) || std::abs (rh - eh) > std::max (4, eh / 10);
        wrongFrames = wrong ? wrongFrames + 1 : 0;
        if (wrongFrames == 30)
            glWindowWrong.store (true);
    }
}

// ==== Editor =========================================================================================
MayaEditor::MayaEditor (MayaProcessor& p)
    : AudioProcessorEditor (p), proc (p), view (p)
{
    lnf = std::make_unique<MayaLnf>();
    setLookAndFeel (lnf.get());
    addAndMakeVisible (view);
    view.onDoubleClick = [this] { togglePanel(); };

    const char* names[] = { "LAYER 1", "LAYER 2", "LAYER 3", "LOOK", "AUDIO", "VIDEO" };
    for (int i = 0; i < 6; ++i)
    {
        auto* b = tabButtons.add (new juce::TextButton (names[i]));
        b->setComponentID ("tab" + juce::String (i));
        b->setClickingTogglesState (false);
        b->onClick = [this, i] { showTab (i); };
        addAndMakeVisible (b);
        Page* page = i < 3 ? buildLayerPage (*this, i) : i == 3 ? buildLookPage (*this) : i == 4 ? buildAudioPage (*this) : buildVideoPage (*this);
        pages.add (page);
        auto* vp = viewports.add (new PageViewport());
        vp->setViewedComponent (page, false);
        vp->setScrollBarsShown (true, false);
        vp->setScrollBarThickness (8);
        addChildComponent (vp);
    }
    {
        auto r = std::make_unique<ModRail> (*this);
        auto* raw = r.get();
        railSync = [raw] { raw->sync(); };
        rail = std::move (r);
        addAndMakeVisible (*rail);
    }
    railButton.setTooltip ("Show / hide the MODULATORS side panel (listeners: drag one onto any knob).");
    railButton.setClickingTogglesState (false);
    railButton.onClick = [this] { toggleRail(); };
    addAndMakeVisible (railButton);
    hideButton.setTooltip ("Hide the panel: picture only (double-click the picture does the same).");
    hideButton.onClick = [this] { togglePanel(); };
    showButton.setTooltip ("Show the panel.");
    showButton.onClick = [this] { togglePanel(); };
    addAndMakeVisible (hideButton);
    addChildComponent (showButton);

    constrainer.setMinimumSize (980, 520);
    setConstrainer (&constrainer);
    setResizable (true, true);
    setOpaque (true);   // we paint every pixel: the host never has to (stale areas on a second screen)
    setSize (1440, 860);
    showTab (0);
    // Screen scale changes (window dragged to another monitor): JUCE's GL child window doesn't always follow.
    scaleNotifier = std::make_unique<juce::NativeScaleFactorNotifier> (this, [this] (float) { scheduleScreenRefresh(); });
    startTimerHz (30);
}

MayaEditor::~MayaEditor()
{
    // Order matters (FL crashed when Maya was removed, v0.1): GL thread first, then our timers, then
    // the parts (while the look-and-feel still exists), then the look-and-feel itself (a member).
    view.shutdownGL();
    stopTimer();
    scaleNotifier.reset();
    railSync = nullptr;
    rail.reset();
    viewports.clear();
    pages.clear();
    setLookAndFeel (nullptr);
}

void MayaEditor::showTab (int index)
{
    currentTab = index;
    for (int i = 0; i < viewports.size(); ++i)
    {
        viewports[i]->setVisible (panelVisible && i == index);
        tabButtons[i]->setToggleState (i == index, juce::dontSendNotification);
    }
    resized();
}

void MayaEditor::toggleRail()
{
    railVisible = ! railVisible;
    rail->setVisible (panelVisible && railVisible);
    railButton.setToggleState (railVisible, juce::dontSendNotification);
    resized();
    repaint();
}

void MayaEditor::showTargetTab (int t)
{
    int l, i;
    showTab (decodeTarget (t, l, i) ? l : 3);
}

void MayaEditor::togglePanel()
{
    panelVisible = ! panelVisible;
    for (auto* b : tabButtons) b->setVisible (panelVisible);
    hideButton.setVisible (panelVisible);
    railButton.setVisible (panelVisible);
    rail->setVisible (panelVisible && railVisible);
    showButton.setVisible (! panelVisible);
    showTab (currentTab);
    repaint();
}

void MayaEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg);
    if (! panelVisible)
        return;
    auto panel = getLocalBounds().removeFromRight (kPanelW);
    g.setColour (theme::frame());
    g.drawVerticalLine (panel.getX(), 0.0f, (float) getHeight());
    auto head = panel.removeFromTop (kHeaderH);
    g.setColour (theme::text());
    g.setFont (theme::sans (17.0f, true).withExtraKerningFactor (0.35f));
    g.drawText ("MAYA", head.reduced (12, 0), juce::Justification::centredLeft);
    g.setColour (theme::dim());
    g.setFont (theme::mono (10.0f));
    const auto err = view.rendererError();
    const juce::String info = err.isNotEmpty() ? "GL error (see manual)"
                                               : juce::String ("v") + kVersion + theme::dot() + "build " + PVST_BUILD_NUMBER
                                                     + theme::dot() + juce::String (juce::roundToInt (view.fps())) + " fps";
    g.drawText (info, head.reduced (12, 0).withTrimmedLeft (80).withTrimmedRight (110), juce::Justification::centredLeft);
}

void MayaEditor::resized()
{
    auto b = getLocalBounds();
    if (panelVisible)
    {
        auto panel = b.removeFromRight (kPanelW);
        if (railVisible)
            rail->setBounds (b.removeFromRight (kRailW));
        auto head = panel.removeFromTop (kHeaderH);
        hideButton.setBounds (head.removeFromRight (56).reduced (6, 6));
        railButton.setBounds (head.removeFromRight (50).reduced (4, 6));
        railButton.setToggleState (railVisible, juce::dontSendNotification);
        auto tabs = panel.removeFromTop (30).reduced (6, 3);
        const int tw = tabs.getWidth() / tabButtons.size();
        for (auto* t : tabButtons)
            t->setBounds (tabs.removeFromLeft (tw).reduced (1, 0));
        for (int i = 0; i < viewports.size(); ++i)
        {
            viewports[i]->setBounds (panel.reduced (1, 2));
            auto* page = static_cast<Page*> (pages[i]);
            const int w = panel.getWidth() - 12;
            const int h = page->layout (w);
            page->setSize (w, h);
        }
    }
    else
    {
        showButton.setBounds (b.removeFromRight (22).removeFromTop (60).reduced (1, 4));
    }
    view.setBounds (b);
}

void MayaEditor::setScaleFactor (float s)
{
    AudioProcessorEditor::setScaleFactor (s);
    scheduleScreenRefresh();
}

void MayaEditor::scheduleScreenRefresh()
{
    // Wait until the move / scale change has settled (hosts send several in a row).
    refreshAt = juce::Time::getMillisecondCounterHiRes() + 300.0;
    glRepairs = 0;
}

void MayaEditor::checkScreen()
{
    // Where the picture should be, in physical pixels: its size on screen x that screen's scale.
    if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (view.getScreenBounds()))
    {
        const auto sb = view.getScreenBounds();
        view.setExpectedPhysicalSize (juce::roundToInt (sb.getWidth() * d->scale), juce::roundToInt (sb.getHeight() * d->scale));
    }
    const double now = juce::Time::getMillisecondCounterHiRes();
    bool refresh = false;
    if (refreshAt > 0.0 && now >= refreshAt)
    {
        refreshAt = 0.0;
        refresh = true;
    }
    if (view.takeGLWindowWrong() && glRepairs < 3)
    {
        ++glRepairs;
        refresh = true;
    }
    if (! refresh)
        return;
    view.reattachGL();
    resized();
    repaint();
    // Make the host fit its window to us again (a 1-pixel size change and back): FL otherwise can keep
    // a window sized for the old scale, with unpainted (smeared) areas beside the plugin.
    const int w = getWidth(), h = getHeight();
    setSize (w, h + 1);
    juce::Component::SafePointer<MayaEditor> safe (this);
    juce::Timer::callAfterDelay (60, [safe, w, h] { if (safe != nullptr) safe->setSize (w, h); });
}

void MayaEditor::timerCallback()
{
    checkScreen();
    if (! panelVisible)
        return;
    if (railVisible && railSync)
        railSync();
    auto* page = static_cast<Page*> (pages[currentTab]);
    for (auto* k : page->knobs)
        k->refresh();
    if (currentTab >= 3)
        page->repaint();
    else
        for (auto* c : page->getChildren())
            if (dynamic_cast<ImageStrip*> (c) != nullptr)
                static_cast<ImageStrip*> (c)->refresh();
    repaint (getLocalBounds().removeFromRight (kPanelW).removeFromTop (kHeaderH));
}
