#include "PluginEditor.h"
#include "ui/Theme.h"

namespace th = pvst::theme;
using namespace nebula;

namespace
{
constexpr int kEdW = 1100, kEdH = 780;
constexpr int kFieldSize = 764;
constexpr int kPanelX = 792;

const juce::Colour kBgCentre { 0xff0e1533 }, kBgEdge { 0xff020309 }, kPanel { 0xff060811 };
const juce::Colour kGuide { 0xff2c3b78 }, kText { 0xffdfe6ff }, kDim { 0xff7d88b3 };
const juce::Colour kCyan { 0xff4ff3ff }, kMagenta { 0xffff5fc8 }, kGold { 0xffffc65c }, kViolet { 0xffa979ff };
const juce::Colour kRed { 0xffff4d6d }, kMint { 0xff8ff7d0 };
const juce::Colour kSeedCol[4] = { juce::Colour (0xff6fe3ff), juce::Colour (0xffc58bff), juce::Colour (0xffffb36b), juce::Colour (0xff7dffb0) };

juce::Colour toolColour (Tool t)
{
    switch (t)
    {
        case Tool::stretch: return kViolet;
        case Tool::bright:  return kGold;
        case Tool::erase:   return kRed;
        case Tool::pull:    return kCyan;
        case Tool::push:    return kMagenta;
    }
    return kText;
}

const char* kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

const char* kIntro =
    "NEBULA - your sample glows on the spiral as it plays (one turn = one octave, the same note in every octave on "
    "one ray; C at the top). Play notes (C4 = original pitch) or press PLAY. Paint on the spiral with the tool you "
    "picked, drop wells with PULL / PUSH, draw the speed curve on the outer ring, press GROW for variations. "
    "Hover anything for help.";

juce::Colour glowColour (float level) // 0..1 -> deep violet -> cyan -> white
{
    const juce::Colour a (0xff4b3bff), b (0xff3ff0ff), c (0xffffffff);
    return level < 0.6f ? a.interpolatedWith (b, level / 0.6f) : b.interpolatedWith (c, (level - 0.6f) / 0.4f);
}
} // namespace

// ============================================================================ FieldView
FieldView::FieldView (NebulaProcessor& p) : proc (p)
{
    for (int c = 0; c < spiral::kCells; ++c)
    {
        const float s = spiral::cellS (c);
        cellPos[(size_t) c] = { spiral::xOf (s), spiral::yOf (s) };
    }
    particles.resize (150);
    for (auto& pt : particles) pt.life = 0.0f;
    setRepaintsOnMouseActivity (false);
}

float FieldView::pxPerUnit() const { return (float) std::min (getWidth(), getHeight()) * 0.5f - 6.0f; }

juce::Point<float> FieldView::toScreen (float x, float y) const
{
    const auto c = getLocalBounds().toFloat().getCentre();
    return { c.x + x * pxPerUnit(), c.y - y * pxPerUnit() };
}

juce::Point<float> FieldView::toField (juce::Point<float> s) const
{
    const auto c = getLocalBounds().toFloat().getCentre();
    return { (s.x - c.x) / pxPerUnit(), (c.y - s.y) / pxPerUnit() };
}

void FieldView::resized()
{
    rebuildBackground();
    trail = juce::Image (juce::Image::ARGB, std::max (1, getWidth()), std::max (1, getHeight()), true);
}

void FieldView::rebuildBackground()
{
    background = juce::Image (juce::Image::RGB, std::max (1, getWidth()), std::max (1, getHeight()), true);
    juce::Graphics g (background);
    const auto b = getLocalBounds().toFloat();
    const auto c = b.getCentre();
    g.setGradientFill (juce::ColourGradient (kBgCentre, c.x, c.y, kBgEdge, c.x + b.getWidth() * 0.6f, c.y, true));
    g.fillAll();
    // faint nebula clouds + star dust (fixed seed: same sky every time)
    juce::Random r (2026);
    for (int i = 0; i < 9; ++i)
    {
        const float x = b.getX() + r.nextFloat() * b.getWidth(), y = b.getY() + r.nextFloat() * b.getHeight();
        const float rad = 120.0f + r.nextFloat() * 220.0f;
        const auto col = (i % 3 == 0 ? kViolet : (i % 3 == 1 ? juce::Colour (0xff2a6cff) : kMagenta)).withAlpha (0.045f);
        g.setGradientFill (juce::ColourGradient (col, x, y, col.withAlpha (0.0f), x + rad, y, true));
        g.fillEllipse (x - rad, y - rad, rad * 2, rad * 2);
    }
    for (int i = 0; i < 420; ++i)
    {
        const float x = r.nextFloat() * b.getWidth(), y = r.nextFloat() * b.getHeight();
        const float a = 0.08f + 0.35f * r.nextFloat() * r.nextFloat();
        g.setColour (juce::Colours::white.withAlpha (a));
        const float d = r.nextFloat() < 0.06f ? 1.6f : 0.9f;
        g.fillEllipse (x, y, d, d);
    }
    drawSpiralGuide (g); // static: drawn once into the background, not every frame
}

int FieldView::hitWell (juce::Point<float> s) const
{
    int best = -1;
    float bestD = 15.0f;
    for (int w = 0; w < kWells; ++w)
    {
        if (std::abs (proc.value (ids::well (w, "force"))) < 0.5f) continue;
        const float d = s.getDistanceFrom (toScreen (proc.value (ids::well (w, "x")), proc.value (ids::well (w, "y"))));
        if (d < bestD) { bestD = d; best = w; }
    }
    return best;
}

juce::Rectangle<float> FieldView::seedBounds (int i) const
{
    const auto b = getLocalBounds().toFloat().reduced (10.0f);
    const float d = 64.0f;
    const float x = (i == 0 || i == 2) ? b.getX() : b.getRight() - d;
    const float y = (i < 2) ? b.getY() : b.getBottom() - d;
    return { x, y, d, d };
}

int FieldView::hitSeed (juce::Point<float> s) const
{
    for (int i = 0; i < proc.numChildren(); ++i)
        if (seedBounds (i).contains (s)) return i;
    return -1;
}

bool FieldView::onRing (juce::Point<float> f) const
{
    const float r = f.getDistanceFromOrigin();
    return r >= spiral::kRingIn - 0.02f && r <= spiral::kRingOut + 0.04f;
}

// ---- painting ---------------------------------------------------------------------------------------------
void FieldView::applyBrush (juce::Point<float> f, bool wipe)
{
    auto& cv = proc.canvas;
    const float rb = brush;
    for (int c = 0; c < spiral::kCells; ++c)
    {
        const float d2 = cellPos[(size_t) c].getDistanceSquaredFrom (f);
        if (d2 >= rb * rb) continue;
        const float u = 1.0f - d2 / (rb * rb);
        const float amt = 0.10f * u * u;
        auto& tone = cv.tone[(size_t) c];
        auto& str = cv.stretch[(size_t) c];
        if (wipe)
        {
            const float k = 1.0f - std::min (1.0f, amt * 4.0f);
            tone.store (std::abs (tone.load() * k) < 0.01f ? 0.0f : tone.load() * k);
            str.store (str.load() * k < 0.01f ? 0.0f : str.load() * k);
        }
        else if (tool == Tool::stretch) str.store (std::min (1.0f, str.load() + amt));
        else if (tool == Tool::bright) tone.store (std::min (1.0f, tone.load() + amt));
        else if (tool == Tool::erase) tone.store (std::max (-1.0f, tone.load() - amt));
    }
}

