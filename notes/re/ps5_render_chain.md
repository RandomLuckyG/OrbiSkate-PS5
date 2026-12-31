# Frame pacing and render chain (CUSA37423 1.29, PS5 fw 13.60)

Found 2026-12-29. Runtime addresses (image at 0x400000). "Measured" means a call counter or log on the console;
"read" means disassembly only.

## Rates

| Step | Address | 30 fps | with loop at 60 | Evidence |
|---|---|---|---|---|
| Game loop frame update (loop vt+0xf8) | 0x84e3ca0 | 30 | 60 | measured, returns to 0x84ec8ac |
| Client frame job (loop vt+0xc8) | 0x54d710 | 30 | 60 | measured |
| Render dispatch | 0x84edca0 | 30 | 30 | measured, up 0x84eed57 then 0x84ee933 |
| RenderingJob launch (from 0x84eddc4) | 0x660e870 | 30 | 30 | measured |
| RenderingJob fn 0x84ed8e0 -> GameRenderer vt+0x170 | 0x98a6650 | 30 | 30 | measured |
| "Rendering" frame, calls vt+0x178 | 0x84ede50 | 30 | 30 | read |
| GameRenderer vt+0x178, launches gameRendererJob1 (+0x288) | 0x98a67d0 | 30 | 30 | measured, from 0x84edf95 |
| gameRendererJob1 | 0x98a4120 | 30 | 30 | measured |
| World renderer | 0x7903730 | 30 | 30 | measured, from 0x98a42d4 |
| Present every swap chain | 0x47fbd0 | 30 | 30 | measured |
| Present one swap chain | 0x47fc50 | | | read |
| SubmitAndFlipForWorkload: thunk 0x9eae620, PLT 0xa43ec90, GOT 0xc246678 | | | | read + dlsym |

## The limiter

- Render loop thread around 0x84ee900: vt+0x1a8, vt+0x160 (waits), sync 0x8512710, vt+0x150 (dispatch, 0x84eed30).
- The wait is 0x7c7a620: period = 1.0 / double at [pacer+8], where pacer = [0xcd7c900]; it sleeps the rest of the
  period (call 0x50e1cb0, milliseconds). Read; sampled stacks sit in it (return address 0x7c7a740).

## For frame generation

- Flip: 0x47fc50(swapchain, frame). Swapchain fields: +0x14 buffer count, +0xa4 last buffer index, +0xa8 on,
  +0xa9 immediate, +0xac/+0xb0 flip mode selectors (0/0 = vsync), +0x438 and +0x458 flip resources, +0x44c video out
  handle, +0x460 flip counter, +0x470 array of buffer images indexed by buffer.
- Before the submit, 0x47fc50 transitions the colour image (0x4872b0 on +0xb8) and calls 0x4b3090 (flip timing).
- Swap chain list: frame object +0xc0..+0xc8 (argument of 0x47fbd0); frame +0xe8 is the graphics context.
- Not yet looked for: previous colour frame, motion vectors, depth. The Gnm submit is the point where a generated frame
  would be inserted.

## Ruled out as the cause of 30

PresentInterval (1), VSyncEnable (1), immediate flips, render scale 0.5, video out flip rate, the initfs settings
(PS4 and PS5 platform scripts set the same DefaultRenderFrequency 200).

## Fix (tested on the console, 2026-12-29)

Writing 60.0 over the 30.0 at [pacer+8], together with the loop rate, MaxSimFps, skater step and video out flip rate:
59.9 flips a second on San Vansterdam, stable for several minutes while skating (GPU about 6 %, CPU about 26-39 % on
the OnionHEN overlay). Not tested: custom maps at 60, a multiplayer session, the replay editor, turning it off again.

## How it was found

1. Loop rate, MaxSimFps and skater step at 60: the game loop ran 60 a second and the picture stayed at 30.0.
2. Each guess above was tried on the console and ruled out, one at a time.
3. The flip imports were found by address in the game's import table, then their callers in the executable.
4. Log-only call counters (stubs that change no argument register, after checking the prologue bytes) on the steps of
   the table showed where 60 turned into 30: between the client frame job and the render dispatch.
5. The render loop thread's sampled stacks sat in one wait; its disassembly divides 1.0 by the double at +8.

A first version of the counter stubs changed rcx (the compiler reached the globals through the GOT) and crashed the game
at start: the globals a naked stub touches must be `static`, and the built object disassembled before sending.

## The game's settings files

PS4 and PS5 platform scripts both set ThreeLaneTimeRegulator.DefaultRenderFrequency 200; only the Switch script sets 30.
Nothing found there explains the PS4 cap. The quality tier presets (target_30_present, target_60_sim) are named in the
executable and were not traced to what they set.

## Open

- A run in 60 mode froze on a custom map while thread stacks were being sampled; the cause was not separated.
- Map load on San Vansterdam: 5.8 s at 30 and 5.3 s at 60, one run each. The long wait on custom maps is the plugin's
  own 90 s (load_screen_probe.c); not measured at 60.

## The graphics driver imports

