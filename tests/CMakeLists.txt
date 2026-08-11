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
    xiaoyu_core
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

file(GLOB VALID_SAMPLE_FILES
  RELATIVE ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/tests/testcases/valid/*.xy
)

foreach(sample_rel ${VALID_SAMPLE_FILES})
  get_filename_component(sample_abs "${CMAKE_SOURCE_DIR}/${sample_rel}" ABSOLUTE)
  get_filename_component(sample_name "${sample_abs}" NAME_WE)

  add_test(
    NAME lexer_valid_${sample_name}
    COMMAND $<TARGET_FILE:xiaoyu> ${sample_abs}
  )
endforeach()

file(GLOB INVALID_SAMPLE_FILES
  RELATIVE ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/tests/testcases/invalid/*.xy
)

foreach(sample_rel ${INVALID_SAMPLE_FILES})
  get_filename_component(sample_abs "${CMAKE_SOURCE_DIR}/${sample_rel}" ABSOLUTE)
  get_filename_component(sample_name "${sample_abs}" NAME_WE)

  add_test(
    NAME lexer_invalid_${sample_name}
    COMMAND $<TARGET_FILE:xiaoyu> ${sample_abs}
  )

  set_tests_properties(lexer_invalid_${sample_name} PROPERTIES WILL_FAIL TRUE)
endforeach()
