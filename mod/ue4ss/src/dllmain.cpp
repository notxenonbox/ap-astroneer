#include "ap_client.hpp"
#include "connect_ui.hpp"
#include "game_hooks.hpp"
#include "id_manifest.hpp"
#include "links.hpp"
#include "session_lock.hpp"

#ifndef AP_ASTRONEER_VERSION
#define AP_ASTRONEER_VERSION "dev"
#endif
// STR() pastes L onto its argument token, so widen the version macro in two steps.
#define AP_WIDEN_IMPL(x) L##x
#define AP_WIDEN(x) AP_WIDEN_IMPL(x)

#include <atomic>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#if defined(_WIN32)
#include <windows.h>
#endif

#ifdef AP_USE_UE4SS_SDK
#include <DynamicOutput/DynamicOutput.hpp>
#include <Mod/CppUserModBase.hpp>
#include <Unreal/Hooks/Hooks.hpp>
#endif

namespace ap_astroneer {

namespace {

#if defined(_WIN32)
HMODULE g_module_handle = nullptr;

std::filesystem::path get_module_directory() {
    if (g_module_handle == nullptr) {
        return std::filesystem::current_path();
    }
    wchar_t buffer[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(g_module_handle, buffer, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return std::filesystem::current_path();
    }
    return std::filesystem::path(buffer).parent_path();
}
#else
std::filesystem::path get_module_directory() {
    return std::filesystem::current_path();
}
#endif

std::string find_first_existing_file(const std::filesystem::path& base_dir,
                                     const std::vector<std::string>& relative_candidates) {
    std::error_code ec;
    for (const auto& rel : relative_candidates) {
        const auto candidate = base_dir / rel;
        if (std::filesystem::is_regular_file(candidate, ec)) {
            return candidate.string();
        }
    }
    return {};
}

#ifdef AP_USE_UE4SS_SDK
RC::StringType utf8_to_rc_string(const std::string& utf8) {
    RC::StringType out;
    out.reserve(utf8.size());
    for (unsigned char c : utf8) {
        out.push_back(static_cast<RC::CharType>(c));
    }
    return out;
}
#endif

} // namespace

class AstroneerArchipelagoMod
#ifdef AP_USE_UE4SS_SDK
    : public RC::CppUserModBase
#endif
{
public:
    AstroneerArchipelagoMod()
        :
#ifdef AP_USE_UE4SS_SDK
          RC::CppUserModBase(),
#endif
          manifest_(std::make_unique<IdManifest>()),
          ap_client_(std::make_unique<ApClient>()),
          links_(std::make_unique<LinkManager>()),
          hooks_(std::make_unique<GameHooks>(*ap_client_, *links_, manifest_.get())),
          ui_(std::make_unique<ConnectUi>(*hooks_)) {
#ifdef AP_USE_UE4SS_SDK
        ModName = STR("AstroneerArchipelago");
        ModVersion = AP_WIDEN(AP_ASTRONEER_VERSION);
        ModDescription = STR("Standalone Archipelago multiworld UE4SS C++ mod for Astroneer");
        ModAuthors = STR("AP-Astroneer");
        ModIntendedSDKVersion = STR("2.6");

        // Interim save-lock bypass until the connection widget lands: Ctrl+F9 while a save is refused.
        // Fallback bypass if the connection UI cannot load: Ctrl+F9 while a save is refused.
        register_keydown_event(RC::Input::Key::F9, {RC::Input::ModifierKey::CONTROL}, [this]() {
            bypass_requested_.store(true);
        });
        register_keydown_event(RC::Input::Key::F10, [this]() {
            ui_toggle_requested_.store(true);
        });
#endif
    }

    ~AstroneerArchipelagoMod()
#ifdef AP_USE_UE4SS_SDK
        override
#endif
    {
        shutdown();
    }

#ifdef AP_USE_UE4SS_SDK
    auto on_program_start() -> void override {
        initialize_client_and_config();
    }

    auto on_unreal_init() -> void override {
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] Unreal initialized; probing and registering Astroneer hooks.\n"));
        hooks_->install_all();

        // Pump AP callbacks and Unreal ProcessEvent calls on the real Unreal GameThread.
        RC::Unreal::Hook::FCallbackOptions tick_opts{};
        tick_opts.OwnerModName = STR("AstroneerArchipelago");
        tick_opts.HookName = STR("GameThreadPump");
        engine_tick_cb_id_ = RC::Unreal::Hook::RegisterEngineTickPostCallback(
            [this](RC::Unreal::Hook::TCallbackIterationData<void>&, RC::Unreal::UEngine*, float, bool) {
                poll_frame();
            },
            tick_opts);
        has_engine_tick_cb_ = true;
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] Registered GameThread EngineTick pump.\n"));
    }

    auto on_update() -> void override {
        // Polling is handled on the Unreal GameThread once on_unreal_init() runs.
        if (!has_engine_tick_cb_) {
            poll_frame();
        }
    }
#else
    bool initialize() {
        initialize_client_and_config();
        return hooks_->install_all();
    }

    void on_update() {
        poll_frame();
    }
#endif

    void shutdown() {
        if (hooks_) {
            hooks_->uninstall_all();
        }
        if (ap_client_) {
            ap_client_->disconnect();
        }
    }

private:
    void initialize_client_and_config() {
        const auto mod_dir = get_module_directory();

#ifdef AP_USE_UE4SS_SDK
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] v" AP_ASTRONEER_VERSION " starting from {}\n"),
            utf8_to_rc_string(mod_dir.string()));
