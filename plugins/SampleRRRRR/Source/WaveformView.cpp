#include "WaveformView.h"
#include "ClipExporter.h"

namespace Colours
{
    const juce::Colour background  { 0xff15171c };
    const juce::Colour outOfWindow { 0xff0d0e11 };
    const juce::Colour ruler       { 0xff1d2027 };
    const juce::Colour barLine     { 0x40ffffff };
    const juce::Colour beatLine    { 0x1cffffff };
    const juce::Colour stepLine    { 0x0cffffff };
    const juce::Colour wave        { 0xff4fd1c5 };
    const juce::Colour selection   { 0xffffb347 };
    const juce::Colour text        { 0xffc8ccd4 };
}

static constexpr int kRulerHeight = 18;
static constexpr int kEdgeGrabPixels = 5;
static constexpr int64_t kMinViewSamples = 64;

WaveformView::WaveformView (SampleRRRRRProcessor& p) : processor (p)
{
    setOpaque (true);
    setComponentID ("waveform");
    updateView();
    startTimerHz (30);
}

void WaveformView::timerCallback()
{
    updateView();
    repaint();
}

void WaveformView::updateView()
{
    now = processor.getBuffer().getTotalWritten();
    visibleStart = processor.getVisibleStart();
    const int64_t window = std::max<int64_t> (kMinViewSamples, processor.getWindowLengthSamples());

    if (holdView)
        return;

    if (zoomedToFit)
        viewLength = window;

    viewLength = juce::jlimit (kMinViewSamples, window, viewLength);

    if (followLive || viewStart + viewLength > now)
        viewStart = now - viewLength;

    viewStart = std::max (viewStart, now - window);

    clampSelection();
}

double WaveformView::sampleToX (double sample) const noexcept
{
    return (sample - (double) viewStart) / (double) viewLength * getWidth();
}

double WaveformView::xToSample (double x) const noexcept
{
    return (double) viewStart + x / std::max (1, getWidth()) * (double) viewLength;
}

int64_t WaveformView::snap (int64_t sample, bool snapEnabled) const
{
    const auto mode = processor.getSnapMode();
    const auto grid = processor.getGridInfo();
    const double step = grid.stepQuarters (mode);

    if (! snapEnabled || step <= 0.0)
        return sample;

    const double ppq = std::round (grid.sampleToPpq ((double) sample) / step) * step;
    return (int64_t) std::llround (grid.ppqToSample (ppq));
}

void WaveformView::clampSelection()
{
    if (! hasSelection() || dragMode != DragMode::none)
        return;

    selStart = std::max (selStart, visibleStart);
    selEnd = std::min (selEnd, now);

    if (selEnd <= selStart)
        clearSelection();
}

void WaveformView::clearSelection()
{
    const bool had = hasSelection();
    selStart = selEnd = 0;

    if (had && onSelectionChanged)
        onSelectionChanged();
}

void WaveformView::setSelection (int64_t start, int64_t end)
{
    selStart = std::min (start, end);
    selEnd = std::max (start, end);
    clampSelection();

    if (onSelectionChanged)
        onSelectionChanged();
}

void WaveformView::zoomToFit()
{
    zoomedToFit = true;
    followLive = true;
    updateView();
    repaint();
}

