#include "game_hooks.hpp"

#include "ap_client.hpp"
#include "id_manifest.hpp"
#include "links.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <optional>

#ifdef AP_USE_UE4SS_SDK
#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/CoreUObject/UObject/Class.hpp>
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>
#include <Unreal/FString.hpp>
#include <Unreal/FText.hpp>
#include <Unreal/FWeakObjectPtr.hpp>
#include <Unreal/NameTypes.hpp>
#include <Unreal/UAssetRegistry.hpp>
#include <Unreal/UAssetRegistryHelpers.hpp>
#include <Unreal/UKismetTextLibrary.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/UnrealVersion.hpp>
#endif

namespace ap_astroneer {

namespace {

std::string to_lower_ascii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

bool contains_icase(const std::string& haystack, const char* needle) {
    const std::string lower_h = to_lower_ascii(haystack);
    const std::string lower_n = to_lower_ascii(needle);
    return lower_h.find(lower_n) != std::string::npos;
}

std::string planet_enum_from_id(std::uint8_t planet_id) {
    // Matches ModdingKit/Source/Astro/Public/EPlanetIdentifier.h
    switch (planet_id) {
        case 1:
            return "EPlanetIdentifier::Terran";      // Sylva
        case 2:
            return "EPlanetIdentifier::TerranMoon";  // Desolo
        case 3:
            return "EPlanetIdentifier::Exotic";      // Vesania
        case 4:
            return "EPlanetIdentifier::ExoticMoon";  // Novus
        case 5:
            return "EPlanetIdentifier::Arid";        // Calidor
        case 6:
            return "EPlanetIdentifier::Tundra";      // Glacio
        case 7:
            return "EPlanetIdentifier::Radiated";    // Atrox
        default:
            return {};
    }
}

std::string infer_planet_enum_from_text(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    // Check moon/more-specific names before base names (TerranMoon before Terran, ExoticMoon before Exotic).
    if (contains_icase(text, "terranmoon") || contains_icase(text, "terran_moon") ||
        contains_icase(text, "barren") || contains_icase(text, "desolo")) {
        return "EPlanetIdentifier::TerranMoon";
    }
    if (contains_icase(text, "exoticmoon") || contains_icase(text, "exotic_moon") ||
        contains_icase(text, "novus")) {
        return "EPlanetIdentifier::ExoticMoon";
    }
    if (contains_icase(text, "terran") || contains_icase(text, "sylva")) {
        return "EPlanetIdentifier::Terran";
    }
    if (contains_icase(text, "exotic") || contains_icase(text, "vesania")) {
        return "EPlanetIdentifier::Exotic";
    }
    if (contains_icase(text, "arid") || contains_icase(text, "calidor")) {
        return "EPlanetIdentifier::Arid";
    }
    if (contains_icase(text, "tundra") || contains_icase(text, "glacio")) {
        return "EPlanetIdentifier::Tundra";
    }
    if (contains_icase(text, "radiated") || contains_icase(text, "atrox")) {
        return "EPlanetIdentifier::Radiated";
    }
    return {};
}

std::string normalize_item_type_asset_path(const std::string& full_name) {
    // Convert "BlueprintGeneratedClass /Game/Items/.../Smelter.Smelter_C"
    // or "/Game/Items/.../Smelter.Smelter_C" -> "/Game/Items/.../Smelter".
    std::string s = full_name;
    const std::size_t space_pos = s.find(' ');
    if (space_pos != std::string::npos) {
        s = s.substr(space_pos + 1);
    }
    const std::size_t dot_pos = s.find('.');
    if (dot_pos != std::string::npos) {
        s = s.substr(0, dot_pos);
    }
    return s;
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

std::string rc_string_to_utf8(const RC::StringType& s) {
    std::string out;
    out.reserve(s.size());
    for (RC::CharType c : s) {
        out.push_back(c < 0x80 ? static_cast<char>(c) : '?');
    }
    return out;
}

RC::Unreal::UObject* find_live_instance(const RC::CharType* class_name) {
    try {
        std::vector<RC::Unreal::UObject*> all;
        RC::Unreal::UObjectGlobals::FindAllOf(class_name, all);
        for (RC::Unreal::UObject* obj : all) {
            if (obj == nullptr) {
                continue;
            }
            if ((obj->GetObjectFlags() & RC::Unreal::RF_ClassDefaultObject) != 0) {
                continue;
            }
            if ((obj->GetObjectFlags() & RC::Unreal::RF_ArchetypeObject) != 0) {
                continue;
            }
            return obj;
        }
    } catch (...) {
    }
    return nullptr;
}

RC::Unreal::UFunction* find_ufunction(const RC::CharType* full_path) {
    try {
        auto* obj = RC::Unreal::UObjectGlobals::StaticFindObject(nullptr, nullptr, full_path);
        return static_cast<RC::Unreal::UFunction*>(obj);
    } catch (...) {
        return nullptr;
    }
}

RC::Unreal::UObject* find_uobject(const RC::CharType* full_path) {
    try {
        return RC::Unreal::UObjectGlobals::StaticFindObject(nullptr, nullptr, full_path);
    } catch (...) {
        return nullptr;
    }
}

RC::Unreal::UObject* find_possessed_astro_character() {
    auto* pc = find_live_instance(STR("PlayController"));
    if (pc == nullptr) {
        return nullptr;
    }
    if (auto* get_char_fn = find_ufunction(STR("/Script/Astro.PlayController:GetAstroCharacter"))) {
        struct GetAstroCharParams {
            RC::Unreal::UObject* ReturnValue = nullptr;
            std::uint8_t padding[16]{};
        };
        GetAstroCharParams params{};
        pc->ProcessEvent(get_char_fn, &params);
        if (params.ReturnValue != nullptr) {
            return params.ReturnValue;
        }
    }
    return find_live_instance(STR("AstroCharacter"));
}

RC::Unreal::UObject* get_local_solar_body(RC::Unreal::UObject* pc_override = nullptr) {
    RC::Unreal::UObject* pc = pc_override != nullptr ? pc_override : find_live_instance(STR("PlayController"));
    if (pc == nullptr) {
        return nullptr;
    }
    if (auto* fn = find_ufunction(STR("/Script/Astro.PlayController:GetLocalSolarBody"))) {
        struct GetLocalSolarBodyParams {
            RC::Unreal::UObject* ReturnValue = nullptr;
            std::uint8_t padding[16]{};
        };
        GetLocalSolarBodyParams params{};
        pc->ProcessEvent(fn, &params);
        return params.ReturnValue;
    }
    return nullptr;
}

std::string resolve_planet_enum_from_solar_body(RC::Unreal::UObject* solar_body) {
    if (solar_body == nullptr) {
        return {};
    }
    try {
        if (auto* id_ptr = solar_body->GetValuePtrByPropertyNameInChain<std::uint8_t>(STR("PlanetIdentifier"))) {
            const std::string mapped = planet_enum_from_id(*id_ptr);
            if (!mapped.empty()) {
                return mapped;
            }
        }
    } catch (...) {
    }
    try {
        const std::string full_name = rc_string_to_utf8(solar_body->GetFullName());
        return infer_planet_enum_from_text(full_name);
    } catch (...) {
        return {};
    }
}

RC::Unreal::UClass* load_item_type_class(const std::string& asset_path) {
    if (asset_path.empty()) {
        return nullptr;
    }

    // Build both BlueprintGeneratedClass path ("/Game/.../Foo.Foo_C") and AssetData object path ("/Game/.../Foo.Foo").
    std::string class_path = asset_path;
    std::string object_path = asset_path;
    const std::size_t dot_pos = asset_path.find('.');
    if (dot_pos == std::string::npos) {
        const std::size_t slash_pos = asset_path.rfind('/');
        const std::string base_name =
            (slash_pos != std::string::npos) ? asset_path.substr(slash_pos + 1) : asset_path;
        class_path = asset_path + "." + base_name + "_C";
        object_path = asset_path + "." + base_name;
    } else {
        const std::string pkg = asset_path.substr(0, dot_pos);
        const std::string obj = asset_path.substr(dot_pos + 1);
        if (obj.size() > 2 && obj.ends_with("_C")) {
            class_path = asset_path;
            object_path = pkg + "." + obj.substr(0, obj.size() - 2);
        } else {
            class_path = pkg + "." + obj + "_C";
            object_path = asset_path;
        }
    }

    const RC::StringType wide_class_path = utf8_to_rc_string(class_path);
    try {
        if (auto* found = RC::Unreal::UObjectGlobals::StaticFindObject<RC::Unreal::UClass*>(
                nullptr, nullptr, wide_class_path)) {
            return found;
        }
    } catch (...) {
    }

    // Fallback: load the asset synchronously via UE4SS's UAssetRegistryHelpers on the GameThread.
    try {
        auto* asset_registry = static_cast<RC::Unreal::UAssetRegistry*>(
            RC::Unreal::UAssetRegistryHelpers::GetAssetRegistry().ObjectPointer);
        if (asset_registry != nullptr) {
            const RC::Unreal::FName obj_fname(utf8_to_rc_string(object_path), RC::Unreal::FNAME_Add);
            RC::Unreal::FAssetData asset_data = asset_registry->GetAssetByObjectPath(obj_fname);
            const bool has_asset =
                (RC::Unreal::Version::IsAtMost(5, 0) && asset_data.ObjectPath().GetComparisonIndex() != 0) ||
                asset_data.PackageName().GetComparisonIndex() != 0;
            if (has_asset) {
                RC::Unreal::UObject* loaded_asset = RC::Unreal::UAssetRegistryHelpers::GetAsset(asset_data);
                if (auto* found = RC::Unreal::UObjectGlobals::StaticFindObject<RC::Unreal::UClass*>(
                        nullptr, nullptr, wide_class_path)) {
                    return found;
                }
                if (loaded_asset != nullptr) {
                    if (auto* gen_cls_ptr = loaded_asset->GetValuePtrByPropertyNameInChain<RC::Unreal::UClass*>(
                            STR("GeneratedClass"))) {
                        if (*gen_cls_ptr != nullptr) {
                            return *gen_cls_ptr;
                        }
                    }
                }
            }
        }
    } catch (const std::exception& ex) {
        RC::Output::send<RC::LogLevel::Warning>(
            STR("[AstroneerArchipelago] AssetRegistry load failed for '{}': {}\n"),
            utf8_to_rc_string(asset_path),
            utf8_to_rc_string(ex.what()));
    } catch (...) {
    }

    return nullptr;
}

bool is_item_type_unlocked_for_game(RC::Unreal::UObject* game_state, RC::Unreal::UClass* item_class) {
    if (game_state == nullptr || item_class == nullptr) {
        return false;
    }
    auto* cdo = find_uobject(STR("/Script/Astro.Default__ResearchSystem"));
    auto* fn = find_ufunction(STR("/Script/Astro.ResearchSystem:IsItemTypeUnlockedForGame"));
    if (cdo == nullptr || fn == nullptr) {
        return false;
    }
    struct IsItemTypeUnlockedParams {
        RC::Unreal::UObject* GameState = nullptr;
        RC::Unreal::UClass* ItemType = nullptr;
        bool ReturnValue = false;
        std::uint8_t padding[16]{};
    };
    IsItemTypeUnlockedParams params{};
    params.GameState = game_state;
    params.ItemType = item_class;
    cdo->ProcessEvent(fn, &params);
    return params.ReturnValue;
}

template <typename WeakRefT>
void set_weak(WeakRefT& ref, RC::Unreal::UObject* obj) {
    RC::Unreal::FWeakObjectPtr w(obj);
    ref.index = w.ObjectIndex;
    ref.serial = w.ObjectSerialNumber;
}

template <typename WeakRefT>
RC::Unreal::UObject* get_weak(const WeakRefT& ref) {
    if (ref.index < 0) {
        return nullptr;
    }
    RC::Unreal::FWeakObjectPtr w;
    w.Set(ref.index, ref.serial);
    return w.Get();
}

struct ScopedBoolFlag {
    bool& flag;
    explicit ScopedBoolFlag(bool& f) : flag(f) { flag = true; }
    ~ScopedBoolFlag() { flag = false; }
};

struct alignas(16) Ue4Transform {
    float rx = 0.0f;
    float ry = 0.0f;
    float rz = 0.0f;
    float rw = 1.0f;
    float tx = 0.0f;
    float ty = 0.0f;
    float tz = 0.0f;
    float tpad = 0.0f;
    float sx = 1.0f;
    float sy = 1.0f;
    float sz = 1.0f;
    float spad = 0.0f;
};
static_assert(sizeof(Ue4Transform) == 48, "UE4 FTransform must be 48 bytes");

RC::Unreal::UObject* load_uobject_by_asset_path(const std::string& object_path) {
    if (object_path.empty()) {
        return nullptr;
    }
    const RC::StringType wide_path = utf8_to_rc_string(object_path);
    try {
        if (auto* found = RC::Unreal::UObjectGlobals::StaticFindObject(nullptr, nullptr, wide_path)) {
            return found;
        }
    } catch (...) {
    }

    try {
        auto* asset_registry = static_cast<RC::Unreal::UAssetRegistry*>(
            RC::Unreal::UAssetRegistryHelpers::GetAssetRegistry().ObjectPointer);
        if (asset_registry != nullptr) {
            const RC::Unreal::FName obj_fname(wide_path, RC::Unreal::FNAME_Add);
            RC::Unreal::FAssetData asset_data = asset_registry->GetAssetByObjectPath(obj_fname);
            const bool has_asset =
                (RC::Unreal::Version::IsAtMost(5, 0) && asset_data.ObjectPath().GetComparisonIndex() != 0) ||
                asset_data.PackageName().GetComparisonIndex() != 0;
            if (has_asset) {
                if (auto* loaded = RC::Unreal::UAssetRegistryHelpers::GetAsset(asset_data)) {
                    return loaded;
                }
            }
        }
    } catch (...) {
    }

    // Fallback for .pak mod assets not present in AssetRegistry.bin:
    // UKismetSystemLibrary::MakeSoftObjectPath -> Conv_SoftObjPathToSoftObjRef -> LoadAsset_Blocking
    try {
        auto* ksl = find_uobject(STR("/Script/Engine.Default__KismetSystemLibrary"));
        auto* make_path_fn = find_ufunction(STR("/Script/Engine.KismetSystemLibrary:MakeSoftObjectPath"));
        auto* to_ref_fn = find_ufunction(STR("/Script/Engine.KismetSystemLibrary:Conv_SoftObjPathToSoftObjRef"));
        auto* load_fn = find_ufunction(STR("/Script/Engine.KismetSystemLibrary:LoadAsset_Blocking"));
        if (ksl != nullptr && make_path_fn != nullptr && to_ref_fn != nullptr && load_fn != nullptr) {
            std::vector<std::uint8_t> path_buf(
                std::max<std::size_t>(static_cast<std::size_t>(make_path_fn->GetPropertiesSize()), 64), 0);
            auto* p_in = make_path_fn->FindProperty(RC::Unreal::FName(STR("PathString"), RC::Unreal::FNAME_Add));
            auto* p_ret = make_path_fn->FindProperty(RC::Unreal::FName(STR("ReturnValue"), RC::Unreal::FNAME_Add));
            if (p_in != nullptr && p_ret != nullptr) {
                RC::Unreal::FString fpath(wide_path.c_str());
                p_in->CopySingleValue(path_buf.data() + p_in->GetOffset_Internal(), &fpath);
                ksl->ProcessEvent(make_path_fn, path_buf.data());

                std::vector<std::uint8_t> ref_buf(
                    std::max<std::size_t>(static_cast<std::size_t>(to_ref_fn->GetPropertiesSize()), 128), 0);
                auto* r_in = to_ref_fn->FindProperty(RC::Unreal::FName(STR("SoftObjectPath"), RC::Unreal::FNAME_Add));
                auto* r_ret = to_ref_fn->FindProperty(RC::Unreal::FName(STR("ReturnValue"), RC::Unreal::FNAME_Add));
                if (r_in != nullptr && r_ret != nullptr) {
                    r_in->CopySingleValue(
                        ref_buf.data() + r_in->GetOffset_Internal(),
                        path_buf.data() + p_ret->GetOffset_Internal());
                    ksl->ProcessEvent(to_ref_fn, ref_buf.data());

                    std::vector<std::uint8_t> load_buf(
                        std::max<std::size_t>(static_cast<std::size_t>(load_fn->GetPropertiesSize()), 128), 0);
                    auto* l_in = load_fn->FindProperty(RC::Unreal::FName(STR("Asset"), RC::Unreal::FNAME_Add));
                    auto* l_ret = load_fn->FindProperty(RC::Unreal::FName(STR("ReturnValue"), RC::Unreal::FNAME_Add));
                    if (l_in != nullptr && l_ret != nullptr) {
                        l_in->CopySingleValue(
                            load_buf.data() + l_in->GetOffset_Internal(),
                            ref_buf.data() + r_ret->GetOffset_Internal());
                        ksl->ProcessEvent(load_fn, load_buf.data());

                        RC::Unreal::UObject* loaded_obj = nullptr;
                        std::memcpy(&loaded_obj, load_buf.data() + l_ret->GetOffset_Internal(), sizeof(loaded_obj));
                        if (loaded_obj != nullptr) {
                            return loaded_obj;
                        }
                    }
                }
            }
        }
    } catch (...) {
    }
    return nullptr;
}

// Builds an FText from a UTF-8 string with Astroneer's own UKismetTextLibrary::Conv_StringToText (via
// ProcessEvent) and copies it into `dest` through the destination FTextProperty (`dest_prop`), so the FText
// is constructed/assigned by the engine and never by hand.
bool convert_string_to_ftext_into(RC::Unreal::FProperty* dest_prop, void* dest, const std::string& utf8_value) {
    if (dest_prop == nullptr || dest == nullptr) {
        return false;
    }
    try {
        const RC::StringType wide = utf8_to_rc_string(utf8_value);
        auto* ktl = find_uobject(STR("/Script/Engine.Default__KismetTextLibrary"));
        auto* conv_fn = find_ufunction(STR("/Script/Engine.KismetTextLibrary:Conv_StringToText"));
        if (ktl == nullptr || conv_fn == nullptr) {
            return false;
        }
        std::vector<std::uint8_t> buf(
            std::max<std::size_t>(static_cast<std::size_t>(conv_fn->GetPropertiesSize()), 64), 0);
        auto* p_in = conv_fn->FindProperty(RC::Unreal::FName(STR("InString"), RC::Unreal::FNAME_Add));
        auto* p_ret = conv_fn->FindProperty(RC::Unreal::FName(STR("ReturnValue"), RC::Unreal::FNAME_Add));
        if (p_in == nullptr || p_ret == nullptr || p_ret->GetSize() != dest_prop->GetSize()) {
            return false;
        }
        RC::Unreal::FString fstr(wide.c_str());
        p_in->CopySingleValue(buf.data() + p_in->GetOffset_Internal(), &fstr);
        ktl->ProcessEvent(conv_fn, buf.data());
        dest_prop->CopySingleValue(dest, buf.data() + p_ret->GetOffset_Internal());
        return true;
    } catch (...) {
        return false;
    }
}

bool write_ftext_property_utf8(RC::Unreal::UObject* obj,
                               const RC::CharType* prop_name,
                               const std::string& utf8_value) {
    if (obj == nullptr || prop_name == nullptr) {
        return false;
    }
    try {
        auto* prop = obj->GetPropertyByNameInChain(prop_name);
        if (prop == nullptr) {
            return false;
        }
        void* dest = prop->ContainerPtrToValuePtr<void>(obj);
        if (dest == nullptr) {
            return false;
        }
        return convert_string_to_ftext_into(prop, dest, utf8_value);
    } catch (...) {
        return false;
    }
}

RC::Unreal::FProperty* find_fn_param(RC::Unreal::UFunction* fn, const RC::CharType* name) {
    if (fn == nullptr || name == nullptr) {
        return nullptr;
    }
    try {
        return fn->FindProperty(RC::Unreal::FName(name, RC::Unreal::FNAME_Add));
    } catch (...) {
        return nullptr;
    }
}

// Params buffer sized from the UFunction's reflected property layout.
std::vector<std::uint8_t> make_params_buffer(RC::Unreal::UFunction* fn) {
    const std::size_t size =
        fn != nullptr ? static_cast<std::size_t>(fn->GetPropertiesSize()) : static_cast<std::size_t>(0);
    return std::vector<std::uint8_t>(std::max<std::size_t>(size, 16), 0);
}

// Writes a POD value to a reflected param, verifying offset bounds and the reflected property size.
template <typename T>
bool write_fn_param(RC::Unreal::UFunction* fn, std::vector<std::uint8_t>& buf, const RC::CharType* name, const T& value) {
    auto* p = find_fn_param(fn, name);
    if (p == nullptr || static_cast<std::size_t>(p->GetSize()) != sizeof(T)) {
        return false;
    }
    const std::size_t off = static_cast<std::size_t>(p->GetOffset_Internal());
    if (off + sizeof(T) > buf.size()) {
        return false;
    }
    std::memcpy(buf.data() + off, &value, sizeof(T));
    return true;
}

template <typename T>
bool read_fn_param(RC::Unreal::UFunction* fn, const std::vector<std::uint8_t>& buf, const RC::CharType* name, T& out) {
    auto* p = find_fn_param(fn, name);
    if (p == nullptr || static_cast<std::size_t>(p->GetSize()) != sizeof(T)) {
        return false;
    }
    const std::size_t off = static_cast<std::size_t>(p->GetOffset_Internal());
    if (off + sizeof(T) > buf.size()) {
        return false;
    }
    std::memcpy(&out, buf.data() + off, sizeof(T));
    return true;
}

// Calls a no-arg UFunction returning FVector and reads ReturnValue via its reflected offset.
bool call_vector_return_fn(RC::Unreal::UObject* obj, const RC::CharType* fn_path, float& x, float& y, float& z) {
    if (obj == nullptr) {
        return false;
    }
    auto* fn = find_ufunction(fn_path);
    if (fn == nullptr) {
        return false;
    }
    auto* ret = find_fn_param(fn, STR("ReturnValue"));
    if (ret == nullptr || ret->GetSize() != static_cast<RC::Unreal::int32>(3 * sizeof(float))) {
        return false;
    }
    auto buf = make_params_buffer(fn);
    const std::size_t off = static_cast<std::size_t>(ret->GetOffset_Internal());
    if (off + 3 * sizeof(float) > buf.size()) {
        return false;
    }
    obj->ProcessEvent(fn, buf.data());
    float v[3]{};
    std::memcpy(v, buf.data() + off, sizeof(v));
    x = v[0];
    y = v[1];
    z = v[2];
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
}

// Reads an FString parameter from a UFunction param frame (hook Locals or a ProcessEvent buffer).
// Does not take ownership: the caller's frame still owns the string memory.
std::string read_fstring_param(RC::Unreal::UFunction* fn, const void* frame, const RC::CharType* name) {
    if (fn == nullptr || frame == nullptr) {
        return {};
    }
    try {
        auto* p = fn->FindProperty(RC::Unreal::FName(name, RC::Unreal::FNAME_Add));
        if (p == nullptr || p->GetSize() != static_cast<int32_t>(sizeof(RC::Unreal::FString))) {
            return {};
        }
        const auto* fs = reinterpret_cast<const RC::Unreal::FString*>(
            static_cast<const std::uint8_t*>(frame) + p->GetOffset_Internal());
        const RC::Unreal::TCHAR* chars = **fs;
        return chars != nullptr ? rc_string_to_utf8(RC::StringType(chars)) : std::string{};
    } catch (...) {
        return {};
    }
}

// Calls a no-arg UFunction returning a UObject* and reads ReturnValue via its reflected offset.
RC::Unreal::UObject* call_object_return_fn(RC::Unreal::UObject* obj, const RC::CharType* fn_path) {
    if (obj == nullptr) {
        return nullptr;
    }
    auto* fn = find_ufunction(fn_path);
    if (fn == nullptr) {
        return nullptr;
    }
    auto buf = make_params_buffer(fn);
    RC::Unreal::UObject* out = nullptr;
    if (find_fn_param(fn, STR("ReturnValue")) == nullptr) {
        return nullptr;
    }
    obj->ProcessEvent(fn, buf.data());
    read_fn_param(fn, buf, STR("ReturnValue"), out);
    return out;
}

bool is_live_object(RC::Unreal::UObject* obj) {
    if (obj == nullptr) {
        return false;
    }
    const auto flags = obj->GetObjectFlags();
    return (flags & RC::Unreal::RF_ClassDefaultObject) == 0 && (flags & RC::Unreal::RF_ArchetypeObject) == 0;
}

// Resolves a member of a struct-typed property (e.g. a UFunction struct param) through reflection.
RC::Unreal::FProperty* find_struct_member(RC::Unreal::FProperty* struct_prop, const RC::CharType* member_name) {
    if (struct_prop == nullptr || member_name == nullptr) {
        return nullptr;
    }
    try {
        auto* sp = RC::Unreal::CastField<RC::Unreal::FStructProperty>(struct_prop);
        if (sp == nullptr) {
            return nullptr;
        }
        RC::Unreal::UScriptStruct* st = sp->GetStruct();
        if (st == nullptr) {
            return nullptr;
        }
        return st->FindProperty(RC::Unreal::FName(member_name, RC::Unreal::FNAME_Add));
    } catch (...) {
        return nullptr;
    }
}

#endif

} // namespace

GameHooks::GameHooks(ApClient& client, LinkManager& links, const IdManifest* manifest)
    : client_(client), links_(links), manifest_(manifest) {}

GameHooks::~GameHooks() {
    uninstall_all();
}

void GameHooks::set_local_slot_name(std::string slot_name) {
    std::lock_guard<std::mutex> lock(mutex_);
    local_slot_name_ = std::move(slot_name);
}

bool GameHooks::install_all() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (installed_) {
        return true;
    }