void FieldView::brushStroke (juce::Point<float> from, juce::Point<float> to, bool wipe)
{
    const float len = from.getDistanceFrom (to);
    const int steps = std::max (1, (int) std::ceil (len / (brush * 0.3f)));
    for (int i = 1; i <= steps; ++i)
        applyBrush (from + (to - from) * ((float) i / (float) steps), wipe);
}

void FieldView::drawCurve (juce::Point<float> f)
{
    // angle -> position in the sample (clockwise from 12 o'clock), radius -> speed (inner edge 0.25x, outer 4x)
    const float t = spiral::pitchClassAt (f.x, f.y);
    const float r = f.getDistanceFromOrigin();
    const float mid = 0.5f * (spiral::kRingIn + spiral::kRingOut), half = 0.5f * (spiral::kRingOut - spiral::kRingIn);
    const float v = std::clamp ((r - mid) / half * 2.0f, -2.0f, 2.0f);
    auto& cv = proc.canvas;
    constexpr int n = Canvas::kCurvePoints;
    auto setPoint = [&cv] (int i, float val) { cv.curve[(size_t) std::clamp (i, 0, n - 1)].store (val); };
    const int i1 = (int) std::lround (t * (n - 1));
    if (lastCurveT >= 0.0f && std::abs (t - lastCurveT) < 0.5f)
    {
        const int i0 = (int) std::lround (lastCurveT * (n - 1));
        const int lo = std::min (i0, i1), hi = std::max (i0, i1);
        for (int i = lo; i <= hi; ++i)
        {
            const float a = hi == lo ? 1.0f : (float) (i - i0) / (float) (i1 - i0);
            setPoint (i, lastCurveV + (v - lastCurveV) * std::clamp (a, 0.0f, 1.0f));
        }
    }
    else
        setPoint (i1, v);
    lastCurveT = t;
    lastCurveV = v;
}

void FieldView::wellGesture (int w, bool begin)
{
    for (auto* what : { "x", "y" })
        if (auto* p = proc.apvts.getParameter (ids::well (w, what)))
            begin ? p->beginChangeGesture() : p->endChangeGesture();
}

// ---- mouse ------------------------------------------------------------------------------------------------
void FieldView::mouseDown (const juce::MouseEvent& e)
{
    const auto f = toField (e.position);
    lastField = f;
    drag = Drag::none;
    const int w = hitWell (e.position);

    if (e.mods.isPopupMenu())
    {
        if (w >= 0)
        {
            auto prm = [this] (const juce::String& id) { return (const juce::AudioProcessorParameter*) proc.apvts.getParameter (id); };
            juce::PopupMenu own;
            own.addItem (1, proc.value (ids::well (w, "force")) > 0 ? "Turn into a PUSH well" : "Turn into a PULL well");
            own.addItem (2, "Remove this well");
            const int wi = w;
            pvst::showMultiParamMenu (*this, { { "Position left / right", prm (ids::well (w, "x")) }, { "Position up / down", prm (ids::well (w, "y")) },
                                               { "Force", prm (ids::well (w, "force")) }, { "Size", prm (ids::well (w, "size")) } },
                                      own, [this, wi] (int r) {
                                          if (r == 1) proc.setValue (ids::well (wi, "force"), -proc.value (ids::well (wi, "force")));
                                          if (r == 2) proc.setValue (ids::well (wi, "force"), 0.0f);
                                      });
            return;
        }
        if (onRing (f))
        {
            juce::PopupMenu m;
            const auto names = NebulaProcessor::curveShapeNames();
            m.addSectionHeader ("Speed curve shape");
            for (int i = 0; i < names.size(); ++i) m.addItem (i + 1, names[i]);
            if (auto& hook = pvst::menuHookForTests()) { hook (m); return; }
            juce::Component::SafePointer<FieldView> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe] (int r) {
                if (safe != nullptr && r > 0) safe->proc.setCurveShape (r - 1);
            });
            return;
        }
        if (f.getDistanceFromOrigin() < spiral::kRingIn) { drag = Drag::wipe; applyBrush (f, true); }
        return;
    }
    if (! e.mods.isLeftButtonDown()) return;

    if (const int sd = hitSeed (e.position); sd >= 0) { proc.adopt (sd); return; }
    if (w >= 0)
    {
        drag = Drag::well;
        dragWell = w;
        wellGesture (w, true);
        return;
    }
    if (onRing (f))
    {
        drag = Drag::curve;
        lastCurveT = -1.0f;
        drawCurve (f);
        return;
    }
    if (f.getDistanceFromOrigin() >= spiral::kRingIn) return;
    if (tool == Tool::pull || tool == Tool::push)
    {
        for (int i = 0; i < kWells; ++i)
            if (std::abs (proc.value (ids::well (i, "force"))) < 0.5f)
            {
                proc.setValue (ids::well (i, "x"), f.x);
                proc.setValue (ids::well (i, "y"), f.y);
                proc.setValue (ids::well (i, "size"), 35.0f);
                proc.setValue (ids::well (i, "force"), tool == Tool::pull ? 60.0f : -60.0f);
                drag = Drag::well;
                dragWell = i;
                wellGesture (i, true);
                return;
            }
        if (onHelp) onHelp ("All 4 wells are in use. Double-click a well to remove it (or right-click > Remove), then place a new one.");
        return;
    }
    drag = Drag::paint;
    applyBrush (f, false);
}

void FieldView::mouseDrag (const juce::MouseEvent& e)
{
    const auto f = toField (e.position);
    mouseField = f;
    switch (drag)
    {
        case Drag::well:
        {
            auto pf = f;
            const float r = pf.getDistanceFromOrigin();
            if (r > spiral::kOuter + 0.04f) pf *= (spiral::kOuter + 0.04f) / r;
            for (auto [what, v] : { std::pair<const char*, float> { "x", pf.x }, { "y", pf.y } })
                if (auto* p = proc.apvts.getParameter (ids::well (dragWell, what)))
                    p->setValueNotifyingHost (p->convertTo0to1 (v));
            break;
        }
        case Drag::paint: brushStroke (lastField, f, false); break;
        case Drag::wipe: brushStroke (lastField, f, true); break;
        case Drag::curve: drawCurve (f); break;
        case Drag::none: break;
    }
    lastField = f;
}

