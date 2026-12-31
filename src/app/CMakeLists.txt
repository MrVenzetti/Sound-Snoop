juce_add_gui_app(SoundSnoop
    PRODUCT_NAME "Sound Snoop"
    DESCRIPTION "Sound Snoop"
    COMPANY_NAME "MrVenzetti"
    COMPANY_COPYRIGHT "Copyright (c) 2026 MrVenzetti"
    VERSION "${PROJECT_VERSION}"
    ICON_BIG "${CMAKE_SOURCE_DIR}/assets/icon.png"      # drawn by assets/make_icon.ps1
    ICON_SMALL "${CMAKE_SOURCE_DIR}/assets/icon_small.png")

# The font is built into the program too
juce_add_binary_data(SoundSnoopFonts SOURCES "${CMAKE_SOURCE_DIR}/assets/fonts/LibreFranklin-Variable.ttf")

target_sources(SoundSnoop PRIVATE
    Main.cpp
    MainWindow.cpp
    PluginHandle.cpp
    LiveProcess.cpp
    SoundLibrary.cpp
    Glossary.cpp
    Look.cpp
    NowPanel.cpp
    Plain.cpp
    TextBlocks.cpp
    ExplanationView.cpp
    Jobs.cpp
    ${SCAN_SOURCES})

target_compile_definitions(SoundSnoop PRIVATE
    ${SCAN_DEFINITIONS}
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:SoundSnoop,JUCE_VERSION>")

target_include_directories(SoundSnoop PRIVATE
    "${VST3_SDK_DIR}")

target_link_libraries(SoundSnoop PRIVATE
    SoundData
    SoundSnoopFonts
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
