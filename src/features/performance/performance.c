// SPDX-License-Identifier: GPL-3.0-or-later
// The menu's side of the launcher's settings (memory_8gb, cpu_boost, gpu_boost, gpu_boost_mhz): files in RS_LOG_DIR.
#include "core/common.h"
#include "features/performance/performance.h"

#define STATUS_FILE RS_LOG_DIR "/performance.status"
#define NO_8GB RS_LOG_DIR "/no_8gb"
#define NO_BOOST RS_LOG_DIR "/no_boost"

static int exists(const char *path) {
    const int32_t fd = sceKernelOpen(path, 0, 0);
    if (fd < 0)
        return 0;
    sceKernelClose(fd);
    return 1;
}

static PerformanceStatus g_status;
static int g_no_8gb, g_no_boost;

static void refresh(int now) {
    static uint64_t last;
    const uint64_t t = sceKernelGetProcessTime(); // microseconds
    if (!now && last && t - last < 2000000)
        return;
    last = t;
    g_no_8gb = exists(NO_8GB);
    g_no_boost = exists(NO_BOOST);
    memset(&g_status, 0, sizeof(g_status));
    char text[256];
    const int32_t fd = sceKernelOpen(STATUS_FILE, 0, 0);
    if (fd < 0)
        return;
    const int64_t n = (int64_t)sceKernelRead(fd, text, sizeof(text) - 1);
    sceKernelClose(fd);
    text[n > 0 ? n : 0] = 0;
    char *p = text;
    int *const out[3] = {&g_status.cpu_mhz, &g_status.gpu_mhz, &g_status.degrees};
    for (int i = 0; i < 3; i++) {
        char *end;
        *out[i] = (int)strtol(p, &end, 10);
        if (end == p)
            return;
        p = end;
    }
    g_status.known = 1;
    if (*p == '\n')
        p++;
    p[strcspn(p, "\n")] = 0;
    snprintf(g_status.note, sizeof(g_status.note), "%s", p);
}

void performance_status(PerformanceStatus *out) {
    refresh(0);
    *out = g_status;
}

int performance_memory_blocked(void) {
    refresh(0);
    return g_no_8gb;
}

int performance_boost_blocked(void) {
    refresh(0);
    return g_no_boost;
}

static void allow(const char *path) {
    const int32_t rc = sceKernelUnlink(path);
    rs_log("ProsperoSkate: performance: %s removed (0x%x)", path, rc);
    refresh(1);
}

void performance_memory_allow(void) { allow(NO_8GB); }
void performance_boost_allow(void) { allow(NO_BOOST); }
