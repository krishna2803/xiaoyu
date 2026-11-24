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

file(GLOB CODEGEN_FILES ${CMAKE_CURRENT_SOURCE_DIR}/codegen/*.xy
  ${CMAKE_SOURCE_DIR}/examples/*.xy)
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

# --opt: read the ir back, run the passes, print it again. lli has to run
# the result like the original
set(XIAOYU_OPT_DIR ${CMAKE_BINARY_DIR}/opt)
file(MAKE_DIRECTORY ${XIAOYU_OPT_DIR})

file(GLOB OPTIM_FILES
  ${CMAKE_CURRENT_SOURCE_DIR}/codegen/*.xy
  ${CMAKE_CURRENT_SOURCE_DIR}/backend/*.ll
)
foreach(sample ${OPTIM_FILES})
  get_filename_component(name "${sample}" NAME_WE)
  add_test(
    NAME optim_${name}
    COMMAND ${CMAKE_COMMAND}
      -DXIAOYU=$<TARGET_FILE:xiaoyu>
      -DLLI=${XIAOYU_LLI}
      -DFLAGS=--opt
      -DSOURCE=${sample}
      -DOUTPUT_DIR=${XIAOYU_OPT_DIR}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/run_codegen_test.cmake
  )
endforeach()

# every pass on its own too, so a broken pass fails under its own name
set(XIAOYU_PASSES mem2reg constfold cse dse dce)
foreach(pass ${XIAOYU_PASSES})
  file(MAKE_DIRECTORY ${XIAOYU_OPT_DIR}/${pass})
  foreach(sample ${OPTIM_FILES})
    get_filename_component(name "${sample}" NAME_WE)
    add_test(
      NAME optim_${pass}_${name}
      COMMAND ${CMAKE_COMMAND}
        -DXIAOYU=$<TARGET_FILE:xiaoyu>
        -DLLI=${XIAOYU_LLI}
        -DFLAGS=--opt
        -DPASSES=${pass}
        -DSOURCE=${sample}
        -DOUTPUT_DIR=${XIAOYU_OPT_DIR}/${pass}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/run_codegen_test.cmake
    )
  endforeach()
endforeach()

# same programs through -S, linked with clang for riscv64 and run under
# QEMU. tests/backend has .ll files the front end can't produce
set(XIAOYU_RISCV_CC clang CACHE STRING
  "Compiler that assembles and links the RISC-V test programs")
set(XIAOYU_RISCV_SYSROOT "" CACHE PATH
  "Sysroot with a riscv64 glibc, found automatically when empty")

find_program(XIAOYU_QEMU NAMES qemu-riscv64 qemu-riscv64-static)
find_program(XIAOYU_RISCV_CC_PATH ${XIAOYU_RISCV_CC})

set(riscv_sysroot ${XIAOYU_RISCV_SYSROOT})
if(NOT riscv_sysroot AND EXISTS /usr/riscv64-linux-gnu/usr/lib/crt1.o)
  # Arch keeps the cross glibc under usr/, clang only finds it with this
  set(riscv_sysroot /usr/riscv64-linux-gnu)
endif()

if(NOT XIAOYU_QEMU OR NOT XIAOYU_RISCV_CC_PATH)
  message(WARNING "qemu-riscv64 or ${XIAOYU_RISCV_CC} not found; "
    "RISC-V tests are skipped")
  return()
endif()

set(XIAOYU_ASM_DIR ${CMAKE_BINARY_DIR}/asm)
set(XIAOYU_LLVM_ASM_DIR ${CMAKE_BINARY_DIR}/asm-llvm)
set(XIAOYU_STACK_ASM_DIR ${CMAKE_BINARY_DIR}/asm-stack)
file(MAKE_DIRECTORY ${XIAOYU_ASM_DIR} ${XIAOYU_LLVM_ASM_DIR}
  ${XIAOYU_STACK_ASM_DIR})

file(GLOB RISCV_FILES
  ${CMAKE_CURRENT_SOURCE_DIR}/codegen/*.xy
  ${CMAKE_SOURCE_DIR}/examples/*.xy
  ${CMAKE_CURRENT_SOURCE_DIR}/backend/*.ll
)
foreach(sample ${RISCV_FILES})
  get_filename_component(name "${sample}" NAME_WE)
  get_filename_component(kind "${sample}" EXT)
  set(prefix riscv)
  if(kind STREQUAL ".ll")
    set(prefix backend)
  endif()
  add_test(
    NAME ${prefix}_${name}
    COMMAND ${CMAKE_COMMAND}
      -DXIAOYU=$<TARGET_FILE:xiaoyu>
      -DCC=${XIAOYU_RISCV_CC_PATH}
      -DQEMU=${XIAOYU_QEMU}
      -DSYSROOT=${riscv_sysroot}
      -DSOURCE=${sample}
      -DOUTPUT_DIR=${XIAOYU_ASM_DIR}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/run_riscv_test.cmake
  )
  # llvm's asm for the same ir has to print the same thing
  add_test(
    NAME llvm_${prefix}_${name}
    COMMAND ${CMAKE_COMMAND}
      -DXIAOYU=$<TARGET_FILE:xiaoyu>
      -DCC=${XIAOYU_RISCV_CC_PATH}
      -DQEMU=${XIAOYU_QEMU}
      -DSYSROOT=${riscv_sysroot}
      -DSOURCE=${sample}
      -DOUTPUT_DIR=${XIAOYU_LLVM_ASM_DIR}
      -DLLVM_ASM=ON
      -P ${CMAKE_CURRENT_SOURCE_DIR}/run_riscv_test.cmake
  )
  # and once more with every value on the stack
  add_test(
    NAME ${prefix}_noregalloc_${name}
    COMMAND ${CMAKE_COMMAND}
      -DXIAOYU=$<TARGET_FILE:xiaoyu>
      -DCC=${XIAOYU_RISCV_CC_PATH}
      -DQEMU=${XIAOYU_QEMU}
      -DSYSROOT=${riscv_sysroot}
      -DSOURCE=${sample}
      -DOUTPUT_DIR=${XIAOYU_STACK_ASM_DIR}
      -DEXTRA=--no-regalloc
      -P ${CMAKE_CURRENT_SOURCE_DIR}/run_riscv_test.cmake
  )
endforeach()

# tests/abi: calls with more arguments than registers, half compiled by
# xiaoyu and half by llvm, linked together
foreach(combo xiaoyu:xiaoyu xiaoyu:llvm llvm:xiaoyu)
  string(REPLACE ":" ";" sides ${combo})
  list(GET sides 0 main_from)
  list(GET sides 1 lib_from)
  add_test(
    NAME abi_main_${main_from}_lib_${lib_from}
    COMMAND ${CMAKE_COMMAND}
      -DXIAOYU=$<TARGET_FILE:xiaoyu>
      -DCC=${XIAOYU_RISCV_CC_PATH}
      -DQEMU=${XIAOYU_QEMU}
      -DSYSROOT=${riscv_sysroot}
      -DDIR=${CMAKE_CURRENT_SOURCE_DIR}/abi
      -DMAIN_FROM=${main_from}
      -DLIB_FROM=${lib_from}
      -DOUTPUT_DIR=${CMAKE_BINARY_DIR}/abi/${main_from}_${lib_from}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/run_abi_test.cmake
  )
endforeach()

# dce has to remove the write-only local in 31_dead_code, and -O0 keeps it
add_test(
  NAME dce_removes_dead_locals
  COMMAND $<TARGET_FILE:xiaoyu> --opt -o -
    ${CMAKE_CURRENT_SOURCE_DIR}/codegen/31_dead_code.xy
)
set_tests_properties(dce_removes_dead_locals PROPERTIES
  FAIL_REGULAR_EXPRESSION "never_read|overwritten|unused_sum|loop.end"
)
add_test(
  NAME dce_off_with_O0
  COMMAND $<TARGET_FILE:xiaoyu> --opt -O0 -o -
    ${CMAKE_CURRENT_SOURCE_DIR}/codegen/31_dead_code.xy
)
set_tests_properties(dce_off_with_O0 PROPERTIES
  PASS_REGULAR_EXPRESSION "%never_read = alloca"
)
