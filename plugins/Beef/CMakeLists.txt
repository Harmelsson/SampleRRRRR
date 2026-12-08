# Beef — sample beefer: an audio effect with a few macro knobs that makes any input (drums, vocals,
# bass, synths) heavy, bassy and analog-sounding. See plugins/Beef/README.md (the manual).
juce_add_plugin(Beef
    COMPANY_NAME "Partial"
    PLUGIN_MANUFACTURER_CODE Prtl      # shared with Seed, Sane and Strand; never change after release
    PLUGIN_CODE Beef                   # unique per plugin, never change after release
    PRODUCT_NAME "Beef"
    VERSION 0.1.0
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Distortion
    FORMATS VST3 Standalone)

target_sources(Beef PRIVATE
    Source/BeefParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(Beef PUBLIC Source)

target_compile_definitions(Beef PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Beef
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
# directly (not the plugin target, see docs/LESSONS.md) to drive the real BeefProcessor.
#   ./BeefTests                   run all checks (exit code = number of failures)
#   ./BeefTests --wav dir         also write before/after demo renders (drums, voice, bass) as WAVs
#   ./BeefTests --snapshot x.png  also render the editor to a PNG (needs a display: xvfb-run)
#   ./BeefTests --bench           print CPU use
juce_add_console_app(BeefTests PRODUCT_NAME "BeefTests")
target_sources(BeefTests PRIVATE
    tests/BeefTests.cpp
    Source/BeefParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)
target_include_directories(BeefTests PRIVATE Source)
target_compile_definitions(BeefTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(BeefTests PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
    pvst_shared
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_test(NAME BeefTests COMMAND BeefTests)
