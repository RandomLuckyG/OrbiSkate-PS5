// SPDX-License-Identifier: GPL-3.0-or-later
//
// Render scale. The plugin's own 60 fps swap-chain patch was retired on 2026-10-25: 60 fps now comes from Pooka's
// optimized initfs, installed through the AFR plugin. That initfs disables the replay editor, which crashes and locks
// the game at 30 fps (see README). The plugin no longer patches the flip rate or writes the game's 60 fps settings.
//
// Render scale: GameRenderSettings.ResolutionScale, read on every view (sub_79049E0 +0x164). notes/re/render_fps60.md

#include "core/common.h"
#include "features/render/fps60.h"
#include "features/render/fps60_phase.h"

static volatile float g_scale_want, g_scale_now; // render scale asked from the menu (0: the game's own) / in place

#if defined(ADDR_GAME_RENDER_SETTINGS_TYPE)
static void scale_tick(void) {
    static int state; // 0 unchecked, 1 ready, -1 off
    static uint32_t off;
    static uint64_t cache;
    static float found;
    static int holding;
    if (!state) {
        uint64_t record = checked_function("setting_resolution_scale");
        off = record ? stall_u32(record + 8) : 0;
        state = off && off + 4 <= 0x200 ? 1 : -1;
    }
    uint64_t o = state > 0 ? settings_object(g_base + ADDR_GAME_RENDER_SETTINGS_TYPE, &cache) : 0;
    if (!o || !readable(o, 0x200, NULL, NULL))
        return;
    volatile float *scale = (volatile float *)(o + off);
    float want = g_scale_want;
    if (want > 0) {
        if (!holding) {
            found = *scale, holding = 1;
            rs_log("ProsperoSkate: [+%lu ms] render scale: %.2f found, %.2f set", elapsed_ms(), (double)found, (double)want);
        }
        if (*scale != want)
            *scale = want;
    } else if (holding) {
        *scale = found, holding = 0;
        rs_log("ProsperoSkate: [+%lu ms] render scale: %.2f back", elapsed_ms(), (double)found);
    }
    g_scale_now = *scale;
}
#else
static void scale_tick(void) {}
#endif

// 60 fps (on by default, menu switch saved). Three levers together: the render loop's frame limiter, the video out's flip
// rate and the game loop's simulation rate, which takes one step a frame: where flips fall short of 60 the game runs slower
// (notes/re/render_fps60.md). It stays on anyway, through level loads too: the player's choice.
int32_t sceVideoOutSetFlipRate(int32_t handle, int32_t rate); // 0: 60 Hz, 1: 30 Hz

static volatile int g_60_want;

// The render loop sleeps each frame up to 1 / rate seconds (the limiter's object, notes/re/ps5_render_chain.md): 30 there
// keeps the picture at 30 whatever the video out and the game loop do. Far above 60 gave more late pictures, not fewer
// (measured 2026-12-31, notes/re/game_loop_clock.md).
#define LIMITER_RATE 60.0

static void pacer_apply(int on) {
#if defined(ADDR_FRAME_PACER)
    static const uint8_t head[17] = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x83, 0xec, 0x28};
    static int state;
    static double raised; // what we wrote, 0: nothing
    uint64_t pacer = 0;
    if (!state) {
        state = readable(g_base + ADDR_FRAME_PACER_WAIT, sizeof(head), NULL, NULL) &&
                        !memcmp((const void *)(g_base + ADDR_FRAME_PACER_WAIT), head, sizeof(head))
                    ? 1
                    : -1;
        if (state < 0)
            rs_log("ProsperoSkate: 60 fps: the frame limiter's bytes differ, left alone");
    }
    if (state < 0 || !read_u64(g_base + ADDR_FRAME_PACER, &pacer) || !pacer ||
        !readable(pacer + ADDR_FRAME_PACER_RATE, 8, NULL, NULL))
        return;
    volatile double *rate = (volatile double *)(pacer + ADDR_FRAME_PACER_RATE);
    const double now = *rate, want = on ? LIMITER_RATE : 30.0;
    if (on && now != want && (now == 30.0 || (raised > 0 && now == raised))) {
        *rate = want, raised = want;
        rs_log("ProsperoSkate: 60 fps: frame limiter %.0f -> %.0f", now, want);
    } else if (!on && raised > 0 && now == raised) {
        *rate = 30.0, raised = 0;
        rs_log("ProsperoSkate: 60 fps: frame limiter back to 30");
    }
#else
    (void)on;
#endif
}

