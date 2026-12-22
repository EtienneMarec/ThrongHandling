cmake_minimum_required(VERSION 3.25)

project(ThrongHandling
    VERSION 0.1.0
    DESCRIPTION "Thousands of autonomous agents at 60 Hz, measured layer by layer"
    LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(THRONG_BUILD_TESTS "Build the doctest suite" ON)
option(THRONG_BUILD_APP "Build the raylib viewer (needed for the window, not for headless runs)" ON)

# Module names carry a "Throng" prefix: raylib ships its own CompilerFlags.cmake.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(ThrongCompilerFlags)
include(ThrongDependencies)
include(EmbedText)

add_subdirectory(src)

if(THRONG_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
