cmake_minimum_required(VERSION 3.22)

project(Kitwerk VERSION 0.1.0 LANGUAGES C CXX)

# The JUCE checkout LondonTracker builds with. Elsewhere: -DKITWERK_JUCE_DIR=...
set(KITWERK_JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../tracktion_engine/modules/juce" CACHE PATH "Path to JUCE")
get_filename_component(KITWERK_JUCE_DIR "${KITWERK_JUCE_DIR}" ABSOLUTE)

if (NOT EXISTS "${KITWERK_JUCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "JUCE not found at ${KITWERK_JUCE_DIR} - set -DKITWERK_JUCE_DIR=...")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

if (APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "" FORCE)
endif()

if (MSVC)
    # Static C/C++ runtime: the exe runs on any Windows without the VC++ redistributable
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_subdirectory("${KITWERK_JUCE_DIR}" ./juce)

juce_add_gui_app(Kitwerk
    PRODUCT_NAME "Kitwerk"
    COMPANY_NAME "SoftComputing"
    BUNDLE_ID "com.softcomputing.kitwerk"
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE)

juce_generate_juce_header(Kitwerk)

set(KW_SOURCES
    Source/Main.cpp
    Source/Audio.cpp
    Source/Kit.cpp
    Source/Slicer.cpp
    Source/MainComponent.cpp)

target_sources(Kitwerk PRIVATE ${KW_SOURCES})

# JUCE's recommended warnings, on the app's own sources only
get_target_property(KW_WARNING_FLAGS juce::juce_recommended_warning_flags INTERFACE_COMPILE_OPTIONS)
set_source_files_properties(${KW_SOURCES} PROPERTIES COMPILE_OPTIONS "${KW_WARNING_FLAGS}")

target_compile_definitions(Kitwerk PRIVATE
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0)

target_link_libraries(Kitwerk PRIVATE
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_gui_basics
    juce::juce_recommended_config_flags)

if (MSVC)
    target_compile_options(Kitwerk PRIVATE /utf-8 /MP)
endif()
