#pragma once
// Maya — the window: the live picture (OpenGL) on the left, the MODULATORS side panel (listeners and
// other sources: drag one onto any knob), and the control panel on the right (tabs LAYER 1-3, LOOK,
// AUDIO). Resizable; HIDE (or double-click the picture) = picture only; MOD = side panel on / off.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_opengl/juce_opengl.h>
#include "PluginProcessor.h"
#include "Renderer.h"
#include "PictureDriver.h"
#include "VisualState.h"

namespace maya { constexpr const char* kVersion = "0.5.0"; }

/// The live picture. Renders on JUCE's GL thread, every screen refresh.
class VisualView : public juce::Component, private juce::OpenGLRenderer
{
public:
    explicit VisualView (MayaProcessor&);
    ~VisualView() override;

    std::function<void()> onDoubleClick;
    void mouseDoubleClick (const juce::MouseEvent&) override { if (onDoubleClick) onDoubleClick(); }
    /// Stops the GL thread. The editor calls this FIRST in its destructor, before any of its parts
    /// is destroyed (detaching only in our own destructor is too late: by then the editor around us is
    /// half gone, and JUCE's GL thread may still be rendering into it -> crash when Maya is removed).
    void shutdownGL();
    /// Re-creates the GL window (detach + attach): after a screen / scale change it can keep a wrong size.
    /// The picture's state lives in the processor, so nothing jumps.
    void reattachGL();
    /// Message thread: the size (physical pixels) the GL window should have; the GL thread compares it
    /// with the real one and raises `glWindowWrong` if they disagree for a while (see GLWindowCheck.h).
    void setExpectedPhysicalSize (int w, int h) { expectedW.store (w); expectedH.store (h); }
    bool takeGLWindowWrong() { return glWindowWrong.exchange (false); }

    float displayed (int target) const { return state.displayed (target); }
    float listenerValue (int l) const { return listenerOut[(size_t) l].load(); }
    float sourceValue (int s) const { return sourceOut[(size_t) s].load(); }
    float fps() const { return fpsOut.load(); }
    juce::String rendererError() const { const juce::ScopedLock sl (errLock); return error; }

private:
    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;

    MayaProcessor& proc;
    juce::OpenGLContext context;
    maya::Renderer renderer;
    maya::PictureDriver driver;   // state update + window + video export frames (PictureDriver.h)
    maya::VisualState& state;   // the processor's (survives the window)
    maya::Frame& frame;
    double lastMs = 0.0;
    std::array<std::atomic<float>, maya::kListeners> listenerOut {};
    std::array<std::atomic<float>, maya::S_Count> sourceOut {};
    std::atomic<float> fpsOut { 0.0f };
    std::atomic<int> expectedW { 0 }, expectedH { 0 };
    std::atomic<bool> glWindowWrong { false };
    int wrongFrames = 0;
    float fpsSmooth = 60.0f;
    juce::CriticalSection errLock;
    juce::String error;
};

class MayaEditor : public juce::AudioProcessorEditor, public juce::DragAndDropContainer, private juce::Timer
{
    // Declared first = destroyed last: every child component may still use it while being destroyed.
    std::unique_ptr<juce::LookAndFeel> lnf;

public:
    explicit MayaEditor (MayaProcessor&);
    ~MayaEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Used by the panel's pieces.
    MayaProcessor& proc;
    VisualView view;
    void togglePanel();
    void toggleRail();
    /// Shows the tab that holds the knob of modulation target `t`.
    void showTargetTab (int t);

private:
    void timerCallback() override;
    void showTab (int index);
    void setScaleFactor (float) override;
    /// After a scale / screen change: re-create the GL window and make the host re-fit its window.
    void scheduleScreenRefresh();
    void checkScreen();

    juce::OwnedArray<juce::Component> pages;     // one per tab
    juce::OwnedArray<juce::Viewport> viewports;
    juce::OwnedArray<juce::TextButton> tabButtons;
    juce::TextButton hideButton { "HIDE" }, showButton { "<" }, railButton { "MOD" };
    std::unique_ptr<juce::Component> rail;      // the MODULATORS side panel (ModRail, PluginEditor.cpp)
    std::function<void()> railSync;
    int currentTab = 0;
    bool panelVisible = true, railVisible = true;
    juce::TooltipWindow tooltips { this, 500 };
    juce::ComponentBoundsConstrainer constrainer;
    std::unique_ptr<juce::NativeScaleFactorNotifier> scaleNotifier;
    double refreshAt = 0.0;          // ms (Time::getMillisecondCounterHiRes) of a pending screen refresh, 0 = none
    int glRepairs = 0;               // GL window re-creations because of a wrong size (capped: no endless loop)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MayaEditor)
};
