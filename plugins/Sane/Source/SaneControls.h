#pragma once
// Parameter-bound controls in the desert look:
//   Knob     rotary knob with its label above and the value below (double-click = default)
//   Bar      horizontal bar (bipolar fills from the middle) with label left and value right
//   Chips    a row of chips for a choice parameter (click = select); items can be disabled
//   Button   a plain chip that runs a callback
// v0.3: Knob and Bar accept a dragged modulation source (drop = link), draw its range as a ring / band (white = the
// source selected in the modulation row, dark = other sources) plus a dot for the live value, and right-click lists
// the links to remove. They talk to the editor through ModHost (found among their parents).
#include <juce_audio_processors/juce_audio_processors.h>
#include "SaneLook.h"
#include "SaneParams.h"
#include "ui/HostMenu.h"

namespace sane::ui
{
/// What a control needs from the editor for modulation (the editor implements it; controls find it among their parents).
struct ModHost
{
    virtual ~ModHost() = default;
    virtual bool modCanTake (const juce::String& paramId) = 0;
    virtual void modDrop (int src, const juce::String& paramId) = 0;
    virtual std::vector<std::pair<int, float>> modLinksOf (const juce::String& paramId) = 0;   // (source, amount %)
    virtual float modLiveOffset (const juce::String& paramId) = 0;                              // normalised, latest hit
    virtual int modSelected() = 0;
    virtual void modRemove (int src, const juce::String& paramId) = 0;
};
inline constexpr const char* kModDragPrefix = "sanemod:";
inline int modSourceFromDrag (const juce::var& desc)
{
    const auto s = desc.toString();
    return s.startsWith (kModDragPrefix) ? s.fromFirstOccurrenceOf (kModDragPrefix, false, false).getIntValue() : -1;
}

/// The right-click menu of a control: remove one modulation link or all of them, then (v0.3.1) the host's own
/// items for the parameter (FL: create automation clip, link to controller...; see shared/ui/HostMenu.h).
inline void showLinkMenu (juce::Component& c, ModHost* host, juce::RangedAudioParameter& param)
{
    const auto paramId = param.getParameterID();
    if (host == nullptr) { pvst::showParamMenu (c, &param); return; }
    const auto links = host->modLinksOf (paramId);
    juce::PopupMenu m;
    if (links.empty()) m.addItem (-1, "no modulation: drag a source from the bottom row onto this knob", false);
    for (size_t i = 0; i < links.size(); ++i)
        m.addItem ((int) i + 1, "remove " + modSourceNames()[links[i].first] + " (" + (links[i].second > 0 ? "+" : "") + juce::String (juce::roundToInt (links[i].second)) + " %)");
    if (links.size() > 1) m.addItem (1000, "remove all modulation here");
    juce::Component::SafePointer<juce::Component> safe (&c);
    pvst::showParamMenu (c, &param, std::move (m), [safe, host, paramId, links] (int r) {
        if (safe == nullptr || r <= 0) return;
        if (r == 1000) { for (auto& l : links) host->modRemove (l.first, paramId); return; }
        if (r <= (int) links.size()) host->modRemove (links[(size_t) r - 1].first, paramId);
    });
}

/// A slider that goes back to its default on a MIDDLE click (and on a double-click); right-click = onRightClick.
class ResetSlider : public juce::Slider
{
public:
    std::function<void()> onRightClick;
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && onRightClick) { onRightClick(); return; }
        if (e.mods.isMiddleButtonDown() && isDoubleClickReturnEnabled()) { setValue (getDoubleClickReturnValue(), juce::sendNotificationSync); return; }
        juce::Slider::mouseDown (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (! e.mods.isMiddleButtonDown() && ! e.mods.isPopupMenu()) juce::Slider::mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override { if (! e.mods.isMiddleButtonDown() && ! e.mods.isPopupMenu()) juce::Slider::mouseUp (e); }
};

/// Keeps a slider and a parameter in sync: default on double-click / middle-click, hover help.
inline void bindDefaults (juce::Slider& s, juce::RangedAudioParameter& p)
{
    s.setDoubleClickReturnValue (true, p.convertFrom0to1 (p.getDefaultValue()));
    const auto help = helpText (p.getParameterID());
    s.setTooltip (p.getName (64) + (help.isEmpty() ? juce::String() : "\n" + help) + "\n(double- or middle-click = default, right-click = modulation + FL automation / link to controller)");
}

/// Shared modulation display + drop handling for Knob and Bar.
class ModTargetMixin : public juce::DragAndDropTarget
{
public:
    virtual ~ModTargetMixin() = default;
protected:
    virtual juce::Component& self() = 0;
    virtual juce::RangedAudioParameter& target() = 0;
    ModHost* host() { return self().findParentComponentOfClass<ModHost>(); }
    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        auto* h = host();
        return modSourceFromDrag (d.description) >= 0 && h != nullptr && h->modCanTake (target().getParameterID());
    }
    void itemDragEnter (const SourceDetails&) override { dropHover = true; self().repaint(); }
    void itemDragExit (const SourceDetails&) override { dropHover = false; self().repaint(); }
    void itemDropped (const SourceDetails& d) override
    {
        dropHover = false;
        if (auto* h = host()) h->modDrop (modSourceFromDrag (d.description), target().getParameterID());
        self().repaint();
    }
    /// Range of each link in normalised units [lo, hi] around the base value (bipolar sources spread both ways).
    struct Ring { float lo, hi; bool selected; };
    std::vector<Ring> rings (float base)
    {
        std::vector<Ring> r;
        auto* h = host();
        if (h == nullptr) return r;
        const int sel = h->modSelected();
        for (auto& l : h->modLinksOf (target().getParameterID()))
        {
            const float a = l.second * 0.01f;
            const float lo = modSourceBipolar (l.first) ? base - std::abs (a) : base + std::min (0.0f, a);
            const float hi = modSourceBipolar (l.first) ? base + std::abs (a) : base + std::max (0.0f, a);
            r.push_back ({ juce::jlimit (0.0f, 1.0f, lo), juce::jlimit (0.0f, 1.0f, hi), l.first == sel });
        }
        return r;
    }
    bool dropHover = false;
};

