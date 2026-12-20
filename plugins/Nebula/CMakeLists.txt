# Nebula — spiral sound-mangling sampler (instrument). A sample is analysed into a spectrum and played back
# through a phase vocoder; its sound glows on a pitch spiral (one turn = one octave), where you paint (stretch /
# bright / erase), drop gravity wells (pull / push pitches), draw a speed curve on the time ring and GROW variations.
# See MANUAL.md.
juce_add_plugin(Nebula
    COMPANY_NAME "Partial"
    PLUGIN_MANUFACTURER_CODE Prtl      # shared with all Partial plugins; never change after release
    PLUGIN_CODE Nbla                   # unique per plugin, never change after release
    PRODUCT_NAME "Nebula"
    VERSION 0.1.0
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Sampler
    FORMATS VST3 Standalone)

target_sources(Nebula PRIVATE
    Source/NebulaParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(Nebula PUBLIC Source)

target_compile_definitions(Nebula PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Nebula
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
# directly (not the plugin target, see docs/LESSONS.md) to drive the real NebulaProcessor.
#   ./NebulaTests                   run all checks (exit code = number of failures)
#   ./NebulaTests --wav dir         also write demo renders as WAVs
#   ./NebulaTests --snapshot x.png  also render the editor to a PNG (needs a display: xvfb-run)
#   ./NebulaTests --bench           print CPU use
juce_add_console_app(NebulaTests PRODUCT_NAME "NebulaTests")
target_sources(NebulaTests PRIVATE
    tests/NebulaTests.cpp
    Source/NebulaParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)
target_include_directories(NebulaTests PRIVATE Source)
target_compile_definitions(NebulaTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(NebulaTests PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
    pvst_shared
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_test(NAME NebulaTests COMMAND NebulaTests)
