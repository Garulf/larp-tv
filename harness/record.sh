#!/usr/bin/env bash
# On albedo: films the test game's hidden screen with its sound, until stopped. Usage: record.sh <file.mkv> [--check]
# gamescope offers its picture as a PipeWire stream; the one that belongs to this test's unit is taken, no other.
set -euo pipefail
newest() { ls -d $1 2>/dev/null | grep -v -- "-\(dev\|man\|doc\|bin\)$" | sort -V | tail -1; }
gst=$(ls -d /nix/store/*-gstreamer-1.28.7-bin/bin/gst-launch-1.0 | head -1)
for package in "/nix/store/*-gstreamer-1.28.7" "/nix/store/*-gst-plugins-base-1.28.7" "/nix/store/*-gst-plugins-good-1.28.7" "/nix/store/*-pipewire-1.6.9"; do
  GST_PLUGIN_SYSTEM_PATH_1_0=${GST_PLUGIN_SYSTEM_PATH_1_0:+$GST_PLUGIN_SYSTEM_PATH_1_0:}$(newest "$package")/lib/gstreamer-1.0
done
export GST_PLUGIN_SYSTEM_PATH_1_0 GST_REGISTRY=$HOME/Games/larp-tv/gst-registry.bin
if [ "${2:-}" = --check ]; then
  for element in pipewiresrc videoconvert videoscale videorate y4menc fdsink; do
    "${gst%launch-1.0}inspect-1.0" --exists "$element" && echo "$element found" || echo "$element MISSING"
  done
  exit
fi
node=$(pw-dump | python3 -I -c '
import json, sys
items = json.load(sys.stdin)
pids = set(open(sys.argv[1]).read().split())
props = lambda item: (item.get("info") or {}).get("props") or {}
ours = {i["id"] for i in items if str(props(i).get("application.process.id", props(i).get("pipewire.sec.pid"))) in pids}
print(next(props(i)["object.serial"] for i in items
           if props(i).get("media.class") == "Video/Source" and props(i).get("client.id") in ours))
' "/sys/fs/cgroup$(systemctl --user show -p ControlGroup --value larp-tv-test)/cgroup.procs")
"$gst" -q pipewiresrc target-object="$node" do-timestamp=true ! videorate ! videoconvert ! videoscale \
  ! video/x-raw,format=I420,width=1920,height=1080,framerate=30/1 ! y4menc ! fdsink fd=1 |
  exec ffmpeg -v error -y -thread_queue_size 256 -use_wallclock_as_timestamps 1 -f yuv4mpegpipe -i - \
    -thread_queue_size 1024 -f pulse -server "unix:$HOME/Games/larp-tv/sound/native" -i larp_tv_game.monitor \
    -c:v h264_nvenc -preset p5 -cq 19 -c:a aac -b:a 160k "$1"
