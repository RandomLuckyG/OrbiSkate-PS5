# Mesh streaming pool size (PS4 1.29)

Found statically in the 1.29 eboot, 2026-12-31. Module offsets (IDA ea = offset + `0x400000`). **Not validated on console.**

| What | Offset | Evidence |
|---|---|---|
| MeshStreamingSettings TypeInfo | `0xc9694d0` | its static initializer (`0x7799c50`..) stores TypeInfoData `0xc337938` there and names it with the string at `0xa354c4e` "MeshStreamingSettings" |
| TypeInfoData | `0xc337938` | size `0xd0`, 67 fields, field array `0xbcbc6c0` |
| PoolSize record | `0xbcbc7b0` | field 10 of the array; the initializer registers field names with their index, and 10 is "PoolSize". Name hash `0xe62b02f5`, offset `0x88`, type `0xc8b68d8` (uint32) |

Use: the only code found that reads `+0x88` as a size is `0x7568840` (called from `0x970f4dd`). It takes PoolSize `<< 10` and PoolHeadroomSize
(`+0xa0`) `<< 10` in 32 bits, so the unit is KiB and the sum must stay below 4 GiB. It compares them with the sizes of
the pool in place (`+0x2da788`, `+0x2da78c`): the same, the pool stays; different, it is released and "MeshStreamingPool"
is made again. It does nothing when meshes are still in use (`0x7560fe0` returns 0) and is asked again later.

`src/features/world/mesh_pool.c` raises it before a custom map's load as ReSkate does (`mesh_pool_for_load`): the game's
size + 1.5 x the map's meshes, at most half of the largest free direct memory block, at most 3.5 GiB.

MeshSettings.GlobalLodScale, found the same way: TypeInfo `0xc9690c8`, TypeInfoData `0xc337840` (size `0x80`, 27 fields,
array `0xbcbc3d0`), named "MeshSettings" by its initializer (`0x7799386`), which registers "GlobalLodScale" with index 7
(`0x77995e7`). Record 7 is `0xbcbc478`: hash `0x101750ef`, offset `0x38`, float. Lowered to 1 (or `mesh_lod_scale` of the
menu file) while the map's meshes do not all fit, as ReSkate's `lod_scale`. If the PS4 value is 1 already, it does nothing.

Not known: the game's own size on PS4 (the log line `mesh pool:` prints it), where the pool's memory comes from, whether
direct memory is free while the game runs, and whether a small pool is what stops maps here. On PC it is
(ReSkate's comment: the level never finishes loading, or the skater is invisible after 180 s).

## How much memory there is (2026-12-31, not measured on the console)

- The game runs in PS4 Pro mode on the PS5: earlier console logs say "neo mode 1" and load `libSceGnmDriverForNeoMode`.
- shadPS4 (`src/core/libraries/kernel/memory.h`) gives a Pro game 5888 MiB in all, a base PS4 game 5248 MiB, both with
  the flexible memory in them. An emulator's numbers, not Sony's.
  NeoEnabler (gasb07, commit `ed0349c`) gives 5.25 GiB as the stock direct memory budget and raises it to 8 GiB.
- The game allocates direct memory as it needs it, it does not take all of it at the start: `0x12b9b50` and `0x12b9c80`
  call sceKernelGetDirectMemorySize (`0xa040d40`) and sceKernelAllocateDirectMemory (`0xa040e60`). It also subtracts a
  counter at `0xc4a9cd0` from the total and reports "MemoryTotalMB" (`0x80eb15a`).

The maps' own meshes, every level of detail, MiB, as the merge measures them: Southbank 16, Mirage 55 (works on the
console), Slop Rider 125, TITS 287, Schoolyard 619, Tokyo 719, South Florida 806, Timber Ridge 821, Skate 3 1278,
Skate 1 1428, Skate 2 1843, Venice 2796. ReSkate's 1.5 x of the big ones is more than the console can give next to the
game itself, so they depend on streaming with a smaller pool.

## Measured on the console (2026-12-31, fw 13.60, 8 GiB on)

- Direct memory in all 8650752 KiB; largest free block when a map is asked for about 5.0 GiB (5035520 KiB with Skate 3).
- The game's own pool: 413344 KiB (the Skate 3 run's `mesh pool:` line).
- Pool set for the load: Skate 3 2375834 KiB (meshes 1308327), Skate 1 2607053, Skate 2 2911904. The formula fits, rc 0.
- All three load in 34 s and then crashed for another reason: `world_path_loop.md`.
