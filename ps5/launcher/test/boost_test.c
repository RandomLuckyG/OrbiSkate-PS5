// SPDX-License-Identifier: GPL-3.0-only
// The clock control on the PC, with a made-up console: cc -DDATA_DIR='"/tmp/boost"' boost_test.c ../settings.c
#include <assert.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static time_t g_now = 1000;
static time_t test_time(time_t *t) { (void)t; return g_now; }
#define time test_time
#define NEO_CPU_TEST
#define NEO_GPU_TEST
static unsigned g_gpu_clock, g_cpu_clock, g_most_gpu, g_writes;
static int g_refuse;
static int g_soc, g_core;
int sceKernelGetCpuTemperature(int *t) { *t = g_core; return g_core ? 0 : -1; }
int sceKernelGetSocSensorTemperature(int i, int *t) { (void)i; *t = g_soc; return g_soc ? 0 : -1; }
static int cpu_backend_supported(void) { return 1; }
static int cpu_backend_read(unsigned *out, unsigned *cores);
static int cpu_backend_set(unsigned mhz) { (void)mhz; g_writes++; if (g_refuse) return -1; g_cpu_clock = 3200; return 0; }
static int cpu_backend_restore(void) { g_writes++; g_cpu_clock = 2844; return 0; }
static int gpu_backend_supported(void) { return 1; }
static int gpu_backend_read(unsigned *out) { *out = g_gpu_clock; return 0; }
static int gpu_backend_set(unsigned mhz) { g_writes++; if (g_refuse && mhz > 1800) return -1; g_gpu_clock = mhz; if (mhz > g_most_gpu) g_most_gpu = mhz; return 0; }
static int g_toasts;
#include "../boost.c"
static int cpu_backend_read(unsigned *out, unsigned *cores) {
    for (int i = 0; i < CPU_CORES; i++) cores[i] = g_cpu_clock, cpu_last_pstate[i] = g_cpu_clock == 3200 ? 0 : 1;
    *out = g_cpu_clock;
    return 0;
}
void say(const char *fmt, ...) { (void)fmt; }
void notify(const char *text) { (void)text; g_toasts++; }

static void put(const char *name, const char *text) {
    char path[200];
    snprintf(path, sizeof(path), DATA_DIR "/%s", name);
    FILE *f = fopen(path, "w");
    fputs(text, f);
    fclose(f);
}
static int there(const char *path) { return !access(path, F_OK); }
static void ticks(int n, pid_t game) { while (n--) g_now += 2, boost_tick(game); }
static void normal(void) { g_gpu_clock = 1800, g_cpu_clock = 2844; }

int main(void) {
    system("rm -rf " DATA_DIR " && mkdir " DATA_DIR);
    normal(), g_soc = 60, g_core = 55;
    boost_start();
    ticks(5, 7); // no settings at all: nothing is written to the driver
    assert(!g_writes && !there(ON_FILE) && there(STATUS_FILE));
    put("config.ini", "# test\ncpu_boost=1\ngpu_boost = 1\r\ngpu_boost_mhz=9999\n");
    ticks(1, 7);
    assert(!g_writes); // read once only
    ticks(2, 7);
    assert(g_cpu_clock == 3200 && g_gpu_clock == 2200 && there(ON_FILE)); // 9999 is not obeyed
    put("menu.ini", "gpu_boost_mhz=2100\n"); // the menu wins over config.ini
    ticks(3, 7);
    assert(g_gpu_clock == 2100 && g_cpu_clock == 3200);
    unsigned n = g_writes;
    ticks(50, 7);
    assert(g_writes == n);
    g_soc = 82; ticks(1, 7); assert(g_gpu_clock == 2100); // one warm reading
    ticks(1, 7); assert(g_gpu_clock == 1800 && g_cpu_clock == 2844 && !there(ON_FILE));
    g_soc = 75; ticks(5, 7); assert(g_gpu_clock == 1800); // still too warm to begin again
    g_soc = 68; ticks(2, 7); assert(g_gpu_clock == 2100 && g_cpu_clock == 3200);
    g_core = 90; ticks(1, 7); assert(g_gpu_clock == 1800); // very hot: at once
    g_core = 55; ticks(2, 7); assert(g_gpu_clock == 2100);
    g_core = 90; ticks(1, 7); g_core = 55; ticks(20, 7);
    assert(g_gpu_clock == 1800 && g_cpu_clock == 2844); // the third time: for good
    normal(); ticks(1, 0); assert(!there(STATUS_FILE));
    ticks(2, 8); assert(g_gpu_clock == 2100 && there(STATUS_FILE)); // the next game
    g_soc = g_core = 0; ticks(1, 8); assert(g_gpu_clock == 1800 && !there(ON_FILE)); // no temperature, no boost
    g_soc = 60; ticks(1, 8); assert(g_gpu_clock == 2100 && there(ON_FILE));
    n = g_writes; normal(); ticks(2, 0); // the game closed: the clocks are the system's, no write
    assert(g_writes == n && !there(ON_FILE));
    ticks(1, 9); assert(there(ON_FILE));
    boost_start(); // the console went down with it on
    assert(g_toasts == 1 && there(OFF_FILE) && !there(ON_FILE));
    ticks(3, 9); assert(g_gpu_clock == 1800 && g_cpu_clock == 2844);
    unlink(OFF_FILE); ticks(3, 9); assert(g_gpu_clock == 2100);
    boost_stop(); assert(g_gpu_clock == 1800 && g_cpu_clock == 2844 && !there(ON_FILE));
    normal(); ticks(1, 0); g_refuse = 1; ticks(3, 10); n = g_writes; ticks(20, 10);
    assert(g_writes == n && g_gpu_clock == 1800); // refused: not asked again and again
    assert(g_most_gpu <= 2200);
    puts("boost_test: ok");
    return 0;
}
