#!/usr/bin/env python3
"""Extract structured Astroneer game data from an unencrypted UE 4.27 Pak v11 archive.

Generates:
  - data/items.json
  - data/missions.json
  - data/world.json

Usage:
  python3 tools/extract_game_data.py [--pak PATH] [--out DIR]
"""

from __future__ import annotations

import argparse
import io
import json
import os
import re
import struct
import zlib
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path
from typing import Any, BinaryIO

DEFAULT_PAK_PATH = (
    Path(os.environ.get("GAME_DIR", "~/.local/share/Steam/steamapps/common/ASTRONEER")).expanduser()
    / "Astro/Content/Paks/pakchunk0-WindowsNoEditor.pak"
)
DEFAULT_OUT_DIR = Path(__file__).resolve().parent.parent / "data"

PAK_MAGIC = 0x5A6F12E1
UASSET_MAGIC = 0x9E2A83C1


def read_fstring(stream: BinaryIO) -> str:
    """Read a UE4 FString (int32 length prefix, UTF-8 or UTF-16LE)."""
    raw_len = stream.read(4)
    if len(raw_len) < 4:
        raise EOFError("Unexpected EOF reading FString length")
    (length,) = struct.unpack("<i", raw_len)
    if length == 0:
        return ""
    if length < 0:
        byte_count = -length * 2
        raw = stream.read(byte_count)
        if len(raw) < byte_count:
            raise EOFError("Unexpected EOF reading UTF-16 FString")
        return raw.decode("utf-16-le", errors="replace").rstrip("\x00")
    raw = stream.read(length)
    if len(raw) < length:
        raise EOFError("Unexpected EOF reading UTF-8 FString")
    return raw.decode("utf-8", errors="replace").rstrip("\x00")


@dataclass
class PakEntry:
    path: str
    offset: int
    compressed_size: int
    uncompressed_size: int
    compression_method_index: int
    compression_method_name: str
    encrypted: bool
    compression_block_size: int
    compression_blocks_count: int
    header_size: int
    blocks: list[tuple[int, int]]


