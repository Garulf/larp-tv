#!/usr/bin/env bash
# On albedo: waits until no other larp session has run for a minute, then plays one test and stops it.
set -u
test_dir=$HOME/Games/larp-tv
lock=/tmp/victory-albedo.lock.d
mods=$test_dir/tree/target/x86_64-pc-windows-msvc/release/mods
say() { echo "$(date +%T) $*"; }
busy() { [ -e $lock ] || systemctl --user is-active -q larp-game-session larp-game larp-ma-radio-proof larp-ma-radio-proof-session; }

say "waiting for a free minute"
quiet=0
while [ $quiet -lt 60 ]; do
  if busy; then quiet=0; else quiet=$((quiet + 5)); fi
  sleep 5
done
[ "$(df --output=avail -m / | tail -1)" -gt 6000 ] || { say "stopped: disk low"; exit 1; }
"$test_dir/prepare.sh" || exit 1
rm -rf "$mods/ViceHook.log" "$test_dir/shots"; mkdir -p "$test_dir/shots"
sink=$(pactl load-module module-null-sink sink_name=larp_tv_game rate=48000)
trap 'systemctl --user stop larp-tv-test 2>/dev/null; systemctl --user stop larp-tv-test-helper 2>/dev/null; kill $recorder 2>/dev/null; pactl unload-module "$sink"' EXIT
rm -f "$test_dir/channels.txt" "$test_dir/sound.wav"
systemd-run --user --quiet --collect --unit=larp-tv-test-helper --setenv=PATH="$PATH" --setenv=PYTHONUNBUFFERED=1 \
  --working-directory="$test_dir/helper" -p StandardOutput=append:"$test_dir/helper.log" -p StandardError=append:"$test_dir/helper.log" \
  python3 -m larp_tv --channels "$test_dir/channels.txt"
parecord -d larp_tv_game.monitor --rate=48000 --channels=2 --file-format=wav "$test_dir/sound.wav" & recorder=$!
say "starting"
"$test_dir/play.sh"
began=$(date +%s)
export XDG_RUNTIME_DIR=/run/user/$(id -u)
taken=0
take_picture() {
  local socket
  socket=$(basename "$(ls -t "$XDG_RUNTIME_DIR"/gamescope-[0-9] | head -1)")
  GAMESCOPE_WAYLAND_DISPLAY=$socket timeout 8 gamescopectl screenshot "$test_dir/shots/$1" >/dev/null 2>&1
  say "picture $1 through $socket"
}
take_pictures() {
  local names
  mapfile -t names < <(grep -aoE "\[tv\] picture tv-[a-z0-9-]+\.png" "$mods/ViceHook.log" 2>/dev/null | cut -d" " -f3)
  while [ $taken -lt ${#names[@]} ]; do
    take_picture "${names[$taken]}"
    taken=$((taken + 1))
  done
}
# timed.txt is for the real build, which asks for no pictures: "<seconds after ready> <name>" a line.
ready=0
take_timed_pictures() {
  local at name
  [ -f "$test_dir/timed.txt" ] || return 1
  grep -aq "\[tv\] ready" "$mods/ViceHook.log" 2>/dev/null || return 1
  [ $ready -gt 0 ] || ready=$(date +%s)
  read -r at name < <(sed -n "$((taken + 1))p" "$test_dir/timed.txt")
  [ -n "$name" ] || return 0
  [ $(($(date +%s) - ready)) -lt "$at" ] || { take_picture "$name.png"; taken=$((taken + 1)); }
  return 1
}
sleep 15
while systemctl --user is-active -q larp-tv-test; do
  if take_timed_pictures; then say "stopped: pictures taken"; break; fi
  [ -f "$test_dir/timed.txt" ] || take_pictures
  if grep -aq "\[tv\] RESULT" "$mods/ViceHook.log" 2>/dev/null; then sleep 4; say "stopped: test finished"; break; fi
  if [ $(($(date +%s) - began)) -gt 120 ] && ! grep -aq "\[tv\] ready" "$mods/ViceHook.log" 2>/dev/null; then
    take_picture stuck.png; sleep 2; say "stopped: the plugin did not start"; break
  fi
  if systemctl --user is-active -q larp-game-session; then say "stopped: the user is playing"; break; fi
  if [ $(($(date +%s) - began)) -gt 420 ]; then say "stopped: 7 minutes passed"; break; fi
  sleep 0.5
done
systemctl --user stop larp-tv-test 2>/dev/null
say "over"
