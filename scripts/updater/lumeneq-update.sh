#!/bin/bash
# Lumen EQ auto-updater.
# Runs in the background (LaunchAgent: at login and every 6 hours). Checks the
# latest GitHub release and, if its version differs from the installed one,
# swaps in the new AU + VST3 for this user. The DAW picks the new version up
# the next time it starts.
set -euo pipefail

REPO="${LUMENEQ_REPO:-kevinoneill571-ux/LumenEQ}"
BASE="${LUMENEQ_BASE_URL:-https://github.com/$REPO/releases/latest/download}"
PLUGINS="${LUMENEQ_PLUGIN_DIR:-$HOME/Library/Audio/Plug-Ins}"
AU="$PLUGINS/Components/Lumen EQ.component"
VST3="$PLUGINS/VST3/Lumen EQ.vst3"

log() { echo "$(date '+%Y-%m-%d %H:%M:%S') $*"; }

installed=""
if [ -f "$AU/Contents/Info.plist" ]; then
  installed=$(/usr/bin/plutil -extract CFBundleShortVersionString raw "$AU/Contents/Info.plist" 2>/dev/null || true)
fi

latest=$(/usr/bin/curl -fsSL --max-time 30 "$BASE/version.txt" 2>/dev/null | tr -d '[:space:]' || true)
if ! [[ "$latest" =~ ^[0-9]+(\.[0-9]+){1,3}$ ]]; then
  log "could not read latest version (offline?)"; exit 0
fi
if [ "$latest" = "$installed" ]; then
  log "up to date ($installed)"; exit 0
fi

log "updating ${installed:-none} -> $latest"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

/usr/bin/curl -fsSL --max-time 300 -o "$tmp/LumenEQ-mac.zip" "$BASE/LumenEQ-mac.zip"
/usr/bin/curl -fsSL --max-time 30  -o "$tmp/LumenEQ-mac.zip.sha256" "$BASE/LumenEQ-mac.zip.sha256"
want=$(awk '{print $1}' "$tmp/LumenEQ-mac.zip.sha256")
got=$(/usr/bin/shasum -a 256 "$tmp/LumenEQ-mac.zip" | awk '{print $1}')
if [ "$want" != "$got" ]; then log "checksum mismatch, skipping"; exit 1; fi

/usr/bin/ditto -x -k "$tmp/LumenEQ-mac.zip" "$tmp/x"
new_au="$tmp/x/Lumen EQ.component"
new_vst="$tmp/x/Lumen EQ.vst3"
[ -d "$new_au" ] && [ -d "$new_vst" ] || { log "download missing plug-ins"; exit 1; }
got_ver=$(/usr/bin/plutil -extract CFBundleShortVersionString raw "$new_au/Contents/Info.plist")
[ "$got_ver" = "$latest" ] || { log "version mismatch in download ($got_ver)"; exit 1; }

# Swap each bundle in place: copy next to it, then rename over. A DAW that has
# the old one loaded keeps running it until it restarts.
swap() {
  local src="$1" dst="$2"
  mkdir -p "$(dirname "$dst")"
  rm -rf "$dst.updating" "$dst.old"
  /usr/bin/ditto "$src" "$dst.updating"
  /usr/bin/xattr -cr "$dst.updating" 2>/dev/null || true
  [ -e "$dst" ] && mv "$dst" "$dst.old"
  mv "$dst.updating" "$dst"
  rm -rf "$dst.old"
}
swap "$new_au"  "$AU"
swap "$new_vst" "$VST3"

killall -9 AudioComponentRegistrar >/dev/null 2>&1 || true
[ -n "${LUMENEQ_NO_NOTIFY:-}" ] || /usr/bin/osascript -e "display notification \"Lumen EQ $latest installed. Restart your DAW to use it.\" with title \"Lumen EQ updated\"" >/dev/null 2>&1 || true
log "installed $latest"