class PakReader:
    """Reader for unencrypted Unreal Engine 4.27 Pak v11 archives."""

    def __init__(self, pak_path: Path) -> None:
        self.pak_path = pak_path
        self._fh = pak_path.open("rb")
        self.version: int = 0
        self.encrypted_index: bool = False
        self.mount_point: str = ""
        self.compression_methods: list[str] = []
        self.entries: dict[str, PakEntry] = {}
        self.compression_stats: dict[str, int] = defaultdict(int)
        self.encrypted_entry_count: int = 0
        self.unsupported_compression_entries: list[str] = []
        self._parse_index()

    def close(self) -> None:
        self._fh.close()

    def __enter__(self) -> PakReader:
        return self

    def __exit__(self, *_: Any) -> None:
        self.close()

    def _parse_index(self) -> None:
        file_size = os.path.getsize(self.pak_path)
        tail_size = min(512, file_size)
        self._fh.seek(file_size - tail_size)
        tail = self._fh.read(tail_size)
        magic_bytes = struct.pack("<I", PAK_MAGIC)
        magic_pos = tail.rfind(magic_bytes)
        if magic_pos == -1:
            raise ValueError(f"Could not locate UE4 Pak magic in {self.pak_path}")

        footer_start = file_size - tail_size + magic_pos - 17
        self._fh.seek(footer_start)
        _guid = self._fh.read(16)
        (enc_flag,) = struct.unpack("<B", self._fh.read(1))
        self.encrypted_index = bool(enc_flag)
        magic, version, index_offset, index_size = struct.unpack("<IIQQ", self._fh.read(24))
        if magic != PAK_MAGIC:
            raise ValueError(f"Invalid Pak magic: {hex(magic)}")
        self.version = version
        if self.version != 11:
            raise ValueError(f"Unsupported Pak version {self.version} (expected 11)")
        if self.encrypted_index:
            raise ValueError("Pak index is encrypted; AES key required")

        _index_hash = self._fh.read(20)
        rem = self._fh.read()
        self.compression_methods = []
        for i in range(0, len(rem), 32):
            chunk = rem[i : i + 32]
            name = chunk.split(b"\x00", 1)[0].decode("ascii", errors="replace")
            if name:
                self.compression_methods.append(name)

        # Primary index
        self._fh.seek(index_offset)
        self.mount_point = read_fstring(self._fh)
        _num_entries, _path_hash_seed = struct.unpack("<IQ", self._fh.read(12))

        (has_path_hash,) = struct.unpack("<I", self._fh.read(4))
        if has_path_hash:
            self._fh.read(16 + 20)  # offset, size, sha1

        (has_full_dir,) = struct.unpack("<I", self._fh.read(4))
        if not has_full_dir:
            raise ValueError("Pak v11 archive does not contain FullDirectoryIndex")
        fd_offset, fd_size = struct.unpack("<qq", self._fh.read(16))
        _fd_hash = self._fh.read(20)

        (enc_entries_size,) = struct.unpack("<I", self._fh.read(4))
        enc_entries_buf = self._fh.read(enc_entries_size)

        # Full directory index
        self._fh.seek(fd_offset)
        fd_stream = io.BytesIO(self._fh.read(fd_size))
        (dir_count,) = struct.unpack("<I", fd_stream.read(4))

        for _ in range(dir_count):
            dir_name = read_fstring(fd_stream)
            (file_count,) = struct.unpack("<I", fd_stream.read(4))
            for _ in range(file_count):
                file_name = read_fstring(fd_stream)
                (encoded_offset,) = struct.unpack("<i", fd_stream.read(4))
                full_path = (dir_name + file_name).lstrip("/")
                if encoded_offset < 0:
                    continue
                entry = self._decode_entry(full_path, enc_entries_buf, encoded_offset)
                self.entries[full_path] = entry
                self.compression_stats[entry.compression_method_name] += 1
                if entry.encrypted:
                    self.encrypted_entry_count += 1
                if entry.compression_method_name not in ("None", "Zlib"):
                    self.unsupported_compression_entries.append(full_path)

    def _method_name(self, method_index: int) -> str:
        if method_index == 0:
            return "None"
        idx = method_index - 1
        if 0 <= idx < len(self.compression_methods):
            return self.compression_methods[idx]
        return f"Unknown({method_index})"

    def _decode_entry(self, path: str, buf: bytes, pos: int) -> PakEntry:
        (flags,) = struct.unpack_from("<I", buf, pos)
        pos += 4

        comp_block_size_bits = flags & 0x3F
        comp_blocks_count = (flags >> 6) & 0xFFFF
        encrypted = bool((flags >> 22) & 1)
        comp_method = (flags >> 23) & 0x3F
        is_size_32 = bool((flags >> 29) & 1)
        is_uncomp_32 = bool((flags >> 30) & 1)
        is_offset_32 = bool((flags >> 31) & 1)

        if comp_block_size_bits == 0x3F:
            (comp_block_size,) = struct.unpack_from("<I", buf, pos)
            pos += 4
        else:
            comp_block_size = comp_block_size_bits << 11

        if is_offset_32:
            (offset,) = struct.unpack_from("<I", buf, pos)
            pos += 4
        else:
            (offset,) = struct.unpack_from("<Q", buf, pos)
            pos += 8

        if is_uncomp_32:
            (uncomp_size,) = struct.unpack_from("<I", buf, pos)
            pos += 4
        else:
            (uncomp_size,) = struct.unpack_from("<Q", buf, pos)
            pos += 8

        if comp_method != 0:
            if is_size_32:
                (comp_size,) = struct.unpack_from("<I", buf, pos)
                pos += 4
            else:
                (comp_size,) = struct.unpack_from("<Q", buf, pos)
                pos += 8
        else:
            comp_size = uncomp_size

        # Serialized FPakEntry header size before payload in pak v11:
        # Offset(8) + Size(8) + UncompressedSize(8) + CompressionMethodIndex(4) +
        # Hash(20) + [if compressed: BlockCount(4) + Blocks(16 * N)] + Flags(1) + CompressionBlockSize(4)
        header_size = 53
        if comp_method != 0:
            header_size += 4 + 16 * comp_blocks_count

        blocks: list[tuple[int, int]] = []
        if comp_blocks_count > 0:
            if comp_blocks_count == 1 and not encrypted:
                blocks.append((header_size, header_size + comp_size))
            else:
                cur = header_size
                for _ in range(comp_blocks_count):
                    (bsize,) = struct.unpack_from("<I", buf, pos)
                    pos += 4
                    blocks.append((cur, cur + bsize))
                    cur += bsize
                    if encrypted:
                        cur = (cur + 15) & ~15

        return PakEntry(
            path=path,
            offset=offset,
            compressed_size=comp_size,
            uncompressed_size=uncomp_size,
            compression_method_index=comp_method,
            compression_method_name=self._method_name(comp_method),
            encrypted=encrypted,
            compression_block_size=comp_block_size,
            compression_blocks_count=comp_blocks_count,
            header_size=header_size,
            blocks=blocks,
        )

    def read_entry(self, path: str) -> bytes:
        entry = self.entries[path]
        if entry.encrypted:
            raise ValueError(f"Entry is encrypted: {path}")
        if entry.compression_method_name == "None":
            self._fh.seek(entry.offset + entry.header_size)
            return self._fh.read(entry.uncompressed_size)
        if entry.compression_method_name == "Zlib":
            out = bytearray()
            for start, end in entry.blocks:
                self._fh.seek(entry.offset + start)
                chunk = self._fh.read(end - start)
                out.extend(zlib.decompress(chunk))
            return bytes(out)
        raise ValueError(
            f"Unsupported compression method {entry.compression_method_name!r} for {path}"
        )


