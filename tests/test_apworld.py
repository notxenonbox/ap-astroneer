"""Automated test suite for the Astroneer Archipelago APWorld.

Runnable with zero external dependencies:
    python3 -m unittest discover -s tests -v

Stubs Archipelago's BaseClasses, Options, and worlds packages when Archipelago
is not installed in the active Python environment.
"""

from __future__ import annotations

import dataclasses
import importlib.util
import itertools
import json
import random
import sys
import types
import unittest
import zipfile
from collections import Counter
from enum import IntFlag
from pathlib import Path
from typing import Any, Callable, Dict, Iterable, List, Optional, Tuple


REPO_ROOT = Path(__file__).resolve().parent.parent
APWORLD_PARENT = REPO_ROOT / "apworld"
APWORLD_DIR = APWORLD_PARENT / "astroneer"
DATA_DIR = REPO_ROOT / "data"
MANIFEST_PATH = REPO_ROOT / "mod" / "ue4ss" / "data" / "id_manifest.json"
DIST_APWORLD_PATH = REPO_ROOT / "dist" / "astroneer.apworld"


# ---------------------------------------------------------------------------
# Minimal Archipelago Stubs (zero external dependencies)
# ---------------------------------------------------------------------------

def _install_archipelago_stubs() -> None:
    """Install lightweight stubs for BaseClasses, Options, and worlds.*."""
    if importlib.util.find_spec("BaseClasses") is not None:
        return

    # --- BaseClasses ---
    base_classes = types.ModuleType("BaseClasses")

    class ItemClassification(IntFlag):
        filler = 0b0000
        progression = 0b0001
        useful = 0b0010
        trap = 0b0100

    class Item:
        game: str = ""

        def __init__(
            self,
            name: str,
            classification: ItemClassification,
            code: Optional[int],
            player: int,
        ) -> None:
            self.name = name
            self.classification = classification
            self.code = code
            self.player = player

        @property
        def advancement(self) -> bool:
            return bool(self.classification & ItemClassification.progression)

        def __repr__(self) -> str:
            return f"Item({self.name!r}, {self.classification!r}, {self.code!r})"

    class Location:
        game: str = ""

        def __init__(
            self,
            player: int,
            name: str = "",
            address: Optional[int] = None,
            parent: Optional["Region"] = None,
        ) -> None:
            self.player = player
            self.name = name
            self.address = address
            self.parent_region = parent
            self.item: Optional[Item] = None
            self.locked: bool = False
            self.access_rule: Callable[["CollectionState"], bool] = lambda state: True

        def place_locked_item(self, item: Item) -> None:
            self.item = item
            self.locked = True

        def __repr__(self) -> str:
            return f"Location({self.name!r}, address={self.address!r})"

    class Entrance:
        def __init__(
            self,
            player: int,
            name: str = "",
            parent: Optional["Region"] = None,
        ) -> None:
            self.player = player
            self.name = name
            self.parent_region = parent
            self.connected_region: Optional["Region"] = None
            self.access_rule: Callable[["CollectionState"], bool] = lambda state: True

        def connect(self, region: "Region") -> None:
            self.connected_region = region

    class Region:
        def __init__(self, name: str, player: int, multiworld: Any) -> None:
            self.name = name
            self.player = player
            self.multiworld = multiworld
            self.locations: List[Location] = []
            self.exits: List[Entrance] = []

        def connect(
            self,
            connecting_region: "Region",
            name: Optional[str] = None,
            rule: Optional[Callable[["CollectionState"], bool]] = None,
        ) -> Entrance:
            entrance_name = name or f"{self.name} -> {connecting_region.name}"
            entrance = Entrance(self.player, entrance_name, self)
            if rule is not None:
                entrance.access_rule = rule
            entrance.connect(connecting_region)
            self.exits.append(entrance)
            return entrance

    class CollectionState:
        def __init__(self, multiworld: Any) -> None:
            self.multiworld = multiworld
            self.prog_items: Dict[int, Counter[str]] = {}

        def collect(self, item: Item) -> None:
            self.prog_items.setdefault(item.player, Counter())[item.name] += 1

        def count(self, item: str, player: int) -> int:
            return self.prog_items.get(player, Counter()).get(item, 0)

        def has(self, item: str, player: int, count: int = 1) -> bool:
            return self.count(item, player) >= count

        def has_any(self, items: Iterable[str], player: int) -> bool:
            return any(self.has(i, player) for i in items)

        def has_all(self, items: Iterable[str], player: int) -> bool:
            return all(self.has(i, player) for i in items)

    class Tutorial:
        def __init__(
            self,
            tutorial_name: str,
            description: str,
            language: str,
            file_name: str,
            link: str,
            authors: List[str],
        ) -> None:
            self.tutorial_name = tutorial_name
            self.description = description
            self.language = language
            self.file_name = file_name
            self.link = link
            self.authors = authors

    base_classes.ItemClassification = ItemClassification
    base_classes.Item = Item
    base_classes.Location = Location
    base_classes.Entrance = Entrance
    base_classes.Region = Region
    base_classes.CollectionState = CollectionState
    base_classes.Tutorial = Tutorial
    sys.modules["BaseClasses"] = base_classes

    # --- Options ---
    options_mod = types.ModuleType("Options")

    class Option:
        default: int = 0

        def __init__(self, value: Optional[int] = None) -> None:
            self.value: int = self.default if value is None else int(value)

        def __int__(self) -> int:
            return int(self.value)

        def __bool__(self) -> bool:
            return bool(self.value)

        def __eq__(self, other: object) -> bool:
            if isinstance(other, Option):
                return self.value == other.value
            if isinstance(other, (int, bool)):
                return self.value == int(other)
            return NotImplemented

        def __repr__(self) -> str:
            return f"{type(self).__name__}({self.value!r})"

    class Choice(Option):
        pass

    class Range(Option):
        range_start: int = 0
        range_end: int = 100

    class Toggle(Option):
        default: int = 0

    class DefaultOnToggle(Toggle):
        default: int = 1

    class DeathLink(Toggle):
        default: int = 0

    @dataclasses.dataclass
    class PerGameCommonOptions:
        pass

    options_mod.Option = Option
    options_mod.Choice = Choice
    options_mod.Range = Range
    options_mod.Toggle = Toggle
    options_mod.DefaultOnToggle = DefaultOnToggle
    options_mod.DeathLink = DeathLink
    options_mod.PerGameCommonOptions = PerGameCommonOptions
    sys.modules["Options"] = options_mod

    # --- worlds, worlds.AutoWorld, worlds.generic, worlds.generic.Rules ---
    worlds_pkg = types.ModuleType("worlds")
    worlds_pkg.__path__ = []  # mark as package

    auto_world = types.ModuleType("worlds.AutoWorld")

    class WebWorld:
        theme: str = "dirt"
        tutorials: List[Any] = []

    class World:
        game: str = ""
        options_dataclass: Any = PerGameCommonOptions

        def __init__(self, multiworld: Any, player: int) -> None:
            self.multiworld = multiworld
            self.player = player
            self.random: random.Random = multiworld.random
            self.options: Any = None

    auto_world.WebWorld = WebWorld
    auto_world.World = World

    worlds_generic = types.ModuleType("worlds.generic")
    worlds_generic.__path__ = []
    worlds_rules = types.ModuleType("worlds.generic.Rules")

    def set_rule(spot: Any, rule: Callable[[Any], bool]) -> None:
        spot.access_rule = rule

    worlds_rules.set_rule = set_rule

    worlds_pkg.AutoWorld = auto_world
    worlds_pkg.generic = worlds_generic
    worlds_generic.Rules = worlds_rules

    sys.modules["worlds"] = worlds_pkg
    sys.modules["worlds.AutoWorld"] = auto_world
    sys.modules["worlds.generic"] = worlds_generic
    sys.modules["worlds.generic.Rules"] = worlds_rules


