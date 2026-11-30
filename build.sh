#!/usr/bin/env bash
# Build the Windows x64 DLL on Linux with MinGW-w64.
set -euo pipefail
cd -- "$(dirname -- "$0")"
mkdir -p build
"${CXX:-x86_64-w64-mingw32-g++}" -std=c++17 -O2 -Wall -Wextra -Wno-unused-function -static -shared \
    -o build/efficientlogistics_tesmio.dll src/efficientlogistics.cpp -luser32 -lshlwapi
cp src/efficientlogistics.ini build/efficientlogistics_tesmio.ini
