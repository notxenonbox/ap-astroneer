"""Authoritative Astroneer game data & Archipelago ID mappings.

Derived from pakchunk0-WindowsNoEditor.pak extractions in data/items.json,
data/missions.json, and data/world.json.

This module has NO Archipelago (BaseClasses/worlds) imports so it can be
imported standalone by tests, tooling, or manifest exporters for the C++ mod.

ID Partitioning (Base = 361420000, Astroneer's Steam App ID * 1000):
  Items:
    361420001 - 361420099 : Core progression, progressive tiers, and individual blueprints
    361420100 - 361420149 : Grouped tech bundles (blueprint_grouping = grouped)
    361420200 - 361420249 : Byte packs (filler / useful)
    361420250 - 361420299 : Care packages (filler / useful)
    361420300 - 361420349 : (reserved: traps, not implemented)
    361420400 - 361420599 : Mission Care Packages (vanilla item reward of each randomized mission)
    361421000 - 361421199 : Catalog blueprints (catalog entries no other item unlocks)

  Locations:
    361420001 - 361420019 : Off-planet landings (6)
    361420020 - 361420039 : Gateway Chambers — first per planet (7)
    361420040 - 361420099 : Gateway Chambers — all individual chambers (34)
    361420100 - 361420119 : Gateway Engines / planet cores (7)
    361420120 - 361420139 : Wanderer Historical Probes (7)
    361420140 - 361420169 : Byte Milestones (8)
    361421000 - 361421499 : Research Catalog printable blueprint checks
    361422000 - 361422199 : Core Missions (Base, Power, Research, Crafting, Auto, Vehicle, Gateways, Wanderer)
    361422200 - 361422299 : Snail Missions (Galastropods)
    361422300 - 361422399 : Railway Missions (Depots A/B/C)
    361422400 - 361422499 : Chronos Missions (EVA / Fault Finders)
"""

from __future__ import annotations

from dataclasses import dataclass, field, replace
from typing import Any, Dict, List, Optional, Tuple

try:  # inside the .apworld package
    from .mission_rewards import MISSION_ITEM_REWARDS
except ImportError:  # game_data.py loaded standalone (tests, manifest exporter)
    import importlib.util as _ilu
    from pathlib import Path as _Path

    _spec = _ilu.spec_from_file_location("_astroneer_mission_rewards", _Path(__file__).with_name("mission_rewards.py"))
    _mod = _ilu.module_from_spec(_spec)
    _spec.loader.exec_module(_mod)  # type: ignore[union-attr]
    MISSION_ITEM_REWARDS = _mod.MISSION_ITEM_REWARDS

BASE_ITEM_ID = 361420000
BASE_LOCATION_ID = 361420000

# Stable category offsets so toggling options or extending a category never shifts IDs.
ITEM_ID_CORE_OFFSET = 1
ITEM_ID_BUNDLE_OFFSET = 100
ITEM_ID_BYTES_OFFSET = 200
ITEM_ID_CARE_OFFSET = 250
ITEM_ID_TRAP_OFFSET = 300
ITEM_ID_MISSION_PACKAGE_OFFSET = 400  # one per mission, indexed by position in ALL mission tables
ITEM_ID_CATALOG_BLUEPRINT_OFFSET = 1000  # one per catalog entry without another item, indexed like CATALOG_ENTRIES

LOC_ID_LANDING_OFFSET = 1
LOC_ID_GATE_FIRST_OFFSET = 20
LOC_ID_GATE_ALL_OFFSET = 40
LOC_ID_CORE_OFFSET = 100
LOC_ID_PROBE_OFFSET = 120
LOC_ID_BYTES_OFFSET = 140
LOC_ID_CATALOG_OFFSET = 1000
LOC_ID_MISSION_CORE_OFFSET = 2000
LOC_ID_MISSION_SNAIL_OFFSET = 2200
LOC_ID_MISSION_RAIL_OFFSET = 2300
LOC_ID_MISSION_CHRONOS_OFFSET = 2400


@dataclass(frozen=True)
class PlanetDef:
    name: str
    planet_enum: str
    asset_path: str
    gateway_chambers: int
    core_drill_tier: int
    probe_name: str
    probe_asset: str


@dataclass(frozen=True)
class ItemDef:
    code: int
    name: str
    classification: str  # "progression", "useful", "filler", "trap"
    category: str
    count: int = 1
    group: str = ""
    grouping_mode: str = "both"  # "both", "individual", "grouped"
    game_assets: Tuple[str, ...] = ()
    payload_value: Optional[Any] = None


@dataclass(frozen=True)
class LocationDef:
    code: int
    name: str
    region: str
    category: str
    game_id: str
    extra: Dict[str, Any] = field(default_factory=dict)


# ---------------------------------------------------------------------------
# Planets & World Definitions (from data/world.json)
# ---------------------------------------------------------------------------

PLANET_DEFS: Tuple[PlanetDef, ...] = (
    PlanetDef(
        name="Sylva",
        planet_enum="EPlanetIdentifier::Terran",
        asset_path="/Game/Items/ItemTypes/Intangibles/Planets/Terran",
        gateway_chambers=6,
        core_drill_tier=1,
        probe_name="Sputnik",
        probe_asset="/Game/Items/ItemTypes/WandererProbes/WandererProbe_Sputnik",
    ),
    PlanetDef(
        name="Desolo",
        planet_enum="EPlanetIdentifier::TerranMoon",
        asset_path="/Game/Items/ItemTypes/Intangibles/Planets/Barren",
        gateway_chambers=2,
        core_drill_tier=1,
        probe_name="Lunar Module",
        probe_asset="/Game/Items/ItemTypes/WandererProbes/WandererProbe_P1",
    ),
    PlanetDef(
        name="Calidor",
        planet_enum="EPlanetIdentifier::Arid",
        asset_path="/Game/Items/ItemTypes/Intangibles/Planets/Arid",
        gateway_chambers=6,
        core_drill_tier=2,
        probe_name="Mariner X",
        probe_asset="/Game/Items/ItemTypes/WandererProbes/WandererProbe_MX",
    ),
    PlanetDef(
        name="Vesania",
        planet_enum="EPlanetIdentifier::Exotic",
        asset_path="/Game/Items/ItemTypes/Intangibles/Planets/Exotic",
        gateway_chambers=6,
        core_drill_tier=2,
        probe_name="Voyager 2",
        probe_asset="/Game/Items/ItemTypes/WandererProbes/WandererProbe_Voy2",
    ),
    PlanetDef(
        name="Novus",
        planet_enum="EPlanetIdentifier::ExoticMoon",
        asset_path="/Game/Items/ItemTypes/Intangibles/Planets/Exotic_Moon_IT",
        gateway_chambers=2,
        core_drill_tier=2,
        probe_name="Hubble Space Telescope",
        probe_asset="/Game/Items/ItemTypes/WandererProbes/WandererProbe_HST",
    ),
    PlanetDef(
        name="Glacio",
        planet_enum="EPlanetIdentifier::Tundra",
        asset_path="/Game/Items/ItemTypes/Intangibles/Planets/Tundra",
        gateway_chambers=6,
        core_drill_tier=3,
        probe_name="New Horizons",
        probe_asset="/Game/Items/ItemTypes/WandererProbes/WandererProbe_NH",
    ),
    PlanetDef(
        name="Atrox",
        planet_enum="EPlanetIdentifier::Radiated",
        asset_path="/Game/Items/ItemTypes/Intangibles/Planets/Radiated",
        gateway_chambers=6,
        core_drill_tier=3,
        probe_name="Kepler Space Telescope",
        probe_asset="/Game/Items/ItemTypes/WandererProbes/WandererProbe_KST",
    ),
)

PLANETS: List[str] = [p.name for p in PLANET_DEFS]
PLANET_BY_NAME: Dict[str, PlanetDef] = {p.name: p for p in PLANET_DEFS}
GATEWAY_CHAMBERS_PER_PLANET: Dict[str, int] = {p.name: p.gateway_chambers for p in PLANET_DEFS}

BYTE_MILESTONE_THRESHOLDS: List[int] = [
    500,
    1500,
    3000,
    6000,
    10000,
    20000,
    35000,
    50000,
]

# Blueprints a fresh Astroneer save starts with already unlocked (AstroGameState::UnlockedItemTypes,
# logged live by the mod on a New Game, Astroneer 1.45.1). They can never be bought in the catalog and
# granting them does nothing, so they are neither items nor catalog checks, and logic treats them as owned.
# (Seasonal/event decorations from the same list are omitted: they are not part of the randomized pool.)
STARTER_KNOWN_ASSETS: Tuple[str, ...] = (
    "/Game/Items/ItemTypes/Components/Beacon",
    "/Game/Items/ItemTypes/Components/BreadboardPrinter_T1",
    "/Game/Items/ItemTypes/Components/BreadboardPrinter_T2",
    "/Game/Items/ItemTypes/Components/BreadboardPrinter_T3",
    "/Game/Items/ItemTypes/Components/Filter",
    "/Game/Items/ItemTypes/Components/Generator_Small",
    "/Game/Items/ItemTypes/Components/ItemType_ExoRequestModule",
    "/Game/Items/ItemTypes/Components/Platform_Standard_T2x1_P4",
    "/Game/Items/ItemTypes/Components/Platform_Standard_T3x1_P4",
    "/Game/Items/ItemTypes/Components/ResearchModule_Tier2",
    "/Game/Items/ItemTypes/Components/Seat_Medium",
    "/Game/Items/ItemTypes/Components/Shelter_T4",
    "/Game/Items/ItemTypes/Components/StorageRack_Medium",
    "/Game/Items/ItemTypes/Components/TetherBundle",
    "/Game/Items/ItemTypes/Minables/LiquidCanister",
    "/Game/Items/ItemTypes/WorkLight",
)
_STARTER_KNOWN_SET = frozenset(STARTER_KNOWN_ASSETS)


# ---------------------------------------------------------------------------
# Item Definitions (mapped to exact Astroneer ItemType asset paths)
# ---------------------------------------------------------------------------

