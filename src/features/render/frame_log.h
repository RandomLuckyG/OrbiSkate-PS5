// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>

/* One line in the log per slow frame, for finding stutters (cfg frame_log, off by default). */
void frame_log_tick(uint64_t t0, uint64_t t1, uint64_t t2); /* game thread: before the game's update, after it, after ours */
void frame_log_flip(uint64_t num, uint64_t ptime);          /* overlay thread: the flip status at each flip event */
