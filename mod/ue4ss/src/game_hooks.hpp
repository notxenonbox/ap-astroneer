#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#ifdef AP_USE_UE4SS_SDK
namespace RC::Unreal {
class UClass;
class UFunction;
class UObject;
}
#endif

namespace ap_astroneer {

class ApClient;
class IdManifest;
class LinkManager;
struct ScoutedLocation;

enum class HookCategory {
    Catalog,
    Missions,
    Gateways,
    Planets,
    Probes,
    Bytes,
    Notifications,
    Death,
    SaveLifecycle,  // New Game / save rename / duplicate / active save name (always runs, never gated)
};

enum class SaveEventType {
    NewGame,            // a: (empty)
    ActiveNameChanged,  // a: new descriptive name
    Renamed,            // a: old save name, b: new descriptive name
    Duplicated,         // a: source save name, b: new descriptive name
};

struct SaveEvent {
    SaveEventType type;
    std::string a;
    std::string b;
};

struct HookEntry {
    HookCategory category;
    std::string ufunction_path;
    bool installed = false;
};

class GameHooks {
public:
    GameHooks(ApClient& client, LinkManager& links, const IdManifest* manifest = nullptr);
    ~GameHooks();

    GameHooks(const GameHooks&) = delete;
    GameHooks& operator=(const GameHooks&) = delete;

    bool install_all();
    void uninstall_all();

    void set_local_slot_name(std::string slot_name);

    std::vector<HookEntry> registered_hooks() const;

    // Event dispatchers invoked by UE4SS UFunction pre/post hooks
    void on_catalog_purchase(std::int64_t location_id);
    void on_mission_completed(std::int64_t location_id);
    void on_gateway_activated(std::int64_t location_id, bool is_core);
    void on_planet_landed(std::int64_t location_id);
    void on_probe_scanned(std::int64_t location_id);
    void on_bytes_changed(std::int64_t total_bytes);
    void show_notification(const std::string& title, const std::string& body);

    // Live Unreal GameThread actions (called via UObject::ProcessEvent)
    bool is_in_world() const;
    bool grant_bytes(std::int32_t amount);
    bool unlock_item_blueprint(const std::string& asset_path);
    bool spawn_care_package(const std::string& asset_path);
    bool kill_local_player();

    // Save <-> AP session lock. While inactive, every gameplay hook (checks, catalog gating, links)
    // is ignored so a vanilla or foreign save is never touched by Archipelago.
    void set_session_active(bool active);
    bool session_active() const { return session_active_.load(); }
    // Clears all per-session state and puts the vanilla catalog and mission rewards back.
    void reset_session_state();
    std::vector<SaveEvent> take_save_events();
    // Logs AstroGameState::UnlockedItemTypes (asset paths). Used on fresh New Games to record the
    // vanilla starting unlocks the apworld must treat as already owned.
    void log_unlocked_item_types(const std::string& context) const;
    // Replaces the vanilla item + blueprint rewards of every randomized mission with its AP check (shown in
    // the mission description). Planetfall and Byte rewards stay. Idempotent; returns entries changed.
    int suppress_vanilla_mission_rewards();
    // Puts the original rewards back into the (global) mission data assets.
    void restore_vanilla_mission_rewards();
    bool mission_keeps_vanilla_rewards(const std::string& mission_id) const;
    std::string active_save_name() const;
    bool is_new_game_dropship_active() const;
    // In-game toast (title + body). Returns false if the notification UFunction is unavailable.
    bool toast(const std::string& title, const std::string& body);
#ifdef AP_USE_UE4SS_SDK
    // Finds or loads an asset (including ones only present in our mod .pak) by object path.
    RC::Unreal::UObject* load_asset_object(const std::string& object_path);
#endif

    // Research catalog. Each catalog location has a cooked stand-in item type (AP_Catalog_<location id>)
    // that is swapped into the catalog in place of the real blueprint, so the real items are never
    // modified. A stand-in counts as "unlocked" exactly when its location is checked, which gives the
    // catalog's own colouring (unlocked / affordable / too expensive) for Archipelago checks.
    void on_location_info(const std::vector<ScoutedLocation>& scouted);
    // Call every GameThread frame while the session is active; does its work about once a second.
    void tick_catalog_proxies();
    // Puts the real blueprints back into live catalogs and drops the stand-ins from the unlock lists.
    void restore_catalogs();

private:
    void check_gateway_goal_completion(bool station_activated = false);
    std::string catalog_location_display_name(std::int64_t location_id) const;
    // AP_Catalog_<id> asset path -> location id.
    std::optional<std::int64_t> catalog_location_for_proxy(const std::string& asset_path) const;
    // "Archipelago Check: <item> for <player>" once scouted (catalog and mission locations).
    std::string location_check_description(std::int64_t location_id) const;
    bool present_toast_notification(const std::string& title, const std::string& body);

#ifdef AP_USE_UE4SS_SDK
    struct RegisteredUe4ssHook {
        RC::Unreal::UFunction* function = nullptr;
        std::pair<int, int> callback_ids{-1, -1};
        std::string full_name;
    };