def _build_item_defs() -> Tuple[ItemDef, ...]:
    items: List[ItemDef] = []

    def add_block(
        offset: int,
        entries: List[Tuple[str, str, str, int, str, str, Tuple[str, ...], Optional[Any]]],
    ) -> None:
        for idx, (name, cls, cat, count, group, gmode, assets, payload) in enumerate(entries):
            items.append(
                ItemDef(
                    code=BASE_ITEM_ID + offset + idx,
                    name=name,
                    classification=cls,
                    category=cat,
                    count=count,
                    group=group,
                    grouping_mode=gmode,
                    game_assets=assets,
                    payload_value=payload,
                )
            )

    # 1. Core progression, progressive items, and individual blueprints (361420001+)
    add_block(
        ITEM_ID_CORE_OFFSET,
        [
            # Printers (individual mode; replaced by Printers Bundle in grouped mode)
            (
                "Medium Printer",
                "progression",
                "printer",
                1,
                "Printers",
                "individual",
                ("/Game/Items/ItemTypes/Components/BreadboardPrinter_T2",),
                None,
            ),
            (
                "Large Printer",
                "progression",
                "printer",
                1,
                "Printers",
                "individual",
                ("/Game/Items/ItemTypes/Components/BreadboardPrinter_T3",),
                None,
            ),
            # Core Processing (individual mode; replaced by Core Processing Bundle in grouped mode)
            (
                "Smelting Furnace",
                "progression",
                "processing",
                1,
                "Processing",
                "individual",
                ("/Game/Items/ItemTypes/Components/Smelter",),
                None,
            ),
            (
                "Soil Centrifuge",
                "progression",
                "processing",
                1,
                "Processing",
                "individual",
                ("/Game/Items/ItemTypes/Components/MineralExtractor",),
                None,
            ),
            (
                "Chemistry Lab",
                "progression",
                "processing",
                1,
                "Processing",
                "individual",
                ("/Game/Items/ItemTypes/Components/ResourceCombiner_IT",),
                None,
            ),
            (
                "Atmospheric Condenser",
                "progression",
                "processing",
                1,
                "Processing",
                "individual",
                ("/Game/Items/ItemTypes/Components/AtmosphericCondenser",),
                None,
            ),
            (
                "Trade Platform",
                "progression",
                "processing",
                1,
                "Processing",
                "individual",
                ("/Game/Items/ItemTypes/Components/Trade_Module",),
                None,
            ),
            (
                "Medium Shredder",
                "progression",
                "processing",
                1,
                "Processing",
                "individual",
                ("/Game/Items/ItemTypes/Components/Shredder_T2",),
                None,
            ),
            (
                "Large Shredder",
                "useful",
                "processing",
                1,
                "Processing",
                "individual",
                ("/Game/Items/ItemTypes/Components/Shredder_T3",),
                None,
            ),
            # Spaceflight (progressive in both modes)
            (
                "Progressive Shuttle",
                "progression",
                "spaceflight",
                3,
                "Spaceflight",
                "both",
                (
                    "/Game/Items/ItemTypes/Components/Shuttle_T2_ThrusterSlot",
                    "/Game/Items/ItemTypes/Components/Shuttle",
                    "/Game/Items/ItemTypes/Components/Shuttle_Large",
                ),
                None,
            ),
            (
                "Progressive Thruster",
                "progression",
                "spaceflight",
                2,
                "Spaceflight",
                "both",
                (
                    "/Game/Items/ItemTypes/Components/Thruster_Consumable",
                    "/Game/Items/ItemTypes/Components/Thruster",
                ),
                None,
            ),
            # Terrain Tool Augments
            (
                "Progressive Drill Mod",
                "progression",
                "terrain_tool",
                3,
                "Terrain Augments",
                "both",
                (
                    "/Game/Items/ItemTypes/Components/Augment_HardTerrain_1",
                    "/Game/Items/ItemTypes/Components/Augment_HardTerrain_2",
                    "/Game/Items/ItemTypes/Components/Augment_HardTerrain_3",
                ),
                None,
            ),
            (
                "Boost Mod",
                "progression",
                "terrain_tool",
                1,
                "Terrain Augments",
                "individual",
                ("/Game/Items/ItemTypes/Components/Augment_PerformanceBoost",),
                None,
            ),
            (
                "Wide Mod",
                "useful",
                "terrain_tool",
                1,
                "Terrain Augments",
                "individual",
                ("/Game/Items/ItemTypes/Components/Augment_BroadBrush",),
                None,
            ),
            (
                "Inhibitor Mod",
                "useful",
                "terrain_tool",
                1,
                "Terrain Augments",
                "individual",
                ("/Game/Items/ItemTypes/Components/Augment_Inhibitor",),
                None,
            ),
            # Power
            (
                "Progressive Solar",
                "progression",
                "power",
                3,
                "Power",
                "both",
                (
                    "/Game/Items/ItemTypes/Components/Solar_Small",
                    "/Game/Items/ItemTypes/Components/Solar_Medium",
                    "/Game/Items/ItemTypes/Solar_Large_IT",
                ),
                None,
            ),
            (
                "Progressive Wind",
                "progression",
                "power",
                3,
                "Power",
                "both",
                (
                    "/Game/Items/ItemTypes/Components/Wind_Small_",
                    "/Game/Items/ItemTypes/Components/Wind_Medium",
                    "/Game/Items/ItemTypes/Components/Wind_Large_IT",
                ),
                None,
            ),
            (
                "Small Generator",
                "progression",
                "power",
                1,
                "Power",
                "individual",
                ("/Game/Items/ItemTypes/Components/Generator_Small",),
                None,
            ),
            (
                "Medium Generator",
                "progression",
                "power",
                1,
                "Power",
                "individual",
                ("/Game/Items/ItemTypes/Components/Generator",),
                None,
            ),
            (
                "Medium Battery",
                "progression",
                "power",
                1,
                "Power",
                "individual",
                ("/Game/Items/ItemTypes/Components/Battery_Large",),
                None,
            ),
            (
                "RTG",
                "progression",
                "power",
                1,
                "Power",
                "individual",
                ("/Game/Items/ItemTypes/Components/RTG_T2",),
                None,
            ),
            # Vehicles & Mobility
            (
                "Tractor & Trailer",
                "progression",
                "vehicle",
                1,
                "Vehicles",
                "individual",
                (
                    "/Game/Items/ItemTypes/Components/RoverT1",
                    "/Game/Items/ItemTypes/Components/RoverT2B",
                ),
                None,
            ),
            (
                "Buggy",
                "useful",
                "vehicle",
                1,
                "Vehicles",
                "individual",
                (
                    "/Game/Items/ItemTypes/Components/RoverT2",
                    "/Game/Items/ItemTypes/Components/Seat_Medium",
                ),
                None,
            ),
            (
                "Medium Rover",
                "useful",
                "vehicle",
                1,
                "Vehicles",
                "individual",
                (
                    "/Game/Items/ItemTypes/Components/Rover_Large",
                    "/Game/Items/ItemTypes/Components/Seat_Large",
                ),
                None,
            ),
            (
                "VTOL",
                "useful",
                "vehicle",
                1,
                "Vehicles",
                "individual",
                ("/Game/Vehicles/VTOL/VTOL_IT",),
                None,
            ),
            (
                "Hoverboard",
                "useful",
                "vehicle",
                1,
                "Vehicles",
                "individual",
                ("/Game/Vehicles/Hoverboard_IT",),
                None,
            ),
            (
                "Portable Oxygenator",
                "useful",
                "mobility",
                1,
                "Mobility",
                "individual",
                ("/Game/Items/ItemTypes/Components/Oxygenator_T1",),
                None,
            ),
            (
                "Rail Engine & Posts",
                "progression",
                "rail",
                1,
                "Railways",
                "both",
                (
                    "/Game/Vehicles/Rails/RailCar_Engine_ItemType",
                    "/Game/Vehicles/Rails/RailCar_ItemType",
                    "/Game/Vehicles/Rails/RailPost_ShortBundle_ItemType",
                    "/Game/Vehicles/Rails/RailPost_TallBundle_ItemType",
                    "/Game/Vehicles/Rails/RailPost_JunctionBundle_ItemType",
                    "/Game/Vehicles/Rails/RailPost_Station_ItemType",
                ),
                None,
            ),
            # Key Tools & Research
            (
                "Probe Scanner",
                "progression",
                "tool",
                1,
                "Tools",
                "both",
                ("/Game/Items/ItemTypes/Components/ItemType_Scanner_Probe",),
                None,
            ),
            (
                "Packager",
                "progression",
                "tool",
                1,
                "Tools",
                "individual",
                ("/Game/Items/ItemTypes/Components/Repackager_T1",),
                None,
            ),
            (
                "Auto Extractor",
                "progression",
                "tool",
                1,
                "Tools",
                "individual",
                ("/Game/Items/ItemTypes/Components/ResourceExtractorLarge_IT",),
                None,
            ),
            (
                "Research Chamber",
                "progression",
                "processing",
                1,
                "Processing",
                "individual",
                ("/Game/Items/ItemTypes/Components/ResearchModule_Tier2",),
                None,
            ),
            (
                "Auto Arm",
                "progression",
                "tool",
                1,
                "Tools",
                "individual",
                ("/Game/Items/ItemTypes/Components/AutoCraneMedium_IT",),
                None,
            ),
            (
                "Medium Resource Canister",
                "progression",
                "tool",
                1,
                "Tools",
                "individual",
                ("/Game/Items/ItemTypes/Components/MediumResourceCanister_IT",),
                None,
            ),
            (
                "Dynamite",
                "progression",
                "tool",
                1,
                "Tools",
                "individual",
                ("/Game/Items/ItemTypes/Components/Dynamite",),
                None,
            ),
            (
                "Deployable Landing Pad",
                "progression",
                "processing",
                1,
                "Processing",
                "individual",
                ("/Game/Items/ItemTypes/Components/DeployableLandingPad",),
                None,
            ),
            (
                "Gravity Globe",
                "progression",
                "vehicle",
                1,
                "Vehicles",
                "individual",
                ("/Game/Vehicles/GravitySphere/GravitySphere_Large_IT",),
                None,
            ),
            # The base Oxygenator is only a research reward of "Resourcing" and is not in the catalog;
            # randomized missions lose their research rewards, so it has to be an item.
            (
                "Oxygenator",
                "progression",
                "base",
                1,
                "Base",
                "both",
                ("/Game/Items/ItemTypes/Components/Oxygenator_T2",),
                None,
            ),
        ],
    )

    # 2. Grouped Tech Bundles (361420100+) — active when blueprint_grouping == grouped
    add_block(
        ITEM_ID_BUNDLE_OFFSET,
        [
            (
                "Printers Bundle",
                "progression",
                "bundle",
                1,
                "Tech Bundles",
                "grouped",
                (
                    "/Game/Items/ItemTypes/Components/BreadboardPrinter_T2",
                    "/Game/Items/ItemTypes/Components/BreadboardPrinter_T3",
                ),
                None,
            ),
            (
                "Core Processing Bundle",
                "progression",
                "bundle",
                1,
                "Tech Bundles",
                "grouped",
                (
                    "/Game/Items/ItemTypes/Components/ResearchModule_Tier2",
                    "/Game/Items/ItemTypes/Components/Smelter",
                    "/Game/Items/ItemTypes/Components/MineralExtractor",
                    "/Game/Items/ItemTypes/Components/ResourceCombiner_IT",
                    "/Game/Items/ItemTypes/Components/AtmosphericCondenser",
                    "/Game/Items/ItemTypes/Components/DeployableLandingPad",
                ),
                None,
            ),
            (
                "Logistics & Automation Bundle",
                "progression",
                "bundle",
                1,
                "Tech Bundles",
                "grouped",
                (
                    "/Game/Items/ItemTypes/Components/Trade_Module",
                    "/Game/Items/ItemTypes/Components/Shredder_T2",
                    "/Game/Items/ItemTypes/Components/Shredder_T3",
                    "/Game/Items/ItemTypes/Components/Repackager_T1",
                    "/Game/Items/ItemTypes/Components/ResourceExtractorLarge_IT",
                    "/Game/Items/ItemTypes/Components/AutoCraneMedium_IT",
                    "/Game/Items/ItemTypes/Components/MediumResourceCanister_IT",
                    "/Game/Items/ItemTypes/Components/Dynamite",
                ),
                None,
            ),
            (
                "Terrain Augments Bundle",
                "progression",
                "bundle",
                1,
                "Tech Bundles",
                "grouped",
                (
                    "/Game/Items/ItemTypes/Components/Augment_PerformanceBoost",
                    "/Game/Items/ItemTypes/Components/Augment_BroadBrush",
                    "/Game/Items/ItemTypes/Components/Augment_Inhibitor",
                ),
                None,
            ),
            (
                "Power Generation Bundle",
                "progression",
                "bundle",
                1,
                "Tech Bundles",
                "grouped",
                (
                    "/Game/Items/ItemTypes/Components/Generator_Small",
                    "/Game/Items/ItemTypes/Components/Generator",
                    "/Game/Items/ItemTypes/Components/Battery_Large",
                    "/Game/Items/ItemTypes/Components/RTG_T2",
                ),
                None,
            ),
            (
                "Vehicles & Mobility Bundle",
                "progression",
                "bundle",
                1,
                "Tech Bundles",
                "grouped",
                (
                    "/Game/Items/ItemTypes/Components/RoverT1",
                    "/Game/Items/ItemTypes/Components/RoverT2B",
                    "/Game/Items/ItemTypes/Components/RoverT2",
                    "/Game/Items/ItemTypes/Components/Seat_Medium",
                    "/Game/Items/ItemTypes/Components/Rover_Large",
                    "/Game/Items/ItemTypes/Components/Seat_Large",
                    "/Game/Vehicles/VTOL/VTOL_IT",
                    "/Game/Vehicles/Hoverboard_IT",
                    "/Game/Vehicles/GravitySphere/GravitySphere_Large_IT",
                    "/Game/Items/ItemTypes/Components/Oxygenator_T1",
                ),
                None,
            ),
        ],
    )

    # 3. Byte Packs (361420200+)
    add_block(
        ITEM_ID_BYTES_OFFSET,
        [
            ("100 Bytes", "filler", "bytes", 0, "Bytes", "both", (), 100),
            ("250 Bytes", "filler", "bytes", 0, "Bytes", "both", (), 250),
            ("500 Bytes", "filler", "bytes", 0, "Bytes", "both", (), 500),
            ("1000 Bytes", "useful", "bytes", 0, "Bytes", "both", (), 1000),
            ("2500 Bytes", "useful", "bytes", 0, "Bytes", "both", (), 2500),
        ],
    )

    # 4. (361420250+ was six generic Care Packages; replaced by per-mission Care Packages, block 6.)

    # 5. (361420300+ is reserved for traps, which are not implemented.)

    # 6. Mission Care Packages (361420400+): each randomized mission's vanilla item reward, shuffled into
    #    the pool as one item that drops at the Landing Pad. Codes follow the mission's position in the
    #    mission tables so they never shift. count=0: added per enabled mission location in create_items.
    for idx, (mission_id, title, _region, _file, _tag) in enumerate(ALL_MISSIONS):
        rewards = MISSION_ITEM_REWARDS.get(mission_id)
        if not rewards or mission_id in VANILLA_REWARD_MISSION_IDS:
            continue
        items.append(
            ItemDef(
                code=BASE_ITEM_ID + ITEM_ID_MISSION_PACKAGE_OFFSET + idx,
                name=mission_package_item_name(mission_id),
                classification="useful",
                category="care_package",
                count=0,
                group="Care Packages",
                grouping_mode="both",
                game_assets=tuple(asset for asset, _count in rewards),
                payload_value=[count for _asset, count in rewards],
            )
        )

    # 7. Catalog blueprints (361421000+, code = catalog index): every catalog entry that no other item
    #    unlocks. With catalog_checks on, buying an entry only sends its check, so without these the
    #    blueprints could never be obtained. Added to the pool only when catalog_checks is on.
    covered = {a for item in items if item.category != "care_package" for a in item.game_assets}
    for idx, (display_name, _tier, asset) in enumerate(CATALOG_ENTRIES):
        if asset in covered or asset in _STARTER_KNOWN_SET:
            continue
        if display_name in CATALOG_PROGRESSION_BLUEPRINTS:
            cls = "progression"
        elif display_name in CATALOG_USEFUL_BLUEPRINTS:
            cls = "useful"
        else:
            cls = "filler"
        items.append(
            ItemDef(
                code=BASE_ITEM_ID + ITEM_ID_CATALOG_BLUEPRINT_OFFSET + idx,
                name=display_name,
                classification=cls,
                category="catalog_blueprint",
                count=1,
                group="Catalog Blueprints",
                grouping_mode="both",
                game_assets=(asset,),
            )
        )

    return tuple(items)


