cmake_minimum_required(VERSION 3.25)
project(FOUNDATION VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)

include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.6 GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(Foundation
    COMPANY_NAME "VR.FX"
    PRODUCT_NAME "FOUNDATION"
    PLUGIN_MANUFACTURER_CODE Vrfx
    PLUGIN_CODE Fndn
    FORMATS VST3 Standalone
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    VST3_CATEGORIES Instrument Synth)
target_sources(Foundation PRIVATE plugin/Processor.cpp plugin/Editor.cpp plugin/VrfxLook.cpp)
juce_add_binary_data(foundation_assets SOURCES ${CMAKE_SOURCE_DIR}/assets/vrfx-hh-bass.jpg ${CMAKE_SOURCE_DIR}/assets/vrfx-upright.jpg ${CMAKE_SOURCE_DIR}/assets/vrfx-logo.png)
set_target_properties(foundation_assets PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(Foundation PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(Foundation
    PRIVATE foundation_assets juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# The recorded sample pack ships inside the VST3 bundle and next to the Standalone exe.
add_custom_command(TARGET Foundation_VST3 POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_SOURCE_DIR}/samples "$<TARGET_FILE_DIR:Foundation_VST3>/../Resources/samples")
add_custom_command(TARGET Foundation_Standalone POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_SOURCE_DIR}/samples "$<TARGET_FILE_DIR:Foundation_Standalone>/samples")

# Tools: JUCE console apps (JUCE decodes the FLAC samples).
foreach(tool foundation_tests foundation_render)
    juce_add_console_app(${tool})
    target_compile_definitions(${tool} PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
    target_link_libraries(${tool} PRIVATE juce::juce_audio_formats PUBLIC juce::juce_recommended_config_flags)
endforeach()
target_sources(foundation_tests PRIVATE tests/tests.cpp)
target_sources(foundation_render PRIVATE tools/render.cpp)
enable_testing()
add_test(NAME dsp COMMAND foundation_tests ${CMAKE_SOURCE_DIR}/samples)
