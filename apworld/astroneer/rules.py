"""Access rules.

Every capability below includes what it costs to build (recipes from astroneer.wiki.gg). Resources that
exist only on other planets pull in spaceflight:

- Aluminum (Small Shuttle, Solid-Fuel Thruster, Tractor, Auto Arm, Landing Pad) and Zinc/Ceramic/Copper
  are smelted, so they need the Smelting Furnace.
- Tungsten (Chemistry Lab, Medium Generator) is only on Desolo and Calidor.
- Iron (Atmospheric Condenser, Medium Shredder, Steel) is only on Novus and Glacio.
- Explosive Powder (Dynamite) needs Sulfur, a gas condensed on Calidor or Atrox.
- Steel (Probe Scanner, Hydrazine Thruster, Auto Extractor) needs Argon from the Condenser.

Power never gates anything: the Small Generator is a starter blueprint and generators stack (15 cover
the 30 U/s of the hardest Gateway Chamber).

Missions require their own objective (required_tag) and, recursively, every mission that has to be done
before they appear in the game (game_data.MISSION_PREREQUISITES).
"""

from __future__ import annotations

from typing import TYPE_CHECKING, Callable, Dict

from BaseClasses import CollectionState
from worlds.generic.Rules import set_rule

from .game_data import MISSION_BY_ID, MISSION_PREREQUISITES
from .locations import LOCATION_TABLE, PLANET_DEFS, PLANETS
from .options import Goal
from .regions import is_location_enabled

if TYPE_CHECKING:
    from . import AstroneerWorld

Rule = Callable[[CollectionState], bool]


