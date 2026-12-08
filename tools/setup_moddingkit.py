#!/usr/bin/env python3
"""Prepares an AstroTechies ModdingKit checkout for building the mod's assets. Safe to run repeatedly.

    python3 tools/setup_moddingkit.py <ModdingKit dir>

It makes the same changes as mod/editor/moddingkit.patch (against ModdingKit c97bfc8, "update for
1.45.1.0"), but by content, so it also works on other ModdingKit versions:

1. Astro.uproject: registers the ArchipelagoEditorTools editor module.
2. Source/AstroEditor.Target.cs: adds ArchipelagoEditorTools to ExtraModuleNames.
3. Source/Astro.Target.cs, Source/AstroEditor.Target.cs: disable the ModDeployer plugin on Linux, where
   it does not build. Windows is unaffected.
4. Source/ArchipelagoEditorTools: links (Linux/macOS) or copies (Windows) the module source from
   mod/editor/ArchipelagoEditorTools in this repository.
"""

from __future__ import annotations

import json
import os
import shutil
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
MODULE = "ArchipelagoEditorTools"
MODULE_SRC = REPO_ROOT / "mod" / "editor" / MODULE


def read_text(path: Path) -> tuple[str, str]:
    """Returns (text, BOM) so files are written back the way they were."""
    raw = path.read_text(encoding="utf-8")
    bom = "﻿" if raw.startswith("﻿") else ""
    return raw[len(bom):], bom


def patch_uproject(kit: Path) -> bool:
    path = kit / "Astro.uproject"
    text, bom = read_text(path)
    project = json.loads(text)
    modules = project.setdefault("Modules", [])
    if any(m.get("Name") == MODULE for m in modules):
        return False
    modules.append({"Name": MODULE, "Type": "Editor", "LoadingPhase": "Default"})
    path.write_text(bom + json.dumps(project, indent="\t") + "\n", encoding="utf-8")
    return True


def patch_editor_target(kit: Path) -> bool:
    path = kit / "Source" / "AstroEditor.Target.cs"
    text, bom = read_text(path)
    if f'"{MODULE}"' in text:
        return False
    marker = '"Terrain2"'
    if marker not in text:
        raise SystemExit(f"{path}: cannot find {marker} in ExtraModuleNames; add \"{MODULE}\" by hand.")
    text = text.replace(marker, f'{marker},\n\t\t\t"{MODULE}"', 1)
    path.write_text(bom + text, encoding="utf-8")
    return True


def disable_moddeployer_on_linux(kit: Path) -> list[str]:
    changed = []
    for name in ("Astro.Target.cs", "AstroEditor.Target.cs"):
        path = kit / "Source" / name
        text, bom = read_text(path)
        if "//DisablePlugins.Add(\"ModDeployer\");" in text:
            text = text.replace("//DisablePlugins.Add(\"ModDeployer\");", "DisablePlugins.Add(\"ModDeployer\");", 1)
            path.write_text(bom + text, encoding="utf-8")
            changed.append(name)
    return changed


def install_module(kit: Path) -> str:
    dest = kit / "Source" / MODULE
    if os.name != "nt":
        if dest.is_symlink() and dest.resolve() == MODULE_SRC.resolve():
            return "already linked"
        if dest.is_symlink() or dest.is_file():
            dest.unlink()
        elif dest.is_dir():
            shutil.rmtree(dest)
        dest.symlink_to(MODULE_SRC, target_is_directory=True)
        return "linked"
    # Windows: symlinks need admin or developer mode, so keep a copy in sync instead.
    if dest.exists():
        shutil.rmtree(dest)
    shutil.copytree(MODULE_SRC, dest)
    return "copied"


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    kit = Path(sys.argv[1]).expanduser().resolve()
    if not (kit / "Astro.uproject").is_file():
        print(f"error: {kit} does not contain Astro.uproject (is it the ModdingKit?)", file=sys.stderr)
        return 1
    notes = []
    if patch_uproject(kit):
        notes.append("Astro.uproject: added module")
    if patch_editor_target(kit):
        notes.append("AstroEditor.Target.cs: added module")
    for name in disable_moddeployer_on_linux(kit):
        notes.append(f"{name}: ModDeployer disabled on Linux")
    notes.append(f"Source/{MODULE}: {install_module(kit)}")
    print("ModdingKit ready: " + "; ".join(notes))
    return 0


if __name__ == "__main__":
    sys.exit(main())
