<img src="assets/orbiskate_banner.png" alt="OrbiSkate-PS5" width="100%">

# OrbiSkate-PS5

Play `skate.` offline on a PS5, with mods and custom maps.

**Ported by [RandomLuckyG](https://github.com/RandomLuckyG)** from
[OrbiSkate](https://git.lbxmb.fr/interverti/orbiskate) by **interverti** and **Ex**, a PS4 plugin based on
[ReSkate](https://github.com/Dingo-Shenanigans/ReSkate). The plugin runs with the PS4 version of the game, without
GoldHEN.

> **Work in progress.** This is an experimental fan project, not affiliated with Electronic Arts or Full Circle. Expect crashes.

![CS2 Mirage running on PS5](docs/screenshots/mirage-2.jpg)

![Slop Rider running on PS5](docs/screenshots/slop-1.jpg)

| CS2 Mirage | brassy-bedroom |
|---|---|
| ![CS2 Mirage](docs/screenshots/mirage-1.jpg) | ![Bedroom](docs/screenshots/bedroom-1.jpg) |
| ![Bedroom](docs/screenshots/bedroom-2.jpg) | ![Bedroom](docs/screenshots/bedroom-3.jpg) |

## What this port adds

**PS5 support**
- A standalone ELF launcher: no HEN needed
- 60 fps, on by default (switch it in the menu)
- Fixes for crashes and running out of memory while merging mods and in the mod catalog
- One notification when the game starts

**Custom maps**
- APPLY + RELOAD: merge in game and restart automatically
- Much shorter wait for the picture (brassy-bedroom: from 75 s to 16 s)
- Leaving a custom map restarts the game and takes you to the place you picked
- The map you are in is greyed out in the menu

**Mods**
- The merge needs less memory, so larger sets of mods fit
- Mods with deep folders, such as Nike Pack, now install

**Mod catalog**
- Thumbnails, sorting and category filters
- Download queue with progress, cancel and delete
- **CHECK FOR UPDATES** finds newer versions of installed mods, **UPDATE** installs them
- Interrupted downloads resume where they stopped

## Requirements

- A PS5 on firmware **13.60, 14.23, 14.40 or 14.42** with `kstuff` and an ELF loader (`elfldr`, port 9021). On 14.xx use
  `kstuff-14xx.elf` from [kstuff-ng](https://github.com/EchoStretch/kstuff-ng/releases), on 13.60 `kstuff.elf`. The two
  files are not interchangeable.
- a copy of `skate.` **CUSA37423**, update **1.29**.
  fpkg can be found here - [OrbiSkate](https://git.lbxmb.fr/interverti/orbiskate)

## How to use

**Download `orbiskate-ps5.elf` from the [latest release](https://github.com/RandomLuckyG/OrbiSkate-PS5/releases/latest).**

1. Send the ELF file to the ELF loader, once after each console boot. A notification says it is ready.
2. Start the game. The plugin loads by itself every time the game starts.
3. Press **L3 + R3** in the game to open the menu.

### Mods and custom maps

1. Open the **MODS** page and install the mods you want from the catalog.
2. Enable them, then press **APPLY + RELOAD**.
3. The mods are merged while the game runs, then the game restarts by itself with them. This can take a few minutes.
4. Travel to your map from the menu.

> [!NOTE]
> **Leaving a custom map restarts the game.** Pick the next place as usual: the game closes, starts again, loads San
> Van and then travels there by itself. Without the restart this hangs on PS5; it is a workaround until that is fixed.
>
> **If a loading screen stays for more than a few minutes**, close the game and start it again.

Mods are kept in `/data/OrbiSkateMods`. A folder from an earlier beta (`/data/OrbiSkate/mods`) is moved there by itself.

## Status

Version 1.2.0, tested by us on one console, firmware 13.60 (2026-12-31). Users report that it runs on 14.42.

We have tried maps of about 150 MB. Users report that a map of about 450 MB works too (firmware 14.42); very large maps
may still crash. **Which maps work: [COMPATIBILITY.md](COMPATIBILITY.md).**

| Feature | State |
|---|---|
| Offline play, local saves, in-game menu | ✅ Works |
| Mods catalog, in-game merge and mod updates | ✅ Works |
| Clothing mods: Nike Pack | ✅ Works |
| Emote mods | ❌ Not working yet |
| Custom maps: CS2 Mirage, brassy-bedroom, Slop Rider, Community Center (also with all of them enabled together) | ⚠️ Playable; sometimes crash |
| Other custom maps | See [COMPATIBILITY.md](COMPATIBILITY.md) |
| Moving between the game's own maps | ✅ Works |
| Leaving a custom map | 🚧 Restarts the game |
| 60 fps, offline | ⚠️ Works, but stutters in places |
| Multiplayer | 🚧 Not tested on PS5 |

## Work in progress

- **Map switching.** Leaving a custom map hangs on PS5, so for now the game restarts and travels to the place you
  picked. The goal is to switch without a restart.
- **Emote mods.** They do not work yet: the mod merge leaves out some of their animations.
- **Multiplayer.** The menu comes from OrbiSkate, but it has not been tried on PS5, with or without 60 fps. Online play
  is off until you turn it on. OrbiSkate's server connects consoles; playing with PC ReSkate players is not possible.
- **Crashes.** Custom maps sometimes crash with a GPU page fault, once right after opening the pause menu.
- **Large mod sets.** With several large mods enabled, a texture can be left out.
- **Script mods.** Mods that need Luau plugins, such as Sponsorship Progression, do not run by default.
- **60 fps** stutters in places, noticeably on some custom maps.

## Researched with ps5-mod-env

The PS5 side of this port was researched on the console with
**[ps5-mod-env](https://github.com/RandomLuckyG/ps5-mod-env)**, RandomLuckyG's PS5 modding, debugging and
reverse-engineering studio, which both people and AI agents can drive from a PC. **You do not need it to play.**

- **Loading without GoldHEN:** the first builds of the plugin were mapped into the running game with it, which is how
  the loading method of the launcher was worked out.
- **Reading the live game:** its memory, to follow why leaving a custom map hangs.
- **Logs and crashes:** the game's log, the mods and the console's crash reports, over its API and FTP server.
- **Testing:** pressing buttons with its virtual controller and checking the result on screenshots.

## Build

See [ps5/README.md](ps5/README.md) for building and for how the PS5 port works.

## Credits and license

Released under the [GPL-3.0](LICENSE), like the projects it comes from.

- [interverti](https://git.lbxmb.fr/interverti) and [Ex](https://git.lbxmb.fr/Exxx): OrbiSkate
- [wra111th](https://git.lbxmb.fr/WRA111TH) and [Pooka](https://git.lbxmb.fr/pooka): OrbiSkate contributors
- [Dingo Shenanigans](https://github.com/Dingo-Shenanigans/ReSkate): ReSkate
- [RandomLuckyG](https://github.com/RandomLuckyG): PS5 port, launcher, custom maps, in-game mod merge,
  [ps5-mod-env](https://github.com/RandomLuckyG/ps5-mod-env)
- [OpenOrbis](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain), [GoldHEN Plugins SDK](https://github.com/GoldHEN/GoldHEN_Plugins_SDK),
  [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk), [Dear ImGui](https://github.com/ocornut/imgui)

skate. is a trademark of Electronic Arts.
