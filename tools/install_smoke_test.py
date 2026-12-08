#!/usr/bin/env python3
"""Install or uninstall the Astroneer Archipelago UE4SS smoke-test setup in Steam.

Installs UE4SS v4.0.0 + AstroneerArchipelago mod + local mock-server config into
Astroneer's Win64 binaries directory, and supports --dry-run and --uninstall for
clean restoration.
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path
from typing import Dict, List, Optional, Tuple

REPO_ROOT = Path(__file__).resolve().parent.parent

DEFAULT_GAME_DIR = (
    Path(os.environ.get("GAME_DIR", "~/.local/share/Steam/steamapps/common/ASTRONEER")).expanduser()
    / "Astro/Binaries/Win64"
)
DEFAULT_UE4SS_ZIP = Path("/tmp/ue4ss-inspect/UE4SS_v4.0.0.zip")
DEFAULT_MOD_DLL = REPO_ROOT / "mod" / "ue4ss" / "build-win64" / "AstroneerArchipelago.dll"
DEFAULT_MANIFEST = REPO_ROOT / "mod" / "ue4ss" / "data" / "id_manifest.json"

UE4SS_RELEASE_TAG = "v4.0.0"
UE4SS_RELEASE_REPO = "UE4SS-RE/RE-UE4SS"
UE4SS_ZIP_PATTERN = "UE4SS_v4.0.0.zip"
MOD_NAME = "AstroneerArchipelago"
STEAM_LAUNCH_OPTIONS = 'WINEDLLOVERRIDES="dwmapi=n,b" %command%'

# Section-scoped INI overrides for Astroneer (UE 4.27)
UE4SS_INI_OVERRIDES: Dict[str, Dict[str, str]] = {
    "General": {
        "bUseUObjectArrayCache": "false",
    },
    "EngineVersionOverride": {
        "MajorVersion": "4",
        "MinorVersion": "27",
    },
    "Debug": {
        "ConsoleEnabled": "1",
        "GuiConsoleEnabled": "1",
        "GuiConsoleVisible": "1",
    },
}


def patch_ue4ss_ini(content: str, overrides: Dict[str, Dict[str, str]]) -> str:
    """Update specific keys inside named INI sections while preserving comments/layout."""
    newline = "\r\n" if "\r\n" in content else "\n"
    lines = content.splitlines()

    remaining: Dict[str, Dict[str, str]] = {
        sec: dict(kv) for sec, kv in overrides.items()
    }
    out_lines: List[str] = []
    current_section: Optional[str] = None

    section_re = re.compile(r"^\s*\[([^\]]+)\]\s*$")
    key_re = re.compile(r"^(\s*)([A-Za-z0-9_.-]+)(\s*=\s*)(.*)$")

    def flush_missing(section: Optional[str]) -> None:
        if section is not None and section in remaining and remaining[section]:
            for k, v in remaining[section].items():
                out_lines.append(f"{k} = {v}")
            remaining[section].clear()

    for line in lines:
        sec_match = section_re.match(line)
        if sec_match:
            flush_missing(current_section)
            current_section = sec_match.group(1).strip()
            out_lines.append(line)
            continue

        if current_section in remaining:
            kv_match = key_re.match(line)
            if kv_match:
                indent, key_name, _eq, _old_val = kv_match.groups()
                if key_name in remaining[current_section]:
                    new_val = remaining[current_section].pop(key_name)
                    out_lines.append(f"{indent}{key_name} = {new_val}")
                    continue

        out_lines.append(line)

    flush_missing(current_section)

    # Append any sections that did not exist in the original file
    for section, kv in remaining.items():
        if kv:
            if out_lines and out_lines[-1] != "":
                out_lines.append("")
            out_lines.append(f"[{section}]")
            for k, v in kv.items():
                out_lines.append(f"{k} = {v}")

    return newline.join(out_lines) + newline


def patch_mods_txt(content: str, mod_name: str = MOD_NAME) -> str:
    """Ensure `<mod_name> : 1` is present in ue4ss/Mods/mods.txt before Keybinds."""
    newline = "\r\n" if "\r\n" in content else "\n"
    lines = content.splitlines()

    mod_re = re.compile(rf"^\s*{re.escape(mod_name)}\s*:\s*[01]\s*$")
    keybinds_comment_re = re.compile(r"^\s*;\s*Built-in keybinds", re.IGNORECASE)
    keybinds_entry_re = re.compile(r"^\s*Keybinds\s*:\s*[01]\s*$")

    entry_line = f"{mod_name} : 1"
    for idx, line in enumerate(lines):
        if mod_re.match(line):
            lines[idx] = entry_line
            return newline.join(lines) + newline

    insert_at = len(lines)
    for idx, line in enumerate(lines):
        if keybinds_comment_re.match(line) or keybinds_entry_re.match(line):
            insert_at = idx
            break

    lines.insert(insert_at, entry_line)
    return newline.join(lines) + newline


def build_ap_config(host: str, port: int, slot: str) -> Dict[str, object]:
    return {
        "host": host,
        "port": port,
        "slot": slot,
        "password": "",
        "auto_connect": True,
        "use_tls": False,
        "death_link": True,
    }


def ensure_ue4ss_zip(zip_path: Path, dry_run: bool) -> None:
    """Verify UE4SS zip exists locally or download it via `gh release download`."""
    if zip_path.is_file():
        print(f"[ok]   Found UE4SS archive: {zip_path}")
        return

    cmd = [
        "gh",
        "release",
        "download",
        UE4SS_RELEASE_TAG,
        "-R",
        UE4SS_RELEASE_REPO,
        "-p",
        UE4SS_ZIP_PATTERN,
        "-D",
        str(zip_path.parent),
    ]
    if dry_run:
        print(f"[plan] UE4SS archive missing at {zip_path}; would run: {' '.join(cmd)}")
        return

    zip_path.parent.mkdir(parents=True, exist_ok=True)
    print(f"[dl]   Downloading UE4SS {UE4SS_RELEASE_TAG} -> {zip_path}")
    result = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if result.returncode != 0:
        raise RuntimeError(
            f"Failed to download UE4SS via gh (exit {result.returncode}):\n"
            f"STDOUT:\n{result.stdout}\nSTDERR:\n{result.stderr}"
        )

    downloaded = zip_path.parent / UE4SS_ZIP_PATTERN
    if downloaded != zip_path and downloaded.is_file():
        downloaded.replace(zip_path)
    if not zip_path.is_file():
        raise FileNotFoundError(f"Expected UE4SS zip at {zip_path} after download")


def safe_extract_zip(zip_path: Path, dest_dir: Path) -> int:
    """Extract zip into dest_dir while guarding against path traversal."""
    dest_resolved = dest_dir.resolve()
    extracted = 0
    with zipfile.ZipFile(zip_path, "r") as zf:
        for member in zf.infolist():
            target = (dest_dir / member.filename).resolve()
            if dest_resolved != target and dest_resolved not in target.parents:
                raise RuntimeError(f"Unsafe zip member path: {member.filename!r}")
            if member.is_dir():
                target.mkdir(parents=True, exist_ok=True)
            else:
                target.parent.mkdir(parents=True, exist_ok=True)
                with zf.open(member, "r") as src, target.open("wb") as dst:
                    shutil.copyfileobj(src, dst)
                extracted += 1
    return extracted


def validate_inputs(game_dir: Path, dll_path: Path, manifest_path: Path) -> List[str]:
    """Return a list of missing-path warnings/errors for install."""
    problems: List[str] = []
    if not game_dir.is_dir():
        problems.append(f"Astroneer Win64 directory not found: {game_dir}")
    elif not (game_dir / "Astro-Win64-Shipping.exe").is_file():
        problems.append(
            f"Astro-Win64-Shipping.exe not found inside {game_dir} (check --game-dir)"
        )
    if not dll_path.is_file():
        problems.append(f"Compiled mod DLL not found: {dll_path}")
    if not manifest_path.is_file():
        problems.append(f"ID manifest not found: {manifest_path}")
    return problems


def do_install(args: argparse.Namespace) -> int:
    game_dir = args.game_dir.expanduser().resolve()
    ue4ss_zip = args.ue4ss_zip.expanduser().resolve()
    dll_path = args.dll.expanduser().resolve()
    manifest_path = args.manifest.expanduser().resolve()
    dry_run = bool(args.dry_run)

    mode = "DRY-RUN INSTALL" if dry_run else "INSTALL"
    print(f"=== Astroneer Archipelago Smoke-Test ({mode}) ===")
    print(f"Game Win64 dir: {game_dir}")

    problems = validate_inputs(game_dir, dll_path, manifest_path)
    if problems:
        for p in problems:
            print(f"[err]  {p}", file=sys.stderr)
        if not dry_run:
            return 1
        print("[warn] Continuing dry-run preview despite missing paths above.", file=sys.stderr)

    ensure_ue4ss_zip(ue4ss_zip, dry_run=dry_run)

    ue4ss_dir = game_dir / "ue4ss"
    ini_path = ue4ss_dir / "UE4SS-settings.ini"
    mods_txt_path = ue4ss_dir / "Mods" / "mods.txt"
    mod_dir = ue4ss_dir / "Mods" / MOD_NAME
    mod_dll_dest = mod_dir / "dlls" / "main.dll"
    mod_enabled_txt = mod_dir / "enabled.txt"
    mod_manifest_root = mod_dir / "id_manifest.json"
    mod_manifest_data = mod_dir / "data" / "id_manifest.json"
    mod_config_path = mod_dir / "ap_config.json"

    ap_config = build_ap_config(args.host, args.port, args.slot)

    if dry_run:
        if ue4ss_zip.is_file():
            with zipfile.ZipFile(ue4ss_zip, "r") as zf:
                file_count = sum(1 for m in zf.infolist() if not m.is_dir())
            print(f"[plan] Extract {file_count} file(s) from {ue4ss_zip} -> {game_dir}")
        else:
            print(f"[plan] Extract {ue4ss_zip} -> {game_dir}")

        print(f"[plan] Patch {ini_path}:")
        for sec, kv in UE4SS_INI_OVERRIDES.items():
            for k, v in kv.items():
                print(f"         [{sec}] {k} = {v}")

        print(f"[plan] Copy {dll_path} -> {mod_dll_dest}")
        print(f"[plan] Write empty {mod_enabled_txt}")
        print(f"[plan] Copy {manifest_path} -> {mod_manifest_root}")
        print(f"[plan] Copy {manifest_path} -> {mod_manifest_data}")
        print(f"[plan] Write {mod_config_path}:")
        for line in json.dumps(ap_config, indent=2).splitlines():
            print(f"         {line}")
        print(f"[plan] Ensure '{MOD_NAME} : 1' in {mods_txt_path}")
    else:
        count = safe_extract_zip(ue4ss_zip, game_dir)
        print(f"[ok]   Extracted {count} file(s) from {ue4ss_zip.name} -> {game_dir}")

        if not ini_path.is_file():
            raise FileNotFoundError(f"Expected {ini_path} after extracting UE4SS")
        patched_ini = patch_ue4ss_ini(
            ini_path.read_text(encoding="utf-8", errors="replace"),
            UE4SS_INI_OVERRIDES,
        )
        ini_path.write_text(patched_ini, encoding="utf-8")
        print(f"[ok]   Configured {ini_path} for Astroneer UE 4.27 + debug console")

        mod_dll_dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(dll_path, mod_dll_dest)
        print(f"[ok]   Installed DLL -> {mod_dll_dest}")

        mod_enabled_txt.write_text("", encoding="utf-8")
        print(f"[ok]   Created {mod_enabled_txt}")

        shutil.copy2(manifest_path, mod_manifest_root)
        mod_manifest_data.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(manifest_path, mod_manifest_data)
        print(f"[ok]   Installed id_manifest.json -> {mod_manifest_root} (and data/id_manifest.json)")

        mod_config_path.write_text(
            json.dumps(ap_config, indent=2) + "\n", encoding="utf-8"
        )
        print(f"[ok]   Wrote {mod_config_path}")

        existing_mods_txt = (
            mods_txt_path.read_text(encoding="utf-8", errors="replace")
            if mods_txt_path.is_file()
            else ""
        )
        patched_mods_txt = patch_mods_txt(existing_mods_txt, MOD_NAME)
        mods_txt_path.parent.mkdir(parents=True, exist_ok=True)
        mods_txt_path.write_text(patched_mods_txt, encoding="utf-8")
        print(f"[ok]   Enabled '{MOD_NAME} : 1' in {mods_txt_path}")

    print()
    print("Steam Launch Options (Linux / Proton):")
    print(f"  {STEAM_LAUNCH_OPTIONS}")
    print()
    print("Next steps:")
    print("  1. Set the Steam launch options above for ASTRONEER.")
    print(f"  2. Run: python3 tools/mock_ap_server.py --host {args.host} --port {args.port}")
    print("  3. Launch ASTRONEER and watch the UE4SS console + mock server logs.")
    print("  4. To restore the clean Steam install: python3 tools/install_smoke_test.py --uninstall")
    return 0


def do_uninstall(args: argparse.Namespace) -> int:
    game_dir = args.game_dir.expanduser().resolve()
    dry_run = bool(args.dry_run)

    mode = "DRY-RUN UNINSTALL" if dry_run else "UNINSTALL"
    print(f"=== Astroneer Archipelago Smoke-Test ({mode}) ===")
    print(f"Game Win64 dir: {game_dir}")

    targets: List[Tuple[str, Path]] = [
        ("file", game_dir / "dwmapi.dll"),
        ("dir", game_dir / "ue4ss"),
    ]

    for kind, path in targets:
        if not path.exists() and not path.is_symlink():
            print(f"[skip] Not present: {path}")
            continue
        if dry_run:
            print(f"[plan] Remove {kind}: {path}")
        else:
            if kind == "dir" and path.is_dir() and not path.is_symlink():
                shutil.rmtree(path)
            else:
                path.unlink()
            print(f"[ok]   Removed {kind}: {path}")

    print()
    print("Reminder: remove the Steam launch option if you no longer need UE4SS:")
    print(f"  {STEAM_LAUNCH_OPTIONS}")
    return 0


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Install or uninstall UE4SS v4.0.0 + AstroneerArchipelago smoke-test setup."
    )
    parser.add_argument(
        "--game-dir",
        type=Path,
        default=DEFAULT_GAME_DIR,
        help=f"Astroneer Astro/Binaries/Win64 directory (default: {DEFAULT_GAME_DIR}).",
    )
    parser.add_argument(
        "--ue4ss-zip",
        type=Path,
        default=DEFAULT_UE4SS_ZIP,
        help=f"Path to UE4SS_v4.0.0.zip (default: {DEFAULT_UE4SS_ZIP}).",
    )
    parser.add_argument(
        "--dll",
        type=Path,
        default=DEFAULT_MOD_DLL,
        help=f"Path to built AstroneerArchipelago.dll (default: {DEFAULT_MOD_DLL}).",
    )
    parser.add_argument(
        "--manifest",
        type=Path,
        default=DEFAULT_MANIFEST,
        help=f"Path to id_manifest.json (default: {DEFAULT_MANIFEST}).",
    )
    parser.add_argument(
        "--host",
        default="127.0.0.1",
        help="Archipelago server host for ap_config.json (default: 127.0.0.1).",
    )
    parser.add_argument(
        "--port",
        type=int,
        default=38281,
        help="Archipelago server port for ap_config.json (default: 38281).",
    )
    parser.add_argument(
        "--slot",
        default="AstroneerTest",
        help="Archipelago slot name for ap_config.json (default: AstroneerTest).",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Preview all file operations without modifying the filesystem.",
    )
    parser.add_argument(
        "--uninstall",
        action="store_true",
        help="Remove dwmapi.dll and ue4ss/ from the Astroneer Win64 directory.",
    )
    return parser.parse_args(argv)


def main(argv: Optional[List[str]] = None) -> int:
    args = parse_args(argv)
    if args.uninstall:
        return do_uninstall(args)
    return do_install(args)


if __name__ == "__main__":
    raise SystemExit(main())
