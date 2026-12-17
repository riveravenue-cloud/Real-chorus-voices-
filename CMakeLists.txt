cmake_minimum_required(VERSION 3.22)
project(RealChorusVoices VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(JUCE)

juce_add_plugin(RealChorusVoices
    COMPANY_NAME "TuEstudio"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Tust
    PLUGIN_CODE Rcv6
    FORMATS VST3 Standalone
    PRODUCT_NAME "Real Chorus Voices"
)

target_sources(RealChorusVoices PRIVATE
    Source/PluginProcessor.cpp
)

target_compile_definitions(RealChorusVoices PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(RealChorusVoices PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)
