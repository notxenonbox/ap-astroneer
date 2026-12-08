from __future__ import annotations

from dataclasses import dataclass, field
from typing import Any, Dict, Set

from BaseClasses import Location

from .game_data import (
    BASE_LOCATION_ID,
    BYTE_MILESTONE_THRESHOLDS,
    GATEWAY_CHAMBERS_PER_PLANET,
    LOCATION_DEFS,
    PLANET_BY_NAME,
    PLANET_DEFS,
    PLANETS,
)

CATEGORY_GROUP_LABELS: Dict[str, str] = {
    "planet_landing": "Planet Landings",
    "gateway_chamber_first": "Gateway Chambers",
    "gateway_chamber_all": "Gateway Chambers",
    "gateway_engine": "Gateway Engines",
    "wanderer_probe": "Wanderer Probes",
    "byte_milestone": "Byte Milestones",
    "catalog": "Research Catalog",
    "mission_core": "Core Missions",
    "mission_wanderer": "Wanderer Missions",
    "mission_snail": "Snail Missions",
    "mission_rail": "Railway Missions",
    "mission_chronos": "Chronos Missions",
}


class AstroneerLocation(Location):
    game: str = "Astroneer"


@dataclass(frozen=True)
class LocationData:
    code: int
    region: str
    category: str
    game_id: str
    extra: Dict[str, Any] = field(default_factory=dict)


def _build_location_table() -> Dict[str, LocationData]:
    table: Dict[str, LocationData] = {}
    for entry in LOCATION_DEFS:
        table[entry.name] = LocationData(
            code=entry.code,
            region=entry.region,
            category=entry.category,
            game_id=entry.game_id,
            extra=dict(entry.extra),
        )
    return table


def _build_location_name_groups(table: Dict[str, LocationData]) -> Dict[str, Set[str]]:
    groups: Dict[str, Set[str]] = {}
    for name, data in table.items():
        group_label = CATEGORY_GROUP_LABELS.get(data.category)
        if group_label:
            groups.setdefault(group_label, set()).add(name)
        groups.setdefault(data.region, set()).add(name)
    return groups


LOCATION_TABLE: Dict[str, LocationData] = _build_location_table()

LOCATION_NAME_TO_ID: Dict[str, int] = {
    name: data.code for name, data in LOCATION_TABLE.items()
}

LOCATION_NAME_GROUPS: Dict[str, Set[str]] = _build_location_name_groups(LOCATION_TABLE)

__all__ = [
    "BASE_LOCATION_ID",
    "BYTE_MILESTONE_THRESHOLDS",
    "GATEWAY_CHAMBERS_PER_PLANET",
    "LOCATION_NAME_GROUPS",
    "LOCATION_NAME_TO_ID",
    "LOCATION_TABLE",
    "PLANETS",
    "PLANET_BY_NAME",
    "PLANET_DEFS",
    "AstroneerLocation",
    "LocationData",
]
