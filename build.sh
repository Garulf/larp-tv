#!/usr/bin/env bash
# Builds build/larp-tv.asi. With --selftest it builds build/larp-tv-selftest.asi, which drives its own menu.
# With --keylog it builds build/larp-tv-keylog.asi, which logs each key while the menu is open: for tests only.
# With --sound-probe it builds build/larp-tv-sound-probe.asi, which logs what the game does with the sound of its TV.
# With --stand it builds build/larp-tv-stand.asi, which puts the player before a TV with a remote.
# With --neighbour it builds build/larp-tv-neighbour.asi, which hooks the game's pictures before us, as the radio mod does, and leaves no place for listeners to the phone.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
name=larp-tv flags=() source=src/plugin.cpp
[ "${1:-}" != --selftest ] || { name=larp-tv-selftest; flags=(-DTV_SELFTEST); }
[ "${1:-}" != --stand ] || { name=larp-tv-stand; flags=(-Isrc); source=harness/remote/stand.cpp; }
[ "${1:-}" != --neighbour ] || { name=larp-tv-neighbour; flags=(-Isrc); source=harness/remote/neighbour.cpp; }
[ "${1:-}" != --sound-probe ] || { name=larp-tv-sound-probe; flags=(-Isrc); source=harness/remote/sound_probe.cpp; }
[ "${1:-}" != --keylog ] || { name=larp-tv-keylog; flags=(-DTV_KEYLOG); }
python3 layouts/phone_app.py build/phone_screens.h
x86_64-w64-mingw32-g++-posix -std=c++20 -O2 -shared -static -s -Wall -Wextra -Wno-unused-function -Wno-attributes -Wno-format \
  -DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0A00 "${flags[@]}" -isystem sdk -idirafter build -o "build/$name.asi" "$source" \
  sdk/ViceHook.lib -lws2_32 -lwinmm -lgdi32
x86_64-w64-mingw32-objdump -p "build/$name.asi" | grep "DLL Name"
