#include "PluginEditor.h"
#include "ui/Theme.h"
#include "Presets.h"

namespace th = pvst::theme;
using namespace elegy;

namespace
{
const juce::Colour kGold { 0xffd9bf7a }; // Elegy's accent: champagne gold on black lacquer
constexpr int kW = 1330, kH = 800;
constexpr int kKnobW = 68, kKnobH = 112;
constexpr int kRowY1 = 100, kRowY2 = 276, kRowH = 166;
constexpr int kTuneX = 990;
constexpr int kKeyPanelY = 494;
const char* kIntro = "Hover any control to see what it does.  Double-click a knob = default.  Click a key below to give it its own frequency.";
const char* kGroupNames[] = { "PIANO", "RESONANCE & TOUCH", "MICROPHONES", "HALL", "OUT" };
}

// ==== look ==================================================================================================
KnobLook::KnobLook()
{
    setColour (juce::Slider::textBoxTextColourId, th::text());
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::backgroundColourId, th::boxFill());
    setColour (juce::ComboBox::outlineColourId, th::frame());
    setColour (juce::ComboBox::textColourId, th::text());
    setColour (juce::ComboBox::arrowColourId, th::dim());
    setColour (juce::PopupMenu::backgroundColourId, th::mix (0.06f));
    setColour (juce::PopupMenu::textColourId, th::text());
    setColour (juce::PopupMenu::highlightedBackgroundColourId, th::selected());
    setColour (juce::TextEditor::backgroundColourId, th::boxFill());
    setColour (juce::TextEditor::textColourId, th::text());
    setColour (juce::TextEditor::outlineColourId, th::frame());
    setColour (juce::TextEditor::focusedOutlineColourId, kGold);
    setColour (juce::Label::textColourId, th::text());
    setColour (juce::TooltipWindow::backgroundColourId, th::mix (0.1f));
}

void KnobLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
{
    const auto area = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (5.0f);
    const float r = std::min (area.getWidth(), area.getHeight()) * 0.5f;
    const auto c = area.getCentre();
    const float thick = std::max (3.5f, r * 0.13f);
    const float angle = start + pos * (end - start);
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float from = bipolar ? (start + end) * 0.5f : start;

    juce::Path track;
    track.addCentredArc (c.x, c.y, r - thick * 0.5f, r - thick * 0.5f, 0.0f, start, end, true);
    g.setColour (th::mix (0.15f));
    g.strokePath (track, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::Path value;
    value.addCentredArc (c.x, c.y, r - thick * 0.5f, r - thick * 0.5f, 0.0f, std::min (from, angle), std::max (from, angle), true);
    g.setColour (s.isMouseOverOrDragging() ? kGold.brighter (0.2f) : kGold.darker (0.08f));
    g.strokePath (value, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float br = r - thick * 1.7f;
    g.setColour (th::mix (0.07f));
    g.fillEllipse (c.x - br, c.y - br, 2.0f * br, 2.0f * br);
    g.setColour (th::frame());
    g.drawEllipse (c.x - br, c.y - br, 2.0f * br, 2.0f * br, 1.0f);
    const juce::Point<float> tip (c.x + std::sin (angle) * br * 0.8f, c.y - std::cos (angle) * br * 0.8f);
    const juce::Point<float> base (c.x + std::sin (angle) * br * 0.2f, c.y - std::cos (angle) * br * 0.2f);
    g.setColour (th::text());
    g.drawLine ({ base, tip }, 2.0f);
}

void KnobLook::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                 juce::Slider::SliderStyle, juce::Slider& s)
{
    const auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    g.setColour (th::boxFill());
    g.fillRect (b);
    g.setColour (th::mix (0.16f).withAlpha (s.isEnabled() ? 1.0f : 0.4f));
    g.fillRect (b.withRight (pos));
    g.setColour (s.isMouseOverOrDragging() ? th::mix (0.45f) : th::frame());
    g.drawRect (b, 1.0f);
}

juce::Label* KnobLook::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (th::mono (12.5f));
    l->setJustificationType (juce::Justification::centred);
    l->setColour (juce::Label::textColourId, th::text());
    l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    return l;
}

void KnobLook::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto b = juce::Rectangle<int> (0, 0, w, h);
    g.setColour (th::boxFill());
    g.fillRect (b);
    g.setColour (box.isMouseOver() ? th::mix (0.45f) : th::frame());
    g.drawRect (b, 1);
    juce::Path arrow;
    const float ax = (float) w - 14.0f, ay = (float) h * 0.5f;
    arrow.addTriangle (ax - 4, ay - 2, ax + 4, ay - 2, ax, ay + 3);
    g.setColour (th::dim());
    g.fillPath (arrow);
}

juce::Font KnobLook::getComboBoxFont (juce::ComboBox&) { return th::sans (13.0f); }

// ==== key editor strip ======================================================================================
KeyEditorStrip::KeyEditorStrip (ElegyProcessor& p) : proc (p)
{
    for (int k = 0; k < 128; ++k) hitsSeen[(size_t) k] = proc.uiKeyHits[(size_t) k].load();
    startTimerHz (30);
}
KeyEditorStrip::~KeyEditorStrip()
{
    if (downKey >= 0) proc.uiKeys.noteOff (1, downKey, 0.0f);
}

int KeyEditorStrip::whiteBefore (int key) const
{
    int n = 0;
    for (int k = firstKey; k < key; ++k) n += isBlack (k) ? 0 : 1;
    return n;
}
float KeyEditorStrip::whiteW() const
{
    int whites = 0;
    for (int k = firstKey; k < firstKey + kShown; ++k) whites += isBlack (k) ? 0 : 1;
    return (float) getWidth() / (float) std::max (1, whites);
}
juce::Rectangle<float> KeyEditorStrip::keyRect (int key) const
{
    const float ww = whiteW(), top = (float) kCurveH, H = (float) getHeight() - top;
    const float x = (float) whiteBefore (key) * ww;
    if (! isBlack (key)) return { x, top, ww, H };
    const float bw = ww * 0.64f;
    return { x - bw * 0.5f, top, bw, H * 0.6f };
}
int KeyEditorStrip::keyAt (juce::Point<float> pt) const
{
    for (int k = firstKey; k < firstKey + kShown; ++k)
        if (isBlack (k) && keyRect (k).contains (pt)) return k;
    for (int k = firstKey; k < firstKey + kShown; ++k)
        if (! isBlack (k) && keyRect (k).contains (pt)) return k;
    // Over the curve: the key under the x position.
    if (pt.y < (float) kCurveH)
        for (int k = firstKey; k < firstKey + kShown; ++k)
            if (pt.x >= keyRect (k).getX() && pt.x < keyRect (k).getRight() && ! isBlack (k)) return k;
    return -1;
}