void FieldView::mouseUp (const juce::MouseEvent&)
{
    if (drag == Drag::well && dragWell >= 0) wellGesture (dragWell, false);
    drag = Drag::none;
    dragWell = -1;
    lastCurveT = -1.0f;
}

void FieldView::mouseMove (const juce::MouseEvent& e)
{
    mouseField = toField (e.position);
    mouseInside = true;
    if (onHelp) onHelp (helpAt (e.position));
}

void FieldView::mouseExit (const juce::MouseEvent&) { mouseInside = false; }

void FieldView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! e.mods.isLeftButtonDown()) return;
    if (const int w = hitWell (e.position); w >= 0) { proc.setValue (ids::well (w, "force"), 0.0f); return; }
    if (onRing (toField (e.position))) proc.setCurveShape (0);
}

void FieldView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& d)
{
    const float step = d.deltaY > 0 ? 1.0f : (d.deltaY < 0 ? -1.0f : 0.0f);
    if (const int w = hitWell (e.position); w >= 0)
    {
        if (e.mods.isShiftDown())
            proc.setValue (ids::well (w, "size"), std::clamp (proc.value (ids::well (w, "size")) + step * 4.0f, 0.0f, 100.0f));
        else
        {
            const float f = proc.value (ids::well (w, "force"));
            const float sign = f >= 0 ? 1.0f : -1.0f;
            proc.setValue (ids::well (w, "force"), sign * std::clamp (std::abs (f) + step * 5.0f, 5.0f, 100.0f));
        }
        if (onHelp) onHelp (helpAt (e.position));
        return;
    }
    brush = std::clamp (brush * (step > 0 ? 1.15f : 0.87f), 0.015f, 0.3f);
}

juce::String FieldView::helpAt (juce::Point<float> s) const
{
    const auto f = toField (s);
    if (const int w = hitWell (s); w >= 0)
    {
        const float force = proc.value (ids::well (w, "force"));
        const int pc = (int) std::lround (spiral::pitchClassAt (proc.value (ids::well (w, "x")), proc.value (ids::well (w, "y"))) * 12.0f) % 12;
        return juce::String (force > 0 ? "PULL" : "PUSH") + " WELL " + juce::String (w + 1) + " (" + juce::String (juce::roundToInt (std::abs (force)))
               + " %, size " + juce::String (juce::roundToInt (proc.value (ids::well (w, "size")))) + " %) - "
               + (force > 0 ? "pulls every pitch under its glow towards " : "pushes every pitch under its glow away from ")
               + kNoteNames[pc] + " (the note on its ray), in each octave it touches. Drag = move (it glides). Wheel = force, "
                 "Shift + wheel = size. Double-click = remove. Right-click = flip / remove / automation.";
    }
    if (const int sd = hitSeed (s); sd >= 0)
        return "CHILD " + juce::String (sd + 1) + " - a variation GROW bred from the parent. Click = switch to it (everything glides "
               "there while you play). Click another child to compare; BACK returns to the parent.";
    if (onRing (f))
        return "TIME RING - the sample runs clockwise from 12 o'clock; dots = playing voices. Drag on it to draw the SPEED "
               "CURVE: outside = faster (up to 4x), inside = slower (down to 0.25x), the dotted circle = 1x. Right-click = "
               "ready-made shapes (slow -> fast, swell...). Double-click = flat. The CURVE knob sets how much of it applies.";
    if (f.getDistanceFromOrigin() < spiral::kRingIn)
    {
        const float sp = spiral::nearestS (f.x, f.y);
        const int midi = (int) std::lround (sp * 12.0f) + 12;
        const juce::String note = juce::String (kNoteNames[((midi % 12) + 12) % 12]) + juce::String (midi / 12 - 1);
        const double hz = spiral::hzOfS (sp);
        const juce::String where = note + " (" + (hz < 1000 ? juce::String (juce::roundToInt (hz)) + " Hz" : juce::String (hz / 1000.0, 1) + " kHz") + ")";
        switch (tool)
        {
            case Tool::stretch: return "STRETCH brush at " + where + " - painted pitches move slower than the rest of the sample "
                                       "(full paint = frozen) and smear into a cloud; wipe it and they rush back. Left-drag = paint, "
                                       "right-drag = wipe paint, wheel = brush size. A big brush covers the same note in nearby octaves.";
            case Tool::bright:  return "BRIGHT brush at " + where + " - painted pitches get louder (up to ~+10 dB) and sparkle "
                                       "(a soft copy an octave up). Left-drag = paint, right-drag = wipe paint, wheel = brush size.";
            case Tool::erase:   return "ERASE brush at " + where + " - painted pitches fade out (full paint = gone). Left-drag = paint, "
                                       "right-drag = wipe paint, wheel = brush size.";
            case Tool::pull:    return "PULL at " + where + " - click to drop a well that pulls nearby pitches towards " + kNoteNames[((midi % 12) + 12) % 12]
                                       + " (the note on this ray). Up to 4 wells.";
            case Tool::push:    return "PUSH at " + where + " - click to drop a well that pushes nearby pitches away from " + kNoteNames[((midi % 12) + 12) % 12]
                                       + " (a gap opens there). Up to 4 wells.";
        }
    }
    return kIntro;
}

// ---- animation ----------------------------------------------------------------------------------------------
void FieldView::tick()
{
    anim += 1.0 / 30.0;
    auto& eng = proc.getEngine();
    float sum = 0.0f;
    for (int d = 0; d < kDisplayBins; ++d)
    {
        const float lin = eng.display[(size_t) d].load (std::memory_order_relaxed);
        const float db = 20.0f * std::log10 (lin + 1.0e-9f);
        const float l = std::clamp ((db + 66.0f) / 60.0f, 0.0f, 1.0f);
        level[(size_t) d] = std::max (l, level[(size_t) d] * 0.82f);
        sum += level[(size_t) d];
    }
    loudness = loudness * 0.85f + 0.15f * std::min (1.0f, sum / 60.0f);
    for (int v = 0; v < Engine::kVoices; ++v)
    {
        const float p = eng.playhead[(size_t) v].load (std::memory_order_relaxed);
        auto& t = tails[(size_t) v];
        if (p < 0.0f) { t.clear(); continue; }
        t.insert (t.begin(), p);
        if (t.size() > 14) t.pop_back();
    }

    // Particles: dust that drifts along the spiral and gets caught by the wells.
    std::array<spiral::Well, kWells> wells;
    for (int w = 0; w < kWells; ++w)
        wells[(size_t) w] = { proc.value (ids::well (w, "x")), proc.value (ids::well (w, "y")),
                              proc.value (ids::well (w, "force")) / 100.0f, proc.value (ids::well (w, "size")) / 100.0f };
    for (auto& pt : particles)
    {
        if (pt.life <= 0.0f)
        {
            const float s = rng.nextFloat() * spiral::kOctaves;
            pt.p = { spiral::xOf (s) + (rng.nextFloat() - 0.5f) * 0.03f, spiral::yOf (s) + (rng.nextFloat() - 0.5f) * 0.03f };
            const float ang = 6.2831853f * s;
            pt.v = juce::Point<float> (std::cos (ang), -std::sin (ang)) * 0.0012f; // along the spiral (clockwise)
            pt.maxLife = pt.life = 2.0f + rng.nextFloat() * 4.0f;
            continue;
        }
        pt.life -= 1.0f / 30.0f;
        for (auto& w : wells)
        {
            if (std::abs (w.force) < 0.005f) continue;
            const auto d = juce::Point<float> (w.x, w.y) - pt.p;
            const float dist = std::max (0.01f, d.getDistanceFromOrigin());
            const float R = w.reach() * 1.6f;
            const float g = std::exp (-(dist * dist) / (R * R));
            const auto dir = d / dist;
            pt.v += dir * (0.0011f * w.force * g);
            pt.v += juce::Point<float> (-dir.y, dir.x) * (0.0006f * std::abs (w.force) * g); // swirl
            if (w.force > 0 && dist < 0.015f) pt.life = 0.0f;                                // swallowed
        }
        pt.v *= 0.95f;
        pt.p += pt.v;
        if (pt.p.getDistanceFromOrigin() > spiral::kRingIn - 0.01f) pt.life = 0.0f;
    }
    renderTrail();
    repaint();
}

