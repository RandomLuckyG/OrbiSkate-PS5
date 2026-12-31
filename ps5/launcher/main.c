// SPDX-License-Identifier: GPL-3.0-or-later
// prosperoskate.elf: sent to elfldr before the game, it waits for skate. (CUSA37423) and says when it saw it.
// Then holds the game at its boot gate, loads the embedded OrbiSkate plugin and lets it go. It stays resident and does
// this at every launch, until the console is turned off or a newer copy of it is sent.
#include <errno.h>
#include <stdint.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdlib.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <string.h>
#include <ps5/kernel.h>
#include <ps5/mdbg.h>
#include <sys/mman.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include "inject.h"
#include "memory8.h"
#include "boost.h"
#include "home_icon.h"
#include "settings.h"

#define TITLE_ID "CUSA37423"
// rs_layout_bootstrap of update 1.29 (src/build/ps4-1.29): it runs once, during boot.
#define BOOT_GATE 0x7CF0BA0

typedef struct {
    char reserved[45];
    char message[3075];
} notify_request_t;
int sceKernelSendNotificationRequest(int, notify_request_t *, size_t, int);

typedef struct {
    uint32_t app_id;
    uint64_t unknown1;
    char title_id[14];
    char unknown2[0x3c];
} app_info_t;
int sceKernelGetAppInfo(pid_t pid, app_info_t *info);

void say(const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    fputs(line, stdout);
    mkdir("/data/ProsperoSkate", 0777);
    const int fd = open("/data/ProsperoSkate/launcher.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0) {
        write(fd, line, strlen(line));
        close(fd);
    }
}

void notify(const char *text) {
    notify_request_t req = {0};
    snprintf(req.message, sizeof(req.message), "%s", text);
    sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
    say("%s\n", text);
}

static time_t g_last_toast;
static int g_quiet; // loading again after a map switch: no toasts

void progress(int percent) {
    const time_t now = time(NULL);
    if (g_quiet || now - g_last_toast < 3)
        return;
    g_last_toast = now;
    char bar[11] = "----------", text[120];
    for (int i = 0; i < percent / 10 && i < 10; i++)
        bar[i] = '#';
    snprintf(text, sizeof(text), "ProsperoSkate loading [%s] %d%%\nThe game is paused, this is normal.", bar, percent);
    notify(text);
}

// The pid of the game's process, and its thread name (the process is SceSysCore until it execs); 0 if not running.
static pid_t find_game(char name[32]) {
    static uint8_t buf[1 << 20];
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    size_t len = sizeof(buf);
    if (sysctl(mib, 4, buf, &len, NULL, 0))
        return 0;
    // struct kinfo_proc as the payload SDK's samples read it: size at 0, pid at 72, thread name at 447.
    for (uint8_t *p = buf; p < buf + len;) {
        const int size = *(int *)p;
        if (size <= 0)
            break;
        const pid_t pid = *(pid_t *)&p[72];
        app_info_t info = {0};
        if (!sceKernelGetAppInfo(pid, &info) && !strncmp(info.title_id, TITLE_ID, 9)) {
            snprintf(name, 32, "%s", (const char *)&p[447]);
            return pid;
        }
        p += size;
    }
    return 0;
}

// The rights ps5-mod-env's daemon runs with; a failed mdbg call can leave the process with others.
void take_rights(void) {
    static const uint8_t caps[16] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                                     0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    const pid_t me = getpid();
    kernel_set_ucred_uid(me, 0);
    kernel_set_ucred_authid(me, 0x4800000000010003ULL);
    kernel_set_ucred_caps(me, caps);
}