# Catalog-only blueprints that logic needs: the Small Trumpet Horn calls every snail, the Small Battery
# is the cheap answer to "Battery Backup", and "Advanced Explorer Kit" asks to unlock the other three.
CATALOG_PROGRESSION_BLUEPRINTS = frozenset(
    {"Small Trumpet Horn", "Small Battery", "Oxygen Tank", "Power Cells", "Glowsticks"}
)
CATALOG_USEFUL_BLUEPRINTS = frozenset(
    {
        "Alignment Mod", "Narrow Mod", "Power Extenders", "Terrain Analyzer", "Tapper", "Splitter",
        "Power Switch", "Large Battery", "Crane", "Winch", "Paver", "Drill Strength 1", "Drill Strength 2",
        "Drill Strength 3", "Medium Gas Canister", "Large Gas Canister", "Medium Fluid & Soil Canister",
        "Large Fluid & Soil Canister", "Extra Large Resource Canister", "Large Storage", "Large Active Storage",
        "Extra Large Storage", "Extra Large Shredder", "Solar Array", "XL Wind Turbine", "Large Rover",
        "Hydrazine Jet Pack", "Solid-Fuel Jump Jet", "Field Shelter", "Medium Storage Silo",
    }
)


# ---------------------------------------------------------------------------
# Research Catalog Entries (from data/items.json printer lists, minus starters)
# Tuple format: (display_name, printer_tier, asset_path)
# ---------------------------------------------------------------------------

CATALOG_ENTRIES: Tuple[Tuple[str, str, str], ...] = (
    # Backpack Printer (BackpackPrinterItemList)
    ("Wide Mod", "Backpack", "/Game/Items/ItemTypes/Components/Augment_BroadBrush"),
    ("Alignment Mod", "Backpack", "/Game/Items/ItemTypes/Components/Augment_FixedAlignment"),
    ("Drill Mod 1", "Backpack", "/Game/Items/ItemTypes/Components/Augment_HardTerrain_1"),
    ("Drill Mod 2", "Backpack", "/Game/Items/ItemTypes/Components/Augment_HardTerrain_2"),
    ("Drill Mod 3", "Backpack", "/Game/Items/ItemTypes/Components/Augment_HardTerrain_3"),
    ("Inhibitor Mod", "Backpack", "/Game/Items/ItemTypes/Components/Augment_Inhibitor"),
    ("Boost Mod", "Backpack", "/Game/Items/ItemTypes/Components/Augment_PerformanceBoost"),
    ("Narrow Mod", "Backpack", "/Game/Items/ItemTypes/Components/Augment_PrecisionBrush"),
    ("Small Battery", "Backpack", "/Game/Items/ItemTypes/Components/Battery"),
    ("Solid-Fuel Jump Jet", "Backpack", "/Game/Items/ItemTypes/Components/ConsumableJumpjet_IT"),
    ("Dynamite", "Backpack", "/Game/Items/ItemTypes/Components/Dynamite"),
    ("Power Extenders", "Backpack", "/Game/Items/ItemTypes/Components/ExtenderBundle"),
    ("Small Trumpet Horn", "Backpack", "/Game/Items/ItemTypes/Components/Horn_T1-01_IT"),
    ("Hydrazine Jet Pack", "Backpack", "/Game/Items/ItemTypes/Components/HydrazineJetpack_IT"),
    ("Small Camera", "Backpack", "/Game/Items/ItemTypes/Components/ItemType_Camera_T1"),
    ("Glowsticks", "Backpack", "/Game/Items/ItemTypes/Components/ItemType_Glowstick_Bundle"),
    ("Probe Scanner", "Backpack", "/Game/Items/ItemTypes/Components/ItemType_Scanner_Probe"),
    ("Leveling Block", "Backpack", "/Game/Items/ItemTypes/Components/LevelingBlock"),
    ("Oxygen Tank", "Backpack", "/Game/Items/ItemTypes/Components/Oxygen_Tank_Small"),
    ("Portable Oxygenator", "Backpack", "/Game/Items/ItemTypes/Components/Oxygenator_T1"),
    ("Power Cells", "Backpack", "/Game/Items/ItemTypes/Components/Power_Cells"),
    ("Packager", "Backpack", "/Game/Items/ItemTypes/Components/Repackager_T1"),
    ("Tapper", "Backpack", "/Game/Items/ItemTypes/Components/ResourceTapper"),
    ("Small Solar", "Backpack", "/Game/Items/ItemTypes/Components/Solar_Small"),
    ("Terrain Analyzer", "Backpack", "/Game/Items/ItemTypes/Components/TerrainAnalyzer"),
    ("Small Wind Turbine", "Backpack", "/Game/Items/ItemTypes/Components/Wind_Small_"),
    ("Fireworks", "Backpack", "/Game/Items/ItemTypes/Fireworks"),
    ("Floodlight", "Backpack", "/Game/Items/ItemTypes/FloodLight_IT"),
    ("Worklight", "Backpack", "/Game/Items/ItemTypes/WorkLight"),
    # Small Printer (T1PrinterItemList)
    ("Battery Sensor", "Small", "/Game/Items/ItemTypes/Actuators/Actuator_Battery_IT"),
    ("Button Repeater", "Small", "/Game/Items/ItemTypes/Actuators/Actuator_Button_IT"),
    ("Count Repeater", "Small", "/Game/Items/ItemTypes/Actuators/Actuator_Counter_IT"),
    ("Power Sensor", "Small", "/Game/Items/ItemTypes/Actuators/Actuator_Power_IT"),
    ("Proximity Repeater", "Small", "/Game/Items/ItemTypes/Actuators/Actuator_Proximity_IT"),
    ("Storage Sensor", "Small", "/Game/Items/ItemTypes/Actuators/Actuator_Storage_IT"),
    ("Delay Repeater", "Small", "/Game/Items/ItemTypes/Actuators/Actuator_Timer_IT"),
    ("Auto Arm", "Small", "/Game/Items/ItemTypes/Components/AutoCraneMedium_IT"),
    ("Medium Battery", "Small", "/Game/Items/ItemTypes/Components/Battery_Large"),
    ("Medium Printer", "Small", "/Game/Items/ItemTypes/Components/BreadboardPrinter_T2"),
    ("Medium Platform B", "Small", "/Game/Items/ItemTypes/Components/Breadboard_Tier2"),
    ("Drill Strength 1", "Small", "/Game/Items/ItemTypes/Components/DrillHead_T2_Strength_1"),
    ("Drill Strength 2", "Small", "/Game/Items/ItemTypes/Components/DrillHead_T2_Strength_2"),
    ("Drill Strength 3", "Small", "/Game/Items/ItemTypes/Components/DrillHead_T2_Strength_3"),
    ("Medium Generator", "Small", "/Game/Items/ItemTypes/Components/Generator"),
    ("Medium Buggy Horn", "Small", "/Game/Items/ItemTypes/Components/Horn_T2-01_IT"),
    ("Medium Fluid & Soil Canister", "Small", "/Game/Items/ItemTypes/Components/LiquidCanister_T2_IT"),
    ("Medium Gas Canister", "Small", "/Game/Items/ItemTypes/Components/MediumGasCanister_IT"),
    ("Medium Resource Canister", "Small", "/Game/Items/ItemTypes/Components/MediumResourceCanister_IT"),
    ("Paver", "Small", "/Game/Items/ItemTypes/Components/Paver_T2_IT"),
    ("Medium Platform C", "Small", "/Game/Items/ItemTypes/Components/Platform_Standard_T2x1_P3_IT"),
    ("Medium Stacked Platform", "Small", "/Game/Items/ItemTypes/Components/Platform_Standard_T2x1x2_IT"),
    ("Medium T-Platform", "Small", "/Game/Items/ItemTypes/Components/Platform_T_T2x2_IT"),
    ("Tall Platform", "Small", "/Game/Items/ItemTypes/Components/Platform_Tall_T2x1_T1x4_P3_IT"),
    ("RTG", "Small", "/Game/Items/ItemTypes/Components/RTG_T2"),
    ("Tractor", "Small", "/Game/Items/ItemTypes/Components/RoverT1"),
    ("Trailer", "Small", "/Game/Items/ItemTypes/Components/RoverT2B"),
    ("Rover Seat", "Small", "/Game/Items/ItemTypes/Components/Seat_Medium"),
    ("Field Shelter", "Small", "/Game/Items/ItemTypes/Components/Shelter_T2_IT"),
    ("Medium Shredder", "Small", "/Game/Items/ItemTypes/Components/Shredder_T2"),
    ("Medium Solar Panel", "Small", "/Game/Items/ItemTypes/Components/Solar_Medium"),
    ("Splitter", "Small", "/Game/Items/ItemTypes/Components/Splitter_3Way_IT"),
    ("Medium Storage", "Small", "/Game/Items/ItemTypes/Components/StorageRack_Medium"),
    ("Medium Storage Silo", "Small", "/Game/Items/ItemTypes/Components/Storage_Tall_T2_T1x24_IT"),
    ("Tall Storage", "Small", "/Game/Items/ItemTypes/Components/Storage_Tall_T2_T1x3_IT"),
    ("Hydrazine Thruster", "Small", "/Game/Items/ItemTypes/Components/Thruster"),
    ("Solid-Fuel Thruster", "Small", "/Game/Items/ItemTypes/Components/Thruster_Consumable"),
    ("Winch", "Small", "/Game/Items/ItemTypes/Components/Winch"),
    ("Medium Wind Turbine", "Small", "/Game/Items/ItemTypes/Components/Wind_Medium"),
    ("Power Switch", "Small", "/Game/Items/ItemTypes/Power_Items/PowerSwitch_IT"),
    ("Rail Junction Bundle", "Small", "/Game/Vehicles/Rails/RailPost_JunctionBundle_ItemType"),
    ("Rail Post Bundle", "Small", "/Game/Vehicles/Rails/RailPost_ShortBundle_ItemType"),
    ("Tall Rail Post Bundle", "Small", "/Game/Vehicles/Rails/RailPost_TallBundle_ItemType"),
    # Medium Printer (T2PrinterItemList)
    ("Atmospheric Condenser", "Medium", "/Game/Items/ItemTypes/Components/AtmosphericCondenser"),
    ("Large Battery", "Medium", "/Game/Items/ItemTypes/Components/Battery_RealLarge"),
    ("Large Printer", "Medium", "/Game/Items/ItemTypes/Components/BreadboardPrinter_T3"),
    ("Large Platform B", "Medium", "/Game/Items/ItemTypes/Components/Breadboard_Tier3"),
    ("Crane", "Medium", "/Game/Items/ItemTypes/Components/Crane_Large"),
    ("Large Fog Horn", "Medium", "/Game/Items/ItemTypes/Components/Horn_T3-01_IT"),
    ("Large Gas Canister", "Medium", "/Game/Items/ItemTypes/Components/LargeGasCanister_IT"),
    ("Large Resource Canister", "Medium", "/Game/Items/ItemTypes/Components/LargeResourceCanister_IT"),
    ("Large Fluid & Soil Canister", "Medium", "/Game/Items/ItemTypes/Components/LiquidCanister_T3_IT"),
    ("Soil Centrifuge", "Medium", "/Game/Items/ItemTypes/Components/MineralExtractor"),
    ("Recreational Sphere", "Medium", "/Game/Items/ItemTypes/Components/Object_Ball_Beach_LargeA_IT"),
    ("Large Extended Platform", "Medium", "/Game/Items/ItemTypes/Components/Platform_Long_T2x2_P6_IT"),
    ("Large Platform A", "Medium", "/Game/Items/ItemTypes/Components/Platform_Standard_T3x1_P4"),
    ("Large Platform C", "Medium", "/Game/Items/ItemTypes/Components/Platform_Standard_T3x1_T1x20_P4"),
    ("Large Stacked Platform", "Medium", "/Game/Items/ItemTypes/Components/Platform_Standard_T3x1x2_IT"),
    ("Large T-Platform", "Medium", "/Game/Items/ItemTypes/Components/Platform_T_T3x2_IT"),
    ("Large Curved Platform", "Medium", "/Game/Items/ItemTypes/Components/Platfrom_Curve_T3x1P4_IT"),
    ("Research Chamber", "Medium", "/Game/Items/ItemTypes/Components/ResearchModule_Tier2"),
    ("Chemistry Lab", "Medium", "/Game/Items/ItemTypes/Components/ResourceCombiner_IT"),
    ("Buggy", "Medium", "/Game/Items/ItemTypes/Components/RoverT2"),
    ("Medium Rover", "Medium", "/Game/Items/ItemTypes/Components/Rover_Large"),
    ("Large Rover Seat", "Medium", "/Game/Items/ItemTypes/Components/Seat_Large"),
    ("Large Rover Seat B", "Medium", "/Game/Items/ItemTypes/Components/Seat_Large_B"),
    ("Large Shredder", "Medium", "/Game/Items/ItemTypes/Components/Shredder_T3"),
    ("Smelting Furnace", "Medium", "/Game/Items/ItemTypes/Components/Smelter"),
    ("Large Storage", "Medium", "/Game/Items/ItemTypes/Components/StorageRack_Large"),
    ("Large Storage Silo B", "Medium", "/Game/Items/ItemTypes/Components/Storage_Tall_T3_T2x12_IT"),
    ("Large Storage Silo A", "Medium", "/Game/Items/ItemTypes/Components/Storage_Tall_T3_T2x8_IT"),
    ("Large Active Storage", "Medium", "/Game/Items/ItemTypes/Components/Storage_rack_T2_T1x15_a1x16_IT"),
    ("Trade Platform", "Medium", "/Game/Items/ItemTypes/Components/Trade_Module"),
    ("Large Wind Turbine", "Medium", "/Game/Items/ItemTypes/Components/Wind_Large_IT"),
    ("Large Solar Panel", "Medium", "/Game/Items/ItemTypes/Solar_Large_IT"),
    ("Gravity Globe", "Medium", "/Game/Vehicles/GravitySphere/GravitySphere_Large_IT"),
    ("Rail Engine", "Medium", "/Game/Vehicles/Rails/RailCar_Engine_ItemType"),
    ("Rail Car", "Medium", "/Game/Vehicles/Rails/RailCar_ItemType"),
    # Large Printer (T3PrinterItemList_CreativeMode)
    ("Landing Pad", "Large", "/Game/Items/ItemTypes/Components/DeployableLandingPad"),
    ("Extra Large Resource Canister", "Large", "/Game/Items/ItemTypes/Components/ExtraLargeResourceCanister_IT"),
    ("Medium Sensor Arch", "Large", "/Game/Items/ItemTypes/Components/Platform_Arch_t1x6_IT"),
    ("XL Sensor Arch", "Large", "/Game/Items/ItemTypes/Components/Platform_Arch_t2x3_t1x3_p2"),
    ("XL Extended Platform", "Large", "/Game/Items/ItemTypes/Components/Platform_Long_T3x1_T2x2_P4_IT"),
    ("XL Sensor Canopy", "Large", "/Game/Items/ItemTypes/Components/Platform_Net_T2x6_T1x1_P4_IT"),
    ("Large Sensor Hoop A", "Large", "/Game/Items/ItemTypes/Components/Platform_Ring_t1x6_p2"),
    ("Large Sensor Hoop B", "Large", "/Game/Items/ItemTypes/Components/Platform_Ring_t1x6_p4"),
    ("XL Sensor Hoop A", "Large", "/Game/Items/ItemTypes/Components/Platform_Ring_t2x3_t1x3_p3_IT"),
    ("XL Sensor Hoop B", "Large", "/Game/Items/ItemTypes/Components/Platform_Ring_t2x6_t1x6_p3_IT"),
    ("Figurine Platform", "Large", "/Game/Items/ItemTypes/Components/Platform_Standard_T1x64"),
    ("Extra Large Platform B", "Large", "/Game/Items/ItemTypes/Components/Platform_Standard_T2x10_P4"),
    ("Extra Large Platform A", "Large", "/Game/Items/ItemTypes/Components/Platform_Standard_T4x1_P8"),
    ("Extra Large Platform C", "Large", "/Game/Items/ItemTypes/Components/Platform_Standard_T4x1_T3x2_P4"),
    ("Auto Extractor", "Large", "/Game/Items/ItemTypes/Components/ResourceExtractorLarge_IT"),
    ("Large Rover", "Large", "/Game/Items/ItemTypes/Components/Rover_XL"),
    ("Shelter", "Large", "/Game/Items/ItemTypes/Components/Shelter_T4"),
    ("Extra Large Shredder", "Large", "/Game/Items/ItemTypes/Components/Shredder_T4"),
    ("Medium Shuttle", "Large", "/Game/Items/ItemTypes/Components/Shuttle"),
    ("Large Shuttle", "Large", "/Game/Items/ItemTypes/Components/Shuttle_Large"),
    ("Small Shuttle", "Large", "/Game/Items/ItemTypes/Components/Shuttle_T2_ThrusterSlot"),
    ("Solar Array", "Large", "/Game/Items/ItemTypes/Components/Solar_Array_T4"),
    ("Extra Large Storage", "Large", "/Game/Items/ItemTypes/Components/StorageRack_XL"),
    ("Large Sensor Ring", "Large", "/Game/Items/ItemTypes/Components/Storage_Ring_T2_T1x6"),
    ("XL Wind Turbine", "Large", "/Game/Items/ItemTypes/Components/Wind_XL_IT"),
    ("Extra Large Curved Platform", "Large", "/Game/Items/ItemTypes/Components/platfrom_curve_t3x2_t2x1_P4_IT"),
    ("Rail Station", "Large", "/Game/Vehicles/Rails/RailPost_Station_ItemType"),
)