#endif

        // 1. Load authoritative ID manifest (id_manifest.json)
        const std::string manifest_path = find_first_existing_file(
            mod_dir,
            {"data/id_manifest.json", "../data/id_manifest.json", "id_manifest.json"});
        if (!manifest_path.empty()) {
            std::string manifest_err;
            const bool loaded = manifest_->load_from_file(manifest_path, &manifest_err);
#ifdef AP_USE_UE4SS_SDK
            if (loaded) {
                RC::Output::send<RC::LogLevel::Verbose>(
                    STR("[AstroneerArchipelago] Loaded id_manifest.json from {}\n"),
                    utf8_to_rc_string(manifest_path));
            } else {
                RC::Output::send<RC::LogLevel::Warning>(
                    STR("[AstroneerArchipelago] Failed to load id_manifest.json ({}): {}\n"),
                    utf8_to_rc_string(manifest_path),
                    utf8_to_rc_string(manifest_err));
            }
#else
            (void)loaded;
#endif
        } else {
#ifdef AP_USE_UE4SS_SDK
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[AstroneerArchipelago] id_manifest.json not found near {}\n"),
                utf8_to_rc_string(mod_dir.string()));
#endif
        }

        // 2. Load standalone connection config (ap_config.json)
        const std::string config_path = find_first_existing_file(
            mod_dir,
            {"ap_config.json", "../ap_config.json", "config/ap_config.json"});
        {
            const auto bindings_dir = config_path.empty()
                ? mod_dir
                : std::filesystem::path(config_path).parent_path();
            const std::string bindings_path = (bindings_dir / "ap_saves.json").string();
            std::string bind_err;
            const bool ok = bindings_.load(bindings_path, &bind_err);
#ifdef AP_USE_UE4SS_SDK
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Save bindings {} ({} save(s)){}{}\n"),
                utf8_to_rc_string(bindings_path),
                bindings_.size(),
                ok ? STR("") : STR(": "),
                utf8_to_rc_string(bind_err));
#else
            (void)ok;
#endif
        }
        config_path_ = config_path.empty() ? (mod_dir / ".." / "ap_config.json").string() : config_path;
        if (!config_path.empty()) {
            std::string config_err;
            const bool loaded = load_connection_config_file(config_path, config_, &config_err);
#ifdef AP_USE_UE4SS_SDK
            if (loaded) {
                RC::Output::send<RC::LogLevel::Default>(
                    STR("[AstroneerArchipelago] Loaded ap_config.json from {} (host={}:{}, slot='{}', auto_connect={})\n"),
                    utf8_to_rc_string(config_path),
                    utf8_to_rc_string(config_.host),
                    config_.port,
                    utf8_to_rc_string(config_.slot_name),
                    config_.auto_connect);
            } else {
                RC::Output::send<RC::LogLevel::Warning>(
                    STR("[AstroneerArchipelago] Failed to load ap_config.json ({}): {}\n"),
                    utf8_to_rc_string(config_path),
                    utf8_to_rc_string(config_err));
            }
#else
            (void)loaded;
#endif
        } else {
#ifdef AP_USE_UE4SS_SDK
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[AstroneerArchipelago] ap_config.json not found near {}\n"),
                utf8_to_rc_string(mod_dir.string()));
#endif
        }

        hooks_->set_local_slot_name(config_.slot_name);
        ui_->set_prefill(format_server(config_.host, config_.port), config_.slot_name, config_.password);

        // 3. Configure initial link settings & game actions
        LinkConfig initial_links{};
        initial_links.death_link_enabled = config_.death_link;
        links_->configure(initial_links);

        LinkGameActions link_actions{};
        link_actions.kill_local_player = [this](const std::string& source, const std::string& cause) {
#ifdef AP_USE_UE4SS_SDK
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago][DeathLink] Triggered by '{}': {}\n"),
                utf8_to_rc_string(source),
                utf8_to_rc_string(cause));
#endif
            hooks_->show_notification("DeathLink", source + ": " + cause);
            hooks_->kill_local_player();
        };
        links_->set_game_actions(std::move(link_actions));

        // 4. Wire Archipelago client callbacks
        ApClientCallbacks callbacks{};
        callbacks.on_slot_connected = [this](const SlotData& data) {
            // The server re-sends every item from index 0 on each (re)connect: start from a clean slate.
            received_items_.clear();
            clear_materialized_items();
            catalog_session_initialized_ = false;
            last_eval_ = {};  // re-evaluate the save lock right away
            LinkConfig cfg{};
            cfg.death_link_enabled = data.death_link;
            links_->configure(cfg);
            const auto conn = ap_client_->current_config();
            hooks_->set_local_slot_name(conn.slot_name);
#ifdef AP_USE_UE4SS_SDK
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Connected to Archipelago (seed='{}', slot='{}', team={}, slot_id={}, death_link={}, compression={})\n"),
                utf8_to_rc_string(ap_client_->seed_name()),
                utf8_to_rc_string(conn.slot_name),
                data.team,
                data.slot,
                data.death_link,
                ap_client_->connection_compressed());
#endif
            hooks_->show_notification("Archipelago", "Connected to multiworld");
        };
        callbacks.on_disconnected = [this](const std::string& reason) {
#ifdef AP_USE_UE4SS_SDK
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Disconnected: {}\n"),
                utf8_to_rc_string(reason));
