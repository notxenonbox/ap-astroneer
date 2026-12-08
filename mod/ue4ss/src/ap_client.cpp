#include "ap_client.hpp"
#include "ws_transport.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <random>
#include <sstream>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace ap_astroneer {

namespace {

using json = nlohmann::json;

// Generation of the network thread running on this thread (0 = not a network thread).
thread_local std::uint64_t t_worker_generation = 0;

struct ParsedEndpoint {
    std::string host;
    std::uint16_t port = 38281;
    std::string path = "/";
    bool explicit_scheme = false;
    bool use_tls = true;
};

ParsedEndpoint parse_endpoint(const ConnectionConfig& cfg) {
    ParsedEndpoint ep{};
    ep.port = cfg.port == 0 ? static_cast<std::uint16_t>(38281) : cfg.port;
    ep.use_tls = cfg.use_tls;

    std::string raw = cfg.host;
    if (raw.rfind("wss://", 0) == 0) {
        ep.explicit_scheme = true;
        ep.use_tls = true;
        raw.erase(0, 6);
    } else if (raw.rfind("ws://", 0) == 0) {
        ep.explicit_scheme = true;
        ep.use_tls = false;
        raw.erase(0, 5);
    }

    const std::size_t slash_pos = raw.find('/');
    std::string authority = raw;
    if (slash_pos != std::string::npos) {
        authority = raw.substr(0, slash_pos);
        ep.path = raw.substr(slash_pos);
        if (ep.path.empty()) {
            ep.path = "/";
        }
    }

    // Handle optional :port inside authority (supports IPv6 [addr]:port too)
    if (!authority.empty() && authority.front() == '[') {
        const std::size_t close_bracket = authority.find(']');
        if (close_bracket != std::string::npos) {
            ep.host = authority.substr(1, close_bracket - 1);
            if (close_bracket + 1 < authority.size() && authority[close_bracket + 1] == ':') {
                const std::string port_str = authority.substr(close_bracket + 2);
                try {
                    const int parsed = std::stoi(port_str);
                    if (parsed > 0 && parsed <= 65535) {
                        ep.port = static_cast<std::uint16_t>(parsed);
                    }
                } catch (...) {
                }
            }
        } else {
            ep.host = authority;
        }
    } else {
        const std::size_t colon_pos = authority.rfind(':');
        if (colon_pos != std::string::npos) {
            ep.host = authority.substr(0, colon_pos);
            const std::string port_str = authority.substr(colon_pos + 1);
            try {
                const int parsed = std::stoi(port_str);
                if (parsed > 0 && parsed <= 65535) {
                    ep.port = static_cast<std::uint16_t>(parsed);
                }
            } catch (...) {
            }
        } else {
            ep.host = authority;
        }
    }

    return ep;
}

std::string generate_uuid_v4() {
    static constexpr char kHex[] = "0123456789abcdef";
    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::uniform_int_distribution<std::uint32_t> dist(0, 15);

    std::string out(36, '0');
    for (std::size_t i = 0; i < 36; ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            out[i] = '-';
        } else if (i == 14) {
            out[i] = '4';
        } else if (i == 19) {
            out[i] = kHex[(dist(gen) & 0x3u) | 0x8u];
        } else {
            out[i] = kHex[dist(gen)];
        }
    }
    return out;
}

void append_unique_tag(std::vector<std::string>& tags, const std::string& tag) {
    if (tag.empty()) {
        return;
    }
    if (std::find(tags.begin(), tags.end(), tag) == tags.end()) {
        tags.push_back(tag);
    }
}



} // namespace

