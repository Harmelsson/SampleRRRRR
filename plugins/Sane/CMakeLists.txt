# Sane — feedback-synthesis drums. See plugins/Sane/README.md and docs/DRUM_RESEARCH.md.
juce_add_plugin(Sane
    COMPANY_NAME "Partial"
    PLUGIN_MANUFACTURER_CODE Prtl      # shared by Seed and Sane; never change after release
    PLUGIN_CODE Sane                   # unique per plugin, never change after release
    PRODUCT_NAME "Sane"
    VERSION 0.3.1
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Drum
    FORMATS VST3 Standalone)

target_sources(Sane PRIVATE
    Source/SaneParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(Sane PUBLIC Source)

target_compile_definitions(Sane PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Sane
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        pvst_shared
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---- Headless tests ----------------------------------------------------------------------
# Run by the agent in-session (Linux) and by CI (Windows) via ctest. SaneTests compiles the
# plugin's processor/editor sources directly (not the plugin target) so it can drive the real
# SaneProcessor: parameters, MIDI, safety stage, state save/load.
#   ./SaneTests                 all checks      ./SaneTests --bench   CPU
#   ./SaneTests --wav dir       also renders example hits to WAV files (for inspection)
#   ./SaneTests --snapshot x.png  render the editor (xvfb-run)
juce_add_console_app(SaneTests PRODUCT_NAME "SaneTests")
target_sources(SaneTests PRIVATE
    tests/SaneTests.cpp
    Source/SaneParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)
target_include_directories(SaneTests PRIVATE Source)
target_compile_definitions(SaneTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(SaneTests PRIVATE
    juce::juce_audio_utils
    pvst_shared
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_test(NAME SaneTests COMMAND SaneTests)
