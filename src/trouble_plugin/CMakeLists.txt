# A test effect that crashes and freezes on purpose. Built only in the build folder, never installed.
juce_add_plugin(TroubleMaker
    PRODUCT_NAME "Trouble Maker"
    COMPANY_NAME "SoundSnoopTests"
    PLUGIN_MANUFACTURER_CODE Snsp
    PLUGIN_CODE Trbl
    FORMATS VST3
    VST3_CATEGORIES Fx
    COPY_PLUGIN_AFTER_BUILD FALSE
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

target_sources(TroubleMaker PRIVATE Plugin.cpp)

target_compile_definitions(TroubleMaker PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(TroubleMaker
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
