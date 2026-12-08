# Linux-native Win64 (x86_64-pc-windows-msvc) cross-compilation toolchain
# Uses clang-cl + lld-link + llvm-lib + xwin-splatted MSVC CRT & Windows SDK.
#
# Prerequisites:
#   cargo install xwin --locked
#   xwin --accept-license splat --output ~/.cache/xwin
#
# Usage:
#   cmake -S mod/ue4ss -B mod/ue4ss/build-win64 -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/win64-clang-cl.cmake

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

set(_default_xwin_dir "$ENV{HOME}/.cache/xwin")
set(XWIN_DIR "${_default_xwin_dir}" CACHE PATH "Path to xwin-splatted MSVC CRT and Windows SDK")
file(TO_CMAKE_PATH "${XWIN_DIR}" XWIN_DIR)

if(NOT EXISTS "${XWIN_DIR}/crt/include" OR NOT EXISTS "${XWIN_DIR}/sdk/include/um")
    message(FATAL_ERROR
        "xwin sysroot not found at '${XWIN_DIR}'.\n"
        "Run: xwin --accept-license splat --output \"${XWIN_DIR}\"\n"
        "Or pass -DXWIN_DIR=/path/to/xwin"
    )
endif()

set(CMAKE_C_COMPILER clang-cl)
set(CMAKE_CXX_COMPILER clang-cl)
set(CMAKE_LINKER lld-link)
set(CMAKE_AR llvm-lib)
set(CMAKE_RC_COMPILER llvm-rc)

set(CMAKE_C_COMPILER_TARGET x86_64-pc-windows-msvc)
set(CMAKE_CXX_COMPILER_TARGET x86_64-pc-windows-msvc)

# Default xwin splat ships Release CRT (msvcrt.lib), matching Shipping Win64 binaries.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL" CACHE STRING "MSVC runtime library")
set(CMAKE_TRY_COMPILE_CONFIGURATION Release)

# System include paths from xwin (using /imsvc so warnings in SDK headers are suppressed)
set(_xwin_include_flags
    "/imsvc \"${XWIN_DIR}/crt/include\""
    "/imsvc \"${XWIN_DIR}/sdk/include/ucrt\""
    "/imsvc \"${XWIN_DIR}/sdk/include/um\""
    "/imsvc \"${XWIN_DIR}/sdk/include/shared\""
)
if(EXISTS "${XWIN_DIR}/sdk/include/winrt")
    list(APPEND _xwin_include_flags "/imsvc \"${XWIN_DIR}/sdk/include/winrt\"")
endif()
if(EXISTS "${XWIN_DIR}/sdk/include/cppwinrt")
    list(APPEND _xwin_include_flags "/imsvc \"${XWIN_DIR}/sdk/include/cppwinrt\"")
endif()
string(JOIN " " _xwin_include_flags_str ${_xwin_include_flags})

set(_xwin_compile_flags "-Wno-nonportable-include-path ${_xwin_include_flags_str}")

set(CMAKE_C_FLAGS_INIT "${_xwin_compile_flags}")
set(CMAKE_CXX_FLAGS_INIT "${_xwin_compile_flags}")

# Library search paths from xwin
set(_xwin_link_flags
    "/libpath:\"${XWIN_DIR}/crt/lib/x86_64\""
    "/libpath:\"${XWIN_DIR}/sdk/lib/ucrt/x86_64\""
    "/libpath:\"${XWIN_DIR}/sdk/lib/um/x86_64\""
    "/manifest:no"
)
string(JOIN " " _xwin_link_flags_str ${_xwin_link_flags})

set(CMAKE_EXE_LINKER_FLAGS_INIT "${_xwin_link_flags_str}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_xwin_link_flags_str}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${_xwin_link_flags_str}")

# Resource compiler include paths
set(CMAKE_RC_FLAGS_INIT
    "/I \"${XWIN_DIR}/crt/include\" /I \"${XWIN_DIR}/sdk/include/ucrt\" /I \"${XWIN_DIR}/sdk/include/um\" /I \"${XWIN_DIR}/sdk/include/shared\""
)

# Restrict find_* calls to the target sysroot rather than host Linux libraries
set(CMAKE_FIND_ROOT_PATH "${XWIN_DIR}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
