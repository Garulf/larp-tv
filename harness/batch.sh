#!/usr/bin/env bash
# Sends a whole list of lines to a running "remote" test at once and fetches the pictures it takes into build/.
# Usage: harness/batch.sh "0 key Up" "3 key Down" "1 picture list" ... ; each line starts with the seconds to wait before it.
set -euo pipefail
cd "$(dirname "$0")/.."
lines=$(printf '%s\n' "$@")
! grep -qvE '^[0-9]+ ' <<< "$lines" || { echo "each line starts with whole seconds"; exit 1; }
names=$(sed -n 's/^[0-9]* picture //p' <<< "$lines")
timeout 110 ssh -o BatchMode=yes albedo 'bash -s' <<X
cd ~/Games/larp-tv
at=\$(( \$(date +%s) - \$(stat -L -c %W video.mkv) + 2 )); said=\$(wc -l < run.log)
awk -v at=\$at '{ at += \$1; \$1 = at; print }' <<'L' > batch.txt
$lines
L
cat batch.txt >> timed.txt
for i in \$(seq 100); do sleep 1; [ \$(tail -n +\$((said + 1)) run.log | grep -cE '^[0-9:]+ (picture|click|mouse|down|up|key|type|stopped)') -lt $# ] || break; done
sleep 1
rm -rf batch; mkdir batch
for n in $(echo $names); do ffmpeg -v error -y -i shots/\$n.png -q:v 2 batch/\$n.jpg < /dev/null & done; wait
tail -n +\$((said + 1)) run.log | grep -aE '^[0-9:]+ '
X
timeout 30 scp -q -o BatchMode=yes 'albedo:Games/larp-tv/batch/*.jpg' build/
