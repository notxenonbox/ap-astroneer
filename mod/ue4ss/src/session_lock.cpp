#include "session_lock.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

#include <nlohmann/json.hpp>

namespace ap_astroneer {

namespace {

constexpr int kSchemaVersion = 1;

nlohmann::json binding_to_json(const SaveBinding& b) {
    return nlohmann::json{
        {"seed_name", b.identity.seed_name},
        {"slot_name", b.identity.slot_name},
        {"team", b.identity.team},
        {"host", b.endpoint.host},
        {"port", b.endpoint.port},
        {"password", b.endpoint.password},
        {"use_tls", b.endpoint.use_tls},
        {"last_consumable_index", b.last_consumable_index},
        {"bound_at", b.bound_at},
        {"bypassed", b.bypassed},
    };
}

SaveBinding binding_from_json(const nlohmann::json& j) {
    SaveBinding b{};
    b.identity.seed_name = j.value("seed_name", std::string{});
    b.identity.slot_name = j.value("slot_name", std::string{});
    b.identity.team = j.value("team", 0);
    b.endpoint.host = j.value("host", std::string{});
    b.endpoint.port = j.value("port", static_cast<std::uint16_t>(38281));
    b.endpoint.slot_name = b.identity.slot_name;
    b.endpoint.password = j.value("password", std::string{});
    b.endpoint.use_tls = j.value("use_tls", true);
    b.last_consumable_index = j.value("last_consumable_index", static_cast<std::int64_t>(-1));
    b.bound_at = j.value("bound_at", std::string{});
    b.bypassed = j.value("bypassed", false);
    return b;
}

std::string trim(const std::string& s) {
    std::size_t start = 0;
    std::size_t end = s.size();
    while (start < end && std::isspace(static_cast<unsigned char>(s[start])) != 0) {
        ++start;
    }
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])) != 0) {
        --end;
    }
    return s.substr(start, end - start);
}

} // namespace

std::string SaveBindingStore::normalize_save_name(const std::string& raw) {
    std::string name = raw;
    // Astroneer save file names are "<DescriptiveName>$<timestamp>[.savegame]".
    const auto dollar = name.find('$');
    if (dollar != std::string::npos) {
        name = name.substr(0, dollar);
    }
    return trim(name);
}

bool SaveBindingStore::load(const std::string& path, std::string* error) {
    path_ = path;
    bindings_.clear();
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        return true;
    }
    try {
        std::ifstream in(path);
        if (!in.is_open()) {
            if (error != nullptr) {
                *error = "cannot open " + path;
            }
            return false;
        }
        nlohmann::json doc;
        in >> doc;
        if (!doc.is_object()) {
            if (error != nullptr) {
                *error = "root is not an object";
            }
            return false;
        }
        const auto saves_it = doc.find("saves");
        if (saves_it != doc.end() && saves_it->is_object()) {
            for (auto it = saves_it->begin(); it != saves_it->end(); ++it) {
                if (it.value().is_object()) {
                    bindings_[normalize_save_name(it.key())] = binding_from_json(it.value());
                }
            }
        }
        return true;
    } catch (const std::exception& ex) {
        if (error != nullptr) {
            *error = ex.what();
        }
        return false;
    }
}

bool SaveBindingStore::save(std::string* error) const {
    if (path_.empty()) {
        if (error != nullptr) {
            *error = "no path set";
        }
        return false;
    }
    try {
        nlohmann::json saves = nlohmann::json::object();
        for (const auto& [name, binding] : bindings_) {
            saves[name] = binding_to_json(binding);
        }
        nlohmann::json doc{{"schema_version", kSchemaVersion}, {"saves", std::move(saves)}};

        // Write atomically: temp file + rename, so a crash never leaves a truncated file.
        const std::string tmp_path = path_ + ".tmp";
        {
            std::ofstream out(tmp_path, std::ios::trunc);
            if (!out.is_open()) {
                if (error != nullptr) {
                    *error = "cannot write " + tmp_path;
                }
                return false;
            }
            out << doc.dump(2) << '\n';
        }
        std::error_code ec;
        std::filesystem::rename(tmp_path, path_, ec);
        if (ec) {
            if (error != nullptr) {
                *error = ec.message();
            }
            return false;
        }
        return true;
    } catch (const std::exception& ex) {
        if (error != nullptr) {
            *error = ex.what();
        }
        return false;
    }
}