    hooks_.clear();

#ifdef AP_USE_UE4SS_SDK
    ue4ss_hooks_.clear();

    RC::Output::send<RC::LogLevel::Default>(
        STR("[AstroneerArchipelago] Probing Astroneer UFunctions for hook registration...\n"));

    struct HookProbeSpec {
        HookCategory category;
        const char* short_name;
    };

    static constexpr HookProbeSpec kProbeSpecs[] = {
        {HookCategory::Bytes, "AuthorityGrantResearchPoints"},
        {HookCategory::Bytes, "BroadcastResearchPointBalanceChanged"},
        {HookCategory::Catalog, "ServerRequestUnlockItem"},
        {HookCategory::Gateways, "BP_TryActivateGateObject"},
        {HookCategory::Planets, "ClientPresentPlanetTravelNotification"},
        {HookCategory::Planets, "ClientNotifyPlayerMadeLandfall"},
        {HookCategory::Planets, "OnArrivedPlanet"},
        {HookCategory::Probes, "BroadcastUnlockedVintageProbesChanged"},
        {HookCategory::Probes, "AstroFindVintageProbe"},
        {HookCategory::Death, "KillAstroForEmergencyRespawn"},
        {HookCategory::Death, "ClientNotifyPlayerDeathBegin"},
        {HookCategory::Missions, "AuthorityCompleteMission"},
        {HookCategory::Missions, "AuthoritySetRewardClaimedMission"},
        {HookCategory::Missions, "MulticastNotifyMissionComplete"},
        {HookCategory::Missions, "MulticastNotifyRewardClamed"},
        {HookCategory::SaveLifecycle, "NotifyNewGameSetupComplete"},
        {HookCategory::SaveLifecycle, "OnNewGameInitiated"},
        {HookCategory::SaveLifecycle, "SetActiveSaveFileDescriptiveName"},
        {HookCategory::SaveLifecycle, "RenameSaveFile"},
        {HookCategory::SaveLifecycle, "DuplicateSaveFile"},
    };

    std::size_t hooked_count = 0;
    for (const auto& spec : kProbeSpecs) {
        if (probe_and_hook_function(spec.category, spec.short_name)) {
            ++hooked_count;
        }
    }

    RC::Output::send<RC::LogLevel::Default>(
        STR("[AstroneerArchipelago] Hook probe complete: {}/{} target UFunctions hooked ({} total bindings).\n"),
        hooked_count,
        std::size(kProbeSpecs),
        ue4ss_hooks_.size());

    installed_ = true;
    return true;
#else
    bool ok = true;
    ok &= install_catalog_hooks();
    ok &= install_mission_hooks();
    ok &= install_gateway_hooks();
    ok &= install_planet_hooks();
    ok &= install_probe_hooks();
    ok &= install_byte_hooks();
    ok &= install_notification_hooks();
    ok &= install_link_hooks();

    installed_ = ok;
    return ok;
#endif
}

void GameHooks::uninstall_all() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!installed_) {
        return;
    }

#ifdef AP_USE_UE4SS_SDK
    for (const auto& bound : ue4ss_hooks_) {
        if (bound.function != nullptr) {
            try {
                RC::Unreal::UObjectGlobals::UnregisterHook(bound.function, bound.callback_ids);
            } catch (const std::exception& ex) {
                RC::Output::send<RC::LogLevel::Warning>(
                    STR("[AstroneerArchipelago] Failed to unregister hook {}: {}\n"),
                    utf8_to_rc_string(bound.full_name),
                    utf8_to_rc_string(ex.what()));
            } catch (...) {
                RC::Output::send<RC::LogLevel::Warning>(
                    STR("[AstroneerArchipelago] Unknown error unregistering hook {}\n"),
                    utf8_to_rc_string(bound.full_name));
            }
        }
    }
    ue4ss_hooks_.clear();
#endif

    for (auto& hook : hooks_) {
        hook.installed = false;
    }
    hooks_.clear();
    installed_ = false;
}

std::vector<HookEntry> GameHooks::registered_hooks() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return hooks_;
}

void GameHooks::check_gateway_goal_completion(bool station_activated) {
    const auto sd = client_.slot_data();
    int cores_done = 0;
    int chambers_done = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (goal_sent_) {
            return;
        }
        cores_done = static_cast<int>(activated_core_planets_.size());
        for (const auto& kv : activated_chamber_counts_) {
            chambers_done += kv.second;
        }
    }

#ifdef AP_USE_UE4SS_SDK
    if (auto* gates_gs = find_live_instance(STR("GatesGameState"))) {
        try {
            if (auto* engines_ptr = gates_gs->GetValuePtrByPropertyNameInChain<std::int32_t>(
                    STR("TotalActivatedEngines"))) {
                cores_done = std::max(cores_done, static_cast<int>(*engines_ptr));
            }
            if (auto* chambers_ptr = gates_gs->GetValuePtrByPropertyNameInChain<std::int32_t>(
                    STR("TotalActivatedChambers"))) {
                chambers_done = std::max(chambers_done, static_cast<int>(*chambers_ptr));
            }
        } catch (...) {
        }
    }
#endif

    bool goal_reached = false;
    switch (sd.goal_type) {
        case GoalType::UnidentifiedSatellite:
            goal_reached = station_activated;
            break;
        case GoalType::CoreHunt:
            goal_reached = (cores_done >= sd.required_cores);
            break;
        case GoalType::GatewayNetwork:
            goal_reached = (cores_done >= 7) && (!sd.all_gateways_enabled || chambers_done >= 34);
            break;
    }

    if (goal_reached) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (goal_sent_) {
                return;
            }
            goal_sent_ = true;
        }
#ifdef AP_USE_UE4SS_SDK
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] Goal completed (goal_type={}, cores={}, chambers={}, station={})! Sending Goal Complete to Archipelago.\n"),
            static_cast<int>(sd.goal_type),
            cores_done,
            chambers_done,
            station_activated);
#endif
        client_.send_goal_complete();
    }
}

#ifdef AP_USE_UE4SS_SDK
std::int64_t GameHooks::query_current_research_point_balance() const {
    try {
        auto* pc = find_live_instance(STR("PlayController"));
        auto* cdo = find_uobject(STR("/Script/Astro.Default__ResearchSystem"));
        auto* fn = find_ufunction(STR("/Script/Astro.ResearchSystem:GetCurrentResearchPointBalance"));
        if (pc == nullptr || cdo == nullptr || fn == nullptr) {
            return 0;
        }
        struct GetBalanceParams {
            RC::Unreal::UObject* PlayerController = nullptr;
            float ReturnValue = 0.0f;
            std::uint8_t padding[16]{};
        };
        GetBalanceParams params{};
        params.PlayerController = pc;
        cdo->ProcessEvent(fn, &params);
        return params.ReturnValue > 0.0f ? static_cast<std::int64_t>(params.ReturnValue) : 0;
    } catch (...) {
        return 0;
    }
}

