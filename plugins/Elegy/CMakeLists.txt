# Elegy — a modern concert grand (physically modelled: hammer, coupled strings, soundboard) with a lush hall,
# microtonal like Ivory. See plugins/Elegy/MANUAL.md.
juce_add_plugin(Elegy
    COMPANY_NAME "Partial"
    PLUGIN_MANUFACTURER_CODE Prtl      # shared with every Partial plugin; never change after release
    PLUGIN_CODE Elgy                   # unique per plugin, never change after release
    PRODUCT_NAME "Elegy"
    VERSION 0.1.0
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth
    FORMATS VST3 Standalone)

target_sources(Elegy PRIVATE
    Source/ElegyParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(Elegy PUBLIC Source)

target_compile_definitions(Elegy PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Elegy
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
# directly (not the plugin target, see docs/LESSONS.md) to drive the real ElegyProcessor.
#   ./ElegyTests                   run all checks (exit code = number of failures)
#   ./ElegyTests --wav dir         also write before/after demo renders (piano pieces) as WAVs
#   ./ElegyTests --snapshot x.png  also render the editor to a PNG (needs a display: xvfb-run)
#   ./ElegyTests --bench           print CPU use
juce_add_console_app(ElegyTests PRODUCT_NAME "ElegyTests")
target_sources(ElegyTests PRIVATE
    tests/ElegyTests.cpp
    Source/ElegyParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)
target_include_directories(ElegyTests PRIVATE Source)
target_compile_definitions(ElegyTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(ElegyTests PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
    pvst_shared
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_test(NAME ElegyTests COMMAND ElegyTests)