#endif
            hooks_->show_notification("Archipelago", "Disconnected: " + reason);
            // The server said no (wrong slot / password / version): retrying can't help.
            if (reason.rfind("Connection refused", 0) == 0) {
                want_connection_ = false;
                ui_error_ = describe_refusal(reason, ap_client_->current_config().slot_name);
                ui_->set_visible(true);
            }
        };
        callbacks.on_item_received = [this](const ReceivedItem& item) {
            received_items_.push_back(item);
            const ItemEntry* entry = manifest_->find_item(item.item_id);
            const std::string item_label = (entry != nullptr)
                ? entry->name
                : ("Item #" + std::to_string(item.item_id));
#ifdef AP_USE_UE4SS_SDK
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Received item [idx={}]: {} (id={}, from player {}){}\n"),
                item.index,
                utf8_to_rc_string(item_label),
                item.item_id,
                item.player_id,
                hooks_->session_active() ? STR("") : STR(" [held until an AP save is active]"));
#endif
            if (hooks_->session_active()) {
                hooks_->show_notification("Archipelago", "Received: " + item_label);
                materialize_item(item);
            }
        };
        callbacks.on_location_info = [this](const std::vector<ScoutedLocation>& scouted) {
#ifdef AP_USE_UE4SS_SDK
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Received LocationInfo for {} location(s).\n"),
                scouted.size());
#endif
            if (hooks_) {
                hooks_->on_location_info(scouted);
            }
            last_mission_reward_sweep_ = {};  // write the scouted items into mission descriptions right away
        };
        callbacks.on_bounce = [this](const BouncePacket& packet) {
#ifdef AP_USE_UE4SS_SDK
            RC::Output::send<RC::LogLevel::Verbose>(
                STR("[AstroneerArchipelago] Bounce packet received ({} tags)\n"),
                packet.tags.size());
#endif
            if (!hooks_->session_active()) {
                return;  // DeathLink never touches a save that isn't bound to this session
            }
            links_->handle_bounce(packet, ap_client_->current_config().slot_name);
        };
        callbacks.on_print_json = [this](const std::string& message) {
#ifdef AP_USE_UE4SS_SDK
            RC::Output::send<RC::LogLevel::Default>(
                STR("[Archipelago] {}\n"),
                utf8_to_rc_string(message));
#endif
            hooks_->show_notification("Archipelago", message);
        };
        ap_client_->set_callbacks(std::move(callbacks));

        // 5. Auto-connect if configured in ap_config.json
        if (config_.auto_connect && !config_.host.empty() && !config_.slot_name.empty()) {
            last_connect_attempt_ = std::chrono::steady_clock::now();
#ifdef AP_USE_UE4SS_SDK
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Auto-connecting to {}:{} as '{}'...\n"),
                utf8_to_rc_string(config_.host),
                config_.port,
                utf8_to_rc_string(config_.slot_name));