bool GameHooks::probe_and_hook_function(HookCategory category, const std::string& short_name) {
    const RC::StringType wide_name = utf8_to_rc_string(short_name);
    std::vector<RC::Unreal::UObject*> matches;

    try {
        RC::Unreal::UObjectGlobals::FindObjects(STR("Function"), wide_name.c_str(), matches);
    } catch (const std::exception& ex) {
        RC::Output::send<RC::LogLevel::Warning>(
            STR("[AstroneerArchipelago] Probe exception for '{}': {}\n"),
            wide_name,
            utf8_to_rc_string(ex.what()));
        hooks_.push_back(HookEntry{category, short_name, false});
        return false;
    } catch (...) {
        RC::Output::send<RC::LogLevel::Warning>(
            STR("[AstroneerArchipelago] Unknown probe exception for '{}'\n"),
            wide_name);
        hooks_.push_back(HookEntry{category, short_name, false});
        return false;
    }

    if (matches.empty()) {
        RC::Output::send<RC::LogLevel::Warning>(
            STR("[AstroneerArchipelago] UFunction not found during init probe: '{}'\n"),
            wide_name);
        hooks_.push_back(HookEntry{category, short_name, false});
        return false;
    }

    bool any_hooked = false;
    for (RC::Unreal::UObject* obj : matches) {
        if (obj == nullptr) {
            continue;
        }

        RC::StringType full_name_w;
        try {
            full_name_w = obj->GetFullName();
        } catch (...) {
            full_name_w = wide_name;
        }
        const std::string full_name_utf8 = rc_string_to_utf8(full_name_w);

        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] Discovered UFunction: {}\n"),
            full_name_w);

        auto* ufunc = static_cast<RC::Unreal::UFunction*>(obj);
        auto pre_cb = [](RC::Unreal::UnrealScriptFunctionCallableContext&, void*) {};
        auto post_cb = [this, category, short_name, full_name_w, ufunc](
                           RC::Unreal::UnrealScriptFunctionCallableContext& context,
                           void*) {
            try {
                // Save <-> AP session lock: gameplay hooks only act on the save bound to the session.
                if (category != HookCategory::SaveLifecycle && !session_active_.load()) {
                    return;
                }

                RC::StringType ctx_name = STR("<null>");
                if (context.Context != nullptr) {
                    ctx_name = context.Context->GetFullName();
                }

                RC::Output::send<RC::LogLevel::Verbose>(
                    STR("[AstroneerArchipelago] Hook fired: {} on {}\n"),
                    full_name_w,
                    ctx_name);

                switch (category) {
                    case HookCategory::Missions: {
                        // AAstroMissionsManager::AuthorityCompleteMission(const FName missionId)
                        // AAstroMissionsManager::AuthoritySetRewardClaimedMission(const FName missionId)
                        if (context.TheStack.Locals() == nullptr) {
                            break;
                        }
                        struct MissionIdParams {
                            RC::Unreal::FName missionId;
                        };
                        const auto& params = context.GetParams<MissionIdParams>();
                        const std::string mission_id = rc_string_to_utf8(params.missionId.ToString());
                        RC::Output::send<RC::LogLevel::Default>(
                            STR("[AstroneerArchipelago] Mission hook '{}' fired: missionId='{}'\n"),
                            utf8_to_rc_string(short_name),
                            utf8_to_rc_string(mission_id));

                        if (manifest_ != nullptr && manifest_->is_loaded() && !mission_id.empty()) {
                            if (const auto loc_id = manifest_->location_id_for_mission(mission_id)) {
                                RC::Output::send<RC::LogLevel::Default>(
                                    STR("[AstroneerArchipelago] Sending mission check: '{}' -> loc_id={}\n"),
                                    utf8_to_rc_string(mission_id),
                                    *loc_id);
                                on_mission_completed(*loc_id);
                            } else {
                                RC::Output::send<RC::LogLevel::Verbose>(
                                    STR("[AstroneerArchipelago] Mission '{}' not in manifest location table.\n"),
                                    utf8_to_rc_string(mission_id));
                            }
                        }
                        break;
                    }

                    case HookCategory::Planets: {
                        std::string planet_enum;

                        // 1. ClientNotifyPlayerMadeLandfall(const FText& PlayerName, EPlanetIdentifier planetID)
                        if (short_name == "ClientNotifyPlayerMadeLandfall" &&
                            context.TheStack.Locals() != nullptr && ufunc != nullptr) {
                            if (auto* prop = ufunc->FindProperty(
                                    RC::Unreal::FName(STR("planetID"), RC::Unreal::FNAME_Add))) {
                                const auto* locals =
                                    reinterpret_cast<const std::uint8_t*>(context.TheStack.Locals());
                                const std::uint8_t pid = locals[prop->GetOffset_Internal()];
                                planet_enum = planet_enum_from_id(pid);
                            }
                        }

                        // 2. ClientPresentPlanetTravelNotification(FAstroNotificationToastAuthoringData AuthoringData)
                        //    or OnArrivedPlanet(): query PlayController::GetLocalSolarBody()->PlanetIdentifier.
                        if (planet_enum.empty()) {
                            auto* solar_body = get_local_solar_body(context.Context);
                            planet_enum = resolve_planet_enum_from_solar_body(solar_body);
                        }

                        // 3. Fallback for ClientPresentPlanetTravelNotification: inspect ToastTitle/ToastText if present.
                        if (planet_enum.empty() && short_name == "ClientPresentPlanetTravelNotification" &&
                            context.TheStack.Locals() != nullptr && ufunc != nullptr) {
                            if (auto* auth_prop = ufunc->FindProperty(
                                    RC::Unreal::FName(STR("AuthoringData"), RC::Unreal::FNAME_Add))) {
                                const auto* base =
                                    reinterpret_cast<const std::uint8_t*>(context.TheStack.Locals()) +
                                    auth_prop->GetOffset_Internal();
                                // FAstroNotificationToastAuthoringData:
                                // offset 0: uint8 CustomBadgeColor, offset 8: UObject* ResourceObjectBadge,
                                // offset 16: FText ToastTitle, offset 40: FText ToastText
                                const auto* title = reinterpret_cast<const RC::Unreal::FText*>(base + 16);
                                const std::string title_str = rc_string_to_utf8(title->ToString());
                                planet_enum = infer_planet_enum_from_text(title_str);
                            }
                        }

                        RC::Output::send<RC::LogLevel::Default>(
                            STR("[AstroneerArchipelago] Planet hook '{}' fired: resolved planet='{}'\n"),
                            utf8_to_rc_string(short_name),
                            utf8_to_rc_string(planet_enum.empty() ? "<unknown>" : planet_enum));

                        if (!planet_enum.empty() && manifest_ != nullptr && manifest_->is_loaded()) {
                            if (const auto loc_id = manifest_->location_id_for_planet_landing(planet_enum)) {
                                RC::Output::send<RC::LogLevel::Default>(
                                    STR("[AstroneerArchipelago] Sending planet landing check: '{}' -> loc_id={}\n"),
                                    utf8_to_rc_string(planet_enum),
                                    *loc_id);
                                on_planet_landed(*loc_id);
                            }
                        }
                        break;
                    }

                    case HookCategory::Gateways: {
                        // UGateObjectSystem::BP_TryActivateGateObject(AActor* gateObjectActor) -> bool
                        if (context.TheStack.Locals() == nullptr) {
                            break;
                        }
                        struct TryActivateGateObjectParams {
                            RC::Unreal::UObject* gateObjectActor = nullptr;
                        };
                        const auto& params = context.GetParams<TryActivateGateObjectParams>();
                        if (params.gateObjectActor == nullptr) {
                            break;
                        }

                        if (context.RESULT_DECL != nullptr) {
                            const bool activated = *static_cast<const bool*>(context.RESULT_DECL);
                            if (!activated) {
                                RC::Output::send<RC::LogLevel::Verbose>(
                                    STR("[AstroneerArchipelago] BP_TryActivateGateObject returned false; skipping.\n"));
                                break;
                            }
                        }

                        const std::string actor_name = rc_string_to_utf8(params.gateObjectActor->GetFullName());
                        std::string class_name;
                        if (auto* cls = params.gateObjectActor->GetClassPrivate()) {
                            class_name = rc_string_to_utf8(cls->GetFullName());
                        }

                        const bool is_station =
                            contains_icase(class_name, "GateStation") || contains_icase(actor_name, "GateStation");
                        const bool is_core =
                            !is_station &&
                            (contains_icase(class_name, "GateEngine") || contains_icase(actor_name, "GateEngine"));
                        const bool is_chamber =
                            !is_station && !is_core &&
                            (contains_icase(class_name, "GateChamber") || contains_icase(actor_name, "GateChamber"));

                        std::string planet_enum;
                        if (!is_station) {
                            if (auto* body_ptr =
                                    params.gateObjectActor->GetValuePtrByPropertyNameInChain<RC::Unreal::UObject*>(
                                        STR("LocalSolarBody"))) {
                                if (*body_ptr != nullptr) {
                                    planet_enum = resolve_planet_enum_from_solar_body(*body_ptr);
                                }
                            }
                            if (planet_enum.empty()) {
                                planet_enum = infer_planet_enum_from_text(actor_name + " " + class_name);
                            }
                            if (planet_enum.empty()) {
                                planet_enum = resolve_planet_enum_from_solar_body(get_local_solar_body());
                            }
                        }

                        RC::Output::send<RC::LogLevel::Default>(
                            STR("[AstroneerArchipelago] Gateway activated: actor='{}', class='{}', planet='{}', station={}, core={}, chamber={}\n"),
                            utf8_to_rc_string(actor_name),
                            utf8_to_rc_string(class_name),
                            utf8_to_rc_string(planet_enum.empty() ? "<none>" : planet_enum),
                            is_station,
                            is_core,
                            is_chamber);

                        if (is_station) {
                            check_gateway_goal_completion(true);
                            break;
                        }

                        if (!planet_enum.empty() && manifest_ != nullptr && manifest_->is_loaded()) {
                            if (is_core) {
                                {
                                    std::lock_guard<std::mutex> lock(mutex_);
                                    activated_core_planets_.insert(planet_enum);
                                }
                                if (const auto loc_id = manifest_->location_id_for_gateway_core(planet_enum)) {
                                    RC::Output::send<RC::LogLevel::Default>(
                                        STR("[AstroneerArchipelago] Sending Gateway Engine (Core) check: '{}' -> loc_id={}\n"),
                                        utf8_to_rc_string(planet_enum),
                                        *loc_id);
                                    on_gateway_activated(*loc_id, true);
                                }
                            } else if (is_chamber) {
                                int chamber_num = 1;
                                {
                                    std::lock_guard<std::mutex> lock(mutex_);
                                    activated_first_chamber_planets_.insert(planet_enum);
                                    chamber_num = ++activated_chamber_counts_[planet_enum];
                                }
                                if (const auto first_id = manifest_->location_id_for_gateway_first(planet_enum)) {
                                    if (!client_.is_location_checked(*first_id)) {
                                        RC::Output::send<RC::LogLevel::Default>(
                                            STR("[AstroneerArchipelago] Sending First Gateway Chamber check: '{}' -> loc_id={}\n"),
                                            utf8_to_rc_string(planet_enum),
                                            *first_id);
                                        on_gateway_activated(*first_id, false);
                                    }
                                }
                                const auto sd = client_.slot_data();
                                if (sd.all_gateways_enabled) {
                                    const PlanetEntry* planet_info = manifest_->find_planet_by_enum(planet_enum);
                                    const int max_chambers = (planet_info != nullptr && planet_info->gateway_chambers > 0)
                                                                 ? planet_info->gateway_chambers
                                                                 : chamber_num;
                                    for (int idx = 1; idx <= max_chambers; ++idx) {
                                        if (const auto ch_id = manifest_->location_id_for_gateway_chamber(planet_enum, idx)) {
                                            if (!client_.is_location_checked(*ch_id)) {
                                                RC::Output::send<RC::LogLevel::Default>(
                                                    STR("[AstroneerArchipelago] Sending Gateway Chamber #{} check: '{}' -> loc_id={}\n"),
                                                    idx,
                                                    utf8_to_rc_string(planet_enum),
                                                    *ch_id);
                                                on_gateway_activated(*ch_id, false);
                                                break;
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        check_gateway_goal_completion(false);
                        break;
                    }

                    case HookCategory::Bytes: {
                        // UResearchSystem::AuthorityGrantResearchPoints(const UObject* WorldContextObject, int32 pointsToGrant, bool bInShouldSuppressNotification)
                        // or AAstroGameState/AAstroPlayerState::BroadcastResearchPointBalanceChanged()
                        std::int64_t effective_bytes = 0;
                        if (short_name == "AuthorityGrantResearchPoints" &&
                            context.TheStack.Locals() != nullptr) {
                            struct GrantResearchPointsHookParams {
                                RC::Unreal::UObject* WorldContextObject = nullptr;
                                std::int32_t pointsToGrant = 0;
                                bool bInShouldSuppressNotification = false;
                            };
                            const auto& params = context.GetParams<GrantResearchPointsHookParams>();
                            if (params.pointsToGrant > 0) {
                                std::lock_guard<std::mutex> lock(mutex_);
                                cumulative_bytes_ += params.pointsToGrant;
                                effective_bytes = cumulative_bytes_;
                            }
                        }

                        const std::int64_t live_balance = query_current_research_point_balance();
                        {
                            std::lock_guard<std::mutex> lock(mutex_);
                            if (live_balance > cumulative_bytes_) {
                                cumulative_bytes_ = live_balance;
                            }
                            effective_bytes = cumulative_bytes_;
                        }

                        if (effective_bytes > 0) {
                            on_bytes_changed(effective_bytes);
                        }
                        break;
                    }

                    case HookCategory::Catalog: {
                        // AAstroPlayerController::ServerRequestUnlockItem(TSubclassOf<UItemType> ItemTypeToUnlock, bool bAllowPlayFabBinding)
                        // Only our stand-ins are checks; every real blueprint unlocks exactly as in vanilla.
                        if (applying_remote_unlock_ || context.TheStack.Locals() == nullptr) {
                            break;
                        }
                        struct RequestUnlockItemParams {
                            RC::Unreal::UClass* ItemTypeToUnlock = nullptr;
                            bool bAllowPlayFabBinding = false;
                        };
                        const auto& params = context.GetParams<RequestUnlockItemParams>();
                        if (params.ItemTypeToUnlock == nullptr) {
                            break;
                        }
                        const std::string asset_path =
                            normalize_item_type_asset_path(rc_string_to_utf8(params.ItemTypeToUnlock->GetFullName()));
                        const auto loc_id = catalog_location_for_proxy(asset_path);
                        if (!loc_id) {
                            break;
                        }
                        if (client_.is_location_checked(*loc_id)) {
                            RC::Output::send<RC::LogLevel::Default>(
                                STR("[AstroneerArchipelago] Catalog location {} already checked; not re-sending.\n"),
                                *loc_id);
                        } else {
                            RC::Output::send<RC::LogLevel::Default>(
                                STR("[AstroneerArchipelago] Sending catalog check: loc_id={}\n"),
                                *loc_id);
                            on_catalog_purchase(*loc_id);
                            std::string body = "Sent check: " + catalog_location_display_name(*loc_id);
                            const std::string held = location_check_description(*loc_id);
                            const std::string prefix = "Archipelago Check: ";
                            if (held.rfind(prefix, 0) == 0) {
                                body += " (" + held.substr(prefix.size()) + ")";
                            }
                            present_toast_notification("Archipelago", body);
                        }
                        // The stand-in now counts as unlocked; sync on the next catalog tick. The game rebuilds
                        // the catalog after an unlock and falls back to the first entry: re-select this one.
                        set_weak(catalog_reselect_, params.ItemTypeToUnlock);
                        next_catalog_tick_ = {};
                        break;
                    }

                    case HookCategory::Probes: {
                        // AAstroGameState::BroadcastUnlockedVintageProbesChanged()
                        if (manifest_ == nullptr || !manifest_->is_loaded()) {
                            break;
                        }
                        auto* gs = find_live_instance(STR("AstroGameState"));
                        auto* character = find_possessed_astro_character();
                        auto* is_unlocked_fn = find_ufunction(STR("/Script/Astro.AstroGameState:IsProbeUnlocked"));
                        if (gs == nullptr || character == nullptr || is_unlocked_fn == nullptr) {
                            break;
                        }
                        struct IsProbeUnlockedParams {
                            RC::Unreal::UObject* Character = nullptr;
                            RC::Unreal::FName ProbeName;
                            bool ReturnValue = false;
                            std::uint8_t padding[16]{};
                        };
                        for (const auto& planet : manifest_->planets()) {
                            if (planet.probe_asset.empty()) {
                                continue;
                            }
                            const auto loc_id = manifest_->location_id_for_probe_asset(planet.probe_asset);
                            if (!loc_id || client_.is_location_checked(*loc_id)) {
                                continue;
                            }
                            const std::size_t slash_pos = planet.probe_asset.rfind('/');
                            const std::string asset_short = (slash_pos != std::string::npos)
                                                                ? planet.probe_asset.substr(slash_pos + 1)
                                                                : planet.probe_asset;
                            const std::string candidates[2] = {asset_short, planet.probe_name};
                            for (const auto& cand : candidates) {
                                if (cand.empty()) {
                                    continue;
                                }
                                IsProbeUnlockedParams p{};
                                p.Character = character;
                                p.ProbeName = RC::Unreal::FName(utf8_to_rc_string(cand), RC::Unreal::FNAME_Add);
                                gs->ProcessEvent(is_unlocked_fn, &p);
                                if (p.ReturnValue) {
                                    RC::Output::send<RC::LogLevel::Default>(
                                        STR("[AstroneerArchipelago] Probe unlocked: '{}' -> loc_id={}\n"),
                                        utf8_to_rc_string(planet.probe_name),
                                        *loc_id);
                                    on_probe_scanned(*loc_id);
                                    break;
                                }
                            }
                        }
                        break;
                    }

                    case HookCategory::Death: {
                        std::string slot_copy;
                        {
                            std::lock_guard<std::mutex> lock(mutex_);
                            slot_copy = local_slot_name_;
                        }
                        links_.on_local_death(client_, slot_copy, "Astroneer emergency respawn / death");
                        break;
                    }

                    case HookCategory::SaveLifecycle: {
                        const void* locals = context.TheStack.Locals();
                        SaveEvent ev{};
                        if (short_name == "NotifyNewGameSetupComplete" || short_name == "OnNewGameInitiated") {
                            ev.type = SaveEventType::NewGame;
                        } else if (short_name == "SetActiveSaveFileDescriptiveName") {
                            ev.type = SaveEventType::ActiveNameChanged;
                            ev.a = read_fstring_param(ufunc, locals, STR("newName"));
                        } else if (short_name == "RenameSaveFile" || short_name == "DuplicateSaveFile") {
                            ev.type = (short_name == "RenameSaveFile") ? SaveEventType::Renamed
                                                                       : SaveEventType::Duplicated;
                            ev.a = read_fstring_param(ufunc, locals, STR("CurrSaveName"));
                            ev.b = read_fstring_param(ufunc, locals, STR("newDescriptiveSaveName"));
                        } else {
                            break;
                        }
                        RC::Output::send<RC::LogLevel::Default>(
                            STR("[AstroneerArchipelago] Save lifecycle '{}' ('{}' -> '{}')\n"),
                            utf8_to_rc_string(short_name),
                            utf8_to_rc_string(ev.a),
                            utf8_to_rc_string(ev.b));
                        std::lock_guard<std::mutex> lock(mutex_);
                        save_events_.push_back(std::move(ev));
                        break;
                    }

                    case HookCategory::Notifications:
                    default:
                        break;
                }
            } catch (const std::exception& ex) {
                RC::Output::send<RC::LogLevel::Warning>(
                    STR("[AstroneerArchipelago] Exception inside hook '{}': {}\n"),
                    utf8_to_rc_string(short_name),
                    utf8_to_rc_string(ex.what()));
            } catch (...) {
                RC::Output::send<RC::LogLevel::Warning>(
                    STR("[AstroneerArchipelago] Unknown exception inside hook '{}'\n"),
                    utf8_to_rc_string(short_name));
            }
        };

        try {
            const auto ids = RC::Unreal::UObjectGlobals::RegisterHook(ufunc, pre_cb, post_cb, this);
            ue4ss_hooks_.push_back(RegisteredUe4ssHook{ufunc, ids, full_name_utf8});
            hooks_.push_back(HookEntry{category, full_name_utf8, true});
            any_hooked = true;
            RC::Output::send<RC::LogLevel::Verbose>(
                STR("[AstroneerArchipelago] Registered hook (pre={}, post={}) for {}\n"),
                ids.first,
                ids.second,
                full_name_w);
        } catch (const std::exception& ex) {
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[AstroneerArchipelago] RegisterHook failed for {}: {}\n"),
                full_name_w,
                utf8_to_rc_string(ex.what()));
            hooks_.push_back(HookEntry{category, full_name_utf8, false});
        } catch (...) {
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[AstroneerArchipelago] RegisterHook threw unknown exception for {}\n"),
                full_name_w);
            hooks_.push_back(HookEntry{category, full_name_utf8, false});
        }
    }

    return any_hooked;
}
#else
bool GameHooks::register_hook(HookCategory category, const std::string& ufunction_path) {
    HookEntry entry{category, ufunction_path, true};
    hooks_.push_back(std::move(entry));
    return true;
}

bool GameHooks::install_catalog_hooks() {
    bool ok = true;
    ok &= register_hook(HookCategory::Catalog, "/Script/Astro.AstroPlayerController:ServerRequestUnlockItem");
    return ok;
}

bool GameHooks::install_mission_hooks() {
    bool ok = true;
    ok &= register_hook(HookCategory::Missions, "/Script/Astro.AstroMissionsManager:AuthorityCompleteMission");
    ok &= register_hook(HookCategory::Missions, "/Script/Astro.AstroMissionsManager:AuthoritySetRewardClaimedMission");
    return ok;
}

bool GameHooks::install_gateway_hooks() {
    return register_hook(HookCategory::Gateways, "/Script/Astro.GateObjectSystem:BP_TryActivateGateObject");
}

bool GameHooks::install_planet_hooks() {
    bool ok = true;
    ok &= register_hook(HookCategory::Planets, "/Script/Astro.PlayController:ClientPresentPlanetTravelNotification");
    ok &= register_hook(HookCategory::Planets, "/Script/Astro.AstroPlayerController:ClientNotifyPlayerMadeLandfall");
    return ok;
}

bool GameHooks::install_probe_hooks() {
    bool ok = true;
    ok &= register_hook(HookCategory::Probes, "/Script/Astro.AstroCheatManager:AstroFindVintageProbe");
    ok &= register_hook(HookCategory::Probes, "/Script/Astro.AstroGameState:BroadcastUnlockedVintageProbesChanged");
    return ok;
}

bool GameHooks::install_byte_hooks() {
    bool ok = true;
    ok &= register_hook(HookCategory::Bytes, "/Script/Astro.AstroGameState:BroadcastResearchPointBalanceChanged");
    ok &= register_hook(HookCategory::Bytes, "/Script/Astro.ResearchSystem:AuthorityGrantResearchPoints");
    return ok;
}

bool GameHooks::install_notification_hooks() {
    return register_hook(HookCategory::Notifications, "/Game/Mods/Archipelago/ModActor:OnArchipelagoNotification");
}

bool GameHooks::install_link_hooks() {
    bool ok = true;
    ok &= register_hook(HookCategory::Death, "/Script/Astro.PlayController:KillAstroForEmergencyRespawn");
    return ok;
}
#endif

void GameHooks::on_catalog_purchase(std::int64_t location_id) {
    client_.send_location_check(location_id);
}

void GameHooks::on_mission_completed(std::int64_t location_id) {
    client_.send_location_check(location_id);
}

void GameHooks::on_gateway_activated(std::int64_t location_id, bool is_core) {
    (void)is_core;
    client_.send_location_check(location_id);
}

void GameHooks::on_planet_landed(std::int64_t location_id) {
    client_.send_location_check(location_id);
}

void GameHooks::on_probe_scanned(std::int64_t location_id) {
    client_.send_location_check(location_id);
}

void GameHooks::on_bytes_changed(std::int64_t total_bytes) {
    if (manifest_ == nullptr || !manifest_->is_loaded()) {
        return;
    }
    const auto sd = client_.slot_data();
    if (!sd.byte_milestones_enabled) {
        return;
    }

    std::vector<std::int64_t> reached;
    for (const auto& milestone : manifest_->byte_milestones()) {
        if (total_bytes >= milestone.threshold && !client_.is_location_checked(milestone.location_id)) {
            reached.push_back(milestone.location_id);
        }
    }
    if (!reached.empty()) {
#ifdef AP_USE_UE4SS_SDK
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] Byte milestones reached at {} bytes: sending {} location check(s).\n"),
            total_bytes,
            reached.size());
#endif
        client_.send_location_checks(reached);
    }
}

