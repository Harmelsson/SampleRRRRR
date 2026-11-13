#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

// Scrolling waveform of the rolling buffer with zoom, click-and-drag selection
// (optionally snapped to the host's beat grid) and drag-out of the selection as
// a WAV file.
//
// Positions are absolute sample indices (see RollingBuffer), so a selection
// stays on the same audio while newer audio keeps coming in.
class WaveformView : public juce::Component,
                     private juce::Timer
{
public:
    explicit WaveformView (SampleRRRRRProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override {}

    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    bool hasSelection() const noexcept { return selEnd > selStart; }
    void clearSelection();
    void setSelection (int64_t start, int64_t end);
    void zoomToFit();

    // Writes the selection to a WAV and starts an OS-level file drag from `source`.
    void startExternalDrag (juce::Component* source);
    // Writes the selection to the capture folder without dragging. Returns the file.
    juce::File saveSelection();

    std::function<void()> onSelectionChanged;
    std::function<void (const juce::File&)> onClipSaved;

private:
    enum class DragMode { none, selecting, resizeStart, resizeEnd, exportPending, exported };

    void timerCallback() override;
    void updateView();
    double sampleToX (double sample) const noexcept;
    double xToSample (double x) const noexcept;
    int64_t snap (int64_t sample, bool snapEnabled) const;
    void clampSelection();

    void paintGrid (juce::Graphics&, juce::Rectangle<int> area, const GridInfo&);
    void paintWaveform (juce::Graphics&, juce::Rectangle<float> lane, int channel);

    SampleRRRRRProcessor& processor;

    // Current view in absolute samples.
    int64_t viewStart = 0, viewLength = 1;
    int64_t now = 0, visibleStart = 0;
    bool followLive = true;
    bool zoomedToFit = true;
    bool holdView = false; // view stays put while the mouse is down

    int64_t selStart = 0, selEnd = 0, dragAnchor = 0;
    DragMode dragMode = DragMode::none;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WaveformView)
};
