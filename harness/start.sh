#!/usr/bin/env bash
# On the build machine: starts run.sh on albedo when nobody uses the game there.
timeout 20 ssh -o BatchMode=yes albedo 'bash -s' <<'X'
if [ -e /tmp/victory-albedo.lock.d ] || systemctl --user is-active -q larp-ma-radio-proof || systemctl --user is-active -q larp-game-session || pgrep -f "[l]arp\.exe run" >/dev/null; then
  echo "busy, not started"; exit 1
fi
log=$HOME/Games/larp-tv/run.log
systemd-run --user --quiet --collect --unit=larp-tv-queue -p StandardOutput=append:$log -p StandardError=append:$log --setenv=PATH="$PATH" ~/Games/larp-tv/run.sh
echo queued
X