const SaveBinding* SaveBindingStore::find(const std::string& save_name) const {
    const auto it = bindings_.find(normalize_save_name(save_name));
    return it != bindings_.end() ? &it->second : nullptr;
}

void SaveBindingStore::bind(const std::string& save_name, SaveBinding binding) {
    const std::string key = normalize_save_name(save_name);
    if (key.empty()) {
        return;
    }
    binding.endpoint.slot_name = binding.identity.slot_name;
    bindings_[key] = std::move(binding);
}

bool SaveBindingStore::rename(const std::string& old_name, const std::string& new_name) {
    const std::string old_key = normalize_save_name(old_name);
    const std::string new_key = normalize_save_name(new_name);
    if (old_key.empty() || new_key.empty() || old_key == new_key) {
        return false;
    }
    const auto it = bindings_.find(old_key);
    if (it == bindings_.end()) {
        return false;
    }
    SaveBinding moved = std::move(it->second);
    bindings_.erase(it);
    bindings_[new_key] = std::move(moved);
    return true;
}

bool SaveBindingStore::duplicate(const std::string& source_name, const std::string& new_name) {
    const std::string src_key = normalize_save_name(source_name);
    const std::string dst_key = normalize_save_name(new_name);
    if (src_key.empty() || dst_key.empty() || src_key == dst_key) {
        return false;
    }
    const auto it = bindings_.find(src_key);
    if (it == bindings_.end()) {
        return false;
    }
    bindings_[dst_key] = it->second;
    return true;
}

bool SaveBindingStore::erase(const std::string& save_name) {
    return bindings_.erase(normalize_save_name(save_name)) > 0;
}

bool SaveBindingStore::set_last_consumable_index(const std::string& save_name, std::int64_t index) {
    const auto it = bindings_.find(normalize_save_name(save_name));
    if (it == bindings_.end()) {
        return false;
    }
    it->second.last_consumable_index = index;
    return true;
}

const char* to_string(SaveVerdict verdict) {
    switch (verdict) {
        case SaveVerdict::Vanilla: return "Vanilla";
        case SaveVerdict::WaitForConnection: return "WaitForConnection";
        case SaveVerdict::ConnectWithBinding: return "ConnectWithBinding";
        case SaveVerdict::Reconnect: return "Reconnect";
        case SaveVerdict::Active: return "Active";
        case SaveVerdict::BindAsNew: return "BindAsNew";
        case SaveVerdict::RefusedExistingSave: return "RefusedExistingSave";
        case SaveVerdict::RefusedOtherSession: return "RefusedOtherSession";
    }
    return "Unknown";
}

bool is_refused(SaveVerdict verdict) {
    return verdict == SaveVerdict::RefusedExistingSave || verdict == SaveVerdict::RefusedOtherSession;
}

SaveVerdict evaluate_save(const SaveEvaluationInput& in) {
    if (in.binding != nullptr) {
        if (in.is_new_game) {
            // A brand-new world that reuses the name of an old (deleted) AP save:
            // the stale binding is meaningless, treat it like an unbound fresh save.
            if (in.slot_connected) {
                return SaveVerdict::BindAsNew;
            }
            return in.connecting ? SaveVerdict::WaitForConnection : SaveVerdict::Vanilla;
        }
        if (in.slot_connected) {
            if (in.connected_identity.same_session(in.binding->identity)) {
                return SaveVerdict::Active;
            }
            if (!in.connected_endpoint.same_target(in.binding->endpoint)) {
                return SaveVerdict::Reconnect;
            }
            // Same server/port/slot but a different seed: the room was regenerated.
            return SaveVerdict::RefusedOtherSession;
        }
        if (in.connecting) {
            return in.connected_endpoint.same_target(in.binding->endpoint)
                ? SaveVerdict::WaitForConnection
                : SaveVerdict::Reconnect;
        }
        return SaveVerdict::ConnectWithBinding;
    }

    if (in.slot_connected) {
        if (in.is_new_game) {
            return SaveVerdict::BindAsNew;
        }
        return in.grace_elapsed ? SaveVerdict::RefusedExistingSave : SaveVerdict::WaitForConnection;
    }
    if (in.connecting) {
        return SaveVerdict::WaitForConnection;
    }
    return SaveVerdict::Vanilla;
}

} // namespace ap_astroneer