//==============================================================================
void WaveformView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);

    const auto bounds = getLocalBounds();
    auto ruler = bounds.withHeight (kRulerHeight);
    const auto waveArea = bounds.withTrimmedTop (kRulerHeight);

    g.setColour (Colours::ruler);
    g.fillRect (ruler);

    // Area with no audio (before the window, or not recorded yet).
    const float firstX = (float) juce::jlimit (0.0, (double) getWidth(), sampleToX ((double) visibleStart));
    g.setColour (Colours::outOfWindow);
    g.fillRect (juce::Rectangle<float> (0.0f, (float) waveArea.getY(), firstX, (float) waveArea.getHeight()));

    const auto grid = processor.getGridInfo();
    paintGrid (g, bounds, grid);

    {
        const juce::ScopedLock sl (processor.getBufferLock());
        auto lanes = waveArea.toFloat().reduced (0.0f, 4.0f);
        const float laneHeight = lanes.getHeight() / (float) RollingBuffer::kNumChannels;

        for (int ch = 0; ch < RollingBuffer::kNumChannels; ++ch)
            paintWaveform (g, lanes.removeFromTop (laneHeight), ch);
    }

    // Selection
    if (hasSelection())
    {
        const float x0 = (float) sampleToX ((double) selStart);
        const float x1 = (float) sampleToX ((double) selEnd);
        const juce::Rectangle<float> sel (x0, (float) waveArea.getY(), x1 - x0, (float) waveArea.getHeight());

        g.setColour (Colours::selection.withAlpha (0.18f));
        g.fillRect (sel);
        g.setColour (Colours::selection);
        g.drawVerticalLine (juce::roundToInt (x0), (float) waveArea.getY(), (float) waveArea.getBottom());
        g.drawVerticalLine (juce::roundToInt (x1), (float) waveArea.getY(), (float) waveArea.getBottom());

        const double seconds = (double) (selEnd - selStart) / grid.sampleRate;
        const double quarters = seconds * grid.bpm / 60.0;
        juce::String label = juce::String (seconds, 3) + " s  |  " + juce::String (quarters, 2) + " beats";

        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        const int labelWidth = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), label) + 12;
        auto labelBox = juce::Rectangle<int> ((int) x0 + 2, waveArea.getY() + 4, labelWidth, 18);
        labelBox.setX (juce::jlimit (0, std::max (0, getWidth() - labelWidth), labelBox.getX()));
        g.setColour (Colours::selection.withAlpha (0.85f));
        g.fillRoundedRectangle (labelBox.toFloat(), 3.0f);
        g.setColour (juce::Colours::black);
        g.drawText (label, labelBox, juce::Justification::centred);
    }

    g.setFont (juce::Font (juce::FontOptions (13.0f)));

    if (now == visibleStart)
    {
        g.setColour (Colours::text.withAlpha (0.6f));
        g.drawText ("Listening... play audio through this mixer track", waveArea, juce::Justification::centred);
    }

    if (processor.isFrozen())
    {
        g.setColour (juce::Colour (0xff6fa8ff));
        g.drawText ("FROZEN", ruler.reduced (6, 0), juce::Justification::centredRight);
    }
}

void WaveformView::paintGrid (juce::Graphics& g, juce::Rectangle<int> area, const GridInfo& grid)
{
    const double width = area.getWidth();
    const double pixelsPerQuarter = grid.samplesPerQuarter() / (double) viewLength * width;
    const double ppqStart = grid.sampleToPpq ((double) viewStart);
    const double ppqEnd = grid.sampleToPpq ((double) (viewStart + viewLength));
    const double barQ = grid.quartersPerBar();

    auto drawLines = [&] (double stepQ, juce::Colour colour)
    {
        if (stepQ * pixelsPerQuarter < 6.0)
            return false;

        g.setColour (colour);
        for (double q = std::ceil (ppqStart / stepQ) * stepQ; q <= ppqEnd; q += stepQ)
        {
            const float x = (float) sampleToX (grid.ppqToSample (q));
            g.drawVerticalLine (juce::roundToInt (x), (float) kRulerHeight, (float) area.getBottom());
        }
        return true;
    };

    drawLines (0.25, Colours::stepLine);
    drawLines (1.0, Colours::beatLine);

    // Bars: thin out if they get too dense.
    double barStep = barQ;
    while (barStep * pixelsPerQuarter < 6.0)
        barStep *= 2.0;
    drawLines (barStep, Colours::barLine);

    // Bar numbers in the ruler.
    double labelStep = barQ;
    while (labelStep * pixelsPerQuarter < 40.0)
        labelStep *= 2.0;

    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.setColour (Colours::text.withAlpha (0.7f));

    for (double q = std::ceil (ppqStart / labelStep) * labelStep; q <= ppqEnd; q += labelStep)
    {
        const int x = juce::roundToInt (sampleToX (grid.ppqToSample (q)));
        const int bar = (int) std::floor (q / barQ + 1e-6) + 1;
        g.drawVerticalLine (x, 10.0f, (float) kRulerHeight);
        g.drawText (juce::String (bar), x + 3, 0, 40, kRulerHeight, juce::Justification::centredLeft);
    }
}

