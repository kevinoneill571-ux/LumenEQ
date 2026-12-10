cmake_minimum_required(VERSION 3.22)
project(LumenEQ VERSION 0.4.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

# Point JUCE_DIR at a local JUCE checkout, or let CMake fetch it.
if(NOT DEFINED JUCE_DIR)
    set(JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/JUCE")
endif()

if(EXISTS "${JUCE_DIR}/CMakeLists.txt")
    add_subdirectory("${JUCE_DIR}" JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.9
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(LumenEQ
    COMPANY_NAME "Lumen Audio"
    PLUGIN_MANUFACTURER_CODE Lmna
    PLUGIN_CODE Lmeq
    BUNDLE_ID com.lumenaudio.lumeneq
    FORMATS AU VST3 AAX Standalone
    AAX_CATEGORY AAX_ePlugInCategory_EQ
    PRODUCT_NAME "Lumen EQ"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(LumenEQ PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(LumenEQ PRIVATE Source)

target_compile_definitions(LumenEQ PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(LumenEQ
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Offline DSP tests (not part of the plug-in): cmake -DLUMEN_BUILD_TESTS=ON
option(LUMEN_BUILD_TESTS "Build the offline DSP tests" OFF)
if(LUMEN_BUILD_TESTS)
    juce_add_console_app(LumenEQRenderTest PRODUCT_NAME "LumenEQRenderTest")
    target_sources(LumenEQRenderTest PRIVATE tests/EQPRenderTest.cpp)
    target_include_directories(LumenEQRenderTest PRIVATE Source)
    target_link_libraries(LumenEQRenderTest PRIVATE LumenEQ juce::juce_audio_utils juce::juce_dsp
                          juce::juce_recommended_config_flags)
endif()
