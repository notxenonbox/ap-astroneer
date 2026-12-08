# Building Astroneer Archipelago

Everything goes through `make`. All machine-specific paths live in `.config` (not committed), which
`make config` writes.

| Target | What it does | Needs |
|---|---|---|
| `make config` | asks for each path, showing the current value as default | |
| `make defconfig` / `make showconfig` | write the defaults without asking / print the config | |
| `make ue4ss-sdk` | fetch and prepare the RE-UE4SS v4.0.0 SDK (once) | git, UE4SS v4.0.0 installed |
| `make` | build the mod DLL and `dist/astroneer.apworld` | C++ toolchain, Python |
| `make test` | apworld unit tests | Python |
| `make assets` | regenerate, cook and package the .pak | Unreal Engine 4.27.2, ModdingKit |
| `make release` | `dist/release/AstroneerArchipelago-<version>-alpha.zip` | all of the above |
| `make install` | install the DLL, the .pak and (with `ARCHIPELAGO_DIR`) the apworld locally | |

Most changes only need `make` and `make install-dll`. The .pak only has to be rebuilt when its
assets change or catalog locations are added (the build makes one cooked item per catalog location).

## Settings (`make config`)

| Setting | Meaning |
|---|---|
| `XWIN_DIR` | Linux only: MSVC CRT + Windows SDK from [xwin](https://github.com/Jake-Shadle/xwin) |
| `UE4SS_SRC_DIR` | where `make ue4ss-sdk` puts the RE-UE4SS v4.0.0 source |
| `GAME_DIR` | the Astroneer install folder |
| `UE4SS_BIN_DIR` | a working UE4SS v4.0.0 install (default: the game's `Astro/Binaries/Win64`) |
| `PAKS_DIR` | the game's `Saved/Paks` folder |
| `UE_ROOT` | Unreal Engine 4.27.2 source build (assets only) |
| `MODDINGKIT_DIR` | AstroTechies ModdingKit checkout (assets only) |
| `ARCHIPELAGO_DIR` | an Archipelago install, for `make install-apworld` (optional) |

Settings in the environment override `.config`, e.g. `GAME_DIR=/other/path make install-dll`.

## Prerequisites

### Linux

- `make`, `git`, `cmake` (3.24+), `ninja`, Python 3.10+
- LLVM with `clang-cl`, `lld-link`, `llvm-lib`, `llvm-rc`, `llvm-dlltool`
- xwin: `cargo install xwin --locked`, then `xwin --accept-license splat --output ~/.cache/xwin`

The DLL is cross-compiled for Win64 with clang-cl against the xwin sysroot
(`cmake/win64-clang-cl.cmake`).

### Windows

Builds run in **Git Bash** (from [Git for Windows](https://gitforwindows.org/)) or MSYS2:

- Visual Studio 2022 or its Build Tools with "Desktop development with C++", including
  **C++ Clang tools for Windows** (clang-cl) and **C++ CMake tools** (CMake and Ninja)
- Python 3.10+ on `PATH` (`python` or `python3`)
- GNU make: `winget install ezwinports.make`, or `pacman -S make` in MSYS2

Open "x64 Native Tools Command Prompt for VS 2022", start `bash` from it (so the compiler is on
`PATH`), then run the `make` commands from the repository. The Windows build path has not been
tested as much as the Linux one; please report problems.

### UE4SS

The mod targets [RE-UE4SS](https://github.com/UE4SS-RE/RE-UE4SS) **v4.0.0** exactly. Install the
v4.0.0 release into the game first (it is also what release zips bundle). `make ue4ss-sdk` then:

1. clones RE-UE4SS v4.0.0 into `UE4SS_SRC_DIR` with its UEPseudo submodule (over HTTPS),
2. clones the header-only dependencies its headers include (fmt, Dear ImGui, ImGuiColorTextEdit,
   Zydis, Zycore) at pinned commits into `deps/third-headers/`,
3. writes `lib/UE4SS.def` from the installed `UE4SS.dll`'s exports (`tools/dll_exports.py`) and
   turns it into the import library `lib/UE4SS.lib` (llvm-dlltool on Linux, lib.exe on Windows).

## Building the .pak assets (optional)

The .pak holds the connection panel, the Archipelago logo and hologram, and one stand-in item per
catalog location. Its assets are generated from source by editor commandlets in
`mod/editor/ArchipelagoEditorTools`, so the only manual setup is the engine and the ModdingKit.

1. **Unreal Engine 4.27.2** from source (requires linking your GitHub account to Epic Games):
   ```bash
   git clone --branch 4.27.2-release --depth 1 https://github.com/EpicGames/UnrealEngine.git
   cd UnrealEngine
   ./Setup.sh && ./GenerateProjectFiles.sh && make UE4Editor   # Linux
   # Windows: Setup.bat, GenerateProjectFiles.bat, then build UE4Editor (Development Editor, Win64)
   ```
   On 4.27.2, `Setup` may fail to download some dependencies because the original
   `Engine/Build/Commit.gitdeps.xml` points at files that are no longer hosted. An updated
   `Commit.gitdeps.xml` fixes it; we can't ship one because it is covered by the Unreal Engine EULA.
2. **ModdingKit:** `git clone https://github.com/AstroTechies/ModdingKit.git` (tested at
   `c97bfc8`, "update for 1.45.1.0"). `make assets` prepares it automatically with
   `tools/setup_moddingkit.py`, which:
   - registers the `ArchipelagoEditorTools` editor module in `Astro.uproject` and
     `Source/AstroEditor.Target.cs`,
   - disables the ModDeployer plugin on Linux, where it doesn't build,
   - links (Linux) or copies (Windows) `mod/editor/ArchipelagoEditorTools` into `Source/`.

   The same changes are in `mod/editor/moddingkit.patch` for reference (`git apply` it in the
   ModdingKit if you prefer).
3. `make assets` builds the editor module, generates the assets, cooks them (LinuxNoEditor on Linux,
   which loads fine in the Windows game; WindowsNoEditor on Windows) and packages
   `dist/000-AstroneerArchipelago-Linux_P.pak`. Only `Content/Mods/AstroneerArchipelago` is packed:
   the cook also emits ModdingKit stand-ins for referenced vanilla assets, which must never ship.

## Releases

`make release` checks that UE4SS in `UE4SS_BIN_DIR` is v4.0.0, runs the tests, and zips the DLL, the
.pak, UE4SS (with its consoles turned off and only this mod enabled), the apworld, the example YAML
and `README.md`. Versions come from `mod/ue4ss/CMakeLists.txt` (DLL),
`mod/metadata.json` (zip name) and `apworld/astroneer/archipelago.json` (`world_version`); bump all
three together.

## Testing against a server

`make install` puts the mod and (with `ARCHIPELAGO_DIR` set) the apworld in place. Generate a seed
with Archipelago's generator, host it with `ArchipelagoServer`, and connect from the in-game panel.
`mod/ue4ss/tests/ws_probe.cpp` (`ninja -C mod/ue4ss/build-win64 ws_probe`) checks the WebSocket
transport against a live server without the game, e.g. under Wine.

## Repository layout

```text
apworld/astroneer/   the apworld (Python): items, locations, rules, options
mod/ue4ss/           the UE4SS C++ mod (src/), third_party/, the generated id_manifest.json
mod/editor/          editor module that generates the .pak assets, and moddingkit.patch
mod/assets/          source assets (the logo PNG)
mod/release/         files shipped in release zips (example YAML, blank config)
data/                game data extracted from the Astroneer pak (inputs to game_data.py)
tools/               build, packaging and extraction scripts
tests/               apworld tests
```
