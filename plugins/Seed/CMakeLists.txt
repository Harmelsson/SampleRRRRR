# Seed — stretched-partial additive synth. See plugins/Seed/README.md.
juce_add_plugin(Seed
    COMPANY_NAME "Partial"
    PLUGIN_MANUFACTURER_CODE Prtl      # shared by Seed and Sane; never change after release
    PLUGIN_CODE Seed                   # unique per plugin, never change after release
    PRODUCT_NAME "Seed"
    VERSION 0.8.0
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth
    FORMATS VST3 Standalone)

target_sources(Seed PRIVATE
    Source/SeedParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(Seed PUBLIC Source)

target_compile_definitions(Seed PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Seed
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        pvst_shared
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---- Headless tests ----------------------------------------------------------------------
# Run by the agent in-session (Linux) and by CI (Windows) via ctest. SeedTests compiles the
# plugin's processor/editor sources directly (not the plugin target) so it can drive the real
# SeedProcessor: parameters, MIDI, safety stage, state save/load.
#   ./SeedTests                   run all checks (non-zero exit on failure)
#   ./SeedTests --snapshot x.png  also render the editor to a PNG (needs a display: xvfb-run)
juce_add_console_app(SeedTests PRODUCT_NAME "SeedTests")
target_sources(SeedTests PRIVATE
    tests/SeedTests.cpp
    Source/SeedParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)
target_include_directories(SeedTests PRIVATE Source)
target_compile_definitions(SeedTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(SeedTests PRIVATE
    juce::juce_audio_utils
    pvst_shared
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_test(NAME SeedTests COMMAND SeedTests)
