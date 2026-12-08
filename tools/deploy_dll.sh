#!/usr/bin/env bash
# Installs the freshly built mod DLL (and id manifest) into the game's UE4SS mod folder
# ($GAME_DIR from .config, see 'make config').
# Uses copy-to-temp + rename so a running game keeps its mapped copy instead of having the file
# rewritten underneath it (which can crash the game under Wine).
set -euo pipefail
REPO="$(cd "$(dirname "$0")/.." && pwd)"
source "$REPO/tools/config.sh"
ap_config_require GAME_DIR
MOD_DIR="${MOD_DIR:-$GAME_DIR/Astro/Binaries/Win64/ue4ss/Mods/AstroneerArchipelago}"

install_atomic() {
    local src="$1" dst="$2"
    mkdir -p "$(dirname "$dst")"
    cp "$src" "$dst.tmp.$$"
    mv -f "$dst.tmp.$$" "$dst"
}

install_atomic "$REPO/mod/ue4ss/build-win64/AstroneerArchipelago.dll" "$MOD_DIR/dlls/main.dll"
install_atomic "$REPO/mod/ue4ss/data/id_manifest.json" "$MOD_DIR/data/id_manifest.json"
sha256sum "$REPO/mod/ue4ss/build-win64/AstroneerArchipelago.dll" "$MOD_DIR/dlls/main.dll"
if command -v pgrep >/dev/null && pgrep -f Astro-Win64-Shipping >/dev/null; then
    echo "Note: Astroneer is running; the new DLL takes effect on the next launch."
fi
