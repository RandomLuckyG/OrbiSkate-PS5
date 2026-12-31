// SPDX-License-Identifier: GPL-3.0-or-later
//
// Leaving a custom map never ended. The deck's picture is drawn by the game from other pictures, and that waits until each of
// them has the levels of detail it asks for. In a custom map one of them can give 9 levels at most while 11 are asked for: the
// drawing waits for ever, it counts as a texture load under way, and the exit waits until there are none.
// Here no more is asked of a picture than it can give, and while a level is being stopped what is in memory is enough.
// notes/re/runtime_client_tick.md, "the deck picture that never comes"
#include "core/common.h"
#include "features/world/stream_watch.h"

static volatile unsigned long g_stop_ms; // since when the level is being stopped, 0 = it is not

void stream_watch_tick(uint32_t state) {
    if (state != 5) // 5: the level that was is being stopped
        g_stop_ms = 0;
    else if (!g_stop_ms)
        g_stop_ms = elapsed_ms() | 1;
}

#if defined(ADDR_TEXTURE_STREAMER)
#define STOP_WAIT_MS 1000 // loads that can end by themselves get this long

struct source { uint16_t slot; uint8_t needed, pad; };
struct sources { const struct source *begin, *end; };
static Detour g_ready;
static volatile int g_ready_on;

// Runs in the streamer's update, on its thread. The same test as the game's, with the two exceptions above.
static int ready_hook(uint64_t composite) {
    const struct sources *list = *(const struct sources *const *)(composite + 0x28);
    const uint64_t slots = *(const volatile uint64_t *)(g_base + ADDR_TEXTURE_STREAMER) + ADDR_STREAMER_SLOT;
    const unsigned long stop = g_stop_ms;
    const int leaving = stop && elapsed_ms() - stop > STOP_WAIT_MS;
    const struct source *eased = NULL;
    unsigned loaded = 0, cap = 0;
    for (const struct source *s = list->begin; s != list->end; s++) {
        const volatile uint8_t *slot = (const volatile uint8_t *)(slots + (uint64_t)s->slot * ADDR_STREAMER_SLOT_SIZE);
        const unsigned l = slot[ADDR_SLOT_LOADED], c = slot[ADDR_SLOT_CAP], have = l < c ? l : c;
        if (have >= s->needed)
            continue;
        if (!have || (have < c && !leaving))
            return 0;
        eased = s, loaded = l, cap = c;
    }
    static volatile int told;
    if (eased && told < 20) {
        told++;
        rs_log("ProsperoSkate: [+%lu ms] exit_stream: picture %u has %u levels of at most %u, %u asked for: drawn with those%s", elapsed_ms(),
               eased->slot, loaded, cap, eased->needed, leaving ? " (leaving)" : "");
    }
    return 1;
}

void hook_composite_ready(void) {
    static const uint8_t prologue[14] = {0x48, 0x8b, 0x47, 0x28, 0x48, 0x8b, 0x08, 0x48, 0x8b, 0x50, 0x08, 0x48, 0x39, 0xd1};
    install_logging_hook("exit_stream", "composite_ready", &g_ready, (void *)ready_hook, prologue, sizeof(prologue), &g_ready_on);
}
#else
void hook_composite_ready(void) {}
#endif
