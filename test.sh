#!/usr/bin/env bash
# Every test that runs without the game: the helper (tox), the order of the channels, the spinner, the phone's icon and pages, casting, the sound feed, the ring buffers, and the tick queue under two sanitizers.
set -euo pipefail
cd "$(dirname "$0")"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
queue() { g++ -std=c++20 -O0 -g -Wall -Wextra "-fsanitize=$1" -o "$out/$1" tests/ticks_test.cpp -pthread && "$out/$1"; }
queue thread & first=$!
queue address,undefined & second=$!
(cd helper && tox run-parallel -q) & third=$!
small() { g++ -std=c++20 -O1 -Wall -Wextra -fsanitize=address,undefined -o "$out/$1" "tests/$1_test.cpp" && "$out/$1"; }
small feed & fifth=$!
small ring & sixth=$!
small spinner & fourth=$!
small icon & seventh=$!
small phone_pages & eighth=$!
small cast & ninth=$!
small band & tenth=$!
small dial
wait $first && wait $second && wait $third && wait $fourth && wait $fifth && wait $sixth && wait $seventh && wait $eighth && wait $ninth && wait $tenth