class AstroneerLogic:
    """Capability checks for one player. Bundles (blueprint_grouping = grouped) count for their parts."""

    def __init__(self, player: int, catalog_checks: bool) -> None:
        self.player = player
        # With catalog checks off the vanilla catalog sells every blueprint for Bytes.
        self.catalog_checks = catalog_checks

    def has(self, state: CollectionState, *names: str) -> bool:
        return state.has_any(names, self.player)

    def catalog_blueprint(self, state: CollectionState, name: str) -> bool:
        return not self.catalog_checks or state.has(name, self.player)

    # --- Processing & travel -------------------------------------------------------------------------

    def smelting(self, state: CollectionState) -> bool:
        return self.has(state, "Smelting Furnace", "Core Processing Bundle")

    def spaceflight(self, state: CollectionState) -> bool:
        # A Small Shuttle with one Solid-Fuel Thruster reaches any planet and back (a launch and each
        # planet transition use one of its 4 charges). Both are made of Aluminum.
        return (
            state.has("Progressive Shuttle", self.player)
            and state.has("Progressive Thruster", self.player)
            and self.smelting(state)
        )

    def tungsten(self, state: CollectionState) -> bool:
        return self.spaceflight(state)  # Wolframite: Desolo, Calidor (smelted)

    def iron(self, state: CollectionState) -> bool:
        return self.spaceflight(state)  # Hematite: Novus, Glacio (smelted)

    def chemistry(self, state: CollectionState) -> bool:
        # Chemistry Lab = Ceramic + Tungsten + Glass.
        return self.has(state, "Chemistry Lab", "Core Processing Bundle") and self.smelting(state) and self.tungsten(state)

    def condenser(self, state: CollectionState) -> bool:
        # Atmospheric Condenser = Plastic (Chemistry Lab) + Glass + Iron.
        return (
            self.has(state, "Atmospheric Condenser", "Core Processing Bundle")
            and self.chemistry(state)
            and self.iron(state)
        )

    def steel(self, state: CollectionState) -> bool:
        return self.condenser(state)  # Iron + Carbon + Argon (Chemistry Lab)

    def explosives(self, state: CollectionState) -> bool:
        # Dynamite = Explosive Powder = Carbon x2 + Sulfur (Calidor/Atrox air) in the Chemistry Lab.
        return self.has(state, "Dynamite", "Logistics & Automation Bundle") and self.condenser(state)

    def exo_chip(self, state: CollectionState) -> bool:
        # EXO Chips come from EXO Caches and Vehicle Data Recorders, which have to be blown open.
        return self.explosives(state)

    def drill(self, state: CollectionState, tier: int) -> bool:
        # Drill Mod 1 = Ceramic, 2 = Tungsten Carbide (Chemistry Lab), 3 = Diamond (Graphene: Hydrazine).
        if tier <= 0:
            return True
        return (
            state.has("Progressive Drill Mod", self.player, tier)
            and self.smelting(state)
            and (tier < 2 or self.chemistry(state))
            and (tier < 3 or self.condenser(state))
        )

    def triptych(self, state: CollectionState, planet: str) -> bool:
        """The planet's Gateway Engine needs a Geometric Triptych made from one resource."""
        if planet == "Sylva":
            return True  # Quartz
        if planet == "Desolo":
            return self.smelting(state)  # Zinc
        # Calidor: Explosive Powder, Vesania: Graphene, Novus: Silicone, Glacio: Diamond, Atrox: Hydrogen
        return self.condenser(state)

    # --- Blueprints ----------------------------------------------------------------------------------

    def oxygenator(self, state: CollectionState) -> bool:
        return state.has("Oxygenator", self.player)

    def battery(self, state: CollectionState) -> bool:
        # Small Battery = Zinc; Medium Battery = Zinc + Lithium (Vesania/Novus).
        small = self.catalog_blueprint(state, "Small Battery") and self.smelting(state)
        medium = self.has(state, "Medium Battery", "Power Generation Bundle") and self.spaceflight(state)
        return small or medium

    def horn(self, state: CollectionState) -> bool:
        return self.catalog_blueprint(state, "Small Trumpet Horn")  # 1 Resin

    def landing_pad(self, state: CollectionState) -> bool:
        return self.has(state, "Deployable Landing Pad", "Core Processing Bundle") and self.smelting(state)

    def probe_scanner(self, state: CollectionState) -> bool:
        return state.has("Probe Scanner", self.player) and self.steel(state)

    def wind(self, state: CollectionState, count: int) -> bool:
        return state.has("Progressive Wind", self.player, count) and self.smelting(state)

    def solar(self, state: CollectionState, count: int) -> bool:
        return state.has("Progressive Solar", self.player, count) and self.smelting(state)


