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
    xiaoyu_backend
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

# Registers one test per `.xy` file in `dir`. Valid programs must not report
# errors; invalid ones must.
function(xiaoyu_add_file_tests prefix dir expect)
  file(GLOB samples ${CMAKE_CURRENT_SOURCE_DIR}/${dir}/*.xy)
  foreach(sample ${samples})
    get_filename_component(name "${sample}" NAME_WE)
    add_test(
      NAME ${prefix}_${name}
      COMMAND $<TARGET_FILE:xiaoyu> ${ARGN} ${sample}
    )
    if(expect STREQUAL "success")
      set_tests_properties(${prefix}_${name} PROPERTIES
        FAIL_REGULAR_EXPRESSION ": error:"
      )
    else()
      set_tests_properties(${prefix}_${name} PROPERTIES
        PASS_REGULAR_EXPRESSION ": error:"
      )
    endif()
  endforeach()
endfunction()

xiaoyu_add_file_tests(lexer_valid lexer/valid success --lex)
xiaoyu_add_file_tests(lexer_invalid lexer/invalid failure --lex)
xiaoyu_add_file_tests(parser_valid parser/valid success --parse)
xiaoyu_add_file_tests(parser_invalid parser/invalid failure --parse)
xiaoyu_add_file_tests(sema_invalid sema/invalid failure -o -)

find_program(XIAOYU_LLI lli HINTS ${LLVM_TOOLS_BINARY_DIR})
if(NOT XIAOYU_LLI)
  message(WARNING "lli not found; codegen tests only check that IR is generated")
endif()

set(XIAOYU_IR_DIR ${CMAKE_BINARY_DIR}/ir)
file(MAKE_DIRECTORY ${XIAOYU_IR_DIR})

file(GLOB CODEGEN_FILES ${CMAKE_CURRENT_SOURCE_DIR}/codegen/*.xy)
foreach(sample ${CODEGEN_FILES})
  get_filename_component(name "${sample}" NAME_WE)
  add_test(
    NAME codegen_${name}
    COMMAND ${CMAKE_COMMAND}
      -DXIAOYU=$<TARGET_FILE:xiaoyu>
      -DLLI=${XIAOYU_LLI}
      -DSOURCE=${sample}
      -DOUTPUT_DIR=${XIAOYU_IR_DIR}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/run_codegen_test.cmake
  )
endforeach()
