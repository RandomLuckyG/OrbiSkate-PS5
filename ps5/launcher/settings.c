// SPDX-License-Identifier: GPL-3.0-or-later
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "settings.h"

static int read_from(const char *path, const char *key, int value) {
    static char text[16384];
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return value;
    const ssize_t n = read(fd, text, sizeof(text) - 1);
    close(fd);
    text[n > 0 ? n : 0] = 0;
    const size_t len = strlen(key);
    for (char *line = text; line; line = strchr(line, '\n')) {
        line += strspn(line, "\n\r\t ");
        if (strncmp(line, key, len))
            continue;
        const char *p = line + len;
        p += strspn(p, " \t");
        if (*p++ != '=')
            continue;
        char *end;
        const long found = strtol(p, &end, 10);
        if (end != p && found >= 0 && found <= 100000)
            value = (int)found;
    }
    return value;
}

int setting(const char *key, int fallback) {
    return read_from(DATA_DIR "/menu.ini", key, read_from(DATA_DIR "/config.ini", key, fallback));
}

int setting_keep(const char *key, int value) {
    static char old[16384], text[sizeof(old) + 128];
    const char *path = DATA_DIR "/menu.ini", *fresh = DATA_DIR "/menu.ini.new";
    ssize_t n = 0;
    int fd = open(path, O_RDONLY);
    if (fd >= 0) {
        n = read(fd, old, sizeof(old) - 1);
        close(fd);
    } else if (errno != ENOENT)
        return -1;
    if (n < 0 || n == (ssize_t)sizeof(old) - 1) // not read whole: left alone
        return -1;
    old[n] = 0;
    const size_t len = strlen(key);
    size_t at = 0;
    for (const char *line = old; *line;) {
        const size_t whole = strcspn(line, "\n"), blank = strspn(line, " \t");
        const char *after = line + blank;
        if (strncmp(after, key, len) || after[len + strspn(after + len, " \t")] != '=') {
            memcpy(text + at, line, whole);
            at += whole;
            text[at++] = '\n';
        }
        line += whole + (line[whole] == '\n');
    }
    at += (size_t)snprintf(text + at, sizeof(text) - at, "%.60s=%d\n", key, value);
    mkdir(DATA_DIR, 0777);
    fd = open(fresh, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return -1;
    fchmod(fd, 0666); // the game writes it too
    const int ok = write(fd, text, at) == (ssize_t)at;
    close(fd);
    if (ok && !rename(fresh, path))
        return 0;
    unlink(fresh);
    return -1;
}
