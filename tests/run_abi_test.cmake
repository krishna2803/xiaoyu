# links main.ll and lib.ll from DIR, each compiled by the backend in
# MAIN_FROM / LIB_FROM ("xiaoyu" or "llvm"), runs it under QEMU and
# checks abi.out. mixing backends only works if both follow the same
# calling convention

file(MAKE_DIRECTORY ${OUTPUT_DIR})

set(sysroot_flag)
if(SYSROOT)
  set(sysroot_flag --sysroot=${SYSROOT})
endif()

set(objects)
foreach(part main lib)
  string(TOUPPER ${part} upper)
  execute_process(
    COMMAND ${XIAOYU} -S --llvm-asm -o ${OUTPUT_DIR}/${part}.s
      ${DIR}/${part}.ll
    RESULT_VARIABLE status
    ERROR_VARIABLE errors
  )
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "compiling ${part}.ll failed:\n${errors}")
  endif()
  if(${upper}_FROM STREQUAL "llvm")
    list(APPEND objects ${OUTPUT_DIR}/${part}.llvm.s)
  else()
    list(APPEND objects ${OUTPUT_DIR}/${part}.s)
  endif()
endforeach()

execute_process(
  COMMAND ${CC} --target=riscv64-linux-gnu ${sysroot_flag} -static ${objects}
    -o ${OUTPUT_DIR}/abi -lm
  RESULT_VARIABLE status
  ERROR_VARIABLE errors
)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "linking failed:\n${errors}")
endif()

execute_process(
  COMMAND ${QEMU} ${OUTPUT_DIR}/abi
  OUTPUT_VARIABLE actual
  ERROR_VARIABLE errors
  RESULT_VARIABLE status
  TIMEOUT 30
)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "program exited with status ${status}:\n${errors}")
endif()

file(READ ${DIR}/abi.out expected)
if(NOT actual STREQUAL expected)
  message(FATAL_ERROR "output mismatch (main: ${MAIN_FROM}, lib: ${LIB_FROM})"
    "\n--- expected ---\n${expected}--- actual ---\n${actual}")
endif()
