// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Client tick (game thread): holds the render scale asked from the menu. */
void fps60_tick(void);
void fps60_step_tick(void); /* every client tick */
// Every picture shown (overlay thread), with its number: fps60_step keeps the game's steps away from the screen's change.
void fps60_flip(uint64_t num);
/* Render scale (GameRenderSettings.ResolutionScale) held from the client tick: 0.5..1, anything else = the game's own. */
void fps60_set_render_scale(float scale);
float fps60_render_scale(void); /* the value in place, 0 until read */
/* 60 fps, on by default, the choice saved (menu.ini). */
void fps60_set_enabled(int on);
int fps60_enabled(void);

#ifdef __cplusplus
}
#endif