void GameHooks::show_notification(const std::string& title, const std::string& body) {
#ifdef AP_USE_UE4SS_SDK
    RC::Output::send<RC::LogLevel::Default>(
        STR("[{}] {}\n"),
        utf8_to_rc_string(title),
        utf8_to_rc_string(body));
#else
    (void)title;
    (void)body;
    (void)links_;
#endif
}

bool GameHooks::is_in_world() const {
#ifdef AP_USE_UE4SS_SDK
    // Require an active gameplay session (false on the main menu / title screen).
    auto* game_instance = find_live_instance(STR("AstroGameInstance"));
    auto* session_fn = find_ufunction(STR("/Script/Astro.AstroGameInstance:HasGameSessionStarted"));
    if (game_instance != nullptr && session_fn != nullptr) {
        struct HasSessionParams {
            bool ReturnValue = false;
            std::uint8_t padding[16]{};
        };
        HasSessionParams session_params{};
        game_instance->ProcessEvent(session_fn, &session_params);
        if (!session_params.ReturnValue) {
            return false;
        }
    }

    auto* pc = find_live_instance(STR("PlayController"));
    if (pc == nullptr) {
        return false;
    }
    auto* character = find_possessed_astro_character();
    if (character == nullptr) {
        return false;
    }
    return true;
#else
    return false;
#endif
}

bool GameHooks::grant_bytes(std::int32_t amount) {
    if (amount <= 0) {
        return false;
    }
#ifdef AP_USE_UE4SS_SDK
    try {
        auto* pc = find_live_instance(STR("PlayController"));
        auto* character = find_live_instance(STR("AstroCharacter"));
        if (pc == nullptr || character == nullptr) {
            return false;
        }
        auto* cdo = find_uobject(STR("/Script/Astro.Default__ResearchSystem"));
        auto* fn = find_ufunction(STR("/Script/Astro.ResearchSystem:AuthorityGrantResearchPoints"));
        if (cdo == nullptr || fn == nullptr) {
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[AstroneerArchipelago] grant_bytes failed: ResearchSystem CDO or UFunction missing.\n"));
            return false;
        }

        struct GrantResearchPointsParams {
            RC::Unreal::UObject* WorldContextObject = nullptr;
            std::int32_t pointsToGrant = 0;
            bool bInShouldSuppressNotification = false;
            bool ReturnValue = false;
            std::uint8_t padding[16]{};
        };
        GrantResearchPointsParams params{};
        params.WorldContextObject = pc;
        params.pointsToGrant = amount;
        params.bInShouldSuppressNotification = false;

        cdo->ProcessEvent(fn, &params);
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] Granted +{} Bytes in-game (ReturnValue={}).\n"),
            amount,
            params.ReturnValue);
        return true;
    } catch (const std::exception& ex) {
        RC::Output::send<RC::LogLevel::Warning>(
            STR("[AstroneerArchipelago] Exception in grant_bytes: {}\n"),
            utf8_to_rc_string(ex.what()));
        return false;
    } catch (...) {
        return false;
    }
#else
    return false;
#endif
}

bool GameHooks::unlock_item_blueprint(const std::string& asset_path) {
    if (asset_path.empty()) {
        return false;
    }
#ifdef AP_USE_UE4SS_SDK
    try {
        auto* pc = find_live_instance(STR("PlayController"));
        auto* game_state = find_live_instance(STR("AstroGameState"));
        if (pc == nullptr || game_state == nullptr) {
            return false;
        }

        RC::Unreal::UClass* item_class = load_item_type_class(asset_path);
        if (item_class == nullptr) {
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[AstroneerArchipelago] unlock_item_blueprint failed: could not find/load UClass for '{}'\n"),
                utf8_to_rc_string(asset_path));
            return false;
        }

        if (is_item_type_unlocked_for_game(game_state, item_class)) {
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Blueprint '{}' is already unlocked.\n"),
                utf8_to_rc_string(asset_path));
            return true;
        }

        ScopedBoolFlag remote_guard(applying_remote_unlock_);

        // Primary path: AAstroGameState::GetRewardSystem() -> URewardSystem::GrantDurable(TSubclassOf<UItemType>)
        // Grants the blueprint directly without consuming player Bytes.
        bool invoked_any = false;
        bool grant_durable_ret = false;
        if (auto* get_reward_sys_fn = find_ufunction(STR("/Script/Astro.AstroGameState:GetRewardSystem"))) {
            struct GetRewardSystemParams {
                RC::Unreal::UObject* ReturnValue = nullptr;
                std::uint8_t padding[16]{};
            };
            GetRewardSystemParams rs_params{};
            game_state->ProcessEvent(get_reward_sys_fn, &rs_params);
            if (rs_params.ReturnValue != nullptr) {
                if (auto* grant_fn = find_ufunction(STR("/Script/Astro.RewardSystem:GrantDurable"))) {
                    struct GrantDurableParams {
                        RC::Unreal::UClass* itemToUnlock = nullptr;
                        bool ReturnValue = false;
                        std::uint8_t padding[16]{};
                    };
                    GrantDurableParams gd_params{};
                    gd_params.itemToUnlock = item_class;
                    rs_params.ReturnValue->ProcessEvent(grant_fn, &gd_params);
                    invoked_any = true;
                    grant_durable_ret = gd_params.ReturnValue;
                    RC::Output::send<RC::LogLevel::Default>(
                        STR("[AstroneerArchipelago] Invoked URewardSystem::GrantDurable('{}') -> ReturnValue={}\n"),
                        utf8_to_rc_string(asset_path),
                        grant_durable_ret);
                }
            }
        }

        bool unlocked_now = is_item_type_unlocked_for_game(game_state, item_class);

        // Primary catalog unlock path: add directly to AAstroGameState::UnlockedItemTypes & KnownItemTypes
        // and broadcast changes (bypasses Byte cost while triggering native catalog/printer UI updates).
        if (!unlocked_now) {
            auto append_unique_class = [&](const RC::CharType* prop_name) -> bool {
                auto* arr = game_state->GetValuePtrByPropertyNameInChain<RC::Unreal::TArray<RC::Unreal::UClass*>>(prop_name);
                if (arr == nullptr) {
                    return false;
                }
                for (int32_t i = 0; i < arr->Num(); ++i) {
                    if ((*arr)[i] == item_class) {
                        return true;
                    }
                }
                arr->Add(item_class);
                return true;
            };

            const bool added_unlocked = append_unique_class(STR("UnlockedItemTypes"));
            const bool added_known = append_unique_class(STR("KnownItemTypes"));
            if (added_unlocked) {
                if (auto* bcast_u = find_ufunction(STR("/Script/Astro.AstroGameState:BroadcastUnlockedItemsChanged"))) {
                    game_state->ProcessEvent(bcast_u, nullptr);
                }
            }
            if (added_known) {
                if (auto* bcast_k = find_ufunction(STR("/Script/Astro.AstroGameState:BroadcastKnownItemsChanged"))) {
                    game_state->ProcessEvent(bcast_k, nullptr);
                }
            }

            invoked_any = invoked_any || added_unlocked || added_known;
            unlocked_now = is_item_type_unlocked_for_game(game_state, item_class);
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Updated AstroGameState UnlockedItemTypes={} KnownItemTypes={} for '{}' -> unlocked={}\n"),
                added_unlocked,
                added_known,
                utf8_to_rc_string(asset_path),
                unlocked_now);
        }

        if (unlocked_now || grant_durable_ret) {
            // Missions with "unlock <blueprint>" objectives (Advanced Explorer Kit) listen for this event,
            // which a direct unlock does not raise. AAstroMissionsManager::AuthorityRaiseMissionEvent(
            // ObjectiveType, TargetType, SecondaryTargetType, Count, Planet, CustomTag).
            constexpr std::uint8_t kObjectiveCatalogUnlock = 17;  // EAstroMissionObjectiveType::CatalogUnlock
            if (auto* missions = find_live_instance(STR("AstroMissionsManager"))) {
                if (auto* raise_fn = find_ufunction(STR("/Script/Astro.AstroMissionsManager:AuthorityRaiseMissionEvent"))) {
                    auto buf = make_params_buffer(raise_fn);
                    const bool ok = write_fn_param(raise_fn, buf, STR("ObjectiveType"), kObjectiveCatalogUnlock) &&
                                    write_fn_param(raise_fn, buf, STR("TargetType"), item_class) &&
                                    write_fn_param(raise_fn, buf, STR("Count"), 1.0f);
                    if (ok) {
                        missions->ProcessEvent(raise_fn, buf.data());
                    }
                }
            }
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Successfully unlocked blueprint '{}'.\n"),
                utf8_to_rc_string(asset_path));
            return true;
        }

        if (invoked_any) {
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[AstroneerArchipelago] Unlock UFunctions invoked for '{}', but IsItemTypeUnlockedForGame returned false.\n"),
                utf8_to_rc_string(asset_path));
            return true;
        }

        RC::Output::send<RC::LogLevel::Warning>(
            STR("[AstroneerArchipelago] No unlock UFunction available for '{}'.\n"),
            utf8_to_rc_string(asset_path));
        return false;
    } catch (const std::exception& ex) {
        RC::Output::send<RC::LogLevel::Warning>(
            STR("[AstroneerArchipelago] Exception in unlock_item_blueprint('{}'): {}\n"),
            utf8_to_rc_string(asset_path),
            utf8_to_rc_string(ex.what()));
        return false;
    } catch (...) {
        return false;
    }
