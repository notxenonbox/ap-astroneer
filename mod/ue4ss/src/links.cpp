#include "links.hpp"

#include "ap_client.hpp"

#include <nlohmann/json.hpp>

#include <utility>

namespace ap_astroneer {

namespace {

using json = nlohmann::json;

double unix_timestamp_seconds() {
    using namespace std::chrono;
    return duration<double>(system_clock::now().time_since_epoch()).count();
}

} // namespace

void LinkManager::configure(const LinkConfig& config) {
    std::lock_guard<std::mutex> lock(mutex_);
    config_ = config;
}

LinkConfig LinkManager::config() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return config_;
}

void LinkManager::set_game_actions(LinkGameActions actions) {
    std::lock_guard<std::mutex> lock(mutex_);
    actions_ = std::move(actions);
}

bool LinkManager::within_cooldown(Clock::time_point last_event, std::uint32_t cooldown_ms) const {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - last_event);
    return elapsed.count() < static_cast<std::int64_t>(cooldown_ms);
}

void LinkManager::handle_bounce(const BouncePacket& packet, const std::string& local_slot_name) {
    json data;
    if (!packet.data_json.empty()) {
        try {
            data = json::parse(packet.data_json);
        } catch (...) {
            data = json::object();
        }
    }
    if (!data.is_object()) {
        data = json::object();
    }

    const std::string source = data.value("source", std::string{"Multiworld"});
    if (!local_slot_name.empty() && source == local_slot_name) {
        return;
    }

    for (const auto& tag : packet.tags) {
        if (tag == "DeathLink") {
            const std::string cause = data.value("cause", std::string{"DeathLink"});
            const double ts = data.value("time", 0.0);
            on_remote_death(source, cause, ts);
        }
    }
}

void LinkManager::on_local_death(ApClient& client, const std::string& source, const std::string& cause) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!config_.death_link_enabled) {
            return;
        }
        // Suppress re-broadcast if this death was caused by a recent incoming DeathLink
        // or if we already sent a DeathLink within the cooldown window.
        if (has_received_death_ && within_cooldown(last_received_death_, config_.death_link_cooldown_ms)) {
            return;
        }
        if (has_sent_death_ && within_cooldown(last_sent_death_, config_.death_link_cooldown_ms)) {
            return;
        }
        last_sent_death_ = Clock::now();
        has_sent_death_ = true;
    }

    const json payload = {
        {"time", unix_timestamp_seconds()},
        {"source", source},
        {"cause", cause},
    };
    client.send_bounce({"DeathLink"}, payload.dump());
}

void LinkManager::on_remote_death(const std::string& source, const std::string& cause, double timestamp) {
    (void)timestamp;
    std::function<void(const std::string&, const std::string&)> kill_fn;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!config_.death_link_enabled) {
            return;
        }
        if (has_received_death_ && within_cooldown(last_received_death_, config_.death_link_cooldown_ms)) {
            return;
        }
        last_received_death_ = Clock::now();
        has_received_death_ = true;
        kill_fn = actions_.kill_local_player;
    }

    if (kill_fn) {
        kill_fn(source, cause);
    }
}

} // namespace ap_astroneer
