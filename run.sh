#!/bin/sh

set -e

ROOT="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
cd "$ROOT"

run_file_tests() {
  exe="$1"
  status=0

  echo "lexer valid"
  for f in tests/lexer/valid/*.xy; do
    echo "--- $f ---"
    if ! "$exe" --lex "$f"; then
      echo "FAILED: expected success for $f"
      status=1
    fi
    echo
  done

  echo "lexer invalid"
  for f in tests/lexer/invalid/*.xy; do
    echo "--- $f ---"
    if "$exe" --lex "$f"; then
      echo "FAILED: expected lex error for $f"
      status=1
    else
      echo "(exited with error as expected)"
    fi
    echo
  done

  echo "parser valid"
  for f in tests/parser/valid/*.xy; do
    echo "--- $f ---"
    if ! "$exe" "$f"; then
      echo "FAILED: expected success for $f"
      status=1
    fi
    echo
  done

  echo "parser invalid"
  for f in tests/parser/invalid/*.xy; do
    echo "--- $f ---"
    if "$exe" "$f"; then
      echo "FAILED: expected parse error for $f"
      status=1
    else
      echo "(exited with error as expected)"
    fi
    echo
  done

  return "$status"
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

have_compiler() {
  command -v clang++ >/dev/null 2>&1 ||
    command -v g++ >/dev/null 2>&1 ||
    command -v c++ >/dev/null 2>&1
}

have_deps() {
  command -v cmake >/dev/null 2>&1 &&
    have_compiler &&
    { command -v ninja >/dev/null 2>&1 || command -v make >/dev/null 2>&1; }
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
      sudo apt-get install -y build-essential cmake ninja-build clang
    elif command -v pacman >/dev/null 2>&1; then
      sudo pacman -S --needed --noconfirm base-devel cmake ninja clang
    else
      echo "error: unknown Linux package manager." >&2
      echo "install cmake, ninja, and a C++23 compiler" >&2
      exit 1
    fi
    ;;
  Darwin)
    if command -v brew >/dev/null 2>&1; then
      brew install cmake ninja
    else
      echo "error: Homebrew not found." >&2
      exit 1
    fi
    ;;
  *)
    echo "error: unsupported OS '$os'." >&2
    echo "install cmake, ninja, and a C++23 compiler" >&2
    exit 1
    ;;
  esac
}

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

BUILD_DIR="${BUILD_DIR:-build}"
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
  -DXIAOYU_COLOURS="${XIAOYU_COLOURS:-no}"

cmake --build "$BUILD_DIR"
ctest --test-dir "$BUILD_DIR" --output-on-failure -V