bool load_connection_config_file(const std::string& file_path,
                                 ConnectionConfig& out_config,
                                 std::string* error_out) {
    std::ifstream ifs(file_path, std::ios::binary);
    if (!ifs.is_open()) {
        if (error_out != nullptr) {
            *error_out = "Config file not found: " + file_path;
        }
        return false;
    }

    std::ostringstream oss;
    oss << ifs.rdbuf();

    json root;
    try {
        root = json::parse(oss.str());
    } catch (const std::exception& ex) {
        if (error_out != nullptr) {
            *error_out = std::string("Failed to parse ap_config.json: ") + ex.what();
        }
        return false;
    }

    if (!root.is_object()) {
        if (error_out != nullptr) {
            *error_out = "ap_config.json root must be a JSON object";
        }
        return false;
    }

    ConnectionConfig cfg = out_config;
    if (auto it = root.find("host"); it != root.end() && it->is_string()) {
        cfg.host = it->get<std::string>();
    }
    if (auto it = root.find("port"); it != root.end() && it->is_number_integer()) {
        const int port_val = it->get<int>();
        if (port_val > 0 && port_val <= 65535) {
            cfg.port = static_cast<std::uint16_t>(port_val);
        }
    }
    if (auto it = root.find("slot"); it != root.end() && it->is_string()) {
        cfg.slot_name = it->get<std::string>();
    } else if (auto it2 = root.find("slot_name"); it2 != root.end() && it2->is_string()) {
        cfg.slot_name = it2->get<std::string>();
    }
    if (auto it = root.find("password"); it != root.end() && it->is_string()) {
        cfg.password = it->get<std::string>();
    }
    if (auto it = root.find("auto_connect"); it != root.end() && it->is_boolean()) {
        cfg.auto_connect = it->get<bool>();
    }
    if (auto it = root.find("use_tls"); it != root.end() && it->is_boolean()) {
        cfg.use_tls = it->get<bool>();
    }
    if (auto it = root.find("death_link"); it != root.end() && it->is_boolean()) {
        cfg.death_link = it->get<bool>();
    }
    if (auto it = root.find("uuid"); it != root.end() && it->is_string()) {
        cfg.uuid = it->get<std::string>();
    }

    out_config = std::move(cfg);
    return true;
}

ApClient::ApClient() = default;

ApClient::~ApClient() {
    disconnect();
}

void ApClient::set_callbacks(ApClientCallbacks callbacks) {
    std::lock_guard<std::mutex> lock(mutex_);
    callbacks_ = std::move(callbacks);
}

bool ApClient::connect(const ConnectionConfig& config) {
    if (config.host.empty() || config.slot_name.empty()) {
        std::lock_guard<std::mutex> lock(mutex_);
        state_ = ConnectionState::Error;
        last_error_ = "Host and slot name are required";
        return false;
    }

    // Ensure any previous connection/worker is cleanly torn down first.
    disconnect();

    ConnectionConfig normalized = config;
    if (normalized.uuid.empty()) {
        normalized.uuid = generate_uuid_v4();
    }
    if (normalized.game_name.empty()) {
        normalized.game_name = "Astroneer";
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        config_ = normalized;
        slot_data_ = SlotData{};
        last_error_.clear();
        seed_name_.clear();
        checked_locations_.clear();
        missing_locations_.clear();
        pending_location_checks_.clear();
        player_names_.clear();
        // Link tags come from the seed's slot_data (sent with Connected), not from ap_config.json:
        // the client connects without them and adds them via ConnectUpdate once slot_data arrives.
        active_tags_.clear();
        next_item_index_ = 0;
        state_ = ConnectionState::Connecting;
    }

    stop_requested_.store(false);
    worker_thread_ = std::thread(&ApClient::worker_loop, this, std::move(normalized), generation_.load());
    return true;
}

void ApClient::disconnect() {
    const bool was_active = [this]() {
        std::lock_guard<std::mutex> lock(mutex_);
        return state_ != ConnectionState::Disconnected || worker_thread_.joinable();
    }();

    generation_.fetch_add(1);
    stop_requested_.store(true);
    close_handles();

    // Never join here: this runs on the game thread, and a blocking WinHTTP handshake/receive can take
    // tens of seconds (or never return under Wine). The stale thread exits on its own and, thanks to
    // the generation check, can no longer touch client state, events or handles.
    if (worker_thread_.joinable()) {
        worker_thread_.detach();
    }

    bool should_notify = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != ConnectionState::Disconnected) {
            state_ = ConnectionState::Disconnected;
            should_notify = was_active;
        }
    }

    if (should_notify) {
        PendingEvent ev{};
        ev.type = PendingEvent::Type::Disconnected;
        ev.text = "Client disconnected";
        enqueue_event(std::move(ev));
    }
}

