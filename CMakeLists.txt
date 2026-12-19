cmake_minimum_required(VERSION 3.22)

project(SirenX VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find JUCE (adjust path as needed)
# Option 1: If JUCE is installed system-wide or via CPM
# find_package(JUCE CONFIG REQUIRED)

# Option 2: Add JUCE as subdirectory (recommended)
# add_subdirectory(JUCE)

# Option 3: Use FetchContent
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 7.0.9
)
FetchContent_MakeAvailable(JUCE)

# Plugin target
juce_add_plugin(SirenX
    COMPANY_NAME "Solar Productions"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    PLUGIN_MANUFACTURER_CODE Solr
    PLUGIN_CODE Sirn
    BUNDLE_ID "com.SolarProductions.SirenX"
    VST3_CATEGORIES Fx Reverb
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "SirenX"
)

# Source files
target_sources(SirenX
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/CustomLookAndFeel.h
        Source/CustomLookAndFeel.cpp
        Source/Artwork.h
        Source/Presets.h
        Source/ResponseDisplay.h
        Source/DisplayModel.h
        Source/WetShelves.h
        Source/ReverbEngine.h
)

# Preprocessor definitions
target_compile_definitions(SirenX
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
)

# Generate JuceHeader.h
juce_generate_juce_header(SirenX)

# Link JUCE modules
target_link_libraries(SirenX
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_basics
        juce::juce_graphics
        juce::juce_core
        juce::juce_data_structures
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Compiler warnings
if(MSVC)
    target_compile_options(SirenX PRIVATE /W4)
else()
    target_compile_options(SirenX PRIVATE -Wall -Wextra -Wpedantic)
endif()

option(SIRENX_BUILD_TESTS "Build headless SirenX audio regression tests" OFF)
if(SIRENX_BUILD_TESTS)
    enable_testing()
    add_executable(SirenXTests Tests/ProcessorTests.cpp)
    # Use the plugin's actual shared code and matching JUCE module configuration.
    target_link_libraries(SirenXTests PRIVATE SirenX)
    target_include_directories(SirenXTests PRIVATE Source $<TARGET_PROPERTY:SirenX,INCLUDE_DIRECTORIES>)
    target_compile_definitions(SirenXTests PRIVATE $<TARGET_PROPERTY:SirenX,COMPILE_DEFINITIONS>)
    foreach(test IN ITEMS routing impulse controls dynamics automation state display extended acoustics)
        add_test(NAME SirenX.${test} COMMAND SirenXTests ${test})
    endforeach()
endif()