#endif
            start_connection(config_);
        }
    }

    void poll_frame() {
        if (!ap_client_) {
            return;
        }
        ap_client_->poll();

        const auto now = std::chrono::steady_clock::now();
        process_save_events(now);

        // is_in_world() walks live objects; a few checks per second are plenty.
        if (now - last_world_check_ >= std::chrono::milliseconds(250)) {
            last_world_check_ = now;
            const bool in_world = (hooks_ != nullptr) && hooks_->is_in_world();
            if (in_world && !was_in_world_) {
                on_world_enter(now);
            } else if (!in_world && was_in_world_) {
                on_world_exit();
            }
            was_in_world_ = in_world;
        }
        if (was_in_world_ && now - last_eval_ >= std::chrono::milliseconds(500)) {
            last_eval_ = now;
            evaluate_session_lock(now);
        }

        const auto state = ap_client_->state();
        if (state == ConnectionState::SlotConnected && hooks_->session_active() && was_in_world_) {
            run_active_session_frame(now);
        }
        maintain_connection(state, now);
        tick_ui(state);
    }

    // ---- Connection UI ---------------------------------------------------------------------------

    static std::string describe_refusal(const std::string& reason, const std::string& slot) {
        if (reason.find("InvalidSlot") != std::string::npos) {
            return "The server has no slot named \"" + slot + "\". Check the slot name (it is case-sensitive).";
        }
        if (reason.find("InvalidGame") != std::string::npos) {
            return "Slot \"" + slot + "\" exists, but it is not an Astroneer slot.";
        }
        if (reason.find("InvalidPassword") != std::string::npos) {
            return "Wrong password for this room.";
        }
        if (reason.find("IncompatibleVersion") != std::string::npos) {
            return "The server's Archipelago version is not compatible with this mod.";
        }
        if (reason.find("InvalidItemsHandling") != std::string::npos) {
            return "The server rejected the client's item settings (InvalidItemsHandling).";
        }
        return reason;
    }

    static std::string format_server(const std::string& host, std::uint16_t port) {
        if (host.empty()) {
            return {};
        }
        return host + ":" + std::to_string(port);
    }

    void tick_ui(ConnectionState state) {
        if (!ui_) {
            return;
        }
        if (ui_toggle_requested_.exchange(false)) {
            ui_->toggle_visible();
        }

        ConnectUiState s{};
        const auto conn = ap_client_->current_config();
        const std::string target = format_server(conn.host, conn.port);
        switch (state) {
            case ConnectionState::SlotConnected: {
                s.connect_label = "Disconnect";
                s.status = "Connected as " + conn.slot_name + " (seed " + ap_client_->seed_name() + ").";
                if (!was_in_world_) {
                    s.status += "\nStart a New Game to link a fresh save, or load a save linked to this session.";
                } else if (hooks_->session_active()) {
                    s.status += "\nThis save is linked. Archipelago is active.";
                } else if (!is_refused(verdict_)) {
                    s.status += "\nChecking this save...";
                }
                break;
            }
            case ConnectionState::Connecting:
            case ConnectionState::Connected:
                s.connect_label = "Cancel";
                s.status = "Connecting to " + target + " as " + conn.slot_name + "...";
                break;
            case ConnectionState::Error:
            case ConnectionState::Disconnected:
                if (want_connection_) {
                    s.connect_label = "Cancel";
                    const std::string err = ap_client_->last_error();
                    s.status = "Can't reach " + target + (err.empty() ? std::string{} : (": " + err)) +
                               "\nRetrying every 5 seconds...";
                } else {
                    s.connect_label = "Connect";
                    s.status = ui_error_.empty()
                        ? (was_in_world_ && !hooks_->session_active()
                               ? "Not connected. This save is played without Archipelago."
                               : "Not connected. Enter your server and slot, then Connect.")
                        : ui_error_;
                }
                break;
        }
        s.form_editable = (s.connect_label == "Connect");

        if (was_in_world_ && is_refused(verdict_)) {
            const SaveBinding* b = bindings_.find(world_save_name_);
            s.show_lock = true;
            if (verdict_ == SaveVerdict::RefusedOtherSession && b != nullptr) {
                s.lock_title = "SAVE LINKED TO ANOTHER SESSION";
                s.lock_message = "This save belongs to " + b->identity.slot_name + " (seed " +
                                 b->identity.seed_name + "). You're connected to " + conn.slot_name +
                                 " (seed " + ap_client_->seed_name() +
                                 "). Archipelago stays off on this save unless you relink it.";
            } else {
                s.lock_title = "SAVE NOT LINKED";
                s.lock_message = "This save was started without Archipelago. Archipelago saves must start with "
                                 "a New Game while connected. You can still link this save, but its existing "
                                 "progress will count.";
            }
        }

        const ConnectUiEvents ev = ui_->tick(s);
        if (ev.connect_clicked) {
            on_ui_connect_clicked(s.connect_label, ev);
        }
        if (ev.bypass_confirmed) {
            bypass_requested_.store(true);
            last_eval_ = {};
        }
    }

    void on_ui_connect_clicked(const std::string& label, const ConnectUiEvents& ev) {
        if (label != "Connect") {
            // Disconnect / Cancel
            want_connection_ = false;
            user_disconnected_ = true;
            ap_client_->disconnect();
            ui_error_.clear();
            return;
        }
        std::string host;
        std::uint16_t port = 38281;
        bool use_tls = true;
        const std::string slot = SaveBindingStore::normalize_save_name(ev.slot);  // trims whitespace
        if (!parse_server_address(ev.server, host, port, use_tls)) {
            ui_error_ = "Enter a server, e.g. archipelago.gg:38281";
            return;
        }
        if (slot.empty()) {
            ui_error_ = "Enter your slot name.";
            return;
        }
        ui_error_.clear();
        ConnectionConfig cfg = config_;
        cfg.host = host;
        cfg.port = port;
        cfg.use_tls = use_tls;
        cfg.slot_name = ev.slot;
        cfg.password = ev.password;
        user_disconnected_ = false;
        remember_connection(cfg);
        start_connection(cfg);
    }

    // Keep the last manually entered connection in ap_config.json so the form is prefilled next time.
    void remember_connection(const ConnectionConfig& cfg) {
        config_.host = cfg.host;
        config_.port = cfg.port;
        config_.use_tls = cfg.use_tls;
        config_.slot_name = cfg.slot_name;
        config_.password = cfg.password;
        ui_->set_prefill(format_server(cfg.host, cfg.port), cfg.slot_name, cfg.password);
        try {
            nlohmann::json doc = nlohmann::json::object();
            {
                std::ifstream in(config_path_);
                if (in.is_open()) {
                    doc = nlohmann::json::parse(in, nullptr, /*allow_exceptions=*/false);
                    if (!doc.is_object()) {
                        doc = nlohmann::json::object();
                    }
                }
            }
            doc["host"] = cfg.host;
            doc["port"] = cfg.port;
            doc["slot"] = cfg.slot_name;
            doc.erase("slot_name");
            doc["password"] = cfg.password;
            std::ofstream out(config_path_, std::ios::trunc);
            if (out.is_open()) {
                out << doc.dump(2) << '\n';
            }
        } catch (...) {
        }
    }

    // ---- Connection management -------------------------------------------------------------------

    void start_connection(const ConnectionConfig& cfg) {
        want_connection_ = true;
        retry_config_ = cfg;
        last_connect_attempt_ = std::chrono::steady_clock::now();
#ifdef AP_USE_UE4SS_SDK
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] Connecting to {}:{} as '{}'...\n"),
            utf8_to_rc_string(cfg.host),
            cfg.port,
            utf8_to_rc_string(cfg.slot_name));
