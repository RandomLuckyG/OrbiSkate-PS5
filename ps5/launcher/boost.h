// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <sys/types.h>

void boost_start(void);
void boost_tick(pid_t game); // often, 0 when skate. is not running; acts every 2 seconds
void boost_stop(void);       // the clocks as they were