# ---------------------------------------------------------------------------
# Research Catalog grid coordinates -> location names "AP-R-<tab>-<row>-<col>"
#   tab: 1 = Backpack, 2 = Small Printer, 3 = Medium Printer, 4 = Large Printer
#        (from UItemCatalogData::Category of the row's base item:
#         ItemCategory_Backpack / _SmFab / _MedFab / _LgFab)
#   row: 1-based rank of the base item within its tab, ordered by
#        (CategorySequenceNumber, asset path) over every base item in that
#        category (starter/hidden rows included, so rows match the game grid)
#   col: 1 = base item (bIsBaseItem), 2+ = variants whose BaseItemType chain
#        resolves to that base, ordered by (VariationSequenceNumber, asset path)
# Extracted from the inline ItemCatalogData_0 subobjects in
# pakchunk0-WindowsNoEditor.pak. Keyed by asset_path from CATALOG_ENTRIES.
# ---------------------------------------------------------------------------

CATALOG_TAB_NAMES: Dict[int, str] = {
    1: "Backpack",
    2: "Small Printer",
    3: "Medium Printer",
    4: "Large Printer",
}

CATALOG_COORDINATES: Dict[str, Tuple[int, int, int]] = {
    "/Game/Items/ItemTypes/Components/LevelingBlock": (1, 2, 2),  # Leveling Block
    "/Game/Items/ItemTypes/Components/ResourceTapper": (1, 2, 3),  # Tapper
    "/Game/Items/ItemTypes/Components/Oxygen_Tank_Small": (1, 3, 3),  # Oxygen Tank
    "/Game/Items/ItemTypes/Components/Oxygenator_T1": (1, 3, 4),  # Portable Oxygenator
    "/Game/Items/ItemTypes/WorkLight": (1, 4, 3),  # Worklight
    "/Game/Items/ItemTypes/Components/ItemType_Glowstick_Bundle": (1, 4, 4),  # Glowsticks
    "/Game/Items/ItemTypes/FloodLight_IT": (1, 4, 5),  # Floodlight
    "/Game/Items/ItemTypes/Components/Power_Cells": (1, 5, 2),  # Power Cells
    "/Game/Items/ItemTypes/Components/Solar_Small": (1, 5, 3),  # Small Solar
    "/Game/Items/ItemTypes/Components/Wind_Small_": (1, 5, 4),  # Small Wind Turbine
    "/Game/Items/ItemTypes/Components/Battery": (1, 5, 5),  # Small Battery
    "/Game/Items/ItemTypes/Components/Augment_PerformanceBoost": (1, 6, 1),  # Boost Mod
    "/Game/Items/ItemTypes/Components/Augment_BroadBrush": (1, 6, 2),  # Wide Mod
    "/Game/Items/ItemTypes/Components/Augment_PrecisionBrush": (1, 6, 3),  # Narrow Mod
    "/Game/Items/ItemTypes/Components/Augment_Inhibitor": (1, 6, 4),  # Inhibitor Mod
    "/Game/Items/ItemTypes/Components/Augment_FixedAlignment": (1, 6, 5),  # Alignment Mod
    "/Game/Items/ItemTypes/Components/Augment_HardTerrain_1": (1, 7, 1),  # Drill Mod 1
    "/Game/Items/ItemTypes/Components/Augment_HardTerrain_2": (1, 7, 2),  # Drill Mod 2
    "/Game/Items/ItemTypes/Components/Augment_HardTerrain_3": (1, 7, 3),  # Drill Mod 3
    "/Game/Items/ItemTypes/Components/Dynamite": (1, 8, 1),  # Dynamite
    "/Game/Items/ItemTypes/Fireworks": (1, 8, 2),  # Fireworks
    "/Game/Items/ItemTypes/Components/ItemType_Camera_T1": (1, 9, 1),  # Small Camera
    "/Game/Items/ItemTypes/Components/Horn_T1-01_IT": (1, 9, 2),  # Small Trumpet Horn
    "/Game/Items/ItemTypes/Components/TerrainAnalyzer": (1, 9, 4),  # Terrain Analyzer
    "/Game/Items/ItemTypes/Components/ItemType_Scanner_Probe": (1, 9, 5),  # Probe Scanner
    "/Game/Items/ItemTypes/Components/ConsumableJumpjet_IT": (1, 10, 1),  # Solid-Fuel Jump Jet
    "/Game/Items/ItemTypes/Components/HydrazineJetpack_IT": (1, 10, 2),  # Hydrazine Jet Pack
    "/Game/Items/ItemTypes/Components/Repackager_T1": (1, 11, 1),  # Packager
    "/Game/Items/ItemTypes/Components/BreadboardPrinter_T2": (2, 1, 1),  # Medium Printer
    "/Game/Items/ItemTypes/Components/Shredder_T2": (2, 1, 3),  # Medium Shredder
    "/Game/Items/ItemTypes/Components/Shelter_T2_IT": (2, 1, 4),  # Field Shelter
    "/Game/Items/ItemTypes/Components/AutoCraneMedium_IT": (2, 2, 1),  # Auto Arm
    "/Game/Items/ItemTypes/Components/MediumResourceCanister_IT": (2, 2, 2),  # Medium Resource Canister
    "/Game/Items/ItemTypes/Components/LiquidCanister_T2_IT": (2, 2, 3),  # Medium Fluid & Soil Canister
    "/Game/Items/ItemTypes/Components/MediumGasCanister_IT": (2, 2, 4),  # Medium Gas Canister
    "/Game/Items/ItemTypes/Actuators/Actuator_Power_IT": (2, 3, 1),  # Power Sensor
    "/Game/Items/ItemTypes/Actuators/Actuator_Storage_IT": (2, 3, 2),  # Storage Sensor
    "/Game/Items/ItemTypes/Actuators/Actuator_Battery_IT": (2, 3, 3),  # Battery Sensor
    "/Game/Items/ItemTypes/Actuators/Actuator_Button_IT": (2, 4, 1),  # Button Repeater
    "/Game/Items/ItemTypes/Actuators/Actuator_Proximity_IT": (2, 4, 2),  # Proximity Repeater
    "/Game/Items/ItemTypes/Actuators/Actuator_Timer_IT": (2, 4, 3),  # Delay Repeater
    "/Game/Items/ItemTypes/Actuators/Actuator_Counter_IT": (2, 4, 4),  # Count Repeater
    "/Game/Items/ItemTypes/Components/ExtenderBundle": (2, 5, 1),  # Power Extenders
    "/Game/Items/ItemTypes/Power_Items/PowerSwitch_IT": (2, 5, 2),  # Power Switch
    "/Game/Items/ItemTypes/Components/Splitter_3Way_IT": (2, 5, 3),  # Splitter
    "/Game/Items/ItemTypes/Components/Generator": (2, 6, 1),  # Medium Generator
    "/Game/Items/ItemTypes/Components/Solar_Medium": (2, 6, 2),  # Medium Solar Panel
    "/Game/Items/ItemTypes/Components/Wind_Medium": (2, 6, 3),  # Medium Wind Turbine
    "/Game/Items/ItemTypes/Components/Battery_Large": (2, 6, 4),  # Medium Battery
    "/Game/Items/ItemTypes/Components/RTG_T2": (2, 6, 5),  # RTG
    "/Game/Items/ItemTypes/Components/Breadboard_Tier2": (2, 7, 2),  # Medium Platform B
    "/Game/Items/ItemTypes/Components/Platform_Standard_T2x1_P3_IT": (2, 7, 3),  # Medium Platform C
    "/Game/Items/ItemTypes/Components/Platform_Tall_T2x1_T1x4_P3_IT": (2, 7, 4),  # Tall Platform
    "/Game/Items/ItemTypes/Components/Platform_T_T2x2_IT": (2, 7, 5),  # Medium T-Platform
    "/Game/Items/ItemTypes/Components/Platform_Standard_T2x1x2_IT": (2, 7, 6),  # Medium Stacked Platform
    "/Game/Items/ItemTypes/Components/StorageRack_Medium": (2, 8, 1),  # Medium Storage
    "/Game/Items/ItemTypes/Components/Storage_Tall_T2_T1x24_IT": (2, 8, 2),  # Medium Storage Silo
    "/Game/Items/ItemTypes/Components/Storage_Tall_T2_T1x3_IT": (2, 8, 3),  # Tall Storage
    "/Game/Items/ItemTypes/Components/Seat_Medium": (2, 9, 1),  # Rover Seat
    "/Game/Items/ItemTypes/Components/RoverT1": (2, 9, 2),  # Tractor
    "/Game/Items/ItemTypes/Components/RoverT2B": (2, 9, 3),  # Trailer
    "/Game/Items/ItemTypes/Components/Horn_T2-01_IT": (2, 9, 4),  # Medium Buggy Horn
    "/Game/Items/ItemTypes/Components/Winch": (2, 9, 5),  # Winch
    "/Game/Items/ItemTypes/Components/Paver_T2_IT": (2, 10, 1),  # Paver
    "/Game/Items/ItemTypes/Components/DrillHead_T2_Strength_1": (2, 10, 2),  # Drill Strength 1
    "/Game/Items/ItemTypes/Components/DrillHead_T2_Strength_2": (2, 10, 3),  # Drill Strength 2
    "/Game/Items/ItemTypes/Components/DrillHead_T2_Strength_3": (2, 10, 4),  # Drill Strength 3
    "/Game/Items/ItemTypes/Components/Thruster_Consumable": (2, 11, 1),  # Solid-Fuel Thruster
    "/Game/Items/ItemTypes/Components/Thruster": (2, 11, 2),  # Hydrazine Thruster
    "/Game/Vehicles/Rails/RailPost_ShortBundle_ItemType": (2, 12, 1),  # Rail Post Bundle
    "/Game/Vehicles/Rails/RailPost_TallBundle_ItemType": (2, 12, 2),  # Tall Rail Post Bundle
    "/Game/Vehicles/Rails/RailPost_JunctionBundle_ItemType": (2, 12, 3),  # Rail Junction Bundle
    "/Game/Items/ItemTypes/Components/BreadboardPrinter_T3": (3, 1, 1),  # Large Printer
    "/Game/Items/ItemTypes/Components/Smelter": (3, 1, 2),  # Smelting Furnace
    "/Game/Items/ItemTypes/Components/MineralExtractor": (3, 1, 3),  # Soil Centrifuge
    "/Game/Items/ItemTypes/Components/ResourceCombiner_IT": (3, 1, 4),  # Chemistry Lab
    "/Game/Items/ItemTypes/Components/AtmosphericCondenser": (3, 1, 5),  # Atmospheric Condenser
    "/Game/Items/ItemTypes/Components/ResearchModule_Tier2": (3, 2, 1),  # Research Chamber
    "/Game/Items/ItemTypes/Components/Trade_Module": (3, 2, 3),  # Trade Platform
    "/Game/Items/ItemTypes/Components/Shredder_T3": (3, 2, 4),  # Large Shredder
    "/Game/Items/ItemTypes/Solar_Large_IT": (3, 3, 1),  # Large Solar Panel
    "/Game/Items/ItemTypes/Components/Wind_Large_IT": (3, 3, 2),  # Large Wind Turbine
    "/Game/Items/ItemTypes/Components/Battery_RealLarge": (3, 3, 3),  # Large Battery
    "/Game/Items/ItemTypes/Components/Platform_Standard_T3x1_P4": (3, 4, 1),  # Large Platform A
    "/Game/Items/ItemTypes/Components/Breadboard_Tier3": (3, 4, 2),  # Large Platform B
    "/Game/Items/ItemTypes/Components/Platform_Standard_T3x1_T1x20_P4": (3, 4, 3),  # Large Platform C
    "/Game/Items/ItemTypes/Components/Platform_T_T3x2_IT": (3, 4, 4),  # Large T-Platform
    "/Game/Items/ItemTypes/Components/Platfrom_Curve_T3x1P4_IT": (3, 4, 5),  # Large Curved Platform
    "/Game/Items/ItemTypes/Components/Platform_Long_T2x2_P6_IT": (3, 4, 6),  # Large Extended Platform
    "/Game/Items/ItemTypes/Components/Platform_Standard_T3x1x2_IT": (3, 4, 7),  # Large Stacked Platform
    "/Game/Items/ItemTypes/Components/LargeResourceCanister_IT": (3, 5, 1),  # Large Resource Canister
    "/Game/Items/ItemTypes/Components/StorageRack_Large": (3, 5, 2),  # Large Storage
    "/Game/Items/ItemTypes/Components/Storage_Tall_T3_T2x8_IT": (3, 5, 3),  # Large Storage Silo A
    "/Game/Items/ItemTypes/Components/Storage_Tall_T3_T2x12_IT": (3, 5, 4),  # Large Storage Silo B
    "/Game/Items/ItemTypes/Components/Storage_rack_T2_T1x15_a1x16_IT": (3, 5, 5),  # Large Active Storage
    "/Game/Items/ItemTypes/Components/LargeGasCanister_IT": (3, 5, 6),  # Large Gas Canister
    "/Game/Items/ItemTypes/Components/LiquidCanister_T3_IT": (3, 5, 7),  # Large Fluid & Soil Canister
    "/Game/Items/ItemTypes/Components/RoverT2": (3, 6, 1),  # Buggy
    "/Game/Items/ItemTypes/Components/Seat_Large": (3, 6, 2),  # Large Rover Seat
    "/Game/Items/ItemTypes/Components/Rover_Large": (3, 6, 3),  # Medium Rover
    "/Game/Items/ItemTypes/Components/Crane_Large": (3, 6, 5),  # Crane
    "/Game/Items/ItemTypes/Components/Horn_T3-01_IT": (3, 6, 6),  # Large Fog Horn
    "/Game/Items/ItemTypes/Components/Seat_Large_B": (3, 6, 7),  # Large Rover Seat B
    "/Game/Vehicles/Rails/RailCar_Engine_ItemType": (3, 7, 1),  # Rail Engine
    "/Game/Vehicles/Rails/RailCar_ItemType": (3, 7, 2),  # Rail Car
    "/Game/Items/ItemTypes/Components/Object_Ball_Beach_LargeA_IT": (3, 9, 1),  # Recreational Sphere
    "/Game/Vehicles/GravitySphere/GravitySphere_Large_IT": (3, 10, 1),  # Gravity Globe
    "/Game/Items/ItemTypes/Components/Shelter_T4": (4, 1, 1),  # Shelter
    "/Game/Items/ItemTypes/Components/ResourceExtractorLarge_IT": (4, 1, 2),  # Auto Extractor
    "/Game/Items/ItemTypes/Components/Shredder_T4": (4, 1, 3),  # Extra Large Shredder
    "/Game/Items/ItemTypes/Components/Solar_Array_T4": (4, 2, 1),  # Solar Array
    "/Game/Items/ItemTypes/Components/Wind_XL_IT": (4, 2, 2),  # XL Wind Turbine
    "/Game/Items/ItemTypes/Components/Platform_Arch_t1x6_IT": (4, 3, 1),  # Medium Sensor Arch
    "/Game/Items/ItemTypes/Components/Platform_Arch_t2x3_t1x3_p2": (4, 3, 2),  # XL Sensor Arch
    "/Game/Items/ItemTypes/Components/Platform_Net_T2x6_T1x1_P4_IT": (4, 3, 3),  # XL Sensor Canopy
    "/Game/Items/ItemTypes/Components/Storage_Ring_T2_T1x6": (4, 4, 1),  # Large Sensor Ring
    "/Game/Items/ItemTypes/Components/Platform_Ring_t1x6_p2": (4, 4, 2),  # Large Sensor Hoop A
    "/Game/Items/ItemTypes/Components/Platform_Ring_t1x6_p4": (4, 4, 3),  # Large Sensor Hoop B
    "/Game/Items/ItemTypes/Components/Platform_Ring_t2x3_t1x3_p3_IT": (4, 4, 4),  # XL Sensor Hoop A
    "/Game/Items/ItemTypes/Components/Platform_Ring_t2x6_t1x6_p3_IT": (4, 4, 5),  # XL Sensor Hoop B
    "/Game/Items/ItemTypes/Components/Platform_Standard_T4x1_P8": (4, 5, 1),  # Extra Large Platform A
    "/Game/Items/ItemTypes/Components/Platform_Standard_T2x10_P4": (4, 5, 2),  # Extra Large Platform B
    "/Game/Items/ItemTypes/Components/Platform_Standard_T4x1_T3x2_P4": (4, 5, 3),  # Extra Large Platform C
    "/Game/Items/ItemTypes/Components/platfrom_curve_t3x2_t2x1_P4_IT": (4, 5, 4),  # Extra Large Curved Platform
    "/Game/Items/ItemTypes/Components/Platform_Long_T3x1_T2x2_P4_IT": (4, 5, 5),  # XL Extended Platform
    "/Game/Items/ItemTypes/Components/Platform_Standard_T1x64": (4, 6, 1),  # Figurine Platform
    "/Game/Items/ItemTypes/Components/StorageRack_XL": (4, 6, 2),  # Extra Large Storage
    "/Game/Items/ItemTypes/Components/ExtraLargeResourceCanister_IT": (4, 6, 3),  # Extra Large Resource Canister
    "/Game/Items/ItemTypes/Components/Rover_XL": (4, 7, 1),  # Large Rover
    "/Game/Items/ItemTypes/Components/DeployableLandingPad": (4, 7, 2),  # Landing Pad
    "/Game/Items/ItemTypes/Components/Shuttle_T2_ThrusterSlot": (4, 7, 3),  # Small Shuttle
    "/Game/Items/ItemTypes/Components/Shuttle": (4, 7, 4),  # Medium Shuttle
    "/Game/Items/ItemTypes/Components/Shuttle_Large": (4, 7, 5),  # Large Shuttle
    "/Game/Vehicles/Rails/RailPost_Station_ItemType": (4, 8, 1),  # Rail Station
}


