juce_add_gui_app(SoundSnoop
    PRODUCT_NAME "Sound Snoop"
    DESCRIPTION "Sound Snoop"
    COMPANY_NAME "MrVenzetti"
    COMPANY_COPYRIGHT "Copyright (c) 2026 MrVenzetti"
    VERSION "${PROJECT_VERSION}"
    ICON_BIG "${CMAKE_SOURCE_DIR}/assets/icon.png")

target_sources(SoundSnoop PRIVATE
    Main.cpp
    MainWindow.cpp
    PluginHandle.cpp
    LiveProcess.cpp
    SoundLibrary.cpp
    Glossary.cpp
    TextBlocks.cpp
    ExplanationView.cpp
    Jobs.cpp
    ../scan/Target.cpp
    ../scan/Measure.cpp
    ../scan/Scan.cpp
    ../scan/SelfCheck.cpp
    ../scan/Explain.cpp)

target_compile_definitions(SoundSnoop PRIVATE
    JUCE_PLUGINHOST_VST3=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_OGGVORBIS=1
    NOMINMAX
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:SoundSnoop,JUCE_VERSION>")

target_include_directories(SoundSnoop PRIVATE
    "${JUCE_DIR_LOCAL}/modules/juce_audio_processors_headless/format_types/VST3_SDK")

target_link_libraries(SoundSnoop PRIVATE
    SoundData
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