#else
    return false;
#endif
}

bool GameHooks::kill_local_player() {
#ifdef AP_USE_UE4SS_SDK
    try {
        auto* pc = find_live_instance(STR("PlayController"));
        auto* fn = find_ufunction(STR("/Script/Astro.PlayController:KillAstroForEmergencyRespawn"));
        if (pc == nullptr || fn == nullptr) {
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[AstroneerArchipelago] kill_local_player skipped: PlayController or UFunction missing.\n"));
            return false;
        }
        pc->ProcessEvent(fn, nullptr);
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] Executed KillAstroForEmergencyRespawn for DeathLink.\n"));
        return true;
    } catch (const std::exception& ex) {
        RC::Output::send<RC::LogLevel::Warning>(
            STR("[AstroneerArchipelago] Exception in kill_local_player: {}\n"),
            utf8_to_rc_string(ex.what()));
        return false;
    } catch (...) {
        return false;
    }
#else
    return false;
#endif
}

void GameHooks::set_session_active(bool active) {
    const bool was = session_active_.exchange(active);
#ifdef AP_USE_UE4SS_SDK
    if (was != active) {
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] AP session {} for this save.\n"),
            active ? STR("ACTIVE") : STR("inactive"));
    }
#else
    (void)was;
#endif
}

void GameHooks::reset_session_state() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        activated_core_planets_.clear();
        activated_first_chamber_planets_.clear();
        activated_chamber_counts_.clear();
        cumulative_bytes_ = 0;
        goal_sent_ = false;
    }
    restore_catalogs();
    restore_vanilla_mission_rewards();
}

namespace {
std::string read_fname_member(RC::Unreal::FProperty* prop, const void* container) {
    if (prop == nullptr || container == nullptr) {
        return {};
    }
    const auto* name = prop->ContainerPtrToValuePtr<RC::Unreal::FName>(const_cast<void*>(container));
    return name != nullptr ? rc_string_to_utf8(name->ToString()) : std::string{};
}
} // namespace

bool GameHooks::mission_keeps_vanilla_rewards(const std::string& mission_id) const {
    // Only missions that are Archipelago checks in this seed lose their vanilla rewards (their item reward
    // is a Care Package item in the pool). Planetfall, quest-item missions and missions the seed does not
    // include (e.g. Snail missions turned off) stay vanilla.
    if (manifest_ == nullptr || !manifest_->is_loaded() || manifest_->keeps_vanilla_rewards(mission_id)) {
        return true;
    }
    const auto loc = manifest_->location_id_for_mission(mission_id);
    return !loc || !client_.has_location(*loc);
}

int GameHooks::suppress_vanilla_mission_rewards() {
    // Every randomized mission is an Archipelago check whose reward is the AP item at that location, so
    // its vanilla item rewards (Rewards, now a "Care Package: <mission>" item in the pool) and blueprint
    // rewards (ResearchRewards) are removed and the scouted AP item is written into its description.
    // Byte rewards stay. See mission_keeps_vanilla_rewards() for the missions left untouched.
    //
    // Three copies exist: the global UAstroMissionDataAsset::MissionsData (new worlds copy it), the per-world
    // AAstroMissionsManager::AllMissions (what the game grants from) and each mission log row's
    // MissionPanelEntry_C::Mission (what the details pane shows).
    // The global copies are saved and put back by restore_vanilla_mission_rewards().
#ifdef AP_USE_UE4SS_SDK
    using namespace RC::Unreal;
    int changed = 0;
    std::unordered_map<std::string, std::string> annotated;  // mission id -> description with the check text
    try {
        // 1. Global data assets.
        std::vector<UObject*> assets;
        UObjectGlobals::FindAllOf(STR("AstroMissionDataAsset"), assets);
        for (UObject* asset : assets) {
            if (asset == nullptr || (asset->GetObjectFlags() & RF_ClassDefaultObject) != 0) {
                continue;
            }
            auto* list_prop = CastField<FArrayProperty>(asset->GetPropertyByNameInChain(STR("MissionsData")));
            auto* elem_prop = list_prop != nullptr ? CastField<FStructProperty>(list_prop->GetInner()) : nullptr;
            if (elem_prop == nullptr || elem_prop->GetStruct() == nullptr) {
                continue;
            }
            UStruct* mission_struct = elem_prop->GetStruct().Get();
            auto* id_prop = mission_struct->FindProperty(FName(STR("missionId"), FNAME_Add));
            auto* rewards_prop = CastField<FMapProperty>(mission_struct->FindProperty(FName(STR("Rewards"), FNAME_Add)));
            auto* research_prop =
                CastField<FArrayProperty>(mission_struct->FindProperty(FName(STR("ResearchRewards"), FNAME_Add)));
            auto* desc_prop = mission_struct->FindProperty(FName(STR("Decription"), FNAME_Add));  // sic
            if (id_prop == nullptr || rewards_prop == nullptr || research_prop == nullptr) {
                continue;
            }
            auto* list = list_prop->ContainerPtrToValuePtr<FScriptArray>(asset);
            const int32 stride = elem_prop->GetSize();
            auto* base = static_cast<std::uint8_t*>(list->GetData());
            const WeakRef asset_ref = [&] { WeakRef r; set_weak(r, asset); return r; }();

            for (int32 i = 0; i < list->Num(); ++i) {
                std::uint8_t* mission = base + i * stride;
                const std::string mission_id = read_fname_member(id_prop, mission);
                if (mission_id.empty() || mission_keeps_vanilla_rewards(mission_id)) {
                    continue;
                }
                const auto key = std::make_pair(asset_ref.index, i);
                auto it = saved_mission_rewards_.find(key);
                if (it == saved_mission_rewards_.end()) {
                    SavedMissionReward saved{};
                    saved.asset = asset_ref;
                    saved.index = i;
                    // Rewards (TMap) and ResearchRewards (TArray): move the original bytes out and leave
                    // engine-initialized empty containers behind. UE containers are bitwise relocatable.
                    const auto map_size = static_cast<std::size_t>(rewards_prop->GetSize());
                    auto* rewards = rewards_prop->ContainerPtrToValuePtr<std::uint8_t>(mission);
                    saved.rewards.assign(rewards, rewards + map_size);
                    rewards_prop->InitializeValue(rewards);
                    auto* research = research_prop->ContainerPtrToValuePtr<std::uint8_t>(mission);
                    saved.research.assign(research, research + sizeof(FScriptArray));
                    research_prop->InitializeValue(research);
                    // Description: keep a real (ref-counted) copy of the original FText for restoring.
                    if (desc_prop != nullptr) {
                        saved.description.resize(static_cast<std::size_t>(desc_prop->GetSize()));
                        desc_prop->InitializeValue(saved.description.data());
                        desc_prop->CopySingleValue(saved.description.data(),
                                                   desc_prop->ContainerPtrToValuePtr<void>(mission));
                        saved.original_description =
                            rc_string_to_utf8(reinterpret_cast<const FText*>(saved.description.data())->ToString());
                    }
                    it = saved_mission_rewards_.emplace(key, std::move(saved)).first;
                    ++changed;
                }
                // Mission log text: what this check holds (updates once scouting info arrives).
                if (desc_prop != nullptr && manifest_ != nullptr && manifest_->is_loaded()) {
                    if (const auto loc = manifest_->location_id_for_mission(mission_id)) {
                        const std::string check = location_check_description(*loc);
                        if (check != it->second.annotation) {
                            std::string text = it->second.original_description;
                            text += text.empty() ? check : ("\n\n" + check);
                            if (convert_string_to_ftext_into(desc_prop, desc_prop->ContainerPtrToValuePtr<void>(mission),
                                                             text)) {
                                it->second.annotation = check;
                            }
                        }
                        const std::string& orig = it->second.original_description;
                        annotated[mission_id] = orig.empty() ? check : (orig + "\n\n" + check);
                    }
                }
            }
        }

        // 2. Live per-world manager copy (rebuilt with each world, so no restore needed).
        std::vector<UObject*> managers;
        UObjectGlobals::FindAllOf(STR("AstroMissionsManager"), managers);
        for (UObject* mgr : managers) {
            if (mgr == nullptr || (mgr->GetObjectFlags() & (RF_ClassDefaultObject | RF_ArchetypeObject)) != 0) {
                continue;
            }
            auto* all_prop = CastField<FMapProperty>(mgr->GetPropertyByNameInChain(STR("AllMissions")));
            auto* value_prop = all_prop != nullptr ? CastField<FStructProperty>(all_prop->GetValueProp()) : nullptr;
            if (value_prop != nullptr && value_prop->GetStruct() != nullptr) {
                UStruct* mission_struct = value_prop->GetStruct().Get();
                auto* rewards_prop =
                    CastField<FMapProperty>(mission_struct->FindProperty(FName(STR("Rewards"), FNAME_Add)));
                auto* research_prop =
                    CastField<FArrayProperty>(mission_struct->FindProperty(FName(STR("ResearchRewards"), FNAME_Add)));
                auto* mgr_desc_prop = mission_struct->FindProperty(FName(STR("Decription"), FNAME_Add));  // sic
                if (rewards_prop != nullptr && research_prop != nullptr) {
                    auto* missions = all_prop->ContainerPtrToValuePtr<FScriptMap>(mgr);
                    const FScriptMapLayout& layout = all_prop->GetMapLayout();
                    const FScriptMapLayout& rewards_layout = rewards_prop->GetMapLayout();
                    for (int32 i = 0; i < missions->GetMaxIndex(); ++i) {
                        if (!missions->IsValidIndex(i)) {
                            continue;
                        }
                        auto* pair = static_cast<std::uint8_t*>(missions->GetData(i, layout));
                        const auto* key = reinterpret_cast<const FName*>(pair);  // TPair key at offset 0
                        const std::string mission_id = rc_string_to_utf8(key->ToString());
                        if (mission_keeps_vanilla_rewards(mission_id)) {
                            continue;
                        }
                        std::uint8_t* mission = pair + layout.ValueOffset;
                        bool touched = false;
                        if (mgr_desc_prop != nullptr) {
                            if (auto a = annotated.find(mission_id); a != annotated.end()) {
                                void* desc = mgr_desc_prop->ContainerPtrToValuePtr<void>(mission);
                                const std::string current =
                                    rc_string_to_utf8(reinterpret_cast<const FText*>(desc)->ToString());
                                if (current != a->second) {
                                    convert_string_to_ftext_into(mgr_desc_prop, desc, a->second);
                                }
                            }
                        }
                        auto* rewards = rewards_prop->ContainerPtrToValuePtr<FScriptMap>(mission);
                        if (rewards->Num() > 0) {
                            rewards->Empty(0, rewards_layout);  // TSubclassOf/int32: trivially destructible
                            touched = true;
                        }
                        auto* research = research_prop->ContainerPtrToValuePtr<TArray<UClass*>>(mission);
                        if (research->Num() > 0) {
                            for (int32 j = research->Num() - 1; j >= 0; --j) {
                                research->RemoveAt(j);
                            }
                            touched = true;
                        }
                        if (touched) {
                            ++changed;
                        }
                    }
                }
            }
        }

        // 3. Mission log rows (MissionPanelEntry_C::Mission): each row widget keeps its own copy, made when the
        //    panel was built (at world load, before the session activated). The details pane reads it.
        std::vector<UObject*> rows;
        UObjectGlobals::FindAllOf(STR("MissionPanelEntry_C"), rows);
        int rows_changed = 0;
        for (UObject* row : rows) {
            if (row == nullptr || (row->GetObjectFlags() & (RF_ClassDefaultObject | RF_ArchetypeObject)) != 0) {
                continue;
            }
            auto* mission_prop = CastField<FStructProperty>(row->GetPropertyByNameInChain(STR("Mission")));
            if (mission_prop == nullptr || mission_prop->GetStruct() == nullptr) {
                continue;
            }
            UStruct* mission_struct = mission_prop->GetStruct().Get();
            auto* id_prop = mission_struct->FindProperty(FName(STR("missionId"), FNAME_Add));
            auto* rewards_prop = CastField<FMapProperty>(mission_struct->FindProperty(FName(STR("Rewards"), FNAME_Add)));
            auto* research_prop =
                CastField<FArrayProperty>(mission_struct->FindProperty(FName(STR("ResearchRewards"), FNAME_Add)));
            auto* desc_prop = mission_struct->FindProperty(FName(STR("Decription"), FNAME_Add));  // sic
            if (id_prop == nullptr || rewards_prop == nullptr || research_prop == nullptr) {
                continue;
            }
            auto* mission = static_cast<std::uint8_t*>(mission_prop->ContainerPtrToValuePtr<void>(row));
            const std::string mission_id = read_fname_member(id_prop, mission);
            if (mission_id.empty() || mission_keeps_vanilla_rewards(mission_id)) {
                continue;
            }
            bool touched = false;
            auto* rewards = rewards_prop->ContainerPtrToValuePtr<FScriptMap>(mission);
            if (rewards->Num() > 0) {
                rewards->Empty(0, rewards_prop->GetMapLayout());  // TSubclassOf/int32: trivially destructible
                touched = true;
            }
            auto* research = research_prop->ContainerPtrToValuePtr<TArray<UClass*>>(mission);
            if (research->Num() > 0) {
                for (int32 j = research->Num() - 1; j >= 0; --j) {
                    research->RemoveAt(j);
                }
                touched = true;
            }
            if (desc_prop != nullptr) {
                if (auto a = annotated.find(mission_id); a != annotated.end()) {
                    void* desc = desc_prop->ContainerPtrToValuePtr<void>(mission);
                    if (rc_string_to_utf8(reinterpret_cast<const FText*>(desc)->ToString()) != a->second) {
                        convert_string_to_ftext_into(desc_prop, desc, a->second);
                        touched = true;
                    }
                }
            }
            rows_changed += touched ? 1 : 0;
        }
        if (rows_changed > 0) {
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Updated {} mission log row(s) to show their Archipelago check.\n"),
                rows_changed);
        }
        if (changed > 0) {
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Replaced vanilla rewards on {} mission entr(y/ies) with their Archipelago check (Planetfall and Byte rewards kept).\n"),
                changed);
        }
        return changed;
    } catch (const std::exception& ex) {
        RC::Output::send<RC::LogLevel::Warning>(
            STR("[AstroneerArchipelago] suppress_vanilla_mission_rewards failed: {}\n"),
            utf8_to_rc_string(ex.what()));
        return -1;
    } catch (...) {
        return -1;
    }
