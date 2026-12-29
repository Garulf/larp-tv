#!/usr/bin/env bash
# On albedo: does a list of things in the running test game at set moments, and says when. Only through the game's own X socket, never the desktop's.
# act.sh "SECONDS key|down|up|mouse|mousedown|mouseup|type|picture|cast WHAT" ... ; SECONDS (0.5 works) are waited before each. Pictures end up in shots/.
# "cast" hands the rest of the line to app_phone.py: messages split by "|".
set -u
test_dir=$HOME/Games/larp-tv
socket=$(ls "$test_dir"/x11/X[0-9]* | head -1)
[ -S "$socket" ] || { echo "no test game"; exit 1; }
export DISPLAY=unix:$socket XDG_RUNTIME_DIR=/run/user/$(id -u)
xdotool=$(command -v xdotool || ls -d /nix/store/*-xdotool-*/bin/xdotool | head -1)
say() { echo "$(date +%s.%2N) $*"; }
for line in "$@"; do
  read -r pause what rest <<< "$line"
  sleep "$pause"; say "$what $rest"
  case $what in
    key) "$xdotool" key --delay 300 "$rest" ;;
    type) "$xdotool" type --delay 80 "$rest" ;;
    down|up) "$xdotool" "key$what" "$rest" ;;
    mouse) "$xdotool" mousedown "$rest"; sleep 0.15; "$xdotool" mouseup "$rest" ;;
    mousedown|mouseup) "$xdotool" "$what" "$rest" ;;
    picture)
      GAMESCOPE_WAYLAND_DISPLAY=$(basename "$(ls -t "$XDG_RUNTIME_DIR"/gamescope-[0-9] | head -1)") timeout 8 gamescopectl screenshot "$test_dir/shots/$rest.png" > /dev/null 2>&1
      sleep 1.5; ffmpeg -v error -y -i "$test_dir/shots/$rest.png" -vf scale=960:-1 -q:v 3 "$test_dir/shots/$rest.jpg" < /dev/null ;;
    cast) IFS='|' read -ra messages <<< "$rest"; python3 "$test_dir/harness/app_phone.py" "$test_dir/app-phone.json" "${messages[@]}" ;;
  esac
done
