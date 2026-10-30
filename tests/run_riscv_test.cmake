# Compiles SOURCE (.xy or .ll) to RISC-V assembly with `xiaoyu -S`, links it
# with CC for riscv64 and runs it under QEMU, then compares stdout against
# the `.out` file next to SOURCE. A `.in` file, if present, is fed to stdin.

get_filename_component(name ${SOURCE} NAME_WE)
get_filename_component(dir ${SOURCE} DIRECTORY)
set(asm ${OUTPUT_DIR}/${name}.s)
set(exe ${OUTPUT_DIR}/${name})

execute_process(
  COMMAND ${XIAOYU} -S -o ${asm} ${SOURCE}
  RESULT_VARIABLE status
  ERROR_VARIABLE errors
)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "compilation failed:\n${errors}")
endif()

set(sysroot_flag)
if(SYSROOT)
  set(sysroot_flag --sysroot=${SYSROOT})
endif()

execute_process(
  COMMAND ${CC} --target=riscv64-linux-gnu ${sysroot_flag} -static ${asm}
    -o ${exe} -lm
  RESULT_VARIABLE status
  ERROR_VARIABLE errors
)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "linking failed:\n${errors}")
endif()

set(input ${dir}/${name}.in)
if(NOT EXISTS ${input})
  set(input /dev/null)
endif()

execute_process(
  COMMAND ${QEMU} ${exe}
  INPUT_FILE ${input}
  OUTPUT_VARIABLE actual
  ERROR_VARIABLE errors
  RESULT_VARIABLE status
  TIMEOUT 30
)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "program exited with status ${status}:\n${errors}")
endif()

file(READ ${dir}/${name}.out expected)
if(NOT actual STREQUAL expected)
  message(FATAL_ERROR
    "output mismatch\n--- expected ---\n${expected}--- actual ---\n${actual}")
endif()
