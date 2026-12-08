#!/usr/bin/env python3
"""Extract every mission's vanilla rewards from Astroneer's pakchunk0 into data/mission_rewards.json.

Reads each /Game/Missions/* UAstroMissionDataAsset (tagged, versioned property serialization) and records,
per missionId: item Rewards (item type -> count), ResearchRewards (blueprints) and ByteRewardValue.

Also writes apworld/astroneer/mission_rewards.py (the item rewards only), which the apworld uses to build one
"Care Package: <mission>" item per randomized mission, so the .apworld never needs the repo's data files.

Usage: python3 tools/extract_mission_rewards.py [--pak PATH] [--out data/mission_rewards.json]
"""
from __future__ import annotations

import argparse
import io
import json
import struct
import sys
from pathlib import Path
from typing import Any, Callable, Dict, List, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parent))
from extract_game_data import DEFAULT_PAK_PATH, PakReader, read_fstring  # noqa: E402

REPO_ROOT = Path(__file__).resolve().parent.parent


def u(fmt: str, s: io.BytesIO) -> Tuple[Any, ...]:
    return struct.unpack(fmt, s.read(struct.calcsize(fmt)))


class Package:
    def __init__(self, data: bytes) -> None:
        self.data = data
        s = io.BytesIO(data)
        _tag, legacy = u("<Ii", s)
        if legacy != -4:
            s.read(4)
        u("<ii", s)
        (nc,) = u("<i", s)
        s.seek(nc * 20, 1)
        u("<i", s)
        read_fstring(s)
        (flags,) = u("<I", s)
        name_count, name_off = u("<ii", s)
        if not (flags & 0x80000000):
            read_fstring(s)
        u("<ii", s)
        exp_count, exp_off, imp_count, imp_off = u("<iiii", s)
        s.seek(name_off)
        self.names: List[str] = []
        for _ in range(name_count):
            self.names.append(read_fstring(s))
            s.read(4)
        s.seek(imp_off)
        self.imports: List[Dict[str, Any]] = []
        for _ in range(imp_count):
            cp = self.fname(s)
            cn = self.fname(s)
            (outer,) = u("<i", s)
            on = self.fname(s)
            self.imports.append(dict(class_package=cp, class_name=cn, outer=outer, name=on))
        s.seek(exp_off)
        self.exports: List[Dict[str, Any]] = []
        for _ in range(exp_count):
            ci, _si, _ti, oi = u("<iiii", s)
            on = self.fname(s)
            u("<I", s)
            size, off = u("<qq", s)
            s.read(12 + 16 + 4 + 4 + 4 + 4 + 16)
            self.exports.append(dict(cls=ci, outer=oi, name=on, size=size, off=off))

    def fname(self, s: io.BytesIO) -> str:
        i, n = u("<ii", s)
        base = self.names[i]
        return base if n == 0 else f"{base}_{n - 1}"

    def object_path(self, idx: int) -> str | None:
        """Package index -> '/Game/...Asset.Class' style path for imports."""
        if idx == 0:
            return None
        if idx > 0:
            return self.exports[idx - 1]["name"]
        parts = []
        while idx < 0:
            imp = self.imports[-idx - 1]
            parts.append(imp["name"])
            idx = imp["outer"]
        parts.reverse()
        return ".".join(parts)

    def class_of(self, export: Dict[str, Any]) -> str | None:
        idx = export["cls"]
        if idx < 0:
            return self.imports[-idx - 1]["name"]
        if idx > 0:
            return self.exports[idx - 1]["name"]
        return None

    # ---- tagged property parsing ----

    def read_tag(self, s: io.BytesIO) -> Dict[str, Any] | None:
        name = self.fname(s)
        if name == "None":
            return None
        typ = self.fname(s)
        size, array_index = u("<ii", s)
        tag: Dict[str, Any] = dict(name=name, type=typ, size=size, index=array_index)
        if typ == "StructProperty":
            tag["struct"] = self.fname(s)
            s.read(16)
        elif typ == "BoolProperty":
            (tag["bool"],) = u("<B", s)
        elif typ in ("ByteProperty", "EnumProperty"):
            tag["enum"] = self.fname(s)
        elif typ in ("ArrayProperty", "SetProperty"):
            tag["inner"] = self.fname(s)
        elif typ == "MapProperty":
            tag["inner"] = self.fname(s)
            tag["value"] = self.fname(s)
        (has_guid,) = u("<B", s)
        if has_guid:
            s.read(16)
        return tag

    def read_props(self, s: io.BytesIO) -> Dict[str, Any]:
        props: Dict[str, Any] = {}
        while True:
            tag = self.read_tag(s)
            if tag is None:
                return props
            start = s.tell()
            try:
                value = self.read_value(s, tag)
            except Exception as ex:  # unknown layout: skip by size
                value = f"<unparsed {tag['type']}: {ex}>"
            s.seek(start + tag["size"])
            key = tag["name"] if tag["index"] == 0 else f"{tag['name']}[{tag['index']}]"
            props[key] = value

    def read_scalar(self, s: io.BytesIO, typ: str) -> Any:
        if typ in ("ObjectProperty", "ClassProperty"):
            (i,) = u("<i", s)
            return self.object_path(i)
        if typ == "IntProperty":
            return u("<i", s)[0]
        if typ == "FloatProperty":
            return u("<f", s)[0]
        if typ == "NameProperty":
            return self.fname(s)
        if typ == "BoolProperty":
            return bool(u("<B", s)[0])
        if typ == "StrProperty":
            return read_fstring(s)
        raise ValueError(f"unsupported scalar {typ}")

    def read_value(self, s: io.BytesIO, tag: Dict[str, Any]) -> Any:
        typ = tag["type"]
        if typ == "BoolProperty":
            return bool(tag["bool"])
        if typ == "StructProperty":
            return self.read_props(s)
        if typ == "ArrayProperty":
            (count,) = u("<i", s)
            inner = tag["inner"]
            if inner == "StructProperty":
                self.read_tag(s)  # inner struct tag
                return [self.read_props(s) for _ in range(count)]
            return [self.read_scalar(s, inner) for _ in range(count)]
        if typ == "MapProperty":
            (removed,) = u("<i", s)
            for _ in range(removed):
                self.read_scalar(s, tag["inner"])
            (count,) = u("<i", s)
            return [[self.read_scalar(s, tag["inner"]), self.read_scalar(s, tag["value"])] for _ in range(count)]
        if typ in ("EnumProperty", "ByteProperty") and tag.get("enum") not in (None, "None"):
            return self.fname(s)
        return self.read_scalar(s, typ)


