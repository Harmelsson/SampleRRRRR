#pragma once
// v0.3 modulation row (bottom, above the keys — the user's choice, 2026-10-18):
//   ModChip     one per source (VEL, KEY, RAND, ENV 1-2, LFO 1-4, WHEEL, PRESS): click = show it in the editor,
//               drag onto ANY knob or bar = link it (the knob then shows a ring for the range). A small meter shows the
//               source's value right now (latest hit for per-hit sources), the number = how many links it has.
//   ModEditor   the selected source: what it is, its picture, its settings (envelope / LFO knobs).
//   LinkList    what the selected source drives: one row per link with its amount (drag left / right) and x (remove).
#include "SaneControls.h"
#include "PluginProcessor.h"

namespace sane::ui
{
inline const char* modSourceHelp (int src)
{
    switch (src)
    {
        case SrcVel:   return "VELOCITY (per hit): how hard the key was hit, 0 .. 1. Classic: harder = brighter, more drive, centre strike.";
        case SrcKey:   return "KEY (per hit): which key, -1 (C1) .. 0 (C4) .. +1 (C7). Makes high / low keys sound different.";
        case SrcRand:  return "RANDOM (per hit): a new random value -1 .. +1 on every hit. Humanise: every hit slightly different.";
        case SrcEnv1:
        case SrcEnv2:  return "ENVELOPE (per hit): rises after each hit, falls back to 0. E.g. a filter that closes or a shift that sweeps while it rings.";
        case SrcWheel: return "MOD WHEEL: your controller's mod wheel (CC 1), 0 .. 1. Live playing.";
        case SrcPress: return "PRESSURE: aftertouch, 0 .. 1 (channel or per key). Squeeze the head while holding, like a talking drum.";
        default:       return "LFO: a repeating wave -1 .. +1, in Hz or synced to the tempo. FREE = one wave for all hits, EVERY HIT = restarts with each hit.";
    }
}

/// The value a source would have over time, for the editor's picture (0..1 window, returns -1..1 or 0..1).
inline float modPreview (SaneProcessor& p, int src, float u)
{
    if (src == SrcEnv1 || src == SrcEnv2)
    {
        const int e = src - SrcEnv1 + 1;
        const float att = p.value (ids::env (e, "att")), dec = p.value (ids::env (e, "dec"));
        const double T = std::max (0.05, (att + dec) * 1.15 * 0.001);
        return dsp::envShape (u * T, att, dec, p.value (ids::env (e, "curve")));
    }
    if (src >= SrcLfo1 && src <= SrcLfo4)
    {
        const int l = src - SrcLfo1 + 1;
        const int shape = (int) p.value (ids::lfo (l, "shape"));
        const float ph = std::fmod (u * 2.0f, 1.0f);   // two cycles
        switch (shape)
        {
            case LfoSine: return std::sin (ph * juce::MathConstants<float>::twoPi);
            case LfoTriangle: return 1.0f - 4.0f * std::abs (ph - 0.5f);
            case LfoSawUp: return 2.0f * ph - 1.0f;
            case LfoSawDown: return 1.0f - 2.0f * ph;
            case LfoSquare: return ph < 0.5f ? 1.0f : -1.0f;
            case LfoSampleHold: { dsp::Rng r ((uint32_t) (std::floor (u * 8.0f) + 3)); return r.next(); }
            case LfoSmooth: { const float k = u * 6.0f; dsp::Rng a ((uint32_t) std::floor (k) + 5), b ((uint32_t) std::floor (k) + 6);
                              const float t = 0.5f - 0.5f * std::cos ((k - std::floor (k)) * juce::MathConstants<float>::pi); return a.next() + (b.next() - a.next()) * t; }
            default: { float v = 0.0f; dsp::Rng r (9); for (int i = 0; i < (int) (u * 60.0f); ++i) v = juce::jlimit (-1.0f, 1.0f, v + r.next() * 0.25f); return v; }
        }
    }
    switch (src)
    {
        case SrcVel: return u;
        case SrcKey: return std::floor (u * 6.0f) / 3.0f - 1.0f;
        case SrcRand: { dsp::Rng r ((uint32_t) (std::floor (u * 7.0f) + 11)); return r.next(); }
        case SrcPress: return u * u;
        default: return 0.6f;
    }
}

// ------------------------------------------------------------------------------------------------
class ModChip : public juce::Component, public juce::SettableTooltipClient
{
public:
    ModChip (SaneProcessor& p, int s, std::function<void (int)> sel, std::function<int()> selected)
        : proc (p), src (s), onSelect (std::move (sel)), isSelected (std::move (selected))
    {
        setTooltip (juce::String (modSourceHelp (s)) + "\nClick = settings and links. Drag onto any knob = modulate it.");
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        const bool sel = isSelected() == src;
        g.setColour (sel ? look::paper : look::ground); g.fillRect (r);
        g.setColour (look::ink); g.drawRect (r, sel ? 2.0f : 1.5f);
        g.setFont (look::caps (10.5f));
        g.drawText (modSourceShort()[src], r.reduced (5, 0).withTrimmedBottom (7), juce::Justification::centredLeft, false);
        int n = 0;
        for (auto& l : proc.modLinks()) n += l.src == src ? 1 : 0;
        if (n > 0)
        {
            g.setFont (look::mono (10.0f, true));
            g.drawText (juce::String (n), r.reduced (5, 0).withTrimmedBottom (7), juce::Justification::centredRight, false);
        }
        // live meter: bipolar sources fill from the middle
        const float v = proc.engine.report.source[(size_t) src].load();
        auto m = r.reduced (5, 0).removeFromBottom (8).withTrimmedBottom (3).toFloat();
        g.setColour (look::ink.withAlpha (0.25f)); g.fillRect (m);
        g.setColour (look::ink);
        if (modSourceBipolar (src)) { const float c = m.getCentreX(), x = c + juce::jlimit (-1.0f, 1.0f, v) * m.getWidth() * 0.5f; g.fillRect (std::min (c, x), m.getY(), std::abs (x - c) + 1.0f, m.getHeight()); }
        else g.fillRect (m.withWidth (juce::jlimit (0.0f, 1.0f, v) * m.getWidth() + 1.0f));
    }
    void mouseDown (const juce::MouseEvent&) override { if (onSelect) onSelect (src); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 5) return;
        if (auto* c = juce::DragAndDropContainer::findParentDragContainerFor (this))
            if (! c->isDragAndDropActive())
            {
                juce::Image img (juce::Image::ARGB, getWidth(), getHeight(), true);
                { juce::Graphics g (img); paint (g); }
                c->startDragging (juce::String (kModDragPrefix) + juce::String (src), this, juce::ScaledImage (img.rescaled (getWidth(), getHeight())));
            }
    }
private:
    SaneProcessor& proc;
    int src;
    std::function<void (int)> onSelect;
    std::function<int()> isSelected;
};