def _mission_tag_rules(logic: AstroneerLogic) -> Dict[str, Rule]:
    """A mission's own objective, on top of its prerequisites and its region."""
    lg = logic
    p = logic.player
    return {
        "none": lambda s: True,
        "power": lambda s: True,
        "medium_printer": lambda s: True,
        "research_chamber": lambda s: True,
        "smelting": lg.smelting,
        "retooling": lambda s: (
            lg.has(s, "Boost Mod", "Terrain Augments Bundle") and lg.drill(s, 1)  # Boost Mod = Zinc
        ),
        "battery": lg.battery,
        "medium_battery": lambda s: lg.has(s, "Medium Battery", "Power Generation Bundle") and lg.smelting(s),
        # RTG = Nanocarbon Alloy (Steel + Titanium Alloy + Helium from Atrox) + Lithium.
        "rtg": lambda s: lg.has(s, "RTG", "Power Generation Bundle") and lg.condenser(s),
        "rtg_alloy": lg.condenser,
        # Unlock the Oxygen Tank, Power Cells, Glowsticks and Dynamite blueprints (unlocking is enough).
        "explorer_kit": lambda s: (
            lg.catalog_blueprint(s, "Oxygen Tank")
            and lg.catalog_blueprint(s, "Power Cells")
            and lg.catalog_blueprint(s, "Glowsticks")
            and lg.has(s, "Dynamite", "Logistics & Automation Bundle")
        ),
        "late_bytes": lg.spaceflight,
        "boom": lg.explosives,
        "exo": lg.exo_chip,
        # To Parts Unknown: print a Small Shuttle, print and install an Oxygenator, print a thruster.
        "spaceflight": lambda s: lg.spaceflight(s) and lg.oxygenator(s),
        "landing_pad": lg.landing_pad,
        "chemistry": lg.chemistry,
        "condenser": lg.condenser,
        "tractor": lambda s: lg.has(s, "Tractor & Trailer", "Vehicles & Mobility Bundle") and lg.smelting(s),
        "packager": lambda s: lg.has(s, "Packager", "Logistics & Automation Bundle"),
        # Medium Shredder = 2 Iron; Trade Platform = EXO Chip + Tungsten + Iron.
        "shred_trade": lambda s: (
            (s.has_all(("Medium Shredder", "Trade Platform"), p) or s.has("Logistics & Automation Bundle", p))
            and lg.iron(s)
            and lg.exo_chip(s)
        ),
        "auto_arm": lambda s: lg.has(s, "Auto Arm", "Logistics & Automation Bundle") and lg.smelting(s),
        # Medium Resource Canister = Plastic + Glass.
        "medium_canister": lambda s: (
            lg.has(s, "Medium Resource Canister", "Logistics & Automation Bundle") and lg.chemistry(s)
        ),
        # Auto Extractor = EXO Chip + Rubber + Tungsten Carbide + Steel.
        "auto_extractor": lambda s: (
            lg.has(s, "Auto Extractor", "Logistics & Automation Bundle") and lg.steel(s) and lg.exo_chip(s)
        ),
        "gravity_globe": lambda s: lg.has(s, "Gravity Globe", "Vehicles & Mobility Bundle"),
        "probe_scanner": lg.probe_scanner,
        "horn": lg.horn,
        # Rail Engine = Resin + Aluminum + Copper; Rail Post Bundle = Resin + Aluminum.
        "rail": lambda s: s.has("Rail Engine & Posts", p) and lg.smelting(s),
        "wind2": lambda s: lg.wind(s, 2),
        "solar2": lambda s: lg.solar(s, 2),
        "wind_solar": lambda s: lg.wind(s, 2) and lg.solar(s, 2),
        # Travelling Companion: EXO Chip, Aluminum Alloy, Tungsten Carbide, Copper.
        "rail_companion": lambda s: lg.chemistry(s) and lg.exo_chip(s),
        "deep_dig": lambda s: lg.drill(s, 1),  # Astronium sits in the outer core layers
        # Behind the Curtain travels to the Sun. Its predecessor rewards a Large Shuttle, so assume the
        # Sun needs one: Large Shuttle = 2 EXO Chips + Titanium Alloy (Graphene) + Ceramic.
        "sun": lambda s: (
            s.has("Progressive Shuttle", p, 3) and lg.spaceflight(s) and lg.exo_chip(s) and lg.condenser(s)
        ),
    }


def _region_rules(logic: AstroneerLogic) -> Dict[str, Rule]:
    """What it takes to stand in each region (mirrors the entrance rules in set_rules)."""
    player = logic.player
    rules: Dict[str, Rule] = {"Menu": lambda s: True}
    for planet_def in PLANET_DEFS:
        planet = planet_def.name
        surface: Rule = (lambda s: True) if planet == "Sylva" else logic.spaceflight
        rules[planet] = surface
        rules[f"{planet} Core"] = lambda s, surface=surface, tier=planet_def.core_drill_tier, name=planet: (
            surface(s) and logic.drill(s, tier) and logic.triptych(s, name)
        )
    rules["Unidentified Satellite"] = lambda s: (
        logic.spaceflight(s) and _activated_core_count(s, player) == len(PLANETS)
    )
    return rules


