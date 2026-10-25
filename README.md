# Xiaoyu 小语 Programming Language

# Overview
Xiaoyu is a toy compiler written in C++23 for the Xiaoyu programming language.
It lexes, parses and type-checks `.xy` programs and emits LLVM IR.

## NOTE: this project is under development.

# Features
- Written in C++23
- Rust like syntax
- Uses LLVM IR
- Targets mainly RV64 Architecture

See [LANG_REF.md](LANG_REF.md) for the language reference.

# Building

Requires CMake 3.22+, a C++23 compiler (Clang or GCC), Ninja or Make, and
LLVM 18 or newer (development package, with `lli` for running tests).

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
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined" \
  -DLLVM_DIR="$(llvm-config --cmakedir)"

cmake --build build
```

# Usage

```sh
./build/xiaoyu program.xy                 # writes program.ll
./build/xiaoyu -o out.ll program.xy       # chooses the output file ('-' is stdout)
./build/xiaoyu --target riscv64-unknown-linux-gnu program.xy
./build/xiaoyu --lex program.xy           # token table only
./build/xiaoyu --parse program.xy         # parse, then print the token table

lli program.ll                            # run the IR directly
clang program.ll -o program && ./program  # or compile it natively
```

# Testing

```sh
./run.sh                     # install missing dependencies, build, run ctest
./run.sh ./build/xiaoyu      # run every .xy test case with the given executable
ctest --test-dir build --output-on-failure
```

Test cases live under `tests/`:

| Directory | Checks |
|-----------|--------|
| `tests/lexer/{valid,invalid}` | `--lex` succeeds or reports a lexical error |
| `tests/parser/{valid,invalid}` | `--parse` succeeds or reports a syntax error |
| `tests/sema/invalid` | semantic analysis reports an error |
| `tests/codegen` | IR is generated, run with `lli`, and compared with the `.out` file (`.in` is stdin) |

# TODO
- [x] Lexer
- [x] Parser
- [x] Semantic analysis
- [x] LLVM IR generation
- [x] Basic Arithmetic and Logical Operators
- [x] `if` - `else`
- [x] Arrays
- [x] Structures
- [x] Console IO
- [x] Functions
- [x] Recursive Functions
- [x] Dynamic memory allocation
- [x] Lambda
- [x] References
- [x] Enum
- [ ] File IO
- [x] until loop
