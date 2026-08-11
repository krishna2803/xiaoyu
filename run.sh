#!/bin/bash

set -e

ROOT="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
cd "$ROOT"

run_file_tests() {
  exe="$1"
  status=0

  echo "valid tests"
  for f in tests/testcases/valid/*.xy; do
    echo "--- $f ---"
    if ! "$exe" "$f"; then
      echo "FAILED: expected success for $f"
      status=1
    fi
    echo
  done

  echo "invalid tests"
  for f in tests/testcases/invalid/*.xy; do
    echo "--- $f ---"
    if "$exe" "$f"; then
      echo "FAILED: expected lex error for $f"
      status=1
    else
      echo "(exited with error as expected)"
    fi
    echo
  done

  return "$status"
}

if [ "$#" -ge 1 ]; then
  run_file_tests "$1"
  exit $?
fi

cmake -G Ninja -S . -B build \
  -DCMAKE_C_COMPILER=clang \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined \
-fno-omit-frame-pointer" \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined \
-fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"

cmake --build build

ctest --test-dir build --output-on-failure -V