// Writes into the game's code (the same way as ps5-mod-env): if a plain write is refused, the page gets write
// permission for the moment of the write and then exactly its old protection.
int write_code(pid_t pid, intptr_t addr, const void *data, size_t len) {
    take_rights();
    if (!mdbg_copyin(pid, data, addr, len))
        return 0;
    take_rights();
    const int prot = kernel_get_vmem_protection(pid, addr, len);
    const intptr_t page = addr & ~0x3FFFL;
    const size_t size = (addr + len - page + 0x3FFF) & ~0x3FFFUL;
    int refused = prot < 0 ? -1 : kernel_mprotect(pid, page, size, prot | PROT_READ | PROT_WRITE);
    // Refused once on 2026-12-31 for the return trap, right after the gate's write went through: the game started without OrbiSkate.
    for (int again = 0; prot >= 0 && refused && again < 10; again++) {
        usleep(5000);
        take_rights();
        refused = kernel_mprotect(pid, page, size, prot | PROT_READ | PROT_WRITE);
    }
    if (refused) {
        say("protection %d, could not add write\n", prot);
        return -1;
    }
    int rc = mdbg_copyin(pid, data, addr, len);
    if (rc) {
        take_rights();
        rc = kernel_proc_copyin(pid, data, addr, len);
    }
    const int back = kernel_mprotect(pid, page, size, prot);
    if (rc || back)
        say("protection %d, write rc %d, restore protection rc %d\n", prot, rc, back);
    return rc;
}

// Spins the game at BOOT_GATE, then puts the original bytes back. Writes only over the expected bytes.
static int test_gate(pid_t pid) {
    static const uint8_t expected[4] = {0x55, 0x48, 0x89, 0xe5}; // push rbp; mov rbp, rsp
    static const uint8_t spin[2] = {0xeb, 0xfe};                 // jmp self
    uint8_t found[4] = {0}, check[2] = {0};
    int ms = 0, rc = -1;
    take_rights();
    for (; ms < 3000; ms += 10) { // the image may not be mapped yet
        rc = mdbg_copyout(pid, BOOT_GATE, found, sizeof(found));
        if (!rc && !memcmp(found, expected, sizeof(expected)))
            break;
        usleep(10000);
    }
    say("gate bytes after %d ms: rc %d, %02x %02x %02x %02x\n", ms, rc, found[0], found[1], found[2], found[3]);
    if (ms >= 3000) {
        notify("ProsperoSkate: unexpected game code, nothing was changed.");
        return 1;
    }
    for (int attempt = 0; attempt < 20; attempt++) { // a write right after the spawn can be refused
        rc = write_code(pid, BOOT_GATE, spin, sizeof(spin));
        if (!rc)
            break;
        usleep(10000);
    }
    const int rc2 = mdbg_copyout(pid, BOOT_GATE, check, sizeof(check));
    say("gate write rc %d, read back rc %d, %02x %02x\n", rc, rc2, check[0], check[1]);
    if (rc || rc2 || memcmp(check, spin, sizeof(spin))) {
        write_code(pid, BOOT_GATE, expected, sizeof(spin));
        notify("ProsperoSkate: could not write the gate.");
        return 1;
    }
    g_last_toast = time(NULL); // the progress bar only when loading takes more than a few seconds
    rc = inject_plugin(pid, BOOT_GATE, expected, sizeof(spin));
    if (rc)
        notify("ProsperoSkate: loading failed. Close the game.");
    else
        say("loaded, the game continues\n"); // no notification: the plugin shows its own
    return rc != 0;
}

// Only one copy may watch: two would fight over the gate. The newest wins (it may carry a newer plugin): it
// connects to the older one's local port, and the older one quits.
#define CONTROL_PORT 9511

static int take_over(void) {
    struct sockaddr_in at = {0};
    at.sin_len = sizeof(at);
    at.sin_family = AF_INET;
    at.sin_port = htons(CONTROL_PORT);
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    for (int attempt = 0; attempt < 100; attempt++) { // the older one may be in the middle of a load
        const int s = socket(AF_INET, SOCK_STREAM, 0);
        const int one = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        if (!bind(s, (struct sockaddr *)&at, sizeof(at)) && !listen(s, 1)) {
            fcntl(s, F_SETFL, O_NONBLOCK);
            return s;
        }
        close(s);
        const int c = socket(AF_INET, SOCK_STREAM, 0);
        connect(c, (struct sockaddr *)&at, sizeof(at));
        close(c);
        usleep(300000);
    }
    return -1;
}

static int g_control = -1;

// ---- restarting the game, as ps5-mod-env does it ----

// The plugin leaves this file when a change to the mods needs a new boot.
#define RESTART_FLAG "/data/ProsperoSkate/restart.flag"

typedef struct {
    uint32_t size;
    int32_t user_id;
    uint32_t app_opt;
    uint64_t crash_report;
    uint64_t check_flag;
} launch_param_t;

static void *sony(const char *library, const char *symbol) {
    void *h = dlopen(library, RTLD_LAZY);
    return h ? dlsym(h, symbol) : NULL;
}