class Knob : public juce::Component, public ModTargetMixin, private juce::Timer
{
public:
    Knob (juce::RangedAudioParameter& p, const juce::String& label) : param (&p), name (label)
    {
        slider.onRightClick = [this] { showLinkMenu (*this, host(), *param); };
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider.setMouseDragSensitivity (220);
        addAndMakeVisible (slider);
        attach (p);
        startTimerHz (15);
    }

    /// Rebind to another parameter (the slot editor reuses its three knobs for whichever slot is selected).
    void attach (juce::RangedAudioParameter& p, const juce::String& label = {})
    {
        att.reset();
        param = &p;
        if (label.isNotEmpty()) name = label;
        att = std::make_unique<juce::SliderParameterAttachment> (p, slider);
        bindDefaults (slider, p);
        repaint();
    }

    /// Optional custom value text (e.g. slot knobs whose meaning depends on the slot type).
    std::function<juce::String (float)> valueText;
    void setLabel (const juce::String& l) { name = l; repaint(); }

    /// compact = smaller dial and text (v0.3: rows with many knobs).
    bool compact = false;
    juce::RangedAudioParameter& parameter() { return *param; }

    void resized() override
    {
        const int d = compact ? 34 : 44;
        slider.setBounds (getLocalBounds().withTrimmedTop (compact ? 12 : 13).withTrimmedBottom (compact ? 12 : 14).withSizeKeepingCentre (d, d));
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        g.setColour (look::dim);
        g.setFont (look::caps (compact ? 10.0f : 11.5f));
        g.drawText (name.toUpperCase(), r.removeFromTop (compact ? 12 : 13), juce::Justification::centred, false);
        g.setColour (look::ink);
        g.setFont (look::mono (compact ? 10.5f : 12.5f, true));
        const auto txt = valueText ? valueText (param->getValue()) : param->getCurrentValueAsText();
        g.drawText (txt, r.removeFromBottom (compact ? 12 : 14), juce::Justification::centred, false);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        // modulation rings just outside the dial: white = the selected source, dark = others; dot = live value
        const auto sb = slider.getBounds().toFloat();
        const auto c = sb.getCentre();
        const float R = sb.getWidth() * 0.5f - 0.5f;
        const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;
        const float base = param->getValue();
        auto rs = rings (base);
        for (auto& ring : rs)
        {
            juce::Path p;
            p.addCentredArc (c.x, c.y, R, R, 0.0f, a0 + ring.lo * (a1 - a0), a0 + std::max (ring.lo + 0.004f, ring.hi) * (a1 - a0), true);
            g.setColour (ring.selected ? look::paper : look::ink.withAlpha (0.45f));
            g.strokePath (p, juce::PathStrokeType (ring.selected ? 3.0f : 2.0f));
        }
        if (! rs.empty())
            if (auto* h = host())
            {
                const float v = juce::jlimit (0.0f, 1.0f, base + h->modLiveOffset (param->getParameterID()));
                const float ang = a0 + v * (a1 - a0);
                g.setColour (look::paper);
                g.fillEllipse (c.x + R * std::sin (ang) - 2.5f, c.y - R * std::cos (ang) - 2.5f, 5.0f, 5.0f);
                g.setColour (look::ink);
                g.drawEllipse (c.x + R * std::sin (ang) - 2.5f, c.y - R * std::cos (ang) - 2.5f, 5.0f, 5.0f, 1.0f);
            }
        if (dropHover) { g.setColour (look::ink); g.drawRect (getLocalBounds(), 2); }
    }

private:
    juce::Component& self() override { return *this; }
    juce::RangedAudioParameter& target() override { return *param; }
    void timerCallback() override
    {
        const float v = param->getValue();
        auto* h = host();
        const bool modulated = h != nullptr && ! h->modLinksOf (param->getParameterID()).empty();
        if (std::abs (v - shown) > 1e-6f || modulated || wasModulated) { shown = v; repaint(); }
        wasModulated = modulated;
    }
    bool wasModulated = false;
    juce::RangedAudioParameter* param;
    juce::String name;
    ResetSlider slider;
    std::unique_ptr<juce::SliderParameterAttachment> att;
    float shown = -1.0f;
};

