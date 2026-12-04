/* Native Linux build: gpu_busy.h without Windows' PDH GPU counters
 * (gpu_busy.c is not built on Linux). AMD's driver says how busy the whole
 * graphics card is in sysfs (/sys/class/drm/card<N>/device/gpu_busy_percent,
 * the Steam Deck's too); that stands in for Windows' per-process 3D engine
 * share. With more than one card the busiest counts (the one the game
 * draws on, usually). A thread reads it every 250 ms while F1's "what
 * limits" or Automatic resolution wants it, as gpu_busy.c does. No such file
 * (Intel, NVIDIA, WSL): gpu_busy_take() returns -1, which its callers already
 * treat as "no number" (the frame span stands in). RECOMP_GPU_BUSY_FILE=<a
 * file holding a percent> reads that instead (tests). Native Linux N3.10. */
#if !defined(_WIN32)
#include <glob.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "gpu_busy.h"

#define GB_EVERY_MS 250
#define GB_FILES    4

static atomic_int      s_want;
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static double          s_sum, s_span;          /* busy fraction x seconds, seconds */
static int             s_state;                /* 0 not looked yet, 1 reading, -1 none */
static char            s_file[GB_FILES][256];
static int             s_nfiles;

static double gb_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

/* The busiest card's percent, or -1 when none could be read. */
static int gb_read(void)
{
    int best = -1;
    for (int i = 0; i < s_nfiles; i++) {
        FILE *f = fopen(s_file[i], "r");
        int v;
        if (!f)
            continue;
        if (fscanf(f, "%d", &v) == 1 && v >= 0 && v <= 100 && v > best)
            best = v;
        fclose(f);
    }
    return best;
}

static void *gb_thread(void *unused)
{
    struct timespec nap = { 0, GB_EVERY_MS * 1000000L };
    double last = gb_now();
    (void)unused;
    for (;;) {
        nanosleep(&nap, NULL);
        double now = gb_now(), dt = now - last;
        last = now;
        if (!atomic_load(&s_want))
            continue;
        int pct = gb_read();
        if (pct < 0)
            continue;
        pthread_mutex_lock(&s_lock);
        s_sum += pct / 100.0 * dt;
        s_span += dt;
        pthread_mutex_unlock(&s_lock);
    }
    return NULL;
}

static void gb_start(void)
{
    const char *test = getenv("RECOMP_GPU_BUSY_FILE");
    pthread_t t;
    glob_t g;

    if (test && *test) {
        snprintf(s_file[0], sizeof s_file[0], "%s", test);
        s_nfiles = 1;
    } else if (glob("/sys/class/drm/card*/device/gpu_busy_percent", 0, NULL, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc && s_nfiles < GB_FILES; i++)
            snprintf(s_file[s_nfiles++], sizeof s_file[0], "%s", g.gl_pathv[i]);
        globfree(&g);
    }
    if (!s_nfiles || gb_read() < 0) {
        s_state = -1;
        fprintf(stderr, "[GPUBUSY] no gpu_busy_percent here (AMD cards have it):"
                " the frame span stands in\n");
        return;
    }
    if (pthread_create(&t, NULL, gb_thread, NULL) != 0) {
        s_state = -1;
        return;
    }
    pthread_detach(t);
    s_state = 1;
    fprintf(stderr, "[GPUBUSY] reading %s%s\n", s_file[0],
            s_nfiles > 1 ? " (and other cards: the busiest counts)" : "");
}

void gpu_busy_want(int on)
{
    atomic_store(&s_want, on ? 1 : 0);
    if (on && s_state == 0)
        gb_start();
    if (!on) {
        pthread_mutex_lock(&s_lock);
        s_sum = s_span = 0.0;
        pthread_mutex_unlock(&s_lock);
    }
}

double gpu_busy_take(void)
{
    double r;
    pthread_mutex_lock(&s_lock);
    r = s_span > 0.0 ? s_sum / s_span : -1.0;
    s_sum = s_span = 0.0;
    pthread_mutex_unlock(&s_lock);
    return r;
}
#endif