def catalog_location_name(asset_path: str) -> str:
    """Return the AP location name ("AP-R-<tab>-<row>-<col>") for a catalog asset."""
    tab, row, col = CATALOG_COORDINATES[asset_path]
    return f"AP-R-{tab}-{row}-{col}"


# ---------------------------------------------------------------------------
# Mission Definitions (from data/missions.json)
# Tuple format: (mission_id, english_title, region, mission_file, required_tag)
# required_tag is the mission's OWN requirement (see rules._MISSION_TAG_RULES). Everything it inherits from
# earlier missions comes from MISSION_PREREQUISITES; regions are where the objective is done.
# ---------------------------------------------------------------------------

CORE_MISSIONS: Tuple[Tuple[str, str, str, str, str], ...] = (
    # MissionTrailhead01-Base (7)
    ("Trailhead01_1.1", "Planetfall!", "Sylva", "MissionTrailhead01-Base", "none"),
    ("Trailhead01_1.1.1", "Astroneering Bas(e)ics", "Sylva", "MissionTrailhead01-Base", "none"),
    ("Trailhead01_1.1.1a", "Breathing Space", "Sylva", "MissionTrailhead01-Base", "none"),
    ("Trailhead01_1.1.1b", "Resourcing", "Sylva", "MissionTrailhead01-Base", "none"),
    ("Trailhead01_1.1.1c", "Landfilling", "Sylva", "MissionTrailhead01-Base", "none"),
    ("Trailhead01_1.1.1d", "Re-Tooling", "Sylva", "MissionTrailhead01-Base", "retooling"),
    ("Trailhead01_1.1.1.1", "Printing Up", "Sylva", "MissionTrailhead01-Base", "medium_printer"),
    # PowerMissionPathData (5)
    ("Trailhead01_1.1.1.1.1", "Powerful Problems", "Sylva", "PowerMissionPathData", "power"),
    ("Trailhead01_1.1.1.1.1.1", "Battery Backup", "Sylva", "PowerMissionPathData", "battery"),
    ("Trailhead01_1.1.1.1.1.1.1", "Eyes On Lithium", "Vesania", "PowerMissionPathData", "none"),
    ("Trailhead01_1.1.1.1.1.1.1.1", "Medium Battery", "Vesania", "PowerMissionPathData", "medium_battery"),
    ("Trailhead01_1.1.1.1.1.1.1.1.1", "High Tech Spec", "Sylva", "PowerMissionPathData", "rtg"),
    # ResearchMissionPathData (7)
    ("Trailhead01_1.1.1.1.3", "For Science!", "Sylva", "ResearchMissionPathData", "research_chamber"),
    ("Trailhead01_1.1.1.1.3.1", "Take a Byte", "Sylva", "ResearchMissionPathData", "research_chamber"),
    ("Trailhead01_1.1.1.1.3.1.1", "Advanced Explorer Kit", "Sylva", "ResearchMissionPathData", "explorer_kit"),
    ("Trailhead01_1.1.1.1.3.1.1.1", "Unlocked Potential", "Sylva", "ResearchMissionPathData", "late_bytes"),
    ("Trailhead01_1.1.1.1.3.2", "Here We Go A Sampling", "Sylva", "ResearchMissionPathData", "none"),
    ("Trailhead01_1.1.1.1.3.2.1", "Master of Unboxing", "Sylva", "ResearchMissionPathData", "power"),
    ("Trailhead01_1.1.1.1.3.3", "Cracking Caches", "Sylva", "ResearchMissionPathData", "boom"),
    # CraftingAndExplorationMissionPathData (12)
    ("Trailhead01_1.1.1.1.2", "Smelteringly Hot", "Sylva", "CraftingAndExplorationMissionPathData", "smelting"),
    ("Trailhead01_1.1.1.1.2.1", "To Parts Unknown", "Sylva", "CraftingAndExplorationMissionPathData", "spaceflight"),
    ("Trailhead01_1.1.1.1.2.1.1", "Forward Progress", "Desolo", "CraftingAndExplorationMissionPathData", "landing_pad"),
    ("Trailhead01_1.1.1.1.2.1.1.1", "Safe as Houses", "Atrox", "CraftingAndExplorationMissionPathData", "landing_pad"),
    ("Trailhead01_1.1.1.1.2.2", "Talking Tungsten", "Desolo", "CraftingAndExplorationMissionPathData", "smelting"),
    ("Trailhead01_1.1.1.1.2.2.1", "Materials Matters", "Sylva", "CraftingAndExplorationMissionPathData", "chemistry"),
    ("Trailhead01_1.1.1.1.2.2.1.1", "From Thin Air", "Sylva", "CraftingAndExplorationMissionPathData", "condenser"),
    ("Trailhead01_1.1.1.1.2.2.1.1.1", "Fuel for Thought", "Sylva", "CraftingAndExplorationMissionPathData", "condenser"),
    ("Trailhead01_1.1.1.1.2.2.1.1.2", "Composite Perfection", "Atrox", "CraftingAndExplorationMissionPathData", "rtg_alloy"),
    ("Trailhead01_1.1.1.1.2.3", "Movin' & Haulin'", "Sylva", "CraftingAndExplorationMissionPathData", "tractor"),
    ("Trailhead01_1.1.1.1.2.3.1", "Relocation Package", "Sylva", "CraftingAndExplorationMissionPathData", "packager"),
    ("Trailhead01_1.1.1.1.2.3.1.1", "Shred, Scrap, Trade", "Sylva", "CraftingAndExplorationMissionPathData", "shred_trade"),
    # AutomationMissionPathData (3)
    ("Trailhead01_1.1.1.1.4", "Arm Yourself!", "Sylva", "AutomationMissionPathData", "auto_arm"),
    ("Trailhead01_1.1.1.1.4.1", "Stuffed Storage", "Sylva", "AutomationMissionPathData", "medium_canister"),
    ("Trailhead01_1.1.1.1.4.1.1", "Unearthed", "Sylva", "AutomationMissionPathData", "auto_extractor"),
    # MissionTrailhead04-Vehicle (13)
    ("Vehicle1", "Prototype Recovery", "Desolo", "MissionTrailhead04-Vehicle", "boom"),
    ("Vehicle2", "Tracing the Transmission", "Desolo", "MissionTrailhead04-Vehicle", "boom"),
    ("Vehicle3-1", "Ingredient Investigations", "Desolo", "MissionTrailhead04-Vehicle", "condenser"),
    ("Vehicle3-2", "Electrical Engineering", "Desolo", "MissionTrailhead04-Vehicle", "smelting"),
    ("Vehicle4", "Onboarding", "Desolo", "MissionTrailhead04-Vehicle", "chemistry"),
    ("Vehicle5", "Vertical Thinking", "Vesania", "MissionTrailhead04-Vehicle", "boom"),
    ("Vehicle6", "Bootstrapping", "Vesania", "MissionTrailhead04-Vehicle", "boom"),
    ("Vehicle7-1", "Substance Selection", "Vesania", "MissionTrailhead04-Vehicle", "smelting"),
    ("Vehicle7-2", "What The Thrust?", "Vesania", "MissionTrailhead04-Vehicle", "condenser"),
    ("Vehicle8", "Further Refinement", "Vesania", "MissionTrailhead04-Vehicle", "condenser"),
    ("Vehicle9", "Analysis Paralysis", "Vesania", "MissionTrailhead04-Vehicle", "exo"),
    ("Vehicle10", "Finished Product", "Vesania", "MissionTrailhead04-Vehicle", "condenser"),
    ("VehicleGlobe1", "Globe Trotting", "Sylva", "MissionTrailhead04-Vehicle", "gravity_globe"),
    # MissionTrailhead02-Gateways (6)
    ("Mission_2-1", "Lights in the Distance", "Sylva", "MissionTrailhead02-Gateways", "none"),
    ("Mission_2-2", "Well, That's Weird", "Sylva", "MissionTrailhead02-Gateways", "power"),
    ("Mission_2-3", "A Core Concept", "Sylva Core", "MissionTrailhead02-Gateways", "none"),
    ("Mission_2-4", "There's Something Out There", "Unidentified Satellite", "MissionTrailhead02-Gateways", "none"),
    ("Mission_2-5", "Multi-Core Processing", "Unidentified Satellite", "MissionTrailhead02-Gateways", "none"),
    ("Mission_2-6", "Through the Looking Glass", "Unidentified Satellite", "MissionTrailhead02-Gateways", "none"),
    # MissionTrailhead03-Wanderer (4) — enabled only when wanderer_probes is enabled
    ("Mission_3-1", "Echoes of the Past", "Sylva", "MissionTrailhead03-Wanderer", "probe_scanner"),
    ("Mission_3-2", "Chasing Signals", "Sylva", "MissionTrailhead03-Wanderer", "probe_scanner"),
    ("Mission_3-3", "Things to Remember", "Atrox", "MissionTrailhead03-Wanderer", "probe_scanner"),
    ("Mission_3-4", "When and Where?", "Atrox", "MissionTrailhead03-Wanderer", "probe_scanner"),
)

