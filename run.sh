#!/bin/sh

set -e

ROOT="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
cd "$ROOT"

BUILD_DIR="${BUILD_DIR:-build}"

expect_success() {
  flag="$1"
  dir="$2"
  echo "== $dir: expecting success =="
  for f in "$dir"/*.xy; do
    echo "--- $f ---"
    if ! "$EXE" $flag "$f"; then
      echo "FAILED: expected success for $f"
      STATUS=1
    fi
    echo
  done
}

expect_failure() {
  flag="$1"
  dir="$2"
  echo "== $dir: expecting errors =="
  for f in "$dir"/*.xy; do
    echo "--- $f ---"
    if "$EXE" $flag "$f"; then
      echo "FAILED: expected an error for $f"
      STATUS=1
    else
      echo "(failed as expected)"
    fi
    echo
  done
}

find_lli() {
  if command -v lli >/dev/null 2>&1; then
    command -v lli
  elif command -v llvm-config >/dev/null 2>&1 &&
    [ -x "$(llvm-config --bindir)/lli" ]; then
    echo "$(llvm-config --bindir)/lli"
  fi
}

run_codegen_tests() {
  ir_dir="$BUILD_DIR/ir"
  mkdir -p "$ir_dir"
  lli="$(find_lli)"
  echo "== tests/codegen: generating LLVM IR into $ir_dir =="
  if [ -z "$lli" ]; then
    echo "(lli not found: programs are compiled but not run)"
  fi
  for f in tests/codegen/*.xy; do
    name="$(basename "$f" .xy)"
    ir="$ir_dir/$name.ll"
    echo "--- $f -> $ir ---"
    if ! "$EXE" -o "$ir" "$f"; then
      echo "FAILED: could not generate IR for $f"
      STATUS=1
      continue
    fi
    if [ -z "$lli" ]; then
      continue
    fi
    input="tests/codegen/$name.in"
    if [ ! -f "$input" ]; then
      input=/dev/null
    fi
    if "$lli" "$ir" <"$input" >"$ir_dir/$name.actual" &&
      cmp -s "$ir_dir/$name.actual" "tests/codegen/$name.out"; then
      echo "output matches $name.out"
    else
      echo "FAILED: output differs from $name.out"
      diff "tests/codegen/$name.out" "$ir_dir/$name.actual" || true
      STATUS=1
    fi
  done
}

find_qemu() {
  if command -v qemu-riscv64 >/dev/null 2>&1; then
    command -v qemu-riscv64
  elif command -v qemu-riscv64-static >/dev/null 2>&1; then
    command -v qemu-riscv64-static
  fi
}

# arch keeps the riscv64 glibc under usr/ and clang needs to be told
riscv_sysroot() {
  if [ -n "$RISCV_SYSROOT" ]; then
    echo "$RISCV_SYSROOT"
  elif [ -f /usr/riscv64-linux-gnu/usr/lib/crt1.o ]; then
    echo /usr/riscv64-linux-gnu
  fi
}

riscv_link() {
  sysroot="$(riscv_sysroot)"
  if [ -n "$sysroot" ]; then
    "$RISCV_CC" --target=riscv64-linux-gnu --sysroot="$sysroot" -static \
      "$1" -o "$2" -lm
  else
    "$RISCV_CC" --target=riscv64-linux-gnu -static "$1" -o "$2" -lm
  fi
}

run_riscv_tests() {
  asm_dir="$BUILD_DIR/asm"
  mkdir -p "$asm_dir"
  qemu="$(find_qemu)"
  RISCV_CC="${RISCV_CC:-clang}"
  echo "== RISC-V: assembling into $asm_dir and running under QEMU =="
  if [ -z "$qemu" ] || ! command -v "$RISCV_CC" >/dev/null 2>&1; then
    echo "(qemu-riscv64 or $RISCV_CC not found: skipping RISC-V tests)"
    return 0
  fi
  for f in tests/codegen/*.xy tests/backend/*.ll; do
    name="$(basename "$f")"
    name="${name%.*}"
    dir="$(dirname "$f")"
    asm="$asm_dir/$name.s"
    echo "--- $f -> $asm ---"
    if ! "$EXE" -S -o "$asm" "$f"; then
      echo "FAILED: could not generate assembly for $f"
      STATUS=1
      continue
    fi
    if ! riscv_link "$asm" "$asm_dir/$name"; then
      echo "FAILED: could not link $asm"
      STATUS=1
      continue
    fi
    input="$dir/$name.in"
    if [ ! -f "$input" ]; then
      input=/dev/null
    fi
    if "$qemu" "$asm_dir/$name" <"$input" >"$asm_dir/$name.actual" &&
      cmp -s "$asm_dir/$name.actual" "$dir/$name.out"; then
      echo "output matches $name.out"
    else
      echo "FAILED: output differs from $name.out"
      diff "$dir/$name.out" "$asm_dir/$name.actual" || true
      STATUS=1
    fi
  done
}

run_file_tests() {
  EXE="$1"
  STATUS=0
  expect_success --lex tests/lexer/valid
  expect_failure --lex tests/lexer/invalid
  expect_success --parse tests/parser/valid
  expect_failure --parse tests/parser/invalid
  expect_failure "-o /dev/null" tests/sema/invalid
  run_codegen_tests
  run_riscv_tests
  return "$STATUS"
}

ensure_submodules() {
  if [ -f vendor/googletest/CMakeLists.txt ]; then
    return 0
  fi

  echo "Initializing git submodules..."
  if ! command -v git >/dev/null 2>&1; then
    echo "error: vendor/googletest is missing and git was not found." >&2
    echo "clone with --recurse-submodules, or run: git submodule update --init --recursive" >&2
    exit 1
  fi
  git submodule update --init --recursive
}

use_homebrew_llvm() {
  if [ "$(uname -s)" = Darwin ] && command -v brew >/dev/null 2>&1; then
    prefix="$(brew --prefix llvm 2>/dev/null || true)"
    if [ -n "$prefix" ] && [ -d "$prefix/bin" ]; then
      PATH="$prefix/bin:$PATH"
      export PATH
    fi
  fi
}

have_compiler() {
  command -v clang++ >/dev/null 2>&1 ||
    command -v g++ >/dev/null 2>&1 ||
    command -v c++ >/dev/null 2>&1
}

have_riscv_tools() {
  [ -n "$(find_qemu)" ] &&
    command -v riscv64-linux-gnu-gcc >/dev/null 2>&1
}

have_deps() {
  command -v cmake >/dev/null 2>&1 &&
    have_compiler &&
    command -v llvm-config >/dev/null 2>&1 &&
    { command -v ninja >/dev/null 2>&1 || command -v make >/dev/null 2>&1; } &&
    { [ "$(uname -s)" != Linux ] || have_riscv_tools; }
}

install_deps() {
  if have_deps; then
    echo "Dependencies already present; skipping install."
    return 0
  fi

  echo "Installing dependencies..."

  os="$(uname -s)"
  case "$os" in
  Linux)
    if command -v apt-get >/dev/null 2>&1; then
      sudo apt-get update
      sudo apt-get install -y build-essential cmake ninja-build clang llvm-dev llvm \
        gcc-riscv64-linux-gnu qemu-user
    elif command -v pacman >/dev/null 2>&1; then
      sudo pacman -S --needed --noconfirm base-devel cmake ninja clang llvm \
        riscv64-linux-gnu-gcc qemu-user-static
    else
      echo "error: unknown Linux package manager." >&2
      echo "install cmake, ninja, LLVM 18+, and a C++23 compiler" >&2
      exit 1
    fi
    ;;
  Darwin)
    if command -v brew >/dev/null 2>&1; then
      # homebrew has no riscv64 glibc, so the QEMU tests are skipped
      brew install cmake ninja llvm
      use_homebrew_llvm
    else
      echo "error: Homebrew not found." >&2
      exit 1
    fi
    ;;
  *)
    echo "error: unsupported OS '$os'." >&2
    echo "install cmake, ninja, LLVM 18+, and a C++23 compiler" >&2
    exit 1
    ;;
  esac
}

use_homebrew_llvm

if [ "$#" -ge 1 ]; then
  run_file_tests "$1"
  exit $?
fi

install_deps
ensure_submodules

# cmake -G Ninja -S . -B build \
#   -DCMAKE_C_COMPILER=clang \
#   -DCMAKE_CXX_COMPILER=clang++ \
#   -DCMAKE_BUILD_TYPE=Debug \
#   -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
#   -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
#   -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"

if [ -z "$CXX" ]; then
  if command -v clang++ >/dev/null 2>&1; then
    CXX=clang++
  elif command -v g++ >/dev/null 2>&1; then
    CXX=g++
  elif command -v c++ >/dev/null 2>&1; then
    CXX=c++
  else
    echo "error: no C++ compiler found (set CXX)" >&2
    exit 1
  fi
fi

if [ -z "$CC" ]; then
  if command -v clang >/dev/null 2>&1; then
    CC=clang
  elif command -v gcc >/dev/null 2>&1; then
    CC=gcc
  elif command -v cc >/dev/null 2>&1; then
    CC=cc
  else
    CC=$CXX
  fi
fi

if [ -n "$CMAKE_GENERATOR" ]; then
  GENERATOR="$CMAKE_GENERATOR"
elif command -v ninja >/dev/null 2>&1; then
  GENERATOR="Ninja"
else
  GENERATOR="Unix Makefiles"
fi

BUILD_TYPE="${BUILD_TYPE:-Debug}"
SANITIZE="${SANITIZE:--fsanitize=address,undefined -fno-omit-frame-pointer}"

echo "Configuring with $GENERATOR, CC=$CC, CXX=$CXX"

cmake -G "$GENERATOR" -S . -B "$BUILD_DIR" \
  -DCMAKE_C_COMPILER="$CC" \
  -DCMAKE_CXX_COMPILER="$CXX" \
  -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
  -DCMAKE_C_FLAGS="$SANITIZE" \
  -DCMAKE_CXX_FLAGS="$SANITIZE" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined" \
  -DLLVM_DIR="$(llvm-config --cmakedir)" \
  -DXIAOYU_COLOURS="${XIAOYU_COLOURS:-no}"

cmake --build "$BUILD_DIR"
ctest --test-dir "$BUILD_DIR" --output-on-failure -V
