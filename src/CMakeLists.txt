set(XIAOYU_WARNINGS -Wall -Wextra -Wpedantic)

file(GLOB_RECURSE XIAOYU_CORE_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/utils/*.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/lexer/*.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/parser/*.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/sema/*.cc
)

add_library(
  xiaoyu_core
  ${XIAOYU_CORE_SOURCES}
)

target_link_libraries(
  xiaoyu_core
  PUBLIC
    xiaoyu_headers
)

target_compile_features(
  xiaoyu_core
  PUBLIC
    cxx_std_23
)

target_compile_options(
  xiaoyu_core
  PRIVATE
    ${XIAOYU_WARNINGS}
)

file(GLOB_RECURSE XIAOYU_BACKEND_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/ir/*.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/optim/*.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/riscv/*.cc
)

add_library(
  xiaoyu_backend
  ${XIAOYU_BACKEND_SOURCES}
)

target_link_libraries(
  xiaoyu_backend
  PUBLIC
    xiaoyu_headers
)

target_compile_features(
  xiaoyu_backend
  PUBLIC
    cxx_std_23
)

target_compile_options(
  xiaoyu_backend
  PRIVATE
    ${XIAOYU_WARNINGS}
)

file(GLOB_RECURSE XIAOYU_CODEGEN_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/codegen/*.cc
)

add_library(
  xiaoyu_codegen
  ${XIAOYU_CODEGEN_SOURCES}
)

if(LLVM_LINK_LLVM_DYLIB)
  set(XIAOYU_LLVM_LIBS LLVM)
else()
  llvm_map_components_to_libnames(
    XIAOYU_LLVM_LIBS
    asmparser
    asmprinter
    codegen
    core
    mc
    support
    target
    targetparser
    ${LLVM_TARGETS_TO_BUILD}
  )
endif()

separate_arguments(XIAOYU_LLVM_DEFINITIONS NATIVE_COMMAND ${LLVM_DEFINITIONS})

target_include_directories(
  xiaoyu_codegen
  SYSTEM PRIVATE
    ${LLVM_INCLUDE_DIRS}
)

target_compile_definitions(
  xiaoyu_codegen
  PRIVATE
    ${XIAOYU_LLVM_DEFINITIONS}
)

target_link_libraries(
  xiaoyu_codegen
  PUBLIC
    xiaoyu_core
  PRIVATE
    ${XIAOYU_LLVM_LIBS}
)

target_compile_options(
  xiaoyu_codegen
  PRIVATE
    ${XIAOYU_WARNINGS}
)

if(NOT LLVM_ENABLE_RTTI)
  target_compile_options(xiaoyu_codegen PRIVATE -fno-rtti)
endif()

add_executable(
  xiaoyu
  main.cc
  driver/driver.cc
)

target_link_libraries(
  xiaoyu
  PRIVATE
    xiaoyu_codegen
    xiaoyu_backend
)

target_compile_features(
  xiaoyu
  PRIVATE
    cxx_std_23
)

target_compile_options(
  xiaoyu
  PRIVATE
    ${XIAOYU_WARNINGS}
)