void ApClient::poll() {
    std::vector<PendingEvent> events;
    {
        std::lock_guard<std::mutex> lock(event_mutex_);
        if (pending_events_.empty()) {
            return;
        }
        events.swap(pending_events_);
    }

    ApClientCallbacks cb_copy;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        cb_copy = callbacks_;
    }

    for (const auto& ev : events) {
        switch (ev.type) {
            case PendingEvent::Type::SlotConnected:
                if (cb_copy.on_slot_connected) {
                    cb_copy.on_slot_connected(ev.slot_data);
                }
                break;
            case PendingEvent::Type::Disconnected:
                if (cb_copy.on_disconnected) {
                    cb_copy.on_disconnected(ev.text);
                }
                break;
            case PendingEvent::Type::ItemReceived:
                if (cb_copy.on_item_received) {
                    cb_copy.on_item_received(ev.item);
                }
                break;
            case PendingEvent::Type::LocationInfo:
                if (cb_copy.on_location_info) {
                    cb_copy.on_location_info(ev.location_info);
                }
                break;
            case PendingEvent::Type::Bounce:
                if (cb_copy.on_bounce) {
                    cb_copy.on_bounce(ev.bounce);
                }
                break;
            case PendingEvent::Type::DataStorageUpdated:
                if (cb_copy.on_data_storage_updated) {
                    cb_copy.on_data_storage_updated(ev.key, ev.text);
                }
                break;
            case PendingEvent::Type::PrintJson:
                if (cb_copy.on_print_json) {
                    cb_copy.on_print_json(ev.text);
                }
                break;
        }
    }
}

ConnectionState ApClient::state() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

SlotData ApClient::slot_data() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return slot_data_;
}

std::string ApClient::seed_name() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return seed_name_;
}

ConnectionConfig ApClient::current_config() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return config_;
}

std::string ApClient::last_error() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_error_;
}

bool ApClient::has_location(std::int64_t location_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return checked_locations_.count(location_id) != 0 || missing_locations_.count(location_id) != 0;
}

bool ApClient::is_location_checked(std::int64_t location_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return checked_locations_.find(location_id) != checked_locations_.end();
}

std::unordered_set<std::int64_t> ApClient::missing_locations() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return missing_locations_;
}

std::string ApClient::player_name(int player_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = player_names_.find(player_id);
    if (it != player_names_.end() && !it->second.empty()) {
        return it->second;
    }
    return "Player #" + std::to_string(player_id);
}

bool ApClient::send_location_check(std::int64_t location_id) {
    return send_location_checks({location_id});
}

bool ApClient::send_location_checks(const std::vector<std::int64_t>& location_ids) {
    if (location_ids.empty()) {
        return false;
    }

    std::vector<std::int64_t> newly_checked;
    bool is_slot_connected = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        newly_checked.reserve(location_ids.size());
        for (std::int64_t id : location_ids) {
            if (checked_locations_.insert(id).second) {
                missing_locations_.erase(id);
                newly_checked.push_back(id);
            }
        }
        if (newly_checked.empty()) {
            return true;
        }
        is_slot_connected = (state_ == ConnectionState::SlotConnected);
        if (!is_slot_connected) {
            pending_location_checks_.insert(
                pending_location_checks_.end(), newly_checked.begin(), newly_checked.end());
            return false;
        }
    }

    const json packet = json::array({
        {
            {"cmd", "LocationChecks"},
            {"locations", newly_checked},
        }
    });
    return send_raw_text(packet.dump());
}

bool ApClient::send_location_scouts(const std::vector<std::int64_t>& location_ids, int create_as_hint) {
    if (location_ids.empty()) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != ConnectionState::SlotConnected) {
            return false;
        }
    }

    const json packet = json::array({
        {
            {"cmd", "LocationScouts"},
            {"locations", location_ids},
            {"create_as_hint", create_as_hint},
        }
    });
    return send_raw_text(packet.dump());
}

bool ApClient::send_goal_complete() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != ConnectionState::SlotConnected) {
            return false;
        }
    }

    const json packet = json::array({
        {
            {"cmd", "StatusUpdate"},
            {"status", 30}, // ClientStatus.CLIENT_GOAL
        }
    });
    return send_raw_text(packet.dump());
}

bool ApClient::send_bounce(const std::vector<std::string>& tags, const std::string& data_json) {
    if (tags.empty() || data_json.empty()) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != ConnectionState::SlotConnected) {
            return false;
        }
    }

    json parsed_data;
    try {
        parsed_data = json::parse(data_json);
    } catch (...) {
        return false;
    }

    const json packet = json::array({
        {
            {"cmd", "Bounce"},
            {"tags", tags},
            {"data", std::move(parsed_data)},
        }
    });
    return send_raw_text(packet.dump());
}

