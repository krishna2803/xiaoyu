file(GLOB_RECURSE XIAOYU_TEST_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/*.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/*.cxx
)

add_executable(
  xiaoyu_tests
  ${XIAOYU_TEST_SOURCES}
)

target_link_libraries(
  xiaoyu_tests
  PRIVATE
    xiaoyu_headers
    gtest_main
)

target_compile_features(
  xiaoyu_tests
  PRIVATE
    cxx_std_23
)

target_compile_options(
  xiaoyu_tests
  PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

include(GoogleTest)
gtest_discover_tests(xiaoyu_tests)
