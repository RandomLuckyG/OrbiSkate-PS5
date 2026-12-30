# OrbiSkate-PS5

A fork of [interverti/orbiskate](https://git.lbxmb.fr/interverti/orbiskate) (from `v0.2.0` / `d6cc841`,
**GPL-3.0-or-later**) that runs the plugin with the **PS4** game `skate.` (`CUSA37423`, update `1.29`) on a **PS5**,
without GoldHEN. All credit for the plugin goes to **interverti**, **Ex** and the
[OrbiSkate](https://git.lbxmb.fr/interverti/orbiskate) contributors, and to the
[ReSkate](https://github.com/Dingo-Shenanigans/ReSkate) team. Fan project, not affiliated with Electronic Arts or
Full Circle. Use your own copy of the game.

**Ported by [RandomLuckyG](https://github.com/RandomLuckyG):** the launcher, loading the plugin without GoldHEN, custom
maps, merging mods in the running game, the mods catalog fixes and the download queue.

![Custom map on PS5](../docs/screenshots/bedroom-1.jpg)
![Custom map on PS5](../docs/screenshots/bedroom-2.jpg)

## Requirements

- A PS5 on firmware 13.60, 14.23, 14.40 or 14.42 with `kstuff` (`kstuff-14xx` on 14.xx) and an ELF loader (`elfldr`,
  port 9021).
- Your own `skate.` `CUSA37423` with update 1.29.

## Use

1. Send `orbiskate-ps5.elf` to the ELF loader, once per console boot.
2. Start the game. The launcher stays running and loads the plugin each time the game starts.
3. In the game, `L3 + R3` opens the menu.

Mods are on the **MODS** page. After changing the list, **APPLY + RELOAD** merges in the running game, restarts it by
itself and starts with the new mods.

## Status

What works and what is still in progress: [main README](../README.md#status).

## Build (WSL Ubuntu)

Needs [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) in `/opt/ps5-payload-sdk` for the launcher.

```bash
git submodule update --init --recursive
wsl -d Ubuntu-24.04 -u root -- bash /mnt/c/<path-to-repo>/ps5/build_in_wsl.sh
```

Output in `build-output/`: `orbiskate-ps5.elf` (launcher with the plugin inside), `orbiskate.elf`, `orbiskate.prx`.

## What differs on the PS5

- `sceKernelLoadStartModule` refuses files outside `/app0` (`0x8002000d`), so the launcher maps the plugin itself.
- `mmap(RWX)` silently drops execute; `mmap(RW)` followed by `sceKernelMprotect(RWX)` works.
- `pthread_setspecific` crashes when called from an unregistered module; it is wrapped through a `call rax; ret` gadget
  in the game's `eboot.bin`.
- The mods merge and the catalog use their own heap; GoldHEN's syscall 500 is not used.
- Entering a custom map, the plugin cuts the wait for world quality to 3 s (`fast_map_fade`).
- Leaving a custom map hangs, so the game is restarted and travels after the boot (`map_restart`).
- Mods are kept in `/data/OrbiSkateMods`: the console refuses a file nine folders under `/data`.
- Update checks are off, so an upstream build does not replace this one.

## Developer tools

`check_addresses.py` checks the 1.29 addresses against your own `eboot.bin`.

Research on the console (live memory, logs, crash reports, virtual controller) uses
[ps5-mod-env](https://github.com/RandomLuckyG/ps5-mod-env).