void WaveformView::paintWaveform (juce::Graphics& g, juce::Rectangle<float> lane, int channel)
{
    const auto& buffer = processor.getBuffer();
    const float centre = lane.getCentreY();
    const float halfHeight = lane.getHeight() * 0.5f - 1.0f;
    const double samplesPerPixel = (double) viewLength / std::max (1, getWidth());

    g.setColour (Colours::wave.withAlpha (0.15f));
    g.drawHorizontalLine (juce::roundToInt (centre), lane.getX(), lane.getRight());
    g.setColour (Colours::wave);

    if (samplesPerPixel < 1.0)
    {
        // Zoomed in past one sample per pixel: draw the actual sample curve.
        juce::Path path;
        const int64_t first = std::max (visibleStart, viewStart - 1);
        const int64_t last = std::min (now - 1, viewStart + viewLength + 1);
        bool started = false;

        for (int64_t s = first; s <= last; ++s)
        {
            const float x = (float) sampleToX ((double) s);
            const float y = centre - juce::jlimit (-1.0f, 1.0f, buffer.getSample (channel, s)) * halfHeight;
            if (! started) { path.startNewSubPath (x, y); started = true; }
            else           path.lineTo (x, y);
        }

        g.strokePath (path, juce::PathStrokeType (1.2f));
        return;
    }

    for (int x = 0; x < getWidth(); ++x)
    {
        const int64_t s0 = viewStart + (int64_t) std::floor (x * samplesPerPixel);
        const int64_t s1 = std::max (s0 + 1, viewStart + (int64_t) std::floor ((x + 1) * samplesPerPixel));

        if (s1 <= visibleStart || s0 >= now)
            continue;

        const auto peak = buffer.getPeak (channel, std::max (s0, visibleStart), s1);
        const float top = centre - juce::jlimit (-1.0f, 1.0f, peak.max) * halfHeight;
        const float bottom = centre - juce::jlimit (-1.0f, 1.0f, peak.min) * halfHeight;
        g.fillRect ((float) x, top, 1.0f, std::max (1.0f, bottom - top));
    }
}

