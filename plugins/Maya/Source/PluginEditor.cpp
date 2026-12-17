#include "PluginEditor.h"
#include "ui/Theme.h"

using namespace maya;
namespace theme = pvst::theme;

namespace
{
const juce::Colour kAccent { 0xffff2a3c };   // Maya's one accent: blood red (user's dark-red techno direction)
constexpr int kPanelW = 430;
constexpr int kHeaderH = 34;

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


// ---- A knob with caption, value and the live (modulated) value as a red dot. ---------------------
class Knob : public juce::Component
{
public:
    Knob (MayaEditor& e, const juce::String& paramId, const juce::String& caption, const juce::String& tip, int target)
        : ed (e), label (caption), targetIndex (target)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setTooltip (tip);
        slider.setMouseDragSensitivity (180);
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
        slider.setBounds (b.withSizeKeepingCentre (std::min (b.getWidth(), b.getHeight()), std::min (b.getWidth(), b.getHeight())));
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
        if (targetIndex < 0 || ed.view.fps() <= 0.0f) // no frame rendered yet = nothing modulated to show
            return;
        const float v = ed.view.displayed (targetIndex);
        const float base = param != nullptr ? param->getValue() : v;
        if (std::abs (v - base) < 0.004f)
            return;
        const auto rp = slider.getRotaryParameters();
        const auto sb = slider.getBounds().toFloat().reduced (3.0f);
        const float r = std::min (sb.getWidth(), sb.getHeight()) * 0.5f - 2.0f;
        const auto c = sb.getCentre();
        const float a = rp.startAngleRadians + v * (rp.endAngleRadians - rp.startAngleRadians);
        const float ab = rp.startAngleRadians + base * (rp.endAngleRadians - rp.startAngleRadians);
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, r + 3.5f, r + 3.5f, 0.0f, std::min (a, ab), std::max (a, ab), true);
        g.setColour (kAccent.withAlpha (0.7f));
        g.strokePath (arc, juce::PathStrokeType (2.0f));
        g.setColour (kAccent);
        g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ c.x + (r + 3.5f) * std::sin (a), c.y - (r + 3.5f) * std::cos (a) }));
    }

    void refresh() { if (targetIndex >= 0) repaint(); }

private:
    MayaEditor& ed;
    juce::String label;
    int targetIndex;
    juce::Slider slider;
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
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
        add (fade = new AdjustKnob ("EDGE FADE", "Fades the picture's border to nothing: keeps a centred subject, hides the frame.", 0, 1, 0, pct));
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
        reset.setButtonText ("RESET");
        reset.setTooltip ("All conversion settings of this picture back to default.");
        addAndMakeVisible (reset);
        for (auto* k : knobs)
            k->slider.onValueChange = [this] { push(); };
        keyBox.onChange = [this] { push(); };
        invert.onClick = [this] { push(); };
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
        int idx = 0;
        for (auto* k : { exposure, contrast, black, white, mid, saturation, edges, fade })
            k->setBounds (cell (idx++));
        auto kc = cell (idx++).reduced (3, 0);
        keyBox.setBounds (kc.withTrimmedBottom (16).removeFromBottom (24));
        keyAmount->setBounds (cell (idx++));
        keySoft->setBounds (cell (idx++));
        auto last = cell (idx++).reduced (6, 10);
        invert.setBounds (last.removeFromTop (last.getHeight() / 2).reduced (0, 3));
        reset.setBounds (last.reduced (0, 3));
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
        a.key = std::max (0, keyBox.getSelectedId() - 1);
        a.keyAmount = (float) keyAmount->slider.getValue();
        a.keySoft = (float) keySoft->slider.getValue();
        a.invert = invert.getToggleState();
        ed.proc.media.setAdjust (layer, selected, a);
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
        keyBox.setSelectedId (a.key + 1, juce::dontSendNotification);
        keyAmount->slider.setValue (a.keyAmount, juce::dontSendNotification);
        keySoft->slider.setValue (a.keySoft, juce::dontSendNotification);
        invert.setToggleState (a.invert, juce::dontSendNotification);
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
    AdjustKnob* exposure, * contrast, * black, * white, * mid, * saturation, * edges, * fade, * keyAmount, * keySoft;
    juce::ComboBox keyBox;
    juce::TextButton invert, reset;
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

