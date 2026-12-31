// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/* Before a level request: the mesh streaming pool's size for that level (cfg mesh_pool). Client tick only. */
void mesh_pool_for_load(const char *level);
/* Client tick: puts our size back while a custom map holds it, should the game set its own again. */
void mesh_pool_tick(void);