def asset_path_of(object_path: str | None) -> str | None:
    """'/Game/Items/ItemTypes/Components/Battery.Battery_C' -> '/Game/Items/ItemTypes/Components/Battery'."""
    if not object_path:
        return None
    return object_path.split(".")[0]


def extract(pak_path: Path) -> Dict[str, Any]:
    missions_json = json.loads((REPO_ROOT / "data" / "missions.json").read_text(encoding="utf-8"))["missions"]
    result: Dict[str, Any] = {}
    with PakReader(pak_path) as pak:
        for entry in missions_json:
            pp = entry["pak_path"]
            data = pak.read_entry(pp) + pak.read_entry(pp[: -len(".uasset")] + ".uexp")
            pkg = Package(data)
            for export in pkg.exports:
                if pkg.class_of(export) != "AstroMissionDataAsset":
                    continue
                s = io.BytesIO(data)
                s.seek(export["off"])
                props = pkg.read_props(s)
                for mission in props.get("MissionsData", []) or []:
                    if not isinstance(mission, dict):
                        continue
                    mission_id = mission.get("MissionId") or mission.get("missionId")  # cooked data uses MissionId
                    if not mission_id:
                        continue
                    rewards = {}
                    for item, count in mission.get("Rewards", []) or []:
                        path = asset_path_of(item)
                        if path:
                            rewards[path] = rewards.get(path, 0) + int(count)
                    result[mission_id] = dict(
                        source=entry["game_path"],
                        rewards=dict(sorted(rewards.items())),
                        research_rewards=sorted(
                            p for p in (asset_path_of(x) for x in mission.get("ResearchRewards", []) or []) if p
                        ),
                        byte_reward=int(mission.get("ByteRewardValue", 0) or 0),
                    )
    return dict(sorted(result.items()))


def write_apworld_module(data: Dict[str, Any], path: Path) -> None:
    lines = [
        '"""Vanilla item rewards per mission (generated by tools/extract_mission_rewards.py - do not edit).',
        "",
        "missionId -> ((ItemType asset path, count), ...). Blueprint (research) rewards are deliberately absent:",
        'blueprints are separate Archipelago items."""',
        "",
        "from typing import Dict, Tuple",
        "",
        "MISSION_ITEM_REWARDS: Dict[str, Tuple[Tuple[str, int], ...]] = {",
    ]
    for mission_id, info in data.items():
        if not info["rewards"]:
            continue
        entries = ", ".join(f"({asset!r}, {count})" for asset, count in info["rewards"].items())
        lines.append(f"    {mission_id!r}: ({entries},),")
    lines.append("}")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--pak", type=Path, default=Path(DEFAULT_PAK_PATH))
    ap.add_argument("--out", type=Path, default=REPO_ROOT / "data" / "mission_rewards.json")
    args = ap.parse_args()
    data = extract(args.pak)
    args.out.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    write_apworld_module(data, REPO_ROOT / "apworld" / "astroneer" / "mission_rewards.py")
    with_items = sum(1 for m in data.values() if m["rewards"])
    print(f"{len(data)} missions, {with_items} with item rewards -> {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
