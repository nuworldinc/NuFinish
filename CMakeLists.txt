cmake_minimum_required(VERSION 3.22)
project(NuFinish VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE location (same pattern as the rest of the line): beside the
# project, else the shared dev-tree checkout. Override: -DJUCE_DIR=...
set(_NUFINISH_DEFAULT_JUCE "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE")
if(NOT EXISTS "${_NUFINISH_DEFAULT_JUCE}/CMakeLists.txt")
    set(_NUFINISH_DEFAULT_JUCE "/home/hatch/workspace/pro-tools-plugin-src/JUCE")
endif()
set(JUCE_DIR "${_NUFINISH_DEFAULT_JUCE}" CACHE PATH "Path to JUCE")
add_subdirectory(${JUCE_DIR} JUCE)

# OFFLINE IS A BUILD REQUIREMENT (Sonny, Dec 10 2026): no web browser,
# no curl, and JUCE's own bundled software MP3 reader is enabled so MP3
# decodes locally with no external dependency.
set(NUFINISH_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_DISPLAY_SPLASH_SCREEN=0)

set(NUFINISH_LIBS
    juce::juce_audio_utils
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

set(NUFINISH_ENGINE_SOURCES
    Source/Engine/AudioFileIO.cpp
    Source/Engine/Analysis.cpp
    Source/Engine/MatchEngine.cpp
    Source/Engine/EngineSlot.cpp)

# Face artwork EXTRACTED FROM THE APPROVED STILLS by
# Assets/extract_assets.py and embedded, following the house approach.
juce_add_binary_data(NuFinishAssets SOURCES
    Assets/face_bg.png
    Assets/panel_tex.png
    Assets/screw.png
    Assets/duke_portrait.png)

# ---------------------------------------------------------------------------
# The app.
juce_add_gui_app(NuFinish PRODUCT_NAME "NuFinish")
juce_generate_juce_header(NuFinish)
target_sources(NuFinish PRIVATE
    Source/App/Main.cpp
    Source/App/MainComponent.cpp
    Source/App/PlaybackEngine.cpp
    ${NUFINISH_ENGINE_SOURCES})
target_include_directories(NuFinish PRIVATE Source)
target_compile_definitions(NuFinish PRIVATE ${NUFINISH_DEFS})
target_link_libraries(NuFinish PRIVATE NuFinishAssets ${NUFINISH_LIBS})

# ---------------------------------------------------------------------------
# Duke's bench harness (headless console).
juce_add_console_app(NuFinishTest PRODUCT_NAME "NuFinishTest")
juce_generate_juce_header(NuFinishTest)
target_sources(NuFinishTest PRIVATE Tests/TestMain.cpp ${NUFINISH_ENGINE_SOURCES})
target_include_directories(NuFinishTest PRIVATE Source Tests)
target_compile_definitions(NuFinishTest PRIVATE ${NUFINISH_DEFS})
target_link_libraries(NuFinishTest PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_gui_basics
    juce::juce_dsp
    juce::juce_recommended_config_flags)

# ---------------------------------------------------------------------------
# Face-shot renderer: renders the REAL built app UI offscreen.
juce_add_console_app(NuFinishShot PRODUCT_NAME "NuFinishShot")
juce_generate_juce_header(NuFinishShot)
target_sources(NuFinishShot PRIVATE
    Tests/EditorShot.cpp
    Source/App/MainComponent.cpp
    Source/App/PlaybackEngine.cpp
    ${NUFINISH_ENGINE_SOURCES})
target_include_directories(NuFinishShot PRIVATE Source Tests)
target_compile_definitions(NuFinishShot PRIVATE ${NUFINISH_DEFS} JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(NuFinishShot PRIVATE NuFinishAssets ${NUFINISH_LIBS})
