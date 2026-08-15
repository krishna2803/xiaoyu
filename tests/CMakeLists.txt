file(GLOB_RECURSE XIAOYU_TEST_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/*.cc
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

file(GLOB XY_OK
  ${CMAKE_SOURCE_DIR}/tests/testcases/valid/*.xy
)

foreach(sample ${XY_OK})
  get_filename_component(sample_name "${sample}" NAME_WE)
  add_test(NAME xy.ok.${sample_name} COMMAND $<TARGET_FILE:xiaoyu> ${sample})
  set_tests_properties(xy.ok.${sample_name} PROPERTIES
    FAIL_REGULAR_EXPRESSION ": error:"
  )
endforeach()

file(GLOB XY_ERR
  ${CMAKE_SOURCE_DIR}/tests/testcases/invalid/*.xy
)

foreach(sample ${XY_ERR})
  get_filename_component(sample_name "${sample}" NAME_WE)
  add_test(NAME xy.err.${sample_name} COMMAND $<TARGET_FILE:xiaoyu> ${sample})
  set_tests_properties(xy.err.${sample_name} PROPERTIES
    PASS_REGULAR_EXPRESSION ": error:"
  )
endforeach()