def parse_uasset_summary_and_names(data: bytes) -> dict[str, Any]:
    """Parse FPackageFileSummary and NameMap from a UE 4.27 .uasset binary."""
    stream = io.BytesIO(data)
    (tag,) = struct.unpack("<I", stream.read(4))
    if tag != UASSET_MAGIC:
        raise ValueError(f"Invalid UAsset magic: {hex(tag)}")

    (legacy_ver,) = struct.unpack("<i", stream.read(4))
    if legacy_ver != -4:
        stream.read(4)  # LegacyUE3Version
    file_ver_ue4, file_ver_lic = struct.unpack("<ii", stream.read(8))
    (num_custom_versions,) = struct.unpack("<i", stream.read(4))
    stream.seek(num_custom_versions * 20, io.SEEK_CUR)
    (total_header_size,) = struct.unpack("<i", stream.read(4))
    folder_name = read_fstring(stream)
    (package_flags,) = struct.unpack("<I", stream.read(4))
    name_count, name_offset = struct.unpack("<ii", stream.read(8))

    stream.seek(name_offset)
    names: list[str] = []
    for _ in range(name_count):
        name = read_fstring(stream)
        stream.read(4)  # NonCasePreservingHash (u16) + CasePreservingHash (u16)
        names.append(name)

    return {
        "legacy_file_version": legacy_ver,
        "file_version_ue4": file_ver_ue4,
        "file_version_licensee": file_ver_lic,
        "total_header_size": total_header_size,
        "folder_name": folder_name,
        "package_flags": package_flags,
        "name_count": name_count,
        "names": names,
    }


def parse_string_table_uexp(data: bytes) -> tuple[str, dict[str, str]]:
    """Parse a UE4 UStringTable .uexp payload into (namespace, {key: text})."""
    stream = io.BytesIO(data)
    # 8-byte None FName + 4-byte flags/padding before TableNamespace FString
    stream.seek(12)
    namespace = read_fstring(stream)
    (count,) = struct.unpack("<i", stream.read(4))
    entries: dict[str, str] = {}
    for _ in range(count):
        key = read_fstring(stream)
        val = read_fstring(stream)
        entries[key] = val
    return namespace, entries


def extract_game_refs(names: list[str], self_package: str | None = None) -> list[str]:
    """Extract sorted /Game/... asset references from a UAsset name table."""
    refs = []
    for n in names:
        if n.startswith("/Game/"):
            if self_package and n == self_package:
                continue
            refs.append(n)
    return sorted(set(refs))


def extract_class_refs(names: list[str], self_stem: str | None = None) -> list[str]:
    """Extract sorted *_C Blueprint class references (excluding Default__* and self)."""
    classes = []
    self_cls = f"{self_stem}_C" if self_stem else None
    for n in names:
        if n.endswith("_C") and not n.startswith("Default__") and n != self_cls:
            classes.append(n)
    return sorted(set(classes))


