# Vortex — circular frequency field: the spectrum is drawn around a circle (low left, high right,
# left channel on top, right channel below). Move its center, drop black holes, stir a whirlpool. See MANUAL.md.
juce_add_plugin(Vortex
    COMPANY_NAME "Partial"
    PLUGIN_MANUFACTURER_CODE Prtl      # shared with Seed, Sane, Strand and Beef; never change after release
    PLUGIN_CODE Vrtx                   # unique per plugin, never change after release
    PRODUCT_NAME "Vortex"
    VERSION 0.3.0
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Filter
    FORMATS VST3 Standalone)

target_sources(Vortex PRIVATE
    Source/VortexParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(Vortex PUBLIC Source)

target_compile_definitions(Vortex PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Vortex
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        pvst_shared
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---- Headless tests ----------------------------------------------------------------------
# Run by the agent in-session (Linux) and by CI (Windows) via ctest. Compiles the plugin's sources
# directly (not the plugin target, see docs/LESSONS.md) to drive the real VortexProcessor.
#   ./VortexTests                   run all checks (exit code = number of failures)
#   ./VortexTests --wav dir         also write demo renders as WAVs
#   ./VortexTests --snapshot x.png  also render the editor to a PNG (needs a display: xvfb-run)
#   ./VortexTests --bench           print CPU use
juce_add_console_app(VortexTests PRODUCT_NAME "VortexTests")
target_sources(VortexTests PRIVATE
    tests/VortexTests.cpp
    Source/VortexParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)
target_include_directories(VortexTests PRIVATE Source)
target_compile_definitions(VortexTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(VortexTests PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
    pvst_shared
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_test(NAME VortexTests COMMAND VortexTests)
