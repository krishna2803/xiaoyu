# Compiles SOURCE (.xy or .ll) to RISC-V assembly with `xiaoyu -S`, links it
# with CC for riscv64 and runs it under QEMU, then compares stdout against
# the `.out` file next to SOURCE. A `.in` file, if present, is fed to stdin.
# With LLVM_ASM set, `--llvm-asm` also writes LLVM's assembly for the same
# IR, and that program has to print the same thing. EXTRA goes to xiaoyu.

get_filename_component(name ${SOURCE} NAME_WE)
get_filename_component(dir ${SOURCE} DIRECTORY)
set(asm ${OUTPUT_DIR}/${name}.s)

set(flags -S ${EXTRA})
if(LLVM_ASM)
  list(APPEND flags --llvm-asm)
endif()

execute_process(
  COMMAND ${XIAOYU} ${flags} -o ${asm} ${SOURCE}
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

set(input ${dir}/${name}.in)
if(NOT EXISTS ${input})
  set(input /dev/null)
endif()
file(READ ${dir}/${name}.out expected)

function(run_assembly file)
  get_filename_component(exe ${file} NAME_WLE)
  set(exe ${OUTPUT_DIR}/${exe})
  execute_process(
    COMMAND ${CC} --target=riscv64-linux-gnu ${sysroot_flag} -static ${file}
      -o ${exe} -lm
    RESULT_VARIABLE status
    ERROR_VARIABLE errors
  )
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "linking ${file} failed:\n${errors}")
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
    message(FATAL_ERROR
      "${file} exited with status ${status}:\n${errors}")
  endif()
  if(NOT actual STREQUAL expected)
    message(FATAL_ERROR "output mismatch for ${file}\n"
      "--- expected ---\n${expected}--- actual ---\n${actual}")
  endif()
endfunction()

run_assembly(${asm})
if(LLVM_ASM)
  run_assembly(${OUTPUT_DIR}/${name}.llvm.s)
endif()
