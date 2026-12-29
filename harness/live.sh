#!/usr/bin/env bash
# Sends lines to a running "remote" test, waits until they are done and shows its log since then and its last picture.
# Usage: harness/live.sh "key Right" "picture after" ... ; "stop now" ends the test.
set -euo pipefail
cd "$(dirname "$0")/.."
lines=$(printf '0 %s\n' "$@")
timeout 60 ssh -o BatchMode=yes albedo 'bash -s' <<X
cd ~/Games/larp-tv
log=tree/target/x86_64-pc-windows-msvc/release/mods/ViceHook.log
before=\$(wc -l < \$log); said=\$(wc -l < run.log)
cat >> timed.txt <<'L'
$lines
L
for i in \$(seq 50); do sleep 1; [ \$(tail -n +\$((said + 1)) run.log | grep -cE '^[0-9:]+ (picture|click|mouse|down|up|key|type|stopped)') -lt $# ] || break; done
sleep 1
tail -n +\$((said + 1)) run.log | grep -aE '^[0-9:]+ '
tail -n +\$((before + 1)) \$log | grep -a '\[tv\]' | cut -c1-230 | head -${LIVE_LINES:-60}
last=\$(ls -t shots/*.png | head -1); echo "\$last"
ffmpeg -v error -y -i \$last -vf scale=1280:-1 -q:v 3 live.jpg
X
timeout 20 scp -q -o BatchMode=yes albedo:Games/larp-tv/live.jpg build/live.jpg
