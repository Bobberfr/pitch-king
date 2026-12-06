cmake_minimum_required(VERSION 3.22)
project(PitchKing VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(PITCHKING_BUILD_PLUGIN "Build the VST3 plugin (downloads JUCE)" ON)

enable_testing()
add_executable(engine_tests tests/engine_tests.cpp)
add_executable(pitchking_render tests/render.cpp)
add_test(NAME engine COMMAND engine_tests)

if(PITCHKING_BUILD_PLUGIN)
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.17-security
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)

    juce_add_plugin(PitchKing
        PRODUCT_NAME "PITCH KING"
        COMPANY_NAME "Hachitune"
        PLUGIN_MANUFACTURER_CODE Hach
        PLUGIN_CODE PtKg
        FORMATS VST3
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        VST3_CATEGORIES Fx "Pitch Shift"
        COPY_PLUGIN_AFTER_BUILD FALSE)

    target_sources(PitchKing PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp)

    target_compile_definitions(PitchKing PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

    target_link_libraries(PitchKing
        PRIVATE juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags
               juce::juce_recommended_lto_flags
               juce::juce_recommended_warning_flags)

    juce_add_console_app(plugin_tests)
    target_sources(plugin_tests PRIVATE tests/plugin_tests.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_compile_definitions(plugin_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(plugin_tests PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
    add_test(NAME plugin COMMAND plugin_tests)
endif()
