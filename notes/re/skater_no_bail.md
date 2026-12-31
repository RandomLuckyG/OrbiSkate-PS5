# No Bail: physics state selector (1.29)

Confidence: **`probable`** (IDA `eboot_129.i64`, 2026-10-21, never run on the console).
ReSkate: `Extension/Skater/no_bail.cpp` `choose_state`, `Build/20260929/no_bail.h` `choose_physics_state_contract` (PC RVA `0x4745a70`).

| site | offset (IDA - 0x400000) | first 16 bytes |
|---|---|---|
| `choose_physics_state` (IDA `0x86d40a0`, 6782 bytes) | `0x82d40a0` | `55 48 89 e5 41 57 41 56 41 55 41 54 53 48 81 ec` |

## Proof
- `uint32(selector, current)` returning state codes 100..702; its returns include 300 (WipeoutGround) and 504 (Offboard), as the PC selector.
- Same shape as PC: `state ± 100` ladder, tests `ctx & 0x8000` (bail request, `context+13c4` bit 15) before `return 300`.
- Single caller `0x8630440` (IDA, 369 bytes): the remap 300 -> 504 of the PC caller.
- Prologue (20 bytes, no RIP use): `push rbp; mov rbp,rsp; push r15..r12; push rbx; sub rsp,0xc8`. The function may read xmm0/xmm1 (decompiler shows two float inputs): the hook forwards both.

## Plugin
`src/features/skater/no_bail.c`: forwards, and returns `current` instead of 300 while `no_bail=1`. Hook key `no_bail_hooks`, toggle `no_bail` (SKATER page).
Differences from ReSkate (on purpose, first step): every selector is filtered (no local-skater check); the cause collector
(`reset_bail_causes`), the animation request (`context+13d4` bit 27) and the impact calls are not touched, so the bail animation may still play.
To check on console: the skater stays on the board/feet at a wipeout, no crash, no stuck state.

## Console, 2026-12-31 (PS5, fw 13.60)
The hook runs and follows the states. A wall hit in the air still threw the skater off: `201 -> 504` with the dismount bit (word E
bit 8, PC `+0x13d4`) up, which the hook took for the player's own dismount. So the game raises that bit for a fall too. Now it counts as the
player's only when Triangle was down in the last second (`stepping_off`, `dark_pop.c`); else the bit is cleared in the air and the 504 held.

Later runs the same evening:
- Most wall hits are `100 -> 504` on the ground, without Triangle. Holding the state there (tried, taken out) keeps only the feet on the board:
  the body is falling already, is thrown about (2.6 s in the air once) and the game asks for the fall again every 330 ms.
- So the fall has to be stopped before it is decided. `kNoBail` (`tuning.cpp`): while No Bail is on, 77 limits of `SkatePhysicsTuning`
  (`physicswipeout.wipeout_ground* / air* / grind*`, the onboard force and squash limits, landing speeds, sudden stops) are 1000 times as high and
  the checks `wipeoutcheckforsquashedskeleton` and `wipeoutcheckforbadlanding` are off. What they do is taken from their names.
  **Not enough: the skater still fell**, words A `2203c04003d00000`, C `0000000020000600`, E `0000003080000500` (E bit 8 up).
- The selector's case 100 tests `[ctx+0x13c2] & 0x100` first and returns 504 for it alone (IDA `0x86d434f`). Cleared before the selector on the
  ground too: one wall hit was ridden out, at another the game raised it again every step for 250 ms and the user saw a fall.
- **State: off by default, the switch works, a small red WIP under it** (the user, 2026-12-31).
- Next: who raises E bit 8 on a hit. In `0x8600000..0x8740000` no writer puts in 0x100 by itself (the copies at `0x862ce80..0x862fa20` were read by a
  search for `shl 8` / `or 0x100` only). The body falls apart from the selector: ReSkate answers in the skeleton response (`0x8650520`,
  `(rig, wipeout, dt)`, hooked by `physics_steps.c`); try `wipeout` = 0 there.