void FieldView::renderTrail()
{
    if (! trail.isValid()) return;
    trail.multiplyAllAlphas (0.88f);
    juce::Graphics g (trail);
    for (int d = 0; d < kDisplayBins; ++d)
    {
        const float l = level[(size_t) d];
        if (l < 0.04f) continue;
        const float s = ((float) d + 0.5f) * spiral::kOctaves / kDisplayBins;
        const auto p = toScreen (spiral::xOf (s), spiral::yOf (s));
        const float r = 1.4f + 5.5f * l;
        const auto col = glowColour (l);
        if (l > 0.3f)
        {
            const float hr = r * 4.0f;
            g.setGradientFill (juce::ColourGradient (col.withAlpha (0.32f * l), p.x, p.y, col.withAlpha (0.0f), p.x + hr, p.y, true));
            g.fillEllipse (p.x - hr, p.y - hr, hr * 2, hr * 2);
        }
        g.setColour (col.withAlpha (0.25f + 0.75f * l));
        g.fillEllipse (p.x - r, p.y - r, r * 2, r * 2);
    }
}

// ---- drawing --------------------------------------------------------------------------------------------------
void FieldView::drawSpiralGuide (juce::Graphics& g)
{
    // 12 pitch-class rays + note names, then the spiral itself
    const float rIn = spiral::kInner * 0.7f, rOut = spiral::kOuter + 0.03f;
    for (int pc = 0; pc < 12; ++pc)
    {
        const float a = spiral::kTwoPi * (float) pc / 12.0f;
        const auto p0 = toScreen (rIn * std::sin (a), rIn * std::cos (a)), p1 = toScreen (rOut * std::sin (a), rOut * std::cos (a));
        g.setColour (kGuide.withAlpha (pc == 0 ? 0.55f : 0.22f));
        g.drawLine ({ p0, p1 }, pc == 0 ? 1.0f : 0.7f);
        const float rl = spiral::kOuter + 0.035f;
        const auto pl = toScreen ((rl + 0.0f) * std::sin (a), (rl + 0.0f) * std::cos (a));
        g.setColour (kDim.withAlpha (0.8f));
        g.setFont (th::sans (11.5f, pc == 0));
        g.drawText (kNoteNames[pc], juce::Rectangle<float> (30, 14).withCentre (pl), juce::Justification::centred);
    }
    juce::Path sp;
    for (int i = 0; i <= 1000; ++i)
    {
        const float s = (float) i / 1000.0f * spiral::kOctaves;
        const auto p = toScreen (spiral::xOf (s), spiral::yOf (s));
        if (i == 0) sp.startNewSubPath (p); else sp.lineTo (p);
    }
    g.setColour (kGuide.withAlpha (0.55f));
    g.strokePath (sp, juce::PathStrokeType (1.0f));
    // octave numbers where the spiral crosses 12 o'clock (C1 .. C9)
    g.setFont (th::sans (9.5f));
    for (int o = 1; o < spiral::kOctaves; ++o)
    {
        const auto p = toScreen (spiral::xOf ((float) o) + 0.012f, spiral::yOf ((float) o));
        g.setColour (kDim.withAlpha (0.35f));
        g.drawText ("C" + juce::String (o), juce::Rectangle<float> (22, 11).withPosition (p.x + 1, p.y - 11), juce::Justification::left);
    }
}

void FieldView::drawAverage (juce::Graphics& g)
{
    // the sample's mean spectrum, faint (where there is something to paint on)
    if (auto a = proc.getAnalysis())
        for (int d = 0; d < kDisplayBins; ++d)
        {
            const float l = a->average[(size_t) d];
            if (l < 0.15f) continue;
            const float s = ((float) d + 0.5f) * spiral::kOctaves / kDisplayBins;
            const auto p = toScreen (spiral::xOf (s), spiral::yOf (s));
            const float r = 0.8f + 2.2f * l;
            g.setColour (juce::Colour (0xff6c7bd9).withAlpha (0.08f + 0.25f * l * l));
            g.fillEllipse (p.x - r, p.y - r, r * 2, r * 2);
        }
}

void FieldView::drawPaint (juce::Graphics& g)
{
    // Paint = soft glowing ribbons along the spiral: a wide faint stroke + a thin bright core, width by amount.
    const float scale = pxPerUnit() / 372.0f;
    auto band = [&] (std::function<float (int)> amount, juce::Colour col, float maxW, bool dark)
    {
        for (int pass = 0; pass < 2; ++pass)
            for (int c = 0; c + 1 < spiral::kCells; ++c)
            {
                const float a = amount (c);
                if (a < 0.01f) continue;
                const auto p0 = toScreen (cellPos[(size_t) c]), p1 = toScreen (cellPos[(size_t) c + 1]);
                if (pass == 0)
                {
                    g.setColour ((dark ? juce::Colours::black : col).withAlpha ((dark ? 0.55f : 0.10f) * (0.4f + 0.6f * a)));
                    g.drawLine ({ p0, p1 }, (3.0f + maxW * a) * scale);
                }
                else
                {
                    g.setColour (col.withAlpha (0.25f + 0.5f * a));
                    g.drawLine ({ p0, p1 }, (0.8f + 1.6f * a) * scale);
                }
            }
    };
    auto& cv = proc.canvas;
    band ([&cv] (int c) { return cv.stretch[(size_t) c].load (std::memory_order_relaxed); }, kViolet, 14.0f, false);
    band ([&cv] (int c) { return std::max (0.0f, cv.tone[(size_t) c].load (std::memory_order_relaxed)); }, kGold, 12.0f, false);
    band ([&cv] (int c) { return std::max (0.0f, -cv.tone[(size_t) c].load (std::memory_order_relaxed)); }, kRed, 14.0f, true);
}