bool ApClient::data_storage_add(const std::string& key, double delta, double default_value) {
    if (key.empty()) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != ConnectionState::SlotConnected) {
            return false;
        }
    }

    // Atomic add, clamped to >= 0.
    const json packet = json::array({
        {
            {"cmd", "Set"},
            {"key", key},
            {"default", default_value},
            {"want_reply", true},
            {"operations", json::array({
                {{"operation", "add"}, {"value", delta}},
                {{"operation", "max"}, {"value", 0}},
            })},
        }
    });
    return send_raw_text(packet.dump());
}

bool ApClient::data_storage_get(const std::string& key) {
    if (key.empty()) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != ConnectionState::SlotConnected) {
            return false;
        }
    }

    const json packet = json::array({
        {
            {"cmd", "Get"},
            {"keys", json::array({key})},
        }
    });
    return send_raw_text(packet.dump());
}

bool ApClient::data_storage_set_notify(const std::vector<std::string>& keys) {
    if (keys.empty()) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != ConnectionState::SlotConnected) {
            return false;
        }
    }

    const json packet = json::array({
        {
            {"cmd", "SetNotify"},
            {"keys", keys},
        }
    });
    return send_raw_text(packet.dump());
}

bool ApClient::update_tags(const std::vector<std::string>& tags) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        active_tags_ = tags;
        if (state_ != ConnectionState::SlotConnected) {
            return false;
        }
    }

    const json packet = json::array({
        {
            {"cmd", "ConnectUpdate"},
            {"tags", tags},
        }
    });
    return send_raw_text(packet.dump());
}

void ApClient::enqueue_event(PendingEvent event) {
    if (t_worker_generation != 0 && t_worker_generation != generation_.load()) {
        return;  // event from a stale network thread
    }
    std::lock_guard<std::mutex> lock(event_mutex_);
    pending_events_.push_back(std::move(event));
}

void ApClient::close_handles() {
    // The network thread owns the socket; dropping our reference just stops further sends.
    std::lock_guard<std::mutex> lock(send_mutex_);
    current_conn_.reset();
}

bool ApClient::send_raw_text(const std::string& utf8_text) {
    std::lock_guard<std::mutex> lock(send_mutex_);
    if (!current_conn_) {
        return false;
    }
    current_conn_->queue_text(utf8_text);  // sent by the network thread within ~50 ms
    return true;
}

std::vector<std::string> ApClient::build_tags_locked() const {
    std::vector<std::string> tags;
    for (const auto& t : active_tags_) {
        if (t != "DeathLink") {
            append_unique_tag(tags, t);
        }
    }
    if (slot_data_.death_link) {
        append_unique_tag(tags, "DeathLink");
    }
    return tags;
}

void ApClient::send_connect_packet() {
    ConnectionConfig cfg;
    std::vector<std::string> tags;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        cfg = config_;
        tags = build_tags_locked();
        active_tags_ = tags;
    }

    const json packet = json::array({
        {
            {"cmd", "Connect"},
            {"password", cfg.password},
            {"game", cfg.game_name},
            {"name", cfg.slot_name},
            {"uuid", cfg.uuid},
            {"version", {
                {"major", 0},
                {"minor", 5},
                {"build", 1},
                {"class", "Version"},
            }},
            {"items_handling", 7},
            {"tags", tags},
            {"slot_data", true},
        }
    });

    send_raw_text(packet.dump());
}

