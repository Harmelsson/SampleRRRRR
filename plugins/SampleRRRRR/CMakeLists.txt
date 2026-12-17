# SampleRRRRR — rolling-buffer sampler effect. See plugins/SampleRRRRR/README.md.
# Built from the top-level CMakeLists.txt (which provides JUCE and the C++ settings).
juce_add_plugin(SampleRRRRR
    COMPANY_NAME "Harmelsson"
    PRODUCT_NAME "SampleRRRRR"
    PLUGIN_MANUFACTURER_CODE Hrml      # never change after release: FL projects find the plugin by it
    PLUGIN_CODE SmpR                   # unique per plugin, never change after release
    VERSION 0.2.1                      # keep in sync with kVersion in Source/PluginProcessor.h
    FORMATS VST3
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Fx Tools
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(SampleRRRRR PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/WaveformView.cpp)

target_compile_definitions(SampleRRRRR PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(SampleRRRRR
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        pvst_shared                    # only for the build label (PVST_BUILD_NUMBER / PVST_GIT_HASH)
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Plain C++ test for the rolling buffer (no JUCE needed).
add_executable(RollingBufferTest tests/RollingBufferTest.cpp)
target_include_directories(RollingBufferTest PRIVATE Source)
add_test(NAME RollingBufferTest COMMAND RollingBufferTest)

# Checks of the real processor: bit-identical pass-through, NaN/Inf scrub, recording (runs in CI).
# Compiles the plugin's sources directly instead of linking the plugin target (docs/LESSONS.md).
juce_add_console_app(SampleRRRRRTests PRODUCT_NAME "SampleRRRRRTests")
target_sources(SampleRRRRRTests PRIVATE
    tests/ProcessorTest.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/WaveformView.cpp)
target_include_directories(SampleRRRRRTests PRIVATE Source)
target_compile_definitions(SampleRRRRRTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(SampleRRRRRTests PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_formats
    pvst_shared
    juce::juce_recommended_config_flags)
add_test(NAME SampleRRRRRTests COMMAND SampleRRRRRTests)

# Local-only harness: renders the editor to PNG and checks a dragged-out clip.
option(SAMPLERRRRR_BUILD_SNAPSHOT "Build the editor snapshot harness" OFF)
if(SAMPLERRRRR_BUILD_SNAPSHOT)
    add_executable(EditorSnapshot tests/EditorSnapshot.cpp)
    target_link_libraries(EditorSnapshot PRIVATE SampleRRRRR)
    target_include_directories(EditorSnapshot PRIVATE $<TARGET_PROPERTY:SampleRRRRR,INCLUDE_DIRECTORIES>)
    target_compile_definitions(EditorSnapshot PRIVATE $<TARGET_PROPERTY:SampleRRRRR,COMPILE_DEFINITIONS>)
endif()
