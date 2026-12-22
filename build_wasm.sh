#!/bin/sh
# Build IDS-Bolt for WebAssembly (wasm32-wasip1) with wasi-sdk 35 + noeh libc++ (-fno-exceptions).
# Requires a wasi-sdk 35 sysroot. Point WASI_SYSROOT/WASI_RESOURCE_DIR at it, or extract wasi-sdk under
# ./wasi-sdk-35.0-arm64-macos/. The C++ compiler can be any clang 23+ able to target wasm32-wasip1.
set -e
cd "$(dirname "$0")"
S="${WASI_SYSROOT:-}"
R="${WASI_RESOURCE_DIR:-}"
if [ -z "$S" ]; then
  for d in "$PWD/../wasi-sdk-35.0-arm64-macos" "$PWD/../../wasi-sdk-35.0-arm64-macos" "$HOME/wasi-sdk-35.0-arm64-macos"; do
    if [ -d "$d/share/wasi-sysroot" ]; then
      S="$d/share/wasi-sysroot"; R="$d/lib/clang/23"; break
    fi
  done
fi
if [ -z "$S" ] || [ ! -d "$S/lib/wasm32-wasip1/noeh" ]; then
  echo "wasi-sysroot not found; set WASI_SYSROOT and WASI_RESOURCE_DIR (wasi-sdk 35)" >&2
  exit 1
fi
CXX="${WASI_CXX:-/opt/homebrew/opt/llvm/bin/clang++}"
FLAGS="--target=wasm32-wasip1 --sysroot=$S -resource-dir=$R -fno-exceptions -L$S/lib/wasm32-wasip1/noeh -O3 -std=c++17 -DNDEBUG -Wall -Wextra"
echo "Building WASI CLI with $CXX"
$CXX $FLAGS -Wl,-z,stack-size=8388608 -Wl,--strip-debug -o idsbolt.wasm src/main.cpp
echo "Building WASI browser API"
$CXX $FLAGS -mexec-model=reactor -Wl,-z,stack-size=8388608 -Wl,--export=idsbolt_wasm_check -Wl,--export=idsbolt_abi_version \
  -Wl,--export=idsbolt_wasm_set_max_failures -Wl,--export=idsbolt_wasm_set_max_file_mb \
  -Wl,--export=malloc -Wl,--export=free -Wl,--export-memory -Wl,--strip-debug \
  -o idsbolt_api.wasm src/wasm_api.cpp
python3 tools/patch_wasm_paths.py idsbolt.wasm idsbolt_api.wasm
ls -lh idsbolt.wasm idsbolt_api.wasm