class Bar : public juce::Component, public ModTargetMixin, private juce::Timer
{
public:
    Bar (juce::RangedAudioParameter& p, const juce::String& label) : param (p), name (label)
    {
        slider.onRightClick = [this] { showLinkMenu (*this, host(), param); };
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        addAndMakeVisible (slider);
        att = std::make_unique<juce::SliderParameterAttachment> (p, slider);
        bindDefaults (slider, p);
        startTimerHz (15);
    }
    int labelWidth = 120, valueWidth = 58;
    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromLeft (labelWidth);
        r.removeFromRight (valueWidth);
        slider.setBounds (r);
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        look::drawLabel (g, name, r.removeFromLeft (labelWidth), juce::Justification::centredLeft);
        g.setColour (look::ink);
        g.setFont (look::mono (12.0f, true));
        g.drawText (param.getCurrentValueAsText(), r.removeFromRight (valueWidth), juce::Justification::centredRight, false);
    }
    void paintOverChildren (juce::Graphics& g) override
    {
        // modulation: thin bands under the bar (white = selected source) + the live value tick
        const auto sb = slider.getBounds().toFloat();
        const float y = sb.getCentreY() + 7.0f;
        int k = 0;
        auto rs = rings (param.getValue());
        for (auto& ring : rs)
        {
            g.setColour (ring.selected ? look::paper : look::ink.withAlpha (0.45f));
            g.fillRect (sb.getX() + ring.lo * sb.getWidth(), y + (float) (k++ % 2) * 3.0f, std::max (2.0f, (ring.hi - ring.lo) * sb.getWidth()), 2.5f);
        }
        if (! rs.empty())
            if (auto* h = host())
            {
                const float v = juce::jlimit (0.0f, 1.0f, param.getValue() + h->modLiveOffset (param.getParameterID()));
                g.setColour (look::paper);
                g.fillRect (sb.getX() + v * sb.getWidth() - 1.5f, sb.getCentreY() - 7.0f, 3.0f, 14.0f);
            }
        if (dropHover) { g.setColour (look::ink); g.drawRect (getLocalBounds(), 2); }
    }

