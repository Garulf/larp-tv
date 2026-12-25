#!/usr/bin/env bash
# On the build machine: waits for the run on albedo to end, then brings its log, sound and pictures to build/<name>.
# Usage: harness/fetch.sh <name>
set -u
cd "$(dirname "$0")/.."
out=build/${1:?name}
remote() { timeout 25 ssh -o BatchMode=yes -o ConnectTimeout=8 albedo "$1"; }

sleep 15
until state=$(remote 'systemctl --user is-active larp-tv-queue' 2>/dev/null); [[ $state =~ ^(inactive|failed)$ ]]; do sleep 5; done
mkdir -p "$out"
remote 'cd ~/Games/larp-tv; mods=tree/target/x86_64-pc-windows-msvc/release/mods
  tac run.log | sed "/waiting for a free/q" | tac
  grep -aE "\[tv\]|crash|fault|larp-tv" $mods/ViceHook.log | grep -av "picture tv-" | cut -c1-330
  cat $mods/larp-tv.ini; echo; tail -12 helper.log
  echo "original saves, before and now:"; cat original-data.before
  find ~/Games/larp/data -type f -print0 | sort -z | xargs -0 sha256sum | sha256sum'
timeout 120 scp -q -o BatchMode=yes 'albedo:Games/larp-tv/shots/*.png' albedo:Games/larp-tv/sound.wav "$out/"
! remote 'test -f ~/Games/larp-tv/film' || timeout 180 scp -q -o BatchMode=yes albedo:Games/larp-tv/video.mkv "$out/"
cd "$out" || exit 1
ls ./*.png | xargs -P4 -I{} ffmpeg -v error -y -i {} -vf scale=960:-2 {}.jpg
ls ./*.jpg
