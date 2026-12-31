// SPDX-License-Identifier: GPL-3.0-or-later

#include <stddef.h>
#include <stdint.h>
#include "features/overlay/overlay.h"
#include "plugin/notify.h"
#include "core/common.h"
#include "features/assets/game_textures.h"
#include "features/progression/travel.h"
#include "features/world/time_of_day.h"

// The loading screen of the level being loaded (notes/re/assets_loading_screen_select.md): hooks the screen's override row finder and,
// when the destination has an authored row, returns it, so the game shows that map's own loading screen instead of the default one.

typedef uint64_t (*find_row_fn)(uint64_t);

static Detour g_find_row;
static volatile int g_find_row_on;

static int same_level(const char *a, const char *b) {
    for (;; a++, b++) {
        unsigned char x = (unsigned char)*a, y = (unsigned char)*b;
        x = x == '\\' ? '/' : (x >= 'A' && x <= 'Z') ? x + 32 : x;
        y = y == '\\' ? '/' : (y >= 'A' && y <= 'Z') ? y + 32 : y;
        if (x != y)
            return 0;
        if (!x)
            return 1;
    }
}

// The level being loaded, from the client's description (client_tick.c): the screen object's own names (+0x58 / +0x60) still hold the
// level being left when the finder runs, which showed the previous map's loading screen.
static char g_destination[160];

const char *load_screen_level(void) { return g_destination; }

void load_screen_set_destination(const char *lm) {
    snprintf(g_destination, sizeof(g_destination), "%s", lm ? lm : "");
}

// ReSkate's select hook (Extension/World/loading_screen.cpp) picks the destination's authored row by name. Only an unconditional row is
// taken (the 15 condition bytes at row+8 all 1, no custom inclusion criteria), as ReSkate does. Not at boot (byte +0x9a of the screen): the
// game's boot screen comes before the title menu, San Vansterdam's is for the world that "Start" loads.
static uint64_t authored_row(uint64_t self, int boot) {
    const char *want = g_destination;
    if (boot || !want[0])
        return 0;
    const uint64_t config = stall_u64(self + 0x40), rows = config ? stall_u64(config + 0x20) : 0;
    if (!rows || rows == ~0ull)
        return 0;
    const unsigned count = (unsigned)(stall_u32(rows - 4) & 0x7fffffff);
    for (unsigned i = 0; i < count && i < 128; i++) {
        const uint64_t row = rows + i * 0x30ull;
        char name[160] = "";
        read_cstr(stall_u64(row + 0x18), name, sizeof(name));
        if (!name[0] || !same_level(name, want))
            continue;
        const uint64_t custom = stall_u64(row);
        if (custom && (stall_u32(custom - 4) & 0x7fffffff))
            return 0;
        for (unsigned k = 8; k < 23; k++)
            if (stall_u8(row + k) != 1)
                return 0;
        return row;
    }
    return 0;
}

// The screen object, from the last row search.
static volatile uint64_t g_screen;

// A custom map's level never asks its loading screen to close on the PS5 (bedroom, Mirage: state 13 reached, the screen
// stays; notes/re/runtime_load_screen.md, "custom maps"). Once the client has been in state 13 for 5 s on such a map,
// call the screen's own exit(reason, immediate), its primary vtable slot +0x28, with the reason the level entity sends. The player's choice comes back on leaving the map.
// The call does nothing when the screen has no entry left. Game thread (client tick).
// A custom map on the PS5 never asks its loading screen to close (bedroom, Mirage: state 13 reached, the screen stays;
// notes/re/runtime_load_screen.md, "custom maps"): call the screen's own exit(reason, immediate), its primary vtable
// slot +0x28, with the reason the level entity sends. The exit does nothing when the screen has no entry left. The view
// then stays black until the time of day changes: a change made under the screen did not bring the picture (Mirage,
// 2026-12-28); from the menu after it closed, the second change did. Game thread (client tick).
static void close_load_screen(void) {
#if defined(ADDR_LOAD_SCREEN_EXIT_SLOT)
    const uint64_t screen = g_screen;
    if (!screen)
        return;
    uint64_t vt = 0, exit_fn = 0;
    if (!read_u64(screen, &vt) || vt != g_base + ADDR_LOAD_SCREEN_VTABLE || !read_u64(vt + 0x28, &exit_fn) ||
        exit_fn != g_base + ADDR_LOAD_SCREEN_EXIT_SLOT || !checked_function("load_screen_exit")) {
        rs_log("ProsperoSkate: load screen: not closed, unexpected object (screen 0x%lx, vtable 0x%lx, exit 0x%lx)",
               (unsigned long)screen, (unsigned long)vt, (unsigned long)exit_fn);
        return;
    }
    rs_log("ProsperoSkate: [+%lu ms] load screen: closing it on '%s'", elapsed_ms(), g_destination);
    ((void (*)(uint64_t, uint32_t, int))exit_fn)(screen, 0xaa041e8a, 0); // ExitFromEntity
    rs_log("ProsperoSkate: load screen: exit returned");
#endif
}

