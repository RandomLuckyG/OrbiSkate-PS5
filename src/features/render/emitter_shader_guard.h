// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// emitter_shader_guard: a VFX emitter whose graph or bytecode is not loaded gets no shader program (plugin_load).
void hook_emitter_shader_guard(void);
