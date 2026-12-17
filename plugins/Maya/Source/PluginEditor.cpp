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

// ---- One image slot of a layer: thumbnail, click = menu, drop a file = load. ----------------------
class ImageSlot : public juce::Component, public juce::FileDragAndDropTarget, public juce::SettableTooltipClient
{
public:
    ImageSlot (MayaEditor& e, int l, int s) : ed (e), layer (l), slot (s)
    {
        setTooltip ("Image " + juce::String (s + 1) + ": click to load a picture (png / jpg / gif) or pick a built-in one; "
                    "or drag an image file here. Transparent PNG cut-outs work best for figures.");
        imageParam = e.proc.apvts.getRawParameterValue (layerId (l, L_image));
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (3.0f);
        g.setColour (juce::Colours::black);
        g.fillRect (b);
        const auto img = ed.proc.getImage (layer, slot);
        auto pic = b.reduced (2.0f).withTrimmedBottom (14.0f);
        if (img != nullptr && img->thumbnail.isValid())
            g.drawImage (img->thumbnail, pic, juce::RectanglePlacement::centred);
        else
        {
            g.setColour (theme::dim());
            g.setFont (theme::sans (11.0f));
            g.drawText ("empty", pic, juce::Justification::centred);
        }
        // How much this slot is showing right now (IMAGE knob position).
        const float v = imageParam->load();
        const float weight = std::max (0.0f, 1.0f - std::abs (v - (float) slot));
        g.setColour (weight > 0.0f ? kAccent.withAlpha (0.35f + 0.65f * weight) : theme::frame());
        g.drawRect (b, weight > 0.0f ? 2.0f : 1.0f);
        g.setColour (dragOver ? kAccent : theme::dim());
        g.setFont (theme::sans (10.0f));
        g.drawText (juce::String (slot + 1) + "  " + (img != nullptr ? img->name : juce::String()),
                    b.removeFromBottom (14.0f).reduced (3.0f, 0.0f), juce::Justification::centredLeft, true);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        juce::PopupMenu m, builtins;
        m.addItem (1, "Load image file...");
        const auto names = builtinNames();
        for (int i = 0; i < names.size(); ++i)
            builtins.addItem (100 + i, names[i]);
        m.addSubMenu ("Built-in", builtins);
        m.addSeparator();
        m.addItem (2, "Empty (dots scatter into nothing)");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this] (int r)
        {
            if (r == 1) choose();
            else if (r == 2) ed.proc.setImage (layer, slot, nullptr);
            else if (r >= 100) ed.proc.setImage (layer, slot, MayaProcessor::builtin (r - 100));
        });
    }

    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        return files.size() > 0 && juce::File (files[0]).hasFileExtension ("png;jpg;jpeg;gif;bmp");
    }
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override
    {
        dragOver = false;
        load (juce::File (files[0]));
    }

private:
    void choose()
    {
        chooser = std::make_unique<juce::FileChooser> ("Pick an image", juce::File(), "*.png;*.jpg;*.jpeg;*.gif;*.bmp");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) load (fc.getResult()); });
    }
    void load (const juce::File& f)
    {
        if (auto img = loadImageFile (f))
            ed.proc.setImage (layer, slot, img);
        repaint();
    }

    MayaEditor& ed;
    int layer, slot;
    std::atomic<float>* imageParam;
    bool dragOver = false;
    std::unique_ptr<juce::FileChooser> chooser;
};

class ImageStrip : public juce::Component, public juce::SettableTooltipClient
{
public:
    ImageStrip (MayaEditor& e, int layer)
    {
        for (int s = 0; s < kImages; ++s)
            addAndMakeVisible (slots.add (new ImageSlot (e, layer, s)));
    }
    void resized() override
    {
        auto b = getLocalBounds();
        const int w = b.getWidth() / kImages;
        for (auto* s : slots)
            s->setBounds (b.removeFromLeft (w));
    }
    void refresh() { for (auto* s : slots) s->repaint(); }
    juce::OwnedArray<ImageSlot> slots;
};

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
            if (t < G_Count) look.addItem (t + 2, name);
            else layers[(t - G_Count) / L_Count].addItem (t + 2, name);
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
    auto K = [&] (int i) { p->knob (e, layerId (l, i), layerDef (i), G_Count + l * L_Count + i); };
    p->addHeader ("Images", l == 0 ? "back layer" : l == 1 ? "middle layer" : "front layer");
    p->addWide (new ImageStrip (e, l), 104);
    K (L_image); K (L_fly); K (L_light);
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
    state.update (dt, in, frame);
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
