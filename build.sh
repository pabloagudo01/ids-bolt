#!/bin/sh
# Build IDS-Bolt (C++17, zero third-party dependencies).
set -e
cd "$(dirname "$0")"
CXX="${CXX:-}"
if [ -z "$CXX" ]; then
  for c in g++-14 g++-13 g++ clang++; do
    if command -v "$c" >/dev/null 2>&1 && echo 'int main(){return 0;}' | "$c" -std=c++17 -x c++ - -o /tmp/.idsbolt_cxx_probe 2>/dev/null; then CXX="$c"; break; fi
  done
fi
if [ -z "$CXX" ] || ! echo '#include <chrono>' | "$CXX" -std=c++17 -x c++ - -fsyntax-only 2>/dev/null; then
  if [ -x /opt/homebrew/opt/llvm/bin/clang++ ]; then
    CXX="/opt/homebrew/opt/llvm/bin/clang++ -isysroot /Library/Developer/CommandLineTools/SDKs/MacOSX15.4.sdk"
  fi
fi
echo "Building with: $CXX"
$CXX -O3 -std=c++17 -Wall -Wextra -o idsbolt src/main.cpp
echo "Built: $(pwd)/idsbolt"