// ------------------------------------------------------------------------------------------------
class ModEditor : public juce::Component, private juce::Timer
{
public:
    explicit ModEditor (SaneProcessor& p) : proc (p) { startTimerHz (20); }

    void setSource (int s)
    {
        src = s;
        knobs.clear(); chips.clear();
        auto knob = [&] (const juce::String& id, const juce::String& label) {
            knobs.push_back (std::make_unique<Knob> (proc.param (id), label));
            knobs.back()->compact = true;
            addAndMakeVisible (*knobs.back());
        };
        if (s == SrcEnv1 || s == SrcEnv2)
        {
            const int e = s - SrcEnv1 + 1;
            knob (ids::env (e, "att"), "attack"); knob (ids::env (e, "dec"), "decay"); knob (ids::env (e, "curve"), "curve");
        }
        else if (s >= SrcLfo1 && s <= SrcLfo4)
        {
            const int l = s - SrcLfo1 + 1;
            knob (ids::lfo (l, "shape"), "shape");
            const bool sync = proc.value (ids::lfo (l, "sync")) > 0.5f;
            knob (sync ? ids::lfo (l, "beat") : ids::lfo (l, "rate"), sync ? "division" : "rate");
            chips.push_back (std::make_unique<Chips> (proc.param (ids::lfo (l, "sync")), juce::StringArray { "hz", "sync" }, 10.0f));
            chips.back()->onChange = [this] { juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<ModEditor> (this)] { if (sp != nullptr) sp->setSource (sp->src); }); };
            chips.push_back (std::make_unique<Chips> (proc.param (ids::lfo (l, "retrig")), juce::StringArray { "free", "every hit" }, 10.0f));
            for (auto& c : chips) addAndMakeVisible (*c);
        }
        resized();
        repaint();
    }
    int source() const { return src; }

    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromTop (16);
        preview = r.removeFromLeft (150).reduced (0, 2);
        r.removeFromLeft (8);
        if (! chips.empty())
        {
            auto cr = r.removeFromRight (chips[1]->preferredWidth());
            chips[0]->setBounds (cr.removeFromTop (22).withWidth (chips[0]->preferredWidth()));
            cr.removeFromTop (6);
            chips[1]->setBounds (cr.removeFromTop (22));
            r.removeFromRight (6);
        }
        for (auto& k : knobs) k->setBounds (r.removeFromLeft (56).withHeight (62));
        info = r;
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (look::ink); g.setFont (look::caps (11.5f));
        g.drawText (modSourceNames()[src].toUpperCase() + (modSourcePerHit (src) ? "  (PER HIT)" : ""), 0, 0, getWidth(), 14, juce::Justification::left, false);
        look::fillDisp (g, preview);
        const bool bi = modSourceBipolar (src);
        const auto pr = preview.toFloat().reduced (4.0f, 6.0f);
        auto Y = [&] (float v) { return bi ? pr.getCentreY() - v * pr.getHeight() * 0.5f : pr.getBottom() - v * pr.getHeight(); };
        g.setColour (look::paper.withAlpha (0.3f)); g.drawHorizontalLine ((int) Y (0.0f), pr.getX(), pr.getRight());
        juce::Path p;
        for (int i = 0; i <= 120; ++i)
        {
            const float u = (float) i / 120.0f;
            const juce::Point<float> pt (pr.getX() + u * pr.getWidth(), Y (juce::jlimit (-1.0f, 1.0f, modPreview (proc, src, u))));
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        g.setColour (look::paper); g.strokePath (p, juce::PathStrokeType (1.6f));
        const float v = proc.engine.report.source[(size_t) src].load();
        g.setColour (look::ink); g.fillRect (pr.getRight() - 4.0f, Y (juce::jlimit (-1.0f, 1.0f, v)) - 2.0f, 6.0f, 4.0f);
        if (knobs.empty() && info.getWidth() > 20)
        {
            g.setColour (look::dim); g.setFont (look::sans (12.5f));
            g.drawFittedText (modSourceHelp (src), info.reduced (2, 0), juce::Justification::topLeft, 4);
        }
    }

