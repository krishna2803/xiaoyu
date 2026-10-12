file(GLOB_RECURSE XIAOYU_LIB_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/utils/*.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/lexer/*.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/parser/*.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/sema/*.cc
)

add_library(
  xiaoyu_core
  ${XIAOYU_LIB_SOURCES}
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
    -Wall
    -Wextra
    -Wpedantic
)

add_executable(
  xiaoyu
  main.cc
)

target_link_libraries(
  xiaoyu
  PRIVATE
    xiaoyu_core
)

target_compile_features(
  xiaoyu
  PRIVATE
    cxx_std_23
)

target_compile_options(
  xiaoyu
  PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)
