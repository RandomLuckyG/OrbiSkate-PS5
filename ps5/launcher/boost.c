// SPDX-License-Identifier: GPL-3.0-only
// The CPU and GPU clocks while skate. runs: NeoEnabler's clock control by gasb07 (neo/README.md), off unless the player
// turns it on (cpu_boost, gpu_boost, gpu_boost_mhz: SETTINGS > PERFORMANCE, or config.ini). The limits:
//  - never above what the console uses for PS5 games: the CPU's own fastest state, and at most 2200 MHz for the GPU;
//    the console's power and heat control stays in charge and may give less.
//  - no boost without a temperature reading; off at HOT degrees, on again at COOL, off for good after three times.
//  - a console that went down with a boost on finds the boosts off at the next start (no_boost), until turned on again.
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "boost.h"
#include "inject.h"
#include "settings.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#include "neo/cpu_control.h"
#include "neo/gpu_control.h"
#pragma clang diagnostic pop

#define HOT 80
#define VERY_HOT 88 // one reading is enough
#define COOL 70
#define OFF_FILE DATA_DIR "/no_boost"
#define ON_FILE DATA_DIR "/boost.on" // there while a boost is on
#define STATUS_FILE DATA_DIR "/performance.status" // for the menu

int sceKernelGetCpuTemperature(int *);
int sceKernelGetSocSensorTemperature(int, int *);

static int g_cpu, g_gpu; // what was asked of the driver: 0 or 1, 0 or MHz
static int g_hot, g_hot_reads, g_hot_times, g_marked;
static pid_t g_game;

static void mark(int on) {
    if (on == g_marked)
        return;
    g_marked = on;
    if (!on) {
        unlink(ON_FILE);
        return;
    }
    const int fd = open(ON_FILE, O_WRONLY | O_CREAT, 0666);
    if (fd >= 0) {
        fsync(fd);
        close(fd);
    }
}

// The hotter of the two sensors; 0: neither can be read.
static int temperature(void) {
    int a = 0, b = 0;
    if (sceKernelGetSocSensorTemperature(0, &a) || a < 1 || a > 125)
        a = 0;
    if (sceKernelGetCpuTemperature(&b) || b < 1 || b > 125)
        b = 0;
    return a > b ? a : b;
}

static int wanted_gpu(void) {
    const int mhz = setting("gpu_boost_mhz", 2200);
    if (!setting("gpu_boost", 0))
        return 0;
    return mhz > 1800 && gpu_target_valid((unsigned)mhz) ? mhz : 2200;
}

static char g_last_status[256];
static time_t g_status_at;
static int g_status_state = -1;

