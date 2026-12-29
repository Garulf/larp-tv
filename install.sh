#!/usr/bin/env bash
# Puts the mod beside larp.exe and runs its helper as a user service. Usage: install.sh <folder with larp.exe>
# Uninstall: install.sh --remove <folder with larp.exe>. The channel list and larp-tv.ini stay.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
app=${XDG_DATA_HOME:-$HOME/.local/share}/larp-tv
unit=${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user/larp-tv.service
remove=false
[ "${1:-}" != --remove ] || { remove=true; shift; }
mods=${1:?folder with larp.exe}/mods

if $remove; then
  systemctl --user disable --now larp-tv.service 2>/dev/null || true
  rm -f "$unit" "$mods/larp-tv.asi"
  rm -rf "$app"
  systemctl --user daemon-reload
  echo "removed"
  exit 0
fi

[ -f "$mods/ViceHook.dll" ] || { echo "ViceHook is not installed: no $mods/ViceHook.dll" >&2; exit 1; }
for tool in python3 yt-dlp ffmpeg; do
  command -v "$tool" >/dev/null || { echo "$tool is missing" >&2; exit 1; }
done
mkdir -p "$app/larp_tv" "$(dirname "$unit")"
cp "$here"/helper/larp_tv/*.py "$app/larp_tv/"
cp "$here/build/larp-tv.asi" "$mods/larp-tv.asi"
cat > "$unit" <<UNIT
[Unit]
Description=YouTube and Plex channels for the TVs in the game

[Service]
WorkingDirectory=$app
Environment=PATH=$PATH
ExecStart=$(command -v python3) -m larp_tv
Restart=on-failure
Nice=5

[Install]
WantedBy=default.target
UNIT
systemctl --user daemon-reload
systemctl --user enable --quiet larp-tv.service
systemctl --user restart larp-tv.service
echo "installed; channels are in ${XDG_CONFIG_HOME:-$HOME/.config}/larp-tv/channels.txt"
