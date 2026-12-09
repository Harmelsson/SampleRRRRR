# Strand — overtone sampler: takes a recording apart into its partials, shows them, and lets every
# partial be retuned (snap to a scale, drag by hand). See plugins/Strand/README.md.
juce_add_plugin(Strand
    COMPANY_NAME "Partial"
    PLUGIN_MANUFACTURER_CODE Prtl      # shared with Seed and Sane; never change after release
    PLUGIN_CODE Strd                   # unique per plugin, never change after release
    PRODUCT_NAME "Strand"
    VERSION 0.2.0
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Sampler
    FORMATS VST3 Standalone)

target_sources(Strand PRIVATE
    Source/StrandParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(Strand PUBLIC Source)

target_compile_definitions(Strand PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Strand
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
    PUBLIC
        pvst_shared
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---- Headless tests ----------------------------------------------------------------------
# Run by the agent in-session (Linux) and by CI (Windows) via ctest. Compiles the plugin's sources
# directly (not the plugin target, see docs/LESSONS.md) to drive the real StrandProcessor.
#   ./StrandTests                   run all checks (non-zero exit on failure)
#   ./StrandTests --wav dir         also write demo renders as WAV files into dir
#   ./StrandTests --snapshot x.png  also render the editor to a PNG (needs a display: xvfb-run)
#   ./StrandTests --bench           print CPU use
juce_add_console_app(StrandTests PRODUCT_NAME "StrandTests")
target_sources(StrandTests PRIVATE
    tests/StrandTests.cpp
    Source/StrandParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)
target_include_directories(StrandTests PRIVATE Source)
target_compile_definitions(StrandTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(StrandTests PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
    pvst_shared
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_test(NAME StrandTests COMMAND StrandTests)
