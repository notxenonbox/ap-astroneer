#include "id_manifest.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace ap_astroneer {

namespace {

using json = nlohmann::json;

void set_error(std::string* error_out, const std::string& message) {
    if (error_out != nullptr) {
        *error_out = message;
    }
}

} // namespace

void IdManifest::clear() {
    loaded_ = false;
    base_item_id_ = 361420000;
    base_location_id_ = 361420000;
    starter_known_assets_.clear();
    vanilla_reward_missions_.clear();
    planets_.clear();
    planet_index_by_enum_.clear();
    items_by_id_.clear();
    item_id_by_name_.clear();
    locations_by_id_.clear();
    location_id_by_key_.clear();
    byte_milestones_.clear();
}

bool IdManifest::load_from_file(const std::string& file_path, std::string* error_out) {
    std::ifstream ifs(file_path, std::ios::binary);
    if (!ifs.is_open()) {
        set_error(error_out, "Failed to open manifest file: " + file_path);
        return false;
    }

    std::ostringstream oss;
    oss << ifs.rdbuf();
    return load_from_json(oss.str(), error_out);
}

bool IdManifest::load_from_json(const std::string& json_text, std::string* error_out) {
    clear();

    json root;
    try {
        root = json::parse(json_text);
    } catch (const std::exception& ex) {
        set_error(error_out, std::string("Manifest JSON parse error: ") + ex.what());
        return false;
    }

    if (!root.is_object()) {
        set_error(error_out, "Manifest root must be a JSON object");
        return false;
    }

    base_item_id_ = root.value("base_item_id", std::int64_t{361420000});
    base_location_id_ = root.value("base_location_id", std::int64_t{361420000});

    if (auto it = root.find("starter_known_assets"); it != root.end() && it->is_array()) {
        for (const auto& entry : *it) {
            if (entry.is_string()) {
                starter_known_assets_.insert(entry.get<std::string>());
            }
        }
    }

    if (auto it = root.find("vanilla_reward_missions"); it != root.end() && it->is_array()) {
        for (const auto& entry : *it) {
            if (entry.is_string()) {
                vanilla_reward_missions_.insert(entry.get<std::string>());
            }
        }
    }

    if (auto it = root.find("planets"); it != root.end() && it->is_array()) {
        planets_.reserve(it->size());
        for (const auto& p : *it) {
            if (!p.is_object()) {
                continue;
            }
            PlanetEntry entry{};
            entry.name = p.value("name", std::string{});
            entry.planet_enum = p.value("planet_enum", std::string{});
            entry.asset_path = p.value("asset_path", std::string{});
            entry.gateway_chambers = p.value("gateway_chambers", 0);
            entry.core_drill_tier = p.value("core_drill_tier", 1);
            entry.probe_name = p.value("probe_name", std::string{});
            entry.probe_asset = p.value("probe_asset", std::string{});

            const std::size_t idx = planets_.size();
            if (!entry.planet_enum.empty()) {
                planet_index_by_enum_[entry.planet_enum] = idx;
            }
            planets_.push_back(std::move(entry));
        }
    }

    if (auto it = root.find("items"); it != root.end() && it->is_array()) {
        items_by_id_.reserve(it->size());
        item_id_by_name_.reserve(it->size());
        for (const auto& item_json : *it) {
            if (!item_json.is_object()) {
                continue;
            }
            ItemEntry entry{};
            entry.id = item_json.value("id", std::int64_t{0});
            entry.name = item_json.value("name", std::string{});
            entry.classification = item_json.value("classification", std::string{});
            entry.category = item_json.value("category", std::string{});
            entry.count = item_json.value("count", 1);
            entry.group = item_json.value("group", std::string{});
            entry.grouping_mode = item_json.value("grouping_mode", std::string{});

            if (auto assets_it = item_json.find("game_assets");
                assets_it != item_json.end() && assets_it->is_array()) {
                entry.asset_paths.reserve(assets_it->size());
                for (const auto& asset : *assets_it) {
                    if (asset.is_string()) {
                        entry.asset_paths.push_back(asset.get<std::string>());
                    }
                }
            }

            if (auto payload_it = item_json.find("payload_value");
                payload_it != item_json.end() && !payload_it->is_null()) {
                if (entry.category == "bytes" && payload_it->is_number_integer()) {
                    entry.byte_amount = payload_it->get<std::int64_t>();
                } else if (entry.category == "care_package" && payload_it->is_number_integer()) {
                    entry.care_package_quantity = payload_it->get<int>();
                } else if (entry.category == "care_package" && payload_it->is_array()) {
                    for (const auto& c : *payload_it) {
                        entry.care_package_counts.push_back(c.is_number_integer() ? c.get<int>() : 1);
                    }
                } else if (entry.category == "trap" && payload_it->is_string()) {
                    entry.trap_effect = payload_it->get<std::string>();
                }
            }

            if (entry.id != 0) {
                if (!entry.name.empty()) {
                    item_id_by_name_[entry.name] = entry.id;
                }
                items_by_id_.emplace(entry.id, std::move(entry));
            }
        }
    }

    if (auto it = root.find("locations"); it != root.end() && it->is_array()) {
        locations_by_id_.reserve(it->size());
        location_id_by_key_.reserve(it->size());
        for (const auto& loc_json : *it) {
            if (!loc_json.is_object()) {
                continue;
            }
            LocationEntry entry{};
            entry.id = loc_json.value("id", std::int64_t{0});
            entry.name = loc_json.value("name", std::string{});
            entry.region = loc_json.value("region", std::string{});
            entry.category = loc_json.value("category", std::string{});
            entry.astroneer_key = loc_json.value("game_id", std::string{});

            if (auto extra_it = loc_json.find("extra");
                extra_it != loc_json.end() && extra_it->is_object()) {
                entry.planet = extra_it->value("planet", std::string{});
                entry.planet_enum = extra_it->value("planet_enum", std::string{});
                entry.chamber_index = extra_it->value("chamber_index", 0);
                entry.byte_threshold = extra_it->value("byte_threshold", std::int64_t{0});
            }

            if (entry.id != 0) {
                if (!entry.astroneer_key.empty()) {
                    location_id_by_key_[entry.astroneer_key] = entry.id;
                }
                if (entry.category == "byte_milestone" && entry.byte_threshold > 0) {
                    byte_milestones_.push_back(ByteMilestone{entry.byte_threshold, entry.id});
                }
                locations_by_id_.emplace(entry.id, std::move(entry));
            }
        }
    }

    std::sort(byte_milestones_.begin(), byte_milestones_.end(),
              [](const ByteMilestone& a, const ByteMilestone& b) {
                  return a.threshold < b.threshold;
              });

    loaded_ = !items_by_id_.empty() && !locations_by_id_.empty();
    if (!loaded_) {
        set_error(error_out, "Manifest contained no items or locations");
    }
    return loaded_;
}