#else
    return -1;
#endif
}

void GameHooks::restore_vanilla_mission_rewards() {
#ifdef AP_USE_UE4SS_SDK
    using namespace RC::Unreal;
    std::size_t restored = 0;
    for (auto& [key, saved] : saved_mission_rewards_) {
        (void)key;
        try {
            UObject* asset = get_weak(saved.asset);
            auto* list_prop =
                asset != nullptr ? CastField<FArrayProperty>(asset->GetPropertyByNameInChain(STR("MissionsData"))) : nullptr;
            auto* elem_prop = list_prop != nullptr ? CastField<FStructProperty>(list_prop->GetInner()) : nullptr;
            UStruct* mission_struct = elem_prop != nullptr ? elem_prop->GetStruct().Get() : nullptr;
            auto* desc_prop =
                mission_struct != nullptr ? mission_struct->FindProperty(FName(STR("Decription"), FNAME_Add)) : nullptr;
            if (mission_struct == nullptr) {
                if (desc_prop != nullptr && !saved.description.empty()) {
                    desc_prop->DestroyValue(saved.description.data());
                }
                continue;  // asset unloaded; nothing to put back
            }
            auto* rewards_prop = mission_struct->FindProperty(FName(STR("Rewards"), FNAME_Add));
            auto* research_prop = mission_struct->FindProperty(FName(STR("ResearchRewards"), FNAME_Add));
            auto* list = list_prop->ContainerPtrToValuePtr<FScriptArray>(asset);
            if (rewards_prop == nullptr || research_prop == nullptr || saved.index >= list->Num()) {
                continue;
            }
            std::uint8_t* mission = static_cast<std::uint8_t*>(list->GetData()) + saved.index * elem_prop->GetSize();
            // The placeholders we left are empty containers without allocations: overwrite them.
            std::memcpy(rewards_prop->ContainerPtrToValuePtr<void>(mission), saved.rewards.data(), saved.rewards.size());
            std::memcpy(research_prop->ContainerPtrToValuePtr<void>(mission), saved.research.data(), saved.research.size());
            if (desc_prop != nullptr && !saved.description.empty()) {
                desc_prop->CopySingleValue(desc_prop->ContainerPtrToValuePtr<void>(mission), saved.description.data());
                desc_prop->DestroyValue(saved.description.data());
            }
            ++restored;
        } catch (...) {
        }
    }
    saved_mission_rewards_.clear();
    if (restored > 0) {
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] Restored vanilla rewards and descriptions on {} mission data entr(y/ies).\n"),
            restored);
    }
#endif
}

void GameHooks::log_unlocked_item_types(const std::string& context) const {
#ifdef AP_USE_UE4SS_SDK
    try {
        auto* gs = find_live_instance(STR("AstroGameState"));
        if (gs == nullptr) {
            return;
        }
        auto* arr = gs->GetValuePtrByPropertyNameInChain<RC::Unreal::TArray<RC::Unreal::UClass*>>(
            STR("UnlockedItemTypes"));
        if (arr == nullptr) {
            return;
        }
        std::vector<std::string> paths;
        for (int32_t i = 0; i < arr->Num(); ++i) {
            if (RC::Unreal::UClass* cls = (*arr)[i]) {
                paths.push_back(normalize_item_type_asset_path(rc_string_to_utf8(cls->GetFullName())));
            }
        }
        std::sort(paths.begin(), paths.end());
        RC::Output::send<RC::LogLevel::Default>(
            STR("[AstroneerArchipelago] UnlockedItemTypes ({}): {} entries\n"),
            utf8_to_rc_string(context),
            paths.size());
        for (const auto& path : paths) {
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago]   unlocked: {}\n"),
                utf8_to_rc_string(path));
        }
    } catch (...) {
    }
#else
    (void)context;
#endif
}

std::vector<SaveEvent> GameHooks::take_save_events() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<SaveEvent> out;
    out.swap(save_events_);
    return out;
}

std::string GameHooks::active_save_name() const {
#ifdef AP_USE_UE4SS_SDK
    try {
        auto* gi = find_live_instance(STR("AstroGameInstance"));
        auto* fn = find_ufunction(STR("/Script/Astro.AstroGameInstance:GetActiveSaveFileDescriptiveName"));
        if (gi == nullptr || fn == nullptr) {
            return {};
        }
        auto* ret = fn->FindProperty(RC::Unreal::FName(STR("ReturnValue"), RC::Unreal::FNAME_Add));
        if (ret == nullptr || ret->GetSize() != static_cast<int32_t>(sizeof(RC::Unreal::FString))) {
            return {};
        }
        auto buf = make_params_buffer(fn);
        gi->ProcessEvent(fn, buf.data());
        auto* fs = reinterpret_cast<RC::Unreal::FString*>(buf.data() + ret->GetOffset_Internal());
        const RC::Unreal::TCHAR* chars = **fs;
        std::string out = chars != nullptr ? rc_string_to_utf8(RC::StringType(chars)) : std::string{};
        std::destroy_at(fs);  // we own the returned string: free it with the engine allocator
        return out;
    } catch (...) {
        return {};
    }
#else
    return {};
#endif
}

bool GameHooks::is_new_game_dropship_active() const {
#ifdef AP_USE_UE4SS_SDK
    try {
        auto* gs = find_live_instance(STR("AstroGameState"));
        auto* fn = find_ufunction(STR("/Script/Astro.AstroGameState:GetIsNewGameDropshipSequenceActive"));
        if (gs == nullptr || fn == nullptr || find_fn_param(fn, STR("ReturnValue")) == nullptr) {
            return false;
        }
        auto buf = make_params_buffer(fn);
        gs->ProcessEvent(fn, buf.data());
        bool active = false;
        read_fn_param(fn, buf, STR("ReturnValue"), active);
        return active;
    } catch (...) {
        return false;
    }
#else
    return false;
#endif
}

#ifdef AP_USE_UE4SS_SDK
RC::Unreal::UObject* GameHooks::load_asset_object(const std::string& object_path) {
    return load_uobject_by_asset_path(object_path);
}
#endif

bool GameHooks::toast(const std::string& title, const std::string& body) {
    show_notification(title, body);
    return present_toast_notification(title, body);
}

void GameHooks::on_location_info(const std::vector<ScoutedLocation>& scouted) {
    if (scouted.empty()) {
        return;
    }
    const auto sd = client_.slot_data();
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& loc : scouted) {
        // ApClient fills item_name with a generic placeholder; only trust real names.
        std::string item = (loc.item_name.empty() || loc.item_name == "Archipelago Item") ? std::string{} : loc.item_name;
        if (item.empty() && loc.player_id == sd.slot && manifest_ != nullptr && manifest_->is_loaded()) {
            if (const ItemEntry* own_item = manifest_->find_item(loc.item_id)) {
                item = own_item->name;
            }
        }
        if (item.empty()) {
            if ((loc.flags & 0x1u) != 0) {
                item = "a progression item";
            } else if ((loc.flags & 0x2u) != 0) {
                item = "a useful item";
            } else if ((loc.flags & 0x4u) != 0) {
                item = "a trap";
            } else {
                item = "an item";
            }
        }
        std::string player;
        if (loc.player_id != sd.slot) {
            player = loc.player_name.empty() ? "another player" : loc.player_name;
        }
        scouted_catalog_[loc.location_id] = ScoutedCatalogItem{std::move(item), std::move(player)};
    }
    catalog_proxies_dirty_ = true;
}

std::string GameHooks::catalog_location_display_name(std::int64_t location_id) const {
    if (manifest_ != nullptr && manifest_->is_loaded()) {
        if (const LocationEntry* entry = manifest_->find_location(location_id)) {
            if (!entry->name.empty()) {
                return entry->name;
            }
        }
    }
    return "Archipelago Item";
}

std::string GameHooks::location_check_description(std::int64_t location_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = scouted_catalog_.find(location_id);
    if (it == scouted_catalog_.end()) {
        return "Archipelago Check";
    }
    return "Archipelago Check: " + it->second.item + (it->second.player.empty() ? " for you" : " for " + it->second.player);
}

namespace {
constexpr const char* kCatalogProxyDir = "/Game/Mods/AstroneerArchipelago/Catalog/AP_Catalog_";
}

std::optional<std::int64_t> GameHooks::catalog_location_for_proxy(const std::string& asset_path) const {
    const std::string prefix = kCatalogProxyDir;
    if (asset_path.rfind(prefix, 0) != 0) {
        return std::nullopt;
    }
    try {
        return std::stoll(asset_path.substr(prefix.size()));
    } catch (...) {
        return std::nullopt;
    }
}

#ifdef AP_USE_UE4SS_SDK
namespace {
using RC::Unreal::UClass;
using RC::Unreal::UObject;

UObject* catalog_data_of(UObject* cdo) {
    if (cdo == nullptr) {
        return nullptr;
    }
    auto* cd = cdo->GetValuePtrByPropertyNameInChain<UObject*>(STR("CatalogData"));
    return cd != nullptr ? *cd : nullptr;
}

template <typename T>
void copy_member(UObject* from, UObject* to, const RC::CharType* name) {
    auto* src = from->GetValuePtrByPropertyNameInChain<T>(name);
    auto* dst = to->GetValuePtrByPropertyNameInChain<T>(name);
    if (src != nullptr && dst != nullptr) {
        *dst = *src;
    }
}

void write_bool_member(UObject* obj, const RC::CharType* name, bool value) {
    if (auto* prop = RC::Unreal::CastField<RC::Unreal::FBoolProperty>(obj->GetPropertyByNameInChain(name))) {
        prop->SetPropertyValueInContainer(obj, value);
    }
}

bool array_contains(RC::Unreal::TArray<UClass*>* arr, UClass* cls) {
    for (int32_t i = 0; i < arr->Num(); ++i) {
        if ((*arr)[i] == cls) {
            return true;
        }
    }
    return false;
}

// Adds or removes `cls`; returns true if the array changed.
bool set_array_membership(RC::Unreal::TArray<UClass*>* arr, UClass* cls, bool member) {
    if (arr == nullptr || cls == nullptr) {
        return false;
    }
    const bool present = array_contains(arr, cls);
    if (member && !present) {
        arr->Add(cls);
        return true;
    }
    if (!member && present) {
        for (int32_t i = arr->Num() - 1; i >= 0; --i) {
            if ((*arr)[i] == cls) {
                arr->RemoveAt(i);
            }
        }
        return true;
    }
    return false;
}

// Reflected layout of FItemCatalogEntry: BaseItemType and VariantsByType
// (TMap<EItemVariantType, FItemVariantList>) -> Variants (TArray<UClass*>).
struct CatalogEntryLayout {
    RC::Unreal::FProperty* base = nullptr;
    RC::Unreal::FMapProperty* variants_map = nullptr;
    RC::Unreal::FProperty* variants = nullptr;
    bool valid() const { return base != nullptr && variants_map != nullptr && variants != nullptr; }
};

CatalogEntryLayout catalog_entry_layout(RC::Unreal::UStruct* entry_struct) {
    using namespace RC::Unreal;
    CatalogEntryLayout l;
    if (entry_struct == nullptr) {
        return l;
    }
    l.base = entry_struct->FindProperty(FName(STR("BaseItemType"), FNAME_Add));
    l.variants_map = CastField<FMapProperty>(entry_struct->FindProperty(FName(STR("VariantsByType"), FNAME_Add)));
    auto* list = l.variants_map != nullptr ? CastField<FStructProperty>(l.variants_map->GetValueProp()) : nullptr;
    if (list != nullptr && list->GetStruct() != nullptr) {
        l.variants = list->GetStruct().Get()->FindProperty(FName(STR("Variants"), FNAME_Add));
    }
    return l;
}

template <typename Fn>
void for_each_entry_slot(std::uint8_t* entry, const CatalogEntryLayout& l, Fn&& visit) {
    using namespace RC::Unreal;
    visit(*reinterpret_cast<UClass**>(entry + l.base->GetOffset_Internal()));
    auto* variants_map = reinterpret_cast<FScriptMap*>(entry + l.variants_map->GetOffset_Internal());
    const FScriptMapLayout& layout = l.variants_map->GetMapLayout();
    for (int32 v = 0; v < variants_map->GetMaxIndex(); ++v) {
        if (!variants_map->IsValidIndex(v)) {
            continue;
        }
        auto* list = static_cast<std::uint8_t*>(variants_map->GetData(v, layout)) + layout.ValueOffset;
        auto* variants = reinterpret_cast<TArray<UClass*>*>(list + l.variants->GetOffset_Internal());
        for (int32 i = 0; i < variants->Num(); ++i) {
            visit((*variants)[i]);
        }
    }
}

// Visits every TSubclassOf<UItemType> slot of a UItemCatalog:
// Catalog (TMap<Category*, FItemCatalogCategory>) -> Entries (TArray<FItemCatalogEntry>).
template <typename Fn>
bool for_each_catalog_slot(UObject* item_catalog, Fn&& visit) {
    using namespace RC::Unreal;
    auto* catalog_prop = CastField<FMapProperty>(item_catalog->GetPropertyByNameInChain(STR("Catalog")));
    auto* category_prop = catalog_prop != nullptr ? CastField<FStructProperty>(catalog_prop->GetValueProp()) : nullptr;
    if (category_prop == nullptr || category_prop->GetStruct() == nullptr) {
        return false;
    }
    auto* entries_prop =
        CastField<FArrayProperty>(category_prop->GetStruct().Get()->FindProperty(FName(STR("Entries"), FNAME_Add)));
    auto* entry_prop = entries_prop != nullptr ? CastField<FStructProperty>(entries_prop->GetInner()) : nullptr;
    if (entry_prop == nullptr || entry_prop->GetStruct() == nullptr) {
        return false;
    }
    const CatalogEntryLayout layout = catalog_entry_layout(entry_prop->GetStruct().Get());
    if (!layout.valid()) {
        return false;
    }
    const int32 entry_size = entry_prop->GetSize();
    auto* catalog = catalog_prop->ContainerPtrToValuePtr<FScriptMap>(item_catalog);
    const FScriptMapLayout& catalog_layout = catalog_prop->GetMapLayout();
    for (int32 c = 0; c < catalog->GetMaxIndex(); ++c) {
        if (!catalog->IsValidIndex(c)) {
            continue;
        }
        auto* category = static_cast<std::uint8_t*>(catalog->GetData(c, catalog_layout)) + catalog_layout.ValueOffset;
        struct RawArray { std::uint8_t* data; int32 num; int32 max; };
        auto* entries = reinterpret_cast<RawArray*>(category + entries_prop->GetOffset_Internal());
        for (int32 e = 0; e < entries->num; ++e) {
            for_each_entry_slot(entries->data + static_cast<std::size_t>(e) * entry_size, layout, visit);
        }
    }
    return true;
}

// The catalog's 3D rows (UItemCatalogEntrySpindleDisplay) each keep a copy of their FItemCatalogEntry.
template <typename Fn>
int for_each_display_slot(UObject* module, Fn&& visit) {
    using namespace RC::Unreal;
    auto* displays = module->GetValuePtrByPropertyNameInChain<TArray<UObject*>>(STR("CatalogEntryDisplays"));
    if (displays == nullptr) {
        return 0;
    }
    int visited = 0;
    for (int32 d = 0; d < displays->Num(); ++d) {
        UObject* display = (*displays)[d];
        if (display == nullptr) {
            continue;
        }
        auto* entry_prop = CastField<FStructProperty>(display->GetPropertyByNameInChain(STR("CatalogEntry")));
        if (entry_prop == nullptr || entry_prop->GetStruct() == nullptr) {
            continue;
        }
        const CatalogEntryLayout layout = catalog_entry_layout(entry_prop->GetStruct().Get());
        if (!layout.valid()) {
            continue;
        }
        for_each_entry_slot(static_cast<std::uint8_t*>(entry_prop->ContainerPtrToValuePtr<void>(display)), layout, visit);
        ++visited;
    }
    return visited;
}

std::string short_class_name(UObject* obj) {
    if (obj == nullptr) {
        return "null";
    }
    const std::string full = rc_string_to_utf8(obj->GetName());
    return full;
}

// One line per catalog row: the classes in its entry and the meshes it shows.
void log_catalog_displays(UObject* module) {
    using namespace RC::Unreal;
    auto* displays = module->GetValuePtrByPropertyNameInChain<TArray<UObject*>>(STR("CatalogEntryDisplays"));
    if (displays == nullptr) {
        return;
    }
    for (int32 d = 0; d < displays->Num(); ++d) {
        UObject* display = (*displays)[d];
        if (display == nullptr) {
            continue;
        }
        std::string line;
        if (auto* entry_prop = CastField<FStructProperty>(display->GetPropertyByNameInChain(STR("CatalogEntry")))) {
            const CatalogEntryLayout layout = catalog_entry_layout(entry_prop->GetStruct().Get());
            if (layout.valid()) {
                for_each_entry_slot(static_cast<std::uint8_t*>(entry_prop->ContainerPtrToValuePtr<void>(display)),
                                    layout,
                                    [&](UClass*& c) { line += short_class_name(c) + " "; });
            }
        }
        line += "| meshes:";
        if (auto* meshes = display->GetValuePtrByPropertyNameInChain<TArray<UObject*>>(STR("ItemIconMeshComponents"))) {
            for (int32 m = 0; m < meshes->Num(); ++m) {
                UObject* comp = (*meshes)[m];
                UObject* mesh = nullptr;
                if (comp != nullptr) {
                    if (auto* sm = comp->GetValuePtrByPropertyNameInChain<UObject*>(STR("StaticMesh"))) {
                        mesh = *sm;
                    }
                }
                line += " " + short_class_name(mesh);
            }
        }
        RC::Output::send<RC::LogLevel::Default>(STR("[AstroneerArchipelago]   row {}: {}\n"), d, utf8_to_rc_string(line));
    }
}
} // namespace