// ---- Listener: live spectrum of its input with the frequency window, and the output meter. ---------
class ListenerScope : public juce::Component
{
public:
    ListenerScope (MayaEditor& e, int l) : ed (e), index (l)
    {
        input = e.proc.apvts.getRawParameterValue (listenerId (l, "input"));
        freq = e.proc.apvts.getRawParameterValue (listenerId (l, "freq"));
        width = e.proc.apvts.getRawParameterValue (listenerId (l, "width"));
    }
    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().reduced (6, 2);
        auto meter = b.removeFromRight (16);
        b.removeFromRight (6);
        g.setColour (juce::Colours::black);
        g.fillRect (b);
        const int in = juce::jlimit (0, 5, (int) input->load());
        const float bw = (float) b.getWidth() / (float) kBands;
        // Window.
        const float f = freq->load(), w = width->load();
        auto xOf = [&] (float hz) { return (float) b.getX() + (std::log2 (hz / 25.0f) * 3.0f + 0.5f) * bw; };
        const float x0 = juce::jlimit ((float) b.getX(), (float) b.getRight(), xOf (f * std::pow (2.0f, -w * 0.5f)));
        const float x1 = juce::jlimit ((float) b.getX(), (float) b.getRight(), xOf (f * std::pow (2.0f, w * 0.5f)));
        g.setColour (kAccent.withAlpha (0.18f));
        g.fillRect (juce::Rectangle<float> (x0, (float) b.getY(), std::max (2.0f, x1 - x0), (float) b.getHeight()));
        for (int k = 0; k < kBands; ++k)
        {
            const float db = 10.0f * std::log10 (ed.view.band (in, k) + 1e-10f);
            const float h = juce::jlimit (0.0f, 1.0f, (db + 70.0f) / 70.0f) * (float) b.getHeight();
            const float x = (float) b.getX() + (float) k * bw;
            const bool inWin = x + bw * 0.5f >= x0 && x + bw * 0.5f <= x1;
            g.setColour (inWin ? theme::text() : theme::dim().withAlpha (0.6f));
            g.fillRect (juce::Rectangle<float> (x + 1.0f, (float) b.getBottom() - h, bw - 2.0f, h));
        }
        g.setColour (theme::frame());
        g.drawRect (b);
        // Output meter.
        const float v = ed.view.listenerValue (index);
        g.setColour (juce::Colours::black);
        g.fillRect (meter);
        g.setColour (kAccent);
        g.fillRect (meter.withTop (meter.getBottom() - (int) std::lround (v * (float) meter.getHeight())));
        g.setColour (theme::frame());
        g.drawRect (meter);
    }

private:
    MayaEditor& ed;
    int index;
    std::atomic<float>* input, * freq, * width;
};

