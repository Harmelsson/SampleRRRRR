#include "PluginEditor.h"
#include "ui/Theme.h"

namespace th = pvst::theme;

namespace
{
constexpr int kW = 1240, kH = 840; // v0.2: four knob columns + NOTES / FREEZE
constexpr int kPanelX = 742; // knob panel
const juce::Colour kCyan { 0xff7fe8ff }, kViolet { 0xffb48cff }, kDeep { 0xff070914 }, kAccent { 0xff8fd8ff };
const char* kIntro = "Click in the bowl = drop a pebble. Hold = keep stirring (STIR). Drag = draw through the water. Drag and let go "
                     "while moving = a wave in that direction (along a ray: one note through its octaves). MIDI notes drop pebbles at "
                     "their place on the spiral. Hover anything for help.";
constexpr double kTwoPi = 6.283185307179586;
} // namespace

namespace ripple
{
// ============================================================================ BowlView
BowlView::BowlView (RippleProcessor& p) : proc (p) {}

juce::String BowlView::noteName (double hz)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int n = (int) std::lround (69.0 + 12.0 * std::log2 (hz / 440.0));
    return juce::String (names[((n % 12) + 12) % 12]) + juce::String (n / 12 - 1);
}

juce::Point<float> BowlView::toScreen (juce::Point<float> f) const
{
    const auto b = getLocalBounds().toFloat();
    const float r = std::min (b.getWidth(), b.getHeight()) * 0.5f - 30.0f;
    return { b.getCentreX() + f.x * r, b.getCentreY() - f.y * r };
}

juce::Point<float> BowlView::toField (juce::Point<float> s) const
{
    const auto b = getLocalBounds().toFloat();
    const float r = std::min (b.getWidth(), b.getHeight()) * 0.5f - 30.0f;
    return { (s.x - b.getCentreX()) / r, (b.getCentreY() - s.y) / r };
}

void BowlView::resized()
{
    rebuildBackground();
    rimShape = -1;
    spiral.clear();
    for (int i = 0; i <= 9 * 96; ++i)
    {
        const auto p = toScreen (Geo::posOfOct (i / 96.0));
        if (i == 0) spiral.startNewSubPath (p); else spiral.lineTo (p);
    }
}

void BowlView::rebuildBackground()
{
    const int w = std::max (1, getWidth()), h = std::max (1, getHeight());
    background = juce::Image (juce::Image::RGB, w, h, true);
    juce::Graphics g (background);
    const auto c = getLocalBounds().toFloat().getCentre();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0d1030), c, juce::Colour (0xff020208), { 0.0f, 0.0f }, true));
    g.fillAll();
    // Nebula clouds (fixed seed: the same sky every time).
    juce::Random rnd (20261220);
    const juce::Colour neb[] = { juce::Colour (0xff3a1f6e), juce::Colour (0xff12456a), juce::Colour (0xff4a1748), juce::Colour (0xff163a5a) };
    for (int i = 0; i < 9; ++i)
    {
        const juce::Point<float> p (rnd.nextFloat() * (float) w, rnd.nextFloat() * (float) h);
        const float r = (0.15f + 0.3f * rnd.nextFloat()) * (float) std::min (w, h);
        const auto col = neb[i % 4];
        g.setGradientFill (juce::ColourGradient (col.withAlpha (0.32f), p, col.withAlpha (0.0f), p.translated (r, 0), true));
        g.fillEllipse (p.x - r, p.y - r, 2 * r, 2 * r);
    }
    for (int i = 0; i < 420; ++i)
    {
        const float x = rnd.nextFloat() * (float) w, y = rnd.nextFloat() * (float) h;
        const float s = rnd.nextFloat();
        const float size = s > 0.97f ? 2.2f : (s > 0.85f ? 1.4f : 0.9f);
        const auto col = (i % 7 == 0 ? kViolet : (i % 5 == 0 ? kCyan : juce::Colours::white)).withAlpha (0.25f + 0.6f * rnd.nextFloat());
        g.setColour (col);
        g.fillEllipse (x, y, size, size);
        if (s > 0.985f)
        {
            g.setColour (col.withAlpha (0.25f));
            g.drawLine (x - 5, y + 1, x + 7, y + 1, 0.6f);
            g.drawLine (x + 1, y - 5, x + 1, y + 7, 0.6f);
        }
    }
}

