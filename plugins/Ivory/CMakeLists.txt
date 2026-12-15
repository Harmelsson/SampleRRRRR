# Ivory — a lifelike, microtonal piano synth (modal string model). See plugins/Ivory/MANUAL.md.
juce_add_plugin(Ivory
    COMPANY_NAME "Partial"
    PLUGIN_MANUFACTURER_CODE Prtl      # shared with Seed, Sane, Strand and Beef; never change after release
    PLUGIN_CODE Ivry                   # unique per plugin, never change after release
    PRODUCT_NAME "Ivory"
    VERSION 0.1.0
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth
    FORMATS VST3 Standalone)

target_sources(Ivory PRIVATE
    Source/IvoryParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(Ivory PUBLIC Source)

target_compile_definitions(Ivory PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Ivory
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
# directly (not the plugin target, see docs/LESSONS.md) to drive the real IvoryProcessor.
#   ./IvoryTests                   run all checks (exit code = number of failures)
#   ./IvoryTests --wav dir         also write before/after demo renders (piano pieces) as WAVs
#   ./IvoryTests --snapshot x.png  also render the editor to a PNG (needs a display: xvfb-run)
#   ./IvoryTests --bench           print CPU use
juce_add_console_app(IvoryTests PRODUCT_NAME "IvoryTests")
target_sources(IvoryTests PRIVATE
    tests/IvoryTests.cpp
    Source/IvoryParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)
target_include_directories(IvoryTests PRIVATE Source)
target_compile_definitions(IvoryTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(IvoryTests PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
    pvst_shared
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_test(NAME IvoryTests COMMAND IvoryTests)
