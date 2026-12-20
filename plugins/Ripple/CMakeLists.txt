# Ripple — a bowl of water that holds the whole spectrum. Silent until something touches it: a MIDI
# note or a click drops a pebble at that pitch's place on a pitch spiral (one turn per octave, low in the
# middle, high outside), soft rings spread, bounce off the bowl and interfere, and only what the rings
# touch is heard (white noise / glass tones shaped by the water). See MANUAL.md.
juce_add_plugin(Ripple
    COMPANY_NAME "Partial"
    PLUGIN_MANUFACTURER_CODE Prtl      # shared with Seed, Sane, Strand, Beef, Vortex...; never change after release
    PLUGIN_CODE Rppl                   # unique per plugin, never change after release
    PRODUCT_NAME "Ripple"
    VERSION 0.1.0
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth
    FORMATS VST3 Standalone)

target_sources(Ripple PRIVATE
    Source/RippleParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(Ripple PUBLIC Source)

target_compile_definitions(Ripple PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Ripple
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
# directly (not the plugin target, see docs/LESSONS.md) to drive the real RippleProcessor.
#   ./RippleTests                   run all checks (exit code = number of failures)
#   ./RippleTests --wav dir         also write demo renders as WAVs
#   ./RippleTests --snapshot x.png  also render the editor to a PNG (needs a display: xvfb-run)
#   ./RippleTests --bench           print CPU use
juce_add_console_app(RippleTests PRODUCT_NAME "RippleTests")
target_sources(RippleTests PRIVATE
    tests/RippleTests.cpp
    Source/RippleParams.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)
target_include_directories(RippleTests PRIVATE Source)
target_compile_definitions(RippleTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(RippleTests PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
    pvst_shared
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_test(NAME RippleTests COMMAND RippleTests)