bool GameHooks::resolve_catalog_proxy(CatalogProxy& entry, UClass*& real, UClass*& proxy) {
    real = static_cast<UClass*>(get_weak(entry.real));
    proxy = static_cast<UClass*>(get_weak(entry.proxy));
    if (real != nullptr && proxy != nullptr) {
        return true;
    }
    if (entry.load_failed) {
        return false;
    }
    if (real == nullptr) {
        real = load_item_type_class(entry.real_path);
        set_weak(entry.real, real);
    }
    if (proxy == nullptr) {
        const std::string name = "AP_Catalog_" + std::to_string(entry.location_id);
        UObject* obj = load_uobject_by_asset_path(std::string(kCatalogProxyDir) + std::to_string(entry.location_id) +
                                                  "." + name + "_C");
        proxy = RC::Unreal::Cast<UClass>(obj);
        set_weak(entry.proxy, proxy);
    }
    if (real == nullptr || proxy == nullptr) {
        entry.load_failed = true;  // retried next session
        RC::Output::send<RC::LogLevel::Warning>(
            STR("[AstroneerArchipelago] Catalog location {} unavailable (real class {}, stand-in {}); keeping the vanilla entry.\n"),
            entry.location_id,
            real != nullptr ? STR("ok") : STR("missing"),
            proxy != nullptr ? STR("ok") : STR("missing - is the .pak installed?"));
        return false;
    }
    return true;
}

// Copies the real item's price onto its stand-in and writes the scouted labels.
void GameHooks::configure_catalog_proxies() {
    std::unordered_map<std::int64_t, ScoutedCatalogItem> scouted;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        scouted = scouted_catalog_;
    }

    int configured = 0;
    for (auto& entry : catalog_proxies_) {
        UClass* real = nullptr;
        UClass* proxy = nullptr;
        if (!resolve_catalog_proxy(entry, real, proxy)) {
            continue;
        }
        UObject* real_cdo = real->GetClassDefaultObject().Get();
        UObject* proxy_cdo = proxy->GetClassDefaultObject().Get();
        UObject* real_cd = catalog_data_of(real_cdo);
        UObject* proxy_cd = catalog_data_of(proxy_cdo);
        if (real_cd == nullptr || proxy_cd == nullptr) {
            continue;
        }
        // Only the price is copied. Catalog position data (Category, BaseItemType, ...) must stay empty:
        // the game's own catalog rebuild would otherwise add the stand-in next to the real item, and our
        // swap would then show it twice. The swap alone puts each stand-in in the real item's slot.
        copy_member<std::int32_t>(real_cd, proxy_cd, STR("UnlockCost"));
        if (auto* category = proxy_cd->GetValuePtrByPropertyNameInChain<UObject*>(STR("Category"))) {
            *category = nullptr;
        }
        if (auto* base = proxy_cd->GetValuePtrByPropertyNameInChain<UClass*>(STR("BaseItemType"))) {
            *base = nullptr;
        }
        write_bool_member(proxy_cd, STR("bIsBaseItem"), false);

        std::string name = "Archipelago Item";
        std::string subtitle = "Archipelago Check";
        std::string description = "Unlocking this sends an item to someone in the multiworld.";
        if (auto it = scouted.find(entry.location_id); it != scouted.end()) {
            const ScoutedCatalogItem& s = it->second;
            name = s.item;
            if (s.player.empty()) {
                subtitle = "Archipelago Item";
                description = "Unlocking this sends you " + s.item + ".";
            } else {
                subtitle = "For " + s.player;
                description = "Unlocking this sends " + s.item + " to " + s.player + ".";
            }
        }
        description += "\n(" + catalog_location_display_name(entry.location_id) + ")";
        write_ftext_property_utf8(proxy_cdo, STR("Name"), name);
        write_ftext_property_utf8(proxy_cdo, STR("TooltipSubtitle"), subtitle);
        write_ftext_property_utf8(proxy_cdo, STR("Description"), description);
        ++configured;
    }
    RC::Output::send<RC::LogLevel::Default>(
        STR("[AstroneerArchipelago] Configured {}/{} catalog stand-ins ({} scouted).\n"),
        configured,
        catalog_proxies_.size(),
        scouted.size());
}

// A stand-in is unlocked exactly when its location is checked; it is known when the real item is.
bool GameHooks::sync_catalog_proxy_unlocks() {
    UObject* game_state = find_live_instance(STR("AstroGameState"));
    if (game_state == nullptr) {
        return false;
    }
    auto* unlocked = game_state->GetValuePtrByPropertyNameInChain<RC::Unreal::TArray<UClass*>>(STR("UnlockedItemTypes"));
    auto* known = game_state->GetValuePtrByPropertyNameInChain<RC::Unreal::TArray<UClass*>>(STR("KnownItemTypes"));
    if (unlocked == nullptr || known == nullptr) {
        return false;
    }
    bool unlocked_changed = false;
    bool known_changed = false;
    for (auto& entry : catalog_proxies_) {
        UClass* real = nullptr;
        UClass* proxy = nullptr;
        if (!resolve_catalog_proxy(entry, real, proxy)) {
            continue;
        }
        const bool checked = client_.is_location_checked(entry.location_id);
        unlocked_changed |= set_array_membership(unlocked, proxy, checked);
        known_changed |= set_array_membership(known, proxy, checked || array_contains(known, real));
    }
    if (unlocked_changed) {
        if (auto* fn = find_ufunction(STR("/Script/Astro.AstroGameState:BroadcastUnlockedItemsChanged"))) {
            game_state->ProcessEvent(fn, nullptr);
        }
    }
    if (known_changed) {
        if (auto* fn = find_ufunction(STR("/Script/Astro.AstroGameState:BroadcastKnownItemsChanged"))) {
            game_state->ProcessEvent(fn, nullptr);
        }
    }
    return unlocked_changed || known_changed;
}

std::vector<UObject*> GameHooks::live_catalog_modules() {
    std::vector<UObject*> modules;
    for (const WeakRef& ref : catalog_modules_) {
        if (UObject* m = get_weak(ref)) {
            modules.push_back(m);
        }
    }
    return modules;
}

void GameHooks::refresh_catalog_modules() {
    std::vector<UObject*> all;
    RC::Unreal::UObjectGlobals::FindAllOf(STR("CatalogModule"), all);
    catalog_modules_.clear();
    for (UObject* obj : all) {
        if (obj == nullptr || (obj->GetObjectFlags() & (RC::Unreal::RF_ClassDefaultObject | RC::Unreal::RF_ArchetypeObject)) != 0) {
            continue;
        }
        WeakRef ref;
        set_weak(ref, obj);
        catalog_modules_.push_back(ref);
    }
    printer_catalogs_.clear();
    std::vector<UObject*> filters;
    RC::Unreal::UObjectGlobals::FindAllOf(STR("PrinterCategoryFilterComponent"), filters);
    for (UObject* f : filters) {
        if (auto* c = f != nullptr ? f->GetValuePtrByPropertyNameInChain<UObject*>(STR("ItemCatalog")) : nullptr) {
            printer_catalogs_.insert(*c);
        }
    }
}

// Makes the module rebuild its 3D rows and text from the edited catalog, keeping the selection.
void GameHooks::refresh_catalog_module(UObject* module, const std::unordered_map<UClass*, UClass*>& swap) {
    UClass* selected = static_cast<UClass*>(get_weak(catalog_reselect_));
    if (selected == nullptr) {
        if (auto* fn = find_ufunction(STR("/Script/Astro.CatalogModule:GetSelectedItemType"))) {
        auto buf = make_params_buffer(fn);
        module->ProcessEvent(fn, buf.data());
        UObject* item = nullptr;
        read_fn_param(fn, buf, STR("ReturnValue"), item);
        if (item != nullptr) {
            selected = item->GetClassPrivate();
            if (auto it = swap.find(selected); it != swap.end()) {
                selected = it->second;
            }
        }
        }
    }
    // Switching to another tab and back re-assigns every row from the catalog.
    UObject* active = nullptr;
    if (auto* a = module->GetValuePtrByPropertyNameInChain<UObject*>(STR("ActiveCatalogCategory"))) {
        active = *a;
    }
    UObject* other = nullptr;
    if (auto* order = module->GetValuePtrByPropertyNameInChain<RC::Unreal::TArray<UObject*>>(STR("CategoryScrollOrder"))) {
        for (int32_t i = 0; i < order->Num() && other == nullptr; ++i) {
            if ((*order)[i] != nullptr && (*order)[i] != active) {
                other = (*order)[i];
            }
        }
    }
    if (auto* fn = find_ufunction(STR("/Script/Astro.CatalogModule:SetActiveCatalogCategory"))) {
        for (UObject* category : {other, active}) {
            if (category == nullptr) {
                continue;
            }
            auto buf = make_params_buffer(fn);
            write_fn_param(fn, buf, STR("CategoryDefinition"), category);
            module->ProcessEvent(fn, buf.data());
        }
    }
    if (selected != nullptr) {
        if (auto* fn = find_ufunction(STR("/Script/Astro.CatalogModule:TrySelectItemType"))) {
            auto buf = make_params_buffer(fn);
            write_fn_param(fn, buf, STR("ItemTypeToSelect"), selected);
            module->ProcessEvent(fn, buf.data());
            bool found = false;
            read_fn_param(fn, buf, STR("ReturnValue"), found);
            catalog_reselect_found_ |= found;
        }
    }
    if (UObject* game_state = find_live_instance(STR("AstroGameState"))) {
        if (auto* fn = find_ufunction(STR("/Script/Astro.CatalogModule:UnlockedItemsChanged"))) {
            if (auto* unlocked =
                    game_state->GetValuePtrByPropertyNameInChain<RC::Unreal::TArray<UClass*>>(STR("UnlockedItemTypes"))) {
                auto buf = make_params_buffer(fn);
                std::memcpy(buf.data(), static_cast<void*>(unlocked), sizeof(RC::Unreal::TArray<UClass*>));
                module->ProcessEvent(fn, buf.data());
            }
        }
    }
    if (auto* fn = find_ufunction(STR("/Script/Astro.CatalogModule:ResearchPointBalanceChanged"))) {
        auto buf = make_params_buffer(fn);
        const float balance = static_cast<float>(query_current_research_point_balance());
        std::memcpy(buf.data(), &balance, sizeof(balance));
        module->ProcessEvent(fn, buf.data());
    }
    if (auto* fn = find_ufunction(STR("/Script/Astro.CatalogModule:ApplyPendingDisplayChanges"))) {
        module->ProcessEvent(fn, nullptr);
    }
}

// Swaps real blueprints for their stand-ins (or back) inside the catalog of every live ACatalogModule.
// Printer filters keep their own UItemCatalog and are never touched.
int GameHooks::swap_catalog_entries(bool to_proxies) {
    std::unordered_map<UClass*, UClass*> swap;
    for (auto& entry : catalog_proxies_) {
        UClass* real = static_cast<UClass*>(get_weak(entry.real));
        UClass* proxy = static_cast<UClass*>(get_weak(entry.proxy));
        if (real != nullptr && proxy != nullptr) {
            if (to_proxies) {
                swap[real] = proxy;
            } else {
                swap[proxy] = real;
            }
        }
    }
    if (swap.empty()) {
        return 0;
    }

    int total = 0;
    bool reselect_attempted = false;
    catalog_reselect_found_ = false;
    for (UObject* module : live_catalog_modules()) {
        auto* catalog_ptr = module->GetValuePtrByPropertyNameInChain<UObject*>(STR("ItemCatalog"));
        if (catalog_ptr == nullptr || *catalog_ptr == nullptr) {
            continue;
        }
        if (printer_catalogs_.count(*catalog_ptr) != 0) {
            if (!catalog_diagnostics_logged_) {
                RC::Output::send<RC::LogLevel::Warning>(
                    STR("[AstroneerArchipelago] {} shares its catalog with a printer; leaving it alone.\n"),
                    module->GetFullName());
            }
            continue;
        }
        int swapped = 0;
        int slots = 0;
        auto swap_slot = [&](UClass*& slot) {
            ++slots;
            if (auto it = swap.find(slot); it != swap.end()) {
                slot = it->second;
                ++swapped;
            }
        };
        const bool ok = for_each_catalog_slot(*catalog_ptr, swap_slot);
        const int catalog_swapped = swapped;
        for_each_display_slot(module, swap_slot);
        if (!catalog_diagnostics_logged_) {
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Catalog {}: layout {}, {} slot(s), {} swapped in the catalog, {} in its rows.\n"),
                module->GetFullName(),
                ok ? STR("ok") : STR("UNREADABLE"),
                slots,
                catalog_swapped,
                swapped - catalog_swapped);
        }
        if (swapped == 0) {
            continue;
        }
        total += swapped;
        refresh_catalog_module(module, swap);
        reselect_attempted = true;
        if (!catalog_rows_logged_) {
            catalog_rows_logged_ = true;
            log_catalog_displays(module);
        }
    }
    if (reselect_attempted && get_weak(catalog_reselect_) != nullptr) {
        if (!catalog_reselect_found_) {
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[AstroneerArchipelago] Could not re-select the unlocked catalog entry after the rebuild.\n"));
        }
        catalog_reselect_ = {};
    }
    if (!live_catalog_modules().empty()) {
        catalog_diagnostics_logged_ = true;
    }
    return total;
}
#endif

