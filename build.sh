#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
x86_64-w64-mingw32-g++ -std=c++20 -O2 -shared -static -s -Wall -Wextra -Wno-unused-function -Wno-attributes -Wno-format \
  -DNOMINMAX -DWIN32_LEAN_AND_MEAN -isystem sdk -o build/larp-tv.asi src/plugin.cpp sdk/ViceHook.lib
x86_64-w64-mingw32-objdump -p build/larp-tv.asi | grep "DLL Name"
