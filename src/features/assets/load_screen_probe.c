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
        rs_log("OrbiSkate: load screen: not closed, unexpected object (screen 0x%lx, vtable 0x%lx, exit 0x%lx)",
               (unsigned long)screen, (unsigned long)vt, (unsigned long)exit_fn);
        return;
    }
    rs_log("OrbiSkate: [+%lu ms] load screen: closing it on '%s'", elapsed_ms(), g_destination);
    ((void (*)(uint64_t, uint32_t, int))exit_fn)(screen, 0xaa041e8a, 0); // ExitFromEntity
    rs_log("OrbiSkate: load screen: exit returned");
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
        rs_log("OrbiSkate: custom map: not loaded after %d s", LOAD_STUCK_MS / 1000);
        rs_notify("OrbiSkate-PS5\nThe map did not load.\nClose the game and start it again.");
    }
    return arg;
}

void load_screen_tick(uint32_t client_state) {
    enum { WAIT_LEVEL, CLOSED, CHANGED, DONE };
    static int stage, chosen; // the player's time of day
    static uint64_t since, black_since, black_told;
    static int started, watching, was_black;
    if (!travel_is_custom_map(g_destination) || client_state != 13) { // the next arrival does it all again
        if (stage == CHANGED)
            rs_time_of_day_show(chosen); // left between the two changes
        stage = WAIT_LEVEL, since = 0, black_since = 0, black_told = 0, was_black = 0;
        if (!travel_is_custom_map(g_destination)) {
            started = 0, g_loading_since = 0;
        } else if (!started) {
            started = 1, g_loading_since = elapsed_ms();
            if (!watching)
                watching = 1, rs_thread_start(load_watch, NULL, 64 * 1024, "rs_mapwatch");
            rs_notify("OrbiSkate-PS5 1/3\nLoading the map...");
        }
        return;
    }
    started = 0, g_loading_since = 0;
    if (!since) {
        since = elapsed_ms();
        rs_notify("OrbiSkate-PS5 2/3\nMap loaded. The picture can take a few\nminutes, do not close the game.");
    }
    const uint64_t waited = elapsed_ms() - since;
    // A black screen is part of a custom map's load here: say so while it lasts, and say when the picture is back.
    if (overlay_screen_black()) {
        if (!black_since)
            black_since = elapsed_ms();
        if (elapsed_ms() - black_since >= 3000 && (!black_told || elapsed_ms() - black_told >= 45000)) {
            black_told = elapsed_ms(), was_black = 1;
            rs_log("OrbiSkate: [+%lu ms] custom map: the screen is black", elapsed_ms());
            rs_notify("OrbiSkate-PS5\nThe black screen is normal, the map is still\nbeing prepared. Do not close the game.");
        }
    } else {
        black_since = 0;
        if (was_black) {
            was_black = 0, black_told = 0;
            rs_log("OrbiSkate: [+%lu ms] custom map: the picture is back", elapsed_ms());
            rs_notify("OrbiSkate-PS5\nThe map is ready. Have fun!");
        }
    }
    // The picture of a custom map takes 1.5 to 2 minutes to come (seen on screen, 2026-12-28): the screen stays meanwhile.
    if (stage == WAIT_LEVEL && waited >= 90000) {
        close_load_screen();
        stage = CLOSED, since = elapsed_ms();
    } else if (stage == CLOSED && waited >= 3000 && rs_time_of_day_available()) {
        chosen = rs_time_of_day();
        rs_time_of_day_show(chosen == 2 ? 3 : 2); // not kept: closing the game here must not lose the player's choice
        rs_log("OrbiSkate: [+%lu ms] custom map: time of day changed (chosen %d)", elapsed_ms(), chosen);
        stage = CHANGED, since = elapsed_ms();
    } else if (stage == CHANGED && waited >= 3000) {
        if (!chosen)
            chosen = 7; // Default showed black: Weather day instead
        rs_time_of_day_show(chosen); // the second change, back to the player's own
        rs_log("OrbiSkate: [+%lu ms] custom map: time of day back to %d", elapsed_ms(), chosen);
        stage = DONE;
        rs_notify("OrbiSkate-PS5 3/3\nIf the screen is still black, wait a moment\nor change the time of day twice.");
    }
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
        rs_log("OrbiSkate: [+%lu ms] load screen row finder: boot %d destination '%s' names '%s' / '%s' -> row 0x%lx '%s'", elapsed_ms(), boot,
               g_destination, a, b, (unsigned long)row, n);
    }
    return row;
}

void load_screen_probe_start(void) {
    static const uint8_t find_row[14] = {0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x8b, 0x47, 0x40};
    install_logging_hook("load_screen_probe", "load_screen_find_row", &g_find_row, (void *)find_row_hook, find_row, sizeof(find_row),
                         &g_find_row_on);
}
