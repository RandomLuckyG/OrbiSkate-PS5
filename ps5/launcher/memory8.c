// SPDX-License-Identifier: GPL-3.0-only
// 8 GiB of memory for skate., instead of the 5.25 GiB of a PS4 Pro game: NeoEnabler by gasb07 (neo/README.md).
// At a game's launch ShellCore's mount call waits for us; for skate. the kernel's budget extension is set for that one
// launch, and put back when the game has closed. NeoEnabler relies on ps-patch-system to make ShellCore's code writable;
// here only the two pages it needs are.
// Off with memory_8gb=0 (menu or config.ini). A console that froze in the middle of it finds it off at the next start (no_8gb).
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <sys/user.h>
#include <time.h>
#include <unistd.h>
#include <ps5/kernel.h>
#include "inject.h"
#include "memory8.h"
#include "settings.h"

static void log_line(const char *fmt, ...) {
    char line[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    say("memory: %s\n", line);
}

static pid_t find_proc(const char *comm) {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    size_t n = 0;
    if (sysctl(mib, 4, NULL, &n, NULL, 0) || !n || n > 32 * 1024 * 1024)
        return -1;
    n += 16 * sizeof(struct kinfo_proc);
    unsigned char *buf = malloc(n);
    pid_t pid = -1;
    if (buf && !sysctl(mib, 4, buf, &n, NULL, 0))
        for (size_t off = 0; off + sizeof(struct kinfo_proc) <= n;) {
            const struct kinfo_proc *p = (const void *)(buf + off);
            if (p->ki_structsize < (int)sizeof(*p) || (size_t)p->ki_structsize > n - off)
                break;
            if (!strncmp(p->ki_comm, comm, sizeof(p->ki_comm))) {
                pid = p->ki_pid;
                break;
            }
            off += (size_t)p->ki_structsize;
        }
    free(buf);
    return pid;
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#include "neo/firmware_version.h"
#include "neo/dynlib.h"
#define BM_LOG(...) log_line(__VA_ARGS__)
#include "neo/memory_control.h"
#pragma clang diagnostic pop

#define OFF_FILE "/data/ProsperoSkate/no_8gb"
#define TRYING_FILE "/data/ProsperoSkate/8gb.trying" // there while something is being changed: still there after a freeze

static int g_on;     // our hook is in place
static int g_tried;  // once per launcher
static int g_warned; // the restart notification was shown

// The firmwares NeoEnabler's README lists as working with 8 GiB; its other profiles are untested.
static int known_firmware(uint32_t fw) {
    static const uint32_t known[] = {0x09000000, 0x10010000, 0x12020000, 0x12200000, 0x12700000,
                                     0x13000000, 0x13200000, 0x13600000, 0x14420000};
    for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++)
        if (known[i] == fw)
            return 1;
    return 0;
}

static void trying(int on) {
    if (!on) {
        unlink(TRYING_FILE);
        return;
    }
    mkdir("/data/ProsperoSkate", 0777);
    const int fd = open(TRYING_FILE, O_WRONLY | O_CREAT, 0666);
    if (fd >= 0) {
        fsync(fd);
        close(fd);
    }
}

static int wants(const char *title) {
    const int yes = !strncmp(title, "CUSA37423", 9) && access(OFF_FILE, F_OK) && setting("memory_8gb", 1);
    if (yes)
        trying(1);
    return yes;
}

static void refused(const char *title) { log_line("%s starts with the usual memory: %s", title, memory_message); }

static uint64_t rdtsc(void) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (uint64_t)hi << 32 | lo;
}

static uint64_t ticks_per_second(void) {
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    const uint64_t from = rdtsc();
    usleep(100000);
    clock_gettime(CLOCK_MONOTONIC, &b);
    const uint64_t to = rdtsc();
    const double seconds = (double)(b.tv_sec - a.tv_sec) + (double)(b.tv_nsec - a.tv_nsec) / 1e9;
    return seconds > 0.05 && to > from ? (uint64_t)((double)(to - from) / seconds) : 1600000000ULL;
}

