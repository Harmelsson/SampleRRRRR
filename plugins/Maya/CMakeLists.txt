# Maya — audio-reactive image visualizer. Images become living clouds of dots and lines (GPU, OpenGL),
# which the music bends, scatters, mirrors and morphs. Audio passes through untouched. See MANUAL.md.
juce_add_plugin(Maya
    COMPANY_NAME "Partial"
    PLUGIN_MANUFACTURER_CODE Prtl      # shared with the other Partial plugins; never change after release
    PLUGIN_CODE Maya                   # unique per plugin, never change after release
    PRODUCT_NAME "Maya"
    VERSION 0.5.0
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Analyzer
    FORMATS VST3 Standalone)

set(MAYA_SOURCES
    Source/MayaParams.cpp
    Source/EarBus.cpp
    Source/ImageCloud.cpp
    Source/Media.cpp
    Source/VideoShrink.cpp
    Source/VideoEncoderWin.cpp
    Source/VideoEncoderPosix.cpp
    Source/VideoExport.cpp
    Source/VideoDecoderWin.cpp
    Source/VideoDecoderPosix.cpp
    Source/Renderer.cpp
    Source/PictureDriver.cpp
    Source/GLWindowCheck.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_sources(Maya PRIVATE ${MAYA_SOURCES})
target_include_directories(Maya PUBLIC Source)
target_compile_definitions(Maya PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Maya
    PRIVATE
        juce::juce_audio_utils
        juce::juce_opengl
    PUBLIC
        pvst_shared
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---- MAYA EAR: the tiny companion plugin (one per track; Maya on the master hears each by name) ----
# Lives in this folder because it shares Maya's analysis + Ear bus code, and ships in the same zip:
# CI packages build/plugins/Maya/Maya_artefacts/Release/VST3/*.vst3, so the Ear's bundle is copied there.
juce_add_plugin(MayaEar
    COMPANY_NAME "Partial"
    PLUGIN_MANUFACTURER_CODE Prtl      # never change after release
    PLUGIN_CODE MyEr                   # never change after release
    PRODUCT_NAME "Maya Ear"
    VERSION 0.5.0
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE   # the name box
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Analyzer
    FORMATS VST3)

set(EAR_SOURCES
    Source/EarBus.cpp
    Ear/EarProcessor.cpp
    Ear/EarEditor.cpp)
target_sources(MayaEar PRIVATE ${EAR_SOURCES} Ear/EarEntry.cpp)
target_include_directories(MayaEar PRIVATE Source Ear)
target_compile_definitions(MayaEar PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(MayaEar
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        pvst_shared
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
add_custom_command(TARGET MayaEar_VST3 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_BINARY_DIR}/MayaEar_artefacts/$<CONFIG>/VST3/Maya Ear.vst3"
            "${CMAKE_CURRENT_BINARY_DIR}/Maya_artefacts/$<CONFIG>/VST3/Maya Ear.vst3"
    VERBATIM)

# ---- Headless tests ----------------------------------------------------------------------
# Compiles the plugin's sources straight into a console app (see docs/LESSONS.md).
#   ./MayaTests                          run all checks (exit code = number of failures)
#   ./MayaTests --gl                     also the renderer checks (Linux: head-less EGL, no display needed)
#   ./MayaTests --demo in.wav out.rgb W H  render a demo video's frames (Linux, EGL)
#   ./MayaTests --snapshot x.png         render the editor to a PNG (xvfb-run)
juce_add_console_app(MayaTests PRODUCT_NAME "MayaTests")
target_sources(MayaTests PRIVATE tests/MayaTests.cpp ${MAYA_SOURCES} Ear/EarProcessor.cpp Ear/EarEditor.cpp)
target_include_directories(MayaTests PRIVATE Source Ear)
target_compile_definitions(MayaTests PRIVATE
    MAYA_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(MayaTests PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_opengl
    pvst_shared
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

if(UNIX AND NOT APPLE)
    target_link_libraries(MayaTests PRIVATE EGL)   # head-less GL checks in the Linux container
endif()

add_test(NAME MayaTests COMMAND MayaTests)