#endif
        ap_client_->connect(cfg);
    }

    void maintain_connection(ConnectionState state, std::chrono::steady_clock::time_point now) {
        if (!want_connection_ || retry_config_.host.empty() || retry_config_.slot_name.empty()) {
            return;
        }
        if (state != ConnectionState::Disconnected && state != ConnectionState::Error) {
            return;
        }
        if (now - last_connect_attempt_ >= std::chrono::seconds(5)) {
            last_connect_attempt_ = now;
#ifdef AP_USE_UE4SS_SDK
            RC::Output::send<RC::LogLevel::Verbose>(
                STR("[AstroneerArchipelago] Retrying connection to {}:{} as '{}'...\n"),
                utf8_to_rc_string(retry_config_.host),
                retry_config_.port,
                utf8_to_rc_string(retry_config_.slot_name));
#endif
            ap_client_->connect(retry_config_);
        }
    }

    ConnectionConfig config_from_binding(const SaveBinding& b) const {
        ConnectionConfig cfg = config_;  // keep game_name / link prefs / uuid defaults
        cfg.host = b.endpoint.host;
        cfg.port = b.endpoint.port;
        cfg.slot_name = b.identity.slot_name;
        cfg.password = b.endpoint.password;
        cfg.use_tls = b.endpoint.use_tls;
        return cfg;
    }

    // ---- Save <-> session lock -------------------------------------------------------------------

    void process_save_events(std::chrono::steady_clock::time_point now) {
        for (auto& ev : hooks_->take_save_events()) {
            switch (ev.type) {
                case SaveEventType::NewGame:
                    last_new_game_signal_ = now;
                    has_new_game_signal_ = true;
                    if (was_in_world_ && !world_bound_this_visit_ && now - world_entered_at_ < kNewGameGrace) {
                        world_is_new_game_ = true;
                    }
                    break;
                case SaveEventType::ActiveNameChanged: {
                    const std::string new_name = SaveBindingStore::normalize_save_name(ev.a);
                    if (was_in_world_ && !world_save_name_.empty() && !new_name.empty() &&
                        new_name != world_save_name_) {
                        if (bindings_.rename(world_save_name_, new_name)) {
                            persist_bindings();
                        }
                        world_save_name_ = new_name;
                    }
                    break;
                }
                case SaveEventType::Renamed:
                    if (bindings_.rename(ev.a, ev.b)) {
                        persist_bindings();
                    }
                    if (SaveBindingStore::normalize_save_name(ev.a) == world_save_name_) {
                        world_save_name_ = SaveBindingStore::normalize_save_name(ev.b);
                    }
                    break;
                case SaveEventType::Duplicated:
                    if (bindings_.duplicate(ev.a, ev.b)) {
                        persist_bindings();
                    }
                    break;
            }
        }
    }

    void on_world_enter(std::chrono::steady_clock::time_point now) {
        world_entered_at_ = now;
        world_save_name_.clear();
        world_is_new_game_ = has_new_game_signal_ && (now - last_new_game_signal_ < std::chrono::minutes(3));
        has_new_game_signal_ = false;
        session_bound_for_world_ = false;
        world_bound_this_visit_ = false;
        verdict_ = SaveVerdict::WaitForConnection;
        last_announced_verdict_.reset();
        bypass_requested_.store(false);
        last_eval_ = {};
        deactivate_session();
        user_disconnected_ = false;
        ui_->set_visible(false);  // stay out of the way in-game; F10 or a refused save brings it back
#ifdef AP_USE_UE4SS_SDK
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] Entered a world (new game signal: {}). Checking the save lock...\n"),
            world_is_new_game_);
#endif
    }

    void on_world_exit() {
#ifdef AP_USE_UE4SS_SDK
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] Left world '{}'.\n"),
            utf8_to_rc_string(world_save_name_));