def extract_uexp_ascii_strings(data: bytes, min_len: int = 4) -> list[str]:
    """Extract readable ASCII strings from a .uexp binary."""
    pattern = re.compile(rb"[\x20-\x7e]{" + str(min_len).encode() + rb",}")
    seen: set[str] = set()
    result: list[str] = []
    for match in pattern.finditer(data):
        s = match.group(0).decode("ascii", errors="ignore").strip()
        if s and s not in seen:
            seen.add(s)
            result.append(s)
    return result


def build_pak_metadata(pak: PakReader) -> dict[str, Any]:
    return {
        "pak_path": "<GAME_DIR>/Astro/Content/Paks/" + pak.pak_path.name,  # no machine-specific paths in data/
        "pak_version": pak.version,
        "mount_point": pak.mount_point,
        "encrypted_index": pak.encrypted_index,
        "total_entries": len(pak.entries),
        "compression_methods_registered": pak.compression_methods,
        "compression_stats": dict(sorted(pak.compression_stats.items())),
        "encrypted_entries": pak.encrypted_entry_count,
        "unsupported_compression_entries": len(pak.unsupported_compression_entries),
    }


def extract_items(pak: PakReader) -> dict[str, Any]:
    item_types_prefix = "Astro/Content/Items/ItemTypes/"
    item_type_paths = sorted(
        p for p in pak.entries if p.startswith(item_types_prefix) and p.endswith(".uasset")
    )

    by_category: dict[str, list[dict[str, str]]] = defaultdict(list)
    for path in item_type_paths:
        rel = path[len(item_types_prefix) :]
        parts = rel.split("/")
        category = "/".join(parts[:-1]) if len(parts) > 1 else "_root"
        stem = Path(parts[-1]).stem
        game_path = "/Game/Items/ItemTypes/" + rel[: -len(".uasset")]
        by_category[category].append(
            {
                "name": stem,
                "game_path": game_path,
                "pak_path": path,
            }
        )

    # Key ItemLists to parse
    key_item_list_paths: list[str] = [
        "Astro/Content/Items/ItemTypes/BaseGameInitialKnownItemList.uasset",
        "Astro/Content/Items/ItemTypes/MasterItemList.uasset",
        "Astro/Content/Items/ItemLists/BackpackPrinterItemList.uasset",
        "Astro/Content/Items/ItemLists/T1PrinterItemList.uasset",
        "Astro/Content/Items/ItemLists/T2PrinterItemList.uasset",
        "Astro/Content/Items/ItemLists/T3PrinterItemList_CreativeMode.uasset",
        "Astro/Content/Items/ItemLists/ResearchablesList.uasset",
        "Astro/Content/U32_Expansion/Items/HackedCatalog/InitialHackedItemList.uasset",
    ]
    # Add all CatalogCategories/*
    catalog_cat_paths = sorted(
        p
        for p in pak.entries
        if p.startswith("Astro/Content/Items/ItemTypes/CatalogCategories/")
        and p.endswith(".uasset")
    )
    key_item_list_paths.extend(catalog_cat_paths)

    parsed_lists: dict[str, Any] = {}
    for path in key_item_list_paths:
        stem = Path(path).stem
        if path not in pak.entries:
            parsed_lists[stem] = {"pak_path": path, "error": "Not found in pak"}
            continue
        entry = pak.entries[path]
        try:
            raw = pak.read_entry(path)
            uasset = parse_uasset_summary_and_names(raw)
            self_pkg = "/Game/" + path[len("Astro/Content/") : -len(".uasset")]
            game_refs = extract_game_refs(uasset["names"], self_package=self_pkg)
            class_refs = extract_class_refs(uasset["names"], self_stem=stem)
            entry_obj: dict[str, Any] = {
                "pak_path": path,
                "game_path": self_pkg,
                "compression": entry.compression_method_name,
                "uncompressed_size": entry.uncompressed_size,
                "name_count": uasset["name_count"],
                "item_references": game_refs,
                "class_references": class_refs,
            }
            if "/CatalogCategories/" in path:
                entry_obj["names"] = uasset["names"]
                uexp_path = path[: -len(".uasset")] + ".uexp"
                if uexp_path in pak.entries:
                    entry_obj["uexp_strings"] = extract_uexp_ascii_strings(
                        pak.read_entry(uexp_path), min_len=3
                    )
            parsed_lists[stem] = entry_obj
        except Exception as exc:
            parsed_lists[stem] = {
                "pak_path": path,
                "compression": entry.compression_method_name,
                "error": str(exc),
            }

    return {
        "metadata": build_pak_metadata(pak),
        "item_types_total": len(item_type_paths),
        "item_types_by_category": {k: by_category[k] for k in sorted(by_category)},
        "item_lists": parsed_lists,
    }


