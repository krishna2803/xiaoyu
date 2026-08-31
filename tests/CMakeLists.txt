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

file(GLOB LEXER_VALID_FILES
  ${CMAKE_SOURCE_DIR}/tests/lexer/valid/*.xy
)

foreach(sample ${LEXER_VALID_FILES})
  get_filename_component(sample_name "${sample}" NAME_WE)
  add_test(
    NAME lexer_valid_${sample_name}
    COMMAND $<TARGET_FILE:xiaoyu> --lex ${sample}
  )
  set_tests_properties(lexer_valid_${sample_name} PROPERTIES
    FAIL_REGULAR_EXPRESSION ": error:"
  )
endforeach()

file(GLOB LEXER_INVALID_FILES
  ${CMAKE_SOURCE_DIR}/tests/lexer/invalid/*.xy
)

foreach(sample ${LEXER_INVALID_FILES})
  get_filename_component(sample_name "${sample}" NAME_WE)
  add_test(
    NAME lexer_invalid_${sample_name}
    COMMAND $<TARGET_FILE:xiaoyu> --lex ${sample}
  )
  set_tests_properties(lexer_invalid_${sample_name} PROPERTIES
    PASS_REGULAR_EXPRESSION ": error:"
  )
endforeach()

file(GLOB PARSER_VALID_FILES
  ${CMAKE_SOURCE_DIR}/tests/parser/valid/*.xy
)

foreach(sample ${PARSER_VALID_FILES})
  get_filename_component(sample_name "${sample}" NAME_WE)
  add_test(
    NAME parser_valid_${sample_name}
    COMMAND $<TARGET_FILE:xiaoyu> ${sample}
  )
  set_tests_properties(parser_valid_${sample_name} PROPERTIES
    FAIL_REGULAR_EXPRESSION ": error:"
  )
endforeach()

file(GLOB PARSER_INVALID_FILES
  ${CMAKE_SOURCE_DIR}/tests/parser/invalid/*.xy
)

foreach(sample ${PARSER_INVALID_FILES})
  get_filename_component(sample_name "${sample}" NAME_WE)
  add_test(
    NAME parser_invalid_${sample_name}
    COMMAND $<TARGET_FILE:xiaoyu> ${sample}
  )
  set_tests_properties(parser_invalid_${sample_name} PROPERTIES
    PASS_REGULAR_EXPRESSION ": error:"
  )
endforeach()
