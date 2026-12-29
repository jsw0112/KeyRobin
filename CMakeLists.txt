cmake_minimum_required(VERSION 3.22)

# Runs on macOS 11 Big Sur and later (including Monterey)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

project(ZoneMapper VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(DEFINED JUCE_SOURCE_DIR)
    add_subdirectory(${JUCE_SOURCE_DIR} juce)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.7
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(ZoneMapper
    COMPANY_NAME "Wilko"
    BUNDLE_ID "com.wilko.zonemapper"
    PLUGIN_MANUFACTURER_CODE Wlko
    PLUGIN_CODE Zmap
    PRODUCT_NAME "Zone Mapper"
    VERSION 1.0.0
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    FORMATS VST3 AU Standalone)

target_sources(ZoneMapper PRIVATE
    Source/Model.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(ZoneMapper PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(ZoneMapper
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

option(ZM_BUILD_TESTS "Build the offline tests" OFF)
if(ZM_BUILD_TESTS)
    juce_add_console_app(ZMTest PRODUCT_NAME "ZMTest")
    target_sources(ZMTest PRIVATE Tests/ZMTest.cpp Source/Model.cpp Source/PluginProcessor.cpp)
    target_compile_definitions(ZMTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ZM_NO_EDITOR=1
        JucePlugin_Name="Zone Mapper")
    target_link_libraries(ZMTest PRIVATE juce::juce_audio_utils juce::juce_audio_formats
        PUBLIC juce::juce_recommended_config_flags)
endif()