void ApClient::handle_incoming_message(const std::string& utf8_message) {
    if (t_worker_generation != 0 && t_worker_generation != generation_.load()) {
        return;
    }
    json packets;
    try {
        packets = json::parse(utf8_message);
    } catch (...) {
        return;
    }

    if (!packets.is_array()) {
        return;
    }

    for (const auto& pkt : packets) {
        if (!pkt.is_object()) {
            continue;
        }
        const std::string cmd = pkt.value("cmd", std::string{});
        if (cmd == "RoomInfo") {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                seed_name_ = pkt.value("seed_name", std::string{});
                if (state_ == ConnectionState::Connecting) {
                    state_ = ConnectionState::Connected;
                }
            }
            send_connect_packet();
        } else if (cmd == "Connected") {
            SlotData parsed_slot{};
            std::vector<std::int64_t> queued_checks;
            bool should_update_tags = false;
            std::vector<std::string> updated_tags;

            {
                std::lock_guard<std::mutex> lock(mutex_);
                parsed_slot = slot_data_;
                parsed_slot.slot = pkt.value("slot", 0);
                parsed_slot.team = pkt.value("team", 0);

                // ap_config.json link flags are only a fallback for slot_data without these keys.
                parsed_slot.death_link = config_.death_link;

                if (auto sd_it = pkt.find("slot_data"); sd_it != pkt.end() && sd_it->is_object()) {
                    const auto& sd = *sd_it;
                    const int goal_int = sd.value("goal", 0);
                    if (goal_int >= 0 && goal_int <= 2) {
                        parsed_slot.goal_type = static_cast<GoalType>(goal_int);
                    }
                    parsed_slot.required_cores = sd.value("core_hunt_count", parsed_slot.required_cores);
                    parsed_slot.catalog_checks_enabled = sd.value("catalog_checks", parsed_slot.catalog_checks_enabled);
                    parsed_slot.snail_missions_enabled = sd.value("snail_missions", parsed_slot.snail_missions_enabled);
                    parsed_slot.rail_missions_enabled = sd.value("rail_missions", parsed_slot.rail_missions_enabled);
                    parsed_slot.chronos_missions_enabled = sd.value("chronos_missions", parsed_slot.chronos_missions_enabled);
                    parsed_slot.all_gateways_enabled = (sd.value("gateway_chambers_mode", 0) == 1);
                    parsed_slot.probes_enabled = sd.value("wanderer_probes", parsed_slot.probes_enabled);
                    parsed_slot.byte_milestones_enabled = sd.value("byte_milestones", parsed_slot.byte_milestones_enabled);

                    if (auto dl = sd.find("death_link"); dl != sd.end() && dl->is_boolean()) {
                        parsed_slot.death_link = dl->get<bool>();  // the seed decides
                    }
                }

                if (auto players_it = pkt.find("players"); players_it != pkt.end() && players_it->is_array()) {
                    player_names_.clear();
                    for (const auto& p : *players_it) {
                        if (!p.is_object()) {
                            continue;
                        }
                        const int p_slot = p.value("slot", 0);
                        std::string p_name = p.value("alias", std::string{});
                        if (p_name.empty()) {
                            p_name = p.value("name", std::string{});
                        }
                        if (p_slot > 0 && !p_name.empty()) {
                            player_names_[p_slot] = std::move(p_name);
                        }
                    }
                }

                if (auto checked_it = pkt.find("checked_locations");
                    checked_it != pkt.end() && checked_it->is_array()) {
                    for (const auto& id : *checked_it) {
                        if (id.is_number_integer()) {
                            checked_locations_.insert(id.get<std::int64_t>());
                        }
                    }
                }

                missing_locations_.clear();
                if (auto missing_it = pkt.find("missing_locations");
                    missing_it != pkt.end() && missing_it->is_array()) {
                    for (const auto& id : *missing_it) {
                        if (id.is_number_integer()) {
                            const auto loc_id = id.get<std::int64_t>();
                            if (checked_locations_.find(loc_id) == checked_locations_.end()) {
                                missing_locations_.insert(loc_id);
                            }
                        }
                    }
                }

                slot_data_ = parsed_slot;
                state_ = ConnectionState::SlotConnected;

                updated_tags = build_tags_locked();
                if (updated_tags != active_tags_) {
                    active_tags_ = updated_tags;
                    should_update_tags = true;
                }

                queued_checks.swap(pending_location_checks_);
            }

            if (should_update_tags) {
                const json tag_pkt = json::array({
                    {{"cmd", "ConnectUpdate"}, {"tags", updated_tags}}
                });
                send_raw_text(tag_pkt.dump());
            }

            if (!queued_checks.empty()) {
                const json chk_pkt = json::array({
                    {{"cmd", "LocationChecks"}, {"locations", queued_checks}}
                });
                send_raw_text(chk_pkt.dump());
            }

            PendingEvent ev{};
            ev.type = PendingEvent::Type::SlotConnected;
            ev.slot_data = parsed_slot;
            enqueue_event(std::move(ev));
        } else if (cmd == "ConnectionRefused") {
            std::ostringstream oss;
            oss << "Connection refused";
            if (auto errs = pkt.find("errors"); errs != pkt.end() && errs->is_array() && !errs->empty()) {
                oss << ": ";
                bool first = true;
                for (const auto& e : *errs) {
                    if (!first) {
                        oss << ", ";
                    }
                    first = false;
                    oss << (e.is_string() ? e.get<std::string>() : e.dump());
                }
            }
            const std::string reason = oss.str();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                state_ = ConnectionState::Error;
                last_error_ = reason;
            }
            PendingEvent ev{};
            ev.type = PendingEvent::Type::Disconnected;
            ev.text = reason;
            enqueue_event(std::move(ev));
        } else if (cmd == "ReceivedItems") {
            const std::size_t base_index = pkt.value("index", std::size_t{0});
            auto items_it = pkt.find("items");
            if (items_it == pkt.end() || !items_it->is_array()) {
                continue;
            }

            std::vector<ReceivedItem> to_dispatch;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                for (std::size_t i = 0; i < items_it->size(); ++i) {
                    const std::size_t abs_index = base_index + i;
                    if (abs_index < next_item_index_) {
                        continue;
                    }
                    const auto& item_obj = (*items_it)[i];
                    if (!item_obj.is_object()) {
                        continue;
                    }
                    ReceivedItem item{};
                    item.item_id = item_obj.value("item", std::int64_t{0});
                    item.location_id = item_obj.value("location", std::int64_t{0});
                    item.player_id = item_obj.value("player", 0);
                    item.flags = item_obj.value("flags", std::uint32_t{0});
                    item.index = abs_index;
                    next_item_index_ = abs_index + 1;
                    to_dispatch.push_back(item);
                }
            }

            for (const auto& item : to_dispatch) {
                PendingEvent ev{};
                ev.type = PendingEvent::Type::ItemReceived;
                ev.item = item;
                enqueue_event(std::move(ev));
            }
        } else if (cmd == "LocationInfo") {
            auto locs_it = pkt.find("locations");
            if (locs_it == pkt.end() || !locs_it->is_array()) {
                locs_it = pkt.find("items");
            }
            if (locs_it == pkt.end() || !locs_it->is_array()) {
                continue;
            }

            std::unordered_map<int, std::string> names_copy;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                names_copy = player_names_;
            }

            std::vector<ScoutedLocation> scouted;
            scouted.reserve(locs_it->size());
            for (const auto& entry : *locs_it) {
                if (!entry.is_object()) {
                    continue;
                }
                ScoutedLocation loc{};
                loc.location_id = entry.value("location", std::int64_t{0});
                loc.item_id = entry.value("item", std::int64_t{0});
                loc.player_id = entry.value("player", 0);
                loc.flags = entry.value("flags", std::uint32_t{0});
                if (auto p_it = names_copy.find(loc.player_id); p_it != names_copy.end()) {
                    loc.player_name = p_it->second;
                } else if (loc.player_id > 0) {
                    loc.player_name = "Player #" + std::to_string(loc.player_id);
                }
                loc.item_name = "Archipelago Item";
                scouted.push_back(std::move(loc));
            }

            if (!scouted.empty()) {
                PendingEvent ev{};
                ev.type = PendingEvent::Type::LocationInfo;
                ev.location_info = std::move(scouted);
                enqueue_event(std::move(ev));
            }
        } else if (cmd == "PrintJSON") {
            auto data_it = pkt.find("data");
            if (data_it == pkt.end() || !data_it->is_array()) {
                continue;
            }
            std::unordered_map<int, std::string> names_copy;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                names_copy = player_names_;
            }

            std::string line;
            for (const auto& part : *data_it) {
                if (!part.is_object()) {
                    continue;
                }
                const std::string part_type = part.value("type", std::string{});
                const std::string text = part.value("text", std::string{});
                if (part_type == "player_id") {
                    try {
                        const int pid = std::stoi(text);
                        auto it = names_copy.find(pid);
                        if (it != names_copy.end()) {
                            line += it->second;
                            continue;
                        }
                    } catch (...) {
                    }
                    line += "Player #" + text;
                } else {
                    line += text;
                }
            }

            if (!line.empty()) {
                PendingEvent ev{};
                ev.type = PendingEvent::Type::PrintJson;
                ev.text = std::move(line);
                enqueue_event(std::move(ev));
            }
        } else if (cmd == "Bounced") {
            BouncePacket bp{};
            if (auto tags_it = pkt.find("tags"); tags_it != pkt.end() && tags_it->is_array()) {
                for (const auto& t : *tags_it) {
                    if (t.is_string()) {
                        bp.tags.push_back(t.get<std::string>());
                    }
                }
            }
            if (auto games_it = pkt.find("games"); games_it != pkt.end() && games_it->is_array()) {
                for (const auto& g : *games_it) {
                    if (g.is_string()) {
                        bp.games.push_back(g.get<std::string>());
                    }
                }
            }
            if (auto slots_it = pkt.find("slots"); slots_it != pkt.end() && slots_it->is_array()) {
                for (const auto& s : *slots_it) {
                    if (s.is_number_integer()) {
                        bp.slots.push_back(s.get<int>());
                    }
                }
            }
            if (auto data_it = pkt.find("data"); data_it != pkt.end()) {
                bp.data_json = data_it->dump();
            }

            PendingEvent ev{};
            ev.type = PendingEvent::Type::Bounce;
            ev.bounce = std::move(bp);
            enqueue_event(std::move(ev));
        } else if (cmd == "Retrieved") {
            if (auto keys_it = pkt.find("keys"); keys_it != pkt.end() && keys_it->is_object()) {
                for (auto it = keys_it->begin(); it != keys_it->end(); ++it) {
                    PendingEvent ev{};
                    ev.type = PendingEvent::Type::DataStorageUpdated;
                    ev.key = it.key();
                    ev.text = it.value().dump();
                    enqueue_event(std::move(ev));
                }
            }
        } else if (cmd == "SetReply") {
            const std::string key = pkt.value("key", std::string{});
            if (!key.empty()) {
                auto val_it = pkt.find("value");
                PendingEvent ev{};
                ev.type = PendingEvent::Type::DataStorageUpdated;
                ev.key = key;
                ev.text = (val_it != pkt.end()) ? val_it->dump() : "null";
                enqueue_event(std::move(ev));
            }
        }
    }
}

