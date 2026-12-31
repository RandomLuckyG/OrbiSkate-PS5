// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// What the PS5 launcher (ps5/launcher) does for the game's speed: it reads the settings itself and reports here.
typedef struct {
    int known; // 0: no report, e.g. the plugin was not loaded by the launcher
    int cpu_mhz, gpu_mhz, degrees; // 0: not known
    char note[120];
} PerformanceStatus;

void performance_status(PerformanceStatus *out); // from the menu; reads the file every 2 seconds
// The launcher turned them off after the console went down; allow: the player wants them again.
int performance_memory_blocked(void);
int performance_boost_blocked(void);
void performance_memory_allow(void);
void performance_boost_allow(void);
