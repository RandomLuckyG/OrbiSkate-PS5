# The path loop that never ends (PS4 1.29)

Runtime addresses (image at `0x400000`). Crash seen on the console 2026-12-31 with 333-Skate_1_Improved 1.0.5 and
333-Skate_2_Improved 1.0.5 and 333-Skate_3_Improved 1.2.0, seconds after client state 13, the same backtrace in all three.

- Fault: `0x16b7369` writes to address 0, the game's own stop. The function (`0x16b6ef0`) commits memory; it was asked for
  `0xe0200000` bytes (3.5 GB) and ran out with 180 MiB to go.
- Asked by a vector that doubles (`0x6269c0` > `0x63a260`, elements of 56 bytes), called at `0x66b0995`.
- The loop `0x66b0070`..`0x66b09e0` in `0x66af740` takes the next node of the last one (links at node +0x18, each with its target
  at +0x28 and a flag at +0x6a), adds the distance to `[rbp-0xe0]` and goes on while there are fewer nodes than
  `[rbp-0xf0]`, or the length is under 16.0, or a flag (`[rbp-0x108]`) is set. No node to go on to: out at `0x66b0a1c`.
- So links in a circle whose length stays under 16 m, or whose flag stays set, keep it going. Which of them, and whether the nodes
  come from the map, San Van or a mistake of our merge: **not known**. What moves along them (a car, a train): not known.
- Bounded by `src/features/world/path_guard.c`: 47 bytes at `0x66b09b3` (module offset `0x62b09b3`), out after 2048 nodes. No jump
  of the function lands inside the 47 bytes (checked with capstone).

## On the console (2026-12-31, 8 GiB on)

Skate 1 with the bound: "path_guard: written ... read back matches", played for the 55 s of the test and seen in pictures, no
crash, the last 30 s without a picture over 20 ms. Without it: crash within 14 s of the load. That the bound cures the
crash is therefore shown on Skate 1; why the loop does not end is still not known.