void BowlView::rebuildRim (int shape)
{
    rimShape = shape;
    rim.clear();
    for (int i = 0; i <= 360; ++i)
    {
        const float a = (float) i / 360.0f * (float) kTwoPi;
        const float dx = std::sin (a), dy = std::cos (a);
        float lo = 0.0f, hi = 1.2f; // bisection for the rim along this ray
        for (int k = 0; k < 24; ++k)
        {
            const float m = 0.5f * (lo + hi);
            if (Geo::inside (shape, dx * m, dy * m) > 0) lo = m; else hi = m;
        }
        const auto p = toScreen ({ dx * lo, dy * lo });
        if (i == 0) rim.startNewSubPath (p); else rim.lineTo (p);
    }
    rim.closeSubPath();
}

void BowlView::updateWaterImage()
{
    auto& eng = proc.getEngine();
    const int idx = eng.displayIndex.load (std::memory_order_acquire);
    const auto& U = eng.dispU[(size_t) idx];
    const auto& E = eng.dispE[(size_t) idx];
    // Auto-exposure: the brightest ripple sets the scale (slowly), so faint rings stay visible and big
    // splashes don't blow out.
    float mx = 0.0f;
    for (auto v : E) mx = std::max (mx, v);
    const float amp = std::sqrt (mx);
    displayMax = std::max ({ 2.0e-3f, amp, displayMax * 0.985f });
    const float inv = 1.0f / displayMax;
    const int shape = juce::roundToInt (proc.value (ids::shape));
    juce::Image::BitmapData bd (water, juce::Image::BitmapData::writeOnly);
    for (int j = 0; j < kG; ++j)
        for (int i = 0; i < kG; ++i)
        {
            const size_t k = Field::idx (i, kG - 1 - j); // image rows go down, field y goes up
            const float x = Geo::fromGrid ((float) i), y = Geo::fromGrid ((float) (kG - 1 - j));
            const float in = Geo::inside (shape, x, y);
            if (in < -0.01f) { bd.setPixelColour (i, j, juce::Colours::transparentBlack); continue; }
            const float u = juce::jlimit (-1.0f, 1.0f, U[k] * inv * 1.4f);
            const float e = std::sqrt (std::max (0.0f, E[k])) * inv;
            const float glow = std::pow (juce::jlimit (0.0f, 1.0f, e), 0.6f);
            // Calm water = a faint dark-blue sheet; crests cyan -> white, troughs violet.
            juce::Colour col = juce::Colour (0xff0a1840).withAlpha (0.35f);
            if (u > 0) col = col.interpolatedWith (kCyan.interpolatedWith (juce::Colours::white, u * u), std::min (1.0f, 0.15f + u));
            else col = col.interpolatedWith (kViolet, std::min (1.0f, 0.15f - u * 0.9f));
            col = col.withMultipliedAlpha (0.35f + 0.65f * std::max (glow, std::abs (u)));
            if (in < 0.0f) col = col.withMultipliedAlpha (1.0f + in * 100.0f);
            bd.setPixelColour (i, j, col);
        }
    // Spiral sparkle: each semitone glows by what it is actually playing (v0.2: the engine's own level, so NOTES
    // masking and the arc listening show exactly).
    float smax = 1.0e-4f;
    for (auto& a : eng.siteLevel) smax = std::max (smax, a.load (std::memory_order_relaxed));
    siteMax = std::max ({ 1.0e-4f, smax, siteMax * 0.99f });
    for (size_t s = 0; s < siteGlow.size(); ++s)
    {
        const float v = std::sqrt (eng.siteLevel[s].load (std::memory_order_relaxed) / siteMax);
        siteGlow[s] = std::max (juce::jlimit (0.0f, 1.0f, v), siteGlow[s] * 0.86f);
    }
}

void BowlView::tick()
{
    animPhase += 1.0 / 60.0;
    const int c = proc.getEngine().displayCounter.load();
    if (c != lastCounter) { lastCounter = c; updateWaterImage(); }
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    trail.erase (std::remove_if (trail.begin(), trail.end(), [now] (const TrailPoint& t) { return now - t.t > 0.6; }), trail.end());
    repaint();
}

