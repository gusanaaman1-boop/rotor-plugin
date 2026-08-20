cmake_minimum_required(VERSION 3.22)

# Universal macOS binary (Apple Silicon + Intel) — some hosts run under Rosetta.
# Must be set before project(). No effect on Windows/Linux.
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()

project(Rotor VERSION 0.1.0)

# JUCE lives outside this tree — the same ~/JUCE checkout the other Naaman
# plugins use. On CI there is no ~/JUCE; the workflow checks it out into ./JUCE.
if(DEFINED ENV{HOME} AND EXISTS "$ENV{HOME}/JUCE/CMakeLists.txt")
    set(ROTOR_JUCE_DIR "$ENV{HOME}/JUCE")
else()
    set(ROTOR_JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/JUCE")
endif()
add_subdirectory(${ROTOR_JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE)

if(APPLE)
    set(ROTOR_FORMATS VST3 AU Standalone)
else()
    set(ROTOR_FORMATS VST3 Standalone)
endif()

# ON for local development (build lands straight in the plug-in folders);
# CI turns it OFF because a runner has no business writing to system paths.
option(ROTOR_COPY_AFTER_BUILD "Copy the plug-in into the user plug-in folders after building" ON)

juce_add_plugin(Rotor
    COMPANY_NAME "Naaman"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${ROTOR_COPY_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE Naam
    PLUGIN_CODE Rotr
    FORMATS ${ROTOR_FORMATS}
    PRODUCT_NAME "ROTOR")

set(ROTOR_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Analysis/CorrelationEngine.cpp)

target_sources(Rotor PRIVATE ${ROTOR_SOURCES})

target_compile_definitions(Rotor PUBLIC
    JUCE_WEB_BROWSER=0          # native UI — no WebView2 dependency on Windows
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Rotor
    PRIVATE
        juce::juce_audio_utils
        juce::juce_gui_extra
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# --- engine test ---------------------------------------------------------------
# Synthesises stereo signals with known phase relationships and checks the
# per-band correlation, coherence, mono loss, issue ranking and diagnosis.
#     build/RotorTest_artefacts/Release/RotorTest
juce_add_console_app(RotorTest PRODUCT_NAME "RotorTest")
juce_generate_juce_header(RotorTest)
target_sources(RotorTest PRIVATE Source/test_engine.cpp ${ROTOR_SOURCES})
target_compile_definitions(RotorTest PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(RotorTest
    PRIVATE
        juce::juce_audio_utils
        juce::juce_gui_extra
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags)

# --- real-example player -------------------------------------------------------
# Loops a WAV through the real processor in real time, editor on screen, audio
# out of the default device, and prints ROTOR's conclusions about the file.
#     build/RotorDemo_artefacts/Release/RotorDemo <file.wav> [seconds] [outDir]
juce_add_console_app(RotorDemo PRODUCT_NAME "RotorDemo")
juce_generate_juce_header(RotorDemo)
target_sources(RotorDemo PRIVATE Source/demo_player.cpp ${ROTOR_SOURCES})
target_compile_definitions(RotorDemo PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(RotorDemo
    PRIVATE
        juce::juce_audio_utils
        juce::juce_gui_extra
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags)

# --- offline UI screenshot tool ------------------------------------------------
# Renders the editor to PNGs with no window and no screen-recording permission.
#     build/RotorUiShot_artefacts/Release/RotorUiShot ui-shots
juce_add_console_app(RotorUiShot PRODUCT_NAME "RotorUiShot")
juce_generate_juce_header(RotorUiShot)
target_sources(RotorUiShot PRIVATE Source/test_uishot.cpp ${ROTOR_SOURCES})
target_compile_definitions(RotorUiShot PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(RotorUiShot
    PRIVATE
        juce::juce_audio_utils
        juce::juce_gui_extra
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags)