// In its own thread: the call answers only once the game is up, and the gate has to be set long before that.
static void *launch_game(void *arg) {
    int (*init)(void) = sony("libSceSystemService.sprx", "sceLncUtilInitialize");
    int (*launch)(const char *, const char **, launch_param_t *) = sony("libSceSystemService.sprx", "sceLncUtilLaunchApp");
    int (*user_init)(void *) = sony("libSceUserService.sprx", "sceUserServiceInitialize");
    int (*user)(int *) = sony("libSceUserService.sprx", "sceUserServiceGetForegroundUser");
    if (!launch) {
        notify("ProsperoSkate: cannot start the game, start it yourself.");
        return arg;
    }
    if (init)
        init();
    launch_param_t param = {0};
    param.size = sizeof(param);
    param.user_id = -1;
    int uid = -1;
    if (user_init)
        user_init(NULL);
    if (user && !user(&uid))
        param.user_id = uid;
    const int rc = launch(TITLE_ID, NULL, &param);
    say("launch: %x\n", rc);
    if (rc < 0)
        notify("ProsperoSkate: could not start the game, start it yourself.");
    return arg;
}

static int close_game(pid_t pid) {
    char name[32];
    app_info_t info = {0};
    int (*init)(void) = sony("libSceSystemService.sprx", "sceLncUtilInitialize");
    int (*kill_app)(uint32_t) = sony("libSceSystemService.sprx", "sceLncUtilKillApp");
    take_rights();
    if (init)
        init();
    if (kill_app && !sceKernelGetAppInfo(pid, &info))
        say("close: %x\n", kill_app(info.app_id));
    for (int i = 0; i < 80 && find_game(name) == pid; i++)
        usleep(100000);
    if (find_game(name) == pid)
        kill(pid, SIGKILL);
    for (int i = 0; i < 80 && find_game(name); i++)
        usleep(100000);
    if (find_game(name))
        return -1;
    sleep(3);
    return 0;
}

// Sleeps, and still answers a game launch and gives the last game's memory back.
static void wait_ms(int ms) {
    for (; ms > 0; ms -= 50) {
        memory8_tick();
        usleep(50000);
    }
}

static void start_game(void) {
    pthread_t thread;
    take_rights(); // here and not in the thread: the SDK's kernel calls are for one thread at a time
    if (!pthread_create(&thread, NULL, launch_game, NULL))
        pthread_detach(thread);
}

static void restart_game(pid_t pid) {
    wait_ms(5000);
    int failed = close_game(pid);
    boost_tick(0);
    for (int i = 0; i < 100 && !failed && !memory8_settled(); i++)
        wait_ms(100);
    if (failed)
        notify("ProsperoSkate: the game did not close, restart it yourself.");
    else if (!memory8_settled())
        notify("ProsperoSkate: the game's memory was not given back. Restart the PS5.");
    else {
        g_quiet = 1;
        start_game();
    }
}

// ---- links for the mod merge ----

// The merge gives the patch the mods' big archives under a second name instead of copying them. The game may not call
// link(2); it leaves a request (id, from, to, a line each: src/modmerge/run.cpp, mm::hard_link) and waits for the answer.
#define LINK_REQUEST "/data/ProsperoSkate/link.req"
#define LINK_TAKEN "/data/ProsperoSkate/link.work"
#define LINK_ANSWER "/data/ProsperoSkate/link.ans"
#define MODS_DIR "/data/ProsperoSkateMods/"

// Only a mod's .cas file, and only into the patch being written.
static int may_link(const char *from, const char *to) {
    const size_t mods = strlen(MODS_DIR), nf = strlen(from), nt = strlen(to);
    struct stat st;
    return !strncmp(from, MODS_DIR, mods) && !strncmp(to, MODS_DIR, mods) && !strstr(from, "..") && !strstr(to, "..") &&
           strncmp(from + mods, "patch", 5) != 0 && nf > 4 && !strcmp(from + nf - 4, ".cas") && nt > 4 && !strcmp(to + nt - 4, ".cas") &&
           (!strncmp(to + mods, "patch.new/", 10) || !strncmp(to + mods, "patch.next/", 11)) && !lstat(from, &st) && S_ISREG(st.st_mode);
}

