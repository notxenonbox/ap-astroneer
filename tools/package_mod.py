#!/usr/bin/env python3
"""Package Astroneer Archipelago mod artifacts (.pak and UE4SS sidecar zip).

Supports two modloader flavors:
  - classic: AstroModLoader-Classic (Windows)
      Produces dist/000-AstroneerArchipelago-Classic_P.pak containing:
        - metadata.json (with "enable_ue4ss": true)
        - Astro/Content/... (cooked WindowsNoEditor assets, if provided)
        - UE4SS/Mods/AstroneerArchipelago/... (if DLL / UE4SS files are present)
  - rust: AstroTechies/astro_modloader (Linux)
      Produces:
        - dist/000-AstroneerArchipelago-Linux_P.pak containing:
            - metadata.json (without "enable_ue4ss" for astro_mod_integrator compatibility)
            - Astro/Content/... (cooked WindowsNoEditor assets, if provided)
        - dist/AstroneerArchipelago-UE4SS.zip containing:
            - UE4SS/Mods/AstroneerArchipelago/... (sidecar for Proton Astro/Binaries/Win64/)
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path
from typing import Iterable


REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_METADATA = REPO_ROOT / "mod" / "metadata.json"
DEFAULT_OUTPUT_DIR = REPO_ROOT / "dist"

CLASSIC_PAK_NAME = "000-AstroneerArchipelago-Classic_P.pak"
RUST_PAK_NAME = "000-AstroneerArchipelago-Linux_P.pak"
UE4SS_ZIP_NAME = "AstroneerArchipelago-UE4SS.zip"
UE4SS_MOD_NAME = "AstroneerArchipelago"
PAK_MOUNT_POINT = "../../../"


def resolve_unrealpak(cli_path: str | None) -> Path:
    """Resolve the UnrealPak binary path from the CLI arg or $UE_ROOT (set by 'make config')."""
    ue_root = os.environ.get("UE_ROOT") or os.environ.get("UE4_ROOT")
    if cli_path:
        candidate = Path(cli_path).expanduser().resolve()
    elif ue_root:
        if os.name == "nt":
            candidate = Path(ue_root).expanduser().resolve() / "Engine" / "Binaries" / "Win64" / "UnrealPak.exe"
        else:
            candidate = Path(ue_root).expanduser().resolve() / "Engine" / "Binaries" / "Linux" / "UnrealPak"
    else:
        raise FileNotFoundError("UnrealPak not configured: pass --unrealpak or set UE_ROOT ('make config').")

    if not candidate.is_file():
        raise FileNotFoundError(
            f"UnrealPak binary not found at '{candidate}'. "
            "Pass --unrealpak or set UE_ROOT."
        )
    return candidate


def auto_detect_ue4ss_dll() -> Path | None:
    """Search common build output locations for the compiled UE4SS mod DLL."""
    candidates = [
        REPO_ROOT / "mod" / "ue4ss" / "build" / "Release" / "main.dll",
        REPO_ROOT / "mod" / "ue4ss" / "build" / "RelWithDebInfo" / "main.dll",
        REPO_ROOT / "mod" / "ue4ss" / "build" / "main.dll",
        REPO_ROOT / "mod" / "ue4ss" / "out" / "main.dll",
        REPO_ROOT / "build" / "mod" / "ue4ss" / "main.dll",
        REPO_ROOT / "build" / "main.dll",
    ]
    for path in candidates:
        if path.is_file():
            return path
    return None


def load_metadata(metadata_path: Path) -> dict:
    if not metadata_path.is_file():
        raise FileNotFoundError(f"metadata.json not found at '{metadata_path}'")
    with metadata_path.open("r", encoding="utf-8") as f:
        return json.load(f)


def write_metadata(data: dict, dest: Path) -> None:
    dest.parent.mkdir(parents=True, exist_ok=True)
    with dest.open("w", encoding="utf-8") as f:
        json.dump(data, f, indent=2)
        f.write("\n")


def stage_cooked_assets(cooked_dir: Path, stage_root: Path) -> int:
    """Copy cooked WindowsNoEditor assets into <stage_root>/Astro/Content/...

    Accepts:
      - A WindowsNoEditor root containing Astro/Content/...
      - A project root containing Content/...
      - A raw content subtree (placed directly under Astro/Content/)
    Returns the number of files staged.
    """
    if not cooked_dir.exists():
        raise FileNotFoundError(f"Cooked assets directory not found: '{cooked_dir}'")

    if (cooked_dir / "Astro" / "Content").is_dir():
        src_root = cooked_dir / "Astro" / "Content"
    elif (cooked_dir / "Content").is_dir():
        src_root = cooked_dir / "Content"
    else:
        src_root = cooked_dir

    dst_root = stage_root / "Astro" / "Content"
    count = 0
    for src_file in sorted(src_root.rglob("*")):
        if not src_file.is_file():
            continue
        rel = src_file.relative_to(src_root)
        dst_file = dst_root / rel
        dst_file.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src_file, dst_file)
        count += 1
    return count


def stage_ue4ss_files(
    stage_root: Path,
    ue4ss_dll: Path | None,
    ue4ss_extra_dir: Path | None,
    mod_name: str = UE4SS_MOD_NAME,
) -> int:
    """Stage UE4SS/Mods/<mod_name>/ files into stage_root.

    Returns the number of files staged.
    """
    mod_dir = stage_root / "UE4SS" / "Mods" / mod_name
    mod_dir.mkdir(parents=True, exist_ok=True)
    count = 0

    enabled_txt = mod_dir / "enabled.txt"
    enabled_txt.write_text("", encoding="utf-8")
    count += 1

    if ue4ss_dll is not None:
        if not ue4ss_dll.is_file():
            raise FileNotFoundError(f"UE4SS DLL not found: '{ue4ss_dll}'")
        dll_dest = mod_dir / "dlls" / "main.dll"
        dll_dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ue4ss_dll, dll_dest)
        count += 1

    if ue4ss_extra_dir is not None:
        if not ue4ss_extra_dir.is_dir():
            raise FileNotFoundError(f"UE4SS extra directory not found: '{ue4ss_extra_dir}'")
        for src_file in sorted(ue4ss_extra_dir.rglob("*")):
            if not src_file.is_file():
                continue
            rel = src_file.relative_to(ue4ss_extra_dir)
            dst_file = mod_dir / rel
            dst_file.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src_file, dst_file)
            count += 1

    return count


def iter_staged_files(stage_root: Path) -> Iterable[tuple[Path, str]]:
    """Yield (absolute_path, posix_relative_path) for every file in stage_root."""
    for path in sorted(stage_root.rglob("*")):
        if path.is_file():
            yield path.resolve(), path.relative_to(stage_root).as_posix()


def run_unrealpak(
    unrealpak: Path,
    stage_root: Path,
    output_pak: Path,
    compress: bool = True,
) -> None:
    """Invoke UnrealPak using a deterministic response file."""
    output_pak.parent.mkdir(parents=True, exist_ok=True)
    entries = list(iter_staged_files(stage_root))
    if not entries:
        raise RuntimeError(f"No files staged for '{output_pak.name}'")

    with tempfile.NamedTemporaryFile(
        mode="w",
        encoding="utf-8",
        prefix="unrealpak_filelist_",
        suffix=".txt",
        delete=False,
    ) as resp_file:
        resp_path = Path(resp_file.name)
        for src_abs, rel_posix in entries:
            dest_mount = f"{PAK_MOUNT_POINT}{rel_posix}"
            resp_file.write(f'"{src_abs}" "{dest_mount}"\n')

    try:
        cmd = [
            str(unrealpak),
            str(output_pak.resolve()),
            f"-create={resp_path}",
        ]
        if compress:
            cmd.append("-compress")

        result = subprocess.run(
            cmd,
            capture_output=True,
            text=True,
            check=False,
        )
        if result.returncode != 0:
            raise RuntimeError(
                f"UnrealPak failed (exit {result.returncode}) for {output_pak}:\n"
                f"STDOUT:\n{result.stdout}\nSTDERR:\n{result.stderr}"
            )
    finally:
        resp_path.unlink(missing_ok=True)


def list_pak(unrealpak: Path, pak_path: Path) -> str:
    """Run `UnrealPak <pak> -List` and return its stdout."""
    result = subprocess.run(
        [str(unrealpak), str(pak_path.resolve()), "-List"],
        capture_output=True,
        text=True,
        check=False,
    )
    if result.returncode != 0:
        raise RuntimeError(
            f"UnrealPak -List failed (exit {result.returncode}) for {pak_path}:\n"
            f"STDOUT:\n{result.stdout}\nSTDERR:\n{result.stderr}"
        )
    return result.stdout


def build_classic_flavor(
    unrealpak: Path,
    base_metadata: dict,
    output_dir: Path,
    cooked_dir: Path | None,
    ue4ss_dll: Path | None,
    ue4ss_extra_dir: Path | None,
    compress: bool,
) -> Path:
    """Build dist/000-AstroneerArchipelago-Classic_P.pak."""
    metadata = dict(base_metadata)
    metadata["enable_ue4ss"] = True

    output_pak = output_dir / CLASSIC_PAK_NAME
    with tempfile.TemporaryDirectory(prefix="ap_astro_classic_") as tmp:
        stage_root = Path(tmp)
        write_metadata(metadata, stage_root / "metadata.json")

        cooked_count = 0
        if cooked_dir is not None:
            cooked_count = stage_cooked_assets(cooked_dir, stage_root)

        ue4ss_count = 0
        if ue4ss_dll is not None or ue4ss_extra_dir is not None:
            ue4ss_count = stage_ue4ss_files(stage_root, ue4ss_dll, ue4ss_extra_dir)

        run_unrealpak(unrealpak, stage_root, output_pak, compress=compress)

    print(
        f"[classic] Built {output_pak} "
        f"(metadata.json [enable_ue4ss=true], {cooked_count} cooked asset(s), "
        f"{ue4ss_count} UE4SS file(s))"
    )
    return output_pak


def build_rust_flavor(
    unrealpak: Path,
    base_metadata: dict,
    output_dir: Path,
    cooked_dir: Path | None,
    ue4ss_dll: Path | None,
    ue4ss_extra_dir: Path | None,
    compress: bool,
) -> tuple[Path, Path]:
    """Build dist/000-AstroneerArchipelago-Linux_P.pak and dist/AstroneerArchipelago-UE4SS.zip."""
    metadata = dict(base_metadata)
    metadata.pop("enable_ue4ss", None)

    output_pak = output_dir / RUST_PAK_NAME
    with tempfile.TemporaryDirectory(prefix="ap_astro_rust_") as tmp:
        stage_root = Path(tmp)
        write_metadata(metadata, stage_root / "metadata.json")

        cooked_count = 0
        if cooked_dir is not None:
            cooked_count = stage_cooked_assets(cooked_dir, stage_root)

        run_unrealpak(unrealpak, stage_root, output_pak, compress=compress)

    print(
        f"[rust]    Built {output_pak} "
        f"(metadata.json [enable_ue4ss stripped], {cooked_count} cooked asset(s))"
    )

    output_zip = output_dir / UE4SS_ZIP_NAME
    output_zip.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="ap_astro_ue4ss_") as tmp:
        ue4ss_stage = Path(tmp)
        ue4ss_count = stage_ue4ss_files(ue4ss_stage, ue4ss_dll, ue4ss_extra_dir)
        with zipfile.ZipFile(output_zip, "w", compression=zipfile.ZIP_DEFLATED) as zf:
            for src_abs, rel_posix in iter_staged_files(ue4ss_stage):
                zf.write(src_abs, arcname=rel_posix)

    dll_note = f"DLL: {ue4ss_dll}" if ue4ss_dll else "DLL not built yet (skeleton only)"
    print(
        f"[rust]    Built {output_zip} "
        f"({ue4ss_count} UE4SS file(s); {dll_note})"
    )
    return output_pak, output_zip


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Package Astroneer Archipelago mod (.pak + UE4SS sidecar)."
    )
    parser.add_argument(
        "--flavor",
        choices=("classic", "rust", "both"),
        default="both",
        help="Target modloader flavor (default: both).",
    )
    parser.add_argument(
        "--unrealpak",
        default=None,
        help=(
            "Path to UnrealPak binary. Defaults to $UE_ROOT/Engine/Binaries/Linux/UnrealPak."
        ),
    )
    parser.add_argument(
        "--metadata",
        type=Path,
        default=DEFAULT_METADATA,
        help=f"Path to source metadata.json (default: {DEFAULT_METADATA}).",
    )
    parser.add_argument(
        "--cooked-dir",
        type=Path,
        default=None,
        help="Optional directory containing cooked WindowsNoEditor assets (Astro/Content/...).",
    )
    parser.add_argument(
        "--ue4ss-dll",
        type=Path,
        default=None,
        help="Optional path to built UE4SS main.dll (auto-detected if omitted).",
    )
    parser.add_argument(
        "--ue4ss-extra-dir",
        type=Path,
        default=None,
        help="Optional directory of extra files to bundle under UE4SS/Mods/AstroneerArchipelago/.",
    )
    parser.add_argument(
        "--output-dir",
        type=Path,
        default=DEFAULT_OUTPUT_DIR,
        help=f"Output directory for packaged artifacts (default: {DEFAULT_OUTPUT_DIR}).",
    )
    parser.add_argument(
        "--no-compress",
        action="store_true",
        help="Disable UnrealPak -compress flag.",
    )
    parser.add_argument(
        "--list",
        action="store_true",
        help="Run `UnrealPak <pak> -List` after creating each .pak.",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    unrealpak = resolve_unrealpak(args.unrealpak)
    base_metadata = load_metadata(args.metadata)
    output_dir = args.output_dir.expanduser().resolve()
    output_dir.mkdir(parents=True, exist_ok=True)

    cooked_dir = args.cooked_dir.expanduser().resolve() if args.cooked_dir else None
    ue4ss_dll = (
        args.ue4ss_dll.expanduser().resolve()
        if args.ue4ss_dll
        else auto_detect_ue4ss_dll()
    )
    ue4ss_extra_dir = (
        args.ue4ss_extra_dir.expanduser().resolve() if args.ue4ss_extra_dir else None
    )
    compress = not args.no_compress

    created_paks: list[Path] = []
    if args.flavor in ("classic", "both"):
        created_paks.append(
            build_classic_flavor(
                unrealpak=unrealpak,
                base_metadata=base_metadata,
                output_dir=output_dir,
                cooked_dir=cooked_dir,
                ue4ss_dll=ue4ss_dll,
                ue4ss_extra_dir=ue4ss_extra_dir,
                compress=compress,
            )
        )

    if args.flavor in ("rust", "both"):
        rust_pak, _ = build_rust_flavor(
            unrealpak=unrealpak,
            base_metadata=base_metadata,
            output_dir=output_dir,
            cooked_dir=cooked_dir,
            ue4ss_dll=ue4ss_dll,
            ue4ss_extra_dir=ue4ss_extra_dir,
            compress=compress,
        )
        created_paks.append(rust_pak)

    if args.list:
        for pak in created_paks:
            print(f"\n=== UnrealPak -List: {pak.name} ===")
            print(list_pak(unrealpak, pak))

    return 0


if __name__ == "__main__":
    sys.exit(main())
