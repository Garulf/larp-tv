#!/usr/bin/env bash
# Every test that runs without the game: the helper (tox) and the tick queue, under two sanitizers.
set -euo pipefail
cd "$(dirname "$0")"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
queue() { g++ -std=c++20 -O0 -g -Wall -Wextra "-fsanitize=$1" -o "$out/$1" tests/ticks_test.cpp -pthread && "$out/$1"; }
queue thread & first=$!
queue address,undefined & second=$!
(cd helper && tox run-parallel -q) & third=$!
wait $first && wait $second && wait $third