static void *link_thread(void *arg) {
    static char text[2600];
    int refused = 0;
    unlink(LINK_REQUEST);
    for (;;) {
        if (rename(LINK_REQUEST, LINK_TAKEN)) {
            usleep(20000);
            continue;
        }
        ssize_t n = 0;
        const int fd = open(LINK_TAKEN, O_RDONLY);
        if (fd >= 0) {
            n = read(fd, text, sizeof(text) - 1);
            close(fd);
        }
        unlink(LINK_TAKEN);
        text[n > 0 ? n : 0] = 0;
        char *rest = text, *id = strsep(&rest, "\n"), *from = strsep(&rest, "\n"), *to = strsep(&rest, "\n");
        if (!from || !to)
            continue;
        const int error = !may_link(from, to) ? EINVAL : link(from, to) ? errno : 0;
        if (error && refused++ < 5)
            say("link refused, errno %d: %s -> %s\n", error, from, to);
        char answer[96];
        const int len = snprintf(answer, sizeof(answer), "%.60s%d", id, error);
        const int out = open(LINK_ANSWER ".tmp", O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (out >= 0) {
            write(out, answer, len);
            close(out);
            rename(LINK_ANSWER ".tmp", LINK_ANSWER);
        }
    }
    return arg;
}

static void quit_if_replaced(void) {
    const int c = accept(g_control, NULL, NULL);
    if (c >= 0) {
        close(c);
        if (memory8_stop()) { // the newer copy keeps asking for 30 seconds
            static int told;
            if (!told++)
                notify("ProsperoSkate: close skate. so that the new copy can start.");
            return;
        }
        boost_stop();
        close(g_control);
        say("a newer copy was sent, this one quits\n");
        exit(0);
    }
}

// The game was just seen: wait for its own image, hold it at the gate and load the plugin.
static int load_into(pid_t pid, char name[32]) {
    for (int ms = 0; ms < 30000 && strcmp(name, "eboot.bin"); ms += 20) {
        memory8_tick(); // the launch may still be waiting for its memory
        usleep(20000);
        if (find_game(name) != pid)
            return 1;
    }
    if (strcmp(name, "eboot.bin"))
        return 1;
    return test_gate(pid);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    signal(SIGPIPE, SIG_IGN);
    g_control = take_over();
    if (g_control < 0) {
        notify("ProsperoSkate: an older copy does not quit. Restart the PS5 and send the file again.");
        return 1;
    }
    // The folder of an older release: settings and save. Not while the game has its files open: then the plugin does it at its next start.
    char game[32];
    if (access(DATA_DIR, F_OK) && !access("/data/OrbiSkate", F_OK) && !find_game(game)) {
        usleep(500000); // an older copy writes its last line there
        const int rc = rename("/data/OrbiSkate", DATA_DIR);
        say("settings and save moved to %s: %d\n", DATA_DIR, rc);
    }
    rename("/data/ProsperoSkate/launcher.log", "/data/ProsperoSkate/launcher-previous.log");
    pthread_t links;
    if (!pthread_create(&links, NULL, link_thread, NULL))
        pthread_detach(links);
    take_rights();
    char name[32];
    if (!find_game(name))
        home_icon_tick();
    memory8_start();
    boost_start();
    // A game that is already running cannot be loaded into: its data is mounted. Wait for the next launch.
    pid_t done = find_game(name), loaded = 0;
    notify(done ? "ProsperoSkate ready. Close skate. and start it again.\nBy RandomLuckyG"
                : "ProsperoSkate ready. Start skate.\nBy RandomLuckyG");
    for (;;) {
        quit_if_replaced();
        const pid_t pid = find_game(name);
        if (pid && pid != done) {
            say("found pid %d, name '%s'\n", pid, name);
            done = pid;
            unlink(RESTART_FLAG);
            loaded = load_into(pid, name) ? 0 : pid;
            g_quiet = 0;
        } else if (pid && !access(RESTART_FLAG, F_OK)) {
            unlink(RESTART_FLAG);
            restart_game(pid);
        }
        boost_tick(pid && pid == loaded ? pid : 0);
        static int idle;
        if (!pid && ++idle % 20 == 0) {
            memory8_start(); // turned on in the menu since
            home_icon_tick();
        }
        wait_ms(pid ? 1000 : 100);
    }
}