// ---- One modulation slot row: source, target, amount, live bar. ------------------------------------
class ModRow : public juce::Component
{
public:
    ModRow (MayaEditor& e, int s) : ed (e), slot (s)
    {
        auto& ap = e.proc.apvts;
        src.addItemList (sourceChoices(), 1);
        src.setTooltip ("What moves it: a listener (audio), a slow wave (12 s) or a random drift.");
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
        dst.setTooltip ("What it moves: any knob of LOOK or of a layer.");
        addAndMakeVisible (dst);
        dstAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (ap, slotId (s, "dst"), dst);

        amt.setSliderStyle (juce::Slider::LinearBar);
        amt.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        amt.setDoubleClickReturnValue (true, 0.0);
        amt.setTooltip ("How much (-100 % .. +100 % of the target's whole range). Double-click = 0.");
        addAndMakeVisible (amt);
        amtAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (ap, slotId (s, "amt"), amt);
        srcParam = ap.getRawParameterValue (slotId (s, "src"));
        amtParam = ap.getRawParameterValue (slotId (s, "amt"));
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
        g.setColour (theme::dim());
        g.setFont (theme::mono (10.5f));
        g.drawText (juce::String (slot + 1), getLocalBounds().removeFromLeft (18), juce::Justification::centred);
        // Live amount of this slot (source x amount).
        const int s = (int) srcParam->load();
        const float v = s > 0 && s < S_Count ? ed.view.sourceValue (s) * amtParam->load() : 0.0f;
        auto bar = getLocalBounds().removeFromRight (6).reduced (0, 3);
        g.setColour (juce::Colours::black);
        g.fillRect (bar);
        const int h = (int) std::lround (std::abs (v) * (float) bar.getHeight());
        g.setColour (v >= 0 ? kAccent : theme::text());
        g.fillRect (bar.withTop (bar.getBottom() - h));
    }

private:
    MayaEditor& ed;
    int slot;
    juce::ComboBox src, dst;
    juce::Slider amt;
    std::atomic<float>* srcParam, * amtParam;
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

// ---- Page builders --------------------------------------------------------------------------------
Page* buildLayerPage (MayaEditor& e, int l)
{
    auto* p = new Page();
    auto K = [&] (int i) { p->knob (e, layerId (l, i), layerDef (i), targetIndex (l, i)); };
    p->addHeader ("Images", l == 0 ? "back layer" : l == 1 ? "middle layer" : "front layer");
    auto* adjust = new AdjustPanel (e, l);
    p->addWide (new ImageStrip (e, l, *adjust), 104);
    K (L_image); K (L_fly); K (L_light);
    p->newRow();
    K (L_vspeed);
    p->addCell (new Choice (e, layerChoiceId (l, "vclock"), "VID CLOCK", "Free = videos run on their own (loop). Song = they follow FL's song position: "
                                                                       "scrub the playlist and the video scrubs too, every render is the same."));
    p->addWide (adjust, 18 + 116 + 3 * 82 + 4);
    p->addHeader ("Draw");
    K (L_dots); K (L_lines); K (L_mesh); K (L_density);
    K (L_size);
    p->addCell (new Choice (e, layerChoiceId (l, "blend"), "BLEND", "Glow = light adds up (bright, psychedelic). Solid = this layer covers what is behind it."));
    p->addHeader ("Form");
    K (L_depth); K (L_cut); K (L_scale); K (L_z);
    K (L_x); K (L_y); K (L_tilt); K (L_turn);
    K (L_spin);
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

Page* buildAudioPage (MayaEditor& e)
{
    auto* p = new Page();
    p->addHeader ("Send");
    p->addCell (new Choice (e, "G_send", "SEND TO", "Put Maya on another mixer track (e.g. the kick) and send it to A-D: the Maya that shows the picture "
                                                    "can then listen to that track (listener INPUT = Send A-D). No routing needed."));
    p->addWide (new HelpText ("Several tracks: put Maya on the kick, bass, vocal... tracks, set SEND TO A, B, C... there, "
                              "and in the Maya you watch set a listener's INPUT to that send. Or route a track to this one's sidechain."), 40);
    for (int a = 0; a < kListeners; ++a)
    {
        p->addHeader ("Listener " + juce::String (a + 1), a == 0 ? "kick" : a == 1 ? "bass" : a == 2 ? "mids" : "hats");
        p->addWide (new ListenerScope (e, a), 46);
        p->addCell (new Choice (e, listenerId (a, "input"), "INPUT", "Which audio this listener hears: this track, the sidechain input, or a send (A-D) from another Maya."));
        p->addCell (new Choice (e, listenerId (a, "mode"), "MODE", "Level = follows the loudness in its window. Hits = only reacts to sudden jumps (kicks, snares, hats)."));
        static const char* tips[] = {
            "Centre of the frequency window it listens to.",
            "Width of the window in octaves (10 = everything).",
            "Contrast: how many dB below the recent peak count as 0. Small = only the loudest moments move things.",
            "How fast it rises (ms).",
            "How fast it falls back (ms). Hits: how long one hit lasts."
        };
        static const char* keys[] = { "freq", "width", "range", "attack", "release" };
        static const char* caps[] = { "FREQ", "WIDTH", "RANGE", "ATTACK", "RELEASE" };
        for (int i = 0; i < 5; ++i)
        {
            auto* k = new Knob (e, listenerId (a, keys[i]), caps[i], tips[i], -1);
            p->knobs.push_back (k);
            p->addCell (k);
        }
    }
    p->addHeader ("Modulation", "source -> target, amount");
    for (int s = 0; s < kSlots; ++s)
        p->addWide (new ModRow (e, s), 28);
    return p;
}
} // namespace

// ==== VisualView =====================================================================================
VisualView::VisualView (MayaProcessor& p) : proc (p)
{
    state.bind (proc.apvts);
    context.setRenderer (this);
    context.setOpenGLVersionRequired (juce::OpenGLContext::openGL3_2);
    context.setComponentPaintingEnabled (false);
    context.setContinuousRepainting (true);
    context.attachTo (*this);
}

VisualView::~VisualView() { context.detach(); }

void VisualView::newOpenGLContextCreated()
{
    if (! renderer.init())
    {
        const juce::ScopedLock sl (errLock);
        error = renderer.error;
    }
    lastMs = juce::Time::getMillisecondCounterHiRes();
}

void VisualView::openGLContextClosing() { renderer.release(); }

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