#endif
        deactivate_session();
        world_save_name_.clear();
        session_bound_for_world_ = false;
        verdict_ = SaveVerdict::Vanilla;
        ui_->set_visible(true);  // back on the main menu
    }

    void evaluate_session_lock(std::chrono::steady_clock::time_point now) {
        if (world_save_name_.empty()) {
            world_save_name_ = SaveBindingStore::normalize_save_name(hooks_->active_save_name());
            if (world_save_name_.empty()) {
                return;  // new games may not have a name yet; keep AP inactive until they do
            }
#ifdef AP_USE_UE4SS_SDK
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Active save: '{}'\n"),
                utf8_to_rc_string(world_save_name_));
#endif
        }
        const bool in_grace = now - world_entered_at_ < kNewGameGrace;
        if (!world_is_new_game_ && !world_bound_this_visit_ && in_grace && hooks_->is_new_game_dropship_active()) {
            world_is_new_game_ = true;
        }

        const auto state = ap_client_->state();
        const auto conn = ap_client_->current_config();
        const std::string seed = ap_client_->seed_name();

        SaveEvaluationInput in{};
        in.binding = bindings_.find(world_save_name_);
        in.is_new_game = world_is_new_game_;
        in.slot_connected = (state == ConnectionState::SlotConnected) && !seed.empty();
        in.connecting = (state == ConnectionState::Connecting || state == ConnectionState::Connected ||
                         (state == ConnectionState::SlotConnected && seed.empty()));
        in.connected_identity = SessionIdentity{seed, conn.slot_name, ap_client_->slot_data().team};
        in.connected_endpoint = SessionEndpoint{conn.host, conn.port, conn.slot_name, conn.password, conn.use_tls};
        in.grace_elapsed = !in_grace;

        verdict_ = evaluate_save(in);

        switch (verdict_) {
            case SaveVerdict::Vanilla:
                deactivate_session();
                break;
            case SaveVerdict::WaitForConnection:
                if (!session_bound_for_world_) {
                    deactivate_session();
                }
                break;
            case SaveVerdict::ConnectWithBinding:
            case SaveVerdict::Reconnect: {
                // A bound save always reconnects to its own session. While a previously active session
                // is merely offline, keep the gate open so checks queue and are sent on reconnect.
                if (verdict_ == SaveVerdict::Reconnect || !session_bound_for_world_) {
                    deactivate_session();
                }
                const ConnectionConfig target = config_from_binding(*in.binding);
                const bool already_targeting = want_connection_ &&
                    retry_config_.host == target.host && retry_config_.port == target.port &&
                    retry_config_.slot_name == target.slot_name;
                if (!user_disconnected_ && (verdict_ == SaveVerdict::Reconnect || !already_targeting)) {
                    start_connection(target);
                }
                break;
            }
            case SaveVerdict::Active:
                activate_session();
                break;
            case SaveVerdict::BindAsNew:
                hooks_->log_unlocked_item_types("vanilla start of '" + world_save_name_ + "'");
                bind_world_save(in, /*bypassed=*/false);
                hooks_->toast("Archipelago",
                              "This save is now locked to " + conn.slot_name + " (seed " + seed + ").");
                activate_session();
                break;
            case SaveVerdict::RefusedExistingSave:
            case SaveVerdict::RefusedOtherSession:
                deactivate_session();
                if (bypass_requested_.exchange(false) && in.slot_connected) {
                    bind_world_save(in, /*bypassed=*/true);
                    hooks_->toast("Archipelago",
                                  "Save lock bypassed: this save is now locked to " + conn.slot_name +
                                  " (seed " + seed + ").");
                    verdict_ = SaveVerdict::Active;
                    activate_session();
                }
                break;
        }
        bypass_requested_.store(false);  // only meaningful while refused
        announce_verdict(in, conn, seed);
    }

    void announce_verdict(const SaveEvaluationInput& in, const ConnectionConfig& conn, const std::string& seed) {
        if (last_announced_verdict_ && *last_announced_verdict_ == verdict_) {
            return;
        }
        last_announced_verdict_ = verdict_;
#ifdef AP_USE_UE4SS_SDK
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] Save lock for '{}': {}\n"),
            utf8_to_rc_string(world_save_name_),
            utf8_to_rc_string(to_string(verdict_)));
#endif
        if (verdict_ == SaveVerdict::RefusedExistingSave) {
            ui_->set_visible(true);
            hooks_->toast("Archipelago: save not linked",
                          "This save existed before connecting to " + conn.slot_name +
                          ". Archipelago is off for it. See the Archipelago panel (F10).");
        } else if (verdict_ == SaveVerdict::RefusedOtherSession && in.binding != nullptr) {
            ui_->set_visible(true);
            hooks_->toast("Archipelago: different session",
                          "This save belongs to " + in.binding->identity.slot_name + " (seed " +
                          in.binding->identity.seed_name + "), not " + conn.slot_name + " (seed " + seed +
                          "). See the Archipelago panel (F10).");
        }
    }

    void bind_world_save(const SaveEvaluationInput& in, bool bypassed) {
        SaveBinding b{};
        b.identity = in.connected_identity;
        b.endpoint = in.connected_endpoint;
        b.last_consumable_index = -1;
        b.bypassed = bypassed;
        const std::time_t t = std::time(nullptr);
        char buf[32] = {};
        std::tm tm_utc{};
#if defined(_WIN32)
        gmtime_s(&tm_utc, &t);
#else
        gmtime_r(&t, &tm_utc);
#endif
        std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm_utc);
        b.bound_at = buf;
        bindings_.bind(world_save_name_, std::move(b));
        persist_bindings();
        world_is_new_game_ = false;  // bound now; never rebind on later evaluations
        world_bound_this_visit_ = true;
#ifdef AP_USE_UE4SS_SDK
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] Bound save '{}' to seed '{}' slot '{}'{}\n"),
            utf8_to_rc_string(world_save_name_),
            utf8_to_rc_string(in.connected_identity.seed_name),
            utf8_to_rc_string(in.connected_identity.slot_name),
            bypassed ? STR(" (bypass)") : STR(""));
