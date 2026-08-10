#!/bin/sh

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

# tests
# cmake --build build --target xiaoyu_tests
# ctest --test-dir build --output-on-failure
# ./build/xiaoyu_tests