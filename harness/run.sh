#!/usr/bin/env bash
# On albedo: waits for the runs ahead of it and for the lock, then plays one test and stops it. Gives way to the player.
set -u
test_dir=$HOME/Games/larp-tv
lock=/tmp/victory-albedo.lock.d
mods=$test_dir/tree/target/x86_64-pc-windows-msvc/release/mods
say() { echo "$(date +%T) $*"; }
user_plays() { systemctl --user is-active -q larp-game-session || systemctl --user is-active -q larp-game || [ -n "$(systemctl --user list-units --plain --no-legend --state=active 'app-steam-app*')" ] || pgrep -f '[S]teamLaunch AppId=' >/dev/null; }
faults() { journalctl -k -b --no-pager | grep -c "NVRM: Xid"; }
recorder=
film=/data/larp-tv/video.mkv
most_memory=15000  # MB of the card

# The runs ahead of this one: UNIT=INVOCATION.
for run in "$@"; do
  unit=${run%%=*} id=${run#*=}
  say "waiting for $unit"
  while systemctl --user is-active -q "$unit" && [ "$(systemctl --user show "$unit" -p InvocationID --value)" = "$id" ]; do sleep 3; done
done
timeout 10 nvidia-smi >/dev/null || { say "stopped: the graphics driver does not answer"; exit 1; }
[ "$(df --output=avail -m / | tail -1)" -gt 6000 ] || { say "stopped: disk low"; exit 1; }
"$test_dir/prepare.sh" || exit 1
rm -rf "$mods/ViceHook.log" "$test_dir/shots"; mkdir -p "$test_dir/shots"
trap 'systemctl --user stop larp-tv-test-record 2>/dev/null; systemctl --user stop larp-tv-test 2>/dev/null; systemctl --user stop larp-tv-test-helper 2>/dev/null; kill $recorder 2>/dev/null; "$test_dir/sound.sh" stop' EXIT
"$test_dir/sound.sh" start || { say "stopped: no sound server of its own"; exit 1; }
rm -f "$test_dir/channels.txt" /data/larp-tv/sound.wav "$film"
ln -sfn "$film" "$test_dir/video.mkv"; ln -sfn /data/larp-tv/sound.wav "$test_dir/sound.wav"
[ ! -f "$test_dir/channel-list.txt" ] || cp "$test_dir/channel-list.txt" "$test_dir/channels.txt"
ln -sfn "$HOME/.config/larp-tv/plex.txt" "$test_dir/plex.txt"
systemd-run --user --quiet --collect --unit=larp-tv-test-helper --setenv=PATH="$PATH" --setenv=PYTHONUNBUFFERED=1 \
  --working-directory="$test_dir/helper" -p StandardOutput=append:"$test_dir/helper.log" -p StandardError=append:"$test_dir/helper.log" \
  python3 $([ -f "$test_dir/pattern.py" ] && echo "$test_dir/pattern.py" || echo "-m larp_tv") --port 47611 --channels "$test_dir/channels.txt" --tv-name "Vice City TV (demo)" --cast-icon 47720 --verbose
until systemctl --user is-active -q larp-tv-test; do  # another run may take the lock first: then wait again
  say "waiting until the game is free"
  while [ -e $lock ] || [ -e /tmp/larp-perf-quiet ] || user_plays; do sleep 3; done
  say "starting"
  "$test_dir/play.sh"
  sleep 15
done
PULSE_SERVER=unix:$test_dir/sound/native parecord -d larp_tv_game.monitor --rate=48000 --channels=2 --file-format=wav /data/larp-tv/sound.wav & recorder=$!
began=$(date +%s) checked=0 high=0 faults_before=$(faults)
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
# timed.txt is for the real build, which asks for no pictures. A line: <seconds after ready> picture|key|down|up|mouse|mousedown|mouseup|type <what>
# With a file named live, the end of timed.txt is not the end: lines appended to it are done as they come, until "0 stop now".
ready=0
follow_script() {
  local at what rest
  [ -f "$test_dir/timed.txt" ] || return 1
  grep -aq "\[tv\] ready" "$mods/ViceHook.log" 2>/dev/null || return 1
  [ $ready -gt 0 ] || ready=$(date +%s)
  read -r at what rest < <(sed -n "$((taken + 1))p" "$test_dir/timed.txt")
  [ -n "$what" ] || { [ -f "$test_dir/live" ] && return 1; return 0; }
  [ "$what" != stop ] || return 0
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
  export DISPLAY=$display
  case $1 in
    down|up) "$xdotool" "key$1" "$2"; say "$1 $2 on $display"; return ;;
    mouse) "$xdotool" mousedown "$2"; sleep 0.15; "$xdotool" mouseup "$2"; say "click $2 on $display"; return ;;
    mousedown|mouseup) "$xdotool" "$1" "$2"; say "$1 $2 on $display"; return ;;
  esac
  "$xdotool" "$1" --delay $([ "$1" = type ] && echo 80 || echo 300) "$2"
  say "$1 $2 to $display"
}
xdotool=$(command -v xdotool || ls -d /nix/store/*-xdotool-*/bin/xdotool | head -1)
filming=0
film() {
  [ $filming = 0 ] && [ -f "$test_dir/film" ] && grep -aq "\[tv\] ready" "$mods/ViceHook.log" 2>/dev/null || return 0
  systemd-run --user --quiet --collect --unit=larp-tv-test-record --setenv=PATH="$PATH" \
    -p StandardOutput=append:"$test_dir/run.log" -p StandardError=append:"$test_dir/run.log" \
    "$test_dir/record.sh" "$film"
  filming=1
  say "filming"
}
limit=420 patience=120
[ ! -f "$test_dir/live" ] || limit=${LIMIT:-1440} patience=900  # the first start of a new larp build makes its shaders first
while systemctl --user is-active -q larp-tv-test; do
  film
  if follow_script; then say "stopped: script done"; break; fi
  [ -f "$test_dir/timed.txt" ] || take_pictures
  if grep -aq "\[tv\] RESULT" "$mods/ViceHook.log" 2>/dev/null; then sleep 4; say "stopped: test finished"; break; fi
  if [ $(($(date +%s) - began)) -gt $patience ] && ! grep -aq "\[tv\] ready" "$mods/ViceHook.log" 2>/dev/null; then
    take_picture stuck.png; sleep 2; say "stopped: the plugin did not start"; break
  fi
  if user_plays; then say "stopped: the user is playing"; break; fi
  if [ $(($(date +%s) - checked)) -ge 10 ]; then
    checked=$(date +%s)
    used=$(timeout 10 nvidia-smi --query-gpu=memory.used --format=csv,noheader,nounits) || { say "stopped: the graphics driver does not answer"; break; }
    if [ "$used" -gt $most_memory ]; then high=$((high + 1)); say "card memory $used MB"; else high=0; fi
    [ $high -lt 2 ] || { say "stopped: card memory near its budget"; break; }
    [ "$(faults)" -le "$faults_before" ] || { say "stopped: a fault on the card"; break; }
    if "$test_dir/sound.sh" leaks; then say "stopped: its sound reached the desktop"; break; fi
  fi
  if [ $(($(date +%s) - began)) -gt $limit ]; then say "stopped: $limit seconds passed"; break; fi
  sleep 0.5
done
systemctl --user stop larp-tv-test-record 2>/dev/null  # first, so the film is closed properly
systemctl --user stop larp-tv-test 2>/dev/null
say "over"
