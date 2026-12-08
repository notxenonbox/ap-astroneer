#!/usr/bin/env python3
"""Package apworld/astroneer/ into dist/astroneer.apworld.

Validates:
  - apworld/astroneer/archipelago.json exists and is valid JSON with required keys.
  - mod/ue4ss/data/id_manifest.json matches game_data.export_id_manifest()
    (pass --sync-manifest to regenerate the manifest if out of date).

Outputs a deterministic ZIP archive with top-level `astroneer/` entries,
matching Archipelago's official `.apworld` format and excluding `__pycache__`
and compiled bytecode (`*.pyc`, `*.pyo`).
"""

from __future__ import annotations

import argparse
import importlib.util
import json
import sys
import zipfile
from pathlib import Path
from typing import Any, Dict, List


REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_SOURCE_DIR = REPO_ROOT / "apworld" / "astroneer"
DEFAULT_OUTPUT_PATH = REPO_ROOT / "dist" / "astroneer.apworld"
DEFAULT_MANIFEST_PATH = REPO_ROOT / "mod" / "ue4ss" / "data" / "id_manifest.json"

REQUIRED_ARCHIPELAGO_JSON_KEYS = (
    "game",
    "authors",
    "minimum_ap_version",
    "world_version",
)

EXCLUDED_DIR_NAMES = {"__pycache__", ".pytest_cache", ".mypy_cache"}
EXCLUDED_SUFFIXES = {".pyc", ".pyo"}
EXCLUDED_FILE_NAMES = {".DS_Store", "Thumbs.db"}


def load_game_data_module(source_dir: Path) -> Any:
    """Load game_data.py directly without importing BaseClasses or worlds."""
    game_data_path = source_dir / "game_data.py"
    if not game_data_path.is_file():
        raise FileNotFoundError(f"game_data.py not found at '{game_data_path}'")

    module_name = "_ap_astroneer_build_game_data"
    spec = importlib.util.spec_from_file_location(module_name, game_data_path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"Unable to load module spec from '{game_data_path}'")

    module = importlib.util.module_from_spec(spec)
    sys.modules[module_name] = module
    try:
        spec.loader.exec_module(module)
    finally:
        sys.modules.pop(module_name, None)
    return module