void BowlView::paint (juce::Graphics& g)
{
    if (background.isValid()) g.drawImageAt (background, 0, 0);
    const int shape = juce::roundToInt (proc.value (ids::shape));
    if (shape != rimShape) rebuildRim (shape);

    const auto c = toScreen ({ 0, 0 });
    const float R = toScreen ({ 1, 0 }).x - c.x;

    // Bowl glow + water.
    g.saveState();
    g.reduceClipRegion (rim);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff101a44).withAlpha (0.55f), c, juce::Colour (0xff050814).withAlpha (0.4f),
                                             c.translated (R, 0), true));
    g.fillPath (rim);
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImage (water, juce::Rectangle<float> (c.x - R, c.y - R, 2 * R, 2 * R));
    g.restoreState();

    // Rim: soft layered glow.
    for (int i = 4; i >= 1; --i)
    {
        g.setColour (kAccent.withAlpha (0.05f * (float) (5 - i)));
        g.strokePath (rim, juce::PathStrokeType ((float) i * 3.0f));
    }
    g.setColour (kAccent.withAlpha (0.8f));
    g.strokePath (rim, juce::PathStrokeType (1.2f));

    // Spiral (faint) + the C ray + semitone sparkles + labels, all turned by SWIRL.
    auto& eng = proc.getEngine();
    const double swirl = eng.swirlOut.load (std::memory_order_relaxed);
    auto rp = [&] (juce::Point<float> f) { return toScreen (Engine::rotate (f, swirl)); };
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.strokePath (spiral, juce::PathStrokeType (1.0f), juce::AffineTransform::rotation ((float) swirl, c.x, c.y));
    {
        const float dashes[] = { 2.0f, 5.0f };
        juce::Path ray, dashed;
        ray.startNewSubPath (c);
        ray.lineTo (rp ({ 0, 0.99f }));
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, ray, dashes, 2);
        g.setColour (kCyan.withAlpha (0.22f));
        g.fillPath (dashed);
    }
    for (size_t s = 0; s < siteGlow.size(); ++s)
    {
        const double hz = Geo::noteHz ((double) Engine::kFirstSite + (double) s);
        if (hz > 17000.0) break;
        const auto p = rp (Geo::pos (hz));
        const float v = siteGlow[s];
        const float allowed = eng.noteMaskOut[s % 12].load (std::memory_order_relaxed);
        const bool isC = (s % 12) == 0;
        const float base = (isC ? 0.35f : 0.16f) * (0.35f + 0.65f * allowed);
        const float rad = 1.3f + 4.5f * v;
        if (v > 0.03f)
        {
            g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.8f * v), p, kCyan.withAlpha (0.0f), p.translated (rad * 3, 0), true));
            g.fillEllipse (p.x - rad * 3, p.y - rad * 3, rad * 6, rad * 6);
        }
        g.setColour (juce::Colours::white.withAlpha (std::min (1.0f, base + v)));
        g.fillEllipse (p.x - rad * 0.5f, p.y - rad * 0.5f, rad, rad);
    }
    // Octave labels on the C ray, pitch names around the outside (bright = allowed to sound by NOTES).
    g.setFont (th::sans (10.5f));
    for (int o = 1; o <= 9; ++o)
    {
        const auto p = rp (Geo::pos (Geo::noteHz (12.0 * (o + 1))));
        g.setColour (kCyan.withAlpha (0.55f));
        g.drawText ("C" + juce::String (o), juce::Rectangle<float> (p.x + 4, p.y - 7, 24, 14), juce::Justification::centredLeft);
    }
    static const char* pcs[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    g.setFont (th::sans (12.0f, true));
    for (int k = 0; k < 12; ++k)
    {
        const float a = (float) k / 12.0f * (float) kTwoPi;
        const auto p = rp ({ 1.05f * std::sin (a), 1.05f * std::cos (a) });
        const float allowed = eng.noteMaskOut[(size_t) k].load (std::memory_order_relaxed);
        g.setColour ((k == 0 ? kCyan : juce::Colours::white).withAlpha ((k == 0 ? 0.35f : 0.2f) + 0.6f * allowed));
        g.drawText (pcs[k], juce::Rectangle<float> (p.x - 14, p.y - 8, 28, 16), juce::Justification::centred);
    }

    // FREEZE: an icy sheet over the water.
    if (proc.value (ids::freeze) > 0.5f)
    {
        g.saveState();
        g.reduceClipRegion (rim);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffdff6ff).withAlpha (0.10f), c, juce::Colour (0xffbfe8ff).withAlpha (0.22f),
                                                 c.translated (R, 0), true));
        g.fillPath (rim);
        juce::Random cr (7);
        g.setColour (juce::Colours::white.withAlpha (0.16f));
        for (int i = 0; i < 26; ++i) // frost cracks
        {
            const float a = cr.nextFloat() * (float) kTwoPi, r0 = 0.2f + 0.7f * cr.nextFloat(), len = 0.05f + 0.12f * cr.nextFloat();
            const auto p0 = toScreen ({ r0 * std::sin (a), r0 * std::cos (a) });
            const float b = a + (cr.nextFloat() - 0.5f) * 2.0f;
            g.drawLine ({ p0, p0 + juce::Point<float> (std::sin (b), -std::cos (b)) * (len * R) }, 1.0f);
        }
        g.restoreState();
        g.setColour (juce::Colour (0xffdff6ff).withAlpha (0.8f));
        g.setFont (th::sans (13.0f, true).withExtraKerningFactor (0.3f));
        g.drawText ("FROZEN", juce::Rectangle<float> (c.x - 60, c.y + R * 0.55f, 120, 18), juce::Justification::centred);
    }

    // Held notes + the finger: glowing points.
    for (size_t i = 0; i < (size_t) Engine::kSources; ++i)
    {
        const float env = eng.srcEnv[i].load();
        if (env < 0.01f) continue;
        const auto p = toScreen ({ eng.srcX[i].load(), eng.srcY[i].load() });
        const float pulse = 0.75f + 0.25f * (float) std::sin (animPhase * 7.0 + (double) i);
        const float r = 5.0f + 9.0f * env * pulse;
        const auto col = i == (size_t) Engine::kFinger ? juce::Colour (0xffffe6a8) : kCyan;
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.9f), p, col.withAlpha (0.0f), p.translated (r * 2.2f, 0), true));
        g.fillEllipse (p.x - r * 2.2f, p.y - r * 2.2f, r * 4.4f, r * 4.4f);
        g.setColour (juce::Colours::white);
        g.fillEllipse (p.x - 2.5f, p.y - 2.5f, 5.0f, 5.0f);
    }

    // The drag trail.
    if (trail.size() > 1)
    {
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        for (size_t i = 1; i < trail.size(); ++i)
        {
            const float age = (float) (now - trail[i].t) / 0.6f;
            g.setColour (juce::Colour (0xffffe6a8).withAlpha (juce::jlimit (0.0f, 0.8f, 0.8f * (1.0f - age))));
            g.drawLine ({ trail[i - 1].p, trail[i].p }, 2.5f * (1.0f - age) + 0.5f);
        }
    }
}