// Toasts while a custom map loads: the player sees where it is, and is told when it will not come. A hung load stops the
// client tick (bedroom, 2026-12-28), so the warning comes from a thread of its own. A load that gets there takes under a
// minute to reach state 13.
#define LOAD_STUCK_MS 150000
static volatile uint64_t g_loading_since; // 0: no custom map on its way to state 13

static void *load_watch(void *arg) {
    uint64_t told = 0;
    for (;;) {
        sceKernelSleep(5);
        const uint64_t since = g_loading_since;
        if (!since || since == told || elapsed_ms() - since < LOAD_STUCK_MS)
            continue;
        told = since;
        rs_log("ProsperoSkate: custom map: not loaded after %d s", LOAD_STUCK_MS / 1000);
    }
    return arg;
}

static volatile int g_wait_cut; // this arrival's transition wait was shortened (transition_in_hook)

void load_screen_tick(uint32_t client_state) {
    enum { WAIT_LEVEL, CLOSED, CHANGED, DONE };
    static int stage, chosen; // the player's time of day
    static uint64_t since, black_since, black_told;
    static int started, watching, was_black;
    if (!travel_is_custom_map(g_destination) || client_state != 13) { // the next arrival does it all again
        if (stage == CHANGED)
            rs_time_of_day_show(chosen); // left between the two changes
        stage = WAIT_LEVEL, since = 0, black_since = 0, black_told = 0, was_black = 0, g_wait_cut = 0;
        if (!travel_is_custom_map(g_destination)) {
            started = 0, g_loading_since = 0;
        } else if (!started) {
            started = 1, g_loading_since = elapsed_ms();
            if (!watching)
                watching = 1, rs_thread_start(load_watch, NULL, 64 * 1024, "rs_mapwatch");
        }
        return;
    }
    started = 0, g_loading_since = 0;
    if (!since)
        since = elapsed_ms();
    if (g_wait_cut && stage == WAIT_LEVEL)
        stage = DONE; // the picture comes in a few seconds: nothing to close, no weather flip
    const uint64_t waited = elapsed_ms() - since;
    // A black screen is part of a custom map's load here: say so while it lasts, and say when the picture is back.
    if (overlay_screen_black()) {
        if (!black_since)
            black_since = elapsed_ms();
        if (elapsed_ms() - black_since >= 3000 && (!black_told || elapsed_ms() - black_told >= 45000)) {
            black_told = elapsed_ms(), was_black = 1;
            rs_log("ProsperoSkate: [+%lu ms] custom map: the screen is black", elapsed_ms());
        }
    } else {
        black_since = 0;
        if (was_black) {
            was_black = 0, black_told = 0;
            rs_log("ProsperoSkate: [+%lu ms] custom map: the picture is back", elapsed_ms());
            if (stage == WAIT_LEVEL)
                stage = DONE; // it came by itself (bedroom, 64 s): nothing to close, no weather flip
        }
    }
    // Fallback, for a map whose picture does not come through the shortened transition wait.
    if (stage == WAIT_LEVEL && waited >= 90000) {
        close_load_screen();
        stage = CLOSED, since = elapsed_ms();
    } else if (stage == CLOSED && waited >= 3000 && rs_time_of_day_available()) {
        chosen = rs_time_of_day();
        rs_time_of_day_show(chosen == 2 ? 3 : 2); // not kept: closing the game here must not lose the player's choice
        rs_log("ProsperoSkate: [+%lu ms] custom map: time of day changed (chosen %d)", elapsed_ms(), chosen);
        stage = CHANGED, since = elapsed_ms();
    } else if (stage == CHANGED && waited >= 3000) {
        if (!chosen)
            chosen = 7; // Default showed black: Weather day instead
        rs_time_of_day_show(chosen); // the second change, back to the player's own
        rs_log("ProsperoSkate: [+%lu ms] custom map: time of day back to %d", elapsed_ms(), chosen);
        stage = DONE;
    }
}

