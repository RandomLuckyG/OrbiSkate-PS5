// SPDX-License-Identifier: GPL-3.0-or-later
//
// The home screen's pictures of an installed game are files of the system, one per language, as .png and as .dds (512 x 512).
// The game's own are kept in BACKUP before the first change, and nothing is replaced unless that copy reads back the same.
// The home screen keeps what it drew and shows the new ones after a restart of the console. Its process (SceShellUI) is not
// ended for it: that works, but it throws out what OnionHEN runs inside it (seen on the console, 2026-12-31).
// The new file is written beside the old one and renamed over it: a console that goes down meanwhile has one or the other.
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "home_icon.h"
#include "inject.h"
#include "settings.h"

#define FOLDER "/user/appmeta/CUSA37423"
#define BACKUP "/data/ProsperoSkate/icon-original"
#define MOST (4 << 20)

extern const uint8_t icon_png[], icon_png_end[], icon_dds[], icon_dds_end[];
#define PICTURE(name, file)                                                                                                    \
    __asm__(".section .rodata\n.balign 16\n.global " #name "\n" #name ":\n.incbin \"" file "\"\n.global " #name "_end\n" #name "_end:\n.previous\n")
PICTURE(icon_png, "assets/prosperoskate_home.png");
PICTURE(icon_dds, "assets/prosperoskate_home.dds");

static uint8_t *read_all(const char *path, size_t *size) {
    const int fd = open(path, O_RDONLY);
    struct stat st;
    uint8_t *data = NULL;
    size_t done = 0;
    if (fd < 0)
        return NULL;
    if (!fstat(fd, &st) && st.st_size > 0 && st.st_size <= MOST && (data = malloc((size_t)st.st_size)))
        for (ssize_t n; done < (size_t)st.st_size && (n = read(fd, data + done, (size_t)st.st_size - done)) > 0;)
            done += (size_t)n;
    close(fd);
    if (data && done != (size_t)st.st_size)
        free(data), data = NULL;
    *size = done;
    return data;
}

static int same(const char *path, const uint8_t *data, size_t size) {
    size_t n = 0;
    uint8_t *now = read_all(path, &n);
    const int yes = now && n == size && !memcmp(now, data, size);
    free(now);
    return yes;
}

static int put(const char *path, const uint8_t *data, size_t size, mode_t mode) {
    char fresh[256];
    snprintf(fresh, sizeof(fresh), "%s.new", path);
    const int fd = open(fresh, O_WRONLY | O_CREAT | O_TRUNC, mode);
    size_t done = 0;
    if (fd < 0)
        return -1;
    for (ssize_t n; done < size && (n = write(fd, data + done, size - done)) > 0;)
        done += (size_t)n;
    fchmod(fd, mode);
    fsync(fd);
    close(fd);
    if (done == size && same(fresh, data, size) && !rename(fresh, path))
        return 0;
    const int why = errno;
    unlink(fresh);
    errno = why;
    return -1;
}

static int home_icon(int on, int *failed) {
    int changed = 0;
    take_rights();
    for (int i = -1; i < 31; i++)
        for (int k = 0; k < 2; k++) {
            const uint8_t *ours = k ? icon_dds : icon_png;
            const size_t ours_size = (size_t)(k ? icon_dds_end - icon_dds : icon_png_end - icon_png);
            char name[32], path[256], kept[256], language[8] = "";
            if (i >= 0)
                snprintf(language, sizeof(language), "_%02d", i);
            snprintf(name, sizeof(name), "icon0%s.%s", language, k ? "dds" : "png");
            snprintf(path, sizeof(path), FOLDER "/%s", name);
            snprintf(kept, sizeof(kept), BACKUP "/%s", name);
            struct stat st, st_kept;
            if (stat(path, &st)) // only the pictures the game has
                continue;
            const int is_ours = same(path, ours, ours_size);
            if (is_ours == !!on)
                continue;
            size_t size = 0;
            uint8_t *original = read_all(on ? path : kept, &size);
            // On: what is there the first time is the game's. A copy once kept is never written over: later it could be an older picture of ours.
            int rc = original ? 0 : -1;
            if (!rc && on && stat(kept, &st_kept)) {
                mkdir("/data/ProsperoSkate", 0777);
                mkdir(BACKUP, 0777);
                rc = put(kept, original, size, 0666);
            }
            if (!rc)
                rc = on ? put(path, ours, ours_size, st.st_mode & 0777) : put(path, original, size, st.st_mode & 0777);
            free(original);
            changed += !rc;
            *failed += !!rc;
            if (rc)
                say("home icon: %s: errno %d\n", name, errno);
        }
    if (changed)
        say("home icon: %d pictures %s\n", changed, on ? "are ours" : "are the game's own again");
    return changed;
}

void home_icon_tick(void) {
    static int last = -1;
    const int on = !!setting("home_icon", 1);
    if (on == last)
        return;
    last = on;
    // Done once and kept in menu.ini: the pictures are not touched again until the switch is changed.
    if (on == !!setting("home_icon_set", 0))
        return;
    int failed = 0;
    const int changed = home_icon(on, &failed);
    if (!failed && setting_keep("home_icon_set", on))
        say("home icon: menu.ini could not be written, checked again at the next start\n");
    if (changed)
        notify("ProsperoSkate: the picture on the home screen changes after the next restart of the PS5.");
}
