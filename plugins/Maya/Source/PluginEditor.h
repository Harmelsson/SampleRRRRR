#pragma once
// Maya — the window: the live picture (OpenGL) on the left, the MODULATORS side panel (listeners and
// other sources: drag one onto any knob), and the control panel on the right (tabs LAYER 1-3, LOOK,
// AUDIO). Resizable; HIDE (or double-click the picture) = picture only; MOD = side panel on / off.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_opengl/juce_opengl.h>
#include "PluginProcessor.h"
#include "Renderer.h"
#include "VisualState.h"

namespace maya { constexpr const char* kVersion = "0.4.0"; }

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
    maya::VisualState state;
    maya::Frame frame;
    double lastMs = 0.0;
    std::array<std::array<float, maya::kBands>, maya::kListeners> bandStore {};
    std::array<std::atomic<float>, maya::kListeners> listenerOut {};
    std::array<std::atomic<float>, maya::S_Count> sourceOut {};
    std::atomic<float> fpsOut { 0.0f };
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

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MayaEditor)
};