void KeyEditorStrip::paint (juce::Graphics& g)
{
    const float ww = whiteW();
    // ---- the tuning curve: cents away from 12-tone equal tuning (A4 = 440), clamped to +-100 c ----------
    const auto curve = juce::Rectangle<float> (0, 0, (float) getWidth(), (float) kCurveH - 4.0f);
    g.setColour (th::boxFill());
    g.fillRect (curve);
    g.setColour (th::grid());
    g.drawHorizontalLine ((int) curve.getCentreY(), 0.0f, curve.getRight());
    g.setColour (th::dim());
    g.setFont (th::sans (10.0f));
    g.drawText ("+100 c", 4, 1, 50, 12, juce::Justification::centredLeft);
    g.drawText ("-100 c", 4, (int) curve.getBottom() - 13, 50, 12, juce::Justification::centredLeft);
    for (int k = firstKey; k < firstKey + kShown; ++k)
    {
        const float hz = shownHz[(size_t) k];
        const auto kr = keyRect (k);
        const float cx = kr.getCentreX();
        if (hz <= 0.0f)
        {
            g.setColour (th::mix (0.3f));
            g.drawText ("x", juce::Rectangle<float> (cx - 5, curve.getCentreY() - 6, 10, 12), juce::Justification::centred);
            continue;
        }
        const double et = 440.0 * std::pow (2.0, (k - 69) / 12.0);
        const double c = 1200.0 * std::log2 (hz / et);
        const float yc = curve.getCentreY() - (float) std::clamp (c / 100.0, -1.0, 1.0) * (curve.getHeight() * 0.5f - 3.0f);
        const bool clipped = std::abs (c) > 100.0;
        g.setColour (shownExact[(size_t) k] ? th::modified : (k == selected ? kGold : th::mix (clipped ? 0.45f : 0.75f)));
        const float d = k == selected ? 6.0f : 4.0f;
        g.fillEllipse (cx - d * 0.5f, yc - d * 0.5f, d, d);
    }
    // ---- keys -----------------------------------------------------------------------------------------
    for (int pass = 0; pass < 2; ++pass)
        for (int k = firstKey; k < firstKey + kShown; ++k)
        {
            if (isBlack (k) != (pass == 1)) continue;
            const auto r = keyRect (k);
            const bool unmapped = shownHz[(size_t) k] <= 0.0f;
            auto col = isBlack (k) ? th::mix (0.12f) : th::mix (0.78f);
            if (unmapped) col = isBlack (k) ? th::mix (0.06f) : th::mix (0.3f);
            col = col.interpolatedWith (kGold, 0.85f * light[(size_t) k]);
            if (! isBlack (k) && light[(size_t) k] > 0.0f) col = col.interpolatedWith (kGold.darker (0.35f), 0.7f * light[(size_t) k]);
            g.setColour (col);
            g.fillRect (r);
            g.setColour (th::bg);
            g.drawRect (r, 1.0f);
            if (shownExact[(size_t) k])
            {
                g.setColour (th::modified);
                g.fillRect (r.withTop (r.getBottom() - 6.0f).reduced (2.0f, 0.0f));
            }
            if (k == selected)
            {
                g.setColour (th::modified.withAlpha (0.95f));
                g.drawRect (r.reduced (1.0f), 2.0f);
            }
            if (k % 12 == 0 && ! isBlack (k))
            {
                g.setColour (th::bg.withAlpha (0.8f));
                g.setFont (th::sans (10.0f));
                g.drawText ("C" + juce::String (k / 12 - 1), r.withTop (r.getBottom() - 20.0f).toNearestInt(), juce::Justification::centred);
            }
        }
    juce::ignoreUnused (ww);
}

void KeyEditorStrip::mouseDown (const juce::MouseEvent& e)
{
    const int k = keyAt (e.position);
    if (k < 0) return;
    selected = k;
    if (onSelect) onSelect (k);
    if (e.position.y >= (float) kCurveH && ! e.mods.isRightButtonDown())
    {
        const float vel = juce::jlimit (0.2f, 1.0f, 0.3f + 0.7f * (e.position.y - (float) kCurveH) / (float) (getHeight() - kCurveH));
        downKey = k;
        proc.uiKeys.noteOn (1, k, vel);
    }
    repaint();
}
void KeyEditorStrip::mouseUp (const juce::MouseEvent&)
{
    if (downKey >= 0) proc.uiKeys.noteOff (1, downKey, 0.0f);
    downKey = -1;
}
void KeyEditorStrip::mouseMove (const juce::MouseEvent& e)
{
    const int k = keyAt (e.position);
    if (k < 0) { setTooltip ({}); return; }
    const float hz = shownHz[(size_t) k];
    juce::String t = keyName (k) + " (key " + juce::String (k) + "): ";
    if (hz <= 0.0f) t << "not mapped (plays nothing)";
    else t << juce::String (hz, 3) << " Hz" << (shownExact[(size_t) k] ? " (hand-set)" : "");
    setTooltip (t);
}
void KeyEditorStrip::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const int step = (w.deltaY + w.deltaX) > 0 ? -12 : 12;
    firstKey = std::clamp (firstKey + step, 0, 128 - kShown);
    // Keep the first key a white key.
    while (isBlack (firstKey) && firstKey > 0) --firstKey;
    repaint();
}
void KeyEditorStrip::timerCallback()
{
    bool changed = false;
    for (int k = 0; k < 128; ++k)
    {
        const uint32_t hits = proc.uiKeyHits[(size_t) k].load (std::memory_order_relaxed);
        const bool struck = hits != hitsSeen[(size_t) k];
        hitsSeen[(size_t) k] = hits;
        float& l = light[(size_t) k];
        const float nl = (proc.uiKeyDown[(size_t) k].load() || struck) ? 1.0f : (l < 0.01f ? 0.0f : l * 0.85f);
        if (std::abs (nl - l) > 0.002f || (nl <= 0.0f && l > 0.0f)) { l = nl; changed = true; }
        const float hz = proc.uiHz[(size_t) k].load();
        const bool ex = proc.uiExact[(size_t) k].load();
        if (std::abs (hz - shownHz[(size_t) k]) > 1e-4f || ex != shownExact[(size_t) k]) { shownHz[(size_t) k] = hz; shownExact[(size_t) k] = ex; changed = true; }
    }
    if (changed) repaint();
}