private:
    juce::Component& self() override { return *this; }
    juce::RangedAudioParameter& target() override { return param; }
    void timerCallback() override
    {
        const float v = param.getValue();
        auto* h = host();
        const bool modulated = h != nullptr && ! h->modLinksOf (param.getParameterID()).empty();
        if (std::abs (v - shown) > 1e-6f || modulated || wasModulated) { shown = v; repaint(); }
        wasModulated = modulated;
    }
    bool wasModulated = false;
    juce::RangedAudioParameter& param;
    juce::String name;
    ResetSlider slider;
    std::unique_ptr<juce::SliderParameterAttachment> att;
    float shown = -1.0f;
};

class Chips : public juce::Component, public juce::SettableTooltipClient
{
public:
    Chips (juce::RangedAudioParameter& p, juce::StringArray labels, float fontSize = 11.0f)
        : param (p), items (std::move (labels)), size (fontSize),
          att (p, [this] (float) { repaint(); if (onChange) onChange(); }, nullptr)
    {
        enabled.resize ((size_t) items.size(), true);
        att.sendInitialUpdate();
        setTooltip (p.getName (64) + "\n" + helpText (p.getParameterID()));
    }
    void setItemEnabled (int i, bool e) { if (i >= 0 && i < (int) enabled.size()) enabled[(size_t) i] = e; repaint(); }
    std::function<void()> onChange;
    int gap = 4;

    int preferredWidth() const
    {
        int w = 0;
        for (auto& s : items) w += look::chipWidth (s, size) + gap;
        return w - gap;
    }
    int selected() const { return juce::roundToInt (param.convertFrom0to1 (param.getValue())); }

    void paint (juce::Graphics& g) override
    {
        int x = 0;
        for (int i = 0; i < items.size(); ++i)
        {
            const int w = look::chipWidth (items[i], size);
            auto r = juce::Rectangle<int> (x, 0, w, getHeight());
            look::drawChip (g, r, items[i], i == selected(), enabled[(size_t) i], i == hover);
            x += w + gap;
        }
    }
    void mouseMove (const juce::MouseEvent& e) override { const int h = itemAt (e.x); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isMiddleButtonDown()) { att.setValueAsCompleteGesture (param.convertFrom0to1 (param.getDefaultValue())); return; }
        if (e.mods.isPopupMenu() && pvst::showParamMenu (*this, &param)) return; // host menu: automation clip, link to controller
        const int i = itemAt (e.x);
        if (i < 0 || ! enabled[(size_t) i]) return;
        att.setValueAsCompleteGesture ((float) i);
    }

private:
    int itemAt (int px) const
    {
        int x = 0;
        for (int i = 0; i < items.size(); ++i)
        {
            const int w = look::chipWidth (items[i], size);
            if (px >= x && px < x + w) return i;
            x += w + gap;
        }
        return -1;
    }
    juce::RangedAudioParameter& param;
    juce::StringArray items;
    float size;
    std::vector<bool> enabled;
    int hover = -1;
    juce::ParameterAttachment att;
};

class Button : public juce::Component, public juce::SettableTooltipClient
{
public:
    Button (juce::String t, std::function<void()> click) : text (std::move (t)), onClick (std::move (click)) {}
    bool on = false, isEnabled = true;
    juce::String text;
    std::function<void()> onClick;
    void paint (juce::Graphics& g) override { look::drawChip (g, getLocalBounds(), text, on, isEnabled, hover); }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override { if (isEnabled && onClick && getLocalBounds().contains (e.getPosition())) onClick(); }
    int preferredWidth() const { return look::chipWidth (text); }

private:
    bool hover = false;
};
} // namespace sane::ui
