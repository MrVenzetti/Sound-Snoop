cmake_minimum_required(VERSION 3.22)
project(SoundSnoop VERSION 1.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Build Microsoft's runtime into the program, so it runs on PCs without it
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# JUCE is not stored in this repository. build.ps1 downloads it into third_party/juce-9.0.7
set(JUCE_DIR_LOCAL "${CMAKE_CURRENT_SOURCE_DIR}/third_party/juce-9.0.7/JUCE" CACHE PATH "JUCE 9 folder")
add_subdirectory("${JUCE_DIR_LOCAL}" juce)

# The recordings and licence texts are built into the program
juce_add_binary_data(SoundData HEADER_NAME SoundData.h NAMESPACE SoundData SOURCES
    assets/sounds/voice_speaking.wav
    assets/sounds/voice_singing.wav
    assets/sounds/drums.wav
    assets/sounds/bass.ogg
    assets/sounds/guitar_acoustic.wav
    THIRD_PARTY_LICENCES.txt)

# The scanner, shared by the app and the command-line ScanTool
file(GLOB SCAN_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/scan/*.cpp")
set(SCAN_DEFINITIONS
    JUCE_PLUGINHOST_VST3=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_OGGVORBIS=1
    NOMINMAX)
set(VST3_SDK_DIR "${JUCE_DIR_LOCAL}/modules/juce_audio_processors_headless/format_types/VST3_SDK")

add_subdirectory(src/app)
add_subdirectory(src/scan_tool)
add_subdirectory(src/trouble_plugin)
add_subdirectory(src/example_plugin)