void GameHooks::tick_catalog_proxies() {
#ifdef AP_USE_UE4SS_SDK
    const auto now = std::chrono::steady_clock::now();
    // The game rebuilds the catalog after unlocks; re-swap on the very next frame so the real
    // blueprints never show (cheap: only cached modules and resolved classes are touched).
    if (now < next_catalog_tick_ && !catalog_modules_.empty() && session_active_.load()) {
        if (now >= catalog_swap_backoff_until_) {
            try {
                if (swap_catalog_entries(true) > 0) {
                    // A rebuild we caused ourselves would loop: back off if swaps keep recurring.
                    if (now - catalog_swap_window_start_ > std::chrono::seconds(3)) {
                        catalog_swap_window_start_ = now;
                        catalog_swaps_in_window_ = 0;
                    }
                    if (++catalog_swaps_in_window_ > 4) {
                        catalog_swap_backoff_until_ = now + std::chrono::seconds(10);
                        RC::Output::send<RC::LogLevel::Warning>(
                            STR("[AstroneerArchipelago] The catalog keeps rebuilding after each swap; pausing per-frame swaps for 10 s.\n"));
                    }
                }
            } catch (...) {
            }
        }
    }
    if (now < next_catalog_tick_ || manifest_ == nullptr || !manifest_->is_loaded() ||
        !client_.slot_data().catalog_checks_enabled || !is_in_world()) {
        return;
    }
    next_catalog_tick_ = now + std::chrono::seconds(1);
    try {
        if (catalog_proxies_.empty()) {
            for (const auto& [loc_id, entry] : manifest_->locations()) {
                // Only locations that exist in this seed get a stand-in.
                if (entry.category == "catalog" && !entry.astroneer_key.empty() && client_.has_location(loc_id)) {
                    CatalogProxy proxy;
                    proxy.location_id = loc_id;
                    proxy.real_path = entry.astroneer_key;
                    catalog_proxies_.push_back(std::move(proxy));
                }
            }
            if (catalog_proxies_.empty()) {
                next_catalog_tick_ = now + std::chrono::seconds(10);  // location list not received yet
                return;
            }
            catalog_proxies_dirty_ = true;
        }
        bool dirty = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            dirty = catalog_proxies_dirty_;
            catalog_proxies_dirty_ = false;
        }
        if (dirty) {
            configure_catalog_proxies();
        }
        sync_catalog_proxy_unlocks();
        if (now >= next_catalog_module_scan_ || catalog_modules_.empty()) {
            next_catalog_module_scan_ = now + std::chrono::seconds(5);
            refresh_catalog_modules();
        }
        const int swapped = swap_catalog_entries(true);
        if (swapped > 0) {
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Swapped {} catalog entr(y/ies) for Archipelago stand-ins.\n"),
                swapped);
        }
    } catch (const std::exception& ex) {
        RC::Output::send<RC::LogLevel::Warning>(
            STR("[AstroneerArchipelago] tick_catalog_proxies failed: {}\n"),
            utf8_to_rc_string(ex.what()));
    } catch (...) {
    }
#endif
}

void GameHooks::restore_catalogs() {
#ifdef AP_USE_UE4SS_SDK
    try {
        if (is_in_world() && !catalog_proxies_.empty()) {
            refresh_catalog_modules();
            swap_catalog_entries(false);
            if (UObject* game_state = find_live_instance(STR("AstroGameState"))) {
                bool changed = false;
                for (const char* prop : {"UnlockedItemTypes", "KnownItemTypes"}) {
                    auto* arr = game_state->GetValuePtrByPropertyNameInChain<RC::Unreal::TArray<UClass*>>(
                        utf8_to_rc_string(prop).c_str());
                    for (auto& entry : catalog_proxies_) {
                        changed |= set_array_membership(arr, static_cast<UClass*>(get_weak(entry.proxy)), false);
                    }
                }
                if (changed) {
                    if (auto* fn = find_ufunction(STR("/Script/Astro.AstroGameState:BroadcastUnlockedItemsChanged"))) {
                        game_state->ProcessEvent(fn, nullptr);
                    }
                }
            }
        }
    } catch (...) {
    }
    catalog_proxies_.clear();
    catalog_modules_.clear();
    catalog_diagnostics_logged_ = false;
    catalog_rows_logged_ = false;
    printer_catalogs_.clear();
    next_catalog_tick_ = {};
#endif
    std::lock_guard<std::mutex> lock(mutex_);
    scouted_catalog_.clear();
    catalog_proxies_dirty_ = true;
}

bool GameHooks::present_toast_notification(const std::string& title, const std::string& body) {
#ifdef AP_USE_UE4SS_SDK
    // UAstroNotificationStatics::PresentToastNotification(UObject* WorldContextObject,
    //     const FAstroNotificationToastAuthoringData& AuthoringData, bool bPushToFrontOfQueue)
    // A static BlueprintFunctionLibrary call: local-only UI, no RPC, and unlike
    // PlayController::ClientPresentPlanetTravelNotification it is not one of our own hooked functions.
    try {
        auto* statics = find_uobject(STR("/Script/Astro.Default__AstroNotificationStatics"));
        auto* fn = find_ufunction(STR("/Script/Astro.AstroNotificationStatics:PresentToastNotification"));
        auto* pc = find_live_instance(STR("PlayController"));
        if (statics == nullptr || fn == nullptr || pc == nullptr) {
            RC::Output::send<RC::LogLevel::Verbose>(
                STR("[AstroneerArchipelago] Toast skipped (statics={}, fn={}, pc={}): {} - {}\n"),
                statics != nullptr,
                fn != nullptr,
                pc != nullptr,
                utf8_to_rc_string(title),
                utf8_to_rc_string(body));
            return false;
        }

        auto* p_ctx = find_fn_param(fn, STR("WorldContextObject"));
        auto* p_data = find_fn_param(fn, STR("AuthoringData"));
        auto* p_front = find_fn_param(fn, STR("bPushToFrontOfQueue"));
        auto* m_title = find_struct_member(p_data, STR("ToastTitle"));
        auto* m_text = find_struct_member(p_data, STR("ToastText"));
        auto* m_badge = find_struct_member(p_data, STR("ResourceObjectBadge"));
        if (p_ctx == nullptr || p_data == nullptr || m_title == nullptr || m_text == nullptr) {
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[AstroneerArchipelago] Toast skipped: PresentToastNotification param layout not as expected.\n"));
            return false;
        }

        auto buf = make_params_buffer(fn);
        const std::size_t data_off = static_cast<std::size_t>(p_data->GetOffset_Internal());
        if (data_off + static_cast<std::size_t>(p_data->GetSize()) > buf.size()) {
            return false;
        }
        if (!write_fn_param(fn, buf, STR("WorldContextObject"), static_cast<RC::Unreal::UObject*>(pc))) {
            return false;
        }
        std::uint8_t* data = buf.data() + data_off;
        if (m_badge != nullptr && static_cast<std::size_t>(m_badge->GetSize()) == sizeof(void*)) {
            RC::Unreal::UObject* none = nullptr;
            std::memcpy(data + m_badge->GetOffset_Internal(), &none, sizeof(none));
        }
        // FText members are produced by Conv_StringToText and copied through their FTextProperty.
        if (!convert_string_to_ftext_into(m_title, data + m_title->GetOffset_Internal(), title) ||
            !convert_string_to_ftext_into(m_text, data + m_text->GetOffset_Internal(), body)) {
            return false;
        }
        if (auto* bool_prop = RC::Unreal::CastField<RC::Unreal::FBoolProperty>(p_front)) {
            bool_prop->SetPropertyValueInContainer(buf.data(), false);
        }

        statics->ProcessEvent(fn, buf.data());
        return true;
    } catch (...) {
        return false;
    }
#else
    (void)title;
    (void)body;
    return false;
#endif
}

bool GameHooks::spawn_care_package(const std::string& asset_path) {
    if (asset_path.empty()) {
        return false;
    }
#ifdef AP_USE_UE4SS_SDK
    try {
        auto* pc = find_live_instance(STR("PlayController"));
        auto* game_state = find_live_instance(STR("AstroGameState"));
        auto* character = find_possessed_astro_character();
        if (pc == nullptr || game_state == nullptr || character == nullptr) {
            return false;
        }

        RC::Unreal::UClass* item_class = load_item_type_class(asset_path);
        if (item_class == nullptr) {
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[AstroneerArchipelago] spawn_care_package failed: could not load UItemType '{}'\n"),
                utf8_to_rc_string(asset_path));
            return false;
        }

        RC::Unreal::UClass* pickup_actor_class = nullptr;
        if (RC::Unreal::UObject* cdo = item_class->GetClassDefaultObject().Get()) {
            if (auto* pickup_ptr = cdo->GetValuePtrByPropertyNameInChain<RC::Unreal::UClass*>(STR("PickupActor"))) {
                pickup_actor_class = *pickup_ptr;
            }
        }
        if (pickup_actor_class == nullptr) {
            if (auto* nugget_ptr =
                    game_state->GetValuePtrByPropertyNameInChain<RC::Unreal::UClass*>(STR("ResourceNuggetBaseClass"))) {
                pickup_actor_class = *nugget_ptr;
            }
        }
        if (pickup_actor_class == nullptr) {
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[AstroneerArchipelago] spawn_care_package failed: no PickupActor or ResourceNuggetBaseClass for '{}'\n"),
                utf8_to_rc_string(asset_path));
            return false;
        }

        float loc_x = 0.0f, loc_y = 0.0f, loc_z = 0.0f;
        float up_x = 0.0f, up_y = 0.0f, up_z = 1.0f;
        float fwd_x = 1.0f, fwd_y = 0.0f, fwd_z = 0.0f;
        if (!call_vector_return_fn(character, STR("/Script/Engine.Actor:K2_GetActorLocation"), loc_x, loc_y, loc_z)) {
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[AstroneerArchipelago] spawn_care_package failed: K2_GetActorLocation failed for '{}'\n"),
                utf8_to_rc_string(asset_path));
            return false;
        }
        call_vector_return_fn(character, STR("/Script/Engine.Actor:GetActorUpVector"), up_x, up_y, up_z);
        call_vector_return_fn(character, STR("/Script/Engine.Actor:GetActorForwardVector"), fwd_x, fwd_y, fwd_z);

        // Delivery target: the Landing Pad closest to the player. Candidates are the homebase starter pad
        // actors (/Game/Components_Large/LandingPad_Starter.LandingPad_Starter_C) plus the owner of every live
        // ULandingPadComponent (covers deployable pads too). Falls back to the player's position.
        std::vector<RC::Unreal::UObject*> pad_actors;
        auto add_pad = [&](RC::Unreal::UObject* actor) {
            if (is_live_object(actor) &&
                std::find(pad_actors.begin(), pad_actors.end(), actor) == pad_actors.end()) {
                pad_actors.push_back(actor);
            }
        };
        try {
            std::vector<RC::Unreal::UObject*> found;
            RC::Unreal::UObjectGlobals::FindAllOf(STR("LandingPad_Starter_C"), found);
            for (auto* actor : found) {
                add_pad(actor);
            }
            found.clear();
            RC::Unreal::UObjectGlobals::FindAllOf(STR("LandingPadComponent"), found);
            for (auto* comp : found) {
                if (is_live_object(comp)) {
                    add_pad(call_object_return_fn(comp, STR("/Script/Engine.ActorComponent:GetOwner")));
                }
            }
        } catch (...) {
        }

        RC::Unreal::UObject* best_pad = nullptr;
        double best_dist2 = 0.0;
        float pad_x = 0.0f, pad_y = 0.0f, pad_z = 0.0f;
        for (auto* actor : pad_actors) {
            float px = 0.0f, py = 0.0f, pz = 0.0f;
            if (!call_vector_return_fn(actor, STR("/Script/Engine.Actor:K2_GetActorLocation"), px, py, pz)) {
                continue;
            }
            const double dx = static_cast<double>(px) - loc_x;
            const double dy = static_cast<double>(py) - loc_y;
            const double dz = static_cast<double>(pz) - loc_z;
            const double d2 = dx * dx + dy * dy + dz * dz;
            if (best_pad == nullptr || d2 < best_dist2) {
                best_pad = actor;
                best_dist2 = d2;
                pad_x = px;
                pad_y = py;
                pad_z = pz;
            }
        }

        Ue4Transform spawn_xform{};
        if (best_pad != nullptr) {
            float pup_x = 0.0f, pup_y = 0.0f, pup_z = 1.0f;
            float pfwd_x = 1.0f, pfwd_y = 0.0f, pfwd_z = 0.0f;
            float prt_x = 0.0f, prt_y = 1.0f, prt_z = 0.0f;
            call_vector_return_fn(best_pad, STR("/Script/Engine.Actor:GetActorUpVector"), pup_x, pup_y, pup_z);
            call_vector_return_fn(best_pad, STR("/Script/Engine.Actor:GetActorForwardVector"), pfwd_x, pfwd_y, pfwd_z);
            call_vector_return_fn(best_pad, STR("/Script/Engine.Actor:GetActorRightVector"), prt_x, prt_y, prt_z);
            // Spread consecutive deliveries over a small pattern on the pad so they don't stack in one spot.
            static constexpr float kJitter[5][2] = {{0, 0}, {70, 0}, {-70, 0}, {0, 70}, {0, -70}};
            const auto& j = kJitter[care_package_spawn_counter_++ % 5];
            spawn_xform.tx = pad_x + pup_x * 180.0f + pfwd_x * j[0] + prt_x * j[1];
            spawn_xform.ty = pad_y + pup_y * 180.0f + pfwd_y * j[0] + prt_y * j[1];
            spawn_xform.tz = pad_z + pup_z * 180.0f + pfwd_z * j[0] + prt_z * j[1];
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Care Package '{}' -> Landing Pad {} ({} candidate(s), {:.0f} uu from player)\n"),
                utf8_to_rc_string(asset_path),
                best_pad->GetFullName(),
                pad_actors.size(),
                std::sqrt(best_dist2));
        } else {
            spawn_xform.tx = loc_x + up_x * 160.0f + fwd_x * 140.0f;
            spawn_xform.ty = loc_y + up_y * 160.0f + fwd_y * 140.0f;
            spawn_xform.tz = loc_z + up_z * 160.0f + fwd_z * 140.0f;
            RC::Output::send<RC::LogLevel::Default>(
                STR("[AstroneerArchipelago] Care Package '{}': no Landing Pad found; delivering next to the player.\n"),
                utf8_to_rc_string(asset_path));
        }

        // Primary path: APlayController::SpawnActorAndAttemptPackage(
        //   UClass* ObjClass, FTransform SpawnTransform, TSubclassOf<UItemType> ItemType,
        //   bool CreativeMode, bool autoGrab) -> APhysicalItem*
        if (auto* spawn_fn = find_ufunction(STR("/Script/Astro.PlayController:SpawnActorAndAttemptPackage"))) {
            const std::size_t buf_size = std::max<std::size_t>(
                static_cast<std::size_t>(spawn_fn->GetPropertiesSize()), 128);
            std::vector<std::uint8_t> buf(buf_size, 0);

            auto write_param = [&](const RC::CharType* name, const void* data, std::size_t size) {
                if (auto* p = spawn_fn->FindProperty(RC::Unreal::FName(name, RC::Unreal::FNAME_Add))) {
                    const std::size_t off = static_cast<std::size_t>(p->GetOffset_Internal());
                    if (off + size <= buf.size()) {
                        std::memcpy(buf.data() + off, data, size);
                    }
                }
            };

            const bool creative_mode = false;
            const bool auto_grab = false;
            write_param(STR("ObjClass"), &pickup_actor_class, sizeof(pickup_actor_class));
            write_param(STR("SpawnTransform"), &spawn_xform, sizeof(spawn_xform));
            write_param(STR("ItemType"), &item_class, sizeof(item_class));
            write_param(STR("CreativeMode"), &creative_mode, sizeof(creative_mode));
            write_param(STR("autoGrab"), &auto_grab, sizeof(auto_grab));

            pc->ProcessEvent(spawn_fn, buf.data());

            RC::Unreal::UObject* spawned = nullptr;
            if (auto* ret_prop = spawn_fn->FindProperty(RC::Unreal::FName(STR("ReturnValue"), RC::Unreal::FNAME_Add))) {
                const std::size_t off = static_cast<std::size_t>(ret_prop->GetOffset_Internal());
                if (off + sizeof(spawned) <= buf.size()) {
                    std::memcpy(&spawned, buf.data() + off, sizeof(spawned));
                }
            }

            if (spawned != nullptr) {
                RC::Output::send<RC::LogLevel::Default>(
                    STR("[AstroneerArchipelago] Spawned Care Package '{}' via SpawnActorAndAttemptPackage -> {}\n"),
                    utf8_to_rc_string(asset_path),
                    spawned->GetFullName());
                return true;
            }
        }

        RC::Output::send<RC::LogLevel::Warning>(
            STR("[AstroneerArchipelago] spawn_care_package failed to spawn actor for '{}'\n"),
            utf8_to_rc_string(asset_path));
        return false;
    } catch (const std::exception& ex) {
        RC::Output::send<RC::LogLevel::Warning>(
            STR("[AstroneerArchipelago] Exception in spawn_care_package('{}'): {}\n"),
            utf8_to_rc_string(asset_path),
            utf8_to_rc_string(ex.what()));
        return false;
    } catch (...) {
        return false;
    }
#else
    return false;
#endif
}

} // namespace ap_astroneer