// ==== editor ================================================================================================
ElegyEditor::ElegyEditor (ElegyProcessor& p) : AudioProcessorEditor (p), proc (p), strip (p)
{
    // PIANO
    addKnob (ids::hardness, "VOICING", 0,
             "HAMMER VOICING - the felt of the hammers, as a piano technician voices them. Low = velvet: soft, round, warm "
             "(needled felt). High = brilliant: hard, bright, cutting (lacquered felt). The hammer is simulated hitting the "
             "strings, so loud notes always open up more than soft ones. Also changes ringing notes.");
    addKnob (ids::dynamics, "DYNAMICS", 0,
             "DYNAMICS - how far apart your softest and loudest notes are (the hammer speed range: at 60 % about 0.25 .. 5.5 m/s). High = "
             "whisper-quiet pianissimo to thundering fortissimo, like a real concert grand. Low = even, easy to mix.");
    addKnob (ids::lid, "LID", 0,
             "LID - the grand's lid: 0 = closed (veiled, intimate, a little boomy), 80 = open on the long stick (concert), "
             "100 = wide open and brilliant.");
    addKnob (ids::sustain, "SUSTAIN", 0,
             "SUSTAIN - how long the strings sing. A concert grand's bass sings for ~a minute, the middle ~20 s, the top a "
             "second or two. 50 = real. Higher = endless; lower = shorter, drier. Changes ringing notes.");
    addKnob (ids::unison, "UNISON", 0,
             "UNISON - most keys have 2 or 3 strings, tuned almost together. Their tiny differences make the slow shimmer and "
             "the long singing 'aftersound' of a grand (the strings are coupled through the bridge, simulated exactly). "
             "0 = perfectly in tune (pure, static), 30 = freshly tuned concert grand, 100 = wide chorus / honky.");
    addKnob (ids::stiffness, "STIFFNESS", 0,
             "STIFFNESS - piano strings are stiff, so their overtones sit a little sharp (inharmonic): that is the piano sound. "
             "100 % = real. 0 % = perfectly harmonic strings. 200..1000 % = metallic, bell-like, gamelan grands.");
    addKnob (ids::stretch, "STRETCH", 0,
             "STRETCH - concert tuners stretch the octaves (treble a bit sharp, bass a bit flat) to match the stiff strings. "
             "0 = exactly the tuning's frequencies, 60 = typical concert tuning. Keys you set by hand are never stretched.");
    // RESONANCE & TOUCH
    addKnob (ids::bloom, "BLOOM", 1,
             "BLOOM - the other strings ring along (sympathetic resonance). With the sustain pedal down every string is free "
             "and the sound blooms into a halo; the top strings (no dampers) always ring along. Follows your tuning.");
    addKnob (ids::damper, "DAMPER", 1,
             "DAMPER - how fast the felt dampers stop a note when you let go. Low = slow, soft release (bass dies slowest); "
             "high = fast stop. The top ~1.5 octaves have no dampers, like a real grand.");
    addKnob (ids::hammerNoise, "HAMMER", 1,
             "HAMMER NOISE - the key hitting the keybed and the action's thump through the soundboard. 0 = pure strings, "
             "30 = natural concert grand, higher = close-miked studio piano.");
    addKnob (ids::mechanics, "PEDAL", 1,
             "PEDAL & DAMPER NOISE - the rush of all dampers lifting off, the pedal mechanism, the felt landing on the strings "
             "when a key is released. 0 = silent mechanics.");
    addKnob (ids::life, "LIFE", 1,
             "LIFE - no two blows are the same: every note's hammer speed, felt contact, strike point and timing (up to ~2 ms) "
             "vary a little, like a human player on a real instrument. 0 = machine-identical repeats.");
    addKnob (ids::seed, "INSTRUMENT", 1,
             "INSTRUMENT # - which concert grand: every number is a different instrument of the same character (its own "
             "voicing per key and overtone, unison pattern, and soundboard).");
    // MICROPHONES (the setup itself is chosen in the header)
    addKnob (ids::distance, "DISTANCE", 2,
             "DISTANCE - how far the microphones are from the piano: close = present and detailed, far = softer highs, more "
             "hall, as heard from the seats.");
    addKnob (ids::width, "WIDTH", 2,
             "WIDTH - stereo width of the piano itself (the hall stays wide). 0 = mono, 70 = natural, 100 = extra wide.");
    // HALL
    addKnob (ids::reverb, "HALL", 3, "HALL - how much of the concert hall you hear. 0 = dry (a studio).");
    addKnob (ids::size, "SIZE", 3,
             "SIZE - the hall's size: chamber (0) .. large concert hall (65) .. cathedral (100). Changes the spacing of the "
             "first reflections and the density of the tail; glides live.");
    addKnob (ids::decay, "DECAY", 3, "DECAY - how long the hall rings (seconds until -60 dB at mid frequencies). Concert halls: 1.8-2.8 s.");
    addKnob (ids::predelay, "PRE-DELAY", 3,
             "PRE-DELAY - the gap before the hall answers (ms). More = the piano stays clear in front of a big space.");
    addKnob (ids::hallTone, "TONE", 3, "HALL TONE - dark (velvet seats, wood) .. bright (stone, glass). How fast the hall's highs fade.");
    addKnob (ids::lush, "LUSH", 3,
             "LUSH - slow movement inside the hall's tail: every reflection path drifts gently, so the tail blooms and shimmers "
             "like a chorus of the room instead of ringing still. 0 = still, 35 = natural air, 100 = dreamy.");
    addKnob (ids::shimmer, "SHIMMER", 3,
             "SHIMMER - an octave-up glow grows out of the hall's tail (each echo climbs an octave higher and fades): "
             "cinematic, angelic. 0 = off.");
    addKnob (ids::volume, "VOLUME", 4, "VOLUME - output level in dB. A safety limiter keeps the output below 0 dBFS.");

    // TUNING
    // CHARACTER + MICROPHONES + PRESETS (header).
    modelBox.addItemList (characterNames(), 1);
    modelBox.setLookAndFeel (&look);
    addAndMakeVisible (modelBox);
    modelAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, ids::character, modelBox);
    modelBox.setHostParam (proc.apvts.getParameter (ids::character));
    micBox.addItemList (micNames(), 1);
    micBox.setLookAndFeel (&look);
    addAndMakeVisible (micBox);
    micAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, ids::mic, micBox);
    micBox.setHostParam (proc.apvts.getParameter (ids::mic));
    presetBox.setLookAndFeel (&look);
    presetBox.setTextWhenNothingSelected ("presets...");
    addAndMakeVisible (presetBox);
    buildPresetMenu();
    presetBox.onChange = [this]
    {
        const int id = presetBox.getSelectedId();
        if (id <= 0) return;
        if (id < 1000) proc.applyFactoryPreset (id - 1);
        else if (id - 1000 < userPresets.size()) proc.loadUserPreset (userPresets[id - 1000]);
    };
    for (auto* b : { &prevPreset, &nextPreset, &savePresetBtn }) addAndMakeVisible (*b);
    prevPreset.onClick = [this] { presetStep (-1); };
    nextPreset.onClick = [this] { presetStep (1); };
    savePresetBtn.onClick = [this] { savePreset(); };

    // TUNING: one menu, grouped; only the settings that matter for the chosen system are shown.
    modeBox.setLookAndFeel (&look);
    buildTuneMenu();
    addAndMakeVisible (modeBox);
    modeBox.setHostParam (proc.apvts.getParameter (ids::tuneMode));
    modeAttachment = std::make_unique<juce::ParameterAttachment> (*proc.apvts.getParameter (ids::tuneMode),
                                                                  [this] (float v) { modeBox.setSelectedId (juce::roundToInt (v) + 1, juce::dontSendNotification); updateTuningVisibility(); });
    modeAttachment->sendInitialUpdate();
    modeBox.onChange = [this] { if (modeBox.getSelectedId() > 0) modeAttachment->setValueAsCompleteGesture ((float) (modeBox.getSelectedId() - 1)); };
    layoutBox.addItemList ({ "every key", "white keys only" }, 1);
    layoutBox.setLookAndFeel (&look);
    addAndMakeVisible (layoutBox);
    layoutAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, ids::layout, layoutBox);
    layoutBox.setHostParam (proc.apvts.getParameter (ids::layout));
    addField (ids::edoSteps, "STEPS",
              "STEPS - Equal: how many equal steps per octave (12 = normal; try 19, 22, 24, 31, 53). Generator: how many notes. "
              "Fits the timbre: at most this many notes.");
    addField (ids::period, "OCTAVE",
              "OCTAVE SIZE in cents - the interval the scale repeats at. 1200 = a normal octave. 1901.96 = 3/1 (Bohlen-Pierce "
              "with 13 steps). Try 1210 for a stretched, shimmering octave.");
    addField (ids::generator, "GENERATOR",
              "GENERATOR in cents - the scale is built by stacking this interval and folding it into the octave. 701.96 = pure "
              "fifths (Pythagorean), 696.58 = meantone, 694 / 709 / 720 / 740 = all different worlds. Sweep it while holding a chord!");
    addField (ids::harmonic, "HARMONIC",
              "FROM HARMONIC - the series starts at this harmonic: 8 gives 8 notes per octave (8/8, 9/8, 10/8 ... 15/8), "
              "16 gives 16 finer notes. Subharmonic: the mirror image (minor-ish).");
    addField (ids::root, "ROOT KEY",
              "ROOT KEY - the key where the scale starts (note 0). It keeps its normal pitch, so the tuning stays in tune with "
              "other instruments there. Change it to play a just / historical tuning in another key.");
    addField (ids::refHz, "A4 =", "CONCERT PITCH - the frequency of A4 (440 Hz standard; 432, 415 for baroque ...).");
    addField (ids::bendRange, "BEND", "BEND - pitch wheel range in semitones (0 = wheel off).");
    for (auto* b : { &exportBtn, &loadBtn, &clearFilesBtn, &resetKeyBtn, &resetAllBtn, &followBtn, &minus10, &minus1, &plus1, &plus10 })
        addAndMakeVisible (*b);
    loadBtn.onClick = [this] { chooseFile(); };
    exportBtn.onClick = [this] { exportTuning(); };
    clearFilesBtn.onClick = [this] { proc.clearTuningFiles(); fileMessage = "Files cleared."; repaint(); };
    resetKeyBtn.onClick = [this] { proc.setKeyHz (selectedKey, 0.0); refreshKeyPanel(); };
    resetAllBtn.onClick = [this] { proc.clearAllKeys(); refreshKeyPanel(); };
    followBtn.onClick = [this] { follow = ! follow; followBtn.setActive (follow); };
    followBtn.setActive (follow);
    minus10.onClick = [this] { nudgeKey (-10.0); };
    minus1.onClick = [this] { nudgeKey (-1.0); };
    plus1.onClick = [this] { nudgeKey (1.0); };
    plus10.onClick = [this] { nudgeKey (10.0); };

    hzEdit.setLookAndFeel (&look);
    hzEdit.setFont (th::mono (14.0f));
    hzEdit.setJustification (juce::Justification::centredLeft);
    hzEdit.setSelectAllWhenFocused (true);
    hzEdit.onReturnKey = [this] { applyKeyText(); };
    hzEdit.onFocusLost = [this] { applyKeyText(); };
    addAndMakeVisible (hzEdit);

    strip.onSelect = [this] (int k) { selectKey (k); };
    addAndMakeVisible (strip);
    selectKey (60);

    updateTuningVisibility(); // the attachment's first call came before the fields existed
    helpText = kIntro;
    addMouseListener (this, true);
    setSize (kW, kH);
    startTimerHz (20);
}