#endif
    }

    void persist_bindings() {
        std::string err;
        if (!bindings_.save(&err)) {
#ifdef AP_USE_UE4SS_SDK
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[AstroneerArchipelago] Failed to write {}: {}\n"),
                utf8_to_rc_string(bindings_.path()),
                utf8_to_rc_string(err));
#endif
        }
    }

    void activate_session() {
        session_bound_for_world_ = true;
        if (hooks_->session_active()) {
            return;
        }
        // Start from vanilla state, then replay everything the server has sent for this slot.
        hooks_->reset_session_state();
        clear_materialized_items();
        catalog_session_initialized_ = false;
        hooks_->set_session_active(true);
        last_mission_reward_sweep_ = {};  // sweep mission rewards on the next active frame
        for (const auto& item : received_items_) {
            materialize_item(item);
        }
    }

    void deactivate_session() {
        if (!hooks_->session_active()) {
            return;
        }
        hooks_->set_session_active(false);
        hooks_->reset_session_state();
        clear_materialized_items();
        catalog_session_initialized_ = false;
    }

    // ---- Applying received items to the active save -----------------------------------------------

    void clear_materialized_items() {
        pending_bytes_ = 0;
        pending_bytes_max_index_ = -1;
        pending_unlocks_.clear();
        pending_care_packages_.clear();
        progressive_item_counts_.clear();
    }

    void materialize_item(const ReceivedItem& item) {
        const ItemEntry* entry = manifest_->find_item(item.item_id);
        if (entry == nullptr) {
            return;
        }
        const std::string item_label = entry->name;
        const std::int64_t item_idx = static_cast<std::int64_t>(item.index);
        const std::int64_t last_idx = get_last_consumable_index();
        if (entry->byte_amount > 0) {
            if (item_idx > last_idx) {
                pending_bytes_ += static_cast<std::int32_t>(entry->byte_amount);
                if (item_idx > pending_bytes_max_index_) {
                    pending_bytes_max_index_ = item_idx;
                }
            }
        }
        if (entry->category == "care_package" && !entry->asset_paths.empty()) {
            if (item_idx > last_idx) {
                // Mission Care Packages hold several item types with a count each.
                for (std::size_t i = 0; i < entry->asset_paths.size(); ++i) {
                    int qty = i < entry->care_package_counts.size() ? entry->care_package_counts[i]
                                                                     : entry->care_package_quantity;
                    if (qty <= 0) {
                        qty = 1;
                    }
                    pending_care_packages_.push_back(
                        PendingCarePackage{item_label, entry->asset_paths[i], qty, item_idx, 0});
                }
            }
        }
        if (!entry->asset_paths.empty() && entry->category != "care_package") {
            const bool is_progressive =
                entry->count > 1 &&
                entry->asset_paths.size() == static_cast<std::size_t>(entry->count);
            if (is_progressive) {
                const std::size_t tier = progressive_item_counts_[entry->id]++;
                if (tier < entry->asset_paths.size()) {
                    pending_unlocks_.push_back(PendingUnlock{item_label, entry->asset_paths[tier], 0});
                }
            } else {
                for (const auto& asset_path : entry->asset_paths) {
                    if (!asset_path.empty()) {
                        pending_unlocks_.push_back(PendingUnlock{item_label, asset_path, 0});
                    }
                }
            }
        }
    }

    void run_active_session_frame(std::chrono::steady_clock::time_point now) {
        const auto data = ap_client_->slot_data();
        if (!catalog_session_initialized_) {
            catalog_session_initialized_ = true;
            if (manifest_ != nullptr && manifest_->is_loaded()) {
                // Scout what the catalog entries and missions hold (shown in the catalog and the mission log).
                // Only locations the server lists as missing for this slot, so the seed's options are respected.
                std::vector<std::int64_t> to_scout;
                for (const std::int64_t loc_id : ap_client_->missing_locations()) {
                    if (const LocationEntry* entry = manifest_->find_location(loc_id)) {
                        const bool catalog = entry->category == "catalog" && data.catalog_checks_enabled;
                        const bool mission = entry->category.rfind("mission", 0) == 0;
                        if (catalog || mission) {
                            to_scout.push_back(loc_id);
                        }
                    }
                }
                if (!to_scout.empty()) {
#ifdef AP_USE_UE4SS_SDK
                    RC::Output::send<RC::LogLevel::Default>(
                        STR("[AstroneerArchipelago] Scouting {} unchecked catalog/mission location(s)...\n"),
                        to_scout.size());
#endif
                    ap_client_->send_location_scouts(to_scout, 0);
                }
            }
        }
        hooks_->tick_catalog_proxies();
        // Mission data lives on a per-world actor that may initialize after we activate: re-apply
        // periodically (cheap and idempotent) so mission-log claims never hand out vanilla items.
        if (now - last_mission_reward_sweep_ >= std::chrono::seconds(3)) {
            last_mission_reward_sweep_ = now;
            hooks_->suppress_vanilla_mission_rewards();
        }
        if (pending_bytes_ > 0) {
            if (hooks_->grant_bytes(pending_bytes_)) {
                pending_bytes_ = 0;
                if (pending_bytes_max_index_ > get_last_consumable_index()) {
                    set_last_consumable_index(pending_bytes_max_index_);
                }
            }
        }
        if (!pending_care_packages_.empty() && now - last_care_package_attempt_ >= std::chrono::milliseconds(500)) {
            last_care_package_attempt_ = now;
            std::vector<PendingCarePackage> remaining;
            remaining.reserve(pending_care_packages_.size());
            for (auto& pkg : pending_care_packages_) {
                int spawned_count = 0;
                for (int i = 0; i < pkg.quantity; ++i) {
                    if (hooks_->spawn_care_package(pkg.asset_path)) {
                        ++spawned_count;
                    }
                }
                if (spawned_count > 0) {
                    if (pkg.item_index > get_last_consumable_index()) {
                        set_last_consumable_index(pkg.item_index);
                    }
                    continue;
                }
                ++pkg.attempts;
                if (pkg.attempts < 5) {
                    remaining.push_back(std::move(pkg));
                } else {
#ifdef AP_USE_UE4SS_SDK
                    RC::Output::send<RC::LogLevel::Warning>(
                        STR("[AstroneerArchipelago] Dropping Care Package '{}' ({}) after {} failed attempts.\n"),
                        utf8_to_rc_string(pkg.item_label),
                        utf8_to_rc_string(pkg.asset_path),
                        pkg.attempts);
#endif
                }
            }
            pending_care_packages_ = std::move(remaining);
        }
        if (!pending_unlocks_.empty() && now - last_unlock_attempt_ >= std::chrono::milliseconds(500)) {
            last_unlock_attempt_ = now;
            std::vector<PendingUnlock> remaining;
            remaining.reserve(pending_unlocks_.size());
            for (auto& pending : pending_unlocks_) {
                if (hooks_->unlock_item_blueprint(pending.asset_path)) {
                    continue;
                }
                ++pending.attempts;
                if (pending.attempts < 5) {
                    remaining.push_back(std::move(pending));
                } else {
#ifdef AP_USE_UE4SS_SDK
                    RC::Output::send<RC::LogLevel::Warning>(
                        STR("[AstroneerArchipelago] Dropping unlock '{}' ({}) after {} failed attempts.\n"),
                        utf8_to_rc_string(pending.item_label),
                        utf8_to_rc_string(pending.asset_path),
                        pending.attempts);
#endif
                }
            }
            pending_unlocks_ = std::move(remaining);
        }
    }

    struct PendingUnlock {
        std::string item_label;
        std::string asset_path;
        int attempts = 0;
    };

    struct PendingCarePackage {
        std::string item_label;
        std::string asset_path;
        int quantity = 1;
        std::int64_t item_index = -1;
        int attempts = 0;
    };

    // Consumables (Bytes, Care Packages) are tracked per bound save, so a fresh save for the same
    // slot gets them again while reloading the same save never duplicates them.
    std::int64_t get_last_consumable_index() const {
        const SaveBinding* b = bindings_.find(world_save_name_);
        return b != nullptr ? b->last_consumable_index : -1;
    }

    void set_last_consumable_index(std::int64_t idx) {
        if (bindings_.set_last_consumable_index(world_save_name_, idx)) {
            persist_bindings();
        }
    }

    static constexpr auto kNewGameGrace = std::chrono::seconds(8);

    ConnectionConfig config_{};
    // Connection target the retry loop keeps alive (from ap_config.json, the UI, or a save binding).
    bool want_connection_ = false;
    ConnectionConfig retry_config_{};
    std::chrono::steady_clock::time_point last_connect_attempt_{};
    std::chrono::steady_clock::time_point last_unlock_attempt_{};
    std::chrono::steady_clock::time_point last_care_package_attempt_{};
    std::chrono::steady_clock::time_point last_mission_reward_sweep_{};

    // Save lock state
    SaveBindingStore bindings_;
    bool was_in_world_ = false;
    std::chrono::steady_clock::time_point last_world_check_{};
    std::chrono::steady_clock::time_point last_eval_{};
    std::chrono::steady_clock::time_point world_entered_at_{};
    std::chrono::steady_clock::time_point last_new_game_signal_{};
    bool has_new_game_signal_ = false;
    std::string world_save_name_;
    bool world_is_new_game_ = false;
    bool world_bound_this_visit_ = false;  // a save is bound at most once per world visit
    bool session_bound_for_world_ = false;
    SaveVerdict verdict_ = SaveVerdict::Vanilla;
    std::optional<SaveVerdict> last_announced_verdict_;
    std::atomic<bool> bypass_requested_{false};
    std::atomic<bool> ui_toggle_requested_{false};
    bool user_disconnected_ = false;
    std::string ui_error_;
    std::string config_path_;

    std::vector<ReceivedItem> received_items_;
    bool catalog_session_initialized_ = false;
    std::int32_t pending_bytes_ = 0;
    std::int64_t pending_bytes_max_index_ = -1;
    std::vector<PendingUnlock> pending_unlocks_;
    std::vector<PendingCarePackage> pending_care_packages_;
    std::unordered_map<std::int64_t, std::size_t> progressive_item_counts_;