void ApClient::worker_loop(ConnectionConfig config, std::uint64_t gen) {
    t_worker_generation = gen;
    auto stopped = [this, gen]() { return generation_.load() != gen; };
    const ParsedEndpoint ep = parse_endpoint(config);

    auto conn = std::make_shared<WsConnection>();
    std::string connect_err;
    bool connected = false;
    if (ep.explicit_scheme || !ep.use_tls) {
        connected = conn->open(ep.host, ep.port, ep.path, ep.use_tls, stopped, connect_err);
    } else {
        // No scheme given: try wss:// first, then fall back to ws://.
        connected = conn->open(ep.host, ep.port, ep.path, true, stopped, connect_err);
        if (!connected && !stopped()) {
            conn = std::make_shared<WsConnection>();
            std::string fallback_err;
            connected = conn->open(ep.host, ep.port, ep.path, false, stopped, fallback_err);
            if (!connected) {
                connect_err = "wss:// " + connect_err + "; ws:// " + fallback_err;
            }
        }
    }

    if (!connected || stopped()) {
        conn->close();
        if (!stopped()) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (stopped()) {
                    return;
                }
                state_ = ConnectionState::Error;
                last_error_ = connect_err.empty() ? "WebSocket connection failed" : connect_err;
            }
            PendingEvent ev{};
            ev.type = PendingEvent::Type::Disconnected;
            ev.text = connect_err.empty() ? "WebSocket connection failed" : connect_err;
            enqueue_event(std::move(ev));
        }
        return;
    }

    {
        std::lock_guard<std::mutex> lock(send_mutex_);
        if (stopped()) {
            conn->close();
            return;
        }
        current_conn_ = conn;
        compressed_.store(conn->compressed());
    }

    std::string disconnect_reason;
    std::string message;
    while (!stopped()) {
        std::string err;
        const auto r = conn->poll(message, 50, err);
        if (r == WsConnection::PollResult::Message) {
            handle_incoming_message(message);
        } else if (r == WsConnection::PollResult::Idle) {
            continue;
        } else {
            disconnect_reason = err;
            break;
        }
    }

    {
        std::lock_guard<std::mutex> lock(send_mutex_);
        if (current_conn_ == conn) {
            current_conn_.reset();
        }
    }
    conn->close();

    if (!stopped()) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopped()) {
                return;
            }
            if (state_ != ConnectionState::Error) {
                state_ = ConnectionState::Disconnected;
            }
            if (!disconnect_reason.empty()) {
                last_error_ = disconnect_reason;
            }
        }
        PendingEvent ev{};
        ev.type = PendingEvent::Type::Disconnected;
        ev.text = disconnect_reason.empty() ? "Connection closed" : disconnect_reason;
        enqueue_event(std::move(ev));
    }
}

} // namespace ap_astroneer
