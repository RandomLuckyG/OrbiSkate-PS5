// SPDX-License-Identifier: GPL-3.0-or-later
//
// Stutter finder (cfg frame_log, observe-only). A frame over 20 ms is logged with where the skater was and what else
// happened in the last few flips: the game's update, the game tick's period, the plugin's own work and the bytes read.
// The picture runs a few frames behind the game thread, hence "the last few flips" and not only the slow one.

#include "core/common.h"
#include "features/mods/io_profile.h"
#include "features/render/frame_log.h"
#include "features/skater/skater_api.h"

#define SLOW_US 20000u // 60 fps is 16.7 ms a frame
#define BACK 4         // flips looked back over
#define LINES_PER_SECOND 5
#define LINES_PER_RUN 4000
#define SUMMARY_FLIPS 600

typedef struct {
    uint32_t period, game, own; // us, the longest of each since the flip before
    uint64_t read[2];           // bytes: game package, /data
} Slot;

static volatile uint32_t g_period, g_game, g_own, g_ticks, g_all;

static void keep_max(volatile uint32_t *to, uint64_t us) {
    if (us > *to)
        *to = (uint32_t)us;
}

void frame_log_tick(uint64_t t0, uint64_t t1, uint64_t t2) {
    static uint64_t last;
    __sync_fetch_and_add(&g_ticks, 1);
    __sync_fetch_and_add(&g_all, 1);
    if (last)
        keep_max(&g_period, t2 - last);
    last = t2;
    keep_max(&g_game, t1 - t0);
    keep_max(&g_own, t2 - t1);
}

void frame_log_flip(uint64_t num, uint64_t ptime) {
    static Slot ring[BACK];
    static uint64_t last_num, last_ptime, last_read[2], second, clock0, ptime0;
    static uint32_t in_second, lines, unlogged, frames, over20, over33, over50, worst, last_all, none, twice;
    static unsigned at;
    if (!cfg_enabled("frame_log")) {
        last_num = 0;
        return;
    }
    uint64_t read[2];
    io_profile_totals(read);
    Slot *s = &ring[at++ % BACK];
    s->period = __sync_lock_test_and_set(&g_period, 0);
    s->game = __sync_lock_test_and_set(&g_game, 0);
    s->own = __sync_lock_test_and_set(&g_own, 0);
    for (int i = 0; i < 2; i++) // the totals start again after each level load (io_profile_tick)
        s->read[i] = read[i] >= last_read[i] ? read[i] - last_read[i] : read[i];
    last_read[0] = read[0], last_read[1] = read[1];

    const uint64_t now = sceKernelGetProcessTime();
    if (!last_num || num <= last_num) {
        last_num = num, last_ptime = ptime, clock0 = now, ptime0 = ptime;
        return;
    }
    const uint32_t flips = (uint32_t)(num - last_num);
    const uint32_t gap = (uint32_t)((ptime - last_ptime) / flips); // events can come grouped: the average of the group
    last_num = num, last_ptime = ptime;
    // Steps of the game since the picture before: 0 shows the same moment again, 2 skips one. The eye sees both, the gaps do not.
    const uint32_t all = g_all, steps = all - last_all;
    last_all = all;
    if (flips == 1)
        none += steps == 0, twice += steps > 1;
    frames += flips;
    over20 += gap > SLOW_US, over33 += gap > 33000u, over50 += gap > 50000u;
    if (gap > worst)
        worst = gap;

    if (gap > SLOW_US) {
        if (now - second >= 1000000u)
            second = now, in_second = 0;
        if (in_second < LINES_PER_SECOND && lines < LINES_PER_RUN) {
            in_second++, lines++;
            Slot m = {0};
            for (int i = 0; i < BACK; i++) {
                if (ring[i].period > m.period)
                    m.period = ring[i].period;
                if (ring[i].game > m.game)
                    m.game = ring[i].game;
                if (ring[i].own > m.own)
                    m.own = ring[i].own;
                m.read[0] += ring[i].read[0], m.read[1] += ring[i].read[1];
            }
            float p[3] = {0};
            const int here = rs_skater_position(p);
            rs_log("ProsperoSkate: [+%lu ms] frame: %u us (%u flips), tick %u game %u own %u us, read %lu %lu KiB, pos %d %.0f %.0f %.0f, "
                   "unlogged %u",
                   elapsed_ms(), gap, flips, m.period, m.game, m.own, (unsigned long)(m.read[0] >> 10),
                   (unsigned long)(m.read[1] >> 10), here, (double)p[0], (double)p[1], (double)p[2], unlogged);
            unlogged = 0;
        } else {
            unlogged++;
        }
    }
    if (frames >= SUMMARY_FLIPS) { // the two spans say whether ptime counts in microseconds as taken here
        rs_log("ProsperoSkate: [+%lu ms] frame summary: %u frames, over 20 ms %u, over 33 %u, over 50 %u, worst %u us, span ptime %lu clock %lu us, ticks %u, pictures with no step %u, with two %u",
               elapsed_ms(), frames, over20, over33, over50, worst, (unsigned long)(ptime - ptime0), (unsigned long)(now - clock0),
               __sync_lock_test_and_set(&g_ticks, 0), none, twice); // far over the frames: the game runs too fast
        frames = over20 = over33 = over50 = worst = none = twice = 0;
        clock0 = now, ptime0 = ptime;
    }
}
