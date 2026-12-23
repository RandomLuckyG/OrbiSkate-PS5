// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/common.h"
#include "features/render/emitter_shader_guard.h"

// emitter_shader_guard: rs_emitter_shaders_bind (IDA 0x579D750) passes (ref & ~3) + 0x20 of three emitter graph refs to
// rs_shader_program_from_bytecode (IDA 0x7A8C910). A ref whose resource never loaded still holds its 64-bit resource id,
// which the function reads as a pointer (fault at e+0x768c959, id 0x111f3050d43b036c). Bytecode that is not loaded faults
// too (e+0x768c9ca), unless `must` is set: then the function returns NULL. The three emitter callers accept NULL and leave
// the slot empty, as they do for an emitter with no graph; the fourth caller never did, and faults either way.
// notes/re/mods_custom_map_shaders.md

typedef uint64_t (*program_fn)(uint64_t a1, const char *name, uint64_t data, uint32_t must, uint32_t a5, uint64_t a6);
static Detour g_detour;
static volatile int g_installed;
static volatile uint32_t g_unloaded, g_no_bytecode;

static uint64_t program_from_bytecode_hook(uint64_t a1, const char *name, uint64_t data, uint32_t must, uint32_t a5,
                                           uint64_t a6) {
    if (!readable(data, 0x38, NULL, NULL)) {
        uint32_t k = __atomic_fetch_add(&g_unloaded, 1, __ATOMIC_RELAXED);
        if (k < 32 || (k & 0x3ff) == 0)
            rs_log("OrbiSkate: emitter_shader_guard: #%u: emitter graph 0x%lx is not loaded, no program", k + 1,
                   (unsigned long)(data - 0x20));
        return 0;
    }
    uint64_t r = ((program_fn)g_detour.StubPtr)(a1, name, data, 1, a5, a6);
    if (!r && !(must & 0xff)) {
        uint32_t k = __atomic_fetch_add(&g_no_bytecode, 1, __ATOMIC_RELAXED);
        if (k < 32 || (k & 0x3ff) == 0)
            rs_log("OrbiSkate: emitter_shader_guard: #%u: bytecode of the graph at 0x%lx is not loaded, no program", k + 1,
                   (unsigned long)(data - 0x20));
    }
    return r;
}

void hook_emitter_shader_guard(void) {
    // push rbp; mov rbp,rsp; push r15..r12; push rbx; sub rsp,0xe8  (20 bytes, no RIP use)
    static const uint8_t displaced[20] = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55,
                                          0x41, 0x54, 0x53, 0x48, 0x81, 0xec, 0xe8, 0x00, 0x00, 0x00};
    install_logging_hook("emitter_shader_guard", "shader_program_from_bytecode", &g_detour,
                         (void *)program_from_bytecode_hook, displaced, sizeof(displaced), &g_installed);
}
