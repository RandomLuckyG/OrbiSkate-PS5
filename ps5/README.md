# ProsperoSkate: the PS5 side

How the port is built and how it works. To install and play, see the [main README](../README.md).

The port is a fork of [OrbiSkate](https://git.lbxmb.fr/interverti/orbiskate) `v0.2.0` (`d6cc841`). It runs the plugin with the
**PS4** game `skate.` (`CUSA37423`, update `1.29`) on a **PS5**, with no HEN toolbox needed.

## How it works

1. `prosperoskate.elf` is sent to the ELF loader. It holds the launcher (`ps5/launcher/`) and the plugin.
2. The launcher stays running and waits for the game. A newer copy replaces the older one.
3. Each time the game starts, the launcher maps the plugin into it, resolves its imports and starts it.
4. The plugin checks the expected bytes at every address before it hooks or patches the game. If they differ, it logs that and
   skips the feature.

## Build (WSL Ubuntu)

Needs [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) in `/opt/ps5-payload-sdk` for the launcher.

```bash
git submodule update --init --recursive
wsl -d Ubuntu-24.04 -u root -- bash /mnt/c/<path-to-repo>/ps5/build_in_wsl.sh
```

Output in `build-output/`: `prosperoskate.elf` (launcher with the plugin inside), `orbiskate.elf`, `orbiskate.prx`.

## What differs on the PS5

### Loading

- `sceKernelLoadStartModule` refuses files outside `/app0` (`0x8002000d`), so the launcher maps the plugin itself.
- `mmap(RWX)` silently drops execute; `mmap(RW)` followed by `sceKernelMprotect(RWX)` works.
- `pthread_setspecific` crashes when called from an unregistered module; it is wrapped through a `call rax; ret` gadget
  in the game's `eboot.bin`.

### Mods

- The mods merge and the catalog use their own heap; GoldHEN's syscall 500 is not used.
- Two mods of our own (clothes and decks) are put in the mods folder at the first start, and worn once (`builtin_mods`).
- Mods are kept in `/data/ProsperoSkateMods`: the console refuses a file nine folders under `/data`.
- Merged mods are layout files. Luau plugins are separate and off by default (`plugins`). If a start ends before the world has been
  up for 20 seconds, the plugins are turned off.

### Maps and frame rate

- Entering a custom map, the plugin cuts the wait for world quality to 3 s (`fast_map_fade`).
- Leaving a custom map waited for a deck picture that never came; the plugin lets it end (`exit_stream`).
- The jump on foot lost its speed at 60 fps; the plugin gives it back (`jump_60`).
- The game's step follows the screen's 59.94 Hz instead of 60.000 (`fps60_step`):
  [game_loop_clock.md](../notes/re/game_loop_clock.md).
- An endless loop in the game's path code crashed the Skate 1, 2 and 3 maps; the plugin stops it (`path_guard`):
  [world_path_loop.md](../notes/re/world_path_loop.md).

### Console

- The launcher gives skate. 8 GB of memory instead of 5.25 GB (`memory_8gb`, on by default), and can raise the CPU and GPU clocks
  (`cpu_boost`, `gpu_boost`, off by default). Both use code from [NeoEnabler](launcher/neo/README.md).
- The launcher puts our icon on the game in the home screen, once: it then keeps `home_icon_set=1` in `menu.ini` and does not
  touch the pictures again. `home_icon=0` (or the switch in the menu) brings the game's own back.
  Either shows after the next restart of the console.
- At the start the plugin asks GitHub for the newest release and only tells when there is one (`update_check`); the original's
  updater, which installs through GoldHEN, is not used.

## Settings

Defaults are in `src/core/config.c`. `/data/ProsperoSkate/config.ini` changes them, and `menu.ini`, written by the menu, wins over both.

## Developer tools

`check_addresses.py` checks the 1.29 addresses against your own `eboot.bin`.

Research on the console (live memory, logs, crash reports, virtual controller) uses
[ps5-mod-env](https://github.com/RandomLuckyG/ps5-mod-env).
