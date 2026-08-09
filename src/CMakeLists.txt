file(GLOB_RECURSE XIAOYU_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/*.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/*.cxx
)

add_executable(
  xiaoyu
  ${XIAOYU_SOURCES}
)

target_link_libraries(
  xiaoyu
  PRIVATE
    xiaoyu_headers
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
