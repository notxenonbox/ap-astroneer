#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ap_astroneer {

class WsConnection;

enum class ConnectionState {
    Disconnected,
    Connecting,
    Connected,
    SlotConnected,
    Error,
};

enum class GoalType {
    UnidentifiedSatellite = 0,
    CoreHunt = 1,
    GatewayNetwork = 2,
};

struct ConnectionConfig {
    std::string host = "archipelago.gg";
    std::uint16_t port = 38281;
    std::string slot_name;
    std::string password;
    bool auto_connect = false;
    bool use_tls = true;
    bool death_link = false;
    std::string game_name = "Astroneer";
    std::string uuid;
};

struct SlotData {
    GoalType goal_type = GoalType::UnidentifiedSatellite;
    int required_cores = 3;
    int team = 0;
    int slot = 0;

    bool catalog_checks_enabled = true;
    bool snail_missions_enabled = false;
    bool rail_missions_enabled = false;
    bool chronos_missions_enabled = false;
    bool all_gateways_enabled = false;
    bool probes_enabled = false;
    bool byte_milestones_enabled = false;

    bool death_link = false;
};

struct ReceivedItem {
    std::int64_t item_id = 0;
    std::int64_t location_id = 0;
    int player_id = 0;
    std::uint32_t flags = 0;
    std::size_t index = 0;
};

struct ScoutedLocation {
    std::int64_t location_id = 0;
    std::int64_t item_id = 0;
    int player_id = 0;
    std::uint32_t flags = 0;
    std::string player_name;
    std::string item_name;
};

struct BouncePacket {
    std::vector<std::string> tags;
    std::vector<std::string> games;
    std::vector<int> slots;
    std::string data_json;
};

struct ApClientCallbacks {
    std::function<void(const SlotData&)> on_slot_connected;
    std::function<void(const std::string& reason)> on_disconnected;
    std::function<void(const ReceivedItem&)> on_item_received;
    std::function<void(const std::vector<ScoutedLocation>&)> on_location_info;
    std::function<void(const BouncePacket&)> on_bounce;
    std::function<void(const std::string& key, const std::string& value_json)> on_data_storage_updated;
    std::function<void(const std::string& message)> on_print_json;
};

// Loads ap_config.json into ConnectionConfig.
bool load_connection_config_file(const std::string& file_path,
                                 ConnectionConfig& out_config,
                                 std::string* error_out = nullptr);

class ApClient {
public:
    ApClient();
    ~ApClient();

    ApClient(const ApClient&) = delete;
    ApClient& operator=(const ApClient&) = delete;

    void set_callbacks(ApClientCallbacks callbacks);

    bool connect(const ConnectionConfig& config);
    void disconnect();
    void poll();

    ConnectionState state() const;
    SlotData slot_data() const;
    std::string last_error() const;
    // Multiworld seed name from the server's RoomInfo packet (empty until received).
    std::string seed_name() const;
    // Config of the current / most recent connection attempt.
    ConnectionConfig current_config() const;
    bool is_location_checked(std::int64_t location_id) const;
    // True if the location belongs to this slot (checked or still missing) - i.e. exists in the seed.
    bool has_location(std::int64_t location_id) const;
    // Whether the current connection negotiated permessage-deflate.
    bool connection_compressed() const { return compressed_.load(); }
    std::unordered_set<std::int64_t> missing_locations() const;
    std::string player_name(int player_id) const;

    bool send_location_check(std::int64_t location_id);
    bool send_location_checks(const std::vector<std::int64_t>& location_ids);
    bool send_location_scouts(const std::vector<std::int64_t>& location_ids, int create_as_hint = 0);
    bool send_goal_complete();

    bool send_bounce(const std::vector<std::string>& tags, const std::string& data_json);

    // DataStorage helpers (with backward-compatible aliases)
    bool data_storage_add(const std::string& key, double delta, double default_value = 0.0);
    bool data_storage_get(const std::string& key);
    bool data_storage_set_notify(const std::vector<std::string>& keys);

    bool add_data_storage(const std::string& key, double delta, double default_value = 0.0) {
        return data_storage_add(key, delta, default_value);
    }
    bool get_data_storage(const std::string& key) {
        return data_storage_get(key);
    }
    bool set_notify_keys(const std::vector<std::string>& keys) {
        return data_storage_set_notify(keys);
    }

    bool update_tags(const std::vector<std::string>& tags);

private:
    struct PendingEvent {
        enum class Type {
            SlotConnected,
            Disconnected,
            ItemReceived,
            LocationInfo,
            Bounce,
            DataStorageUpdated,
            PrintJson,
        };

        Type type = Type::PrintJson;
        SlotData slot_data{};
        std::string text;
        std::string key;
        ReceivedItem item{};
        std::vector<ScoutedLocation> location_info;
        BouncePacket bounce{};
    };

    void worker_loop(ConnectionConfig config, std::uint64_t generation);
    bool send_raw_text(const std::string& utf8_text);
    void close_handles();
    void enqueue_event(PendingEvent event);
    void handle_incoming_message(const std::string& utf8_message);
    void send_connect_packet();
    std::vector<std::string> build_tags_locked() const;

    mutable std::mutex mutex_;
    mutable std::mutex send_mutex_;
    mutable std::mutex event_mutex_;

    ConnectionState state_ = ConnectionState::Disconnected;
    ConnectionConfig config_;
    SlotData slot_data_;
    ApClientCallbacks callbacks_;
    std::string last_error_;
    std::string seed_name_;

    std::unordered_set<std::int64_t> checked_locations_;
    std::unordered_set<std::int64_t> missing_locations_;
    std::vector<std::int64_t> pending_location_checks_;
    std::unordered_map<int, std::string> player_names_;
    std::vector<std::string> active_tags_;
    std::size_t next_item_index_ = 0;

    std::vector<PendingEvent> pending_events_;

    std::atomic<bool> stop_requested_{false};
    // Bumped by every disconnect(). A network thread whose generation is stale must not touch
    // client state or handles; it is detached (never joined on the game thread) and exits on its own.
    std::atomic<std::uint64_t> generation_{0};
    std::atomic<bool> compressed_{false};
    std::thread worker_thread_;

    // Connection owned by the current network thread; sends are queued onto it (guarded by send_mutex_).
    std::shared_ptr<WsConnection> current_conn_;
};

} // namespace ap_astroneer
