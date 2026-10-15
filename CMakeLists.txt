cmake_minimum_required(VERSION 3.22)

# Link the MSVC runtime statically so the plugin doesn't depend on a
# Visual C++ redistributable being installed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")

project(SampleRRRRR VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(SampleRRRRR
    COMPANY_NAME "Harmelsson"
    PRODUCT_NAME "SampleRRRRR"
    PLUGIN_MANUFACTURER_CODE Hrml
    PLUGIN_CODE SmpR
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
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Plain C++ test for the rolling buffer (no JUCE needed).
enable_testing()
add_executable(RollingBufferTest tests/RollingBufferTest.cpp)
target_include_directories(RollingBufferTest PRIVATE Source)
add_test(NAME RollingBufferTest COMMAND RollingBufferTest)

# Local-only harness: renders the editor to PNG and checks a dragged-out clip.
option(SAMPLERRRRR_BUILD_SNAPSHOT "Build the editor snapshot harness" OFF)
if(SAMPLERRRRR_BUILD_SNAPSHOT)
    add_executable(EditorSnapshot tests/EditorSnapshot.cpp)
    target_link_libraries(EditorSnapshot PRIVATE SampleRRRRR)
    target_include_directories(EditorSnapshot PRIVATE $<TARGET_PROPERTY:SampleRRRRR,INCLUDE_DIRECTORIES>)
    target_compile_definitions(EditorSnapshot PRIVATE $<TARGET_PROPERTY:SampleRRRRR,COMPILE_DEFINITIONS>)
endif()