    bool probe_and_hook_function(HookCategory category, const std::string& short_name);
    std::int64_t query_current_research_point_balance() const;
#else
    bool register_hook(HookCategory category, const std::string& ufunction_path);

    bool install_catalog_hooks();
    bool install_mission_hooks();
    bool install_gateway_hooks();
    bool install_planet_hooks();
    bool install_probe_hooks();
    bool install_byte_hooks();
    bool install_notification_hooks();
    bool install_link_hooks();
#endif

    ApClient& client_;
    LinkManager& links_;
    const IdManifest* manifest_ = nullptr;

    mutable std::mutex mutex_;
    std::atomic<bool> session_active_{false};
    std::vector<SaveEvent> save_events_;
    bool installed_ = false;
    std::string local_slot_name_;
    std::vector<HookEntry> hooks_;
    std::int64_t cumulative_bytes_ = 0;
    std::unordered_set<std::string> activated_core_planets_;
    std::unordered_set<std::string> activated_first_chamber_planets_;
    std::unordered_map<std::string, int> activated_chamber_counts_;
    bool goal_sent_ = false;
    bool applying_remote_unlock_ = false;
    struct ScoutedCatalogItem {
        std::string item;    // item name, or "a progression item" etc. when unknown
        std::string player;  // receiving player ("" = this slot)
    };
    std::unordered_map<std::int64_t, ScoutedCatalogItem> scouted_catalog_;
    bool catalog_proxies_dirty_ = true;  // labels/layout need rewriting
    std::uint32_t care_package_spawn_counter_ = 0;
#ifdef AP_USE_UE4SS_SDK
    // FWeakObjectPtr state (index + serial) kept as plain ints so Unreal headers stay out of this header.
    struct WeakRef {
        std::int32_t index = -1;
        std::int32_t serial = 0;
    };
    struct CatalogProxy {
        std::int64_t location_id = 0;
        std::string real_path;  // /Game/Items/... of the real blueprint
        WeakRef real;           // UClass of the real blueprint
        WeakRef proxy;          // UClass of AP_Catalog_<location id>
        bool load_failed = false;
    };
    std::vector<CatalogProxy> catalog_proxies_;  // built once per session from the manifest
    std::chrono::steady_clock::time_point next_catalog_tick_{};
    std::vector<WeakRef> catalog_modules_;
    std::chrono::steady_clock::time_point next_catalog_module_scan_{};
    bool catalog_diagnostics_logged_ = false;
    // Resolves (loading if needed) the real and stand-in classes; false if either is unavailable.
    bool resolve_catalog_proxy(CatalogProxy& entry, RC::Unreal::UClass*& real, RC::Unreal::UClass*& proxy);
    void configure_catalog_proxies();
    bool sync_catalog_proxy_unlocks();
    int swap_catalog_entries(bool to_proxies);
    void refresh_catalog_modules();
    void refresh_catalog_module(RC::Unreal::UObject* module,
                                const std::unordered_map<RC::Unreal::UClass*, RC::Unreal::UClass*>& swap);
    std::unordered_set<RC::Unreal::UObject*> printer_catalogs_;
    bool catalog_rows_logged_ = false;
    bool catalog_reselect_found_ = false;
    WeakRef catalog_reselect_;  // stand-in just bought: selected again after the rebuild
    std::chrono::steady_clock::time_point catalog_swap_window_start_{};
    std::chrono::steady_clock::time_point catalog_swap_backoff_until_{};
    int catalog_swaps_in_window_ = 0;
    std::vector<RC::Unreal::UObject*> live_catalog_modules();
    struct SavedMissionReward {
        WeakRef asset;
        std::int32_t index = 0;
        std::vector<std::uint8_t> rewards;      // original Rewards TMap bytes
        std::vector<std::uint8_t> research;     // original ResearchRewards TArray header bytes
        std::vector<std::uint8_t> description;  // engine-initialized copy of the original FText
        std::string original_description;
        std::string annotation;                 // check text currently appended to the description
    };
    // Keyed by (asset weak index, MissionsData index).
    std::map<std::pair<std::int32_t, std::int32_t>, SavedMissionReward> saved_mission_rewards_;
    std::vector<RegisteredUe4ssHook> ue4ss_hooks_;
#endif
};

} // namespace ap_astroneer