def extract_missions(pak: PakReader) -> dict[str, Any]:
    # Load all StringTables under Globals/StringTables/ to resolve titles, descriptions, and objectives
    string_tables: dict[str, dict[str, str]] = {}
    st_paths = sorted(
        p
        for p in pak.entries
        if p.startswith("Astro/Content/Globals/StringTables/") and p.endswith(".uexp")
    )
    for st_path in st_paths:
        try:
            ns, table = parse_string_table_uexp(pak.read_entry(st_path))
            string_tables[ns or Path(st_path).stem] = table
        except Exception:
            pass

    all_mission_strings: dict[str, str] = {}
    for table in string_tables.values():
        all_mission_strings.update(table)

    mission_prefix = "Astro/Content/Missions/"
    mission_paths = sorted(
        p for p in pak.entries if p.startswith(mission_prefix) and p.endswith(".uasset")
    )

    # Heuristic patterns for mission IDs in UAsset name tables
    skip_exact = {
        "None",
        "Class",
        "Package",
        "Object",
        "Engine",
        "StringTable",
        "Missions",
        "MissionsData",
        "MissionId",
        "MissionCatagory",
        "MissionLogPriority",
        "MissionVersion",
        "NextMissions",
        "PrerequisitMissions",
        "Objectives",
        "ObjectiveType",
        "Rewards",
        "ResearchRewards",
        "PlayFabRewards",
        "PlayFabRewardsDisplayNames",
        "AchievementReward",
        "ByteRewardValue",
        "DeliveryType",
        "KeyItemDeliveryType",
        "KeyItemType",
        "TargetType",
        "TargetTypeList",
        "SecondaryTargetType",
        "SecondaryTargetTypeList",
        "Title",
        "Description",
        "Decription",
        "Planet",
        "Event",
        "Value",
        "StartingValue",
        "ProgressType",
        "ProgressNotifyThreshold",
        "CustomTag",
        "ThemeName",
        "NavpointGroup",
        "DeactivateNavpointGroupOnRemoval",
        "NotificationColor",
        "NotificationIcon",
        "IsEventMission",
        "ItemCatalogData",
        "ResearchSubjectDefinition",
        "AstroMissionData",
        "AstroMissionDataAsset",
        "AstroMissionObjective",
        "BlueprintGeneratedClass",
        "Default__AstroMissionDataAsset",
        "EngagementStateToSetOnActivation",
        "RequiresGlitchWalkersEntitlement",
        "RequiresMegatechEntitlement",
        "Starter",
    }
    mission_id_re = re.compile(
        r"^(?:"
        r"Trailhead\d+[_-].+|"
        r"Mission[_-].+|"
        r"[A-Za-z]+_\d+(?:\.\d+)*[a-z]?|"
        r"Snail.+|Rail.+|Chronos.+|LTE.+|PreExpansion.+|GW_.+|"
        r"Automation.+|Power.+|Research.+|Crafting.+|Exploration.+|"
        r"Vehicle.+|Hoverboard.+|VTOL.+|EXO.+"
        r")$"
    )
    st_key_re = re.compile(
        r"^(?:Missions|Snails|Rails|Chronos|PreExpansion\d+|AnniversaryLTE|ItemDriveLTEs_Missions)_[A-Za-z0-9_.\-]+$"
    )

    missions_data: list[dict[str, Any]] = []
    for path in mission_paths:
        stem = Path(path).stem
        entry = pak.entries[path]
        record: dict[str, Any] = {
            "name": stem,
            "pak_path": path,
            "game_path": "/Game/Missions/" + path[len(mission_prefix) : -len(".uasset")],
            "compression": entry.compression_method_name,
            "uncompressed_size": entry.uncompressed_size,
        }
        try:
            uasset = parse_uasset_summary_and_names(pak.read_entry(path))
            names = uasset["names"]
            self_pkg = record["game_path"]

            objective_types = sorted(
                {n for n in names if n.startswith("EAstroMissionObjectiveType::")}
            )
            planets = sorted(
                {
                    n
                    for n in names
                    if n.startswith("EPlanetIdentifier::") and n != "EPlanetIdentifier::None"
                }
            )
            achievements = sorted(
                {
                    n
                    for n in names
                    if n.startswith("EAstroAchievementKeys::")
                    and n != "EAstroAchievementKeys::COUNT"
                }
            )
            referenced_assets = extract_game_refs(names, self_package=self_pkg)

            # Candidate mission IDs from NameMap
            candidate_ids = []
            for n in names:
                if (
                    n in skip_exact
                    or n == stem
                    or n.startswith("/")
                    or n.startswith("Default__")
                    or n.startswith("E") and "::" in n
                    or n.endswith("Property")
                    or n.endswith("_C")
                    or n.startswith("b") and len(n) > 1 and n[1].isupper()
                ):
                    continue
                if mission_id_re.match(n):
                    candidate_ids.append(n)

            # Extract string table keys & resolved strings from .uexp
            uexp_path = path[: -len(".uasset")] + ".uexp"
            st_keys: list[str] = []
            resolved_strings: dict[str, str] = {}
            if uexp_path in pak.entries:
                uexp_raw = pak.read_entry(uexp_path)
                for s in extract_uexp_ascii_strings(uexp_raw, min_len=6):
                    if st_key_re.match(s) or s in all_mission_strings:
                        if s not in st_keys:
                            st_keys.append(s)
                        if s in all_mission_strings:
                            resolved_strings[s] = all_mission_strings[s]

            record.update(
                {
                    "name_count": uasset["name_count"],
                    "mission_ids": sorted(set(candidate_ids)),
                    "objective_types": objective_types,
                    "planets": planets,
                    "achievements": achievements,
                    "referenced_assets": referenced_assets,
                    "string_table_keys": st_keys,
                    "resolved_strings": resolved_strings,
                }
            )
        except Exception as exc:
            record["error"] = str(exc)

        missions_data.append(record)

    return {
        "metadata": build_pak_metadata(pak),
        "mission_files_total": len(mission_paths),
        "string_table_entries_loaded": len(all_mission_strings),
        "missions": missions_data,
    }