_install_archipelago_stubs()

if str(APWORLD_PARENT) not in sys.path:
    sys.path.insert(0, str(APWORLD_PARENT))

from BaseClasses import CollectionState, ItemClassification  # noqa: E402
from astroneer import AstroneerWorld, game_data  # noqa: E402
from astroneer.items import ITEM_TABLE  # noqa: E402
from astroneer.options import (  # noqa: E402
    AstroneerOptions,
    BlueprintGrouping,
    ByteMilestones,
    CatalogChecks,
    ChronosMissions,
    CoreHuntCount,
    GatewayChambersMode,
    Goal,
    RailMissions,
    SnailMissions,
    WandererProbes,
)
from Options import DeathLink  # noqa: E402


class StubMultiWorld:
    """Minimal MultiWorld container for exercising AstroneerWorld end-to-end."""

    def __init__(self, seed: int = 12345) -> None:
        self.regions: List[Any] = []
        self.itempool: List[Any] = []
        self.completion_condition: Dict[int, Callable[[CollectionState], bool]] = {}
        self.random = random.Random(seed)

    def get_locations(self, player: int) -> List[Any]:
        return [
            loc
            for region in self.regions
            if region.player == player
            for loc in region.locations
        ]

    def get_unfilled_locations(self, player: int) -> List[Any]:
        return [
            loc
            for loc in self.get_locations(player)
            if loc.address is not None and loc.item is None
        ]

    def get_location(self, name: str, player: int) -> Any:
        for loc in self.get_locations(player):
            if loc.name == name:
                return loc
        raise KeyError(f"Location {name!r} not found for player {player}")

    def get_entrance(self, name: str, player: int) -> Any:
        for region in self.regions:
            if region.player != player:
                continue
            for exit_ in region.exits:
                if exit_.name == name:
                    return exit_
        raise KeyError(f"Entrance {name!r} not found for player {player}")

    def get_region(self, name: str, player: int) -> Any:
        for region in self.regions:
            if region.player == player and region.name == name:
                return region
        raise KeyError(f"Region {name!r} not found for player {player}")


