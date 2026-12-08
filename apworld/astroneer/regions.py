from __future__ import annotations

from typing import TYPE_CHECKING, Dict

from BaseClasses import ItemClassification, Region

from .items import AstroneerItem
from .locations import LOCATION_TABLE, PLANETS, AstroneerLocation, LocationData
from .options import GatewayChambersMode

if TYPE_CHECKING:
    from . import AstroneerWorld


def is_location_enabled(world: AstroneerWorld, data: LocationData) -> bool:
    """Return True if a location should be included given the player's options."""
    opts = world.options
    cat = data.category

    if cat == "gateway_chamber_first":
        return opts.gateway_chambers_mode == GatewayChambersMode.option_first_per_planet
    if cat == "gateway_chamber_all":
        return opts.gateway_chambers_mode == GatewayChambersMode.option_all_chambers
    if cat in ("wanderer_probe", "mission_wanderer"):
        return bool(opts.wanderer_probes)
    if cat == "byte_milestone":
        return bool(opts.byte_milestones)
    if cat == "catalog":
        return bool(opts.catalog_checks)
    if cat == "mission_snail":
        return bool(opts.snail_missions)
    if cat == "mission_rail":
        return bool(opts.rail_missions)
    if cat == "mission_chronos":
        return bool(opts.chronos_missions)

    return True


def create_regions(world: AstroneerWorld) -> None:
    """Create the Astroneer planet/core region graph and populate enabled locations."""
    player = world.player
    multiworld = world.multiworld

    regions: Dict[str, Region] = {}

    def make_region(name: str) -> Region:
        region = Region(name, player, multiworld)
        regions[name] = region
        multiworld.regions.append(region)
        return region

    menu = make_region("Menu")
    for planet in PLANETS:
        make_region(planet)
        make_region(f"{planet} Core")
    satellite = make_region("Unidentified Satellite")

    # Populate enabled locations into their assigned regions.
    for loc_name, loc_data in LOCATION_TABLE.items():
        if not is_location_enabled(world, loc_data):
            continue
        region = regions[loc_data.region]
        region.locations.append(AstroneerLocation(player, loc_name, loc_data.code, region))

    # Add event locations for goal tracking (Cores & Gateway Network).
    for planet in PLANETS:
        core_region = regions[f"{planet} Core"]
        core_event = AstroneerLocation(player, f"{planet}: Core Activated", None, core_region)
        core_event.place_locked_item(
            AstroneerItem(f"{planet} Core Activated", ItemClassification.progression, None, player)
        )
        core_region.locations.append(core_event)

        planet_region = regions[planet]
        gate_event = AstroneerLocation(player, f"{planet}: Gateway Activated", None, planet_region)
        gate_event.place_locked_item(
            AstroneerItem(f"{planet} Gateway Activated", ItemClassification.progression, None, player)
        )
        planet_region.locations.append(gate_event)

    victory_event = AstroneerLocation(player, "Activate Unidentified Satellite", None, satellite)
    victory_event.place_locked_item(AstroneerItem("Victory", ItemClassification.progression, None, player))
    satellite.locations.append(victory_event)

    # Connect regions.
    menu.connect(regions["Sylva"], "Start on Sylva")

    for planet in PLANETS:
        if planet != "Sylva":
            regions["Sylva"].connect(regions[planet], f"Fly to {planet}")
        regions[planet].connect(regions[f"{planet} Core"], f"Descend to {planet} Core")

    regions["Sylva"].connect(satellite, "Travel to Unidentified Satellite")
