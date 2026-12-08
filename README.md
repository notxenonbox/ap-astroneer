# Astroneer Archipelago

An [Archipelago](https://archipelago.gg/) multiworld randomizer for **Astroneer** (Steam, version 1.45.1).

> **This is a very early alpha.** Expect bugs, seeds that need a restart, and changes that break old
> seeds. Back up any saves you care about. Please report problems (see [Reporting bugs](#reporting-bugs)).
>
> **Single-player only.** Astroneer's own multiplayer (several players in one save) is not supported
> and has not been tested at all; expect it to break things in a thousand ways.

It has two parts:

- **The mod**: a UE4SS C++ mod plus a small .pak. It connects to the Archipelago server from inside
  the game. You don't need a mod loader or a separate client.
- **The apworld** (`astroneer.apworld`): lets an Archipelago host generate seeds that include Astroneer.

## What gets randomized

- **Checks:** Research Catalog purchases, missions (optionally Galastropod, railway and Chronos
  missions), Gateway Chambers and Engines, planet landings, and optionally Wanderer probes and Byte
  milestones.
- **Items:** blueprints (individually or in themed bundles), each randomized mission's vanilla item
  reward as a care package, and Bytes.
- **Goals:** activate N planet cores, activate a Gateway Chamber on every planet, or the full ending
  at the Unidentified Satellite.
- **DeathLink** is supported. Other Links and traps are not.

## Installing

Get the latest `AstroneerArchipelago-<version>-alpha.zip` from the releases page.

1. Close the game.
2. In Steam, right-click Astroneer > Manage > Browse local files, and copy everything from the
   `game` folder in the zip into that folder (merge when asked).
3. Copy `paks/000-AstroneerArchipelago_P.pak` into your `Saved/Paks` folder (create it if missing):
   - Windows: `%LOCALAPPDATA%\Astro\Saved\Paks`
   - Linux / Steam Deck (Proton): `~/.local/share/Steam/steamapps/compatdata/361420/pfx/drive_c/users/steamuser/AppData/Local/Astro/Saved/Paks`

   If you had an older build, delete any other copy of `000-AstroneerArchipelago_P.pak`, including
   one in the game's `Astro/Content/Paks` folder.
4. Linux / Steam Deck only: set the game's launch options to
   `WINEDLLOVERRIDES="dwmapi=n,b" %command%`

## Playing

Start the game. An Archipelago panel appears on the main menu (F10 shows or hides it). Enter the
server, your slot name and the password, press Connect, then start a **new** game. Archipelago saves
must start fresh; after that the save remembers its multiworld and reconnects when you load it.

## Hosting

Put `archipelago/astroneer.apworld` from the zip into your Archipelago installation's
`custom_worlds` folder. `archipelago/Astroneer.yaml` is an example player file with every option
explained. Seeds made with an older apworld don't work with a newer mod, so regenerate after updating.

## Reporting bugs

Open an issue with `Astro/Binaries/Win64/ue4ss/UE4SS.log` from the game folder and a description of
what you were doing.

## Building

See [BUILDING.md](BUILDING.md).

## License

MIT, see [LICENSE](LICENSE). Third-party components are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Not affiliated with System Era Softworks.

This project was developed with AI coding agents under close human direction and review; see
[AI_DISCLOSURE.md](AI_DISCLOSURE.md).