def _build_mission_rules(logic: AstroneerLogic) -> Dict[str, Rule]:
    """Mission id -> rule: its own requirement AND, transitively, every prerequisite's requirement and
    region (a prerequisite done on Desolo needs spaceflight even if the mission itself is on Sylva)."""
    tags = _mission_tag_rules(logic)
    regions = _region_rules(logic)
    flattened: Dict[str, tuple] = {}

    def own(mission_id: str) -> Rule:
        tag = MISSION_BY_ID[mission_id][4]
        if tag not in tags:
            raise KeyError(f"mission {mission_id} has unknown required_tag {tag!r}")
        return tags[tag]

    def collect(mission_id: str) -> tuple:
        # Every mission in the prerequisite closure, including itself.
        if mission_id not in flattened:
            ids = {mission_id}
            for pre in MISSION_PREREQUISITES.get(mission_id, ()):
                ids.update(collect(pre))
            flattened[mission_id] = tuple(sorted(ids))
        return flattened[mission_id]

    rules: Dict[str, Rule] = {}
    for mission_id in MISSION_BY_ID:
        closure = collect(mission_id)
        needed = [own(m) for m in closure]
        needed += [regions[MISSION_BY_ID[m][2]] for m in closure if m != mission_id]
        parts = tuple({id(r): r for r in needed}.values())
        rules[mission_id] = lambda s, parts=parts: all(r(s) for r in parts)
    return rules


def _activated_core_count(state: CollectionState, player: int) -> int:
    return sum(1 for planet in PLANETS if state.has(f"{planet} Core Activated", player))


def set_rules(world: AstroneerWorld) -> None:
    """Apply region entrance rules, location rules, and victory condition."""
    player = world.player
    multiworld = world.multiworld
    logic = AstroneerLogic(player, bool(world.options.catalog_checks))
    mission_rules = _build_mission_rules(logic)

    # 1. Planet travel, Gateway activation and core descent.
    for planet_def in PLANET_DEFS:
        planet = planet_def.name
        if planet != "Sylva":
            set_rule(multiworld.get_entrance(f"Fly to {planet}", player), logic.spaceflight)
        # Gateway Chambers only need power, which is always available (stacked Small Generators).
        # Reaching and activating the Gateway Engine: the planet's drill tier and its triptych resource.
        set_rule(
            multiworld.get_entrance(f"Descend to {planet} Core", player),
            lambda state, tier=planet_def.core_drill_tier, name=planet: (
                logic.drill(state, tier) and logic.triptych(state, name)
            ),
        )

    # 2. The Unidentified Satellite: a second triptych per planet, i.e. every core activated.
    set_rule(
        multiworld.get_entrance("Travel to Unidentified Satellite", player),
        lambda state: logic.spaceflight(state) and _activated_core_count(state, player) == len(PLANETS),
    )

    # 3. Locations.
    for loc_name, loc_data in LOCATION_TABLE.items():
        if not is_location_enabled(world, loc_data):
            continue
        loc = multiworld.get_location(loc_name, player)
        cat = loc_data.category

        if cat == "wanderer_probe":
            set_rule(loc, logic.probe_scanner)
        elif cat == "byte_milestone":
            if int(loc_data.extra["byte_threshold"]) >= 20000:
                set_rule(loc, logic.spaceflight)  # deeper and off-world samples are worth more
        elif cat.startswith("mission_"):
            set_rule(loc, mission_rules[loc_data.game_id])
        # Catalog purchases only need Bytes; Gateway Chambers and landings only need their region.

    # 4. Victory condition.
    goal = world.options.goal
    if goal == Goal.option_unidentified_satellite:
        multiworld.completion_condition[player] = lambda state: state.has("Victory", player)
    elif goal == Goal.option_core_hunt:
        needed = int(world.options.core_hunt_count)
        multiworld.completion_condition[player] = (
            lambda state, count=needed: _activated_core_count(state, player) >= count
        )
    elif goal == Goal.option_gateway_network:
        multiworld.completion_condition[player] = lambda state: all(
            state.has(f"{planet} Gateway Activated", player) for planet in PLANETS
        )
