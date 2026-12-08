#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ap_astroneer {

struct PlanetEntry {
    std::string name;
    std::string planet_enum;
    std::string asset_path;
    int gateway_chambers = 0;
    int core_drill_tier = 1;
    std::string probe_name;
    std::string probe_asset;
};

struct ItemEntry {
    std::int64_t id = 0;
    std::string name;
    std::string classification; // "progression", "useful", "filler", "trap"
    std::string category;       // "printer", "bytes", "care_package", "trap", etc.
    int count = 1;
    std::string group;
    std::string grouping_mode;  // "both", "individual", "grouped"
    std::vector<std::string> asset_paths;
    std::int64_t byte_amount = 0;       // non-zero when category == "bytes"
    int care_package_quantity = 0;      // legacy single-item care packages
    std::vector<int> care_package_counts;  // per asset_paths entry (mission Care Packages)
    std::string trap_effect;            // non-empty when category == "trap"
};

struct LocationEntry {
    std::int64_t id = 0;
    std::string name;
    std::string region;
    std::string category; // "planet_landing", "gateway_chamber_first", "gateway_chamber_all",
                          // "gateway_engine", "wanderer_probe", "byte_milestone", "catalog",
                          // "mission_core", "mission_wanderer", "mission_snail",
                          // "mission_rail", "mission_chronos"
    std::string astroneer_key; // matches manifest "game_id"

    // Optional parsed metadata from "extra"
    std::string planet;
    std::string planet_enum;
    int chamber_index = 0;
    std::int64_t byte_threshold = 0;
};

struct ByteMilestone {
    std::int64_t threshold = 0;
    std::int64_t location_id = 0;
};

class IdManifest {
public:
    IdManifest() = default;

    bool load_from_file(const std::string& file_path, std::string* error_out = nullptr);
    bool load_from_json(const std::string& json_text, std::string* error_out = nullptr);
    void clear();

    bool is_loaded() const { return loaded_; }
    std::size_t item_count() const { return items_by_id_.size(); }
    std::size_t location_count() const { return locations_by_id_.size(); }

    std::int64_t base_item_id() const { return base_item_id_; }
    std::int64_t base_location_id() const { return base_location_id_; }

    // Item lookups
    const ItemEntry* find_item(std::int64_t item_id) const;
    const ItemEntry* find_item_by_name(const std::string& name) const;

    // Bidirectional location lookups
    const LocationEntry* find_location(std::int64_t location_id) const;
    const LocationEntry* find_location_by_key(const std::string& astroneer_key) const;
    std::optional<std::int64_t> location_id_for_key(const std::string& astroneer_key) const;

    // Typed Astroneer-key helpers
    std::optional<std::int64_t> location_id_for_mission(const std::string& mission_id) const;
    std::optional<std::int64_t> location_id_for_catalog_asset(const std::string& item_type_asset) const;
    std::optional<std::int64_t> location_id_for_planet_landing(const std::string& planet_enum) const;
    std::optional<std::int64_t> location_id_for_probe_asset(const std::string& probe_asset) const;
    std::optional<std::int64_t> location_id_for_gateway_first(const std::string& planet_enum) const;
    std::optional<std::int64_t> location_id_for_gateway_chamber(const std::string& planet_enum,
                                                                int chamber_index) const;
    std::optional<std::int64_t> location_id_for_gateway_core(const std::string& planet_enum) const;
    std::optional<std::int64_t> location_id_for_byte_threshold(std::int64_t threshold) const;

    const std::vector<ByteMilestone>& byte_milestones() const { return byte_milestones_; }
    const std::unordered_set<std::string>& starter_known_assets() const { return starter_known_assets_; }
    // Missions whose vanilla rewards the client must not touch (Planetfall, quest-item missions).
    bool keeps_vanilla_rewards(const std::string& mission_id) const {
        return vanilla_reward_missions_.count(mission_id) != 0;
    }
    const std::vector<PlanetEntry>& planets() const { return planets_; }
    const std::unordered_map<std::int64_t, LocationEntry>& locations() const { return locations_by_id_; }
    const PlanetEntry* find_planet_by_enum(const std::string& planet_enum) const;

private:
    bool loaded_ = false;
    std::int64_t base_item_id_ = 361420000;
    std::int64_t base_location_id_ = 361420000;

    std::unordered_set<std::string> starter_known_assets_;
    std::unordered_set<std::string> vanilla_reward_missions_;
    std::vector<PlanetEntry> planets_;
    std::unordered_map<std::string, std::size_t> planet_index_by_enum_;

    std::unordered_map<std::int64_t, ItemEntry> items_by_id_;
    std::unordered_map<std::string, std::int64_t> item_id_by_name_;

    std::unordered_map<std::int64_t, LocationEntry> locations_by_id_;
    std::unordered_map<std::string, std::int64_t> location_id_by_key_;
    std::vector<ByteMilestone> byte_milestones_;
};

} // namespace ap_astroneer
