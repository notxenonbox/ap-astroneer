#!/usr/bin/env bash
# Builds the release zip (Windows and Linux/Proton) into dist/release/. Paths come from .config
# ('make config'); run through 'make release', which builds the DLL and apworld first.
#
# The zip contains:
#   game/Astro/Binaries/Win64/dwmapi.dll + ue4ss/   UE4SS v4.0.0 (the ABI our DLL is built against)
#                                                   with only the AstroneerArchipelago C++ mod enabled
#   paks/000-AstroneerArchipelago_P.pak             cooked assets (connection panel, AP logo, mod actor)
#   archipelago/astroneer.apworld + Astroneer.yaml  for the host
#   README.md, LICENSE, THIRD_PARTY_NOTICES.md      install notes (both platforms) and licenses
#
# UE4SS itself is taken from a working local install (UE4SS_BIN_DIR) and must be the v4.0.0 release.
# The cooked assets come from the ModdingKit's cook output ('make assets').
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
source "$REPO/tools/config.sh"
ap_config_require UE4SS_BIN_DIR MODDINGKIT_DIR UE_ROOT
UE4SS_SOURCE="$UE4SS_BIN_DIR"
COOKED_DIR="$MODDINGKIT_DIR/Saved/Cooked/$AP_COOK_PLATFORM"
OUT="$REPO/dist/release"
VERSION="$("$PYTHON" -c "import json;print(json.load(open('$REPO/mod/metadata.json'))['version'])")"
TAG="${TAG:-alpha}"

echo "==> Checks"
grep -a -q "UE4SS - v4.0.0" "$UE4SS_SOURCE/ue4ss/UE4SS.log" 2>/dev/null \
    || { echo "UE4SS at $UE4SS_SOURCE is not v4.0.0 (or has never run); refusing to bundle it." >&2; exit 1; }
"$PYTHON" -m unittest discover -s "$REPO/tests" >/dev/null 2>&1 || { echo "apworld tests failed" >&2; exit 1; }

test -f "$REPO/mod/ue4ss/build-win64/AstroneerArchipelago.dll" -a -f "$REPO/dist/astroneer.apworld" \
    || { echo "Build the DLL and apworld first ('make release' does)." >&2; exit 1; }

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT

echo "==> Packaging pak"
# Only our folder: the cook also emits referenced vanilla assets (the catalog hologram material) as
# ModdingKit stand-ins, which would override the real game assets if packed.
mkdir -p "$STAGE/cooked/Astro/Content/Mods"
cp -r "$COOKED_DIR/Astro/Content/Mods/AstroneerArchipelago" "$STAGE/cooked/Astro/Content/Mods/"
"$PYTHON" "$REPO/tools/package_mod.py" --flavor rust --cooked-dir "$STAGE/cooked" >/dev/null
rm -rf "$STAGE/cooked"

stage_common() {
    local root="$1"
    local win64="$root/game/Astro/Binaries/Win64"
    local mod="$win64/ue4ss/Mods/AstroneerArchipelago"
    mkdir -p "$mod/dlls" "$mod/data" "$win64/ue4ss/UE4SS_SDK_Backends" "$root/paks" "$root/archipelago"

    cp "$UE4SS_SOURCE/dwmapi.dll" "$win64/"
    cp "$UE4SS_SOURCE/ue4ss/UE4SS.dll" "$UE4SS_SOURCE/ue4ss/LICENSE" "$win64/ue4ss/"
    cp -r "$UE4SS_SOURCE/ue4ss/UE4SS_SDK_Backends/." "$win64/ue4ss/UE4SS_SDK_Backends/"
    # Testers get logging to UE4SS.log but no debug console windows.
    sed -e 's/^ConsoleEnabled = .*/ConsoleEnabled = 0/' \
        -e 's/^GuiConsoleEnabled = .*/GuiConsoleEnabled = 0/' \
        -e 's/^GuiConsoleVisible = .*/GuiConsoleVisible = 0/' \
        "$UE4SS_SOURCE/ue4ss/UE4SS-settings.ini" > "$win64/ue4ss/UE4SS-settings.ini"
    printf 'AstroneerArchipelago : 1\n' > "$win64/ue4ss/Mods/mods.txt"

    cp "$REPO/mod/ue4ss/build-win64/AstroneerArchipelago.dll" "$mod/dlls/main.dll"
    cp "$REPO/mod/ue4ss/data/id_manifest.json" "$mod/data/id_manifest.json"
    cp "$REPO/mod/release/ap_config.json" "$mod/ap_config.json"
    : > "$mod/enabled.txt"

    cp "$REPO/dist/000-AstroneerArchipelago-Linux_P.pak" "$root/paks/000-AstroneerArchipelago_P.pak"
    cp "$REPO/dist/astroneer.apworld" "$REPO/mod/release/Astroneer.yaml" "$root/archipelago/"
}

mkdir -p "$OUT"
rm -f "$OUT"/*.zip
# Windows and Linux/Proton use the same files; README.md covers both.
root="$STAGE/release"
stage_common "$root"
cp "$REPO/README.md" "$root/README.md"
cp "$REPO/LICENSE" "$REPO/THIRD_PARTY_NOTICES.md" "$REPO/AI_DISCLOSURE.md" "$root/"
zip_path="$OUT/AstroneerArchipelago-$VERSION-$TAG.zip"
"$PYTHON" - "$root" "$zip_path" <<'PY'  # no 'zip' command in Git Bash
import os, sys, zipfile
root, out = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for base, dirs, files in os.walk(root):
        dirs.sort()
        for name in sorted(files):
            path = os.path.join(base, name)
            z.write(path, os.path.relpath(path, root).replace(os.sep, "/"))
PY
echo "==> $zip_path ($(du -h "$zip_path" | cut -f1))"
(cd "$OUT" && sha256sum ./*.zip > SHA256SUMS.txt)
cat "$OUT/SHA256SUMS.txt"
