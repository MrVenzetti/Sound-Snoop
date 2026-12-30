# A small effect with known behaviour, used by the automatic tests. Built only in the build folder, never installed.
juce_add_plugin(ExampleEffect
    PRODUCT_NAME "Example Effect"
    COMPANY_NAME "SoundSnoopTests"
    PLUGIN_MANUFACTURER_CODE Snsp
    PLUGIN_CODE Exmp
    FORMATS VST3
    VST3_CATEGORIES Fx
    COPY_PLUGIN_AFTER_BUILD FALSE
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

target_sources(ExampleEffect PRIVATE Plugin.cpp)

target_compile_definitions(ExampleEffect PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(ExampleEffect
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