    maya::ListenerInputs in;
    proc.readBands (bandStore, in);
    for (size_t i = 0; i < 6; ++i)
        for (size_t k = 0; k < (size_t) kBands; ++k)
            bands[i][k].store (bandStore[i][k], std::memory_order_relaxed);
    state.update (dt, in, frame, proc.songSeconds());
    for (int l = 0; l < kLayers; ++l)
        proc.media.setPlayback (l, frame.videoTime[l], frame.visibleMask[l]);
    for (int a = 0; a < kListeners; ++a)
        listenerOut[(size_t) a].store (frame.listener[a]);
    for (int s = 0; s < S_Count; ++s)
        sourceOut[(size_t) s].store (frame.sources[s]);

    const double scale = context.getRenderingScale();
    const int w = juce::roundToInt (scale * getWidth()), h = juce::roundToInt (scale * getHeight());
    renderer.render (frame, proc.getImages(), w, h, context.getFrameBufferID());
}

// ==== Editor =========================================================================================
MayaEditor::MayaEditor (MayaProcessor& p)
    : AudioProcessorEditor (p), proc (p), view (p)
{
    lnf = std::make_unique<MayaLnf>();
    setLookAndFeel (lnf.get());
    addAndMakeVisible (view);
    view.onDoubleClick = [this] { togglePanel(); };

    const char* names[] = { "LAYER 1", "LAYER 2", "LAYER 3", "LOOK", "AUDIO" };
    for (int i = 0; i < 5; ++i)
    {
        auto* b = tabButtons.add (new juce::TextButton (names[i]));
        b->setComponentID ("tab" + juce::String (i));
        b->setClickingTogglesState (false);
        b->onClick = [this, i] { showTab (i); };
        addAndMakeVisible (b);
        Page* page = i < 3 ? buildLayerPage (*this, i) : i == 3 ? buildLookPage (*this) : buildAudioPage (*this);
        pages.add (page);
        auto* vp = viewports.add (new juce::Viewport());
        vp->setViewedComponent (page, false);
        vp->setScrollBarsShown (true, false);
        vp->setScrollBarThickness (8);
        addChildComponent (vp);
    }
    hideButton.setTooltip ("Hide the panel: picture only (double-click the picture does the same).");
    hideButton.onClick = [this] { togglePanel(); };
    showButton.setTooltip ("Show the panel.");
    showButton.onClick = [this] { togglePanel(); };
    addAndMakeVisible (hideButton);
    addChildComponent (showButton);

    constrainer.setMinimumSize (760, 480);
    setConstrainer (&constrainer);
    setResizable (true, true);
    setSize (1320, 820);
    showTab (1);
    startTimerHz (30);
}

MayaEditor::~MayaEditor()
{
    stopTimer();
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

void MayaEditor::togglePanel()
{
    panelVisible = ! panelVisible;
    for (auto* b : tabButtons) b->setVisible (panelVisible);
    hideButton.setVisible (panelVisible);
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
    g.drawText (info, head.reduced (12, 0).withTrimmedLeft (80).withTrimmedRight (60), juce::Justification::centredLeft);
}

void MayaEditor::resized()
{
    auto b = getLocalBounds();
    if (panelVisible)
    {
        auto panel = b.removeFromRight (kPanelW);
        auto head = panel.removeFromTop (kHeaderH);
        hideButton.setBounds (head.removeFromRight (56).reduced (6, 6));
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

void MayaEditor::timerCallback()
{
    if (! panelVisible)
        return;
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