void BowlView::mouseMove (const juce::MouseEvent& e)
{
    if (! onHelp) return;
    const auto f = toField (e.position);
    const int shape = juce::roundToInt (proc.value (ids::shape));
    if (Geo::inside (shape, f.x, f.y) <= 0.0f) { onHelp (kIntro); return; }
    const double hz = Geo::nearestHz (f.x, f.y);
    onHelp ("Here: " + noteName (hz) + " (" + (hz < 1000 ? juce::String (juce::roundToInt (hz)) + " Hz" : juce::String (hz / 1000.0, 1) + " kHz")
            + "). " + kIntro);
}

void BowlView::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isLeftButtonDown()) return;
    const auto f = toField (e.position);
    dragging = true;
    trail.clear();
    trail.push_back ({ e.position, juce::Time::getMillisecondCounterHiRes() * 0.001 });
    // Shift = a soft pebble.
    proc.pushUiEvent ({ RippleProcessor::UiEventType::FingerDown, f.x, f.y, e.mods.isShiftDown() ? 0.35f : 0.8f, 0.0f });
}

void BowlView::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging) return;
    const auto f = toField (e.position);
    trail.push_back ({ e.position, juce::Time::getMillisecondCounterHiRes() * 0.001 });
    proc.pushUiEvent ({ RippleProcessor::UiEventType::FingerMove, f.x, f.y, 0.0f, 0.0f });
}

void BowlView::mouseUp (const juce::MouseEvent& e)
{
    if (! dragging) return;
    dragging = false;
    // Finger speed over the last ~80 ms (field units per second) decides the flick.
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    float vx = 0.0f, vy = 0.0f;
    for (const auto& t : trail)
        if (now - t.t < 0.08)
        {
            const double dt = std::max (0.01, now - t.t);
            const auto a = toField (t.p), b = toField (e.position);
            vx = (float) ((b.x - a.x) / dt); vy = (float) ((b.y - a.y) / dt);
            break;
        }
    proc.pushUiEvent ({ RippleProcessor::UiEventType::FingerUp, 0.0f, 0.0f, vx, vy });
}

