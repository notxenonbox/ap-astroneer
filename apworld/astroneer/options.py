from dataclasses import dataclass

from Options import (
    Choice,
    DeathLink,
    DefaultOnToggle,
    PerGameCommonOptions,
    Range,
    Toggle,
)


class Goal(Choice):
    """Victory condition for completing the Astroneer seed."""

    display_name = "Goal"
    option_unidentified_satellite = 0
    option_core_hunt = 1
    option_gateway_network = 2
    default = 0


class CoreHuntCount(Range):
    """Number of planet Gateway Engines (cores) required when Goal is set to Core Hunt."""

    display_name = "Core Hunt Count"
    range_start = 1
    range_end = 7
    default = 3


class CatalogChecks(DefaultOnToggle):
    """Include Research Catalog blueprint purchases as Archipelago checks.

    Buying a catalog entry with Bytes sends an AP check instead of unlocking
    the blueprint directly.
    """

    display_name = "Research Catalog Checks"


class SnailMissions(Toggle):
    """Include Galastropod (Snail) mission lines as Archipelago checks."""

    display_name = "Snail Missions"


class RailMissions(Toggle):
    """Include Railway Depot mission lines as Archipelago checks."""

    display_name = "Railway Missions"


class ChronosMissions(Toggle):
    """Include Chronos / late-game trailhead missions as Archipelago checks."""

    display_name = "Chronos Missions"


class GatewayChambersMode(Choice):
    """Controls which Gateway Chambers generate Archipelago checks.

    - first_per_planet: 1 check per planet (7 total) upon activating any Gateway Chamber on that planet.
    - all_chambers: Every Gateway Chamber across all 7 planets is a check (34 total).
    """

    display_name = "Gateway Chambers Mode"
    option_first_per_planet = 0
    option_all_chambers = 1
    default = 0


class WandererProbes(Toggle):
    """Include scanning each planet's Historical Wanderer Probe as Archipelago checks."""

    display_name = "Wanderer Probes"


class ByteMilestones(Toggle):
    """Include cumulative Byte milestone thresholds as Archipelago checks.

    Especially useful when Research Catalog Checks are disabled.
    """

    display_name = "Byte Milestones"


class BlueprintGrouping(Choice):
    """Controls how blueprint unlocks are distributed in the item pool.

    - individual: Each tech blueprint is its own Archipelago item.
    - grouped: Related blueprints are bundled into themed tech packs.
    """

    display_name = "Blueprint Grouping"
    option_individual = 0
    option_grouped = 1
    default = 0


@dataclass
class AstroneerOptions(PerGameCommonOptions):
    goal: Goal
    core_hunt_count: CoreHuntCount
    catalog_checks: CatalogChecks
    snail_missions: SnailMissions
    rail_missions: RailMissions
    chronos_missions: ChronosMissions
    gateway_chambers_mode: GatewayChambersMode
    wanderer_probes: WandererProbes
    byte_milestones: ByteMilestones
    blueprint_grouping: BlueprintGrouping
    death_link: DeathLink
