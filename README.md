<img src="assets/prosperoskate_banner.jpeg" alt="ProsperoSkate" width="100%">

# ProsperoSkate

**`skate.` on a PS5: offline, at 60 fps, with mods and custom maps.**

ProsperoSkate is a PS5 port of [OrbiSkate](https://git.lbxmb.fr/interverti/orbiskate), the PS4 plugin by **interverti** and
**Ex** based on [ReSkate](https://github.com/Dingo-Shenanigans/ReSkate). It runs the PS4 version of the game on a PS5 from
one ELF file, and no HEN toolbox is needed. Ported by [RandomLuckyG](https://github.com/RandomLuckyG).

[**Download**](https://github.com/RandomLuckyG/ProsperoSkate/releases/latest) ·
[Install](#install) ·
[What the port achieved](#what-the-port-achieved) ·
[Map compatibility](COMPATIBILITY.md) ·
[Known issues](#known-issues) ·
[Build](ps5/README.md)

![CS2 Mirage running on PS5](docs/screenshots/mirage-2.jpg)

| CS2 Mirage | Slop Rider | brassy-bedroom |
|---|---|---|
| ![CS2 Mirage](docs/screenshots/mirage-1.jpg) | ![Slop Rider](docs/screenshots/slop-1.jpg) | ![brassy-bedroom](docs/screenshots/bedroom-1.jpg) |

## Features

### Performance

- **60 fps**, on by default, in step with the screen.
- **CPU boost:** runs the processor at its fastest speed, 3200 MHz.
- **GPU boost:** 2000, 2100 or 2200 MHz instead of 1800 MHz.
- **8 GB memory mode** instead of 5.25 GB, on by default, for big maps and more mods.
- **Render scale** and stretched resolution, a performance HUD, and the console's temperature and clock speeds in the menu.

Both boosts are off by default and switch themselves off when the console gets too warm. On the map we measured they gave no extra
frames, because it already held 60 fps. They may help on heavier maps.

### Custom maps

- **Fast switching:** go from one custom map to another, or back to the game's own maps, without restarting the game.
- **Much shorter loading:** brassy-bedroom shows after 16 seconds instead of 75.
- **Big maps:** Skate 1, 2 and 3 Improved, South Florida, Tokyo 2026 and more. See the [tested maps](COMPATIBILITY.md).
- A travel list with pictures that marks the map you are on.

### Mods

- **A mod catalog in the game**, with pictures, sorting, categories and a download queue. Interrupted downloads resume.
- **Merging on the console:** pick your mods and press **APPLY + RELOAD**. No PC needed.
- **Mod updates:** the menu finds newer versions of your mods and installs them.
- **Our own clothes and decks**, installed at the first start. Remove them and they stay removed.
- **Script plugins (Luau)**, off by default. Not every plugin is supported.

### In the game

- **An in-game menu**, opened with **L3 + R3**, with button shortcuts of your choice.
- **Physics presets**, such as Super Ollie, Fast Spins, Moon Jump and Realistic. They can be combined.
- **Cameras and practice:** first person, freecam, noclip, No Bail (work in progress), game speed, and saved spots on each map.
- **World:** time of day, sky, wind, fog and picture effects.
- **Offline play** with local saves, and your own music in the game's player.

Many of the in-game tools come from OrbiSkate. Tools that nobody has tried on a console yet say so in the menu.

### On the console

- **One ELF file**, sent once per console boot. The launcher loads everything each time the game starts.
- **Our own icon** for the game on the home screen, which can be switched off.
- **A notice when a new release is out.**

## What the port achieved

OrbiSkate was made for the PS4. These are the problems that had to be solved on the PS5:

| Problem on the PS5 | Result |
|---|---|
| Nothing loads a PS4 plugin into the game, and the system refuses to load it from `/data` | Our own launcher maps the plugin into the game each time it starts. You send one ELF, once per console boot |
| The game is locked to 30 fps | 60 fps, in step with the screen's real 59.94 Hz, which removed a regular shake |
| Jumping on foot lost its height at 60 fps | The jump gets its speed back |
| Merging several mods ran out of memory | A merge that needs less memory, so larger sets of mods fit |
| Large maps did not fit in the game's memory | An 8 GB memory mode, on by default, and more room for map meshes |
| Skate 1, 2 and 3 Improved crashed after loading | The endless loop behind it was found in the game and stopped. All three now load |
| Custom maps stayed behind the loading screen | brassy-bedroom shows after 16 seconds instead of 75 |
| Leaving a custom map never finished loading | You can move between custom maps and the game's own maps without a restart |
| Mods with deep folders, such as Nike Pack, did not install | They install |

The research behind each fix, with addresses and evidence, is in [`notes/re/`](notes/re/).

## Requirements

- A PS5 on firmware **13.60, 14.23, 14.40 or 14.42**. We test on 13.60; users report that it runs on 14.42.
- `kstuff` and an ELF loader (`elfldr`, port 9021). Use `kstuff.elf` on 13.60.
  On 14.xx the kstuff must turn ASLR off: use [kstuff-ng-p2k](https://github.com/Pharaoh2k/kstuff-ng-p2k/releases) 1.06.1 or newer.
  `kstuff-14xx.elf` from kstuff-ng v1.06 does not work: it leaves ASLR on, and the launcher then says "unexpected game code".
- `skate.` **CUSA37423** with update **1.29**. See [OrbiSkate](https://git.lbxmb.fr/interverti/orbiskate) for the fpkg.

## Install

1. Download `prosperoskate.elf` from the [latest release](https://github.com/RandomLuckyG/ProsperoSkate/releases/latest).
2. With the game closed, send the file to the ELF loader. Do this once after each console boot.
3. Wait for the notification that says it is ready, then start the game.
4. Press **L3 + R3** in the game to open the menu.

### Add mods and custom maps

1. Open **MODS > GET MODS** and install what you want.
2. Enable the mods in **MODS > INSTALLED**, then press **APPLY + RELOAD**.
3. The game merges the mods and restarts by itself. This can take a few minutes.
4. To play a custom map, choose it in **MAP > TRAVEL**.

### Update from an older release

Close the game before you send the new ELF. Your mods, settings and save move to the new folders by themselves:

| | Now | Before |
|---|---|---|
| Mods | `/data/ProsperoSkateMods` | `/data/OrbiSkateMods` or `/data/OrbiSkate/mods` |
| Settings, saves and logs | `/data/ProsperoSkate` | `/data/OrbiSkate` |

Older releases do not see the new folders, so going back to one means moving them back by hand.

## Status

Version **1.3.0**, tested on one console with firmware 13.60.

| Feature | State |
|---|---|
| Offline play, local saves, in-game menu | ✅ Works |
| Mod catalog, merging and updating mods | ✅ Works |
| Clothing and deck mods | ✅ Works |
| Custom maps | ✅ Works, with rare crashes. [Tested maps](COMPATIBILITY.md) |
| Moving between maps | ✅ Works, with rare crashes on arrival |
| 60 fps | ✅ Works, on the big custom maps too |
| 8 GB memory mode | ✅ Works |
| CPU and GPU boost | ✅ Works; off by default |
| No Bail | 🚧 Work in progress, off by default. You can still fall after some hits |
| Emote mods | ⚠️ Partly: the FakeSteez emote works, others are not tested |
| Script plugins (Luau) | ⚠️ Off by default. The camera plugin [Filmer](https://thunderstore.io/c/reskate/p/neekgate/Filmer/) works, with its follow and Lock On cameras but without the fisheye look. Not every plugin is supported, and one may work only in part |
| Multiplayer, Discord status | 🚧 Switched off, not tested on PS5 |

## Known issues

- **A custom map can crash** with a GPU fault, usually within seconds of loading. Start the game again.
- **A loading screen can stay forever** now and then. If it is still there after a few minutes, close the game and try again.
  Skate 3 Improved is the exception: it can need about 5 minutes.
- **Big maps had short tests**, a few minutes each. If one stutters for you, please report it.
- **Very detailed maps can miss objects**, because they fill all the object slots the game has.
- **With several large mods enabled**, a texture can be left out.

### Report a problem

Open an [issue](https://github.com/RandomLuckyG/ProsperoSkate/issues) with your firmware, what you did and what happened, and attach these files from
`/data/ProsperoSkate/` (over FTP):

- `prosperoskate.log` and `launcher.log`: the last start of the game.
- `prosperoskate-previous.log`: the start before it. **If you started the game again after a crash, the crash is in this one.**

Do not post your console's IP address or PIN.

## Planned

- Longer tests of the big maps at 60 fps
- Support for more plugins and emote mods
- No Bail: the skater still falls after some wall hits
- A first multiplayer test on the PS5
- Frame generation, as an option

## How it was researched

The PS5 work was done on a real console with **[ps5-mod-env](https://github.com/RandomLuckyG/ps5-mod-env)**, RandomLuckyG's
PS5 modding, debugging and reverse-engineering studio. It loaded the first builds into the running game, read the game's
memory, collected logs and crash reports, and pressed buttons and took screenshots for tests. **You do not need it to play.**

## Credits

- [interverti](https://git.lbxmb.fr/interverti) and [Ex](https://git.lbxmb.fr/Exxx): OrbiSkate
- [wra111th](https://git.lbxmb.fr/WRA111TH) and [Pooka](https://git.lbxmb.fr/pooka): OrbiSkate contributors
- [Dingo Shenanigans](https://github.com/Dingo-Shenanigans/ReSkate): ReSkate
- [RandomLuckyG](https://github.com/RandomLuckyG): the PS5 port, launcher, custom maps, in-game mod merge and
  [ps5-mod-env](https://github.com/RandomLuckyG/ps5-mod-env)
- [NeoEnabler](https://github.com/gasb07/NeoEnabler) by gasb07: the 8 GB memory mode and the clock boosts in the launcher
  ([its files](ps5/launcher/neo/README.md), GPL-3.0-only)
- [ps-patch-system](https://github.com/illusionyy/ps-patch-system) by illusion: two of those files (Apache-2.0)
- [OpenOrbis](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain),
  [GoldHEN Plugins SDK](https://github.com/GoldHEN/GoldHEN_Plugins_SDK),
  [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) and [Dear ImGui](https://github.com/ocornut/imgui)

## License

[GPL-3.0](LICENSE), like the projects it comes from.

ProsperoSkate is a fan project. It is not affiliated with or endorsed by Electronic Arts or Full Circle. skate. is a trademark
of Electronic Arts.
