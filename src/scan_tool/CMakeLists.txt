juce_add_console_app(ScanTool PRODUCT_NAME "ScanTool")

file(GLOB CODE_EFFECTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/effects/*.cpp")

target_sources(ScanTool PRIVATE
    Main.cpp
    ../scan/Target.cpp
    ../scan/Measure.cpp
    ../scan/Scan.cpp
    ../scan/SelfCheck.cpp
    ../scan/Explain.cpp
    ${CODE_EFFECTS})

target_compile_definitions(ScanTool PRIVATE
    JUCE_PLUGINHOST_VST3=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_OGGVORBIS=1
    NOMINMAX)

target_include_directories(ScanTool PRIVATE
    "${CMAKE_SOURCE_DIR}/src/scan"
    "${JUCE_DIR_LOCAL}/modules/juce_audio_processors_headless/format_types/VST3_SDK")

target_link_libraries(ScanTool PRIVATE
    SoundData
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