void FieldView::drawWells (juce::Graphics& g)
{
    const float px = pxPerUnit();
    for (int w = 0; w < kWells; ++w)
    {
        const float force = proc.value (ids::well (w, "force")) / 100.0f;
        if (std::abs (force) < 0.005f) continue;
        spiral::Well wl { proc.value (ids::well (w, "x")), proc.value (ids::well (w, "y")), force, proc.value (ids::well (w, "size")) / 100.0f };
        const auto c = toScreen (wl.x, wl.y);
        const float R = wl.reach() * px;
        const auto col = force > 0 ? kCyan : kMagenta;
        const float strength = std::abs (force);
        // the ray it pulls towards / pushes from (its pitch class)
        const float pc = spiral::pitchClassAt (wl.x, wl.y);
        const float a = spiral::kTwoPi * pc;
        g.setColour (col.withAlpha (0.10f + 0.12f * strength));
        g.drawLine ({ toScreen (spiral::kInner * 0.7f * std::sin (a), spiral::kInner * 0.7f * std::cos (a)),
                      toScreen ((spiral::kOuter + 0.02f) * std::sin (a), (spiral::kOuter + 0.02f) * std::cos (a)) }, 1.2f);
        // glow
        g.setGradientFill (juce::ColourGradient (col.withAlpha (0.30f * strength + 0.08f), c.x, c.y, col.withAlpha (0.0f), c.x + R * 1.4f, c.y, true));
        g.fillEllipse (c.x - R * 1.4f, c.y - R * 1.4f, R * 2.8f, R * 2.8f);
        // moving rings: inwards for pull, outwards for push
        for (int i = 0; i < 3; ++i)
        {
            float ph = (float) std::fmod (anim * (0.35 + 0.5 * strength) + i / 3.0, 1.0);
            if (force > 0) ph = 1.0f - ph;
            const float rr = R * (0.15f + 1.1f * ph);
            g.setColour (col.withAlpha (0.45f * (1.0f - ph) * (0.4f + 0.6f * strength)));
            g.drawEllipse (c.x - rr, c.y - rr, rr * 2, rr * 2, 1.2f);
        }
        // core
        const float core = 6.0f + 4.0f * strength;
        g.setColour (force > 0 ? juce::Colour (0xff02060c) : col.brighter (0.6f));
        g.fillEllipse (c.x - core, c.y - core, core * 2, core * 2);
        g.setColour (col);
        g.drawEllipse (c.x - core, c.y - core, core * 2, core * 2, 2.0f);
        g.setColour (force > 0 ? col : juce::Colour (0xff1a0614));
        g.setFont (th::sans (10.5f, true));
        g.drawText (juce::String (w + 1), juce::Rectangle<float> (core * 2, core * 2).withCentre (c), juce::Justification::centred);
    }
}

void FieldView::drawRing (juce::Graphics& g)
{
    const float px = pxPerUnit();
    const auto c = getLocalBounds().toFloat().getCentre();
    const float rIn = spiral::kRingIn * px, rOut = spiral::kRingOut * px, mid = 0.5f * (rIn + rOut), half = 0.5f * (rOut - rIn);
    juce::Path ring;
    ring.addEllipse (c.x - rOut, c.y - rOut, rOut * 2, rOut * 2);
    ring.addEllipse (c.x - rIn, c.y - rIn, rIn * 2, rIn * 2);
    ring.setUsingNonZeroWinding (false);
    g.setColour (juce::Colour (0xff0a1029).withAlpha (0.85f));
    g.fillPath (ring);
    g.setColour (kGuide.withAlpha (0.6f));
    g.drawEllipse (c.x - rOut, c.y - rOut, rOut * 2, rOut * 2, 1.0f);
    g.drawEllipse (c.x - rIn, c.y - rIn, rIn * 2, rIn * 2, 1.0f);

    auto at = [&c] (float t, float r) { const float a = spiral::kTwoPi * t; return juce::Point<float> (c.x + r * std::sin (a), c.y - r * std::cos (a)); };
    // the sample's loudness, as soft spokes from the inner edge
    if (auto a = proc.getAnalysis())
    {
        juce::Path env;
        for (int i = 0; i <= kEnvPoints; ++i)
        {
            const float t = (float) i / kEnvPoints, e = a->envelope[(size_t) (i % kEnvPoints)];
            const auto p = at (t, rIn + 1.0f + e * half * 1.1f);
            if (i == 0) env.startNewSubPath (p); else env.lineTo (p);
        }
        for (int i = kEnvPoints; i >= 0; --i) env.lineTo (at ((float) i / kEnvPoints, rIn + 1.0f));
        env.closeSubPath();
        g.setColour (juce::Colour (0xff3a57a8).withAlpha (0.28f));
        g.fillPath (env);
    }
    // 1x reference (dotted)
    for (int i = 0; i < 120; i += 2)
    {
        g.setColour (kDim.withAlpha (0.35f));
        g.drawLine ({ at ((float) i / 120.0f, mid), at ((float) (i + 1) / 120.0f, mid) }, 0.8f);
    }
    // the speed curve
    const float depth = proc.value (ids::curve) / 100.0f;
    juce::Path curve;
    constexpr int n = Canvas::kCurvePoints;
    for (int i = 0; i <= 256; ++i)
    {
        const float t = (float) i / 256.0f;
        const float v = proc.canvas.curveAt (t) * depth;
        const auto p = at (t, mid + v / 2.0f * half * 0.92f);
        if (i == 0) curve.startNewSubPath (p); else curve.lineTo (p);
    }
    juce::ignoreUnused (n);
    g.setColour (kMint.withAlpha (0.25f));
    g.strokePath (curve, juce::PathStrokeType (5.0f));
    g.setColour (kMint.withAlpha (0.9f));
    g.strokePath (curve, juce::PathStrokeType (1.6f));
    // playheads with comet tails
    for (auto& t : tails)
        for (size_t i = 0; i < t.size(); ++i)
        {
            const float v = proc.canvas.curveAt (t[i]) * depth;
            const auto p = at (t[i], mid + v / 2.0f * half * 0.92f);
            const float r = (i == 0 ? 5.0f : 4.0f * (1.0f - (float) i / (float) t.size()));
            g.setColour ((i == 0 ? juce::Colours::white : kCyan).withAlpha (i == 0 ? 1.0f : 0.5f * (1.0f - (float) i / (float) t.size())));
            g.fillEllipse (p.x - r, p.y - r, r * 2, r * 2);
        }
    // start marker (12 o'clock) + scale hints just left of it
    juce::Path tri;
    tri.addTriangle (c.x - 4.0f, c.y - rOut - 7.0f, c.x + 4.0f, c.y - rOut - 7.0f, c.x, c.y - rOut - 1.0f);
    g.setColour (kMint.withAlpha (0.8f));
    g.fillPath (tri);
    g.setFont (th::sans (9.0f));
    g.setColour (kDim);
    g.drawText ("4x", juce::Rectangle<float> (c.x - 34.0f, c.y - rOut + 5.0f - 5.0f, 26.0f, 10.0f), juce::Justification::right);
    g.drawText ("1x", juce::Rectangle<float> (c.x - 34.0f, c.y - mid - 5.0f, 26.0f, 10.0f), juce::Justification::right);
    g.drawText (th::u8 ("\xc2\xbcx"), juce::Rectangle<float> (c.x - 34.0f, c.y - rIn - 5.0f - 5.0f, 26.0f, 10.0f), juce::Justification::right);
}