ElegyEditor::~ElegyEditor()
{
    removeMouseListener (this);
    for (auto& k : knobs) k->slider->setLookAndFeel (nullptr);
    for (auto& f : fields) f->slider->setLookAndFeel (nullptr);
    for (auto* c : std::initializer_list<juce::ComboBox*> { &modeBox, &modelBox, &micBox, &presetBox, &layoutBox }) c->setLookAndFeel (nullptr);
    hzEdit.setLookAndFeel (nullptr);
}

void ElegyEditor::addKnob (const char* id, const char* title, int group, const char* help)
{
    auto k = std::make_unique<Knob>();
    k->id = id; k->title = title; k->group = group; k->help = help;
    // HostSlider: right-click opens FL's menu for this parameter (automation clip, link to controller...).
    auto hs = std::make_unique<pvst::HostSlider> (juce::Slider::RotaryVerticalDrag, juce::Slider::TextBoxBelow);
    hs->setHostParam (proc.apvts.getParameter (id));
    k->slider = std::move (hs);
    k->slider->setLookAndFeel (&look);
    k->slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, kKnobW, 18);
    k->slider->setMouseDragSensitivity (220);
    addAndMakeVisible (*k->slider);
    k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, *k->slider);
    if (auto* prm = proc.apvts.getParameter (id))
        k->slider->setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    const juce::String kid = id;
    k->slider->textFromValueFunction = [kid] (double v)
    {
        if (kid == ids::volume) return (v > 0.05 ? "+" : "") + juce::String (v, 1) + " dB";
        if (kid == ids::seed) return "#" + juce::String (juce::roundToInt (v));
        if (kid == ids::decay) return juce::String (v, v < 10.0 ? 2 : 1) + " s";
        if (kid == ids::predelay) return juce::String (juce::roundToInt (v)) + " ms";
        return juce::String (juce::roundToInt (v)) + " %";
    };
    k->slider->valueFromTextFunction = [kid] (const juce::String& t)
    {
        const double v = t.retainCharacters ("-0123456789.").getDoubleValue();
        return v;
    };
    k->slider->updateText();
    knobs.push_back (std::move (k));
}