const ItemEntry* IdManifest::find_item(std::int64_t item_id) const {
    auto it = items_by_id_.find(item_id);
    return it != items_by_id_.end() ? &it->second : nullptr;
}

const ItemEntry* IdManifest::find_item_by_name(const std::string& name) const {
    auto id_it = item_id_by_name_.find(name);
    if (id_it == item_id_by_name_.end()) {
        return nullptr;
    }
    return find_item(id_it->second);
}

const LocationEntry* IdManifest::find_location(std::int64_t location_id) const {
    auto it = locations_by_id_.find(location_id);
    return it != locations_by_id_.end() ? &it->second : nullptr;
}

const LocationEntry* IdManifest::find_location_by_key(const std::string& astroneer_key) const {
    auto id_it = location_id_by_key_.find(astroneer_key);
    if (id_it == location_id_by_key_.end()) {
        return nullptr;
    }
    return find_location(id_it->second);
}

std::optional<std::int64_t> IdManifest::location_id_for_key(const std::string& astroneer_key) const {
    auto it = location_id_by_key_.find(astroneer_key);
    if (it == location_id_by_key_.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::optional<std::int64_t> IdManifest::location_id_for_mission(const std::string& mission_id) const {
    return location_id_for_key(mission_id);
}

std::optional<std::int64_t> IdManifest::location_id_for_catalog_asset(const std::string& item_type_asset) const {
    return location_id_for_key(item_type_asset);
}

std::optional<std::int64_t> IdManifest::location_id_for_planet_landing(const std::string& planet_enum) const {
    return location_id_for_key(planet_enum);
}

std::optional<std::int64_t> IdManifest::location_id_for_probe_asset(const std::string& probe_asset) const {
    return location_id_for_key(probe_asset);
}

std::optional<std::int64_t> IdManifest::location_id_for_gateway_first(const std::string& planet_enum) const {
    return location_id_for_key(planet_enum + ":chamber_first");
}

std::optional<std::int64_t> IdManifest::location_id_for_gateway_chamber(const std::string& planet_enum,
                                                                        int chamber_index) const {
    return location_id_for_key(planet_enum + ":chamber_" + std::to_string(chamber_index));
}

std::optional<std::int64_t> IdManifest::location_id_for_gateway_core(const std::string& planet_enum) const {
    return location_id_for_key(planet_enum + ":core");
}

std::optional<std::int64_t> IdManifest::location_id_for_byte_threshold(std::int64_t threshold) const {
    return location_id_for_key("bytes:" + std::to_string(threshold));
}

const PlanetEntry* IdManifest::find_planet_by_enum(const std::string& planet_enum) const {
    auto it = planet_index_by_enum_.find(planet_enum);
    if (it == planet_index_by_enum_.end() || it->second >= planets_.size()) {
        return nullptr;
    }
    return &planets_[it->second];
}

} // namespace ap_astroneer
