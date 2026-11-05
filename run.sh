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

MIN_LLVM=18

# root in a container usually has no sudo
if [ "$(id -u)" -eq 0 ]; then
  SUDO=
else
  SUDO=sudo
fi

# ubuntu keeps every llvm under /usr/lib/llvm-N, put the newest usable one
# first on PATH so llvm-config, clang and lli all agree
use_versioned_llvm() {
  for dir in $(ls -d /usr/lib/llvm-*/bin 2>/dev/null | sort -V -r); do
    version="${dir#/usr/lib/llvm-}"
    version="${version%/bin}"
    if [ "$version" -ge "$MIN_LLVM" ] 2>/dev/null &&
      [ -x "$dir/llvm-config" ]; then
      PATH="$dir:$PATH"
      export PATH
      return 0
    fi
  done
}

have_llvm() {
  command -v llvm-config >/dev/null 2>&1 &&
    [ "$(llvm-config --version | cut -d. -f1)" -ge "$MIN_LLVM" ]
}

# the code needs <format>, i.e. libstdc++ 13 or newer
cxx_works() {
  printf '#include <format>\nint main() { return std::format("{}", 1).size() - 1; }\n' |
    "$1" -std=c++23 -x c++ - -o /dev/null >/dev/null 2>&1
}

pick_cxx() {
  if [ -n "$CXX" ]; then
    echo "$CXX"
    return 0
  fi
  for candidate in clang++ g++ g++-14 g++-13 c++; do
    if command -v "$candidate" >/dev/null 2>&1 && cxx_works "$candidate"; then
      echo "$candidate"
      return 0
    fi
  done
}

have_compiler() {
  [ -n "$(pick_cxx)" ]
}

have_riscv_tools() {
  [ -n "$(find_qemu)" ] &&
    command -v riscv64-linux-gnu-gcc >/dev/null 2>&1
}

have_deps() {
  command -v cmake >/dev/null 2>&1 &&
    have_llvm &&
    have_compiler &&
    { command -v ninja >/dev/null 2>&1 || command -v make >/dev/null 2>&1; } &&
    { [ "$(uname -s)" != Linux ] || have_riscv_tools; }
}

# ubuntu 24.04 ships llvm 18, 22.04 needs apt.llvm.org for llvm and the
# toolchain ppa for a libstdc++ with <format>. same for wsl
install_apt() {
  export DEBIAN_FRONTEND=noninteractive
  $SUDO apt-get update
  $SUDO apt-get install -y build-essential cmake ninja-build git \
    ca-certificates wget gnupg gcc-riscv64-linux-gnu qemu-user

  llvm_version="$(apt-cache policy llvm-dev 2>/dev/null |
    awk '/Candidate:/ { print $2 }' | sed -E 's/^[0-9]+://; s/[^0-9].*//')"
  if [ "${llvm_version:-0}" -ge "$MIN_LLVM" ]; then
    $SUDO apt-get install -y clang llvm llvm-dev
  else
    codename="$(. /etc/os-release && echo "$VERSION_CODENAME")"
    wget -qO- https://apt.llvm.org/llvm-snapshot.gpg.key |
      $SUDO tee /etc/apt/trusted.gpg.d/apt.llvm.org.asc >/dev/null
    echo "deb http://apt.llvm.org/$codename/ llvm-toolchain-$codename-$MIN_LLVM main" |
      $SUDO tee /etc/apt/sources.list.d/llvm-$MIN_LLVM.list >/dev/null
    $SUDO apt-get update
    $SUDO apt-get install -y clang-$MIN_LLVM llvm-$MIN_LLVM \
      llvm-$MIN_LLVM-dev libclang-rt-$MIN_LLVM-dev
  fi
  use_versioned_llvm

  if ! have_compiler; then
    $SUDO apt-get install -y software-properties-common
    $SUDO add-apt-repository -y ppa:ubuntu-toolchain-r/test
    $SUDO apt-get update
    $SUDO apt-get install -y g++-13
  fi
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
      install_apt
    elif command -v pacman >/dev/null 2>&1; then
      $SUDO pacman -S --needed --noconfirm base-devel cmake ninja clang llvm \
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

  if ! have_deps; then
    echo "error: still missing LLVM $MIN_LLVM+ or a C++ compiler with <format>" >&2
    exit 1
  fi
}

use_homebrew_llvm
use_versioned_llvm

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

CXX="$(pick_cxx)"
if [ -z "$CXX" ]; then
  echo "error: no C++ compiler with <format> found (set CXX)" >&2
  exit 1
fi

# matching C compiler: clang++ -> clang, g++-13 -> gcc-13
if [ -z "$CC" ]; then
  case "$CXX" in
  *clang++*) CC="$(echo "$CXX" | sed 's/clang++/clang/')" ;;
  *g++*) CC="$(echo "$CXX" | sed 's/g++/gcc/')" ;;
  *) CC=cc ;;
  esac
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
  -DCMAKE_EXE_LINKER_FLAGS="$SANITIZE" \
  -DLLVM_DIR="$(llvm-config --cmakedir)" \
  -DXIAOYU_COLOURS="${XIAOYU_COLOURS:-no}"

cmake --build "$BUILD_DIR"
ctest --test-dir "$BUILD_DIR" --output-on-failure -V
