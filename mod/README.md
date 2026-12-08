# Mod

- `ue4ss/`: the UE4SS C++ mod (the Archipelago client and game hooks), see [ue4ss/README.md](ue4ss/README.md).
- `editor/`: the Unreal editor module whose commandlets generate the .pak assets (connection panel,
  logo texture and hologram, catalog stand-ins), and `moddingkit.patch`.
- `assets/`: source assets (the logo PNG).
- `release/`: files shipped in release zips (example YAML, blank `ap_config.json`).
- `metadata.json`: mod name and version (the release zip is named after it).

No mod loader is used: UE4SS is installed next to the game and the .pak is loaded from `Saved/Paks`.
Build everything with `make` from the repository root, see [BUILDING.md](../BUILDING.md).