private:
    void timerCallback() override { repaint (preview); }
    SaneProcessor& proc;
    int src = SrcVel;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<Chips>> chips;
    juce::Rectangle<int> preview, info;
};

// ------------------------------------------------------------------------------------------------
class LinkList : public juce::Component, private juce::Timer
{
public:
    explicit LinkList (SaneProcessor& p) : proc (p) { startTimerHz (10); }
    void setSource (int s) { src = s; rebuild(); }

    void paint (juce::Graphics& g) override
    {
        g.setColour (look::ink); g.setFont (look::caps (11.5f));
        g.drawText (modSourceShort()[src] + " DRIVES", 0, 0, getWidth(), 14, juce::Justification::left, false);
        if (rows.empty())
        {
            g.setColour (look::dim); g.setFont (look::sans (12.5f));
            g.drawFittedText ("nothing yet: drag the " + modSourceShort()[src] + " chip onto any knob or bar", getLocalBounds().withTrimmedTop (18), juce::Justification::topLeft, 3);
            return;
        }
        for (size_t i = 0; i < rows.size(); ++i)
        {
            const auto r = rowArea ((int) i);
            if (r.getBottom() > getHeight()) { g.setColour (look::dim); g.setFont (look::mono (10.0f)); g.drawText ("+ " + juce::String ((int) (rows.size() - i)) + " more (right-click their knobs)", r, juce::Justification::left, false); break; }
            const auto& l = rows[i];
            auto* prm = proc.apvts.getParameter (l.paramId);
            g.setColour (look::ink); g.setFont (look::sans (12.5f));
            g.drawText (prm != nullptr ? prm->getName (40) : l.paramId, r.withWidth (r.getWidth() - 150), juce::Justification::centredLeft, true);
            // amount bar (bipolar, drag left / right)
            const auto bar = amountArea ((int) i).toFloat();
            g.setColour (look::ink); g.drawRect (bar, 1.2f);
            const float c = bar.getCentreX(), x = c + l.amount * 0.01f * bar.getWidth() * 0.5f;
            g.fillRect (std::min (c, x), bar.getY(), std::abs (x - c) + 1.0f, bar.getHeight());
            g.setFont (look::mono (10.5f, true));
            g.drawText ((l.amount > 0 ? "+" : "") + juce::String (juce::roundToInt (l.amount)) + " %", (int) bar.getRight() + 4, r.getY(), 44, r.getHeight(), juce::Justification::centredLeft, false);
            const auto xr = removeArea ((int) i).toFloat().reduced (4.0f);
            g.drawLine (xr.getX(), xr.getY(), xr.getRight(), xr.getBottom(), 1.5f);
            g.drawLine (xr.getRight(), xr.getY(), xr.getX(), xr.getBottom(), 1.5f);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        drag = -1;
        for (int i = 0; i < (int) rows.size(); ++i)
        {
            if (removeArea (i).contains (e.getPosition())) { const auto l = rows[(size_t) i]; proc.removeModLink (l.src, l.paramId); rebuild(); return; }
            if (amountArea (i).expanded (0, 3).contains (e.getPosition())) { drag = i; startAmount = rows[(size_t) i].amount; return; }
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (drag < 0) return;
        auto& l = rows[(size_t) drag];
        const float w = (float) amountArea (drag).getWidth();
        l.amount = juce::jlimit (-100.0f, 100.0f, startAmount + (float) e.getDistanceFromDragStartX() / (w * 0.5f) * 100.0f * (e.mods.isShiftDown() ? 0.2f : 1.0f));
        proc.setModLinkAmount (l.src, l.paramId, l.amount);
        seenVersion = proc.linksVersion();
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { drag = -1; }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < (int) rows.size(); ++i)
            if (amountArea (i).expanded (0, 3).contains (e.getPosition()))
            {
                auto& l = rows[(size_t) i];
                l.amount = l.amount >= 0.0f ? -std::abs (l.amount) : std::abs (l.amount);   // double-click = flip direction
                proc.setModLinkAmount (l.src, l.paramId, l.amount);
                repaint();
            }
    }

private:
    juce::Rectangle<int> rowArea (int i) const { return { 0, 18 + i * 21, getWidth(), 19 }; }
    juce::Rectangle<int> amountArea (int i) const { auto r = rowArea (i); return { r.getRight() - 146, r.getY() + 5, 82, 9 }; }
    juce::Rectangle<int> removeArea (int i) const { auto r = rowArea (i); return { r.getRight() - 18, r.getY() + 1, 17, 17 }; }
    void rebuild()
    {
        rows.clear();
        for (auto& l : proc.modLinks()) if (l.src == src) rows.push_back (l);
        seenVersion = proc.linksVersion();
        repaint();
    }
    void timerCallback() override { if (proc.linksVersion() != seenVersion && drag < 0) rebuild(); }
    SaneProcessor& proc;
    int src = SrcVel, drag = -1;
    float startAmount = 0.0f;
    uint32_t seenVersion = 0;
    std::vector<SaneProcessor::ModLink> rows;
};
} // namespace sane::ui