#ifdef AP_USE_UE4SS_SDK
    bool has_engine_tick_cb_ = false;
    RC::Unreal::Hook::GlobalCallbackId engine_tick_cb_id_{};
#endif
    std::unique_ptr<IdManifest> manifest_;
    std::unique_ptr<ApClient> ap_client_;
    std::unique_ptr<LinkManager> links_;
    std::unique_ptr<GameHooks> hooks_;
    std::unique_ptr<ConnectUi> ui_;
};

} // namespace ap_astroneer

#if defined(_WIN32)
#define AP_MOD_EXPORT extern "C" __declspec(dllexport)
#else
#define AP_MOD_EXPORT extern "C"
#endif

// UE4SS C++ mod entrypoints (start_mod / uninstall_mod)
#ifdef AP_USE_UE4SS_SDK
AP_MOD_EXPORT RC::CppUserModBase* start_mod() {
    return new ap_astroneer::AstroneerArchipelagoMod();
}

AP_MOD_EXPORT void uninstall_mod(RC::CppUserModBase* mod) {
    delete mod;
}
#else
AP_MOD_EXPORT void* start_mod() {
    auto* mod = new ap_astroneer::AstroneerArchipelagoMod();
    mod->initialize();
    return mod;
}

AP_MOD_EXPORT void uninstall_mod(void* mod_ptr) {
    auto* mod = static_cast<ap_astroneer::AstroneerArchipelagoMod*>(mod_ptr);
    if (mod != nullptr) {
        mod->shutdown();
        delete mod;
    }
}
#endif

#if defined(_WIN32)
BOOL APIENTRY DllMain(HMODULE module_handle, DWORD ul_reason_for_call, LPVOID reserved) {
    (void)reserved;
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        ap_astroneer::g_module_handle = module_handle;
        DisableThreadLibraryCalls(module_handle);
    }
    return TRUE;
}
#endif