// ============================================================================ look
KnobLook::KnobLook()
{
    setColour (juce::Slider::textBoxTextColourId, th::text());
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::TextButton::textColourOffId, th::text());
    setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0b0f22));
    setColour (juce::ComboBox::outlineColourId, kAccent.withAlpha (0.4f));
    setColour (juce::ComboBox::textColourId, th::text());
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff0b0f22));
}

void KnobLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
{
    const auto area = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.0f);
    const float r = std::min (area.getWidth(), area.getHeight()) * 0.5f;
    const auto c = area.getCentre();
    const float thick = std::max (3.0f, r * 0.13f);
    const float angle = start + pos * (end - start);
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float from = bipolar ? (start + end) * 0.5f : start;
    const auto col = s.getProperties().contains ("col") ? juce::Colour ((juce::uint32) (juce::int64) s.getProperties()["col"]) : kAccent;

    // A faint halo, then the track and the value arc.
    g.setGradientFill (juce::ColourGradient (col.withAlpha (0.10f + (s.isMouseOverOrDragging() ? 0.08f : 0.0f)), c, col.withAlpha (0.0f),
                                             c.translated (r * 1.3f, 0), true));
    g.fillEllipse (c.x - r * 1.3f, c.y - r * 1.3f, r * 2.6f, r * 2.6f);
    juce::Path track, value;
    track.addCentredArc (c.x, c.y, r - thick * 0.5f, r - thick * 0.5f, 0.0f, start, end, true);
    g.setColour (juce::Colour (0xff1a2040));
    g.strokePath (track, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    value.addCentredArc (c.x, c.y, r - thick * 0.5f, r - thick * 0.5f, 0.0f, std::min (from, angle), std::max (from, angle), true);
    g.setColour (col.withAlpha (0.35f));
    g.strokePath (value, juce::PathStrokeType (thick * 2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (s.isMouseOverOrDragging() ? col.brighter (0.3f) : col);
    g.strokePath (value, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const juce::Point<float> tip (c.x + std::sin (angle) * r * 0.62f, c.y - std::cos (angle) * r * 0.62f);
    g.setColour (th::text());
    g.drawLine ({ c, tip }, 2.0f);
    g.fillEllipse (tip.x - 2.5f, tip.y - 2.5f, 5.0f, 5.0f);
}

void KnobLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();
    g.setColour (on ? kAccent.withAlpha (0.85f) : juce::Colour (0xff0b0f22));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (kAccent.withAlpha (on ? 1.0f : (over || down ? 0.7f : 0.35f)));
    g.drawRoundedRectangle (r, 5.0f, 1.0f);
}
} // namespace ripple

// ============================================================================ editor
RippleEditor::RippleEditor (RippleProcessor& p) : AudioProcessorEditor (p), proc (p), bowl (p)
{
    using namespace ripple;
    addAndMakeVisible (bowl);
    bowl.onHelp = [this] (const juce::String& t) { setHelp (t); };

    // Order = layout order (see resized): WATER row, PEBBLES row, SOUND row, OUTPUT.
    addKnob (ids::thick, "THICKNESS",
             "THICKNESS - what the bowl is filled with. Thin water (left): rings travel far and ring for many seconds. "
             "Honey (right): rings blur, don't travel far and die within a fraction of a second.");
    addKnob (ids::speed, "SPEED",
             "SPEED - how fast the rings spread. Slow: a pebble's ring takes ~6 s to cross the bowl (you hear it walk "
             "through the notes). Fast: ~0.35 s, a quick whoosh and a shimmer of echoes.");
    addKnob (ids::walls, "WALLS",
             "WALLS - what the rim does. 0: the rim swallows every ring = one single fading whoosh. 100: the rings bounce "
             "back and forth and interfere = a rippling bowl. In a round bowl the rings come back together where they started.");
    addKnob (ids::swirl, "SWIRL",
             "SWIRL - the spiral of notes slowly turns under the water (right = clockwise, left = the other way). Whatever "
             "rings in the water glides from note to note and circles around you in stereo. 0 = still.");
    addKnob (ids::size, "PEBBLE",
             "PEBBLE SIZE - small pebbles make thin, sharp rings (clear single notes at first); big ones make wide soft "
             "swells (several notes at once, breathier).");
    addKnob (ids::stir, "STIR",
             "STIR - while a key (or the mouse) is held, it keeps tapping the water there, so rings keep coming = the note "
             "sustains. 0: every note is just one pebble.");
    addKnob (ids::rain, "RAIN",
             "RAIN - pebbles fall by themselves on the notes you hold (the same notes in random octaves, random strength): "
             "a held chord starts to sparkle and shimmer on its own. 0 = no rain. Nothing held = no rain.");
    addKnob (ids::bright, "BRIGHT",
             "BRIGHT - 0 = soft (every octave equally loud). Left = darker, deeper. Right = brighter, airier, more shimmer.");
    addKnob (ids::tone, "TONE",
             "TONE - what the water is made of. 0: white noise (breath, wind, surf). Turning up, the noise gets narrower and "
             "more pitched (whistling air), then glass tones take over (one pure tone per note). 100: only glass.");
    addKnob (ids::organ, "ORGAN",
             "ORGAN - gives the glass tones overtones like organ stops (octave, fifth, two octaves, third): 0 = pure glass, "
             "100 = a full, warm organ. Works on the glass part of TONE.");
    addKnob (ids::halo, "HALO",
             "HALO - every sounding note also sends its octave and double octave up into the hall: a shimmering halo "
             "above the sound, only in the reverb. Needs some SPACE.");
    addKnob (ids::space, "SPACE",
             "SPACE - a soft, long hall. Everything gets a little, the OUTER part of the bowl (high notes) far more: the "
             "middle stays close and deep, the outside melts into the distance. Also makes the hall longer.");
    addKnob (ids::out, "OUTPUT", "OUTPUT - final level in dB. (A gentle compressor keeps big splashes in check.)");
    for (auto& k : knobs)
        if (k->id == ids::tone || k->id == ids::organ || k->id == ids::halo || k->id == ids::space || k->id == ids::out)
            k->slider->getProperties().set ("col", (juce::int64) kViolet.getARGB());

    auto makeButton = [this] (const juce::String& text, const juce::String& paramId, std::function<void()> click)
    {
        auto b = std::make_unique<pvst::HostTextButton> (text);
        b->setHostParam (proc.apvts.getParameter (paramId));
        b->setLookAndFeel (&look);
        b->setClickingTogglesState (false);
        b->onClick = std::move (click);
        b->addMouseListener (this, false);
        addAndMakeVisible (*b);
        return b;
    };
    auto setChoice = [this] (const char* id, float v)
    {
        if (auto* prm = proc.apvts.getParameter (id))
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->convertTo0to1 (v));
            prm->endChangeGesture();
        }
    };
    for (int i = 0; i < 4; ++i)
        shapeButtons[(size_t) i] = makeButton (shapeNames()[i].toUpperCase(), ids::shape, [setChoice, i] { setChoice (ids::shape, (float) i); });
    for (int i = 0; i < 3; ++i)
        notesButtons[(size_t) i] = makeButton (notesNames()[i].toUpperCase(), ids::notes, [setChoice, i] { setChoice (ids::notes, (float) i); });
    freezeButton = makeButton ("FREEZE", ids::freeze, [this, setChoice] { setChoice (ids::freeze, proc.value (ids::freeze) > 0.5f ? 0.0f : 1.0f); });

    addAndMakeVisible (presetBox);
    presetBox.setLookAndFeel (&look);
    presetBox.setTextWhenNothingSelected ("Presets");
    const auto fac = proc.factoryPresetNames();
    for (int i = 0; i < fac.size(); ++i)
        presetBox.addItem (fac[i], 1 + i);
    presetBox.setText (proc.currentPresetName(), juce::dontSendNotification);
    presetBox.onChange = [this] { if (presetBox.getSelectedId() > 0) proc.loadFactoryPreset (presetBox.getSelectedId() - 1); };
    presetBox.addMouseListener (this, true);

    helpText = kIntro;
    setSize (kW, kH);
    startTimerHz (60);
}

