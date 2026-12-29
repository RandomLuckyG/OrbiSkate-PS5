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
- Fixes for a crash while merging mods and for the mod catalog running out of memory

**Custom maps**
- APPLY + RELOAD: merge in game and restart automatically
- Progress notifications, black-screen notice and a warning when a map fails to load
- Stuck loading screens are closed automatically

**Mod catalog**
- Thumbnails, sorting and category filters
- Download queue with progress, cancel and delete
- Interrupted downloads resume where they stopped

## Requirements

- A PS5 on firmware **13.60** (the only one tested) with `kstuff` and an ELF loader (`elfldr`, port 9021).
- Your own copy of `skate.` **CUSA37423**, update **1.29**.

## How to use

**Download `orbiskate-ps5-beta.elf` from the [latest release](https://github.com/RandomLuckyG/OrbiSkate-PS5/releases/latest)** (v1.1.0 beta 1).

> The beta adds firmware **14.23, 14.40 and 14.42** (use `kstuff-14xx.elf` there). The author tested it on 13.60 only:
> **it is not tested on 14.xx**, reports are welcome. The older stable build for 13.60 is `orbiskate-ps5.elf` in
> [v1.0.0](https://github.com/RandomLuckyG/OrbiSkate-PS5/releases/tag/v1.0.0).

1. Send the ELF file to the ELF loader, once after each console boot. A notification says it is ready.
2. Start the game. The plugin loads by itself every time the game starts.
3. Press **L3 + R3** in the game to open the menu.

### Mods and custom maps

1. Open the **MODS** page and install the mods you want from the catalog.
2. Enable them, then press **APPLY + RELOAD**.
3. The mods are merged while the game runs, then the game restarts by itself with them. This can take a few minutes.
4. Travel to your map from the menu.

> [!WARNING]
> **Going from one custom map to another is unstable** and can leave the game loading forever. Restart the game before
> travelling to another custom map.
>
> **A long load with no new notifications has failed.** If **2/3** does not follow **1/3** within about three minutes, the
> map is stuck in an endless load: close the game and start it again.

> [!IMPORTANT]
> **A custom map takes a few minutes to appear.** The loading screen may stay, or it may disappear and leave a **black
> screen**. This is expected: wait, and do not close the game. The plugin also changes the time of day by itself, so the
> sky may switch once you are in. If the screen is still black after 3 minutes, open the menu (**L3 + R3**) and change
> the time of day twice.

## Status

Tested on one console (2026-12-28).

**Only maps of about 150 MB have been tried. Larger maps are untested** and may take much longer, hang or crash.

| Feature | State |
|---|---|
| Offline play, local saves, in-game menu | ✅ Works |
| Mods catalog and in-game merge | ✅ Works |
| Custom maps: CS2 Mirage, brassy-bedroom, Slop Rider (also all three enabled together) | ⚠️ Playable. They take a few minutes to appear; brassy-bedroom sometimes hangs or crashes |
| Other custom maps | ❔ Not tested |
| 60 fps | ❌ Not working |
| Online play | ❔ Not tested |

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
