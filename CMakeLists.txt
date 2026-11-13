# VST Factory — top-level build.
#
# One CMake project builds every plugin in plugins/ (each folder there is one plugin, with its
# own tests). JUCE is downloaded at configure time (pinned version), so nobody has to install it.
#
#   Linux (agent container):  cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build
#   Only some plugins:        add  -DFACTORY_PLUGINS="Seed;Sane"
#   Windows (GitHub Actions): see .github/workflows/build.yml (one job per changed plugin)
cmake_minimum_required(VERSION 3.22)

# Windows: link the C++ runtime statically, so the user never has to install a
# "Visual C++ Redistributable" for a plugin to load in FL Studio.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")

project(VSTFactory VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.15
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(JUCE)

# ---- Build identity, shown in plugin UIs -------------------------------------------------
# The user checks this label to confirm FL Studio loaded the newest build.
# PVST_BUILD_NUMBER is the GitHub Actions run number in CI ("local" otherwise).
set(PVST_BUILD_NUMBER "local" CACHE STRING "Build number shown in plugin UIs")
execute_process(COMMAND git rev-parse --short HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE PVST_GIT_HASH OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT PVST_GIT_HASH)
    set(PVST_GIT_HASH "nogit")
endif()

# ---- Code shared between plugins (header-only) -------------------------------------------
# A plugin opts in by linking `pvst_shared` in its CMakeLists.txt. CI uses that same line to
# decide whether a change in shared/ means the plugin must be rebuilt and re-released.
add_library(pvst_shared INTERFACE)
target_include_directories(pvst_shared INTERFACE ${CMAKE_SOURCE_DIR}/shared)
target_compile_definitions(pvst_shared INTERFACE
    PVST_BUILD_NUMBER="${PVST_BUILD_NUMBER}"
    PVST_GIT_HASH="${PVST_GIT_HASH}")

# ---- Plugins ------------------------------------------------------------------------------
# Every folder plugins/<Name>/ with a CMakeLists.txt is a plugin; the CMake target must be
# called <Name> too. A new plugin needs no change here or in CI: just add the folder.
# FACTORY_PLUGINS limits the build to some of them (CI builds one plugin per job).
set(FACTORY_PLUGINS "" CACHE STRING "Plugins to build, separated by ';' (empty = all)")
enable_testing()

file(GLOB plugin_lists RELATIVE ${CMAKE_SOURCE_DIR}/plugins ${CMAKE_SOURCE_DIR}/plugins/*/CMakeLists.txt)
foreach(plugin_list IN LISTS plugin_lists)
    get_filename_component(plugin ${plugin_list} DIRECTORY)
    if(FACTORY_PLUGINS AND NOT plugin IN_LIST FACTORY_PLUGINS)
        continue()
    endif()
    add_subdirectory(plugins/${plugin})
    # CI reads this to name the release ("Seed v0.7.0 build 12").
    get_target_property(plugin_version ${plugin} JUCE_VERSION)
    file(WRITE ${CMAKE_BINARY_DIR}/versions/${plugin}.txt "${plugin_version}")
    message(STATUS "Plugin: ${plugin} v${plugin_version}")
endforeach()