void ElegyEditor::addField (const char* id, const char* title, const char* help)
{
    auto f = std::make_unique<Field>();
    f->id = id; f->title = title; f->help = help;
    // HostSlider: right-click opens FL's menu for this parameter (automation clip, link to controller...).
    auto hs = std::make_unique<pvst::HostSlider> (juce::Slider::LinearBar, juce::Slider::TextBoxRight);
    hs->setHostParam (proc.apvts.getParameter (id));
    f->slider = std::move (hs);
    f->slider->setLookAndFeel (&look);
    addAndMakeVisible (*f->slider);
    f->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, *f->slider);
    if (auto* prm = proc.apvts.getParameter (id))
        f->slider->setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    const juce::String fid = id;
    f->slider->textFromValueFunction = [fid] (double v)
    {
        if (fid == ids::refKey || fid == ids::root) return juce::String (juce::roundToInt (v)) + "  (" + keyName (juce::roundToInt (v)) + ")";
        if (fid == ids::generator) return juce::String (v, 2) + " c";
        if (fid == ids::refHz) return juce::String (v, 3) + " Hz";
        if (fid == ids::period) return juce::String (v, 2) + " c";
        if (fid == ids::bendRange) return juce::String (v, 2) + " st";
        return juce::String (juce::roundToInt (v));
    };
    f->slider->valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("-0123456789.").getDoubleValue(); };
    f->slider->updateText();
    fields.push_back (std::move (f));
}

// ---- key editor ---------------------------------------------------------------------------------------------
void ElegyEditor::selectKey (int key)
{
    selectedKey = std::clamp (key, 0, 127);
    strip.selected = selectedKey;
    if (selectedKey < strip.firstKey || selectedKey >= strip.firstKey + KeyEditorStrip::kShown)
    {
        strip.firstKey = std::clamp ((selectedKey / 12) * 12 - 36, 0, 128 - KeyEditorStrip::kShown);
    }
    refreshKeyPanel();
    strip.repaint();
}

void ElegyEditor::refreshKeyPanel()
{
    if (! hzEdit.hasKeyboardFocus (true))
    {
        const float hz = proc.uiHz[(size_t) selectedKey].load();
        hzEdit.setText (hz > 0.0f ? juce::String (hz, 4) : juce::String ("unmapped"), false);
    }
    resetKeyBtn.setActive (proc.keyOverride (selectedKey) > 0.0);
    repaint (0, kKeyPanelY - 4, kW, 40);
}

void ElegyEditor::applyKeyText()
{
    // Accepts: "300" or "300 Hz" (frequency), "+15c" / "-20 c" (cents from the current value), "3/2" (ratio to the
    // reference Hz), "" or "auto" (back to the tuning).
    auto t = hzEdit.getText().trim().toLowerCase();
    const float cur = proc.uiHz[(size_t) selectedKey].load();
    double hz = -1.0;
    if (t.isEmpty() || t == "auto" || t == "reset") hz = 0.0;
    else if (t.endsWithChar ('c') || t.contains ("cent"))
    {
        const double c = t.retainCharacters ("-+0123456789.").getDoubleValue();
        if (cur > 0.0f) hz = cur * std::pow (2.0, c / 1200.0);
    }
    else if (t.containsChar ('/'))
    {
        const double a = t.upToFirstOccurrenceOf ("/", false, false).getDoubleValue();
        const double b = t.fromFirstOccurrenceOf ("/", false, false).getDoubleValue();
        if (a > 0.0 && b > 0.0) hz = proc.value (ids::refHz) * a / b;
    }
    else
    {
        const double v = t.retainCharacters ("0123456789.").getDoubleValue();
        if (v > 0.0) hz = v;
    }
    if (hz < 0.0) { fileMessage = "Could not read that (type Hz like 300, cents like +15c, or a ratio like 3/2)."; refreshKeyPanel(); return; }
    if (hz > 0.0 && cur > 0.0f && std::abs (hz - cur) < 1e-4 && proc.keyOverride (selectedKey) <= 0.0) { refreshKeyPanel(); return; }
    proc.setKeyHz (selectedKey, hz);
    fileMessage.clear();
    juce::Timer::callAfterDelay (60, [safe = juce::Component::SafePointer<ElegyEditor> (this)] { if (safe != nullptr) safe->refreshKeyPanel(); });
}

void ElegyEditor::nudgeKey (double c)
{
    const float cur = proc.uiHz[(size_t) selectedKey].load();
    if (cur <= 0.0f) return;
    proc.setKeyHz (selectedKey, cur * std::pow (2.0, c / 1200.0));
    juce::Timer::callAfterDelay (60, [safe = juce::Component::SafePointer<ElegyEditor> (this)] { if (safe != nullptr) safe->refreshKeyPanel(); });
}

void ElegyEditor::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Load a tuning (.scl scale, .kbm keyboard mapping, .tun)", juce::File(), "*.scl;*.kbm;*.tun");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<ElegyEditor> (this)] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr) return;
                              const auto f = fc.getResult();
                              if (f == juce::File()) return;
                              const auto err = safe->proc.loadTuningFile (f);
                              safe->fileMessage = err.isEmpty() ? "Loaded " + f.getFileName() : err;
                              safe->repaint();
                          });
}

void ElegyEditor::exportTuning()
{
    auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Partial").getChildFile ("Elegy Tunings");
    folder.createDirectory();
    const int mode = juce::roundToInt (proc.value (ids::tuneMode));
    const auto name = tuneModeNames()[mode].retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -()").trim();
    chooser = std::make_unique<juce::FileChooser> ("Export this tuning (.scl scale + .tun key frequencies)", folder.getChildFile (name + ".scl"), "*.scl;*.tun");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<ElegyEditor> (this)] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr) return;
                              const auto f = fc.getResult();
                              if (f == juce::File()) return;
                              safe->fileMessage = safe->proc.exportTuning (f);
                              safe->repaint();
                          });
}

// ---- tuning menu / presets ----------------------------------------------------------------------------------
void ElegyEditor::buildTuneMenu()
{
    // One grouped menu instead of "mode + cents period": the user picks a tuning SYSTEM by name; only the few
    // settings that system needs are shown below it (user feedback v0.1: "I don't get the need for the cent period").
    // Item id = TuneMode + 1 (the parameter's index), so the order here is free.
    modeBox.clear (juce::dontSendNotification);
    auto add = [this] (int mode) { modeBox.addItem (tuneModeNames()[mode], mode + 1); };
    modeBox.addSectionHeading ("Equal");
    add (Equal);
    modeBox.addSectionHeading ("Historical & just");
    for (int m : { JustIntonation, Pythagorean, Meantone, Werckmeister, Vallotti }) add (m);
    modeBox.addSectionHeading ("Calculated - discover new tunings");
    for (int m : { TimbreMatched, GeneratorMos, HarmonicSeries, SubharmonicSeries }) add (m);
    modeBox.addSectionHeading ("World");
    for (int m : { Slendro, Pelog, BohlenPierce, MaqamRast }) add (m);
    modeBox.addSectionHeading ("From a file");
    for (int m : { ScalaFile, TunFile }) add (m);
}

