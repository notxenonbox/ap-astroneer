cmake_minimum_required(VERSION 3.24)

project(AstroneerArchipelago
    VERSION 0.3.1
    DESCRIPTION "Standalone Archipelago multiworld UE4SS C++ mod for Astroneer"
    LANGUAGES C CXX
)

set(UE4SS_SRC_DIR "" CACHE PATH "Path to RE-UE4SS v4.0.0 source/SDK checkout (set by make config)")

set(_default_enable_ue4ss OFF)
if(EXISTS "${UE4SS_SRC_DIR}/UE4SS/include/Mod/CppUserModBase.hpp")
    set(_default_enable_ue4ss ON)
endif()
option(ENABLE_UE4SS_SDK "Link against UE4SS C++ Mod SDK (RC::CppUserModBase)" ${_default_enable_ue4ss})

set(UE4SS_IMPORT_LIB "${UE4SS_SRC_DIR}/lib/UE4SS.lib" CACHE FILEPATH "Path to UE4SS.lib import library")

# miniz (public domain / MIT): raw inflate for WebSocket permessage-deflate (RFC 7692).
add_library(ap_miniz STATIC third_party/miniz/miniz.c)
target_include_directories(ap_miniz SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniz)
target_compile_definitions(ap_miniz PUBLIC MINIZ_NO_STDIO MINIZ_NO_ARCHIVE_APIS MINIZ_NO_TIME MINIZ_NO_ZLIB_COMPATIBLE_NAMES)

add_library(AstroneerArchipelago SHARED
    src/dllmain.cpp
    src/ap_client.cpp
    src/id_manifest.cpp
    src/game_hooks.cpp
    src/links.cpp
    src/session_lock.cpp
    src/connect_ui.cpp
    src/ws_transport.cpp
)

set_target_properties(AstroneerArchipelago PROPERTIES
    OUTPUT_NAME "AstroneerArchipelago"
    PREFIX ""
    SUFFIX ".dll"
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)

target_include_directories(AstroneerArchipelago
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_include_directories(AstroneerArchipelago
    SYSTEM PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

target_compile_definitions(AstroneerArchipelago
    PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        UNICODE
        _UNICODE
        AP_ASTRONEER_VERSION="${PROJECT_VERSION}"
        AP_ASTRONEER_WITH_UE4SS=$<BOOL:${ENABLE_UE4SS_SDK}>
)

if(MSVC OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(AstroneerArchipelago PRIVATE /W4 /utf-8 /EHsc)
endif()

if(WIN32)
    target_link_libraries(AstroneerArchipelago PRIVATE ws2_32 secur32 crypt32 user32)
endif()
target_link_libraries(AstroneerArchipelago PRIVATE ap_miniz)

if(ENABLE_UE4SS_SDK)
    if(NOT EXISTS "${UE4SS_SRC_DIR}/UE4SS/include/Mod/CppUserModBase.hpp")
        message(FATAL_ERROR "ENABLE_UE4SS_SDK=ON requires RE-UE4SS checkout at UE4SS_SRC_DIR='${UE4SS_SRC_DIR}'")
    endif()
    if(NOT EXISTS "${UE4SS_IMPORT_LIB}")
        message(FATAL_ERROR "ENABLE_UE4SS_SDK=ON requires UE4SS.lib at UE4SS_IMPORT_LIB='${UE4SS_IMPORT_LIB}'")
    endif()

    # Do NOT define RC_UE4SS_EXPORTS / RC_UNREAL_EXPORTS / RC_DYNAMIC_OUTPUT_EXPORTS / etc.
    # so all RC_*_API macros resolve to __declspec(dllimport) and bind against UE4SS.dll.
    target_compile_definitions(AstroneerArchipelago
        PRIVATE
            AP_USE_UE4SS_SDK=1
            FMT_HEADER_ONLY=1
            UE_GAME=1
            UE_BUILD_SHIPPING=1
            PLATFORM_WINDOWS=1
            PLATFORM_MICROSOFT=1
            OVERRIDE_PLATFORM_HEADER_NAME=Windows
            UBT_COMPILED_PLATFORM=Win64
            _WIN32_WINNT=0x0A00
            WINVER=0x0A00
            HAS_INPUT=1
            UE4SS_CONSOLE_COLORS_ENABLED=1
    )

    target_include_directories(AstroneerArchipelago
        SYSTEM PRIVATE
            "${UE4SS_SRC_DIR}/UE4SS/include"
            "${UE4SS_SRC_DIR}/UE4SS/generated_include"
            "${UE4SS_SRC_DIR}/deps/first/Unreal/include"
            "${UE4SS_SRC_DIR}/deps/first/Unreal/generated_include"
            "${UE4SS_SRC_DIR}/deps/first/Unreal/include/Unreal"
            "${UE4SS_SRC_DIR}/deps/first/Unreal/include/Unreal/Core"
            "${UE4SS_SRC_DIR}/deps/first/DynamicOutput/include"
            "${UE4SS_SRC_DIR}/deps/first/File/include"
            "${UE4SS_SRC_DIR}/deps/first/String/include"
            "${UE4SS_SRC_DIR}/deps/first/Helpers/include"
            "${UE4SS_SRC_DIR}/deps/first/Input/include"
            "${UE4SS_SRC_DIR}/deps/first/LuaMadeSimple/include"
            "${UE4SS_SRC_DIR}/deps/first/LuaRaw/include"
            "${UE4SS_SRC_DIR}/deps/first/SinglePassSigScanner/include"
            "${UE4SS_SRC_DIR}/deps/first/Function/include"
            "${UE4SS_SRC_DIR}/deps/first/Constructs/include"
            "${UE4SS_SRC_DIR}/deps/first/MProgram/include"
            "${UE4SS_SRC_DIR}/deps/first/ParserBase/include"
            "${UE4SS_SRC_DIR}/deps/first/IniParser/include"
            "${UE4SS_SRC_DIR}/deps/first/JSON/include"
            "${UE4SS_SRC_DIR}/deps/first/ASMHelper/include"
            "${UE4SS_SRC_DIR}/deps/first/ArgsParser/include"
            "${UE4SS_SRC_DIR}/deps/first/Profiler/include"
            "${UE4SS_SRC_DIR}/deps/first/ScopedTimer/include"
            "${UE4SS_SRC_DIR}/deps/third-headers/fmt/include"
            "${UE4SS_SRC_DIR}/deps/third-headers/imgui"
            "${UE4SS_SRC_DIR}/deps/third-headers/ImGuiColorTextEdit"
            "${UE4SS_SRC_DIR}/deps/third-headers/zydis/include"
            "${UE4SS_SRC_DIR}/deps/third-headers/zydis/dependencies/zycore/include"
    )

    target_link_libraries(AstroneerArchipelago PRIVATE "${UE4SS_IMPORT_LIB}")
endif()

# Manual transport check (not part of the mod): ninja ws_probe, then run ws_probe.exe under Wine.
if(WIN32)
    add_executable(ws_probe EXCLUDE_FROM_ALL tests/ws_probe.cpp src/ws_transport.cpp)
    target_include_directories(ws_probe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(ws_probe PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE
        AP_ASTRONEER_VERSION="${PROJECT_VERSION}")
    set_target_properties(ws_probe PROPERTIES CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON)
    target_link_libraries(ws_probe PRIVATE ap_miniz ws2_32 secur32 crypt32)
endif()