def validate_archipelago_json(source_dir: Path) -> Dict[str, Any]:
    """Ensure archipelago.json exists, parses as a JSON object, and has required fields."""
    meta_path = source_dir / "archipelago.json"
    if not meta_path.is_file():
        raise FileNotFoundError(f"Missing required manifest: '{meta_path}'")

    try:
        data = json.loads(meta_path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        raise ValueError(f"Invalid JSON in '{meta_path}': {exc}") from exc

    if not isinstance(data, dict):
        raise ValueError(f"'{meta_path}' must contain a JSON object")

    missing = [key for key in REQUIRED_ARCHIPELAGO_JSON_KEYS if key not in data]
    if missing:
        raise ValueError(
            f"'{meta_path}' is missing required keys: {', '.join(missing)}"
        )

    if data.get("game") != "Astroneer":
        raise ValueError(
            f"'{meta_path}' expected game='Astroneer', got {data.get('game')!r}"
        )

    return data


def verify_or_sync_id_manifest(
    source_dir: Path,
    manifest_path: Path,
    sync_manifest: bool = False,
) -> bool:
    """Verify mod/ue4ss/data/id_manifest.json matches game_data.export_id_manifest().

    Returns True if the manifest was updated, False if it already matched.
    """
    game_data = load_game_data_module(source_dir)
    expected: Dict[str, Any] = game_data.export_id_manifest()

    if manifest_path.is_file():
        try:
            current = json.loads(manifest_path.read_text(encoding="utf-8"))
        except json.JSONDecodeError as exc:
            if not sync_manifest:
                raise ValueError(
                    f"Invalid JSON in '{manifest_path}': {exc}. "
                    "Re-run with --sync-manifest to regenerate it."
                ) from exc
            current = None

        if current == expected:
            return False

        if not sync_manifest:
            raise ValueError(
                f"ID manifest '{manifest_path}' is out of sync with "
                "apworld/astroneer/game_data.py. "
                "Re-run with --sync-manifest to update it."
            )
    elif not sync_manifest:
        raise FileNotFoundError(
            f"ID manifest not found at '{manifest_path}'. "
            "Re-run with --sync-manifest to generate it."
        )

    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    manifest_path.write_text(
        json.dumps(expected, indent=2) + "\n",
        encoding="utf-8",
    )
    return True


def collect_apworld_files(source_dir: Path) -> List[Path]:
    """Return sorted relative file paths to include in the .apworld archive."""
    if not source_dir.is_dir():
        raise FileNotFoundError(f"APWorld source directory not found: '{source_dir}'")

    files: List[Path] = []
    for path in source_dir.rglob("*"):
        if not path.is_file():
            continue
        rel = path.relative_to(source_dir)
        if any(part in EXCLUDED_DIR_NAMES for part in rel.parts):
            continue
        if path.suffix in EXCLUDED_SUFFIXES or path.name in EXCLUDED_FILE_NAMES:
            continue
        files.append(rel)

    files.sort(key=lambda p: p.as_posix())
    return files


def build_apworld(
    source_dir: Path = DEFAULT_SOURCE_DIR,
    output_path: Path = DEFAULT_OUTPUT_PATH,
    manifest_path: Path = DEFAULT_MANIFEST_PATH,
    sync_manifest: bool = False,
) -> Path:
    """Validate inputs and package apworld/astroneer/ into a .apworld ZIP archive."""
    meta = validate_archipelago_json(source_dir)
    synced = verify_or_sync_id_manifest(
        source_dir=source_dir,
        manifest_path=manifest_path,
        sync_manifest=sync_manifest,
    )

    files = collect_apworld_files(source_dir)
    if not files:
        raise RuntimeError(f"No files found to package in '{source_dir}'")

    top_dir = source_dir.name
    output_path.parent.mkdir(parents=True, exist_ok=True)

    with zipfile.ZipFile(
        output_path,
        mode="w",
        compression=zipfile.ZIP_DEFLATED,
        compresslevel=9,
    ) as zf:
        for rel in files:
            arcname = f"{top_dir}/{rel.as_posix()}"
            zf.write(source_dir / rel, arcname=arcname)

    archive_size = output_path.stat().st_size
    manifest_status = "synced" if synced else "verified in sync"
    print(
        f"Built {output_path} "
        f"(game={meta['game']}, version={meta['world_version']}, "
        f"manifest={manifest_status})"
    )
    print("Archive contents:")
    with zipfile.ZipFile(output_path, mode="r") as zf:
        for info in zf.infolist():
            print(
                f"  {info.filename:<40} "
                f"{info.file_size:>8} B -> {info.compress_size:>8} B"
            )
    print(f"Total archive size: {archive_size:,} bytes ({archive_size / 1024:.2f} KiB)")
    return output_path


def parse_args(argv: List[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Build dist/astroneer.apworld and validate APWorld metadata/manifests."
    )
    parser.add_argument(
        "--source",
        type=Path,
        default=DEFAULT_SOURCE_DIR,
        help=f"APWorld package directory (default: {DEFAULT_SOURCE_DIR})",
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=DEFAULT_OUTPUT_PATH,
        help=f"Output .apworld path (default: {DEFAULT_OUTPUT_PATH})",
    )
    parser.add_argument(
        "--manifest",
        type=Path,
        default=DEFAULT_MANIFEST_PATH,
        help=f"C++ mod ID manifest path (default: {DEFAULT_MANIFEST_PATH})",
    )
    parser.add_argument(
        "--sync-manifest",
        action="store_true",
        help="Regenerate mod/ue4ss/data/id_manifest.json if out of date.",
    )
    return parser.parse_args(argv)


def main(argv: List[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        build_apworld(
            source_dir=args.source.resolve(),
            output_path=args.output.resolve(),
            manifest_path=args.manifest.resolve(),
            sync_manifest=args.sync_manifest,
        )
    except Exception as exc:  # noqa: BLE001
        print(f"Error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
