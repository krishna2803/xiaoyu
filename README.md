# Xiaoyu (小语)

Xiaoyu is a small compiler for the Xiaoyu programming language, written in
C++23. It lexes, parses and type-checks `.xy` programs, emits LLVM IR and
turns that into RISC-V assembly with its own backend.

It is still being worked on, so expect rough edges.

# Features
- Written in C++23
- Syntax that looks a lot like Rust
- LLVM IR as the intermediate code
- RISC-V (rv64) backend written from scratch, no LLVM libraries
- Linear scan register allocation
- Optimisation passes: mem2reg, constant folding, CSE, DSE and DCE
- One `./run.sh` builds and tests it on Arch, Ubuntu 22.04/24.04 and WSL

See [LANG_REF.md](LANG_REF.md) for the language reference.

# Building

You need CMake 3.22+, a C++23 compiler (Clang or GCC), Ninja or Make, and
LLVM 18 or newer with its development headers and `lli`. To run the RISC-V
output you also need clang, a riscv64 glibc (`gcc-riscv64-linux-gnu` on
Ubuntu, `riscv64-linux-gnu-gcc` on Arch) and `qemu-riscv64`. `run.sh`
installs whatever is missing.

```sh
git clone https://github.com/krishna2803/xiaoyu --recurse-submodules
cd xiaoyu
./run.sh
```

Or by hand:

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

# Using it

```sh
./build/xiaoyu program.xy                 # writes program.ll
./build/xiaoyu -o out.ll program.xy       # chooses the output file ('-' is stdout)
./build/xiaoyu --target riscv64-unknown-linux-gnu program.xy
./build/xiaoyu --lex program.xy           # token table only
./build/xiaoyu --parse program.xy         # parse, then print the token table
./build/xiaoyu -S program.xy              # writes program.s (RISC-V)
./build/xiaoyu -S program.ll              # same, starting from LLVM IR
./build/xiaoyu -S --no-regalloc program.xy # every value on the stack
./build/xiaoyu --opt program.xy           # program.opt.ll, IR after the optim passes

lli program.ll                            # run the IR directly
clang program.ll -o program && ./program  # or compile it natively
```

To run the assembly, link it for riscv64 and start it with QEMU:

```sh
clang --target=riscv64-linux-gnu -static program.s -o program -lm
qemu-riscv64 ./program
```

`-static` puts glibc inside the binary so QEMU doesn't need a riscv64
dynamic loader, and `-lm` links libm for `fmod` (`%` on floats). On Arch,
add `--sysroot=/usr/riscv64-linux-gnu` too.

# Optimisation passes

Passes live in `src/optim`, one file each, and work on the IR from
`include/ir/ir.hh`. A pass derives from `optim::Pass` (or
`optim::FunctionPass` for one function at a time), changes the IR in
place and returns whether anything changed:

```cpp
class Dce : public optim::FunctionPass {
public:
  std::string_view name() const override { return "dce"; }

protected:
  bool run_on(ir::Function &function) override;
};
```

`optim::default_pipeline()` in `src/optim/pipeline.cc` lists what `-S` and
`--opt` run, repeated until nothing changes. `-O0` skips it,
`--passes=constfold,dce` runs only those, in that order:

- `mem2reg`: turns locals into SSA values with phis. Runs once, first.
- `constfold`: folds constant expressions, simple algebra (`x + 0`,
  `x * 1`) and branches on constants. Anything that can't be
  reproduced exactly at runtime (division by zero, NaN) is left alone.
- `cse`: reuses a value already computed on every path to it. Loads too,
  until memory might have changed.
- `dse`: removes stores to locals that nothing reads before the next
  write or the return.
- `dce`: removes unreachable blocks, write-only locals and unused values.
  Calls always stay.

# Comparing with LLVM

## Passes

Run both on the same IR like so:

```sh
./build/xiaoyu program.xy                    # program.ll, no passes
./build/xiaoyu --opt program.xy              # program.opt.ll, default passes
opt -S -passes='mem2reg,instsimplify,early-cse,dse,adce' program.ll -o program.llvm.ll
diff -u program.llvm.ll program.opt.ll
```

One pass at a time:

```sh
./build/xiaoyu --opt --passes=mem2reg program.xy
opt -S -passes=mem2reg program.ll -o program.llvm.ll
diff -u program.llvm.ll program.opt.ll
```

Matching LLVM passes: `mem2reg` → `mem2reg`, `constfold` → `instsimplify`, `cse` → `early-cse`, `dse` → `dse`, `dce` → `adce`.

## Assembly

`--llvm-asm` also writes LLVM's assembly for the same IR:

```sh
./build/xiaoyu -S --llvm-asm program.xy           # program.s and program.llvm.s
diff -u program.llvm.s program.s
diff -u program.llvm.s program.s | bat -l diff    # same, with colours
diff -y -W 160 program.llvm.s program.s | less    # side by side
```

Or with `llc`:

```sh
llc -mtriple=riscv64-unknown-linux-gnu -mattr=+m,+a,+f,+d,+c program.ll -o program.llvm.s
```

With and without the passes, and both backends on IR LLVM already optimised:

```sh
./build/xiaoyu -S -O0 -o program.O0.s program.xy  # no passes
./build/xiaoyu -S program.xy                      # with passes
diff -u program.O0.s program.s

./build/xiaoyu -S --llvm-asm program.llvm.ll      # both backends, LLVM's IR
diff -u program.llvm.llvm.s program.llvm.s
```

# Register allocation

The backend keeps values in the callee-saved registers `s1` to `s11` and
`fs0` to `fs11`, picked by linear scan over live intervals
(`src/riscv/regalloc.cc`). Calls can't clobber those, and a function saves
the ones it uses in its prologue. Values that don't fit stay in their stack
slot. `--no-regalloc` turns it off.

# Testing

```sh
./run.sh                     # install what is missing, build, run ctest
./run.sh ./build/xiaoyu      # run every test file with that executable
ctest --test-dir build --output-on-failure
```

| Directory | Checks |
|-----------|--------|
| `tests/lexer/{valid,invalid}` | `--lex` succeeds or reports a lexical error |
| `tests/parser/{valid,invalid}` | `--parse` succeeds or reports a syntax error |
| `tests/sema/invalid` | semantic analysis reports an error |
| `tests/codegen` | IR is generated, run with `lli`, and compared with the `.out` file (`.in` is stdin) |
| `tests/codegen` again | `-S` output under QEMU, same `.out` |
| `tests/backend` | hand-written `.ll` the front end can't produce yet, under QEMU |
| both, `--llvm-asm` | LLVM's assembly prints the same thing |
| both, `--opt` | optimised IR still runs under `lli` |
| both, `--no-regalloc` | same programs with every value on the stack |
| both, `--passes=<one>` | each pass on its own |
| `tests/abi` | calls with more arguments than registers, half built by xiaoyu and half by LLVM |
| `tests/riscv/args_test.cc` | which register or stack slot each argument lands in |
| `tests/riscv/regalloc_test.cc` | live intervals, spilling and saved registers |
| `tests/optim/*_test.cc` | what each pass removes and keeps |

# TODO
- [x] Lexer
- [x] Parser
- [x] Semantic analysis
- [x] LLVM IR generation
- [x] RISC-V backend
- [x] Register allocation
- [x] Optimisation passes: mem2reg, constant folding, CSE, DSE, DCE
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