// The page of the mount call and the one of the hook's code: read, write, execute. ShellCore is stopped meanwhile.
static int open_pages(uint32_t fw) {
    const bm_profile *p = bm_find(fw);
    const pid_t pid = find_proc("SceShellCore");
    dynlib_obj_t obj = {0};
    if (!p || pid < 0 || kernel_dynlib_obj(pid, 0, &obj) || obj.mapbase < 0x10000 || p->end > obj.mapsize) {
        log_line("ShellCore not found, or not the expected one");
        return -1;
    }
    // Only over the expected call, or one already redirected into the hook's own place.
    unsigned char call[5];
    int32_t rel;
    if (kernel_proc_copyout(pid, (intptr_t)(obj.mapbase + p->call), call, 5)) {
        log_line("ShellCore's mount call cannot be read");
        return -1;
    }
    memcpy(&rel, call + 1, 4);
    const int64_t target = (int64_t)p->call + 5 + rel;
    if (memcmp(call, p->call_bytes, 5) && !(call[0] == 0xe8 && target >= p->cave && target < p->end)) {
        log_line("ShellCore's mount call differs: %02x %02x %02x %02x %02x", call[0], call[1], call[2], call[3], call[4]);
        return -1;
    }
    const uint64_t pages[2] = {(obj.mapbase + p->call) & ~0x3fffULL, (obj.mapbase + p->cave) & ~0x3fffULL};
    int todo[2], stopped = 0, rc = 0;
    for (int i = 0; i < 2; i++)
        todo[i] = kernel_get_vmem_protection(pid, (intptr_t)pages[i], 0x4000) != 7;
    if (!todo[0] && !todo[1])
        return 0;
    if (shellcore_stop(pid, &stopped)) {
        log_line("ShellCore could not be paused");
        shellcore_resume(pid, &stopped);
        return -1;
    }
    for (int i = 0; i < 2; i++)
        if (todo[i] && kernel_mprotect(pid, (intptr_t)pages[i], 0x4000, PROT_READ | PROT_WRITE | PROT_EXEC))
            rc = -1;
    if (shellcore_resume(pid, &stopped) && shellcore_resume(pid, &stopped))
        rc = -1;
    if (rc)
        log_line("ShellCore's pages could not be opened");
    return rc;
}

void memory8_start(void) {
    static int told;
    if (g_tried)
        return;
    if (!access(OFF_FILE, F_OK) || !setting("memory_8gb", 1)) {
        if (!told++)
            log_line("8 GiB is off (%s)", access(OFF_FILE, F_OK) ? "memory_8gb=0" : OFF_FILE);
        return;
    }
    g_tried = 1;
    const uint32_t fw = fw_raw_version();
    if (!known_firmware(fw)) {
        log_line("firmware %08x: 8 GiB is not known to work, the usual memory is used", fw);
        return;
    }
    if (!access(TRYING_FILE, F_OK)) {
        notify("ProsperoSkate: the 8 GB memory was switched off, the last try did not end well.");
        log_line("turn it on in the menu, or delete %s, to try once more", OFF_FILE);
        const int fd = open(OFF_FILE, O_WRONLY | O_CREAT, 0666);
        if (fd >= 0)
            close(fd);
        trying(0);
        g_tried = 0; // the player may turn it on again
        return;
    }
    trying(1);
    const uint64_t second = ticks_per_second();
    if (!open_pages(fw)) {
        memory_wants8 = wants;
        memory_refused8 = refused;
        memory_init(fw, second * 3);
        if (bm.attached && !memory_data_blocked && bm_field(MS_ENABLED, 1)) {
            memory_data_blocked = 1;
            log_line("the hook was not switched on");
        }
        g_on = bm.attached;
        if (g_on)
            memory_request(1);
        log_line("firmware %08x, %s", fw, memory_message);
        if (bm.fatal || strstr(bm.failure, "busy")) // a copy that died while skate. ran: no game can start
            notify("ProsperoSkate: restart the PS5 before starting a game.");
    }
    trying(0);
}

void memory8_tick(void) {
    static char last[sizeof(memory_message)];
    if (!g_on)
        return;
    memory_data_tick();
    if (strcmp(last, memory_message)) {
        snprintf(last, sizeof(last), "%s", memory_message);
        log_line("%s", last);
    }
    // Done with the dangerous part: the game has its memory, or nothing is held.
    if (!memory_data_blocked && (memory_constructor || !memory_transaction.owned) && !access(TRYING_FILE, F_OK))
        trying(0);
    if (memory_data_blocked && memory_transaction.touched && !g_warned) {
        g_warned = 1;
        notify("ProsperoSkate: restart the PS5 after this game.");
    }
}

int memory8_settled(void) { return !g_on || !memory_transaction.owned || memory_transaction.restored; }

int memory8_stop(void) {
    if (!g_on)
        return 0;
    memory8_tick();
    if (memory_shutdown())
        return -1;
    g_on = 0;
    return 0;
}
