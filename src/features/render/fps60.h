// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Client tick (game thread): holds the render scale asked from the menu. */
void fps60_tick(void);
/* Render scale (GameRenderSettings.ResolutionScale) held from the client tick: 0.5..1, anything else = the game's own. */
void fps60_set_render_scale(float scale);
float fps60_render_scale(void); /* the value in place, 0 until read */
/* 60 fps, experimental, session only. gave_up: it turned itself off because the rate stayed low. */
void fps60_set_enabled(int on);
int fps60_enabled(void);
int fps60_gave_up(void);

#ifdef __cplusplus
}
#endif
