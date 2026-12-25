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
rm -f "$mods"/ViceHook.log "$mods"/tv-*.png
sink=$(pactl load-module module-null-sink sink_name=larp_tv_game rate=48000)
trap 'systemctl --user stop larp-tv-test 2>/dev/null; pactl unload-module "$sink"' EXIT
say "starting"
"$test_dir/play.sh"
began=$(date +%s)
sleep 15
while systemctl --user is-active -q larp-tv-test; do
  if grep -aq "\[tv\] RESULT" "$mods/ViceHook.log" 2>/dev/null; then sleep 4; say "stopped: test finished"; break; fi
  if systemctl --user is-active -q larp-game-session; then say "stopped: the user is playing"; break; fi
  if [ $(($(date +%s) - began)) -gt 420 ]; then say "stopped: 7 minutes passed"; break; fi
  sleep 2
done
systemctl --user stop larp-tv-test 2>/dev/null
say "over"