SNAIL_MISSIONS: Tuple[Tuple[str, str, str, str, str], ...] = (
    # MissionTrailhead05-Snails (12)
    ("Snails000", "Bait & Switch", "Sylva", "MissionTrailhead05-Snails", "smelting"),
    ("Snails001", "Strange Object", "Sylva", "MissionTrailhead05-Snails", "smelting"),
    ("Snails002", "Jumper Cables", "Sylva", "MissionTrailhead05-Snails", "power"),
    ("Snails003", "A Breath of Fresh Air", "Sylva", "MissionTrailhead05-Snails", "power"),
    ("Snails004", "Know Thy Galastropod", "Sylva", "MissionTrailhead05-Snails", "power"),
    ("Snails010", "Tracking Power", "Sylva", "MissionTrailhead05-Snails", "power"),
    ("Snails011", "Galastropod Care", "Sylva", "MissionTrailhead05-Snails", "power"),
    ("Snails020", "Signal Boost", "Sylva", "MissionTrailhead05-Snails", "exo"),
    ("Snails021", "Wholesome Produce", "Sylva", "MissionTrailhead05-Snails", "none"),
    ("Snails030", "Overcharged", "Sylva", "MissionTrailhead05-Snails", "exo"),
    ("Snails040", "All Together Now", "Sylva", "MissionTrailhead05-Snails", "none"),
    ("Snails041", "Final Entry", "Sylva", "MissionTrailhead05-Snails", "none"),
    # MissionSnails-Sylva (4)
    ("Snails100", "G. sylva: Shells", "Sylva", "MissionSnails-Sylva", "power"),
    ("Snails101", "G. sylva: Terrarium", "Sylva", "MissionSnails-Sylva", "smelting"),
    ("Snails102", "G. sylva: Recovery", "Sylva", "MissionSnails-Sylva", "horn"),
    ("Snails103", "G. sylva: Verification", "Sylva", "MissionSnails-Sylva", "none"),
    # MissionSnails-Desolo (4)
    ("Snails200", "G. desolo: Shells", "Desolo", "MissionSnails-Desolo", "none"),
    ("Snails201", "G. desolo: Terrarium", "Desolo", "MissionSnails-Desolo", "smelting"),
    ("Snails202", "G. desolo: Recovery", "Desolo", "MissionSnails-Desolo", "horn"),
    ("Snails203", "G. desolo: Verification", "Desolo", "MissionSnails-Desolo", "none"),
    # MissionSnails-Calidor (4)
    ("Snails300", "G. calidor: Shells", "Calidor", "MissionSnails-Calidor", "none"),
    ("Snails301", "G. calidor: Terrarium", "Calidor", "MissionSnails-Calidor", "smelting"),
    ("Snails302", "G. calidor: Recovery", "Calidor", "MissionSnails-Calidor", "horn"),
    ("Snails303", "G. calidor: Verification", "Calidor", "MissionSnails-Calidor", "none"),
    # MissionSnails-Vesania (4)
    ("Snails400", "G. vesania: Shells", "Vesania", "MissionSnails-Vesania", "none"),
    ("Snails401", "G. vesania: Terrarium", "Vesania", "MissionSnails-Vesania", "none"),
    ("Snails402", "G. vesania: Recovery", "Vesania", "MissionSnails-Vesania", "horn"),
    ("Snails403", "G. vesania: Verification", "Vesania", "MissionSnails-Vesania", "none"),
    # MissionSnails-Novus (4)
    ("Snails500", "G. novus: Shells", "Novus", "MissionSnails-Novus", "none"),
    ("Snails501", "G. novus: Terrarium", "Novus", "MissionSnails-Novus", "smelting"),
    ("Snails502", "G. novus: Recovery", "Novus", "MissionSnails-Novus", "horn"),
    ("Snails503", "G. novus: Verification", "Novus", "MissionSnails-Novus", "none"),
    # MissionSnails-Glacio (4)
    ("Snails600", "G. glacio: Shells", "Glacio", "MissionSnails-Glacio", "boom"),
    ("Snails601", "G. glacio: Terrarium", "Glacio", "MissionSnails-Glacio", "condenser"),
    ("Snails602", "G. glacio: Recovery", "Glacio", "MissionSnails-Glacio", "horn"),
    ("Snails603", "G. glacio: Verification", "Glacio", "MissionSnails-Glacio", "none"),
    # MissionSnails-Atrox (4)
    ("Snails700", "G. atrox: Shells", "Atrox", "MissionSnails-Atrox", "none"),
    ("Snails701", "G. atrox: Terrarium", "Atrox", "MissionSnails-Atrox", "condenser"),
    ("Snails702", "G. atrox: Recovery", "Atrox", "MissionSnails-Atrox", "horn"),
    ("Snails703", "G. atrox: Verification", "Atrox", "MissionSnails-Atrox", "none"),
)

