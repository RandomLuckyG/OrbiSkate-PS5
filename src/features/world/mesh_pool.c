// SPDX-License-Identifier: GPL-3.0-or-later
//
// The mesh streaming pool holds every mesh the level has loaded. A big custom map's do not fit the size the game sets for
// its own cities; on PC such a map never finishes loading, or shows its skater invisible. As ReSkate
// (Runtime/client_tick.cpp mesh_pool_for_load), MeshStreaming.PoolSize is raised before a custom map's load to the game's
// own size plus one and a half times the map's meshes, which the merge measures (levels.txt), and put back before any
// other level. The pool is made again from the setting when its size changed (notes/re/world_mesh_pool.md).
// The room: at most half of the largest free block of direct memory, so with none free nothing changes.

#include "core/common.h"
#include "features/progression/travel.h"
#include "features/world/mesh_pool.h"

#if defined(ADDR_MESH_STREAMING_SETTINGS_TYPE) && defined(ADDR_UINT32_TYPE)
// OpenOrbis declares the last two arguments as values; the kernel writes the block's address and size through them.
int available_direct_memory(off_t start, off_t end, size_t align, off_t *phys, size_t *size) __asm__("sceKernelAvailableDirectMemorySize");

// As ReSkate's most: the game shifts it to bytes in 32 bits and adds PoolHeadroomSize. With the 8 GiB budget NeoEnabler
// (gasb07) gives a PS4 Pro game, half of what is free can come near it.
#define MOST_KB (3584u * 1024u)

typedef struct {
    const char *site;
    uint64_t type, field; // the settings class and the field's TypeInfo
    uint32_t size, offset;
    int state; // 0 unchecked, 1 ready, -1 refused
    uint64_t cache;
} Setting;
static Setting g_pool = {.site = "setting_mesh_pool_size", .type = ADDR_MESH_STREAMING_SETTINGS_TYPE, .field = ADDR_UINT32_TYPE, .size = 0xd0};
static Setting g_lod = {.site = "setting_mesh_lod_scale", .type = ADDR_MESH_SETTINGS_TYPE, .field = ADDR_FLOAT_TYPE, .size = 0x80};

static uint32_t g_own_kb;    // the game's size while ours is set
static uint32_t g_wanted_kb; // ours, 0 none
static float g_own_lod, g_wanted_lod; // the same for the detail distances

static volatile void *value_of(Setting *s) {
    if (!s->state) {
        uint64_t record = checked_function(s->site);
        uint64_t type = record ? stall_u64(record + 0x10) : 0;
        s->offset = record ? stall_u32(record + 8) : 0;
        s->state = s->offset && s->offset + 4 <= s->size && (type == s->field || type == g_base + s->field) ? 1 : -1;
        if (s->state < 0)
            rs_log("ProsperoSkate: mesh pool: field record %s MISMATCH (type 0x%lx), off", s->site, (unsigned long)type);
    }
    uint64_t object = s->state > 0 ? settings_object(g_base + s->type, &s->cache) : 0;
    return object && readable(object, s->size, NULL, NULL) ? (volatile void *)(object + s->offset) : NULL;
}

// GlobalLodScale multiplies the distances a mesh changes to a coarser level of detail at. ReSkate's lod_scale: down to 1
// while a map's meshes do not fit, so less of it has to be in the pool at once; the game's value back for the next level.
static void lod_for_load(int short_of_room) {
    volatile float *scale = short_of_room || g_wanted_lod > 0 ? value_of(&g_lod) : NULL;
    if (!scale)
        return;
    float now = *scale, own = g_wanted_lod > 0 && now == g_wanted_lod ? g_own_lod : now;
    float ours = cfg_value("mesh_lod_scale", 1.0f);
    if (!(ours >= 0.25f)) // a value the menu file spoiled
        ours = 1.0f;
    int lower = short_of_room && own > ours;
    g_own_lod = own;
    g_wanted_lod = lower ? ours : 0;
    *scale = lower ? ours : own;
    rs_log("ProsperoSkate: [+%lu ms] mesh pool: detail distances x%.2f for this level (the game's x%.2f)%s", elapsed_ms(),
           (double)*scale, (double)own, short_of_room ? ", the map's meshes do not all fit" : "");
}

void mesh_pool_for_load(const char *level) {
    int custom = level && cfg_enabled("mesh_pool") && travel_is_custom_map(level);
    if (!custom) {
        lod_for_load(0);
        if (!g_wanted_kb)
            return;
    }
    volatile uint32_t *size = value_of(&g_pool);
    if (!size)
        return;
    if (!g_wanted_kb || *size != g_wanted_kb)
        g_own_kb = *size;
    uint32_t own = g_own_kb, meshes = custom ? travel_custom_mesh_kb(level) : 0;
    uint64_t want = own, needs = own + (uint64_t)meshes * 3 / 2;
    off_t phys = 0;
    size_t room = 0;
    int rc = custom ? available_direct_memory(0, (off_t)sceKernelGetDirectMemorySize(), 0x10000, &phys, &room) : 0;
    if (custom && own && rc == 0) {
        uint64_t most = own + room / 2 / 1024;
        if (most > MOST_KB)
            most = own > MOST_KB ? own : MOST_KB;
        want = needs < most ? needs : most;
    }
    g_wanted_kb = want > own ? (uint32_t)want : 0;
    *size = (uint32_t)want;
    rs_log("ProsperoSkate: [+%lu ms] mesh pool: %u KiB for this level (the game's %u KiB, the map's meshes %u KiB, largest free "
           "direct memory %lu of %lu KiB, rc 0x%x)", elapsed_ms(), (unsigned)want, (unsigned)own, (unsigned)meshes,
           (unsigned long)(room / 1024), (unsigned long)(sceKernelGetDirectMemorySize() / 1024), (unsigned)rc);
    if (custom)
        lod_for_load(cfg_enabled("mesh_lod") && want < needs);
}

void mesh_pool_tick(void) {
    volatile uint32_t *size = g_wanted_kb ? value_of(&g_pool) : NULL;
    if (size && *size != g_wanted_kb) {
        g_own_kb = *size;
        *size = g_wanted_kb;
        rs_log("ProsperoSkate: [+%lu ms] mesh pool: the game set %u KiB again, back to %u", elapsed_ms(), (unsigned)g_own_kb,
               (unsigned)g_wanted_kb);
    }
    volatile float *scale = g_wanted_lod > 0 ? value_of(&g_lod) : NULL;
    if (scale && *scale != g_wanted_lod) {
        g_own_lod = *scale;
        *scale = g_wanted_lod;
    }
}
#else
void mesh_pool_for_load(const char *level) { (void)level; }
void mesh_pool_tick(void) {}
#endif
