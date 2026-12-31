# The game loop's clock and `MaxVirtualTicks` (CUSA37423 1.29)

Read 2026-12-31 in the disassembly only, nothing measured. Runtime addresses (image at `0x400000`).

## MaxVirtualTicks does nothing

`SimulationTimeSettings` records (24 bytes: name hash, offset, type) from `0xbd51860`, in the order of the names at
`0xa51de0b`. The settings object is cached in `0xc80e2e8`.

| Field | Record | Offset | Type |
|---|---|---|---|
| SynchronizeServerAndClientTickFrequencies | `0xbd51860` | `0x3d` | bool |
| MaxSimFps | `0xbd51878` | `0x24` | float |
| ForceSimRate | `0xbd51890` | `0x34` | int |
| **MaxVirtualTicks** | `0xbd518a8` | `0x28` | int |
| ForceDeltaTime | `0xbd518c0` | `0x20` | float |
| ForceUseSleepTimer | `0xbd518d8` | `0x3c` | bool |
| TimeScale | `0xbd518f0` | `0x2c` | float |
| DebugFrameDelayMs | `0xbd51908` | `0x38` | int |
| DedicatedServerSleepInMsDuringLoading | `0xbd51920` | `0x30` | int |

- One place reads it (`0x84f03de`, in `0x84f0390`): at least 1, put at +8 of a small block with the mode (2) and TimeScale,
  given to the clock's update `0x8512ba0` (its only caller).
- That function and `0x8512a50`, which it goes to in mode 2, read +0 and +4 of the block, never +8. The number of ticks it
  returns (+0x20 of the result) is always 1 (`0x8512bf4`).
- So raising it cannot give two steps after a late frame. Searched: the loads of the cached pointer. A read through
  another way was not looked for.

## What the clock does (mode 2, `0x8512a50`)

Clock object: +0x18 rate, +0x20 step in ns, +0x28 time source (slot 0: now, slot 1: sleep), +0x38 when the next step is due,
+0x54 passed to the sleep. `game_loop_set_sim_rate` (`0x54d170`) writes +0x18 and +0x20 (`1e9 / rate`, whole).

1. due += step.
2. Early: sleep until due. The step's time is exactly one step.
3. Late: the time is one step + the delay, **at most two steps**, and due = now: the lateness is forgotten, not made up.

The clock's time so covers a delay of one frame. The simulation still takes one step of its fixed length each time (the
half speed seen on the console at rate 60 with 30 frames, `render_fps60.md`): a late frame is lost game time.

## What it means for the stutters

There are three waits in a frame, not two:

| Wait | Rate with 60 fps on | Where |
|---|---|---|
| the game loop's clock | 60.000 | above |
| the render loop's limiter | 60.0 (200 was tried as `fps60_vsync=1`, no help, removed) | `ps5_render_chain.md` |
| the screen | 59.94 (assumed; 59.9 flips measured) | video out |

The loop makes 0.06 pictures a second more than the screen shows: one too many about every 17 seconds. If nothing holds
the loop back, a picture is then dropped or shown late, however fast the console is. A guess until it is seen in the frame log:
slow frames about 17 s apart, with short game and plugin times, would fit it.

The experiment that became the fix (`fps60_step`): the clock's step (+0x20) at 59.94, only while +0x18 reads 60 and +0x20
16,666,666. The game runs 0.1 % slower.

## Measured on the console (fw 13.60, 2026-12-31, `frame_log`)

- 600 pictures take 10,010,000 us, again and again: the screen is at 59.94 (16,683.33 us), now measured.
- In the same time the game takes 600 or 601 steps, 600.67 on average over six windows at the title screen: the loop is at
  60.000. So about one step every 17 seconds is never shown.
- That gives **no late picture**: 0 of 600 over 20 ms in every window. The guess above ("slow frames about 17 s apart") was
  wrong, a skipped step does not show in the gaps between pictures. `frame_log` now also counts the pictures with no step
  and with two.
- `fps60_step=1` (`src/features/render/fps60.c`, on by default) sets the step to 16,683,333 ns.

### The cause of the shaking, and the fix (Community Center, the same presses each time, about 2 minutes a run)

| Run | late pictures (over 20 ms) a minute | pictures with no step | with two steps |
|---|---|---|---|
| everything off | 0.5 | 59 | 63.5 |
| `fps60_vsync=1` | 5.5 | 53 | 57 |
| `fps60_step=1` | 0 | 3 | 0.5 |
| `fps60_step=1 cpu_boost=1` (3200 MHz, 44 C) | 0 | 0 | 0 |
| `fps60_step=1 gpu_boost=1` (2200 MHz asked, 44 C) | 0.5 | 0 | 0.5 |

- Off: the bad pictures come in bursts, about 15 with no step and 15 with two, once per drift through the screen's change (about
  17 s). The frame rate reads a perfect 60 meanwhile. With the step on: 0 and 0 for whole minutes, on San Van too. The 3 are
  from the seconds after the load.
- Counted when a picture is shown, not from the picture's content. Whether it is the stutter the user feels: only they can say.
- The boosts add nothing measurable here: without them no picture is late either.
- With equal rates the distance between step and picture stays as it is; near nothing, the shaking would last.
  `fps60_phase.h` sees that and moves the loop by 4 ms (PC test `ps5/launcher/test/phase_test.c`: 312 bad pictures in 20 s
  without it, 0 after the move). On the console, in the 8 GiB run on Community Center, shaking began after a late picture,
  it moved once, and then 0/0 to the end.
- Skate 1 Improved (8 GiB, `fps60_step=1`): the last 30 s without a late picture, 0/0.
