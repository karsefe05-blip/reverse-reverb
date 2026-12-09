cmake_minimum_required(VERSION 3.22)

project(ReverseReverb VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(JUCE)

juce_add_plugin(ReverseReverb
    COMPANY_NAME "Efe Audio"
    BUNDLE_ID com.efeaudio.reversereverb
    PLUGIN_MANUFACTURER_CODE Efau
    PLUGIN_CODE Rvrb
    FORMATS AU VST3 Standalone   # AU (Logic) is only built on macOS
    PRODUCT_NAME "Reverse Reverb"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(ReverseReverb PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/WaveformView.cpp
    Source/SwellRenderer.cpp
    Source/Theme.cpp)

# Offline tests: cmake -B build -DREVERSE_REVERB_TESTS=ON, then build target StateTest.
option(REVERSE_REVERB_TESTS "Build the offline test program" OFF)
if(REVERSE_REVERB_TESTS)
    juce_add_console_app(StateTest PRODUCT_NAME "StateTest")
    target_sources(StateTest PRIVATE
        tests/StateTest.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/WaveformView.cpp
        Source/SwellRenderer.cpp
        Source/Theme.cpp)
    target_compile_definitions(StateTest PRIVATE
        JucePlugin_Name="Reverse Reverb" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_compile_options(StateTest PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
    target_link_libraries(StateTest PRIVATE
        juce::juce_audio_utils juce::juce_dsp
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()

# Source files are UTF-8 (Turkish UI text).
target_compile_options(ReverseReverb PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

target_compile_definitions(ReverseReverb PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(ReverseReverb
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