static void write_status(int degrees, const char *note) {
    char text[256];
    const time_t now = time(NULL);
    const int state = g_cpu | g_gpu << 1 | g_hot << 14 | cpu.blocked << 15 | gpu.blocked << 16;
    if (state == g_status_state && now - g_status_at < 10 && now >= g_status_at)
        return;
    snprintf(text, sizeof(text), "%u %u %d\n%s\n", cpu.reading_valid ? cpu.actual : 0, gpu.reading_valid ? gpu.actual : 0, degrees, note);
    g_status_state = state, g_status_at = now;
    if (!strcmp(text, g_last_status))
        return;
    const int fd = open(STATUS_FILE ".tmp", O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return;
    const size_t len = strlen(text);
    const int whole = write(fd, text, len) == (ssize_t)len;
    close(fd);
    if (whole && !rename(STATUS_FILE ".tmp", STATUS_FILE))
        strcpy(g_last_status, text);
}

void boost_start(void) {
    unlink(STATUS_FILE);
    if (access(ON_FILE, F_OK))
        return;
    const int fd = open(OFF_FILE, O_WRONLY | O_CREAT, 0666);
    if (fd >= 0)
        close(fd);
    unlink(ON_FILE);
    notify("ProsperoSkate: the console went down with a boost on, so the boosts are off. They can be turned on again in the menu.");
}

static void ask(int want_cpu, int want_gpu, pid_t game) {
    if (want_cpu || want_gpu)
        mark(1); // before the clocks change
    if (want_cpu != g_cpu || (!want_cpu && cpu.restore_pending)) {
        g_cpu = want_cpu;
        say("boost: cpu %s: %d, %s\n", want_cpu ? "on" : "off", cpu_request(want_cpu, CPU_DEFAULT_MHZ, game), cpu.message);
    }
    if (want_gpu != g_gpu || (!want_gpu && gpu.restore_pending)) {
        g_gpu = want_gpu;
        say("boost: gpu %d: %d, %s\n", want_gpu, gpu_request(want_gpu != 0, want_gpu ? want_gpu : 2200, game), gpu.message);
    }
    if (!want_cpu && !want_gpu && !cpu.restore_pending && !gpu.restore_pending)
        mark(0);
}

void boost_tick(pid_t game) {
    static time_t last;
    static int seen_cpu, seen_gpu, cpu_actions, gpu_actions;
    const time_t now = time(NULL);
    if (game == g_game && now - last < 2 && now >= last)
        return;
    last = now;
    if (game != g_game) {
        g_game = game;
        g_hot = g_hot_reads = g_hot_times = 0;
        g_last_status[0] = 0, g_status_state = -1;
        if (!game) { // the system has its own clocks again
            cpu_owner_changed(0);
            gpu_owner_changed(0);
            ask(0, 0, 0);
            unlink(STATUS_FILE);
        }
    }
    if (!game)
        return;

    // The plugin empties menu.ini before it writes it: a change counts when it is read twice.
    const int off = !access(OFF_FILE, F_OK);
    const int read_cpu = off ? 0 : setting("cpu_boost", 0) != 0, read_gpu = off ? 0 : wanted_gpu();
    static int set_cpu, set_gpu;
    if (read_cpu == seen_cpu)
        set_cpu = read_cpu;
    if (read_gpu == seen_gpu)
        set_gpu = read_gpu;
    seen_cpu = read_cpu, seen_gpu = read_gpu;

    const int degrees = temperature();
    g_hot_reads = degrees >= HOT ? g_hot_reads + 1 : 0;
    if (!g_hot && (g_cpu || g_gpu) && (degrees >= VERY_HOT || g_hot_reads >= 2)) {
        g_hot = 1, g_hot_times++;
        say("boost: %d degrees, off (%d)\n", degrees, g_hot_times);
    } else if (g_hot && degrees && degrees <= COOL && g_hot_times < 3)
        g_hot = 0;
    const int allowed = degrees && !g_hot;
    ask(allowed && set_cpu, allowed ? set_gpu : 0, game);
    cpu_poll(game);
    gpu_poll(game);
    if (cpu_actions != (int)cpu.actions || gpu_actions != (int)gpu.actions) {
        cpu_actions = cpu.actions, gpu_actions = gpu.actions;
        say("boost: %d degrees; cpu: %s; gpu: %s\n", degrees, cpu.message, gpu.message);
    }

    char note[120] = "";
    if (off)
        snprintf(note, sizeof(note), "The console went down with a boost on: the boosts are off.");
    else if ((set_cpu || set_gpu) && !degrees)
        snprintf(note, sizeof(note), "No boost: the temperature cannot be read.");
    else if (g_hot)
        snprintf(note, sizeof(note), g_hot_times < 3 ? "Too warm: the boost waits until it cools down." : "Too warm three times: no boost until the next start.");
    else if ((g_cpu && cpu.blocked) || (g_gpu && gpu.blocked))
        snprintf(note, sizeof(note), "The console refused a boost.");
    write_status(degrees, note);
}

void boost_stop(void) {
    ask(0, 0, g_game);
    mark(0);
    unlink(STATUS_FILE);
}
