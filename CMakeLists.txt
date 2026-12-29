cmake_minimum_required(VERSION 3.22)

project(NAM_HELPER VERSION 0.2.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

if(NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "" FORCE)
endif()

# JUCE 8 (pinned: 8.0.18-security), cloned into ThirdParty/JUCE
add_subdirectory(ThirdParty/JUCE)

# Non-UI code shared by the app and the unit tests
set(NAM_CORE_SOURCES
    Source/Core/Calibration.cpp
    Source/Core/MotuGainReader.cpp
    Source/Core/AudioEngine.cpp
    Source/Core/SweepFile.cpp
    Source/Core/GearProfile.cpp
    Source/Core/FrequencyResponse.cpp
    Source/Core/ChainFidelity.cpp)

set(NAM_COMMON_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)

option(NAM_TESTS_ONLY "Only build the unit tests" OFF)

# ---------------------------------------------------------------------------
# The app
# ---------------------------------------------------------------------------
if(NOT NAM_TESTS_ONLY)
juce_add_gui_app(NAMHelper
    PRODUCT_NAME "NAM Helper"
    COMPANY_NAME "NAM Helper"
    BUNDLE_ID "local.namhelper.app"
    VERSION ${PROJECT_VERSION}
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "NAM Helper records your audio interface inputs to measure levels and capture your gear."
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

# JUCE only embeds the sizes it is given; replace its .icns with the full natively
# rendered iconset (16-1024 px, see Tools/make_icns.sh).
add_custom_command(TARGET NAMHelper POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.icns"
            "$<TARGET_BUNDLE_CONTENT_DIR:NAMHelper>/Resources/AppIcon.icns"
    VERBATIM)

target_sources(NAMHelper PRIVATE
    ${NAM_CORE_SOURCES}
    Source/Main.cpp
    Source/MainComponent.cpp
    Source/UI/NamLookAndFeel.cpp
    Source/UI/HeaderBar.cpp
    Source/UI/CalibrationPage.cpp
    Source/UI/CapturePage.cpp
    Source/UI/SettingsPanel.cpp
    Source/UI/GearPanel.cpp
    Source/UI/ReampAnalysisView.cpp)

target_include_directories(NAMHelper PRIVATE Source)

target_compile_definitions(NAMHelper PRIVATE
    ${NAM_COMMON_DEFINITIONS}
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:NAMHelper,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:NAMHelper,JUCE_VERSION>")

target_link_libraries(NAMHelper
    PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_gui_basics
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
endif()

# ---------------------------------------------------------------------------
# Unit tests (console): decoder vectors, WebSocket framing, mock CueMix
# server, calibration maths, capture engine.
# ---------------------------------------------------------------------------
juce_add_console_app(NAMHelperTests PRODUCT_NAME "NAMHelperTests")

target_sources(NAMHelperTests PRIVATE
    ${NAM_CORE_SOURCES}
    Tests/TestMain.cpp)

target_include_directories(NAMHelperTests PRIVATE Source)
target_compile_definitions(NAMHelperTests PRIVATE ${NAM_COMMON_DEFINITIONS})

target_link_libraries(NAMHelperTests
    PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_core
        juce::juce_dsp
        juce::juce_events
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Tools (off by default): renders Resources/AppIcon.png from Source/UI/AppIcon.h
# ---------------------------------------------------------------------------
option(NAM_BUILD_TOOLS "Build developer tools (icon renderer)" OFF)

if(NAM_BUILD_TOOLS)
    juce_add_console_app(NAMHelperIconRenderer PRODUCT_NAME "NAMHelperIconRenderer")
    target_sources(NAMHelperIconRenderer PRIVATE Tools/RenderIcon.cpp)
    target_include_directories(NAMHelperIconRenderer PRIVATE Source)
    target_compile_definitions(NAMHelperIconRenderer PRIVATE ${NAM_COMMON_DEFINITIONS})
    target_link_libraries(NAMHelperIconRenderer
        PRIVATE juce::juce_core juce::juce_events juce::juce_graphics
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