void FieldView::drawSeeds (juce::Graphics& g)
{
    for (int i = 0; i < proc.numChildren(); ++i)
    {
        const auto b = seedBounds (i);
        const auto col = kSeedCol[i];
        const bool on = proc.adoptedChild() == i;
        const float pulse = 0.5f + 0.5f * (float) std::sin (anim * 2.2 + i * 1.3);
        g.setGradientFill (juce::ColourGradient (col.withAlpha (on ? 0.35f : 0.12f + 0.06f * pulse), b.getCentreX(), b.getCentreY(),
                                                 col.withAlpha (0.0f), b.getRight(), b.getCentreY(), true));
        g.fillEllipse (b);
        // a tiny spiral with the child's wells
        juce::Path sp;
        const auto c = b.getCentre();
        const float rr = b.getWidth() * 0.42f;
        for (int k = 0; k <= 200; ++k)
        {
            const float s = (float) k / 200.0f * spiral::kOctaves;
            const auto p = juce::Point<float> (c.x + spiral::xOf (s) * rr, c.y - spiral::yOf (s) * rr);
            if (k == 0) sp.startNewSubPath (p); else sp.lineTo (p);
        }
        g.setColour (col.withAlpha (on ? 0.9f : 0.5f));
        g.strokePath (sp, juce::PathStrokeType (on ? 1.3f : 0.9f));
        const auto& ch = proc.child (i);
        for (int w = 0; w < kWells; ++w)
        {
            const float f = ch.wells[(size_t) (w * 4 + 2)];
            if (std::abs (f) < 1.0f) continue;
            const auto p = juce::Point<float> (c.x + ch.wells[(size_t) (w * 4)] * rr, c.y - ch.wells[(size_t) (w * 4 + 1)] * rr);
            g.setColour (f > 0 ? kCyan : kMagenta);
            g.fillEllipse (p.x - 2.5f, p.y - 2.5f, 5.0f, 5.0f);
        }
        g.setColour (on ? juce::Colours::white : col);
        g.setFont (th::sans (12.0f, true));
        g.drawText (juce::String (i + 1), b.withHeight (14.0f).translated (0, b.getHeight() - 4.0f), juce::Justification::centred);
    }
}

void FieldView::paint (juce::Graphics& g)
{
    g.drawImageAt (background, 0, 0);
    drawAverage (g);
    drawPaint (g);
    // dust
    for (auto& pt : particles)
    {
        if (pt.life <= 0.0f) continue;
        const float a = std::min (1.0f, pt.life) * std::min (1.0f, (pt.maxLife - pt.life) * 2.0f);
        const auto p = toScreen (pt.p);
        g.setColour (juce::Colour (0xffbfd4ff).withAlpha (a * (0.25f + 0.45f * loudness)));
        g.fillEllipse (p.x - 1.0f, p.y - 1.0f, 2.0f, 2.0f);
    }
    g.drawImageAt (trail, 0, 0);
    drawWells (g);
    drawRing (g);
    drawSeeds (g);

    // brush / tool cursor
    if (mouseInside && drag != Drag::curve && mouseField.getDistanceFromOrigin() < spiral::kRingIn)
    {
        const auto p = toScreen (mouseField);
        const auto col = toolColour (tool);
        if (tool == Tool::pull || tool == Tool::push)
        {
            g.setColour (col.withAlpha (0.6f));
            g.drawEllipse (p.x - 8, p.y - 8, 16, 16, 1.2f);
        }
        else
        {
            const float r = brush * pxPerUnit();
            g.setColour (col.withAlpha (0.55f));
            g.drawEllipse (p.x - r, p.y - r, r * 2, r * 2, 1.0f);
        }
    }

    // loading / problems
    const auto centre = getLocalBounds().toFloat().getCentre();
    if (proc.isLoading())
    {
        const float r = 40.0f;
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, r, r, 0.0f, 0.0f, spiral::kTwoPi * std::max (0.03f, proc.loadProgress()), true);
        g.setColour (kCyan.withAlpha (0.9f));
        g.strokePath (arc, juce::PathStrokeType (3.0f));
        g.setColour (kText);
        g.setFont (th::sans (13.0f));
        g.drawText ("listening...", juce::Rectangle<float> (160, 20).withCentre (centre.translated (0, 58)), juce::Justification::centred);
    }
}

// ============================================================================ Look
Look::Look()
{
    setColour (juce::Slider::textBoxTextColourId, kText);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::ToggleButton::textColourId, kText);
    setColour (juce::ToggleButton::tickColourId, kCyan);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff0b0f20));
    setColour (juce::PopupMenu::textColourId, kText);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff22306a));
}

