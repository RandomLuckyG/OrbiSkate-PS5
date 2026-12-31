// SPDX-License-Identifier: GPL-3.0-or-later
//
// See move_folder.h. A rename on the same disk: nothing is copied, and the merged patch goes along, so it is not merged again.
// Nothing is ever overwritten or deleted: when both folders exist, only what the new one lacks is moved, one by one.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifndef RS_MOVE_TEST
#include <orbis/libkernel.h>
void rs_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#endif
#include "features/mods/move_folder.h"

#ifndef RS_MODS_NEW
#define RS_MODS_NEW "/data/ProsperoSkateMods"
#define RS_DATA_NEW "/data/ProsperoSkate"
#define RS_DATA_OLD "/data/OrbiSkate"
// The newest first: its files win. The last two are one folder, before and after data_move_folder.
#define RS_MODS_OLD {"/data/OrbiSkateMods", RS_DATA_NEW "/mods", RS_DATA_OLD "/mods"}
#endif
#define MAX_ENTRIES 512

static int exists(const char *path) {
    OrbisKernelStat st;
    return sceKernelStat(path, &st) == 0;
}

// The merge's own work: it belongs to the mods.json beside it.
static int is_merge(const char *name) { return !strncmp(name, "patch", 5) || !strncmp(name, ".patch", 6) || !strncmp(name, ".tmp-", 5); }

// Names first, then the moves: a folder that changes while it is read can skip some.
static int list(const char *dir, char names[][256], int max) {
    int n = 0, got;
    char buf[4096];
    const int fd = sceKernelOpen(dir, 0x20000 /* O_DIRECTORY */, 0);
    if (fd < 0)
        return -1;
    while (n < max && (got = sceKernelGetdents(fd, buf, sizeof(buf))) > 0)
        for (int off = 0; off + 8 <= got && n < max;) { // FreeBSD dirent: u32 fileno, u16 reclen, u8 type, u8 namlen, name
            uint16_t reclen;
            memcpy(&reclen, buf + off + 4, 2);
            const uint8_t len = (uint8_t)buf[off + 7];
            const char *name = buf + off + 8;
            if (!reclen)
                break;
            if (len && !(len == 1 && name[0] == '.') && !(len == 2 && name[0] == '.' && name[1] == '.'))
                memcpy(names[n], name, len), names[n][len] = 0, n++;
            off += reclen;
        }
    sceKernelClose(fd);
    return n;
}

static void move_from(const char *old, const char *new, int is_mods) {
    static char names[MAX_ENTRIES][256];
    if (!exists(old))
        return;
    if (!exists(new)) {
        const int rc = sceKernelRename(old, new);
        rs_log("ProsperoSkate: folder %s moved to %s: 0x%x", old, new, (unsigned)rc);
        return;
    }
    const int own_list = is_mods && exists(RS_MODS_NEW "/mods.json");
    const int n = list(old, names, MAX_ENTRIES);
    int moved = 0, left = 0;
    for (int i = 0; i < n; i++) {
        char from[512], to[512];
        snprintf(from, sizeof(from), "%s/%s", old, names[i]);
        snprintf(to, sizeof(to), "%s/%s", new, names[i]);
        if ((own_list && is_merge(names[i])) || exists(to) || sceKernelRename(from, to) != 0)
            left++;
        else
            moved++;
    }
    if (moved || n < 0)
        rs_log("ProsperoSkate: folder %s: %d of %d moved to %s, %d left where they were", old, moved, n, new, left);
}

void mods_move_folder(void) {
    static const char *const olds[] = RS_MODS_OLD;
    for (unsigned i = 0; i < sizeof(olds) / sizeof(olds[0]); i++)
        move_from(olds[i], RS_MODS_NEW, 1);
}

void data_move_folder(void) { move_from(RS_DATA_OLD, RS_DATA_NEW, 0); }