// The video out's rate and the render loop's limiter. The game loop, MaxSimFps and the skater's step follow in
// rs_skater_tick (skater_api.c).
static void rate_apply(int on) {
    uint64_t device = 0, chain = 0, vt = 0;
    if (read_u64(g_base + ADDR_RENDER_DEVICE, &device) && device &&
        read_u64(device + ADDR_RENDER_DEVICE_SWAPCHAIN, &chain) && chain && read_u64(chain, &vt) &&
        vt == g_base + ADDR_SWAPCHAIN_VTABLE && readable(chain + ADDR_SWAPCHAIN_VO_HANDLE, 4, NULL, NULL))
        sceVideoOutSetFlipRate(*(const volatile int32_t *)(chain + ADDR_SWAPCHAIN_VO_HANDLE), on ? 0 : 1);
    pacer_apply(on);
}

// fps60_step (on by default): the game loop waits for the screen's 1/59.94 s instead of 1/60 s. At 60.000 it takes 601 steps for every 600
// pictures (measured, notes/re/game_loop_clock.md): one step is never shown. The step's own length stays 1/60 s, so the game
// runs 0.1 % slower. Only what set_sim_rate(60) wrote is changed, and only our own value is put back.
#define STEP_60 16666666ull
#define STEP_SCREEN 16683333ull
#define STEP_MOVE (STEP_SCREEN + 100000ull) // for 40 steps: the loop ends up 4 ms later against the screen
#define MOVE_STEPS 40
static volatile uint32_t g_steps;
static volatile int g_move; // asked by fps60_flip

void fps60_flip(uint64_t num) {
    static Fps60Phase phase;
    if (fps60_phase_flip(&phase, num, g_steps) && g_60_want && cfg_enabled("fps60_step"))
        g_move = 1;
}

static void step_apply(int on) {
#if defined(ADDR_GAME_LOOP_TIMER)
    uint64_t loop = 0, vt = 0, timer = 0;
    static int told, moved, left;
    if (!read_u64(g_base + ADDR_GAME_LOOP, &loop) || !loop || !read_u64(loop, &vt) || vt != g_base + ADDR_GAME_LOOP_VTABLE ||
        !read_u64(loop + ADDR_GAME_LOOP_TIMER, &timer) || !timer || !readable(timer, 0x58, NULL, NULL))
        return;
    volatile uint64_t *step = (volatile uint64_t *)(timer + ADDR_LOOP_TIMER_STEP);
    const uint64_t now = *step;
    if (*(const volatile uint32_t *)(timer + ADDR_LOOP_TIMER_RATE) != 60 || (now != STEP_60 && now != STEP_SCREEN && now != STEP_MOVE))
        return;
    if (on && g_move) {
        g_move = 0, left = MOVE_STEPS;
        if (moved++ < 50)
            rs_log("ProsperoSkate: [+%lu ms] 60 fps: the game's steps fall on the screen's change, moved by 4 ms", elapsed_ms());
    }
    const uint64_t want = !on ? STEP_60 : left > 0 ? STEP_MOVE : STEP_SCREEN;
    if (left > 0)
        left--;
    if (now == want)
        return;
    *step = want;
    if (want != STEP_MOVE && now != STEP_MOVE && told++ < 20)
        rs_log("ProsperoSkate: [+%lu ms] 60 fps: the game loop's step is %s", elapsed_ms(), on ? "the screen's (59.94)" : "1/60 s again");
#else
    (void)on;
#endif
}

static void rate_tick(void) {
    static int on, loaded;
    if (!loaded) // the saved choice, on by default; it stays on through level loads and slow scenes (user's choice)
        loaded = 1, g_60_want = cfg_enabled("fps60");
    if (g_60_want && !on) {
        on = 1;
        rs_log("ProsperoSkate: 60 fps on");
    }
    if (on && !g_60_want) {
        on = 0;
        rate_apply(0);
        rs_log("ProsperoSkate: 60 fps off");
    } else if (on) {
        rate_apply(1);
    }
}

void fps60_set_enabled(int on) {
    g_60_want = on;
    cfg_set("fps60", on);
}
int fps60_enabled(void) { return g_60_want; }

void fps60_step_tick(void) {
    static int held; // our value is in place
    g_steps++;
    const int want = g_60_want && cfg_enabled("fps60_step");
    if (want || held)
        step_apply(want), held = want;
}

void fps60_tick(void) {
    scale_tick();
    rate_tick();
}

void fps60_set_render_scale(float scale) { g_scale_want = scale >= 0.5f && scale <= 1.0f ? scale : 0; }
float fps60_render_scale(void) { return g_scale_now; }
