#!/usr/bin/env bash
# Regenerates, cooks and packages the mod's .pak assets (paths from .config, see 'make config';
# 'make install-pak' installs the result).
#   1. builds the ArchipelagoEditorTools editor module
#   2. runs its generators: WBP_ArchipelagoConnect, then the catalog assets (logo texture from
#      mod/assets/T_ArchipelagoLogo.png, SM_ArchipelagoLogo hologram, one AP_Catalog_<id> proxy
#      item per catalog location of mod/ue4ss/data/id_manifest.json)
#   3. cooks all mod assets (LinuxNoEditor on Linux, which loads fine in the Windows game;
#      WindowsNoEditor on Windows)
#   4. packages dist/000-AstroneerArchipelago-Linux_P.pak
#
# The ModdingKit is prepared by tools/setup_moddingkit.py first (module registration, see
# mod/editor/moddingkit.patch). Runs on Linux and in Git Bash / MSYS2 on Windows.
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
source "$REPO/tools/config.sh"
ap_config_require UE_ROOT MODDINGKIT_DIR
PROJECT="$(ap_native_path "$MODDINGKIT_DIR/Astro.uproject")"
EDITOR="$UE_ROOT/Engine/Binaries/$AP_UE_PLATFORM/UE4Editor-Cmd$AP_EXE"
if [[ "$AP_HOST" == windows ]]; then
    UBT=("$UE_ROOT/Engine/Build/BatchFiles/Build.bat")
else
    UBT=("$UE_ROOT/Engine/Build/BatchFiles/Linux/Build.sh")
fi
LOG_DIR="${LOG_DIR:-${TMPDIR:-/tmp}}"
MANIFEST="$REPO/mod/ue4ss/data/id_manifest.json"

echo "==> Preparing the ModdingKit"
"$PYTHON" "$REPO/tools/setup_moddingkit.py" "$MODDINGKIT_DIR"

echo "==> Building AstroEditor (ArchipelagoEditorTools)"
"${UBT[@]}" AstroEditor "$AP_UE_PLATFORM" Development -project="$PROJECT" | tail -3

echo "==> Generating WBP_ArchipelagoConnect"
"$EDITOR" "$PROJECT" -run=ArchipelagoBuildWidgets -unattended -nullrhi -nosplash -stdout >"$LOG_DIR/ap_widgets.log" 2>&1 \
    || { grep -E "Error" "$LOG_DIR/ap_widgets.log" | tail -20; exit 1; }
grep -m1 "LogArchipelagoWidgets: Display: Saved" "$LOG_DIR/ap_widgets.log"

echo "==> Generating catalog assets"
"$EDITOR" "$PROJECT" -run=ArchipelagoBuildCatalogAssets -Manifest="$(ap_native_path "$MANIFEST")" \
    -Logo="$(ap_native_path "$REPO/mod/assets/T_ArchipelagoLogo.png")" \
    -unattended -nullrhi -nosplash -stdout >"$LOG_DIR/ap_catalog_assets.log" 2>&1 \
    || { grep -E "Error" "$LOG_DIR/ap_catalog_assets.log" | tail -20; exit 1; }
grep -m1 "LogArchipelagoCatalog: Display: Built" "$LOG_DIR/ap_catalog_assets.log"

ASSETS=(T_ArchipelagoLogo SM_ArchipelagoLogo ArchipelagoModActor WBP_ArchipelagoConnect)
while read -r id; do ASSETS+=("Catalog/AP_Catalog_$id"); done < <(
    "$PYTHON" -c 'import json,sys; [print(l["id"]) for l in json.load(open(sys.argv[1]))["locations"] if l["category"]=="catalog"]' "$MANIFEST")

echo "==> Cooking ${#ASSETS[@]} assets"
COOKED_MOD="$MODDINGKIT_DIR/Saved/Cooked/$AP_COOK_PLATFORM/Astro/Content/Mods/AstroneerArchipelago"
rm -rf "$COOKED_MOD"
MAP=$(printf '/Game/Mods/AstroneerArchipelago/%s+' "${ASSETS[@]}"); MAP=${MAP%+}
"$EDITOR" "$PROJECT" -run=Cook -targetplatform="$AP_COOK_PLATFORM" -cooksinglepackage -map="$MAP" \
    -unversioned -stdout -unattended -nosplash -nullrhi >"$LOG_DIR/ap_cook.log" 2>&1 \
    || { tail -30 "$LOG_DIR/ap_cook.log"; exit 1; }
grep -m1 -E "Success - |Failure - " "$LOG_DIR/ap_cook.log"

echo "==> Packaging"
# Stage only our folder: the cook also emits referenced vanilla assets (e.g. the catalog hologram
# material) as ModdingKit stand-ins, which would override the real game assets if packed.
STAGE="$LOG_DIR/ap_cooked_stage"
rm -rf "$STAGE"; mkdir -p "$STAGE/Astro/Content/Mods"
cp -r "$COOKED_MOD" "$STAGE/Astro/Content/Mods/"
"$PYTHON" "$REPO/tools/package_mod.py" --flavor rust \
    --cooked-dir "$STAGE" --list | grep -E '"Astro/|files \(' || true
