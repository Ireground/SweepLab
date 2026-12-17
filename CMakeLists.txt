cmake_minimum_required(VERSION 3.22)
project(SweepLab VERSION 1.1.1)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
if(DEFINED JUCE_LOCAL_PATH)
    add_subdirectory(${JUCE_LOCAL_PATH} juce)
else()
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(SweepLab
    COMPANY_NAME "Ireground"
    PRODUCT_NAME "SweepLab"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Irgd
    PLUGIN_CODE Swlb
    VST3_CATEGORIES Instrument Synth
    FORMATS VST3)

target_sources(SweepLab PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp Source/ThemePanel.cpp)

target_compile_definitions(SweepLab PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0)

target_link_libraries(SweepLab
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Offline test tool (not built on GitHub): renders audio through the processor for the aliasing / auto-run checks
if(SWEEPLAB_TESTS)
    juce_add_console_app(SweepLabTest PRODUCT_NAME "SweepLabTest")
    target_sources(SweepLabTest PRIVATE Tests/RenderTest.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/ThemePanel.cpp)
    target_compile_definitions(SweepLabTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Build_Standalone=0
        JucePlugin_VersionString="${PROJECT_VERSION}" JucePlugin_Name="SweepLab" JucePlugin_IsSynth=1 JucePlugin_WantsMidiInput=1 JucePlugin_ProducesMidiOutput=0
        JucePlugin_IsMidiEffect=0 JUCE_STANDALONE_APPLICATION=1)
    target_link_libraries(SweepLabTest PRIVATE juce::juce_audio_utils juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags)
endif()
