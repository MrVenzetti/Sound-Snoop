juce_add_console_app(ScanTool PRODUCT_NAME "ScanTool")

file(GLOB CODE_EFFECTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/effects/*.cpp")

target_sources(ScanTool PRIVATE
    Main.cpp
    ${SCAN_SOURCES}
    ${CODE_EFFECTS})

target_compile_definitions(ScanTool PRIVATE
    ${SCAN_DEFINITIONS})

target_include_directories(ScanTool PRIVATE
    "${CMAKE_SOURCE_DIR}/src/scan"
    "${VST3_SDK_DIR}")

target_link_libraries(ScanTool PRIVATE
    SoundData
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
