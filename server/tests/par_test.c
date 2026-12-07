/* par_test.c — src/par.c under stress: many small jobs back to back, as a frame's canvas_rrect calls are.
 * Every row of every job must be done exactly once, and par_rows must always come back. Before 0.8.10 a
 * worker late on the previous job took a piece of the next one: a row done twice within a few hundred
 * jobs, and a main thread waiting in par_rows for good within a few thousand (the frozen desktop of
 * 2026-12-06). `par-test N` runs N jobs (default 300000, about 2 s). */
#include "par.h"
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define ROWS 64
typedef struct { atomic_int hits[ROWS]; int spin; } Job;

static void fn(void *ctx, int a, int b) {
    Job *j = ctx;
    for (int i = a; i < b; i++) atomic_fetch_add(&j->hits[i], 1);
    for (volatile int k = 0; k < j->spin; k++) {}
}

static atomic_long progress;
static void *watch(void *arg) {
    (void)arg;
    long last = -1;
    for (;;) {
        sleep(3);
        long now = atomic_load(&progress);
        if (now == last) { fprintf(stderr, "par-test: FAIL: par_rows has not come back for 3 s (job %ld)\n", now); _exit(1); }
        last = now;
    }
    return NULL;
}

int main(int argc, char **argv) {
    long jobs = argc > 1 ? atol(argv[1]) : 300000;
    par_init(8);
    if (par_threads() < 2) { printf("par-test: skipped: needs 2 CPUs\n"); return 0; }
    pthread_t w;
    pthread_create(&w, NULL, watch, NULL);
    unsigned seed = 1;
    for (long n = 0; n < jobs; n++) {
        Job j;
        memset(&j, 0, sizeof j);
        seed = seed * 1103515245u + 12345u;
        int j0 = (int)(seed >> 16) % 8, j1 = j0 + 2 + (int)(seed >> 8) % (ROWS - 8);
        j.spin = (seed >> 4) % 4 ? 0 : 200;
        par_rows(j0, j1, fn, &j);
        for (int i = 0; i < ROWS; i++) {
            int want = i >= j0 && i < j1;
            if (atomic_load(&j.hits[i]) != want) {
                fprintf(stderr, "par-test: FAIL: job %ld row %d done %d times\n", n, i, atomic_load(&j.hits[i]));
                return 1;
            }
        }
        atomic_store(&progress, n);
    }
    printf("par-test: %ld jobs on %d threads, every row once\n", jobs, par_threads());
    return 0;
}
