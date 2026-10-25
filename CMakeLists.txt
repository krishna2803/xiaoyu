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

if(NOT LLVM_DIR)
  find_program(XIAOYU_LLVM_CONFIG NAMES llvm-config)
  if(XIAOYU_LLVM_CONFIG)
    execute_process(
      COMMAND ${XIAOYU_LLVM_CONFIG} --cmakedir
      OUTPUT_VARIABLE LLVM_DIR
      OUTPUT_STRIP_TRAILING_WHITESPACE
    )
  endif()
endif()

find_package(LLVM REQUIRED CONFIG)
if(LLVM_PACKAGE_VERSION VERSION_LESS 18)
  message(FATAL_ERROR "LLVM 18 or newer is required, found ${LLVM_PACKAGE_VERSION}")
endif()
message(STATUS "Using LLVM ${LLVM_PACKAGE_VERSION} from ${LLVM_DIR}")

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
