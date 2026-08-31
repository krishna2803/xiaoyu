cmake_minimum_required(VERSION 3.22)

project(
  xiaoyu
  VERSION 1.0
  LANGUAGES C CXX
)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(XIAOYU_BUILD_TESTS "Build GoogleTest-based validation tests" ON)
set(XIAOYU_COLOURS "no" CACHE STRING "Enable ANSI colour output (yes/no)")

add_subdirectory(include)
add_subdirectory(src)

if(XIAOYU_BUILD_TESTS)
  enable_testing()
  if(NOT EXISTS "${CMAKE_SOURCE_DIR}/vendor/googletest/CMakeLists.txt")
    message(FATAL_ERROR
      "vendor/googletest is missing. Clone with --recurse-submodules, "
      "or run: git submodule update --init --recursive")
  endif()
  add_subdirectory(vendor/googletest)
  add_subdirectory(tests)
endif()
