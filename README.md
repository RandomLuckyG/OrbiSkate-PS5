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

**Custom maps**
- APPLY + RELOAD: merge in game and restart automatically
- Much shorter wait for the picture (brassy-bedroom: from 75 s to 16 s)
- Leaving a custom map restarts the game and takes you to the place you picked
- The map you are in is greyed out in the menu

**Mod catalog**
- Thumbnails, sorting and category filters
- Download queue with progress, cancel and delete
- Interrupted downloads resume where they stopped

## Requirements

- A PS5 on firmware **13.60, 14.23, 14.40 or 14.42** with `kstuff` and an ELF loader (`elfldr`, port 9021). On 14.xx use
  `kstuff-14xx.elf` from [kstuff-ng](https://github.com/EchoStretch/kstuff-ng/releases), on 13.60 `kstuff.elf`. The two
  files are not interchangeable.
- Your own copy of `skate.` **CUSA37423**, update **1.29**.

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

Tested on one console, firmware 13.60 (2026-12-30).

**Only maps of about 150 MB have been tried. Larger maps are untested** and may take much longer, hang or crash.

| Feature | State |
|---|---|
| Offline play, local saves, in-game menu | ✅ Works |
| Mods catalog and in-game merge | ✅ Works |
| Clothing mods: Nike Pack | ✅ Works |
| Emote mods | ❌ Not working yet |
| Custom maps: CS2 Mirage, brassy-bedroom, Slop Rider (also all three enabled together) | ⚠️ Playable; sometimes crash |
| Other custom maps | ❔ Not tested |
| 60 fps, offline | ✅ Works, with occasional stutters |
| Online play (and 60 fps in it) | ❔ Not tested |

## Build

See [ps5/README.md](ps5/README.md) for building and for how the PS5 port works.

## Credits and license

Released under the [GPL-3.0](LICENSE), like the projects it comes from.

- [interverti](https://git.lbxmb.fr/interverti) and [Ex](https://git.lbxmb.fr/Exxx): OrbiSkate
- [wra111th](https://git.lbxmb.fr/WRA111TH) and [Pooka](https://git.lbxmb.fr/pooka): OrbiSkate contributors
- [Dingo Shenanigans](https://github.com/Dingo-Shenanigans/ReSkate): ReSkate
- [RandomLuckyG](https://github.com/RandomLuckyG): PS5 port, launcher, custom maps, in-game mod merge
- [OpenOrbis](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain), [GoldHEN Plugins SDK](https://github.com/GoldHEN/GoldHEN_Plugins_SDK),
  [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk), [Dear ImGui](https://github.com/ocornut/imgui)

skate. is a trademark of Electronic Arts.
