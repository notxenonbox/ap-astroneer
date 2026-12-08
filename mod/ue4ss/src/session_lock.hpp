#pragma once

// Save <-> Archipelago session locking.
//
// Every Astroneer save that is played with Archipelago is bound to exactly one AP session
// (multiworld seed + slot). Bindings live in a sidecar file (ap_saves.json) next to the mod,
// keyed by the save's descriptive name, so the game's own save files are never touched.
//
// Rules:
//   * A save can only become an AP save when it is started fresh (New Game) while connected.
//   * Loading a bound save reconnects with the stored server/slot/password automatically.
//   * A save bound to a different session, or a pre-existing vanilla save, is refused
//     (AP stays inactive) until the player explicitly bypasses the lock.
//
// This module is pure logic (no Unreal / UE4SS dependencies) so it can be unit-tested natively.

#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace ap_astroneer {

struct SessionIdentity {
    std::string seed_name;
    std::string slot_name;
    int team = 0;

    bool empty() const { return seed_name.empty() || slot_name.empty(); }
    bool same_session(const SessionIdentity& other) const {
        return !empty() && seed_name == other.seed_name && slot_name == other.slot_name;
    }
};

struct SessionEndpoint {
    std::string host;
    std::uint16_t port = 38281;
    std::string slot_name;
    std::string password;
    bool use_tls = true;

    bool same_target(const SessionEndpoint& other) const {
        return host == other.host && port == other.port && slot_name == other.slot_name;
    }
};

struct SaveBinding {
    SessionIdentity identity;
    SessionEndpoint endpoint;
    std::int64_t last_consumable_index = -1;
    std::string bound_at;   // informational (UTC ISO-8601)
    bool bypassed = false;  // true when bound via the "use this save anyway" bypass
};

class SaveBindingStore {
public:
    // Loads ap_saves.json. A missing file is not an error (empty store).
    bool load(const std::string& path, std::string* error = nullptr);
    bool save(std::string* error = nullptr) const;

    const std::string& path() const { return path_; }
    void set_path(std::string path) { path_ = std::move(path); }

    const SaveBinding* find(const std::string& save_name) const;
    void bind(const std::string& save_name, SaveBinding binding);
    bool rename(const std::string& old_name, const std::string& new_name);
    bool duplicate(const std::string& source_name, const std::string& new_name);
    bool erase(const std::string& save_name);
    bool set_last_consumable_index(const std::string& save_name, std::int64_t index);

    std::size_t size() const { return bindings_.size(); }

    // Save names may arrive as descriptive names ("My Run") or file names ("My Run$2026.12.08-...").
    static std::string normalize_save_name(const std::string& raw);

private:
    std::string path_;
    std::map<std::string, SaveBinding> bindings_;
};

enum class SaveVerdict {
    Vanilla,              // not an AP save and no AP connection: play normally, AP inactive
    WaitForConnection,    // connection / new-game signal still settling: AP inactive for now
    ConnectWithBinding,   // bound save, not connected: connect using the stored endpoint
    Reconnect,            // connected to a different server/slot than the save's binding: switch
    Active,               // bound to the connected session: AP active
    BindAsNew,            // fresh New Game while connected: bind to the connected session
    RefusedExistingSave,  // connected, but the save predates the AP session (not fresh)
    RefusedOtherSession,  // save is bound to a different seed/slot than the connected session
};

const char* to_string(SaveVerdict verdict);

struct SaveEvaluationInput {
    const SaveBinding* binding = nullptr;
    bool is_new_game = false;
    bool slot_connected = false;
    bool connecting = false;
    SessionIdentity connected_identity;  // valid when slot_connected
    SessionEndpoint connected_endpoint;  // endpoint of the current / in-flight connection
    bool grace_elapsed = false;          // new-game signals had time to arrive
};

SaveVerdict evaluate_save(const SaveEvaluationInput& input);

bool is_refused(SaveVerdict verdict);

} // namespace ap_astroneer
