// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The game's physics tuning by name: ReSkate's presets and a mod's trainer.json, written into the live asset
 * (notes/re/skater_physics_tuning.md). */
void rs_tuning_tick(void);                   /* client tick, game thread */
float rs_tuning_jump_height(void);           /* m, the live jump.BaseJumpHeight (any thread) */
void rs_tuning_refresh_core(uint64_t core);  /* before a skater core's physics update: its copy of changed values */

/* The menu (any thread). */
int rs_tuning_presets(void);                 /* how many presets there are */
const char *rs_tuning_preset(int i, const char **note);
int rs_tuning_preset_on(int i);
void rs_tuning_preset_set(int i, int on);    /* kept in /data/ProsperoSkate/tuning.txt; set in the game at the next tick */
void rs_tuning_status(char *out, int size);

#ifdef __cplusplus
}
#endif
