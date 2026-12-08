# UE4SS C++ mod

The in-game half of Astroneer Archipelago: a Win64 DLL that UE4SS loads into `Astro-Win64-Shipping.exe`.

- `src/ap_client.*`, `src/ws_transport.*`: the Archipelago client (WebSocket over Winsock, TLS via
  SChannel, permessage-deflate via miniz).
- `src/game_hooks.*`: UFunction hooks for checks (catalog, missions, gateways, landings, probes,
  bytes), item grants, the catalog stand-ins and mission reward replacement.
- `src/session_lock.*`: binds each save to one Archipelago session (`ap_saves.json`).
- `src/connect_ui.*`: the connection panel (`WBP_ArchipelagoConnect` from the .pak).
- `src/links.*`: DeathLink.
- `src/dllmain.cpp`: the UE4SS mod entry point and the per-frame state machine.

Build it with `make` from the repository root; see [BUILDING.md](../../BUILDING.md).