def extract_world(pak: PakReader) -> dict[str, Any]:
    def parse_item_list_asset(path: str) -> dict[str, Any]:
        if path not in pak.entries:
            return {"pak_path": path, "error": "Not found in pak"}
        entry = pak.entries[path]
        raw = pak.read_entry(path)
        uasset = parse_uasset_summary_and_names(raw)
        stem = Path(path).stem
        self_pkg = "/Game/" + path[len("Astro/Content/") : -len(".uasset")]
        return {
            "pak_path": path,
            "game_path": self_pkg,
            "compression": entry.compression_method_name,
            "uncompressed_size": entry.uncompressed_size,
            "name_count": uasset["name_count"],
            "references": extract_game_refs(uasset["names"], self_package=self_pkg),
            "class_references": extract_class_refs(uasset["names"], self_stem=stem),
            "names": uasset["names"],
        }

    planets_list = parse_item_list_asset(
        "Astro/Content/Globals/Astroneer_v1_ItemLists/Planets_v1.uasset"
    )
    probes_list = parse_item_list_asset(
        "Astro/Content/Globals/Astroneer_v1_ItemLists/WandererProbes_v1.uasset"
    )

    # All *.umap files
    maps = []
    for p in sorted(k for k in pak.entries if k.endswith(".umap")):
        e = pak.entries[p]
        maps.append(
            {
                "name": Path(p).stem,
                "pak_path": p,
                "game_path": (
                    "/Game/" + p[len("Astro/Content/") : -len(".umap")]
                    if p.startswith("Astro/Content/")
                    else p
                ),
                "compression": e.compression_method_name,
                "compressed_size": e.compressed_size,
                "uncompressed_size": e.uncompressed_size,
            }
        )

    # Gateway / Chamber references
    all_gate_uassets = sorted(
        p
        for p in pak.entries
        if p.endswith(".uasset") and ("Gate" in p or "Chamber" in p)
    )
    art_prefixes = (
        "Astro/Content/Animations/",
        "Astro/Content/Art/",
        "Astro/Content/Audio/",
        "Astro/Content/VFX/",
        "Astro/Content/Materials/",
        "Astro/Content/Textures/",
    )
    gameplay_gate_uassets = [
        p for p in all_gate_uassets if not p.startswith(art_prefixes)
    ]

    key_gate_assets: dict[str, Any] = {}
    for gp in [
        "Astro/Content/Globals/Astro_Gates_GameState_Instance.uasset",
    ]:
        if gp in pak.entries:
            key_gate_assets[Path(gp).stem] = parse_item_list_asset(gp)

    # Also parse gameplay Gate/Chamber blueprint references in Components/Globals/Gameplay
    gate_blueprints_parsed: list[dict[str, Any]] = []
    for gp in gameplay_gate_uassets:
        entry = pak.entries[gp]
        item: dict[str, Any] = {
            "name": Path(gp).stem,
            "pak_path": gp,
            "game_path": (
                "/Game/" + gp[len("Astro/Content/") : -len(".uasset")]
                if gp.startswith("Astro/Content/")
                else gp
            ),
            "compression": entry.compression_method_name,
        }
        try:
            uasset = parse_uasset_summary_and_names(pak.read_entry(gp))
            self_pkg = item["game_path"]
            item["name_count"] = uasset["name_count"]
            item["references"] = extract_game_refs(uasset["names"], self_package=self_pkg)
        except Exception as exc:
            item["error"] = str(exc)
        gate_blueprints_parsed.append(item)

    return {
        "metadata": build_pak_metadata(pak),
        "planets": planets_list,
        "wanderer_probes": probes_list,
        "maps": maps,
        "gateways_and_chambers": {
            "total_matching_uassets": len(all_gate_uassets),
            "gameplay_uassets_count": len(gameplay_gate_uassets),
            "key_assets": key_gate_assets,
            "gameplay_assets": gate_blueprints_parsed,
        },
    }


