#include "connect_ui.hpp"

#include "game_hooks.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <vector>

#ifdef AP_USE_UE4SS_SDK
#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/CoreUObject/UObject/Class.hpp>
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>
#include <Unreal/FString.hpp>
#include <Unreal/FWeakObjectPtr.hpp>
#include <Unreal/NameTypes.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UObjectGlobals.hpp>
#endif

namespace ap_astroneer {

namespace {

std::string trim_copy(const std::string& s) {
    std::size_t a = 0;
    std::size_t b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a])) != 0) {
        ++a;
    }
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])) != 0) {
        --b;
    }
    return s.substr(a, b - a);
}

} // namespace

bool parse_server_address(const std::string& input, std::string& host, std::uint16_t& port, bool& use_tls) {
    std::string raw = trim_copy(input);
    std::string scheme;
    use_tls = true;  // the client falls back from wss:// to ws:// when no scheme is given
    if (raw.rfind("wss://", 0) == 0) {
        scheme = "wss://";
        raw.erase(0, 6);
    } else if (raw.rfind("ws://", 0) == 0) {
        scheme = "ws://";
        use_tls = false;
        raw.erase(0, 5);
    }
    if (const auto slash = raw.find('/'); slash != std::string::npos) {
        raw = raw.substr(0, slash);
    }
    port = 38281;
    if (const auto colon = raw.rfind(':'); colon != std::string::npos) {
        const std::string port_str = raw.substr(colon + 1);
        if (!port_str.empty() &&
            std::all_of(port_str.begin(), port_str.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
            const long value = std::strtol(port_str.c_str(), nullptr, 10);
            if (value > 0 && value <= 65535) {
                port = static_cast<std::uint16_t>(value);
            }
            raw = raw.substr(0, colon);
        }
    }
    if (raw.empty()) {
        return false;
    }
    // Local / LAN servers are almost always plain ws://: skip the slow wss:// attempt.
    if (scheme.empty()) {
        const bool local = raw == "localhost" || raw.rfind("127.", 0) == 0 || raw.rfind("10.", 0) == 0 ||
                           raw.rfind("192.168.", 0) == 0;
        if (local) {
            use_tls = false;
        }
    }
    host = scheme + raw;
    return true;
}

#ifdef AP_USE_UE4SS_SDK

namespace {

using RC::Unreal::FName;
using RC::Unreal::FNAME_Add;
using RC::Unreal::FProperty;
using RC::Unreal::FWeakObjectPtr;
using RC::Unreal::UFunction;
using RC::Unreal::UObject;

constexpr const char* kWidgetClassPath =
    "/Game/Mods/AstroneerArchipelago/WBP_ArchipelagoConnect.WBP_ArchipelagoConnect_C";

// ESlateVisibility
constexpr std::uint8_t kVisible = 0;
constexpr std::uint8_t kCollapsed = 1;
constexpr std::uint8_t kSelfHitTestInvisible = 4;

RC::StringType to_rc(const std::string& utf8) {
    RC::StringType out;
    out.reserve(utf8.size());
    for (unsigned char c : utf8) {
        out.push_back(static_cast<RC::CharType>(c));
    }
    return out;
}

std::string from_rc(const RC::CharType* s) {
    std::string out;
    if (s == nullptr) {
        return out;
    }
    for (; *s != 0; ++s) {
        const auto c = *s;
        out.push_back(c < 0x80 ? static_cast<char>(c) : '?');
    }
    return out;
}

UFunction* fn(const RC::CharType* path) {
    try {
        return static_cast<UFunction*>(RC::Unreal::UObjectGlobals::StaticFindObject(nullptr, nullptr, path));
    } catch (...) {
        return nullptr;
    }
}

UObject* obj(const RC::CharType* path) {
    try {
        return RC::Unreal::UObjectGlobals::StaticFindObject(nullptr, nullptr, path);
    } catch (...) {
        return nullptr;
    }
}

FProperty* param(UFunction* f, const RC::CharType* name) {
    if (f == nullptr) {
        return nullptr;
    }
    try {
        return f->FindProperty(FName(name, FNAME_Add));
    } catch (...) {
        return nullptr;
    }
}

std::vector<std::uint8_t> buffer_for(UFunction* f) {
    const std::size_t size = f != nullptr ? static_cast<std::size_t>(f->GetPropertiesSize()) : 0;
    return std::vector<std::uint8_t>(std::max<std::size_t>(size, 16), 0);
}

template <typename T>
bool write_pod(UFunction* f, std::vector<std::uint8_t>& buf, const RC::CharType* name, const T& v) {
    auto* p = param(f, name);
    if (p == nullptr || static_cast<std::size_t>(p->GetSize()) != sizeof(T)) {
        return false;
    }
    std::memcpy(buf.data() + p->GetOffset_Internal(), &v, sizeof(T));
    return true;
}

template <typename T>
bool read_pod(UFunction* f, const std::vector<std::uint8_t>& buf, const RC::CharType* name, T& out) {
    auto* p = param(f, name);
    if (p == nullptr || static_cast<std::size_t>(p->GetSize()) != sizeof(T)) {
        return false;
    }
    std::memcpy(&out, buf.data() + p->GetOffset_Internal(), sizeof(T));
    return true;
}

UObject* weak_get(const FWeakObjectPtr& w) {
    try {
        return w.Get();
    } catch (...) {
        return nullptr;
    }
}

// FString -> FText via KismetTextLibrary, then hand the FText to Target.Function(FText).
bool call_with_text(UObject* target, UFunction* f, const RC::CharType* text_param, const std::string& value) {
    static UObject* ktl = nullptr;
    static UFunction* conv = nullptr;
    if (ktl == nullptr) {
        ktl = obj(STR("/Script/Engine.Default__KismetTextLibrary"));
        conv = fn(STR("/Script/Engine.KismetTextLibrary:Conv_StringToText"));
    }
    if (target == nullptr || f == nullptr || ktl == nullptr || conv == nullptr) {
        return false;
    }
    auto* in_p = param(conv, STR("InString"));
    auto* ret_p = param(conv, STR("ReturnValue"));
    auto* dst_p = param(f, text_param);
    if (in_p == nullptr || ret_p == nullptr || dst_p == nullptr || ret_p->GetSize() != dst_p->GetSize()) {
        return false;
    }
    auto conv_buf = buffer_for(conv);
    RC::Unreal::FString fstr(to_rc(value).c_str());
    in_p->CopySingleValue(conv_buf.data() + in_p->GetOffset_Internal(), &fstr);
    ktl->ProcessEvent(conv, conv_buf.data());

    auto call_buf = buffer_for(f);
    dst_p->InitializeValue(call_buf.data() + dst_p->GetOffset_Internal());
    dst_p->CopySingleValue(call_buf.data() + dst_p->GetOffset_Internal(),
                           conv_buf.data() + ret_p->GetOffset_Internal());
    target->ProcessEvent(f, call_buf.data());

    dst_p->DestroyValue(call_buf.data() + dst_p->GetOffset_Internal());
    ret_p->DestroyValue(conv_buf.data() + ret_p->GetOffset_Internal());
    in_p->DestroyValue(conv_buf.data() + in_p->GetOffset_Internal());
    return true;
}

// EditableTextBox::GetText() -> FText -> Conv_TextToString -> std::string
std::string get_text_box_string(UObject* box) {
    static UFunction* get_text = nullptr;
    static UObject* ktl = nullptr;
    static UFunction* to_str = nullptr;
    if (get_text == nullptr) {
        get_text = fn(STR("/Script/UMG.EditableTextBox:GetText"));
        ktl = obj(STR("/Script/Engine.Default__KismetTextLibrary"));
        to_str = fn(STR("/Script/Engine.KismetTextLibrary:Conv_TextToString"));
    }
    if (box == nullptr || get_text == nullptr || ktl == nullptr || to_str == nullptr) {
        return {};
    }
    auto* text_ret = param(get_text, STR("ReturnValue"));
    auto* str_in = param(to_str, STR("InText"));
    auto* str_ret = param(to_str, STR("ReturnValue"));
    if (text_ret == nullptr || str_in == nullptr || str_ret == nullptr || text_ret->GetSize() != str_in->GetSize() ||
        str_ret->GetSize() != static_cast<int32_t>(sizeof(RC::Unreal::FString))) {
        return {};
    }
    auto get_buf = buffer_for(get_text);
    box->ProcessEvent(get_text, get_buf.data());

    auto conv_buf = buffer_for(to_str);
    str_in->InitializeValue(conv_buf.data() + str_in->GetOffset_Internal());
    str_in->CopySingleValue(conv_buf.data() + str_in->GetOffset_Internal(),
                            get_buf.data() + text_ret->GetOffset_Internal());
    ktl->ProcessEvent(to_str, conv_buf.data());

    const auto* fs = reinterpret_cast<const RC::Unreal::FString*>(conv_buf.data() + str_ret->GetOffset_Internal());
    std::string out = from_rc(**fs);

    str_ret->DestroyValue(conv_buf.data() + str_ret->GetOffset_Internal());
    str_in->DestroyValue(conv_buf.data() + str_in->GetOffset_Internal());
    text_ret->DestroyValue(get_buf.data() + text_ret->GetOffset_Internal());
    return out;
}

bool call_noarg_bool(UObject* target, UFunction* f) {
    if (target == nullptr || f == nullptr) {
        return false;
    }
    auto buf = buffer_for(f);
    target->ProcessEvent(f, buf.data());
    bool out = false;
    read_pod(f, buf, STR("ReturnValue"), out);
    return out;
}

void set_visibility(UObject* w, std::uint8_t vis) {
    static UFunction* f = nullptr;
    if (f == nullptr) {
        f = fn(STR("/Script/UMG.Widget:SetVisibility"));
    }
    if (w == nullptr || f == nullptr) {
        return;
    }
    auto buf = buffer_for(f);
    if (write_pod(f, buf, STR("InVisibility"), vis)) {
        w->ProcessEvent(f, buf.data());
    }
}

void set_enabled(UObject* w, bool enabled) {
    static UFunction* f = nullptr;
    if (f == nullptr) {
        f = fn(STR("/Script/UMG.Widget:SetIsEnabled"));
    }
    if (w == nullptr || f == nullptr) {
        return;
    }
    auto buf = buffer_for(f);
    if (write_pod(f, buf, STR("bInIsEnabled"), enabled)) {
        w->ProcessEvent(f, buf.data());
    }
}

void set_text_block(UObject* w, const std::string& value) {
    static UFunction* f = nullptr;
    if (f == nullptr) {
        f = fn(STR("/Script/UMG.TextBlock:SetText"));
    }
    call_with_text(w, f, STR("InText"), value);
}

void set_text_box(UObject* w, const std::string& value) {
    static UFunction* f = nullptr;
    if (f == nullptr) {
        f = fn(STR("/Script/UMG.EditableTextBox:SetText"));
    }
    call_with_text(w, f, STR("InText"), value);
}

UObject* find_owning_player() {
    try {
        std::vector<UObject*> all;
        RC::Unreal::UObjectGlobals::FindAllOf(STR("PlayerController"), all);
        for (UObject* o : all) {
            if (o == nullptr) {
                continue;
            }
            const auto flags = o->GetObjectFlags();
            if ((flags & RC::Unreal::RF_ClassDefaultObject) != 0 || (flags & RC::Unreal::RF_ArchetypeObject) != 0) {
                continue;
            }
            return o;
        }
    } catch (...) {
    }
    return nullptr;
}

} // namespace

struct ConnectUi::Impl {
    FWeakObjectPtr widget;
    FWeakObjectPtr panel, status, form, server, slot, password;
    FWeakObjectPtr connect_btn, connect_label, hide_btn;
    FWeakObjectPtr lock_panel, lock_title, lock_message, bypass_btn, bypass_label;

    bool connect_was_pressed = false;
    bool hide_was_pressed = false;
    bool bypass_was_pressed = false;
    bool bypass_armed = false;

    // Last values pushed to the widget (avoid re-creating FTexts every frame).
    ConnectUiState applied;
    bool applied_valid = false;

    std::chrono::steady_clock::time_point last_ensure{};
    bool class_missing_logged = false;
    bool created_logged = false;

    UObject* child(UObject* w, const RC::CharType* name) {
        try {
            auto** p = w->GetValuePtrByPropertyNameInChain<UObject*>(name);
            return p != nullptr ? *p : nullptr;
        } catch (...) {
            return nullptr;
        }
    }

    void bind_children(UObject* w) {
        panel = child(w, STR("Panel"));
        status = child(w, STR("StatusText"));
        form = child(w, STR("FormBox"));
        server = child(w, STR("ServerInput"));
        slot = child(w, STR("SlotInput"));
        password = child(w, STR("PasswordInput"));
        connect_btn = child(w, STR("ConnectButton"));
        connect_label = child(w, STR("ConnectLabel"));
        hide_btn = child(w, STR("HideButton"));
        lock_panel = child(w, STR("LockPanel"));
        lock_title = child(w, STR("LockTitle"));
        lock_message = child(w, STR("LockMessage"));
        bypass_btn = child(w, STR("BypassButton"));
        bypass_label = child(w, STR("BypassLabel"));
    }
};

#endif // AP_USE_UE4SS_SDK

ConnectUi::ConnectUi(GameHooks& hooks) : hooks_(hooks) {
#ifdef AP_USE_UE4SS_SDK
    impl_ = new Impl();
#endif
}

ConnectUi::~ConnectUi() {
#ifdef AP_USE_UE4SS_SDK
    delete impl_;
#endif
}

void ConnectUi::set_prefill(std::string server, std::string slot, std::string password) {
    prefill_server_ = std::move(server);
    prefill_slot_ = std::move(slot);
    prefill_password_ = std::move(password);
}

void ConnectUi::toggle_visible() {
    set_visible(!visible_);
}

void ConnectUi::set_visible(bool visible) {
    if (visible_ != visible) {
        visible_ = visible;
        visibility_dirty_ = true;
    }
}

ConnectUiEvents ConnectUi::tick(const ConnectUiState& state) {
    ConnectUiEvents events{};
#ifdef AP_USE_UE4SS_SDK
    if (impl_ == nullptr) {
        return events;
    }
    Impl& I = *impl_;
    try {
        UObject* widget = weak_get(I.widget);

        // (Re)create the widget a few times per second at most: worlds tear it down on travel.
        const auto now = std::chrono::steady_clock::now();
        if (widget == nullptr || now - I.last_ensure >= std::chrono::milliseconds(500)) {
            I.last_ensure = now;
            static UFunction* in_viewport_fn = fn(STR("/Script/UMG.UserWidget:IsInViewport"));
            const bool alive = widget != nullptr && call_noarg_bool(widget, in_viewport_fn);
            if (!alive) {
                widget = nullptr;
                I.widget = static_cast<UObject*>(nullptr);
                UObject* cls = hooks_.load_asset_object(kWidgetClassPath);
                UObject* lib = obj(STR("/Script/UMG.Default__WidgetBlueprintLibrary"));
                UFunction* create = fn(STR("/Script/UMG.WidgetBlueprintLibrary:Create"));
                UFunction* add = fn(STR("/Script/UMG.UserWidget:AddToViewport"));
                UObject* pc = find_owning_player();
                if (cls == nullptr) {
                    if (!I.class_missing_logged) {
                        I.class_missing_logged = true;
                        RC::Output::send<RC::LogLevel::Warning>(
                            STR("[AstroneerArchipelago] Connection UI class not found ({}); is the mod .pak installed?\n"),
                            to_rc(kWidgetClassPath));
                    }
                    return events;
                }
                if (lib == nullptr || create == nullptr || add == nullptr || pc == nullptr) {
                    return events;  // too early (no player controller yet); try again shortly
                }
                auto buf = buffer_for(create);
                write_pod(create, buf, STR("WorldContextObject"), pc);
                write_pod(create, buf, STR("WidgetType"), cls);
                write_pod(create, buf, STR("OwningPlayer"), pc);
                lib->ProcessEvent(create, buf.data());
                UObject* created = nullptr;
                read_pod(create, buf, STR("ReturnValue"), created);
                if (created == nullptr) {
                    return events;
                }
                auto add_buf = buffer_for(add);
                const std::int32_t z_order = 50;
                write_pod(add, add_buf, STR("ZOrder"), z_order);
                created->ProcessEvent(add, add_buf.data());

                I.widget = created;
                widget = created;
                I.bind_children(created);
                I.applied_valid = false;
                I.bypass_armed = false;
                I.connect_was_pressed = I.hide_was_pressed = I.bypass_was_pressed = false;
                visibility_dirty_ = true;
                set_text_box(weak_get(I.server), prefill_server_);
                set_text_box(weak_get(I.slot), prefill_slot_);
                set_text_box(weak_get(I.password), prefill_password_);
                if (!I.created_logged) {
                    I.created_logged = true;
                    RC::Output::send<RC::LogLevel::Default>(
                        STR("[AstroneerArchipelago] Connection UI created (F10 toggles it).\n"));
                }
            }
        }
        if (widget == nullptr) {
            return events;
        }

        if (visibility_dirty_) {
            visibility_dirty_ = false;
            // SelfHitTestInvisible: the full-screen root canvas never eats clicks meant for the game.
            set_visibility(widget, visible_ ? kSelfHitTestInvisible : kCollapsed);
        }
        if (!visible_) {
            return events;
        }

        // Mirror state into the widget only when it changed.
        const bool lock_changed = !I.applied_valid || I.applied.show_lock != state.show_lock ||
                                  I.applied.lock_message != state.lock_message ||
                                  I.applied.lock_title != state.lock_title;
        if (!I.applied_valid || I.applied.status != state.status) {
            set_text_block(weak_get(I.status), state.status);
        }
        if (!I.applied_valid || I.applied.connect_label != state.connect_label) {
            set_text_block(weak_get(I.connect_label), state.connect_label);
        }
        if (!I.applied_valid || I.applied.form_editable != state.form_editable) {
            set_enabled(weak_get(I.form), state.form_editable);
        }
        if (lock_changed) {
            set_visibility(weak_get(I.lock_panel), state.show_lock ? kVisible : kCollapsed);
            set_text_block(weak_get(I.lock_title), state.lock_title);
            set_text_block(weak_get(I.lock_message), state.lock_message);
            I.bypass_armed = false;
            set_text_block(weak_get(I.bypass_label), "Use this save anyway");
        }
        I.applied = state;
        I.applied_valid = true;

        // Buttons: a click is a press followed by a release (IsPressed true -> false).
        static UFunction* is_pressed = fn(STR("/Script/UMG.Button:IsPressed"));
        auto clicked = [&](const FWeakObjectPtr& btn, bool& was_pressed) {
            UObject* b = weak_get(btn);
            const bool pressed = b != nullptr && call_noarg_bool(b, is_pressed);
            const bool click = was_pressed && !pressed;
            was_pressed = pressed;
            return click;
        };

        if (clicked(I.connect_btn, I.connect_was_pressed)) {
            events.connect_clicked = true;
            events.server = get_text_box_string(weak_get(I.server));
            events.slot = get_text_box_string(weak_get(I.slot));
            events.password = get_text_box_string(weak_get(I.password));
        }
        if (clicked(I.hide_btn, I.hide_was_pressed)) {
            set_visible(false);
        }
        if (state.show_lock && clicked(I.bypass_btn, I.bypass_was_pressed)) {
            if (!I.bypass_armed) {
                I.bypass_armed = true;
                set_text_block(weak_get(I.bypass_label), "Click again to confirm");
            } else {
                I.bypass_armed = false;
                events.bypass_confirmed = true;
                set_text_block(weak_get(I.bypass_label), "Use this save anyway");
            }
        }
    } catch (const std::exception& ex) {
        RC::Output::send<RC::LogLevel::Warning>(
            STR("[AstroneerArchipelago] Connection UI error: {}\n"),
            to_rc(ex.what()));
    } catch (...) {
        RC::Output::send<RC::LogLevel::Warning>(STR("[AstroneerArchipelago] Connection UI error.\n"));
    }
#else
    (void)state;
#endif
    return events;
}

} // namespace ap_astroneer
