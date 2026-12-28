// SPDX-License-Identifier: GPL-3.0-or-later
//
// Render scale. The plugin's own 60 fps swap-chain patch was retired on 2026-10-25: 60 fps now comes from Pooka's
// optimized initfs, installed through the AFR plugin. That initfs disables the replay editor, which crashes and locks
// the game at 30 fps (see README). The plugin no longer patches the flip rate or writes the game's 60 fps settings.
//
// Render scale: GameRenderSettings.ResolutionScale, read on every view (sub_79049E0 +0x164). notes/re/render_fps60.md

#include "core/common.h"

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
            rs_log("OrbiSkate: [+%lu ms] render scale: %.2f found, %.2f set", elapsed_ms(), (double)found, (double)want);
        }
        if (*scale != want)
            *scale = want;
    } else if (holding) {
        *scale = found, holding = 0;
        rs_log("OrbiSkate: [+%lu ms] render scale: %.2f back", elapsed_ms(), (double)found);
    }
    g_scale_now = *scale;
}
#else
static void scale_tick(void) {}
#endif

// 60 fps, experimental (menu, session only). Two levers together: the video out's flip rate (the game asks for 30 Hz
// through SwapChain::set_vsync) and the game loop's simulation rate, which takes one step a frame: with flips stuck at 30
// a 60 Hz simulation runs the game at half speed (notes/re/render_fps60.md). So it turns itself off when the measured
// rate does not follow. No game code is patched: both are set again from the client tick while on.
int32_t sceVideoOutSetFlipRate(int32_t handle, int32_t rate); // 0: 60 Hz, 1: 30 Hz

static volatile int g_60_want, g_60_failed;

static void rate_apply(int on) {
    uint64_t device = 0, chain = 0, vt = 0, loop = 0, ctx = 0;
    if (read_u64(g_base + ADDR_RENDER_DEVICE, &device) && device &&
        read_u64(device + ADDR_RENDER_DEVICE_SWAPCHAIN, &chain) && chain && read_u64(chain, &vt) &&
        vt == g_base + ADDR_SWAPCHAIN_VTABLE && readable(chain + ADDR_SWAPCHAIN_VO_HANDLE, 4, NULL, NULL))
        sceVideoOutSetFlipRate(*(const volatile int32_t *)(chain + ADDR_SWAPCHAIN_VO_HANDLE), on ? 0 : 1);
    // the same guards as the menu's slow motion (skater_api.c) before set_sim_rate may be called
    if (!read_u64(g_base + ADDR_GAME_LOOP, &loop) || !loop || !read_u64(loop, &vt) ||
        vt != g_base + ADDR_GAME_LOOP_VTABLE || !read_u64(loop + ADDR_GAME_LOOP_CONTEXT, &ctx) || !ctx)
        return;
    const uint64_t t = ctx + *(const volatile uint32_t *)(g_base + ADDR_GAME_LOOP_TIME_INDEX);
    uint64_t data = 0;
    if (!readable(t, 0x148, NULL, NULL) || !read_u64(t + (*(const volatile uint8_t *)(t + 0x140) ? 0x60 : 0), &data) || !data)
        return;
    void (*set)(uint64_t, uint32_t) = (void (*)(uint64_t, uint32_t))checked_function("game_loop_set_sim_rate");
    const uint32_t want = on ? 60 : 30;
    if (set && *(const volatile uint32_t *)(loop + ADDR_GAME_LOOP_SIM_RATE) != want)
        set(loop, want);
}

static void rate_tick(void) {
    static int on;
    static uint64_t since;
    const int want = g_60_want;
    if (want && !on) {
        on = 1, since = elapsed_ms();
        rs_log("OrbiSkate: 60 fps on");
    }
    if (on && want && elapsed_ms() - since > 12000 && overlay_flip_rate() < 45.0f) {
        rs_log("OrbiSkate: 60 fps off: the console stayed at %.1f flips a second", (double)overlay_flip_rate());
        g_60_want = 0, g_60_failed = 1;
    }
    if (on && !g_60_want) {
        on = 0;
        rate_apply(0);
        rs_log("OrbiSkate: 60 fps off");
    } else if (on) {
        rate_apply(1);
    }
}

void fps60_set_enabled(int on) {
    g_60_failed = 0;
    g_60_want = on;
}
int fps60_enabled(void) { return g_60_want; }
int fps60_gave_up(void) { return g_60_failed; }

void fps60_tick(void) {
    scale_tick();
    rate_tick();
}

void fps60_set_render_scale(float scale) { g_scale_want = scale >= 0.5f && scale <= 1.0f ? scale : 0; }
float fps60_render_scale(void) { return g_scale_now; }