def build_options(**overrides: int) -> AstroneerOptions:
    """Construct an AstroneerOptions instance with default values and overrides."""
    defaults: Dict[str, Any] = {
        "goal": Goal(overrides.get("goal", Goal.default)),
        "core_hunt_count": CoreHuntCount(
            overrides.get("core_hunt_count", CoreHuntCount.default)
        ),
        "catalog_checks": CatalogChecks(
            overrides.get("catalog_checks", CatalogChecks.default)
        ),
        "snail_missions": SnailMissions(
            overrides.get("snail_missions", SnailMissions.default)
        ),
        "rail_missions": RailMissions(
            overrides.get("rail_missions", RailMissions.default)
        ),
        "chronos_missions": ChronosMissions(
            overrides.get("chronos_missions", ChronosMissions.default)
        ),
        "gateway_chambers_mode": GatewayChambersMode(
            overrides.get("gateway_chambers_mode", GatewayChambersMode.default)
        ),
        "wanderer_probes": WandererProbes(
            overrides.get("wanderer_probes", WandererProbes.default)
        ),
        "byte_milestones": ByteMilestones(
            overrides.get("byte_milestones", ByteMilestones.default)
        ),
        "blueprint_grouping": BlueprintGrouping(
            overrides.get("blueprint_grouping", BlueprintGrouping.default)
        ),
        "death_link": DeathLink(overrides.get("death_link", DeathLink.default)),
    }
    return AstroneerOptions(**defaults)


def run_world_lifecycle(
    seed: int = 12345,
    **option_overrides: int,
) -> Tuple[AstroneerWorld, StubMultiWorld, Dict[str, Any]]:
    """Run create_regions -> create_items -> set_rules -> fill_slot_data."""
    multiworld = StubMultiWorld(seed=seed)
    world = AstroneerWorld(multiworld, player=1)
    world.options = build_options(**option_overrides)
    world.create_regions()
    world.create_items()
    world.set_rules()
    slot_data = world.fill_slot_data()
    return world, multiworld, slot_data


# Keys read by mod/ue4ss/src/ap_client.cpp in handle_incoming_message("Connected").
AP_CLIENT_EXPECTED_SLOT_DATA_KEYS = (
    "goal",
    "core_hunt_count",
    "catalog_checks",
    "snail_missions",
    "rail_missions",
    "chronos_missions",
    "gateway_chambers_mode",
    "wanderer_probes",
    "byte_milestones",
    "death_link",
)


# ---------------------------------------------------------------------------
# Test Cases
# ---------------------------------------------------------------------------

