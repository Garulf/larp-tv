#!/usr/bin/env bash
# On albedo: the test game's own sound server. Its one sink leads nowhere and it knows no device, so nothing can reach the desktop.
# sound.sh start | stop | leaks    "leaks" succeeds, and names them, when a stream of the test game is on the desktop's server after all.
set -u
dir=$HOME/Games/larp-tv/sound unit=larp-tv-test-sound
export XDG_RUNTIME_DIR=/run/user/$(id -u)
case ${1:-} in
  start)
    systemctl --user stop $unit 2>/dev/null
    mkdir -p "$dir"/{run,state,config}; chmod 700 "$dir"; rm -f "$dir/native"
    # Without the session bus: only one server at a time gets its name there, and another test's may be running.
    systemd-run --user --quiet --collect --unit=$unit --setenv=PULSE_RUNTIME_PATH="$dir/run" --setenv=PULSE_STATE_PATH="$dir/state" \
      --setenv=PULSE_CONFIG_PATH="$dir/config" --setenv=DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent \
      "$(command -v pulseaudio)" -n --daemonize=no --use-pid-file=no --exit-idle-time=-1 --disallow-exit \
      -L "module-native-protocol-unix socket=$dir/native auth-anonymous=1" -L "module-null-sink sink_name=larp_tv_game rate=48000" || exit 1
    for _ in $(seq 50); do PULSE_SERVER=unix:$dir/native pactl list short sinks 2>/dev/null | grep -q larp_tv_game && exit 0; sleep 0.1; done
    exit 1 ;;
  stop) systemctl --user stop $unit 2>/dev/null; exit 0 ;;
  leaks)
    pw-dump | python3 -I -c '
import json, sys
objects = json.load(sys.stdin)
props = lambda o: (o.get("info") or {}).get("props") or {}
clients = {o["id"]: props(o) for o in objects if o["type"].endswith("Client")}
found = False
for o in objects:
    p = props(o)
    if p.get("media.class") != "Stream/Output/Audio": continue
    client = clients.get(p.get("client.id"), {})
    for pid in {str(d.get(k)) for d in (p, client) for k in ("application.process.id", "pipewire.sec.pid") if d.get(k)}:
        try: group = open(f"/proc/{int(pid)}/cgroup").read()
        except (OSError, ValueError): continue
        if "larp-tv-test" in group:
            print("on the desktop:", p.get("application.name"), p.get("node.name"), "process", pid); found = True
sys.exit(0 if found else 1)' ;;
  *) echo "sound.sh start | stop | leaks"; exit 2 ;;
esac
