cmake_minimum_required(VERSION 3.22)

if(APPLE)
    # universal binary (Apple Silicon + Intel), runs on macOS 10.15+
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS version")
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Target architectures")
endif()

project(Sensu VERSION 1.0.0)

# the arithmetic as it is written, on every processor (Clang would fuse a multiplication and an addition on Apple Silicon)
add_compile_options($<$<AND:$<COMPILE_LANGUAGE:CXX,OBJCXX>,$<NOT:$<CXX_COMPILER_ID:MSVC>>>:-ffp-contract=off>)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# static MSVC runtime: the plug-in does not depend on a VC++ redistributable being installed
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# JUCE: an existing checkout given with -DSENSU_JUCE_DIR=..., else ./JUCE, else fetch JUCE 9.0.6
set(SENSU_JUCE_DIR "" CACHE PATH "Existing JUCE checkout to build against (optional)")
if(SENSU_JUCE_DIR AND EXISTS "${SENSU_JUCE_DIR}/CMakeLists.txt")
    add_subdirectory("${SENSU_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(SENSU_FORMATS VST3)
if(APPLE)
    list(APPEND SENSU_FORMATS AU)
endif()

juce_add_plugin(Sensu
    COMPANY_NAME "Osamuyuu"
    PRODUCT_NAME "Sensu"
    PLUGIN_MANUFACTURER_CODE Rply
    PLUGIN_CODE Sns1
    FORMATS ${SENSU_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Spatial
    AU_MAIN_TYPE kAudioUnitType_Effect
    BUNDLE_ID com.osamuyuu.sensu
    DESCRIPTION "Wider sides, livelier attack in the centre"
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

set(SENSU_DSP_SOURCES
    Source/SensuDsp.cpp)

set(SENSU_SOURCES
    ${SENSU_DSP_SOURCES}
    Source/Parameters.cpp
    Source/PluginProcessor.cpp
    Source/SensuTheme.cpp
    Source/SensuLookAndFeel.cpp
    Source/Faceplate.cpp
    Source/Widgets.cpp
    Source/PluginEditor.cpp)

target_sources(Sensu PRIVATE ${SENSU_SOURCES})

target_compile_definitions(Sensu
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

target_compile_options(Sensu PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

target_link_libraries(Sensu
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------- test tools (not shipped)
option(SENSU_BUILD_TOOLS "Build the test host and the UI test" ON)
if(SENSU_BUILD_TOOLS)
    juce_add_console_app(SensuHost PRODUCT_NAME "SensuHost")
    target_sources(SensuHost PRIVATE tools/SensuHost.cpp)
    target_compile_definitions(SensuHost PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
                               JUCE_MODAL_LOOPS_PERMITTED=1)
    if(APPLE)
        target_sources(SensuHost PRIVATE tools/SensuHostAU.cpp)
        target_compile_definitions(SensuHost PRIVATE JUCE_PLUGINHOST_AU=1)
        target_link_libraries(SensuHost PRIVATE "-framework CoreAudioKit" "-framework AudioToolbox")
    endif()
    if(WIN32)
        target_sources(SensuHost PRIVATE tools/SensuHostArgs.cpp)
    endif()
    target_compile_options(SensuHost PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
    target_link_libraries(SensuHost PRIVATE juce::juce_audio_processors juce::juce_audio_formats
                          PUBLIC juce::juce_recommended_config_flags)

    juce_add_console_app(SensuUiShot PRODUCT_NAME "SensuUiShot")
    target_sources(SensuUiShot PRIVATE tools/SensuUiShot.cpp ${SENSU_SOURCES})
    if(WIN32)
        target_sources(SensuUiShot PRIVATE tools/SensuHostArgs.cpp)
    endif()
    target_compile_definitions(SensuUiShot PRIVATE "JucePlugin_Name=\"Sensu\"" "JucePlugin_VersionString=\"${PROJECT_VERSION}\""
                               JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_compile_options(SensuUiShot PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
    target_link_libraries(SensuUiShot PRIVATE juce::juce_audio_utils juce::juce_dsp
                          PUBLIC juce::juce_recommended_config_flags)
endif()