void ElegyEditor::buildPresetMenu()
{
    // Ids: factory preset i -> i + 1; user preset file j -> 1000 + j. 999 = "none saved yet" (disabled).
    presetBox.clear (juce::dontSendNotification);
    presetBox.addSectionHeading ("Factory");
    const auto& fp = elegy::factoryPresets();
    for (size_t i = 0; i < fp.size(); ++i) presetBox.addItem (fp[i].name, (int) i + 1);
    presetBox.addSectionHeading ("Your presets  (" + ElegyProcessor::userPresetFolder().getFullPathName() + ")");
    userPresets = ElegyProcessor::userPresetFolder().findChildFiles (juce::File::findFiles, false, "*.elegypreset");
    userPresets.sort();
    for (int j = 0; j < userPresets.size(); ++j) presetBox.addItem (userPresets[j].getFileNameWithoutExtension(), 1000 + j);
    if (userPresets.isEmpty())
    {
        presetBox.addItem ("(none yet - press SAVE)", 999);
        presetBox.setItemEnabled (999, false);
    }
    presetBox.setText (proc.presetName(), juce::dontSendNotification);
}

void ElegyEditor::presetStep (int delta)
{
    std::vector<int> ids;
    for (size_t i = 0; i < elegy::factoryPresets().size(); ++i) ids.push_back ((int) i + 1);
    for (int j = 0; j < userPresets.size(); ++j) ids.push_back (1000 + j);
    // Where are we? By name (the box may show a name without a selected id after a project reload).
    int at = -1;
    for (size_t n = 0; n < ids.size(); ++n)
        if (presetBox.getItemText (presetBox.indexOfItemId (ids[n])) == proc.presetName()) at = (int) n;
    const int count = (int) ids.size();
    const int next = at < 0 ? (delta > 0 ? 0 : count - 1) : ((at + delta) % count + count) % count;
    presetBox.setSelectedId (ids[(size_t) next], juce::sendNotificationSync);
}

void ElegyEditor::savePreset()
{
    auto folder = ElegyProcessor::userPresetFolder();
    folder.createDirectory();
    const auto name = proc.presetName().isNotEmpty() ? proc.presetName() : juce::String ("My grand");
    chooser = std::make_unique<juce::FileChooser> ("Save this sound as a preset", folder.getChildFile (name + ".elegypreset"), "*.elegypreset");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = juce::Component::SafePointer<ElegyEditor> (this)] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr) return;
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              f = f.withFileExtension ("elegypreset");
                              const bool ok = safe->proc.saveUserPreset (f);
                              safe->fileMessage = ok ? "Preset saved: " + f.getFileNameWithoutExtension() : "Could not save " + f.getFullPathName();
                              safe->buildPresetMenu();
                              safe->presetBox.setText (f.getFileNameWithoutExtension(), juce::dontSendNotification);
                              safe->repaint();
                          });
}

void ElegyEditor::updateTuningVisibility()
{
    // Which settings matter for the chosen system; titles change with the meaning.
    const int mode = juce::roundToInt (proc.value (ids::tuneMode));
    shownMode = mode;
    const bool file = mode == ScalaFile || mode == TunFile;
    for (auto& f : fields)
    {
        bool show = false;
        if (f->id == ids::edoSteps)
        {
            show = mode == Equal || mode == GeneratorMos || mode == TimbreMatched;
            f->title = mode == Equal ? "STEPS" : (mode == TimbreMatched ? "MAX NOTES" : "NOTES");
        }
        else if (f->id == ids::period)
        {
            show = mode == Equal || mode == GeneratorMos;
            f->title = mode == Equal ? "OCTAVE" : "PERIOD";
        }
        else if (f->id == ids::generator) show = mode == GeneratorMos;
        else if (f->id == ids::harmonic) show = mode == HarmonicSeries || mode == SubharmonicSeries;
        else if (f->id == ids::root || f->id == ids::refHz) show = mode != TunFile;
        else if (f->id == ids::bendRange) show = true;
        f->shown = show;
        f->slider->setVisible (show);
    }
    layoutBox.setVisible (mode != TunFile);
    loadBtn.setVisible (file);
    clearFilesBtn.setVisible (file);
    resized();
    repaint();
}

juce::String ElegyEditor::scaleSummary() const
{
    // The scale the current system produces, in cents (what you will hear), or the file names.
    const int mode = juce::roundToInt (proc.value (ids::tuneMode));
    if (mode == TunFile)
        return proc.tunName().isEmpty() ? juce::String ("No .tun loaded yet - plays normal 12-tone until you LOAD one.")
                                        : "Every key plays the frequency from " + proc.tunName() + ".";
    if (mode == ScalaFile)
    {
        juce::String s = proc.sclName().isEmpty() ? juce::String ("No .scl loaded yet - plays normal 12-tone until you LOAD one.")
                                                  : proc.sclName() + "  " + proc.sclDescription();
        s << "\nmapping: " << (proc.kbmName().isEmpty() ? juce::String ("none (the scale starts on ROOT KEY)") : proc.kbmName());
        return s;
    }
    TuningSource src;
    const auto tn = proc.timbreNotes();
    src.timbreCount = (int) std::min<size_t> (tn.size(), src.timbreCents.size());
    for (int i = 0; i < src.timbreCount; ++i) src.timbreCents[(size_t) i] = tn[(size_t) i];
    src.timbrePeriod = proc.timbrePeriod();
    ScaleDef sc;
    if (! scaleFor (src, proc.tuningParams(), sc) || sc.count <= 0) return {};
    juce::String s;
    s << sc.count << " notes, repeating every " << juce::String (sc.period, 1) << " c";
    if (mode == TimbreMatched) s << " (found in this piano's sound)";
    s << ":\n";
    const int shown = std::min (sc.count, 24);
    for (int i = 0; i < shown; ++i) s << juce::roundToInt (sc.notes[(size_t) i]) << (i + 1 < shown ? "  " : "");
    if (sc.count > shown) s << "  ...";
    return s;
}

