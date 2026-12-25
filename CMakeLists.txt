cmake_minimum_required(VERSION 3.22)

project(ZMackity VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(ZMACKITY_COPY_PLUGINS "Copy built plugins into the system plugin folders" ON)

# JUCE: use the local install in ~/JUCE/install if there is one, otherwise download it.
list(APPEND CMAKE_PREFIX_PATH "$ENV{HOME}/JUCE/install")
find_package(JUCE CONFIG QUIET)
if(JUCE_FOUND)
    message(STATUS "Using installed JUCE ${JUCE_VERSION} from ${JUCE_DIR}")
else()
    message(STATUS "JUCE not installed locally, fetching 9.0.7")
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        9.0.7
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(ZMackity
    COMPANY_NAME                "BradyXK Designs"
    BUNDLE_ID                   com.bradyxkdesigns.zmackity
    PLUGIN_MANUFACTURER_CODE    Bxkd
    PLUGIN_CODE                 Zmk1
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT  "Z-Mackity processes audio from your input device."
    COPY_PLUGIN_AFTER_BUILD     ${ZMACKITY_COPY_PLUGINS}
    AU_MAIN_TYPE                kAudioUnitType_MusicEffect
    VST3_CATEGORIES             Fx Filter Distortion
    FORMATS                     AU VST3 Standalone
    PRODUCT_NAME                "Z-Mackity")

# CLAP: JUCE has no native CLAP support, so wrap the plugin with clap-juce-extensions.
include(FetchContent)
FetchContent_Declare(clap-juce-extensions
    GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
    GIT_TAG        cacbc07d54a86f35c2c4430ab37cdb57b6b746da
    GIT_SUBMODULES_RECURSE TRUE)
FetchContent_MakeAvailable(clap-juce-extensions)

clap_juce_extensions_plugin(TARGET ZMackity
    CLAP_ID "com.bradyxkdesigns.zmackity"
    CLAP_FEATURES audio-effect filter distortion stereo)

target_sources(ZMackity
    PRIVATE
        Source/Parameters.cpp
        Source/PresetManager.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp)

target_compile_definitions(ZMackity
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(ZMackity
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Offline DSP checks (no JUCE): cmake --build build --target ZMackityDspTest && ./build/ZMackityDspTest
add_executable(ZMackityDspTest tests/DspTest.cpp)

# Plugin harness: fakes a host, checks LFO sync and stability, renders the GUI to PNG.
# cmake --build build --target ZMackityHarness && ./build/ZMackityHarness_artefacts/Release/ZMackityHarness build
juce_add_console_app(ZMackityHarness PRODUCT_NAME "ZMackityHarness")
target_sources(ZMackityHarness PRIVATE
    tests/PluginHarness.cpp
    Source/Parameters.cpp
    Source/PresetManager.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)
target_compile_definitions(ZMackityHarness PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JucePlugin_Name="Z-Mackity"
    JucePlugin_VersionString="${PROJECT_VERSION}")
target_link_libraries(ZMackityHarness PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags)

# CLAP load test (macOS): ./build/ZMackityClapTest build/ZMackity_artefacts/Release/CLAP/Z-Mackity.clap
if(APPLE)
    add_executable(ZMackityClapTest tests/ClapLoadTest.cpp)
    target_link_libraries(ZMackityClapTest PRIVATE clap)
endif()

# Run all tests with: ctest --test-dir build -C Release --output-on-failure
enable_testing()
add_test(NAME dsp COMMAND ZMackityDspTest)
add_test(NAME plugin-harness COMMAND ZMackityHarness "${CMAKE_BINARY_DIR}")
if(APPLE)
    add_test(NAME clap-load
             COMMAND ZMackityClapTest "${CMAKE_BINARY_DIR}/ZMackity_artefacts/$<CONFIG>/CLAP/Z-Mackity.clap")
endif()
