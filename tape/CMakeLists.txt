# White Rose Tape - a tape echo / looper, one tape in mono, two in stereo.
#
#   cmake -B build -DCMAKE_BUILD_TYPE=Release
#   cmake --build build --config Release -j
#
# A plugin only: the VST3 on Mac, Windows and Linux, and the AU on a Mac.
# On Mac and Linux the plugins are copied into the user's plugin folders when done
# (~/Library/Audio/Plug-Ins/, ~/.vst3); on Windows that needs admin, so it is off:
# -DWRA_COPY_PLUGINS=ON to turn it on (or OFF anywhere).
# JUCE is downloaded on the first configure; or point at a copy: -DJUCE_DIR=/path/to/JUCE
cmake_minimum_required(VERSION 3.22)
# Mac: macOS 11 or newer, Apple Silicon and Intel in one. These must come before project(),
# which otherwise fills them in with this machine's own (ignored on other systems).
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Mac architectures to build")
project(TokkiTape VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Windows: the C++ runtime built in, so the plugins run without the Visual C++ redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(JUCE_DIR "" CACHE PATH "A local copy of JUCE (leave empty to download it)")
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

if(APPLE)
    set(WRA_FORMATS AU VST3)
else()
    set(WRA_FORMATS VST3)
endif()

if(WIN32)
    option(WRA_COPY_PLUGINS "Copy the plugins into the system's plugin folders after building" OFF)
else()
    option(WRA_COPY_PLUGINS "Copy the plugins into the system's plugin folders after building" ON)
endif()

juce_add_plugin(TokkiTape
    COMPANY_NAME "White Rose Audio"
    BUNDLE_ID com.whiteroseaudio.tape
    PLUGIN_MANUFACTURER_CODE Tokk         # (kept, with the plugin code: it is how saved projects find the plugin)
    PLUGIN_CODE Ttap
    FORMATS ${WRA_FORMATS}
    PRODUCT_NAME "Tokki Tape"             # the file's name on disk (unchanged, so it replaces the old one)
    PLUGIN_NAME "White Rose Tape"        # the name hosts show
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Delay
    COPY_PLUGIN_AFTER_BUILD ${WRA_COPY_PLUGINS}
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

target_sources(TokkiTape PRIVATE
    source/PluginProcessor.cpp
    source/PluginEditor.cpp)

target_include_directories(TokkiTape PRIVATE source)

target_compile_definitions(TokkiTape PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

if(NOT APPLE AND NOT WIN32)
    target_compile_definitions(TokkiTape PUBLIC JUCE_ALSA=0 JUCE_JACK=0)   # a plugin only: no audio devices of its own
endif()

target_link_libraries(TokkiTape
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# The offline bench (no JUCE): echo times, repeats, feedback past 100%, age, speed; renders examples.
add_executable(tape_test tools/tape_test.cpp)
target_include_directories(tape_test PRIVATE source)
