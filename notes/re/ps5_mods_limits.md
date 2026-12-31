# PS5: limits of the console that mods hit (1.29, fw 13.60, 2026-12-30)

The folders have new names since 1.3.0: `/data/ProsperoSkateMods` and `/data/ProsperoSkate`.

## Path depth under /data
Creating or renaming a file 9 folders under `/data` fails with EINVAL (0x80020016), for example
`/data/OrbiSkate/mods/<mod>/Win32/levels/game/x/y/file`. A `.w` temp file and a rename do not help.
Fix: mods folder moved to `/data/OrbiSkateMods` (renamed at plugin start, `plugin/main.c`), and a package's wrapper
folder is unpacked at the mod's root (`modmerge/live.cpp`). Seen on console: Nike Pack and FakeSteez install.

## Short directory scans
A scan of a mod's files sometimes returns fewer entries (the stamp changes and a map is rebuilt for no reason).
`file_lines` (`modmerge/vfs/merge.cpp`) now needs two equal scans. Seen on console: no second merge after that.

## Merge memory
Flexible memory left for the merge: 96 MiB heap, about 46 MiB more. With five mods and three maps (FakeSteez enabled)
the merge fails with `std::bad_alloc`, also with 16 MiB overflow arenas, and the game runs without mods. Which
allocation fails is not known.