RAIL_MISSIONS: Tuple[Tuple[str, str, str, str, str], ...] = (
    # MissionTrailhead06-Railways (1)
    ("Rails000", "Digging Deeper", "Sylva", "MissionTrailhead06-Railways", "none"),
    # MissionRails-DepotA — Glacio (11)
    ("Rails001", "Snow Piercer", "Glacio", "MissionRails-DepotA", "none"),
    ("Rails002a", "Windup", "Glacio", "MissionRails-DepotA", "wind2"),
    ("Rails002b", "Logistical Chip", "Glacio", "MissionRails-DepotA", "exo"),
    ("Rails003", "Back On Track", "Glacio", "MissionRails-DepotA", "rail"),
    ("Rails004a", "Engine-uity", "Glacio", "MissionRails-DepotA", "rail"),
    ("Rails004b", "All Aboard", "Glacio", "MissionRails-DepotA", "rail"),
    ("Rails005", "Reinstation", "Glacio", "MissionRails-DepotA", "rail"),
    ("Rails006", "Site-ings", "Glacio", "MissionRails-DepotA", "rail"),
    ("Rails007a", "Better Freight Than Never", "Glacio", "MissionRails-DepotA", "rail"),
    ("Rails007b", "Cooler Runnings", "Glacio", "MissionRails-DepotA", "rail"),
    ("Rails008", "Rubberstamp", "Glacio", "MissionRails-DepotA", "rail"),
    # MissionRails-DepotB — Calidor (8)
    ("Rails009", "Curiouser And Curiouser", "Calidor", "MissionRails-DepotB", "rail"),
    ("Rails010a", "Sunrise", "Calidor", "MissionRails-DepotB", "solar2"),
    ("Rails010b", "Chipping In", "Calidor", "MissionRails-DepotB", "exo"),
    ("Rails011", "Manifestation", "Calidor", "MissionRails-DepotB", "rail"),
    ("Rails012", "Pile On", "Calidor", "MissionRails-DepotB", "rail"),
    ("Rails013a", "Just The Facts", "Calidor", "MissionRails-DepotB", "rail"),
    ("Rails013b", "They Belong In a Museum", "Calidor", "MissionRails-DepotB", "boom"),
    ("Rails014", "Logbook", "Calidor", "MissionRails-DepotB", "rail"),
    # MissionRails-DepotC — Sylva (9)
    ("Rails015", "Travelling Companion", "Sylva", "MissionRails-DepotC", "rail_companion"),
    ("Rails016", "Discovery Train", "Sylva", "MissionRails-DepotC", "rail"),
    ("Rails017", "Central Processing", "Sylva", "MissionRails-DepotC", "rail"),
    ("Rails018a", "Day & Night", "Sylva", "MissionRails-DepotC", "wind_solar"),
    ("Rails018b", "Dip Some Chips", "Sylva", "MissionRails-DepotC", "exo"),
    ("Rails019", "Un-arailable", "Sylva", "MissionRails-DepotC", "rail"),
    ("Rails020a", "Mystery Shrooms", "Sylva", "MissionRails-DepotC", "rail"),
    ("Rails020b", "Singular Substance", "Sylva", "MissionRails-DepotC", "deep_dig"),
    ("Rails021", "Training Complete", "Sylva", "MissionRails-DepotC", "rail"),
)

CHRONOS_MISSIONS: Tuple[Tuple[str, str, str, str, str], ...] = (
    ("Chronos001", "HELP", "Sylva", "MissionTrailhead07-Chronos", "none"),
    ("Chronos002", "A Fault in the Stars", "Sylva", "MissionTrailhead07-Chronos", "none"),
    ("Chronos002a", "Hi, I'm EVA", "Sylva", "MissionTrailhead07-Chronos", "none"),
    ("Chronos002b", "We Need to Talk", "Sylva", "MissionTrailhead07-Chronos", "none"),
    ("Chronos002c", "I Know You Like Missions", "Sylva", "MissionTrailhead07-Chronos", "none"),
    ("Chronos002d", "Controlled Fire(wall)", "Sylva", "MissionTrailhead07-Chronos", "none"),
    ("Chronos003", "Behind the Curtain", "Sylva", "MissionTrailhead07-Chronos", "sun"),
    ("Chronos004", "Time Out", "Sylva", "MissionTrailhead07-Chronos", "none"),
    ("Chronos005", "Files Missing", "Sylva", "MissionTrailhead07-Chronos", "none"),
    ("Chronos005a", "Need Input", "Sylva", "MissionTrailhead07-Chronos", "none"),
    ("Chronos005b", "Memory Disassembly", "Sylva", "MissionTrailhead07-Chronos", "none"),
    ("Chronos006", "Novus Roses", "Novus", "MissionTrailhead07-Chronos", "none"),
    ("Chronos007a", "Memory Fault: Peril", "Vesania", "MissionTrailhead07-Chronos", "none"),
    ("Chronos007b", "Memory Fragment: Peril", "Vesania", "MissionTrailhead07-Chronos", "none"),
    ("Chronos007c", "Memory Integration: Peril", "Vesania", "MissionTrailhead07-Chronos", "none"),
    ("Chronos007d", "What Was Lost", "Vesania", "MissionTrailhead07-Chronos", "none"),
    ("Chronos007e", "The Crash", "Vesania", "MissionTrailhead07-Chronos", "none"),
    ("Chronos007f", "You Are a Very Good Helper", "Vesania", "MissionTrailhead07-Chronos", "none"),
    ("Chronos007g", "There is More Bad News", "Vesania", "MissionTrailhead07-Chronos", "none"),
    ("Chronos008a", "Memory Fault: Discovery", "Atrox", "MissionTrailhead07-Chronos", "none"),
    ("Chronos008b", "Memory Fragment: Discovery", "Atrox", "MissionTrailhead07-Chronos", "none"),
    ("Chronos008c", "Memory Integration: Discovery", "Atrox", "MissionTrailhead07-Chronos", "none"),
    ("Chronos008d", "What Was Found", "Atrox", "MissionTrailhead07-Chronos", "none"),
    ("Chronos008e", "The Mind Bank and You", "Atrox", "MissionTrailhead07-Chronos", "none"),
    ("Chronos008f", "Echoes of Astroneers Past", "Atrox", "MissionTrailhead07-Chronos", "none"),
    ("Chronos008g", "Anyway, Our Mission", "Atrox", "MissionTrailhead07-Chronos", "none"),
    ("Chronos009a", "Memory Fault: Hope", "Calidor", "MissionTrailhead07-Chronos", "none"),
    ("Chronos009b", "Memory Fragment: Hope", "Calidor", "MissionTrailhead07-Chronos", "none"),
    ("Chronos009c", "Memory Integration: Hope", "Calidor", "MissionTrailhead07-Chronos", "none"),
    ("Chronos009d", "What Was Left Behind", "Calidor", "MissionTrailhead07-Chronos", "none"),
    ("Chronos009e", "Chronos Loves Reading", "Calidor", "MissionTrailhead07-Chronos", "none"),
    ("Chronos009f", "I Am a Fox", "Calidor", "MissionTrailhead07-Chronos", "none"),
    ("Chronos009g", "Almost There", "Calidor", "MissionTrailhead07-Chronos", "none"),
    ("Chronos010", "Final Approval", "Sylva", "MissionTrailhead07-Chronos", "none"),
    ("Chronos011", "[ERROR]", "Sylva", "MissionTrailhead07-Chronos", "none"),
    ("Chronos012", "S-O-S", "Sylva", "MissionTrailhead07-Chronos", "none"),
    ("Chronos013", "So Long...", "Sylva", "MissionTrailhead07-Chronos", "none"),
    ("Chronos014", "...For Now", "Sylva", "MissionTrailhead07-Chronos", "none"),
)


ALL_MISSIONS: Tuple[Tuple[str, str, str, str, str], ...] = CORE_MISSIONS + SNAIL_MISSIONS + RAIL_MISSIONS + CHRONOS_MISSIONS
_MISSION_TITLES: Dict[str, str] = {m[0]: m[1] for m in ALL_MISSIONS}


def _dotted_parent(mission_id: str) -> Tuple[str, ...]:
    """Trailhead 01 ids encode their parent: 'Trailhead01_1.1.1.1.2.2' <- 'Trailhead01_1.1.1.1.2'."""
    prefix, _, path = mission_id.partition("_")
    parts = path.split(".")
    if prefix != "Trailhead01" or len(parts) <= 2:
        return ()
    return (f"{prefix}_{'.'.join(parts[:-1])}",)


def _chain(ids: List[str]) -> Dict[str, Tuple[str, ...]]:
    """Each mission requires the one before it (stricter than the game where it branches; always safe)."""
    return {ids[i]: (ids[i - 1],) for i in range(1, len(ids))}


def _build_mission_prerequisites() -> Dict[str, Tuple[str, ...]]:
    """Missions that must be completed before a mission becomes available (astroneer.wiki.gg Missions table,
    and the in-game unlock order). A mission's logic rule is its own requirement AND all of its prerequisites'."""
    pre: Dict[str, Tuple[str, ...]] = {}
    for mission_id, *_ in CORE_MISSIONS:
        parent = _dotted_parent(mission_id)
        if parent:
            pre[mission_id] = parent
    pre.update(_chain([f"Mission_2-{n}" for n in range(1, 7)]))
    pre.update(_chain([f"Mission_3-{n}" for n in range(1, 5)]))
    pre["Mission_3-1"] = ("Trailhead01_1.1.1.1.2.2.1.1",)  # Echoes of the Past <- From Thin Air
    pre.update({
        "Vehicle1": ("Trailhead01_1.1.1.1.2.1",),  # Prototype Recovery <- To Parts Unknown
        "Vehicle2": ("Vehicle1",),
        "Vehicle3-1": ("Vehicle2",),
        "Vehicle3-2": ("Vehicle2",),
        "Vehicle4": ("Vehicle3-1", "Vehicle3-2"),
        "Vehicle5": ("Vehicle4", "Trailhead01_1.1.1.1.2.2.1.1.1"),  # Vertical Thinking <- Fuel for Thought
        "Vehicle6": ("Vehicle5",),
        "Vehicle7-1": ("Vehicle6",),
        "Vehicle7-2": ("Vehicle6",),
        "Vehicle8": ("Vehicle7-1", "Vehicle7-2"),
        "Vehicle9": ("Vehicle8",),
        "Vehicle10": ("Vehicle9",),
    })
    # Galastropods: Sylva -> Desolo + Calidor -> Vesania + Novus -> Glacio + Atrox, all from the Sylva lab.
    pre.update({
        "Snails000": ("Trailhead01_1.1.1.1.2",),  # Bait & Switch <- Smelteringly Hot
        "Snails001": ("Snails000",),
        "Snails002": ("Snails001",),
        "Snails003": ("Snails001",),
        "Snails004": ("Snails002", "Snails003"),
        "Snails100": ("Snails004",),
        "Snails010": ("Snails103",),
        "Snails011": ("Snails103",),
        "Snails200": ("Snails010",),
        "Snails300": ("Snails010",),
        "Snails020": ("Snails203", "Snails303"),
        "Snails021": ("Snails203", "Snails303"),
        "Snails400": ("Snails020",),
        "Snails500": ("Snails020",),
        "Snails030": ("Snails403", "Snails503"),
        "Snails600": ("Snails030",),
        "Snails700": ("Snails030",),
        "Snails040": ("Snails603", "Snails703"),
        "Snails041": ("Snails040",),
    })
    for planet in range(1, 8):  # Shells -> Terrarium -> Recovery -> Verification on each planet
        ids = [f"Snails{planet}0{step}" for step in range(4)]
        pre.update(_chain(ids))
    # Railways are linear: Digging Deeper <- Talking Tungsten, then depot A (Glacio), B (Calidor), C (Sylva).
    rails = [m[0] for m in RAIL_MISSIONS]
    pre.update(_chain(rails))
    pre["Rails000"] = ("Trailhead01_1.1.1.1.2.2",)
    # Chronos needs the end of the crafting, snail and rail lines (whatever the mission toggles are: the
    # missions exist in the game either way).
    chronos = [m[0] for m in CHRONOS_MISSIONS]
    pre.update(_chain(chronos))
    pre["Chronos001"] = ("Trailhead01_1.1.1.1.2.2.1.1.2", "Snails041", "Rails021")
    return pre


