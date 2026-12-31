// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/common.h"

#include "core/version.h"
#include "features/update/release_check.h"
#include "plugin/notify.h"

#define ANSWER RS_LOG_DIR "/latest-release.json"

enum { WAITING, CHECKING, CURRENT, NEWER, FAILED, OFF };
static volatile int g_state = WAITING, g_asked;
static char g_newer[24];

static int parse(const char *s, int v[3]) {
    int n = 0;
    while (*s && (*s < '0' || *s > '9'))
        s++;
    for (v[0] = v[1] = v[2] = 0; n < 3 && *s >= '0' && *s <= '9'; n++) {
        while (*s >= '0' && *s <= '9')
            v[n] = v[n] * 10 + (*s++ - '0');
        if (*s == '.')
            s++;
    }
    return n;
}

static void check(int tell) {
    static char text[16384]; // the tag stands before the release's long text
    g_state = CHECKING;
    long n = -1;
    if (rs_download("https://api.github.com/repos/" RS_PS5_REPOSITORY "/releases/latest", ANSWER)) {
        const int fd = sceKernelOpen(ANSWER, 0, 0);
        if (fd >= 0)
            n = (long)sceKernelRead(fd, text, sizeof(text) - 1), sceKernelClose(fd);
    }
    sceKernelUnlink(ANSWER);
    text[n > 0 ? n : 0] = 0;
    char tag[24] = "";
    int there[3], here[3];
    const char *at = strstr(text, "\"tag_name\"");
    if (!at || sscanf(at + 10, " : \"%23[^\"]\"", tag) != 1 || !parse(tag, there)) {
        rs_log("ProsperoSkate: release check: no answer (HTTP %d)", rs_download_status());
        g_state = FAILED;
        return;
    }
    parse(RS_PS5_VERSION, here);
    int order = 0;
    for (int i = 0; i < 3 && !order; i++)
        order = there[i] - here[i];
    rs_log("ProsperoSkate: release check: newest is %s, this is %s", tag, RS_PS5_VERSION);
    if (order <= 0) {
        g_state = CURRENT;
        return;
    }
    snprintf(g_newer, sizeof(g_newer), "%d.%d.%d", there[0], there[1], there[2]);
    g_state = NEWER;
    if (tell) {
        char line[96];
        snprintf(line, sizeof(line), "ProsperoSkate v%s is out\nGet it on GitHub", g_newer);
        rs_notify(line);
    }
}

static void *thread(void *arg) {
    (void)arg;
    if (cfg_enabled("update_check")) {
        sceKernelUsleep(20 * 1000000); // the boot first
        check(1);
    } else
        g_state = OFF;
    for (;; sceKernelUsleep(1000000))
        if (g_asked)
            g_asked = 0, check(0);
    return NULL;
}

int release_check_start(void) { return rs_thread_start(thread, NULL, 64 * 1024, "rs_release"); }
void release_check_again(void) { g_asked = 1; }
const char *release_check_newer(void) { return g_state == NEWER ? g_newer : ""; }
const char *release_check_text(void) {
    static const char *const k_text[] = {"Checks at start-up", "Checking...", "Up to date", "A new version is on GitHub", "Could not check", "Press Cross to check"};
    return k_text[g_state];
}