Found by looking up each function with `sceKernelDlsym` and searching the game's import table for the value:
`sceGnmSubmitCommandBuffers` 0xc246668, `SubmitAndFlipCommandBuffers` 0xc246670, `...ForWorkload` 0xc246678,
`SubmitCommandBuffersForWorkload` 0xc246680, `SubmitDone` 0xc246688, `DingDong` 0xc2466b0, `MapComputeQueue` 0xc2468e0.

## Frame generation, step 1: own compute shader (passed on the console, 2026-12-29)

`src/features/framegen/selftest.c`, off unless `framegen_selftest=1`. A shader assembled with llvm-mc
(`-triple=amdgcn -mcpu=bonaire`), its buffer descriptor in four user SGPRs, dispatched with hand-written PM4 packets
(SET_SH_REG with the compute bit, DISPATCH_DIRECT, CS_PARTIAL_FLUSH, ACQUIRE_MEM, WRITE_DATA label) through the game's
own `sceGnmSubmitCommandBuffers`, shader and buffers in WB_ONION direct memory. Result: submit 0, label written, 256 of
256 words right, on the first try. `llvm-objdump` cannot disassemble bonaire code.

Next steps, none started:
1. Read two display buffers from a compute shader (they are tiled: detile or sample them with the right tiling mode).
2. Present an extra frame between two real ones (a plain 50/50 mix first), with the game at 30: a second flip the game
   does not ask for.
3. Port the MihawkGen network (github mihawk-99/PS5_MihawkGen at c57232a, GPL-3.0 + MIT; Vulkan GLSL, about 20
   shaders and 1.7 MB of weights) to GCN. llvm-mc takes assembly only; a compiler route (clang OpenCL to amdgcn and an
   ABI shim) is not tried.

Limits: a PS4 title outputs at most 60, so this only turns 30 into 60, and native 60 already holds on San Vansterdam
with the GPU near 6 %.

## Frame generation: what others' code shows (read 2026-12-31, nothing run)

**v0idFPS** (github v0idwalker-ai855/v0idFPS `2577de3`, GPL-3.0-or-later): the closest base, PS4 games on a PS5, 30 to 60.
Its README: tried in one real game; one test version switched a console off.

- `gpu/fg_core.h`: the method, C, from two pictures only (no depth or motion vectors). Blocks of 16 x 16, a camera
  movement for the whole picture, the way of each block shared with its neighbours, still numbers and lines kept on top (our
  HUD), a scene cut shows the newer picture. `tests/fg.c` runs the same lines on the PC against real pictures.
- `gpu/fg.c`: the same for the PS4's GPU. **`gpu/build.py` compiles C to it** with `clang-18 -target amdgcn--amdpal
  -mcpu=bonaire`, then `llc-18`, after making the functions `amdgpu_cs`. That is the compiler route the step 3 above left
  open; our WSL has both, with the amdgcn target.
- `gpu/blob.c`: in place of `sceGnmSubmitAndFlipCommandBuffers`: own command list that waits for the picture, then runs the
  programs and flips ours first. Skate. imports `...ForWorkload` too (table above): the hook has to be on the one it uses.
- Tiled pictures are read and written through an image descriptor (T#) with tiling index 10, `alt` for the Pro layout: step 1
  above ("detile or sample") needs no detiling. Our game runs in Pro mode, so `alt` matters.
- Memory at 1920 x 1080: two pictures of about 8 MiB, 0.7 MiB of work space, a block of 0.1 MiB. Taken before the
  game takes all; `src/room.c` tells a game there is less when nothing is left. The 8 GiB mode may make that unneeded.
- Its safety rules, to copy: nothing is added with 6 or more flips waiting (the system takes 16; one refused leaves the GPU
  waiting for ever and the console goes down); an own picture is reused only after it left the TV; one is left out when
  the wait for it passes 18 ms; anything unusual is passed on untouched.
- `gpu/sharp.ll`: sharpening after AMD's RCAS, one more pass at the same hook. Useful with a lower render scale.

**VCFG** (github vcfg-labs/vcfg `ed06882`, MIT): PS4 with GoldHEN, no word on the PS5. Two or three generated pictures,
resolutions up to 3200 x 1800, a list of what went wrong per game: too little memory is the most common reason. Its rule: never
free memory or unregister pictures before the GPU, the commands and the screen are done with them.

**MihawkGen** (github mihawk-99/PS5_MihawkGen, GPL-3.0 + MIT): a small network, 2.2 ms at 4K by its README, needs only the
pictures. A better picture later; its shaders are Vulkan's and would need porting.

**LPZ-Framegen** (github Lilpez/LPZ-Framegen, GPL-3.0): one PS5 game. Ideas: steady delivery of the real pictures, and
making ours right after the next real one arrives, so that no frame of delay is added.

Order when it is built: 1. our own hook that only passes on and counts; 2. show the older picture twice (30 to 60 without
anything new: proves the flips and the memory); 3. `fg_core.h`; 4. the menu switch, off by default, 30 fps while it is on.
Credit goes to the README when the first code is taken.
