#pragma once

// DeathLink: the only cross-game link this mod supports.

#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

namespace ap_astroneer {

class ApClient;
struct BouncePacket;

struct LinkConfig {
    bool death_link_enabled = false;
    std::uint32_t death_link_cooldown_ms = 5000;
};

struct LinkGameActions {
    std::function<void(const std::string& source, const std::string& cause)> kill_local_player;
};

class LinkManager {
public:
    LinkManager() = default;

    void configure(const LinkConfig& config);
    LinkConfig config() const;
    void set_game_actions(LinkGameActions actions);

    // Dispatchers for incoming ApClient callbacks
    void handle_bounce(const BouncePacket& packet, const std::string& local_slot_name = {});

    // DeathLink ("DeathLink" Bounce tag)
    void on_local_death(ApClient& client, const std::string& source, const std::string& cause);
    void on_remote_death(const std::string& source, const std::string& cause, double timestamp);

private:
    using Clock = std::chrono::steady_clock;

    bool within_cooldown(Clock::time_point last_event, std::uint32_t cooldown_ms) const;

    mutable std::mutex mutex_;
    LinkConfig config_;
    LinkGameActions actions_;

    Clock::time_point last_received_death_{};
    bool has_received_death_ = false;
    Clock::time_point last_sent_death_{};
    bool has_sent_death_ = false;
};

} // namespace ap_astroneer
