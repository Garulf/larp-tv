#!/usr/bin/env bash
# On albedo, after each run however it ended: stops what belongs to it. play.sh gives the lock back when its game is gone.
systemctl --user stop larp-tv-test-record larp-tv-test larp-tv-test-helper larp-tv-test-sound 2>/dev/null
for _ in $(seq 20); do systemctl --user is-active -q larp-tv-test-session || exit 0; sleep 0.5; done
systemctl --user stop larp-tv-test-session