class TestGameData(unittest.TestCase):
    """Validate IDs, names, pak-extracted references, and C++ ID manifest."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.items_json = json.loads((DATA_DIR / "items.json").read_text(encoding="utf-8"))
        cls.missions_json = json.loads(
            (DATA_DIR / "missions.json").read_text(encoding="utf-8")
        )
        cls.world_json = json.loads((DATA_DIR / "world.json").read_text(encoding="utf-8"))

        cls.all_item_paths = set()
        for entries in cls.items_json["item_types_by_category"].values():
            for entry in entries:
                cls.all_item_paths.add(entry["game_path"])
        for item_list in cls.items_json["item_lists"].values():
            cls.all_item_paths.update(item_list.get("item_references", []))

        cls.all_mission_ids = set()
        cls.all_mission_files = set()
        for mission in cls.missions_json["missions"]:
            cls.all_mission_files.add(mission["name"])
            cls.all_mission_ids.update(mission.get("mission_ids", []))

        cls.planet_refs = set(cls.world_json["planets"]["references"])
        cls.probe_refs = set(cls.world_json["wanderer_probes"]["references"])

    def test_no_duplicate_item_ids_or_names(self) -> None:
        ids = [item.code for item in game_data.ITEM_DEFS]
        names = [item.name for item in game_data.ITEM_DEFS]

        dup_ids = [code for code, count in Counter(ids).items() if count > 1]
        dup_names = [name for name, count in Counter(names).items() if count > 1]

        self.assertEqual(dup_ids, [], f"Duplicate item IDs: {dup_ids}")
        self.assertEqual(dup_names, [], f"Duplicate item names: {dup_names}")
        self.assertGreater(len(ids), 0)

    def test_no_duplicate_location_ids_or_names(self) -> None:
        ids = [loc.code for loc in game_data.LOCATION_DEFS]
        names = [loc.name for loc in game_data.LOCATION_DEFS]

        dup_ids = [code for code, count in Counter(ids).items() if count > 1]
        dup_names = [name for name, count in Counter(names).items() if count > 1]

        self.assertEqual(dup_ids, [], f"Duplicate location IDs: {dup_ids}")
        self.assertEqual(dup_names, [], f"Duplicate location names: {dup_names}")
        self.assertGreater(len(ids), 0)

    def test_all_item_and_starter_assets_exist_in_items_json(self) -> None:
        missing_starters = [
            asset
            for asset in game_data.STARTER_KNOWN_ASSETS
            if asset not in self.all_item_paths
        ]
        self.assertEqual(
            missing_starters,
            [],
            f"Starter assets missing from data/items.json: {missing_starters}",
        )

        missing_item_assets = [
            (item.name, asset)
            for item in game_data.ITEM_DEFS
            for asset in item.game_assets
            if asset not in self.all_item_paths
        ]
        self.assertEqual(
            missing_item_assets,
            [],
            f"Item game_assets missing from data/items.json: {missing_item_assets}",
        )

        missing_catalog = [
            (loc.name, loc.game_id)
            for loc in game_data.LOCATION_DEFS
            if loc.category == "catalog" and loc.game_id not in self.all_item_paths
        ]
        self.assertEqual(
            missing_catalog,
            [],
            f"Catalog game_ids missing from data/items.json: {missing_catalog}",
        )

    def test_all_mission_ids_and_files_exist_in_missions_json(self) -> None:
        mission_locs = [
            loc
            for loc in game_data.LOCATION_DEFS
            if loc.category.startswith("mission_")
        ]
        self.assertGreater(len(mission_locs), 0)

        missing_ids = [
            (loc.name, loc.game_id)
            for loc in mission_locs
            if loc.game_id not in self.all_mission_ids
        ]
        missing_files = [
            (loc.name, loc.extra.get("mission_file"))
            for loc in mission_locs
            if loc.extra.get("mission_file") not in self.all_mission_files
        ]
        self.assertEqual(
            missing_ids,
            [],
            f"Mission IDs missing from data/missions.json: {missing_ids}",
        )
        self.assertEqual(
            missing_files,
            [],
            f"Mission files missing from data/missions.json: {missing_files}",
        )

    def test_all_planet_and_probe_paths_exist_in_world_json(self) -> None:
        missing_planets = [
            (p.name, p.asset_path)
            for p in game_data.PLANET_DEFS
            if p.asset_path not in self.planet_refs
        ]
        missing_probes = [
            (p.name, p.probe_asset)
            for p in game_data.PLANET_DEFS
            if p.probe_asset not in self.probe_refs
        ]
        self.assertEqual(
            missing_planets,
            [],
            f"Planet asset paths missing from data/world.json: {missing_planets}",
        )
        self.assertEqual(
            missing_probes,
            [],
            f"Probe asset paths missing from data/world.json: {missing_probes}",
        )

    def test_id_manifest_matches_export_id_manifest(self) -> None:
        self.assertTrue(
            MANIFEST_PATH.is_file(),
            f"Expected ID manifest at {MANIFEST_PATH}",
        )
        manifest_on_disk = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
        expected_manifest = game_data.export_id_manifest()
        self.assertEqual(
            manifest_on_disk,
            expected_manifest,
            "mod/ue4ss/data/id_manifest.json differs from game_data.export_id_manifest()",
        )

    def test_mission_care_packages(self) -> None:
        packages = {item.name: item for item in game_data.ITEM_DEFS if item.category == "care_package"}
        self.assertGreater(len(packages), 50)
        quest_prefixes = game_data.QUEST_ITEM_PREFIXES
        for item in packages.values():
            self.assertTrue(item.name.startswith("Care Package: "))
            self.assertEqual(len(item.game_assets), len(item.payload_value))
            self.assertTrue(all(count > 0 for count in item.payload_value))
            self.assertFalse(any(a.startswith(quest_prefixes) for a in item.game_assets), item.name)
            self.assertTrue(400 <= item.code - game_data.BASE_ITEM_ID < 600)
        # Planetfall (starting gear) and quest-item missions never become packages.
        self.assertNotIn(game_data.mission_package_item_name("Trailhead01_1.1"), packages)
        self.assertNotIn(game_data.mission_package_item_name("Snails100"), packages)
        self.assertIn("Snails100", game_data.VANILLA_REWARD_MISSION_IDS)
        bas = packages[game_data.mission_package_item_name("Trailhead01_1.1.1")]
        self.assertEqual(bas.game_assets, ("/Game/Items/ItemTypes/Components/TetherBundle",))

    def test_planetfall_is_not_a_check(self) -> None:
        mission_ids = {loc.game_id for loc in game_data.LOCATION_DEFS if loc.category.startswith("mission")}
        self.assertNotIn("Trailhead01_1.1", mission_ids)
        self.assertNotIn(361422000, {loc.code for loc in game_data.LOCATION_DEFS})
        self.assertIn("Trailhead01_1.1.1", mission_ids)

    def test_starter_blueprints_are_neither_items_nor_checks(self) -> None:
        starter = set(game_data.STARTER_KNOWN_ASSETS)
        for item in game_data.ITEM_DEFS:
            if item.category == "care_package":
                continue  # packages hold physical items, not blueprints
            self.assertFalse(starter & set(item.game_assets), f"{item.name} grants a starter blueprint")
        for name in ("Medium Printer", "Large Printer", "Small Generator", "Research Chamber", "Printers Bundle"):
            self.assertNotIn(name, {item.name for item in game_data.ITEM_DEFS})
        for loc in game_data.LOCATION_DEFS:
            if loc.category == "catalog":
                self.assertNotIn(loc.game_id, starter, f"{loc.name} is a starter catalog entry")

    def test_catalog_research_grid_names(self) -> None:
        import re

        catalog_locs = [loc for loc in game_data.LOCATION_DEFS if loc.category == "catalog"]
        starter = set(game_data.STARTER_KNOWN_ASSETS)
        purchasable = [e for e in game_data.CATALOG_ENTRIES if e[2] not in starter]
        self.assertEqual(len(catalog_locs), len(purchasable))
        entry_index = {entry[2]: idx for idx, entry in enumerate(game_data.CATALOG_ENTRIES)}
        pattern = re.compile(r"^AP-R-([1-4])-([1-9][0-9]*)-([1-9][0-9]*)$")
        names = set()
        for loc in catalog_locs:
            # Numeric IDs are tied to the CATALOG_ENTRIES position, so dropping starter entries
            # (already unlocked on a fresh save) never renumbers the remaining checks.
            self.assertEqual(
                loc.code,
                game_data.BASE_LOCATION_ID + game_data.LOC_ID_CATALOG_OFFSET + entry_index[loc.game_id],
            )
            match = pattern.match(loc.name)
            self.assertIsNotNone(match, loc.name)
            self.assertEqual(
                tuple(int(g) for g in match.groups()),
                game_data.CATALOG_COORDINATES[loc.game_id],
            )
            names.add(loc.name)
        self.assertEqual(len(names), len(catalog_locs), "duplicate AP-R names")

        manifest = game_data.export_id_manifest()
        by_id = {loc["id"]: loc for loc in manifest["locations"]}
        self.assertEqual(by_id[361421000]["name"], "AP-R-1-6-2")
        self.assertEqual(by_id[361421000]["display_name"], "Wide Mod")
        for loc in manifest["locations"]:
            self.assertIn("display_name", loc)

    def test_catalog_display_names_and_shuttle_order(self) -> None:
        catalog_by_asset = {
            loc.game_id: loc.name
            for loc in game_data.LOCATION_DEFS
            if loc.category == "catalog"
        }
        expected_names = {
            # (AP location name, audited English display name)
            "/Game/Items/ItemTypes/Components/ExtenderBundle": ("AP-R-2-5-1", "Power Extenders"),
            "/Game/Items/ItemTypes/Components/Breadboard_Tier3": ("AP-R-3-4-2", "Large Platform B"),
            "/Game/Items/ItemTypes/Components/Platform_Standard_T2x1x2_IT": ("AP-R-2-7-6", "Medium Stacked Platform"),
            "/Game/Items/ItemTypes/Components/Platform_Tall_T2x1_T1x4_P3_IT": ("AP-R-2-7-4", "Tall Platform"),
            "/Game/Items/ItemTypes/Components/Platform_Standard_T3x1x2_IT": ("AP-R-3-4-7", "Large Stacked Platform"),
            "/Game/Items/ItemTypes/Components/Platform_Standard_T2x10_P4": ("AP-R-4-5-2", "Extra Large Platform B"),
            "/Game/Items/ItemTypes/Components/Platform_Standard_T4x1_P8": ("AP-R-4-5-1", "Extra Large Platform A"),
            "/Game/Items/ItemTypes/Components/Shuttle": ("AP-R-4-7-4", "Medium Shuttle"),
            "/Game/Items/ItemTypes/Components/Shuttle_T2_ThrusterSlot": ("AP-R-4-7-3", "Small Shuttle"),
        }
        catalog_display_by_asset = {
            loc.game_id: loc.extra["display_name"]
            for loc in game_data.LOCATION_DEFS
            if loc.category == "catalog"
        }
        for asset, (expected_name, expected_display) in expected_names.items():
            self.assertEqual(catalog_by_asset.get(asset), expected_name)
            self.assertEqual(catalog_display_by_asset.get(asset), expected_display)

        prog_shuttle = next(
            item for item in game_data.ITEM_DEFS if item.name == "Progressive Shuttle"
        )
        self.assertEqual(
            prog_shuttle.game_assets,
            (
                "/Game/Items/ItemTypes/Components/Shuttle_T2_ThrusterSlot",
                "/Game/Items/ItemTypes/Components/Shuttle",
                "/Game/Items/ItemTypes/Components/Shuttle_Large",
            ),
        )


class TestAstroneerWorldLifecycle(unittest.TestCase):
    """Exercise AstroneerWorld across option matrices and validate pool, rules, and slot_data."""

    def _assert_valid_slot_data(
        self,
        slot_data: Dict[str, Any],
        world: AstroneerWorld,
    ) -> None:
        for key in AP_CLIENT_EXPECTED_SLOT_DATA_KEYS:
            self.assertIn(
                key,
                slot_data,
                f"fill_slot_data() missing key {key!r} expected by ap_client.cpp",
            )

        self.assertEqual(slot_data["base_item_id"], game_data.BASE_ITEM_ID)
        self.assertEqual(slot_data["base_location_id"], game_data.BASE_LOCATION_ID)
        self.assertEqual(slot_data["goal"], int(world.options.goal))
        self.assertEqual(slot_data["core_hunt_count"], int(world.options.core_hunt_count))
        self.assertEqual(slot_data["catalog_checks"], bool(world.options.catalog_checks))
        self.assertEqual(slot_data["snail_missions"], bool(world.options.snail_missions))
        self.assertEqual(slot_data["rail_missions"], bool(world.options.rail_missions))
        self.assertEqual(
            slot_data["chronos_missions"], bool(world.options.chronos_missions)
        )
        self.assertEqual(
            slot_data["gateway_chambers_mode"], int(world.options.gateway_chambers_mode)
        )
        self.assertEqual(slot_data["wanderer_probes"], bool(world.options.wanderer_probes))
        self.assertEqual(slot_data["byte_milestones"], bool(world.options.byte_milestones))
        self.assertEqual(
            slot_data["blueprint_grouping"], int(world.options.blueprint_grouping)
        )
        self.assertEqual(slot_data["death_link"], bool(world.options.death_link))
        self.assertEqual(len(slot_data["planets"]), len(game_data.PLANET_DEFS))
        self.assertEqual(
            slot_data["starter_known_assets"], list(game_data.STARTER_KNOWN_ASSETS)
        )

    def _assert_rules_callable(self, multiworld: StubMultiWorld) -> None:
        empty_state = CollectionState(multiworld)
        for region in multiworld.regions:
            for exit_ in region.exits:
                self.assertIsInstance(exit_.access_rule(empty_state), bool)
            for loc in region.locations:
                self.assertIsInstance(loc.access_rule(empty_state), bool)

    def test_option_matrix_full_lifecycle(self) -> None:
        goals = (
            Goal.option_unidentified_satellite,
            Goal.option_core_hunt,
            Goal.option_gateway_network,
        )
        groupings = (
            BlueprintGrouping.option_individual,
            BlueprintGrouping.option_grouped,
        )
        gateway_modes = (
            GatewayChambersMode.option_first_per_planet,
            GatewayChambersMode.option_all_chambers,
        )
        bools = (0, 1)

        for idx, (goal, grouping, gw_mode, catalog) in enumerate(
            itertools.product(goals, groupings, gateway_modes, bools)
        ):
            with self.subTest(
                goal=goal,
                blueprint_grouping=grouping,
                gateway_chambers_mode=gw_mode,
                catalog_checks=catalog,
            ):
                world, mw, slot_data = run_world_lifecycle(
                    seed=1000 + idx,
                    goal=goal,
                    core_hunt_count=4,
                    blueprint_grouping=grouping,
                    gateway_chambers_mode=gw_mode,
                    catalog_checks=catalog,
                    snail_missions=1 if idx % 2 == 0 else 0,
                    rail_missions=1 if idx % 3 == 0 else 0,
                    chronos_missions=1 if idx % 5 == 0 else 0,
                    wanderer_probes=1 if idx % 2 == 1 else 0,
                    byte_milestones=1 if catalog == 0 else 0,
                )

                unfilled = mw.get_unfilled_locations(world.player)
                self.assertGreater(len(unfilled), 0)
                self.assertEqual(
                    len(mw.itempool),
                    len(unfilled),
                    "Item pool size must equal unfilled location count",
                )

                self.assertFalse(
                    [i.name for i in mw.itempool if ITEM_TABLE[i.name].category == "trap"],
                    "traps are not implemented and must never be generated",
                )

                self._assert_valid_slot_data(slot_data, world)
                self._assert_rules_callable(mw)
                self.assertIn(world.player, mw.completion_condition)

    def test_completion_conditions_for_all_three_goals(self) -> None:
        # 1. Unidentified Satellite
        world, mw, _ = run_world_lifecycle(goal=Goal.option_unidentified_satellite)
        cond = mw.completion_condition[world.player]
        state = CollectionState(mw)
        self.assertFalse(cond(state))
        sat_loc = mw.get_location("Activate Unidentified Satellite", world.player)
        state.collect(sat_loc.item)
        self.assertTrue(cond(state))

        # 2. Core Hunt (count = 3)
        world, mw, _ = run_world_lifecycle(
            goal=Goal.option_core_hunt,
            core_hunt_count=3,
        )
        cond = mw.completion_condition[world.player]
        state = CollectionState(mw)
        self.assertFalse(cond(state))
        for planet in game_data.PLANETS[:2]:
            state.collect(mw.get_location(f"{planet}: Core Activated", world.player).item)
            self.assertFalse(cond(state))
        state.collect(
            mw.get_location(f"{game_data.PLANETS[2]}: Core Activated", world.player).item
        )
        self.assertTrue(cond(state))

        # 3. Gateway Network (all 7 planets)
        world, mw, _ = run_world_lifecycle(goal=Goal.option_gateway_network)
        cond = mw.completion_condition[world.player]
        state = CollectionState(mw)
        self.assertFalse(cond(state))
        for planet in game_data.PLANETS[:-1]:
            state.collect(
                mw.get_location(f"{planet}: Gateway Activated", world.player).item
            )
            self.assertFalse(cond(state))
        state.collect(
            mw.get_location(
                f"{game_data.PLANETS[-1]}: Gateway Activated", world.player
            ).item
        )
        self.assertTrue(cond(state))

    def test_death_link_in_slot_data(self) -> None:
        for dl in (0, 1):
            with self.subTest(death_link=dl):
                world, mw, slot_data = run_world_lifecycle(death_link=dl)
                self.assertEqual(len(mw.itempool), len(mw.get_unfilled_locations(1)))
                self._assert_valid_slot_data(slot_data, world)
                self.assertIs(slot_data["death_link"], bool(dl))
                self.assertNotIn("energy_link", slot_data)
                self.assertNotIn("knockback_link", slot_data)

    def test_gateway_chamber_mode_location_counts(self) -> None:
        _, mw_first, _ = run_world_lifecycle(
            gateway_chambers_mode=GatewayChambersMode.option_first_per_planet,
            catalog_checks=0,
        )
        _, mw_all, _ = run_world_lifecycle(
            gateway_chambers_mode=GatewayChambersMode.option_all_chambers,
            catalog_checks=0,
        )
        first_count = len(mw_first.get_unfilled_locations(1))
        all_count = len(mw_all.get_unfilled_locations(1))
        expected_delta = sum(game_data.GATEWAY_CHAMBERS_PER_PLANET.values()) - len(
            game_data.PLANETS
        )
        self.assertEqual(all_count - first_count, expected_delta)
        self.assertEqual(len(mw_first.itempool), first_count)
        self.assertEqual(len(mw_all.itempool), all_count)

    def test_apworld_zip_is_valid_and_contains_required_files(self) -> None:
        self.assertTrue(
            DIST_APWORLD_PATH.is_file(),
            f"{DIST_APWORLD_PATH} does not exist; run tools/build_apworld.py first",
        )
        self.assertTrue(
            zipfile.is_zipfile(DIST_APWORLD_PATH),
            f"{DIST_APWORLD_PATH} is not a valid ZIP archive",
        )

        with zipfile.ZipFile(DIST_APWORLD_PATH, mode="r") as zf:
            bad_file = zf.testzip()
            self.assertIsNone(bad_file, f"Corrupt ZIP entry: {bad_file}")

            names = set(zf.namelist())
            self.assertIn("astroneer/__init__.py", names)
            self.assertIn("astroneer/archipelago.json", names)

            for name in names:
                self.assertTrue(
                    name.startswith("astroneer/"),
                    f"Archive entry outside top-level astroneer/: {name}",
                )
                self.assertNotIn("__pycache__", name)
                self.assertFalse(
                    name.endswith((".pyc", ".pyo")),
                    f"Compiled bytecode found in archive: {name}",
                )

            manifest = json.loads(
                zf.read("astroneer/archipelago.json").decode("utf-8")
            )
            self.assertEqual(manifest.get("game"), "Astroneer")
            # Archipelago 0.6.x APWorldContainer requires the container
            # version keys; without them AP logs "Invalid or missing manifest".
            self.assertEqual(manifest.get("version"), 7)
            self.assertEqual(manifest.get("compatible_version"), 7)


if __name__ == "__main__":
    unittest.main()