//==============================================================================
void WaveformView::mouseMove (const juce::MouseEvent& e)
{
    if (hasSelection())
    {
        const double x0 = sampleToX ((double) selStart), x1 = sampleToX ((double) selEnd);

        if (std::abs (e.x - x0) <= kEdgeGrabPixels || std::abs (e.x - x1) <= kEdgeGrabPixels)
            return setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);

        if (e.x > x0 && e.x < x1)
            return setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    setMouseCursor (juce::MouseCursor::IBeamCursor);
}

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu menu;
        menu.addItem ("Select everything", [this]
        {
            selStart = visibleStart;
            selEnd = now;
            if (onSelectionChanged) onSelectionChanged();
        });
        menu.addItem ("Clear selection", hasSelection(), false, [this] { clearSelection(); });
        menu.addItem ("Save selection without dragging", hasSelection(), false, [this] { saveSelection(); });
        menu.addSeparator();
        menu.addItem ("Zoom out", [this] { zoomToFit(); });
        menu.addItem ("Open saved clips folder", [] { ClipExporter::getCaptureFolder().createDirectory(); ClipExporter::getCaptureFolder().startAsProcess(); });
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
        return;
    }

    holdView = true;
    const bool snapOn = ! e.mods.isAltDown();
    const auto sample = juce::jlimit (visibleStart, now, (int64_t) std::llround (xToSample (e.x)));

    if (hasSelection())
    {
        const double x0 = sampleToX ((double) selStart), x1 = sampleToX ((double) selEnd);

        if (std::abs (e.x - x0) <= kEdgeGrabPixels) { dragMode = DragMode::resizeStart; return; }
        if (std::abs (e.x - x1) <= kEdgeGrabPixels) { dragMode = DragMode::resizeEnd;   return; }
        if (e.x > x0 && e.x < x1)                   { dragMode = DragMode::exportPending; return; }
    }

    dragMode = DragMode::selecting;
    dragAnchor = snap (sample, snapOn);
    selStart = selEnd = dragAnchor;
    repaint();
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;

    const bool snapOn = ! e.mods.isAltDown();
    const auto sample = snap (juce::jlimit (visibleStart, now, (int64_t) std::llround (xToSample (e.x))), snapOn);

    switch (dragMode)
    {
        case DragMode::selecting:
            selStart = std::min (dragAnchor, sample);
            selEnd = std::max (dragAnchor, sample);
            break;

        case DragMode::resizeStart:
            selStart = sample;
            if (selStart > selEnd) { std::swap (selStart, selEnd); dragMode = DragMode::resizeEnd; }
            break;

        case DragMode::resizeEnd:
            selEnd = sample;
            if (selEnd < selStart) { std::swap (selStart, selEnd); dragMode = DragMode::resizeStart; }
            break;

        case DragMode::exportPending:
            if (e.getDistanceFromDragStart() > 4)
            {
                dragMode = DragMode::exported;
                holdView = false;
                startExternalDrag (this);
            }
            break;

        case DragMode::exported:
        case DragMode::none:
            break;
    }

    repaint();
}

void WaveformView::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;

    // A plain click (no drag) outside a selection clears it.
    if (dragMode == DragMode::selecting && e.getDistanceFromDragStart() < 3)
        selStart = selEnd = 0;

    dragMode = DragMode::none;
    holdView = false;
    clampSelection();

    if (onSelectionChanged)
        onSelectionChanged();

    repaint();
}

void WaveformView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;

    selStart = visibleStart;
    selEnd = now;
    if (onSelectionChanged) onSelectionChanged();
    repaint();
}

void WaveformView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const int64_t window = std::max<int64_t> (kMinViewSamples, processor.getWindowLengthSamples());
    const bool scroll = e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY);

    if (scroll)
    {
        const float delta = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        viewStart -= (int64_t) (delta * 0.5 * (double) viewLength);
        viewStart = std::max (viewStart, now - window);
        zoomedToFit = false;
        // Scrolling all the way to the right resumes following new audio.
        followLive = viewStart + viewLength >= now;
    }
    else
    {
        const double anchor = xToSample (e.x);
        const double proportion = (double) e.x / std::max (1, getWidth());
        const double factor = std::exp (-(double) wheel.deltaY * 2.0);

        viewLength = juce::jlimit (kMinViewSamples, window, (int64_t) std::llround ((double) viewLength * factor));
        viewStart = (int64_t) std::llround (anchor - proportion * (double) viewLength);
        zoomedToFit = viewLength >= window;
        followLive = zoomedToFit || viewStart + viewLength >= now;
    }

    updateView();
    repaint();
}

//==============================================================================
void WaveformView::startExternalDrag (juce::Component* source)
{
    clampSelection();
    if (! hasSelection())
        return;

    const auto file = ClipExporter::writeClip (processor, selStart, selEnd);
    if (! file.existsAsFile())
        return;

    if (onClipSaved)
        onClipSaved (file);

    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, source);
}

juce::File WaveformView::saveSelection()
{
    clampSelection();
    if (! hasSelection())
        return {};
    auto file = ClipExporter::writeClip (processor, selStart, selEnd);
    if (file.existsAsFile() && onClipSaved)
        onClipSaved (file);
    return file;
}
