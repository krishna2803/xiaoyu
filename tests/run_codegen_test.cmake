# Compiles SOURCE to LLVM IR in OUTPUT_DIR, runs it with LLI and compares its
# stdout against the `.out` file next to SOURCE. A `.in` file, if present, is
# fed to the program's stdin. FLAGS goes to xiaoyu as is (`--opt` for the
# optim tests), PASSES picks the passes with --passes.

get_filename_component(name ${SOURCE} NAME_WE)
get_filename_component(dir ${SOURCE} DIRECTORY)
set(ir ${OUTPUT_DIR}/${name}.ll)

if(PASSES)
  list(APPEND FLAGS --passes=${PASSES})
endif()

execute_process(
  COMMAND ${XIAOYU} ${FLAGS} -o ${ir} ${SOURCE}
  RESULT_VARIABLE status
  ERROR_VARIABLE errors
)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "compilation failed:\n${errors}")
endif()

if(NOT LLI)
  return()
endif()

set(input ${dir}/${name}.in)
if(NOT EXISTS ${input})
  set(input /dev/null)
endif()

execute_process(
  COMMAND ${LLI} ${ir}
  INPUT_FILE ${input}
  OUTPUT_VARIABLE actual
  ERROR_VARIABLE errors
  RESULT_VARIABLE status
)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "program exited with status ${status}:\n${errors}")
endif()

file(READ ${dir}/${name}.out expected)
if(NOT actual STREQUAL expected)
  message(FATAL_ERROR
    "output mismatch\n--- expected ---\n${expected}--- actual ---\n${actual}")
endif()
