cmake_minimum_required(VERSION 3.24)

project(Jazzster VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Read every source file as UTF-8 (MSVC otherwise uses the system code page).
if(MSVC)
    add_compile_options(/utf-8)
endif()

option(JAZZSTER_BUILD_PLUGIN "Build the JUCE plugin" ON)
option(JAZZSTER_BUILD_TESTS  "Build the chordcore unit tests" ON)
option(JAZZSTER_COPY_PLUGINS  "Install the built AU/VST3 into ~/Library/Audio/Plug-Ins after each build" ON)

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

# Pure C++ music-theory + chord engine (no JUCE dependency).
add_subdirectory(chordcore)

if(JAZZSTER_BUILD_TESTS)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        v3.16.1
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(Catch2)
    enable_testing()
    add_subdirectory(tests)
endif()

if(JAZZSTER_BUILD_PLUGIN)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        9.0.7
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
    add_subdirectory(plugin)
endif()

if(JAZZSTER_BUILD_PLUGIN)
    add_subdirectory(tools)
endif()
