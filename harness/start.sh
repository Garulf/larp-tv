#!/usr/bin/env bash
# On the build machine: copies everything to albedo and starts run.sh there when nobody uses the game.
# Usage: harness/start.sh [real|keylog|remote]. "real" tests the build players get, with the key presses and the saved TV in
# harness/real. "keylog" is the same with every key in the log, and the presses in harness/real/keys.txt.
# "remote" puts the player before the TV of chapter 3's apartment, for the game's own remote, and takes its lines from
# harness/live.sh until told to stop. A second word names another build to play with, such as larp-tv-sound-probe. A third word,
# "pattern", plays signals that can be measured (harness/pattern.py) in place of YouTube. Any other third word is a channel
# list to play, which may hold Plex channels: the player's own plex.txt is used for those.
# BESIDE="larp-phone.asi loose/some-mod" plays with those files and folders of the player's own mods folder too.
# EXTRA="build/larp-tv-neighbour.asi some/ViceHook.dll" puts files of yours into the test's mods folder, over those of the player.
# SETTINGS="wild=0" adds lines to larp-tv.ini. AFTER="UNIT=INVOCATION ..." queues behind those runs.
# COPY_ONLY=1 copies and starts nothing, for a unit that already waits in line.
# Without a word it is the self-test. Every run is filmed to video.mkv.
set -euo pipefail
cd "$(dirname "$0")/.."
copy=$(mktemp -d)
trap 'rm -rf "$copy"' EXIT
[ -z "${BESIDE:-}" ] || printf '%s\n' $BESIDE > "$copy/beside"
[ -z "${EXTRA:-}" ] || { mkdir "$copy/extra" && cp $EXTRA "$copy/extra/"; }
cp -r harness/{run.sh,prepare.sh,record.sh,sound.sh,release.sh,input.txt} "$copy/"
printf "%s\n" ${SETTINGS:-} > "$copy/larp-tv.ini"
if [ "${1:-}" = real ]; then
  cp build/larp-tv.asi "$copy/larp-tv.asi"
  cp harness/real/{larp-tv.ini,timed.txt} "$copy/"
elif [ "${1:-}" = remote ]; then
  cp "build/${2:-larp-tv}.asi" "$copy/larp-tv.asi"
  cp build/larp-tv-stand.asi "$copy/stand.asi"
  cp harness/remote/timed.txt "$copy/"
  case ${3:-} in
    "") ;;
    pattern) cp harness/pattern.py "$copy/" ;;
    *) cp "$3" "$copy/channel-list.txt" ;;
  esac
  touch "$copy/live"
elif [ "${1:-}" = keylog ]; then
  cp build/larp-tv-keylog.asi "$copy/larp-tv.asi"
  cp harness/real/larp-tv.ini "$copy/"
  cp harness/real/keys.txt "$copy/timed.txt"
else
  cp build/larp-tv-selftest.asi "$copy/larp-tv.asi"
fi
touch "$copy/film"
mkdir "$copy/helper" && cp -r helper/larp_tv "$copy/helper/"
mkdir "$copy/harness" && cp harness/{act.sh,app_phone.py} "$copy/harness/"
timeout 20 ssh -o BatchMode=yes albedo '! systemctl --user is-active -q larp-tv-queue && cd ~/Games/larp-tv && rm -rf helper larp-tv.ini timed.txt film live stand.asi pattern.py channel-list.txt beside extra'
timeout 60 scp -qr -o BatchMode=yes "$copy/." albedo:Games/larp-tv/
[ -z "${COPY_ONLY:-}" ] || { echo copied; exit 0; }
timeout 20 ssh -o BatchMode=yes albedo 'bash -s' -- ${AFTER:-} <<'X'
if [ $# = 0 ] && [ -e /tmp/victory-albedo.lock.d ]; then
  echo "busy, not started"; exit 1
fi
log=$HOME/Games/larp-tv/run.log
systemd-run --user --quiet --collect --unit=larp-tv-queue -p StandardOutput=append:$log -p StandardError=append:$log --setenv=PATH="$PATH" \
  -p RuntimeMaxSec=3h -p "ExecStopPost=$HOME/Games/larp-tv/release.sh" ~/Games/larp-tv/run.sh "$@"
echo queued
X
