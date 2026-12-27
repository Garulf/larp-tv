#!/usr/bin/env bash
# On albedo: a larp tree, saves copy and mods folder of this test's own, and a launcher made from play.sh.
set -euo pipefail
test_dir=$HOME/Games/larp-tv
release=target/x86_64-pc-windows-msvc/release
mkdir -p "$test_dir/logs" "$test_dir/tree/$release/mods"
rm -rf "$HOME/Games/larp-tv/data"  # the copy the last run played on
cp -a "$HOME/Games/larp/data" "$test_dir/data"
for file in larp.exe d3dcompiler_47.dll controls.ini mods/ViceHook.dll; do
  cp --update --preserve=timestamps "$HOME/projects/larp-main/$release/$file" "$test_dir/tree/$release/$file"
done
cp "$test_dir/larp-tv.asi" "$test_dir/tree/$release/mods/larp-tv.asi"
rm -f "$test_dir/tree/$release/mods/"{larp-tv.ini,stand.asi,larp-phone.asi}  # nothing left from the last run
[ ! -f "$test_dir/beside" ] || while read -r mod; do cp "$HOME/projects/larp-main/$release/mods/$mod" "$test_dir/tree/$release/mods/"; done < "$test_dir/beside"
[ ! -f "$test_dir/stand.asi" ] || cp "$test_dir/stand.asi" "$test_dir/tree/$release/mods/"
# The helper the player installed keeps the usual port.
{ echo "port = 47611"; [ ! -f "$test_dir/larp-tv.ini" ] || cat "$test_dir/larp-tv.ini"; } > "$test_dir/tree/$release/mods/larp-tv.ini"
ln -sfn "$HOME/projects/larp-main/target/shader-replace" "$test_dir/tree/target/shader-replace"
python3 -I - "$HOME/Games/larp/play.sh" "$test_dir/play.sh" <<'PY'
import sys
source, target = sys.argv[1:]
text = open(source).read()
start = '"$(command -v gamemoderun)" "$(command -v nvidia-offload)"'
screen = "gamescope --backend headless -W 2560 -H 1440 -w 2560 -h 1440 --"
changes = [
    ("tree=${LARP_TREE:-$HOME/projects/larp-main}", "tree=$HOME/Games/larp-tv/tree"),
    ("unit=larp-game\n", "unit=larp-tv-test\n"),
    ("--setenv=LARP_NO_MODS=0", '--setenv=PULSE_SINK=larp_tv_game --setenv=LARP_NO_MODS=0 '
     '--setenv=LARP_INPUT_SCRIPT="$(win "$HOME/Games/larp-tv/input.txt")"'),
    ('LARP_DATA_DIR="Z:$home/data"', 'LARP_DATA_DIR="Z:$HOME/Games/larp-tv/data"'),
    ("log=$home/logs/$stamp", "log=$HOME/Games/larp-tv/logs/$stamp"),
    ('ls -1t "$home"/logs/*-larp.log', 'ls -1t "$HOME"/Games/larp-tv/logs/*-larp.log'),
    ('if [ -n "$app_id" ]; then', "if false; then"),
    (start, f'"$(command -v nvidia-offload)" {screen} {start}'),
]
for old, new in changes:
    if text.count(old) != 1:
        sys.exit(f"play.sh changed: expected one {old.strip()!r}, found {text.count(old)}")
    text = text.replace(old, new)
open(target, "w").write(text)
PY
chmod +x "$test_dir/play.sh"
