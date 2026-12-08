#!/usr/bin/env bash
# Prepares the RE-UE4SS v4.0.0 SDK the mod compiles against ('make ue4ss-sdk'). Safe to re-run.
#
#   1. clones RE-UE4SS v4.0.0 into $UE4SS_SRC_DIR (if it isn't there) with its UEPseudo submodule
#   2. clones the header-only dependencies the SDK headers include into deps/third-headers/,
#      pinned to the commits the mod was built with
#   3. writes lib/UE4SS.def from the exports of a UE4SS v4.0.0 release UE4SS.dll and turns it into
#      the import library lib/UE4SS.lib (llvm-dlltool on Linux, lib.exe on Windows)
#
# Needs: git, and UE4SS v4.0.0 installed in $UE4SS_BIN_DIR (from the release zip at
# https://github.com/UE4SS-RE/RE-UE4SS/releases/tag/v4.0.0), which also provides UE4SS.dll.
set -euo pipefail
REPO="$(cd "$(dirname "$0")/.." && pwd)"
source "$REPO/tools/config.sh"
ap_config_require UE4SS_SRC_DIR UE4SS_BIN_DIR

UE4SS_COMMIT=30afe5fff94a94c2313e220b2002059a080da9a0  # tag v4.0.0
# GitHub over HTTPS: the submodule URLs use SSH, which needs a GitHub key.
GIT_HTTPS=(git -c url."https://github.com/".insteadOf=git@github.com:)

clone_at() {  # <url> <dir> <commit>
    local url="$1" dir="$2" commit="$3"
    if [[ -d "$dir/.git" || -f "$dir/.git" ]] && [[ "$(git -C "$dir" rev-parse HEAD 2>/dev/null)" == "$commit" ]]; then
        return
    fi
    rm -rf "$dir"
    mkdir -p "$dir"
    git -C "$dir" init -q
    git -C "$dir" remote add origin "$url"
    "${GIT_HTTPS[@]}" -C "$dir" fetch -q --depth 1 origin "$commit"
    git -C "$dir" -c advice.detachedHead=false checkout -q FETCH_HEAD
}

echo "==> RE-UE4SS v4.0.0 in $UE4SS_SRC_DIR"
if [[ ! -e "$UE4SS_SRC_DIR/UE4SS/include/Mod/CppUserModBase.hpp" ]]; then
    clone_at https://github.com/UE4SS-RE/RE-UE4SS.git "$UE4SS_SRC_DIR" "$UE4SS_COMMIT"
fi
"${GIT_HTTPS[@]}" -C "$UE4SS_SRC_DIR" submodule update --init --depth 1 deps/first/Unreal

echo "==> Header-only dependencies"
third="$UE4SS_SRC_DIR/deps/third-headers"
clone_at https://github.com/fmtlib/fmt.git "$third/fmt" 40626af88bd7df9a5fb80be7b25ac85b122d6c21
clone_at https://github.com/ocornut/imgui.git "$third/imgui" 5d4126876bc10396d4c6511853ff10964414c776
clone_at https://github.com/UE4SS-RE/ImGuiColorTextEdit.git "$third/ImGuiColorTextEdit" 6d943aba9f7cef05da80b86dbb0253b63818f95c
clone_at https://github.com/zyantific/zydis.git "$third/zydis" a2278f1d254e492f6a6b39f6cb5d1f5d515659dc
clone_at https://github.com/zyantific/zycore-c.git "$third/zydis/dependencies/zycore" 0b2432ced0884fd152b471d97ecf0258ff4d859f

echo "==> Import library from UE4SS.dll"
dll="$UE4SS_BIN_DIR/ue4ss/UE4SS.dll"
[[ -f "$dll" ]] || { echo "error: $dll not found; install the UE4SS v4.0.0 release into UE4SS_BIN_DIR." >&2; exit 1; }
mkdir -p "$UE4SS_SRC_DIR/lib"
"$PYTHON" "$REPO/tools/dll_exports.py" "$dll" "$UE4SS_SRC_DIR/lib/UE4SS.def"
if [[ "$AP_HOST" == windows ]]; then
    lib.exe -nologo -machine:x64 -def:"$(ap_native_path "$UE4SS_SRC_DIR/lib/UE4SS.def")" \
        -out:"$(ap_native_path "$UE4SS_SRC_DIR/lib/UE4SS.lib")"
else
    llvm-dlltool -m i386:x86-64 -d "$UE4SS_SRC_DIR/lib/UE4SS.def" -l "$UE4SS_SRC_DIR/lib/UE4SS.lib"
fi
echo "UE4SS SDK ready in $UE4SS_SRC_DIR"