// ---- paint / layout -----------------------------------------------------------------------------------------
void ElegyEditor::paint (juce::Graphics& g)
{
    // Black lacquer: a very dark, slightly warm vertical sheen.
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff15130f), 0.0f, 0.0f, juce::Colour (0xff070707), 0.0f, (float) kH, false));
    g.fillAll();
    g.setColour (kGold);
    g.setFont (th::sans (34.0f, true).withExtraKerningFactor (0.22f));
    g.drawText ("ELEGY", 22, 4, 200, 38, juce::Justification::centredLeft);
    g.setColour (th::dim());
    g.setFont (th::sans (13.0f));
    g.drawText ("concert grand " + th::u8 ("\xc2\xb7") + " lush hall " + th::u8 ("\xc2\xb7") + " microtonal", 25, 38, 300, 18, juce::Justification::centredLeft);
    g.setFont (th::mono (12.0f));
    juce::String status = juce::String ("v") + elegy::kVersion + th::dot() + "build " + PVST_BUILD_NUMBER + th::dot() + PVST_GIT_HASH;
    g.drawText (status, kW - 266, 10, 250, 18, juce::Justification::centredRight);
    juce::String live = juce::String (proc.uiVoices.load()) + " notes" + th::dot() + "pedal "
                      + juce::String (juce::roundToInt (proc.uiPedal.load() * 100.0f)) + " %";
    g.drawText (live, kW - 266, 30, 250, 18, juce::Justification::centredRight);
    g.setFont (th::sans (11.0f).withExtraKerningFactor (0.1f));
    g.drawText ("GRAND", modelBox.getX() - 54, modelBox.getY(), 50, modelBox.getHeight(), juce::Justification::centredRight);
    g.drawText ("MICS", micBox.getX() - 44, micBox.getY(), 40, micBox.getHeight(), juce::Justification::centredRight);
    g.drawText ("PRESET", prevPreset.getX() - 58, prevPreset.getY(), 54, prevPreset.getHeight(), juce::Justification::centredRight);
    g.setColour (th::frame());
    g.drawHorizontalLine (60, 16.0f, (float) kW - 16.0f);

    // Group frames.
    for (int grp = 0; grp < 5; ++grp)
    {
        juce::Rectangle<int> box;
        for (auto& k : knobs)
            if (k->group == grp)
                box = box.isEmpty() ? k->slider->getBounds() : box.getUnion (k->slider->getBounds());
        box = box.withTop (box.getY() - 40).withBottom (box.getBottom() + 6).expanded (8, 0);
        th::drawSection (g, box, kGroupNames[grp]);
    }
    for (auto& k : knobs)
    {
        const auto b = k->slider->getBounds();
        g.setColour (th::text());
        g.setFont (th::sans (10.5f, true).withExtraKerningFactor (0.04f));
        g.drawText (k->title, b.getX() - 2, b.getY() - 17, b.getWidth() + 4, 16, juce::Justification::centred);
    }

    // Tuning panel.
    const auto tune = juce::Rectangle<int> (kTuneX, kRowY1, kW - 16 - kTuneX, kRowY2 + kRowH - kRowY1 - 8);
    th::drawSection (g, tune, "TUNING");
    for (auto& f : fields)
    {
        const auto b = f->slider->getBounds();
        g.setColour (th::dim());
        g.setFont (th::sans (11.0f).withExtraKerningFactor (0.1f));
        if (f->shown) g.drawText (f->title, kTuneX + 10, b.getY(), 78, b.getHeight(), juce::Justification::centredLeft);
    }
    g.setColour (th::dim());
    g.setFont (th::sans (11.0f).withExtraKerningFactor (0.1f));
    g.drawText ("SYSTEM", kTuneX + 10, modeBox.getY(), 74, modeBox.getHeight(), juce::Justification::centredLeft);
    if (layoutBox.isVisible())
        g.drawText ("KEYS", kTuneX + 10, layoutBox.getY(), 74, layoutBox.getHeight(), juce::Justification::centredLeft);
    {
        // What the system produces (cents) / which files are loaded, then the last file / preset message.
        const int top = std::max ({ layoutBox.isVisible() ? layoutBox.getBottom() : 0, loadBtn.isVisible() ? loadBtn.getBottom() : 0,
                                    modeBox.getBottom() });
        auto r = juce::Rectangle<int> (kTuneX + 10, top + 8, tune.getWidth() - 20, tune.getBottom() - top - 14);
        g.setColour (th::text());
        g.setFont (th::sans (12.0f));
        g.drawFittedText (summary, r.removeFromTop (std::max (16, r.getHeight() - 18)), juce::Justification::topLeft, 6);
        if (fileMessage.isNotEmpty())
        {
            g.setColour (th::modified);
            g.drawFittedText (fileMessage, r, juce::Justification::centredLeft, 1);
        }
    }

    // Key editor panel.
    const auto keyBox = juce::Rectangle<int> (16, kKeyPanelY - 26, kW - 32, strip.getBottom() - kKeyPanelY + 34);
    th::drawSection (g, keyBox, "KEY EDITOR  -  click a key (or play it with FOLLOW MIDI on), then type its frequency");
    {
        const float hz = proc.uiHz[(size_t) selectedKey].load();
        g.setColour (kGold);
        g.setFont (th::sans (16.0f, true));
        g.drawText (keyName (selectedKey) + "  (key " + juce::String (selectedKey) + ")", 28, kKeyPanelY, 150, 26, juce::Justification::centredLeft);
        g.setColour (th::dim());
        g.setFont (th::sans (12.0f));
        g.drawText ("Hz", hzEdit.getRight() + 4, kKeyPanelY, 24, 26, juce::Justification::centredLeft);
        juce::String cinfo;
        if (hz > 0.0f)
        {
            const double et = 440.0 * std::pow (2.0, (selectedKey - 69) / 12.0);
            const double c = 1200.0 * std::log2 (hz / et);
            cinfo << (c >= 0 ? "+" : "") << juce::String (c, 2) << " c vs 12-TET";
            if (selectedKey > 0 && proc.uiHz[(size_t) selectedKey - 1].load() > 0.0f)
                cinfo << th::dot() << "key below +" << juce::String (1200.0 * std::log2 (hz / proc.uiHz[(size_t) selectedKey - 1].load()), 2) << " c";
        }
        else cinfo = "this key is not mapped by the tuning (plays nothing) - type a frequency to give it one";
        g.drawText (cinfo, plus10.getRight() + 12, kKeyPanelY, resetKeyBtn.getX() - plus10.getRight() - 16, 26, juce::Justification::centredLeft);
    }

    // Help line.
    auto help = juce::Rectangle<int> (16, kH - 52, kW - 32, 40);
    g.setColour (th::frame());
    g.drawRect (help, 1);
    g.setColour (th::text());
    g.setFont (th::sans (13.0f));
    g.drawFittedText (helpText, help.reduced (10, 3), juce::Justification::centredLeft, 2);
}

