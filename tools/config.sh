#!/usr/bin/env bash
# Build configuration, kept in .config at the repository root (not committed).
#
#   tools/config.sh config      ask for every setting, showing the current value as the default
#   tools/config.sh defconfig   write the defaults without asking
#   tools/config.sh show        print the current configuration
#
# Other scripts source this file to load .config: values already set in the environment win.
#
# Host platform. Windows builds run in Git Bash or MSYS2 (see BUILDING.md).
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) AP_HOST=windows ;;
    *) AP_HOST=linux ;;
esac
if [[ "$AP_HOST" == windows ]]; then
    AP_UE_PLATFORM=Win64          # Engine/Binaries/<platform>, Build target platform
    AP_EXE=.exe
    AP_COOK_PLATFORM=WindowsNoEditor
    _ap_steam="C:/Program Files (x86)/Steam/steamapps/common/ASTRONEER"
    _ap_paks="\${LOCALAPPDATA:-\$HOME/AppData/Local}/Astro/Saved/Paks"
else
    AP_UE_PLATFORM=Linux
    AP_EXE=
    AP_COOK_PLATFORM=LinuxNoEditor  # loads fine in the Windows game
    _ap_steam="\$HOME/.local/share/Steam/steamapps/common/ASTRONEER"
    _ap_paks="\$HOME/.local/share/Steam/steamapps/compatdata/361420/pfx/drive_c/users/steamuser/AppData/Local/Astro/Saved/Paks"
fi
export AP_HOST AP_UE_PLATFORM AP_EXE AP_COOK_PLATFORM

# Python 3: "python3" on Linux, often only "python" or "py -3" on Windows.
if [[ -z "${PYTHON:-}" ]]; then
    for _ap_py in python3 python; do
        if command -v "$_ap_py" >/dev/null 2>&1 && "$_ap_py" -c 'import sys; sys.exit(sys.version_info < (3, 10))' 2>/dev/null; then
            PYTHON="$_ap_py"
            break
        fi
    done
fi
export PYTHON="${PYTHON:-python3}"

# Paths handed to native Windows programs (Unreal) must be Windows paths.
ap_native_path() {
    if [[ "$AP_HOST" == windows ]] && command -v cygpath >/dev/null 2>&1; then
        cygpath -m "$1"
    else
        printf '%s' "$1"
    fi
}

# Each setting: NAME|default|description. Defaults may use $HOME and earlier settings.
AP_CONFIG_SETTINGS=(
    "XWIN_DIR|\$HOME/.cache/xwin|Linux only: MSVC CRT + Windows SDK splatted by xwin (xwin --accept-license splat --output <dir>)"
    "UE4SS_SRC_DIR||RE-UE4SS v4.0.0 source checkout with the C++ mod SDK (needed to build the DLL)"
    "GAME_DIR|$_ap_steam|Astroneer install folder (contains Astro/Binaries/Win64)"
    "UE4SS_BIN_DIR|\$GAME_DIR/Astro/Binaries/Win64|Folder with a working UE4SS v4.0.0 install (dwmapi.dll, ue4ss/), bundled into releases"
    "PAKS_DIR|$_ap_paks|The game's Saved/Paks folder (Windows: %LOCALAPPDATA%/Astro/Saved/Paks)"
    "UE_ROOT||Unreal Engine 4.27.2 source build (only needed to rebuild the .pak assets)"
    "MODDINGKIT_DIR||AstroTechies ModdingKit checkout containing Astro.uproject (only needed for the .pak assets)"
    "ARCHIPELAGO_DIR||Archipelago install; 'make install' copies the apworld into its custom_worlds (optional)"
)

AP_REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
AP_CONFIG_FILE="${AP_CONFIG_FILE:-$AP_REPO/.config}"

ap_config_load() {
    local entry name default value
    if [[ -f "$AP_CONFIG_FILE" ]]; then
        while IFS='=' read -r name value; do
            [[ -z "$name" || "$name" == \#* ]] && continue
            if [[ -z "${!name+x}" ]]; then
                value="${value%\"}"; value="${value#\"}"
                export "$name=$value"
            fi
        done < "$AP_CONFIG_FILE"
    fi
    # Fill unset settings with their defaults (only those with a default).
    for entry in "${AP_CONFIG_SETTINGS[@]}"; do
        IFS='|' read -r name default _ <<<"$entry"
        if [[ -z "${!name+x}" && -n "$default" ]]; then
            export "$name=$(eval "printf '%s' \"$default\"")"
        fi
    done
}

# Fails with a helpful message when a setting a script needs is empty.
ap_config_require() {
    local name
    for name in "$@"; do
        if [[ -z "${!name:-}" ]]; then
            echo "error: $name is not set. Run 'make config' (or set $name in the environment)." >&2
            exit 1
        fi
    done
}

_ap_config_write() {
    local entry name
    {
        echo "# ap-astroneer build configuration (written by 'make config'; edit freely)"
        for entry in "${AP_CONFIG_SETTINGS[@]}"; do
            IFS='|' read -r name _ desc <<<"$entry"
            echo "# $desc"
            echo "$name=${!name:-}"
        done
    } > "$AP_CONFIG_FILE"
    echo "Wrote $AP_CONFIG_FILE"
}

_ap_config_interactive() {
    local entry name default desc current answer
    echo "ap-astroneer configuration. Press Enter to keep the value in [brackets], '-' to clear it."
    for entry in "${AP_CONFIG_SETTINGS[@]}"; do
        IFS='|' read -r name default desc <<<"$entry"
        current="${!name:-}"
        if [[ -z "$current" && -n "$default" ]]; then
            current="$(eval "printf '%s' \"$default\"")"
        fi
        echo
        echo "$desc"
        read -r -e -p "$name [$current]: " answer
        if [[ "$answer" == "-" ]]; then
            current=""
        elif [[ -n "$answer" ]]; then
            current="${answer/#\~/$HOME}"
        fi
        export "$name=$current"
        if [[ -n "$current" && ! -e "$current" ]]; then
            echo "  (note: $current does not exist)"
        fi
    done
    echo
    _ap_config_write
}

if [[ "${BASH_SOURCE[0]}" == "$0" ]]; then
    set -euo pipefail
    case "${1:-}" in
        config)
            ap_config_load
            _ap_config_interactive
            ;;
        defconfig)
            for entry in "${AP_CONFIG_SETTINGS[@]}"; do unset "${entry%%|*}"; done
            AP_CONFIG_FILE="$AP_CONFIG_FILE.none" ap_config_load
            _ap_config_write
            ;;
        show)
            ap_config_load
            for entry in "${AP_CONFIG_SETTINGS[@]}"; do
                name="${entry%%|*}"
                printf '%-15s %s\n' "$name" "${!name:-<unset>}"
            done
            ;;
        *)
            echo "usage: $0 config|defconfig|show" >&2
            exit 2
            ;;
    esac
else
    ap_config_load
fi