RippleEditor::~RippleEditor()
{
    for (auto& k : knobs)
        k->slider->setLookAndFeel (nullptr);
    for (auto& b : shapeButtons) b->setLookAndFeel (nullptr);
    for (auto& b : notesButtons) b->setLookAndFeel (nullptr);
    freezeButton->setLookAndFeel (nullptr);
    presetBox.setLookAndFeel (nullptr);
}

void RippleEditor::addKnob (const juce::String& id, const juce::String& title, const juce::String& help)
{
    auto k = std::make_unique<Knob>();
    k->id = id;
    k->title = title;
    k->help = help;
    auto hs = std::make_unique<pvst::HostSlider> (juce::Slider::RotaryVerticalDrag, juce::Slider::TextBoxBelow);
    hs->setHostParam (proc.apvts.getParameter (id));
    k->slider = std::move (hs);
    k->slider->setLookAndFeel (&look);
    k->slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 100, 18);
    k->slider->setMouseDragSensitivity (220);
    addAndMakeVisible (*k->slider);
    k->slider->addMouseListener (this, true);
    k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, *k->slider);
    if (auto* prm = proc.apvts.getParameter (id))
        k->slider->setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    const juce::String kid = id;
    k->slider->textFromValueFunction = [kid] (double v)
    {
        using namespace ripple;
        if (kid == ids::out)
            return (v > 0.05 ? "+" : "") + juce::String (v, 1) + " dB";
        if (kid == ids::speed)
        {
            const double cross = 6.0 * std::pow (0.35 / 6.0, v / 100.0);
            return juce::String (cross, cross < 1.0 ? 2 : 1) + " s across";
        }
        if (kid == ids::thick)
        {
            const double t = Engine::t60Of ((float) (v / 100.0));
            return juce::String (t, t < 1.0 ? 2 : 1) + " s ring";
        }
        if (kid == ids::rain)
        {
            const double r = 14.0 * (v / 100.0) * (v / 100.0);
            return r < 0.01 ? juce::String ("off") : juce::String (r, r < 1.0 ? 2 : 1) + " drops/s";
        }
        if (kid == ids::swirl)
            return std::abs (v) < 0.05 ? juce::String ("still") : juce::String (v / 100.0 * 15.0, 1) + " turns/min";
        return juce::String (juce::roundToInt (v)) + " %";
    };
    k->slider->valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("-0123456789.").getDoubleValue(); };
    k->slider->updateText();
    knobs.push_back (std::move (k));
}

void RippleEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (kDeep, 0.0f, 0.0f, juce::Colour (0xff04050b), 0.0f, (float) kH, false));
    g.fillAll();
    g.setFont (th::sans (38.0f, true).withExtraKerningFactor (0.22f));
    for (int i = 3; i >= 1; --i)
    {
        g.setColour (kCyan.withAlpha (0.08f * (float) (4 - i)));
        g.drawText ("RIPPLE", 22 - i, 10 - i, 260 + 2 * i, 44 + 2 * i, juce::Justification::centredLeft);
    }
    g.setColour (kCyan);
    g.drawText ("RIPPLE", 22, 10, 260, 44, juce::Justification::centredLeft);
    g.setColour (th::dim());
    g.setFont (th::sans (14.0f));
    g.drawText ("a bowl of water that holds every frequency", 232, 22, 340, 24, juce::Justification::centredLeft);
    g.setFont (th::mono (12.0f));
    g.drawText (juce::String ("v") + ripple::kVersion + th::dot() + "build " + PVST_BUILD_NUMBER + th::dot() + PVST_GIT_HASH,
                kW - 300, kH - 14, 290, 12, juce::Justification::centredRight);
    g.setColour (kAccent.withAlpha (0.25f));
    g.drawHorizontalLine (62, 16.0f, (float) kW - 16.0f);

    g.setColour (th::dim());
    g.setFont (th::sans (11.5f).withExtraKerningFactor (0.22f));
    g.drawText ("THE WATER", kPanelX, 72, 300, 16, juce::Justification::centredLeft);
    g.drawText ("THE BOWL", kPanelX, 218, 300, 16, juce::Justification::centredLeft);
    g.drawText ("THE NOTES", kPanelX, 278, 300, 16, juce::Justification::centredLeft);
    g.drawText ("THE PEBBLES", kPanelX, 338, 300, 16, juce::Justification::centredLeft);
    g.drawText ("THE SOUND", kPanelX, 488, 300, 16, juce::Justification::centredLeft);
    for (auto& k : knobs)
    {
        const auto b = k->slider->getBounds();
        g.setColour (th::text());
        g.setFont (th::sans (12.5f, true).withExtraKerningFactor (0.12f));
        g.drawText (k->title, b.getX(), b.getY() - 18, b.getWidth(), 16, juce::Justification::centred);
    }

    // Output meter (next to the OUTPUT knob).
    const float lvl = proc.getEngine().outLevel.load();
    const float db = juce::Decibels::gainToDecibels (lvl, -60.0f);
    auto meter = juce::Rectangle<float> ((float) kPanelX + 130.0f, 712.0f, (float) (kW - 30 - kPanelX - 130), 5.0f);
    g.setColour (juce::Colour (0xff1a2040));
    g.fillRoundedRectangle (meter, 2.5f);
    g.setColour (db > -3.0f ? juce::Colour (0xffffb38a) : kCyan);
    g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f)), 2.5f);
    g.setColour (th::dim());
    g.setFont (th::sans (11.0f));
    g.drawText ("LEVEL", (int) meter.getX(), 692, 100, 14, juce::Justification::centredLeft);

    auto help = juce::Rectangle<int> (16, kH - 66, kW - 32, 48);
    g.setColour (kAccent.withAlpha (0.25f));
    g.drawRoundedRectangle (help.toFloat(), 6.0f, 1.0f);
    g.setColour (th::text());
    g.setFont (th::sans (13.0f));
    g.drawFittedText (helpText, help.reduced (12, 4), juce::Justification::centredLeft, 2);
}