def write_json(path: Path, payload: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8") as fh:
        json.dump(payload, fh, indent=2, ensure_ascii=False)
        fh.write("\n")


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Extract Astroneer game data from UE 4.27 Pak v11 archive."
    )
    parser.add_argument(
        "--pak",
        type=Path,
        default=DEFAULT_PAK_PATH,
        help="Path to pakchunk0-WindowsNoEditor.pak",
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=DEFAULT_OUT_DIR,
        help="Output directory for JSON files (default: data/)",
    )
    args = parser.parse_args()

    if not args.pak.is_file():
        raise FileNotFoundError(f"Pak file not found: {args.pak}")

    with PakReader(args.pak) as pak:
        print(
            f"Loaded pak v{pak.version} ({len(pak.entries)} entries, "
            f"methods={pak.compression_methods}, stats={dict(pak.compression_stats)}, "
            f"encrypted={pak.encrypted_entry_count})"
        )
        if pak.unsupported_compression_entries:
            print(
                f"WARNING: {len(pak.unsupported_compression_entries)} entries use "
                f"unsupported compression methods (non-None/non-Zlib)."
            )

        items_data = extract_items(pak)
        missions_data = extract_missions(pak)
        world_data = extract_world(pak)

    write_json(args.out / "items.json", items_data)
    write_json(args.out / "missions.json", missions_data)
    write_json(args.out / "world.json", world_data)

    print(
        f"Wrote {args.out / 'items.json'} "
        f"({items_data['item_types_total']} item types, "
        f"{len(items_data['item_lists'])} item lists)"
    )
    print(
        f"Wrote {args.out / 'missions.json'} "
        f"({missions_data['mission_files_total']} mission assets, "
        f"{missions_data['string_table_entries_loaded']} mission string table entries)"
    )
    print(
        f"Wrote {args.out / 'world.json'} "
        f"({len(world_data['planets'].get('references', []))} planets, "
        f"{len(world_data['wanderer_probes'].get('references', []))} wanderer probes, "
        f"{len(world_data['maps'])} maps, "
        f"{world_data['gateways_and_chambers']['gameplay_uassets_count']} gameplay gate/chamber assets)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
