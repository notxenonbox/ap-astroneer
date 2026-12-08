from __future__ import annotations

from dataclasses import dataclass
from typing import TYPE_CHECKING, Any, Dict, List, Optional, Set, Tuple

from BaseClasses import Item, ItemClassification

from .game_data import BASE_ITEM_ID, ITEM_DEFS, ItemDef
from .options import BlueprintGrouping

if TYPE_CHECKING:
    from .options import AstroneerOptions

_CLASSIFICATION_MAP: Dict[str, ItemClassification] = {
    "progression": ItemClassification.progression,
    "useful": ItemClassification.useful,
    "filler": ItemClassification.filler,
    "trap": ItemClassification.trap,
}


class AstroneerItem(Item):
    game: str = "Astroneer"


@dataclass(frozen=True)
class ItemData:
    code: int
    classification: ItemClassification
    category: str
    count: int = 1
    group: str = ""
    grouping_mode: str = "both"
    game_assets: Tuple[str, ...] = ()
    payload_value: Optional[Any] = None


def _build_item_table() -> Dict[str, ItemData]:
    table: Dict[str, ItemData] = {}
    for entry in ITEM_DEFS:
        table[entry.name] = ItemData(
            code=entry.code,
            classification=_CLASSIFICATION_MAP[entry.classification],
            category=entry.category,
            count=entry.count,
            group=entry.group,
            grouping_mode=entry.grouping_mode,
            game_assets=entry.game_assets,
            payload_value=entry.payload_value,
        )
    return table


def _build_item_name_groups(table: Dict[str, ItemData]) -> Dict[str, Set[str]]:
    groups: Dict[str, Set[str]] = {}
    for name, data in table.items():
        if data.group:
            groups.setdefault(data.group, set()).add(name)
    return groups


ITEM_TABLE: Dict[str, ItemData] = _build_item_table()

ITEM_NAME_TO_ID: Dict[str, int] = {
    name: data.code for name, data in ITEM_TABLE.items()
}

ITEM_NAME_GROUPS: Dict[str, Set[str]] = _build_item_name_groups(ITEM_TABLE)

FILLER_ITEMS: List[str] = [
    name
    for name, data in ITEM_TABLE.items()
    if data.classification == ItemClassification.filler
]

# Mission Care Packages are never random filler: each one is placed exactly once, for its own mission.
USEFUL_FILLER_ITEMS: List[str] = [
    name
    for name, data in ITEM_TABLE.items()
    if data.classification == ItemClassification.useful
    and data.category == "bytes"
]

def get_base_item_pool_names(options: AstroneerOptions) -> List[str]:
    """Return the deterministic list of core/progression/useful item names for the seed."""
    is_grouped = options.blueprint_grouping == BlueprintGrouping.option_grouped
    target_mode = "grouped" if is_grouped else "individual"

    names: List[str] = []
    for name, data in ITEM_TABLE.items():
        if data.count <= 0:
            continue
        if data.grouping_mode not in ("both", target_mode):
            continue
        if name == "Probe Scanner" and not options.wanderer_probes:
            continue
        if name == "Rail Engine & Posts" and not options.rail_missions:
            continue
        # Without catalog checks the vanilla catalog sells these blueprints for Bytes.
        if data.category == "catalog_blueprint" and not options.catalog_checks:
            continue
        names.extend([name] * data.count)

    return names