void Look::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
{
    const auto area = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (5.0f);
    const float r = std::min (area.getWidth(), area.getHeight()) * 0.5f;
    const auto c = area.getCentre();
    const float thick = std::max (3.0f, r * 0.13f);
    const float angle = start + pos * (end - start);
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float from = bipolar ? (start + end) * 0.5f : start;
    const auto col = s.getProperties().contains ("col") ? juce::Colour ((juce::uint32) (juce::int64) s.getProperties()["col"]) : kCyan;
    juce::Path track, value;
    track.addCentredArc (c.x, c.y, r - thick * 0.5f, r - thick * 0.5f, 0.0f, start, end, true);
    g.setColour (juce::Colour (0xff1a2244));
    g.strokePath (track, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    value.addCentredArc (c.x, c.y, r - thick * 0.5f, r - thick * 0.5f, 0.0f, std::min (from, angle), std::max (from, angle), true);
    g.setColour (col.withAlpha (0.25f));
    g.strokePath (value, juce::PathStrokeType (thick * 2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (s.isMouseOverOrDragging() ? col.brighter (0.3f) : col);
    g.strokePath (value, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const juce::Point<float> tip (c.x + std::sin (angle) * (r - thick * 1.6f), c.y - std::cos (angle) * (r - thick * 1.6f));
    g.setColour (kText);
    g.fillEllipse (tip.x - 2.5f, tip.y - 2.5f, 5.0f, 5.0f);
}

void Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const auto col = b.getProperties().contains ("col") ? juce::Colour ((juce::uint32) (juce::int64) b.getProperties()["col"]) : kCyan;
    const bool on = b.getToggleState();
    if (on)
    {
        g.setColour (col.withAlpha (0.22f));
        g.fillRoundedRectangle (r, 6.0f);
    }
    else
    {
        g.setColour (juce::Colour (0xff0d1226).withAlpha (b.isEnabled() ? 1.0f : 0.5f));
        g.fillRoundedRectangle (r, 6.0f);
    }
    g.setColour (col.withAlpha (! b.isEnabled() ? 0.15f : (on ? 0.95f : (over ? 0.6f : 0.32f))));
    g.drawRoundedRectangle (r, 6.0f, down ? 2.0f : 1.2f);
}

void Look::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setColour (kText.withAlpha (b.isEnabled() ? (b.getToggleState() ? 1.0f : 0.85f) : 0.3f));
    g.setFont (th::sans (b.getHeight() > 34 ? 16.0f : 12.0f, true));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
}

void Look::drawTickBox (juce::Graphics& g, juce::Component&, float x, float y, float w, float h, bool ticked, bool, bool, bool)
{
    const auto r = juce::Rectangle<float> (x, y, w, h).reduced (2.0f);
    g.setColour (kCyan.withAlpha (0.5f));
    g.drawRoundedRectangle (r, 3.0f, 1.2f);
    if (ticked)
    {
        g.setColour (kCyan);
        g.fillRoundedRectangle (r.reduced (3.0f), 2.0f);
    }
}

// ============================================================================ Editor
NebulaEditor::NebulaEditor (NebulaProcessor& p) : AudioProcessorEditor (p), proc (p), field (p)
{
    addAndMakeVisible (field);
    field.onHelp = [this] (const juce::String& t) { setHelp (t); };

    addKnob (ids::speed, "SPEED", "SPEED - how fast the sample plays, without changing its pitch. 1x = as recorded, 0 = frozen on the "
                                  "spot (it keeps sounding), 4x = fast. Works on held notes.");
    addKnob (ids::curve, "CURVE", "CURVE - how much of the speed curve (drawn on the outer ring) applies. 0 = ignore it, 100 % = as drawn. "
                                  "Turn it while playing to morph between steady and curved time.");
    addKnob (ids::cloud, "CLOUD", "CLOUD - 0 = clear (tones stay clean when slowed down, drums keep their punch). Up = the sound "
                                  "dissolves into a shimmering cloud: phases are scrambled and the spectrum is smoothed over time. "
                                  "100 % + slow SPEED = the classic endless-stretch texture.");
    addKnob (ids::tune, "TUNE", "TUNE - transpose in semitones (on top of the key you play; C4 = original pitch). Glides on held notes.");
    addKnob (ids::paint, "PAINT", "PAINT - how strongly everything painted on the spiral acts (0 = as if nothing was painted). "
                                  "Automate it to fade the painting in and out.");
    addKnob (ids::release, "RELEASE", "RELEASE - how long a note fades after you let go.");
    addKnob (ids::wild, "WILD", "WILD - how far GROW's children wander from their parent: low = small variations, high = surprises.");
    addKnob (ids::out, "VOLUME", "VOLUME - output level in dB.");
    for (auto& k : knobs)
    {
        if (k->id == ids::cloud) k->slider->getProperties().set ("col", (juce::int64) kViolet.getARGB());
        if (k->id == ids::curve || k->id == ids::speed) k->slider->getProperties().set ("col", (juce::int64) kMint.getARGB());
        if (k->id == ids::paint) k->slider->getProperties().set ("col", (juce::int64) kGold.getARGB());
        if (k->id == ids::wild) k->slider->getProperties().set ("col", (juce::int64) kSeedCol[3].getARGB());
    }

    const char* toolNames[5] = { "STRETCH", "BRIGHT", "ERASE", "PULL", "PUSH" };
    const char* toolHelp[5] = {
        "STRETCH brush - painted pitches lag behind the rest of the sample (full = frozen) and smear. Paint on the spiral.",
        "BRIGHT brush - painted pitches get louder and sparkle (an octave-up shimmer). Paint on the spiral.",
        "ERASE brush - painted pitches fade away (full = gone). Paint on the spiral.",
        "PULL - click on the spiral to drop a well that pulls nearby pitches towards the note on its ray.",
        "PUSH - click on the spiral to drop a well that pushes nearby pitches away from the note on its ray." };
    for (int i = 0; i < 5; ++i)
    {
        auto& b = toolButtons[(size_t) i];
        b.setButtonText (toolNames[i]);
        b.setLookAndFeel (&look);
        b.getProperties().set ("col", (juce::int64) toolColour ((Tool) i).getARGB());
        b.onClick = [this, i] { selectTool ((Tool) i); };
        addAndMakeVisible (b);
        helpFor[&b] = toolHelp[i];
        b.addMouseListener (this, false);
    }
    selectTool (Tool::bright);

    auto setupButton = [this] (juce::Button& b, juce::Colour col, const juce::String& help)
    {
        b.setLookAndFeel (&look);
        b.getProperties().set ("col", (juce::int64) col.getARGB());
        addAndMakeVisible (b);
        helpFor[&b] = help;
        b.addMouseListener (this, false);
    };
    setupButton (loadButton, kCyan, "LOAD - pick a sample (wav, aiff, flac, ogg, mp3; up to 60 s). Or drag a file onto Nebula.");
    setupButton (playButton, kMint, "PLAY - hold C4 (the original pitch) without a keyboard; click again to let go.");
    setupButton (clearButton, kRed, "CLEAR PAINT - removes all stretch / bright / erase paint (wells and the curve stay).");
    setupButton (growButton, kSeedCol[3], "GROW - breeds 4 variations of what you hear now (wells, paint, cloud, speed, speed curve). "
                                          "They appear as glowing seeds in the corners of the field: click one to switch to it. "
                                          "GROW again breeds from the one you picked. WILD = how different they are.");
    setupButton (backButton, kSeedCol[1], "BACK - return to the parent (the sound before the last GROW).");
    loadButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a sample", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) proc.loadFile (fc.getResult()); });
    };
    playButton.setClickingTogglesState (false);
    playButton.onClick = [this] { proc.setPreview (! proc.isPreviewing()); };
    clearButton.onClick = [this] { proc.canvas.clearPaint(); };
    growButton.onClick = [this] { proc.grow(); };
    backButton.onClick = [this] { proc.backToParent(); };

    loopButton.setLookAndFeel (&look);
    loopButton.setHostParam (proc.apvts.getParameter (ids::loop));
    loopAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, ids::loop, loopButton);
    addAndMakeVisible (loopButton);
    helpFor[&loopButton] = "LOOP - on: the sample wraps around and plays as long as you hold the note. Off: it plays once and fades.";
    loopButton.addMouseListener (this, false);

    helpText = kIntro;
    setSize (kEdW, kEdH);
    startTimerHz (30);
}

