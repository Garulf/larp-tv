#!/usr/bin/env bash
# Joins pictures of the running or last test in rows of three. Usage: harness/sheet.sh <name>... ; writes build/sheet.jpg.
set -euo pipefail
cd "$(dirname "$0")/.."
ssh -o BatchMode=yes albedo bash -s "$@" <<'X'
cd ~/Games/larp-tv/shots
inputs=() rows="" n=0
for name in "$@"; do
  ffmpeg -nostdin -v error -y -i "$name.png" -vf scale=640:-1 -q:v 3 "small-$name.jpg" &
  inputs+=(-i "small-$name.jpg")
done
wait
ffmpeg -nostdin -v error -y "${inputs[@]}" -filter_complex "$(for i in $(seq 0 $(($# - 1))); do printf '[%d]' "$i"; done)xstack=inputs=$#:fill=black:layout=$(for i in $(seq 0 $(($# - 1))); do printf '%s%d_%d' "$([ "$i" = 0 ] || echo '|')" $((i % 3 * 640)) $((i / 3 * 360)); done)" -frames:v 1 -update 1 -q:v 3 ../sheet.jpg
X
scp -q -o BatchMode=yes albedo:Games/larp-tv/sheet.jpg build/sheet.jpg
