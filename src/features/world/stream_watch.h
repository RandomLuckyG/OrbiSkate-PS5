// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>

/* Game thread, every client tick: tells the hook below when a level is being stopped. */
void stream_watch_tick(uint32_t state);
/* Pictures drawn from other pictures (deck, clothes) do not wait for ever for a source (cfg exit_stream). */
void hook_composite_ready(void);
