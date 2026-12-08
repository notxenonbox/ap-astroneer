from __future__ import annotations

from typing import Any, Dict, List

from BaseClasses import ItemClassification, Tutorial
from worlds.AutoWorld import WebWorld, World

from .game_data import (
    BASE_ITEM_ID,
    BASE_LOCATION_ID,
    LOCATION_DEFS,
    PLANET_DEFS,
    STARTER_KNOWN_ASSETS,
    mission_package_item_name,
)
from .items import (
    FILLER_ITEMS,
    ITEM_NAME_GROUPS,
    ITEM_NAME_TO_ID,
    ITEM_TABLE,
    USEFUL_FILLER_ITEMS,
    AstroneerItem,
    get_base_item_pool_names,
)
from .locations import LOCATION_NAME_GROUPS, LOCATION_NAME_TO_ID
from .options import AstroneerOptions
from .regions import create_regions
from .rules import set_rules


class AstroneerWeb(WebWorld):
    theme = "ocean"
    tutorials = [
        Tutorial(
            tutorial_name="Setup Guide",
            description="A guide to setting up the Astroneer Archipelago randomizer mod.",
            language="English",
            file_name="setup_en.md",
            link="setup/en",
            authors=["ap-astroneer contributors"],
        )
    ]


class AstroneerWorld(World):
    """Astroneer is a sandbox space exploration and base-building adventure."""

    game = "Astroneer"
    web = AstroneerWeb()

    options_dataclass = AstroneerOptions
    options: AstroneerOptions

    item_name_to_id = ITEM_NAME_TO_ID
    location_name_to_id = LOCATION_NAME_TO_ID
    item_name_groups = ITEM_NAME_GROUPS
    location_name_groups = LOCATION_NAME_GROUPS

    def create_item(self, name: str) -> AstroneerItem:
        data = ITEM_TABLE[name]
        return AstroneerItem(name, data.classification, data.code, self.player)

    def get_filler_item_name(self) -> str:
        if USEFUL_FILLER_ITEMS and self.random.random() < 0.35:
            return self.random.choice(USEFUL_FILLER_ITEMS)
        return self.random.choice(FILLER_ITEMS)

    def create_regions(self) -> None:
        create_regions(self)

    def create_items(self) -> None:
        item_pool: List[AstroneerItem] = [
            self.create_item(name) for name in get_base_item_pool_names(self.options)
        ]

        # Every randomized mission's vanilla item reward becomes one Care Package item, but only for
        # missions that are locations in this seed (snail/rail/chronos toggles apply).
        seed_location_names = {loc.name for loc in self.multiworld.get_locations(self.player)}
        for loc in LOCATION_DEFS:
            if not loc.category.startswith("mission") or loc.name not in seed_location_names:
                continue
            package = mission_package_item_name(loc.game_id)
            if package in ITEM_NAME_TO_ID:
                item_pool.append(self.create_item(package))

        # More items than locations (few location options on): drop the least important ones first,
        # never progression. Pad remaining location slots with Byte packs.
        unfilled_locations = len(self.multiworld.get_unfilled_locations(self.player))
        excess = len(item_pool) - unfilled_locations
        if excess > 0:
            def drop_priority(item: AstroneerItem) -> int:
                category = ITEM_TABLE[item.name].category
                if item.classification == ItemClassification.filler:
                    return 0
                if category == "catalog_blueprint":
                    return 1
                if category == "care_package":
                    return 2
                return 3  # other useful blueprints

            candidates = sorted(
                (i for i in item_pool if not i.advancement),
                key=lambda i: (drop_priority(i), self.random.random()),
            )
            if len(candidates) < excess:
                raise Exception(
                    f"Astroneer: {len(item_pool) - len(candidates)} progression items but only "
                    f"{unfilled_locations} locations for player {self.player_name}"
                )
            for item in candidates[:excess]:
                item_pool.remove(item)
        while len(item_pool) < unfilled_locations:
            item_pool.append(self.create_item(self.get_filler_item_name()))

        self.multiworld.itempool += item_pool

    def set_rules(self) -> None:
        set_rules(self)

    def fill_slot_data(self) -> Dict[str, Any]:
        return {
            "base_item_id": BASE_ITEM_ID,
            "base_location_id": BASE_LOCATION_ID,
            "goal": int(self.options.goal),
            "core_hunt_count": int(self.options.core_hunt_count),
            "catalog_checks": bool(self.options.catalog_checks),
            "snail_missions": bool(self.options.snail_missions),
            "rail_missions": bool(self.options.rail_missions),
            "chronos_missions": bool(self.options.chronos_missions),
            "gateway_chambers_mode": int(self.options.gateway_chambers_mode),
            "wanderer_probes": bool(self.options.wanderer_probes),
            "byte_milestones": bool(self.options.byte_milestones),
            "blueprint_grouping": int(self.options.blueprint_grouping),
            "death_link": bool(self.options.death_link),
            "starter_known_assets": list(STARTER_KNOWN_ASSETS),
            "planets": [
                {
                    "name": p.name,
                    "planet_enum": p.planet_enum,
                    "gateway_chambers": p.gateway_chambers,
                    "probe_asset": p.probe_asset,
                }
                for p in PLANET_DEFS
            ],
        }
