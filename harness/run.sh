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
trap 'systemctl --user stop larp-tv-test-record 2>/dev/null; systemctl --user stop larp-tv-test 2>/dev/null; systemctl --user stop larp-tv-test-helper 2>/dev/null; kill $recorder 2>/dev/null; pactl unload-module "$sink"' EXIT
rm -f "$test_dir/channels.txt" "$test_dir/sound.wav" "$test_dir/video.mkv"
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
# timed.txt is for the real build, which asks for no pictures. A line: <seconds after ready> picture|key|type <what>
ready=0
follow_script() {
  local at what rest
  [ -f "$test_dir/timed.txt" ] || return 1
  grep -aq "\[tv\] ready" "$mods/ViceHook.log" 2>/dev/null || return 1
  [ $ready -gt 0 ] || ready=$(date +%s)
  read -r at what rest < <(sed -n "$((taken + 1))p" "$test_dir/timed.txt")
  [ -n "$what" ] || return 0
  [ $(($(date +%s) - ready)) -ge "$at" ] || return 1
  if [ "$what" = picture ]; then take_picture "$rest.png"; else press "$what" "$rest"; fi
  taken=$((taken + 1))
  return 1
}
# Each key stays down for half the delay: a deliberate press for 150 ms, a typed letter for 40 ms like a fast typist's.
# Only to the X display gamescope made for this game, never to the desktop's.
press() {
  local pid display
  pid=$(pgrep -f "[l]arp-tv.tree.*larp\.exe run" | tail -1)
  display=$(tr '\0' '\n' < "/proc/$pid/environ" | sed -n 's/^DISPLAY=//p')
  if [ -z "$display" ] || [ "$display" = "$(systemctl --user show-environment | sed -n 's/^DISPLAY=//p')" ]; then
    say "no display of the game's own, $1 $2 not sent"; return
  fi
  DISPLAY=$display "$xdotool" "$1" --delay $([ "$1" = type ] && echo 80 || echo 300) "$2"
  say "$1 $2 to $display"
}
xdotool=$(command -v xdotool || ls -d /nix/store/*-xdotool-*/bin/xdotool | head -1)
filming=0
film() {
  [ $filming = 0 ] && [ -f "$test_dir/film" ] && grep -aq "\[tv\] ready" "$mods/ViceHook.log" 2>/dev/null || return 0
  systemd-run --user --quiet --collect --unit=larp-tv-test-record --setenv=PATH="$PATH" \
    -p StandardOutput=append:"$test_dir/run.log" -p StandardError=append:"$test_dir/run.log" \
    "$test_dir/record.sh" "$test_dir/video.mkv"
  filming=1
  say "filming"
}
sleep 15
while systemctl --user is-active -q larp-tv-test; do
  film
  if follow_script; then say "stopped: script done"; break; fi
  [ -f "$test_dir/timed.txt" ] || take_pictures
  if grep -aq "\[tv\] RESULT" "$mods/ViceHook.log" 2>/dev/null; then sleep 4; say "stopped: test finished"; break; fi
  if [ $(($(date +%s) - began)) -gt 120 ] && ! grep -aq "\[tv\] ready" "$mods/ViceHook.log" 2>/dev/null; then
    take_picture stuck.png; sleep 2; say "stopped: the plugin did not start"; break
  fi
  if systemctl --user is-active -q larp-game-session; then say "stopped: the user is playing"; break; fi
  if [ $(($(date +%s) - began)) -gt 420 ]; then say "stopped: 7 minutes passed"; break; fi
  sleep 0.5
done
systemctl --user stop larp-tv-test-record 2>/dev/null  # first, so the film is closed properly
systemctl --user stop larp-tv-test 2>/dev/null
say "over"