void ElegyEditor::resized()
{
    // Knob rows: PIANO (7) + RESONANCE & TOUCH (6) on row 1; MICROPHONES (2) + HALL (7) + OUT (1) on row 2.
    int x1 = 30, x2 = 30;
    int lastGroup = -1;
    for (auto& k : knobs)
    {
        const bool row1 = k->group <= 1;
        int& x = row1 ? x1 : x2;
        if (k->group != lastGroup && (k->group == 1 || k->group == 3 || k->group == 4)) x += 26; // gap between frames
        lastGroup = k->group;
        k->slider->setBounds (x, (row1 ? kRowY1 : kRowY2) + 46, kKnobW, kKnobH);
        x += kKnobW;
    }
    // Header: character, microphones, preset bar.
    modelBox.setBounds (330, 18, 120, 26);
    micBox.setBounds (modelBox.getRight() + 52, 18, 140, 26);
    prevPreset.setBounds (micBox.getRight() + 66, 18, 26, 26);
    presetBox.setBounds (prevPreset.getRight() + 4, 18, 200, 26);
    nextPreset.setBounds (presetBox.getRight() + 4, 18, 26, 26);
    savePresetBtn.setBounds (nextPreset.getRight() + 8, 18, 60, 26);
    // Tuning panel: the system menu, then only the settings it uses (updateTuningVisibility).
    exportBtn.setBounds (kW - 16 - 10 - 78, kRowY1 + 5, 78, 20);
    int y = kRowY1 + 30;
    const int fx = kTuneX + 90, fw = kW - 16 - 10 - fx;
    modeBox.setBounds (fx, y, fw, 26);
    y += 34;
    if (loadBtn.isVisible())
    {
        loadBtn.setBounds (kTuneX + 10, y, 186, 26);
        clearFilesBtn.setBounds (loadBtn.getRight() + 8, y, kW - 16 - 10 - loadBtn.getRight() - 8, 26);
        y += 34;
    }
    for (auto& f : fields)
    {
        if (! f->shown) continue;
        f->slider->setBounds (fx, y, fw, 24);
        y += 30;
    }
    layoutBox.setBounds (fx, y, fw, 24);
    // Key editor.
    hzEdit.setBounds (180, kKeyPanelY + 1, 110, 24);
    minus10.setBounds (hzEdit.getRight() + 32, kKeyPanelY + 1, 52, 24);
    minus1.setBounds (minus10.getRight() + 4, kKeyPanelY + 1, 46, 24);
    plus1.setBounds (minus1.getRight() + 4, kKeyPanelY + 1, 46, 24);
    plus10.setBounds (plus1.getRight() + 4, kKeyPanelY + 1, 52, 24);
    followBtn.setBounds (kW - 28 - 110, kKeyPanelY + 1, 110, 24);
    resetAllBtn.setBounds (followBtn.getX() - 8 - 122, kKeyPanelY + 1, 122, 24);
    resetKeyBtn.setBounds (resetAllBtn.getX() - 8 - 92, kKeyPanelY + 1, 92, 24);
    strip.setBounds (26, kKeyPanelY + 34, kW - 52, kH - 64 - (kKeyPanelY + 34));
}

void ElegyEditor::timerCallback()
{
    // FOLLOW MIDI: the key editor selects the last key played.
    const int lk = proc.lastKey.load();
    if (follow && lk >= 0 && lk != lastSeenMidiKey && ! hzEdit.hasKeyboardFocus (true))
        selectKey (lk);
    lastSeenMidiKey = lk;
    // The selected key's frequency may change (tuning knobs / files): keep the box current.
    const float hz = proc.uiHz[(size_t) selectedKey].load();
    if (std::abs (hz - lastHz) > 1e-4f) { lastHz = hz; refreshKeyPanel(); }
    const auto sum = scaleSummary();
    if (sum != summary) { summary = sum; repaint (kTuneX, kRowY1, kW - kTuneX, kRowH * 2); }
    if (! presetBox.isPopupActive() && presetBox.getText() != proc.presetName())
        presetBox.setText (proc.presetName(), juce::dontSendNotification);
    repaint (kW - 270, 28, 260, 22);
}

juce::String ElegyEditor::helpFor (juce::Component* c) const
{
    for (auto& k : knobs) if (c == k->slider.get() || k->slider->isParentOf (c)) return k->help;
    for (auto& f : fields) if (c == f->slider.get() || f->slider->isParentOf (c)) return f->help;
    if (c == &modeBox || modeBox.isParentOf (c))
        return "TUNING SYSTEM - Equal: N equal steps per octave. Historical / just: famous tunings, played from ROOT KEY. "
               "Calculated: 'Fits the piano's timbre' finds the notes where this grand sounds smoothest (changes with "
               "STIFFNESS!); Generator stacks one interval; Harmonic series = nature's own scale. Keys set by hand always win.";
    if (c == &layoutBox || layoutBox.isParentOf (c))
        return "KEYS - 'every key' = the scale goes up key by key (black and white). 'white keys only' = the scale walks up the "
               "white keys, black keys stay silent - easier for scales with 5..8 notes (Slendro, Pelog, harmonic 8 ...).";
    if (c == &modelBox || modelBox.isParentOf (c))
        return "GRAND - which kind of concert grand. Concert: the balanced 2.7 m reference. Romantic: the Viennese ideal, "
               "softer hammers, darker and longer singing. Brilliant: harder voicing, clear and bright. Salon: a 2.1 m grand, "
               "closer and more intimate. Switch while playing.";
    if (c == &micBox || micBox.isParentOf (c))
        return "MICROPHONES - Player: what the pianist hears (bass left, treble right). Inside the lid: close and wide, "
               "detailed (pop / film). Audience: from the hall, mirrored (bass right), narrower and softer.";
    if (c == &presetBox || presetBox.isParentOf (c) || c == &prevPreset || c == &nextPreset)
        return "PRESETS - complete sounds (grand + all knobs). Loading a preset never changes your TUNING or hand-set keys. "
               "< > = previous / next.";
    if (c == &savePresetBtn)
        return "SAVE - store the current sound as your own preset (.elegypreset file in Documents/Partial/Elegy Presets). "
               "It then appears in the preset menu under 'Your presets'.";
    if (c == &loadBtn) return "LOAD - a .scl (scale), .kbm (which key plays which scale note + reference) or .tun (frequency per key) file. "
                              "Thousands of free .scl scales: the Scala archive (huygens-fokker.org).";
    if (c == &exportBtn) return "EXPORT - save the tuning you hear now as a .scl (the scale: load it in Seed, Strand or any "
                                "microtonal synth) and a .tun (every key's exact frequency, your hand-set keys included). Great for "
                                "keeping a calculated tuning you found here.";
    if (c == &clearFilesBtn) return "CLEAR FILES - forget the loaded .scl / .kbm / .tun files.";
    if (c == &hzEdit) return "FREQUENCY of the selected key. Type Hz (300), cents from now (+15c, -3.5c), a ratio to REF HZ (3/2), "
                             "or 'auto' to go back to the tuning. Enter = apply. The note glides there even while it rings.";
    if (c == &minus10 || c == &minus1 || c == &plus1 || c == &plus10) return "Nudge the selected key by cents (tune it by ear while it rings).";
    if (c == &resetKeyBtn) return "RESET KEY - the selected key goes back to what the tuning says.";
    if (c == &resetAllBtn) return "RESET ALL KEYS - remove every hand-set key frequency.";
    if (c == &followBtn) return "FOLLOW MIDI - when lit, the key editor jumps to every key you play on your MIDI keyboard / piano roll.";
    if (c == &strip || strip.isParentOf (c))
        return "KEYBOARD - click a key to select (and hear) it. The dots above show how far each key is from normal 12-tone "
               "tuning (+-100 c). Orange = hand-set. Mouse wheel = scroll octaves (all 128 MIDI keys).";
    return kIntro;
}

void ElegyEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto wanted = helpFor (e.eventComponent);
    if (wanted != helpText)
    {
        helpText = wanted;
        repaint (0, kH - 56, kW, 56);
    }
}
