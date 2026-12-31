#!/usr/bin/env bash
# Every test that runs without the game: the helper (tox), the order of the channels, the spinner, the phone's icon, pages and screens, casting, the world's TVs, the sound feed, the ring buffers, hooks beside other mods, and the tick queue under two sanitizers.
set -euo pipefail
cd "$(dirname "$0")"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
queue() { g++ -std=c++20 -O0 -g -Wall -Wextra "-fsanitize=$1" -o "$out/$1" tests/ticks_test.cpp -pthread && "$out/$1"; }
queue thread & first=$!
queue address,undefined & second=$!
(cd helper && tox run-parallel -q) & third=$!
python3 layouts/phone_app.py "$out/phone_screens.h"
small() { g++ -std=c++20 -O1 -Wall -Wextra "-I$out" -fsanitize=address,undefined -o "$out/$1" "tests/$1_test.cpp" && "$out/$1"; }
small feed & fifth=$!
small ring & sixth=$!
small spinner & fourth=$!
small icon & seventh=$!
small phone_pages & eighth=$!
small cast & ninth=$!
small band & tenth=$!
small rbf & eleventh=$!
small wild & thirteenth=$!
small screens & twelfth=$!
small chain & fourteenth=$!
small phone_edits & fifteenth=$!
small focus
small dial
wait $first && wait $second && wait $third && wait $fourth && wait $fifth && wait $sixth && wait $seventh && wait $eighth && wait $ninth && wait $tenth && wait $eleventh && wait $twelfth && wait $thirteenth && wait $fourteenth && wait $fifteenth
