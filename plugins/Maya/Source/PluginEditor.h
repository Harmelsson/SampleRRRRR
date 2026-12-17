#pragma once
// Maya — the window: the live picture (OpenGL) on the left, the control panel on the right
// (tabs LAYER 1-3, LOOK, AUDIO). Resizable; HIDE (or double-click the picture) = picture only.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_opengl/juce_opengl.h>
#include "PluginProcessor.h"
#include "Renderer.h"
#include "VisualState.h"

namespace maya { constexpr const char* kVersion = "0.1.0"; }

/// The live picture. Renders on JUCE's GL thread, every screen refresh.
class VisualView : public juce::Component, private juce::OpenGLRenderer
{
public:
    explicit VisualView (MayaProcessor&);
    ~VisualView() override;

    std::function<void()> onDoubleClick;
    void mouseDoubleClick (const juce::MouseEvent&) override { if (onDoubleClick) onDoubleClick(); }

    float displayed (int target) const { return state.displayed (target); }
    float listenerValue (int l) const { return listenerOut[(size_t) l].load(); }
    float band (int input, int k) const { return bands[(size_t) input][(size_t) k].load(); }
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
    std::array<std::array<float, maya::kBands>, 6> bandStore {};
    std::array<std::array<std::atomic<float>, maya::kBands>, 6> bands {};
    std::array<std::atomic<float>, maya::kListeners> listenerOut {};
    std::array<std::atomic<float>, maya::S_Count> sourceOut {};
    std::atomic<float> fpsOut { 0.0f };
    float fpsSmooth = 60.0f;
    juce::CriticalSection errLock;
    juce::String error;
};

class MayaEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit MayaEditor (MayaProcessor&);
    ~MayaEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Used by the panel's pieces.
    MayaProcessor& proc;
    VisualView view;
    void togglePanel();

private:
    void timerCallback() override;
    void showTab (int index);

    juce::OwnedArray<juce::Component> pages;     // one per tab
    juce::OwnedArray<juce::Viewport> viewports;
    juce::OwnedArray<juce::TextButton> tabButtons;
    juce::TextButton hideButton { "HIDE" }, showButton { "<" };
    int currentTab = 1;
    bool panelVisible = true;
    std::unique_ptr<juce::LookAndFeel> lnf;
    juce::TooltipWindow tooltips { this, 500 };
    juce::ComponentBoundsConstrainer constrainer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MayaEditor)
};