// The UI's TransitionManager brings the picture in once the world has reached the quality its transition asks for (+0x30),
// or after the asset's timeout in seconds (+0x34). A custom map never reaches it on the PS5: black for the whole timeout
// (64 s measured, notes/re/runtime_load_screen.md, "custom maps: black until the timeout"). There the wait is cut short.
typedef void (*transition_in_fn)(void *, uint64_t *, void *, void *);
static Detour g_transition_in;
static volatile int g_transition_in_on;
volatile unsigned long g_transition_in_ms; // when the picture last came in, on elapsed_ms(): the loading is over
#define CUSTOM_QUALITY_WAIT_S 3.0f

static void transition_in_hook(void *self, uint64_t *asset_ref, void *caller, void *d) {
    const uint64_t asset = asset_ref ? *asset_ref & ~4ull : 0;
    g_transition_in_ms = elapsed_ms();
    float *timeout = NULL, was = 0;
    if (asset && readable(asset + 0x30, 8, NULL, NULL)) {
        const uint32_t level = *(const volatile uint32_t *)(asset + 0x30);
        timeout = (float *)(asset + 0x34), was = *timeout;
        const float wait = cfg_enabled("map_wait_1s") ? 1.0f : CUSTOM_QUALITY_WAIT_S; // 1 s: not yet tried
        const int cut = level && was > wait && cfg_enabled("fast_map_fade") && travel_is_custom_map(g_destination);
        rs_log("ProsperoSkate: [+%lu ms] transition in: world quality %u, timeout %.1f s%s ('%s')", elapsed_ms(), level, (double)was,
               cut ? ", cut short" : "", g_destination);
        if (cut)
            *timeout = wait, g_wait_cut = 1;
        else
            timeout = NULL;
    }
    ((transition_in_fn)g_transition_in.StubPtr)(self, asset_ref, caller, d);
    if (timeout)
        *timeout = was; // the asset is shared with the other maps
}

static uint64_t find_row_hook(uint64_t self) {
    g_screen = self;
    const int boot = stall_u8(self + 0x9a) != 0;
    uint64_t row = authored_row(self, boot);
    if (!row)
        row = ((find_row_fn)g_find_row.StubPtr)(self);
    static int logged;
    if (logged < 8) {
        logged++;
        char a[96] = "", b[96] = "";
        read_cstr(stall_u64(self + 0x58), a, sizeof(a));
        read_cstr(stall_u64(self + 0x60), b, sizeof(b));
        uint64_t name = row ? stall_u64(row + 24) : 0;
        char n[96] = "";
        read_cstr(name, n, sizeof(n));
        rs_log("ProsperoSkate: [+%lu ms] load screen row finder: boot %d destination '%s' names '%s' / '%s' -> row 0x%lx '%s'", elapsed_ms(), boot,
               g_destination, a, b, (unsigned long)row, n);
    }
    return row;
}

void load_screen_probe_start(void) {
    static const uint8_t find_row[14] = {0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x8b, 0x47, 0x40};
    install_logging_hook("load_screen_probe", "load_screen_find_row", &g_find_row, (void *)find_row_hook, find_row, sizeof(find_row),
                         &g_find_row_on);
    static const uint8_t transition[20] = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x81, 0xec, 0x28, 0x01, 0x00, 0x00};
    install_logging_hook("load_screen_probe", "transition_in", &g_transition_in, (void *)transition_in_hook, transition,
                         sizeof(transition), &g_transition_in_on);
}