MISSION_PREREQUISITES: Dict[str, Tuple[str, ...]] = _build_mission_prerequisites()
MISSION_BY_ID: Dict[str, Tuple[str, str, str, str, str]] = {m[0]: m for m in ALL_MISSIONS}


def mission_package_item_name(mission_id: str) -> str:
    """'Care Package: <mission title>' (titles are unique across the mission tables)."""
    return f"Care Package: {_MISSION_TITLES.get(mission_id, mission_id)}"


def _build_location_defs() -> Tuple[LocationDef, ...]:
    locs: List[LocationDef] = []

    # 1. Off-Planet Landings (361420001+) — 6 checks
    landing_idx = 0
    for planet in PLANET_DEFS:
        if planet.name == "Sylva":
            continue
        locs.append(
            LocationDef(
                code=BASE_LOCATION_ID + LOC_ID_LANDING_OFFSET + landing_idx,
                name=f"Land on {planet.name}",
                region=planet.name,
                category="planet_landing",
                game_id=planet.planet_enum,
                extra={"planet": planet.name, "planet_asset": planet.asset_path},
            )
        )
        landing_idx += 1

    # 2. Gateway Chambers — First per planet (361420020+) — 7 checks
    for idx, planet in enumerate(PLANET_DEFS):
        locs.append(
            LocationDef(
                code=BASE_LOCATION_ID + LOC_ID_GATE_FIRST_OFFSET + idx,
                name=f"{planet.name}: First Gateway Chamber",
                region=planet.name,
                category="gateway_chamber_first",
                game_id=f"{planet.planet_enum}:chamber_first",
                extra={"planet": planet.name, "planet_enum": planet.planet_enum},
            )
        )

    # 3. Gateway Chambers — All individual chambers (361420040+) — 34 checks
    gate_idx = 0
    for planet in PLANET_DEFS:
        for chamber_num in range(1, planet.gateway_chambers + 1):
            locs.append(
                LocationDef(
                    code=BASE_LOCATION_ID + LOC_ID_GATE_ALL_OFFSET + gate_idx,
                    name=f"{planet.name}: Gateway Chamber {chamber_num}",
                    region=planet.name,
                    category="gateway_chamber_all",
                    game_id=f"{planet.planet_enum}:chamber_{chamber_num}",
                    extra={
                        "planet": planet.name,
                        "planet_enum": planet.planet_enum,
                        "chamber_index": chamber_num,
                    },
                )
            )
            gate_idx += 1

    # 4. Gateway Engines / Planet Cores (361420100+) — 7 checks
    for idx, planet in enumerate(PLANET_DEFS):
        locs.append(
            LocationDef(
                code=BASE_LOCATION_ID + LOC_ID_CORE_OFFSET + idx,
                name=f"{planet.name}: Gateway Engine",
                region=f"{planet.name} Core",
                category="gateway_engine",
                game_id=f"{planet.planet_enum}:core",
                extra={"planet": planet.name, "planet_enum": planet.planet_enum},
            )
        )

    # 5. Wanderer Historical Probes (361420120+) — 7 checks
    for idx, planet in enumerate(PLANET_DEFS):
        locs.append(
            LocationDef(
                code=BASE_LOCATION_ID + LOC_ID_PROBE_OFFSET + idx,
                name=f"{planet.name}: Historical Probe ({planet.probe_name})",
                region=planet.name,
                category="wanderer_probe",
                game_id=planet.probe_asset,
                extra={
                    "planet": planet.name,
                    "planet_enum": planet.planet_enum,
                    "probe_name": planet.probe_name,
                },
            )
        )

    # 6. Byte Milestones (361420140+) — 8 checks
    for idx, threshold in enumerate(BYTE_MILESTONE_THRESHOLDS):
        locs.append(
            LocationDef(
                code=BASE_LOCATION_ID + LOC_ID_BYTES_OFFSET + idx,
                name=f"Bytes Milestone: {threshold}",
                region="Sylva",
                category="byte_milestone",
                game_id=f"bytes:{threshold}",
                extra={"byte_threshold": threshold},
            )
        )

    # 7. Research Catalog Blueprint Purchases (361421000+)
    for idx, (display_name, printer_tier, asset_path) in enumerate(CATALOG_ENTRIES):
        locs.append(
            LocationDef(
                code=BASE_LOCATION_ID + LOC_ID_CATALOG_OFFSET + idx,
                name=catalog_location_name(asset_path),
                region="Sylva",
                category="catalog",
                game_id=asset_path,
                extra={
                    "printer_tier": printer_tier,
                    "display_name": display_name,
                    "catalog_tab": CATALOG_COORDINATES[asset_path][0],
                    "catalog_row": CATALOG_COORDINATES[asset_path][1],
                    "catalog_col": CATALOG_COORDINATES[asset_path][2],
                },
            )
        )

    # 8. Core Missions (361422000+)
    for idx, (mission_id, title, region, mission_file, req_tag) in enumerate(CORE_MISSIONS):
        cat = "mission_wanderer" if mission_file == "MissionTrailhead03-Wanderer" else "mission_core"
        locs.append(
            LocationDef(
                code=BASE_LOCATION_ID + LOC_ID_MISSION_CORE_OFFSET + idx,
                name=f"Mission: {title}",
                region=region,
                category=cat,
                game_id=mission_id,
                extra={"mission_file": mission_file, "required_tag": req_tag},
            )
        )

    # 9. Snail Missions (361422200+)
    for idx, (mission_id, title, region, mission_file, req_tag) in enumerate(SNAIL_MISSIONS):
        locs.append(
            LocationDef(
                code=BASE_LOCATION_ID + LOC_ID_MISSION_SNAIL_OFFSET + idx,
                name=f"Mission: {title}",
                region=region,
                category="mission_snail",
                game_id=mission_id,
                extra={"mission_file": mission_file, "required_tag": req_tag},
            )
        )

    # 10. Railway Missions (361422300+)
    for idx, (mission_id, title, region, mission_file, req_tag) in enumerate(RAIL_MISSIONS):
        locs.append(
            LocationDef(
                code=BASE_LOCATION_ID + LOC_ID_MISSION_RAIL_OFFSET + idx,
                name=f"Mission: {title}",
                region=region,
                category="mission_rail",
                game_id=mission_id,
                extra={"mission_file": mission_file, "required_tag": req_tag},
            )
        )

    # 11. Chronos Missions (361422400+)
    for idx, (mission_id, title, region, mission_file, req_tag) in enumerate(CHRONOS_MISSIONS):
        locs.append(
            LocationDef(
                code=BASE_LOCATION_ID + LOC_ID_MISSION_CHRONOS_OFFSET + idx,
                name=f"Mission: {title}",
                region=region,
                category="mission_chronos",
                game_id=mission_id,
                extra={"mission_file": mission_file, "required_tag": req_tag},
            )
        )

    return tuple(locs)


def _drop_starter_unlocks_from_items(defs: Tuple[ItemDef, ...]) -> Tuple[ItemDef, ...]:
    """Removes blueprints the game already starts with. Items left with no blueprint are dropped;
    item codes of everything else stay unchanged."""
    out: List[ItemDef] = []
    for item in defs:
        if item.game_assets and item.category != "care_package":  # packages hold physical items
            kept = tuple(a for a in item.game_assets if a not in _STARTER_KNOWN_SET)
            if not kept:
                continue
            if kept != item.game_assets:
                if item.count > 1:
                    raise ValueError(f"progressive item {item.name!r} lists a starter blueprint")
                item = replace(item, game_assets=kept)
        out.append(item)
    return tuple(out)


# Missions left out of randomization: Planetfall completes on landing and its reward is the starting
# gear (oxygenator, shelter, printer) delivered to the Landing Pad, which every seed needs. The client
# also leaves its vanilla rewards untouched.
VANILLA_MISSION_IDS: Tuple[str, ...] = ("Trailhead01_1.1",)

# Quest items (rift anchors, terrariums, snails, Fault Finders) are needed by the next mission in their
# line; shuffling them could lock a mission behind its own key. Missions that reward one keep their
# vanilla rewards (they are still checks, just without a Care Package item).
QUEST_ITEM_PREFIXES: Tuple[str, ...] = (
    "/Game/Items/Snails/",
    "/Game/Items/FaultFinder/",
    "/Game/Items/ItemTypes/Missions/",
)
VANILLA_REWARD_MISSION_IDS: Tuple[str, ...] = tuple(
    sorted(
        set(VANILLA_MISSION_IDS)
        | {
            mission_id
            for mission_id, rewards in MISSION_ITEM_REWARDS.items()
            if any(asset.startswith(QUEST_ITEM_PREFIXES) for asset, _count in rewards)
        }
    )
)


def _drop_starter_unlocks_from_locations(defs: Tuple[LocationDef, ...]) -> Tuple[LocationDef, ...]:
    """Catalog entries that start unlocked can never be bought, so they cannot be checks; vanilla-only
    missions are not checks either. Remaining location codes are unchanged."""
    return tuple(
        loc
        for loc in defs
        if not (loc.category == "catalog" and loc.game_id in _STARTER_KNOWN_SET)
        and not (loc.category.startswith("mission") and loc.game_id in VANILLA_MISSION_IDS)
    )


ITEM_DEFS: Tuple[ItemDef, ...] = _drop_starter_unlocks_from_items(_build_item_defs())
LOCATION_DEFS: Tuple[LocationDef, ...] = _drop_starter_unlocks_from_locations(_build_location_defs())


def export_id_manifest() -> Dict[str, Any]:
    """Return a JSON-serializable manifest of all AP IDs <-> Astroneer internal IDs.

    Intended to be shared between the APWorld and the C++ UE4SS client mod.
    """
    return {
        "game": "Astroneer",
        "base_item_id": BASE_ITEM_ID,
        "base_location_id": BASE_LOCATION_ID,
        "starter_known_assets": list(STARTER_KNOWN_ASSETS),
        "vanilla_mission_ids": list(VANILLA_MISSION_IDS),
        # Missions whose vanilla rewards the client must leave untouched (see VANILLA_REWARD_MISSION_IDS).
        "vanilla_reward_missions": list(VANILLA_REWARD_MISSION_IDS),
        "planets": [
            {
                "name": p.name,
                "planet_enum": p.planet_enum,
                "asset_path": p.asset_path,
                "gateway_chambers": p.gateway_chambers,
                "core_drill_tier": p.core_drill_tier,
                "probe_name": p.probe_name,
                "probe_asset": p.probe_asset,
            }
            for p in PLANET_DEFS
        ],
        "items": [
            {
                "id": item.code,
                "name": item.name,
                "classification": item.classification,
                "category": item.category,
                "count": item.count,
                "group": item.group,
                "grouping_mode": item.grouping_mode,
                "game_assets": list(item.game_assets),
                "payload_value": item.payload_value,
            }
            for item in ITEM_DEFS
        ],
        "locations": [
            {
                "id": loc.code,
                "name": loc.name,
                "display_name": loc.extra.get("display_name", loc.name),
                "region": loc.region,
                "category": loc.category,
                "game_id": loc.game_id,
                "extra": dict(loc.extra),
            }
            for loc in LOCATION_DEFS
        ],
    }
