# Xiaoyu 小语 Programming Language

# Overview
Xiaoyu is a toy compiler written in C++23 for the Xiaoyu programming language.

## NOTE: this project is far from completion

# Features
- Written in C++23
- Rust like syntax
- Uses LLVM IR
- Targets mainly RV64 Architecture

# Building

Requires CMake 3.22+, a C++23 compiler (Clang or GCC), and Ninja or Make.

```sh
git clone https://github.com/krishna2803/xiaoyu --recurse-submodules
cd xiaoyu
./run.sh
```

Manual:

```sh
cmake -G Ninja -S . -B build \
  -DCMAKE_C_COMPILER=clang \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"

cmake --build build
```

# Testing

```sh
./run.sh
./run.sh ./build/xiaoyu
ctest --test-dir build --output-on-failure -V
./build/xiaoyu tests/lexer/valid/01_hello.xy
./build/xiaoyu --lex tests/lexer/valid/03_numbers.xy
./build/xiaoyu tests/parser/valid/01_hello.xy
```

# TODO
- [x] Lexer
- [x] Parser
- [ ] Basic Arithmetic and Logical Oprators
- [ ] `if` - `else`
- [ ] Arrays
- [ ] Structures
- [ ] Console IO
- [ ] Functions
- [ ] Recursive Functions
- [ ] Dynamic memory allocation
- [ ] Lambda
- [ ] References
- [ ] Enum, Union
- [ ] File IO
- [ ] until loop