NebulaEditor::~NebulaEditor()
{
    for (auto& k : knobs) k->slider->setLookAndFeel (nullptr);
    for (auto& b : toolButtons) b.setLookAndFeel (nullptr);
    for (juce::Button* b : std::initializer_list<juce::Button*> { &loadButton, &playButton, &clearButton, &growButton, &backButton, &loopButton })
        b->setLookAndFeel (nullptr);
}

void NebulaEditor::addKnob (const juce::String& id, const juce::String& title, const juce::String& help)
{
    auto k = std::make_unique<Knob>();
    k->id = id;
    k->title = title;
    k->help = help;
    k->slider = std::make_unique<pvst::HostSlider> (juce::Slider::RotaryVerticalDrag, juce::Slider::TextBoxBelow);
    k->slider->setHostParam (proc.apvts.getParameter (id));
    k->slider->setLookAndFeel (&look);
    k->slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
    k->slider->setMouseDragSensitivity (220);
    addAndMakeVisible (*k->slider);
    k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, *k->slider);
    if (auto* prm = proc.apvts.getParameter (id))
        k->slider->setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    const juce::String kid = id;
    k->slider->textFromValueFunction = [kid] (double v)
    {
        if (kid == ids::speed) return v < 0.0005 ? juce::String ("frozen") : juce::String (v, 2) + "x";
        if (kid == ids::tune) return (v > 0.005 ? "+" : "") + juce::String (v, 2) + " st";
        if (kid == ids::release) return juce::String (v, 2) + " s";
        if (kid == ids::out) return (v > 0.05 ? "+" : "") + juce::String (v, 1) + " dB";
        return juce::String (juce::roundToInt (v)) + " %";
    };
    k->slider->valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("-0123456789.").getDoubleValue(); };
    k->slider->updateText();
    helpFor[k->slider.get()] = help;
    k->slider->addMouseListener (this, true);
    knobs.push_back (std::move (k));
}

void NebulaEditor::selectTool (Tool t)
{
    field.tool = t;
    for (int i = 0; i < 5; ++i) toolButtons[(size_t) i].setToggleState ((int) t == i, juce::dontSendNotification);
}

void NebulaEditor::mouseMove (const juce::MouseEvent& e)
{
    for (auto* c = e.eventComponent; c != nullptr && c != this; c = c->getParentComponent())
        if (auto it = helpFor.find (c); it != helpFor.end()) { setHelp (it->second); return; }
}

void NebulaEditor::setHelp (const juce::String& t)
{
    if (t == helpText) return;
    helpText = t;
    repaint (kPanelX, 600, kEdW - kPanelX, kEdH - 600);
}

bool NebulaEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3")) return true;
    return false;
}

void NebulaEditor::filesDropped (const juce::StringArray& files, int, int)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3")) { proc.loadFile (juce::File (f)); return; }
}

void NebulaEditor::timerCallback()
{
    field.tick();
    playButton.setToggleState (proc.isPreviewing(), juce::dontSendNotification);
    backButton.setEnabled (proc.hasParent());
    juce::String line;
    if (auto a = proc.getAnalysis())
    {
        line = juce::String::fromUTF8 (a->name.c_str());
        if (! a->isDemo) line << "   " << juce::String (a->seconds(), 1) << " s" << (a->truncated ? " (first 60 s)" : "");
    }
    if (proc.isLoading()) line = "Loading... " + juce::String (juce::roundToInt (proc.loadProgress() * 100.0f)) + " %";
    if (const auto pr = proc.getProblem(); pr.isNotEmpty()) line << "\n" << pr;
    if (line != sampleLine) { sampleLine = line; repaint (kPanelX, 44, kEdW - kPanelX, 48); }
}

void NebulaEditor::resized()
{
    field.setBounds (8, 8, kFieldSize, kFieldSize);
    const int x0 = kPanelX + 4, colW = 96;
    loadButton.setBounds (x0, 96, 92, 28);
    playButton.setBounds (x0 + 98, 96, 92, 28);
    loopButton.setBounds (x0 + 200, 96, 80, 28);
    for (int i = 0; i < 3; ++i) toolButtons[(size_t) i].setBounds (x0 + i * 98, 160, 92, 30);
    toolButtons[3].setBounds (x0, 196, 92, 30);
    toolButtons[4].setBounds (x0 + 98, 196, 92, 30);
    clearButton.setBounds (x0 + 196, 196, 92, 30);
    growButton.setBounds (x0, 250, 190, 40);
    backButton.setBounds (x0 + 196, 250, 92, 40);
    const juce::String order[] = { ids::speed, ids::curve, ids::cloud, ids::tune, ids::paint, ids::release, ids::wild, ids::out };
    for (int i = 0; i < 8; ++i)
        for (auto& k : knobs)
            if (k->id == order[i])
                k->slider->setBounds (x0 + (i % 3) * colW, 324 + (i / 3) * 96, 90, 78);
}

void NebulaEditor::paint (juce::Graphics& g)
{
    g.fillAll (kPanel);
    g.setColour (kGuide.withAlpha (0.5f));
    g.drawRect (field.getBounds().expanded (1), 1);
    const int x0 = kPanelX + 4;
    g.setColour (kText);
    g.setFont (th::sans (26.0f, true));
    g.drawText ("NEBULA", x0, 10, 200, 32, juce::Justification::left);
    g.setColour (kDim);
    g.setFont (th::sans (11.0f));
    g.drawText ("v" + juce::String (kVersion) + "  build " + juce::String (PVST_BUILD_NUMBER) + " (" + juce::String (PVST_GIT_HASH) + ")",
                x0 + 130, 22, 170, 14, juce::Justification::right);
    g.setColour (kText.withAlpha (0.85f));
    g.setFont (th::sans (12.5f));
    g.drawFittedText (sampleLine, x0, 46, kEdW - x0 - 10, 44, juce::Justification::topLeft, 3);
    g.setColour (kDim);
    g.setFont (th::sans (11.0f, true));
    g.drawText ("PAINT  /  WELLS", x0, 140, 200, 16, juce::Justification::left);
    g.drawText ("VARIATIONS", x0, 232, 200, 16, juce::Justification::left);
    g.drawText ("SOUND", x0, 304, 200, 16, juce::Justification::left);
    // knob titles
    g.setFont (th::sans (11.0f, true));
    for (auto& k : knobs)
    {
        g.setColour (kText.withAlpha (0.8f));
        const auto b = k->slider->getBounds();
        g.drawText (k->title, b.getX(), b.getBottom() - 2, b.getWidth(), 14, juce::Justification::centred);
    }
    // help
    const juce::Rectangle<int> help (x0, 628, kEdW - x0 - 10, kEdH - 628 - 10);
    g.setColour (juce::Colour (0xff0b1020));
    g.fillRoundedRectangle (help.toFloat(), 6.0f);
    g.setColour (kText.withAlpha (0.85f));
    g.setFont (th::sans (12.0f));
    g.drawFittedText (helpText, help.reduced (8), juce::Justification::topLeft, 10, 1.0f);
}