void RippleEditor::resized()
{
    presetBox.setBounds (kW - 400, 18, 380, 28);
    bowl.setBounds (10, 66, kPanelX - 24, kH - 66 - 72); // stops above the help line
    // 4 columns. Rows: WATER (thick, speed, walls, swirl) / BOWL buttons + FREEZE / NOTES buttons /
    // PEBBLES (pebble, stir, rain, bright) / SOUND (tone, organ, halo, space) / OUTPUT.
    const int colW = 118, knobH = 104;
    const int rowY[3] = { 108, 374, 524 };
    for (size_t i = 0; i < 12 && i < knobs.size(); ++i)
        knobs[i]->slider->setBounds (kPanelX + (int) (i % 4) * colW, rowY[i / 4], colW - 8, knobH);
    knobs[12]->slider->setBounds (kPanelX, 672, colW - 8, 92);
    for (int i = 0; i < 4; ++i)
        shapeButtons[(size_t) i]->setBounds (kPanelX + i * 94, 238, 89, 30);
    freezeButton->setBounds (kPanelX + 4 * 94, 238, 94, 30);
    for (int i = 0; i < 3; ++i)
        notesButtons[(size_t) i]->setBounds (kPanelX + i * 158, 298, 152, 30);
}

void RippleEditor::timerCallback()
{
    bowl.tick();
    const int shape = juce::roundToInt (proc.value (ripple::ids::shape));
    for (int i = 0; i < 4; ++i)
        shapeButtons[(size_t) i]->setToggleState (i == shape, juce::dontSendNotification);
    const int notes = juce::roundToInt (proc.value (ripple::ids::notes));
    for (int i = 0; i < 3; ++i)
        notesButtons[(size_t) i]->setToggleState (i == notes, juce::dontSendNotification);
    freezeButton->setToggleState (proc.value (ripple::ids::freeze) > 0.5f, juce::dontSendNotification);
    repaint (kPanelX + 120, 688, kW - kPanelX - 120, 34);
}

void RippleEditor::setHelp (const juce::String& t)
{
    if (t == helpText) return;
    helpText = t;
    repaint (0, kH - 70, kW, 56);
}

void RippleEditor::mouseMove (const juce::MouseEvent& e)
{
    juce::String wanted = kIntro;
    if (e.eventComponent == &presetBox || presetBox.isParentOf (e.eventComponent))
        wanted = "PRESETS - built-in starting points. Every control glides to the preset's value (OUTPUT stays).";
    for (auto& b : shapeButtons)
        if (e.eventComponent == b.get())
            wanted = "BOWL SHAPE - the outline the rings bounce off. Round: rings come back together (focus). Square: straight, "
                     "hard echoes. Flower: five petals scatter the rings. Pond: an irregular shore, a wilder pattern. Changing it "
                     "morphs the bowl while it rings.";
    for (auto& b : notesButtons)
        if (e.eventComponent == b.get())
            wanted = "NOTES - which notes the water may sing. ALL NOTES: the whole spectrum (every note the rings touch). HELD NOTES: "
                     "only the notes of the chord you play (or click), in every octave - the rings make the chord bloom instead of "
                     "smearing into clusters; it remembers the last chord until you play a new one. HELD + FIFTHS: also the fifth above "
                     "each held note (open, organ-like).";
    if (e.eventComponent == freezeButton.get())
        wanted = "FREEZE - time stands still: the water stops moving and keeps sounding exactly as it is (infinite sustain, nothing "
                 "fades). Pebbles dropped into frozen water become still, bright tones. Turn it off and the frozen waves are released.";
    for (auto& k : knobs)
        if (e.eventComponent == k->slider.get() || k->slider->isParentOf (e.eventComponent))
            wanted = k->help;
    setHelp (wanted);
}
