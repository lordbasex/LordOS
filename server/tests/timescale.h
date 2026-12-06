/* timescale.h: one factor for every wall-clock bound in the tests.
 *
 * A test that says "this took under 2 s" was written on the development machine (an i9-10900). On a slower CPU
 * (the Proxmox runners' Xeon Silver 4108 is about four times slower on the mail sanitizer) or under load the same
 * work takes longer and the bound fails although nothing is wrong. test_time_scale() returns how much slower this
 * machine is right now, never less than 1, so the bounds stay as strict as before on the machine they were set on:
 *
 *   - LORD_TEST_TIME_SCALE=<x> (1 to 100) sets it by hand;
 *   - otherwise a short calibration (a fixed integer and memory workload, the median of 5 runs) is compared with
 *     what it takes on the development machine.
 *
 * Include it after the test's feature macros (it needs clock_gettime). Use it only for upper bounds ("returned at
 * once", "bounded time"), never for lower bounds ("waited at least"). */
#ifndef LORD_TESTS_TIMESCALE_H
#define LORD_TESTS_TIMESCALE_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

/* the calibration's median on the development machine (i9-10900, idle), in seconds */
#define TIMESCALE_REF_S 0.0120

static inline double timescale_now_(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* pointer chasing over 1 MB (cache misses, like a parser walking a big tree) plus integer work; never instrumented,
 * so a sanitizer build measures the machine, not the sanitizer */
__attribute__((no_sanitize("address", "undefined")))
static inline double timescale_run_(uint32_t *ring, uint32_t n)
{
    double t0 = timescale_now_();
    uint32_t i = 0, h = 2166136261u;
    for (uint32_t k = 0; k < 1000000; k++) { i = ring[i]; h = (h ^ i) * 16777619u; }
    for (uint32_t k = 0; k < 2000000; k++) h = (h ^ (k >> 3)) * 16777619u + (h >> 7);
    volatile uint32_t sink = h + i + n;
    (void)sink;
    return timescale_now_() - t0;
}

static inline double test_time_scale(void)
{
    static double scale;
    if (scale > 0) return scale;
    const char *e = getenv("LORD_TEST_TIME_SCALE");
    if (e && *e) {
        double v = strtod(e, NULL);
        scale = v >= 1 && v <= 100 ? v : 1;
        if (scale > 1) fprintf(stderr, "time scale %.2f (LORD_TEST_TIME_SCALE)\n", scale);
        return scale;
    }
    const uint32_t n = 1u << 18;                       /* 1 MB of uint32_t */
    uint32_t *ring = malloc((size_t)n * sizeof *ring);
    if (!ring) return scale = 1;
    /* one random cycle through every slot (Sattolo), from a fixed seed */
    for (uint32_t k = 0; k < n; k++) ring[k] = k;
    uint64_t s = 0x9e3779b97f4a7c15ull;
    for (uint32_t k = n - 1; k > 0; k--) {
        s ^= s << 13; s ^= s >> 7; s ^= s << 17;
        uint32_t j = (uint32_t)(s % k), t = ring[k];
        ring[k] = ring[j]; ring[j] = t;
    }
    double r[5];
    for (int k = 0; k < 5; k++) r[k] = timescale_run_(ring, n);
    free(ring);
    for (int a = 1; a < 5; a++) for (int b = a; b > 0 && r[b] < r[b - 1]; b--) { double t = r[b]; r[b] = r[b - 1]; r[b - 1] = t; }
    double v = r[2] / TIMESCALE_REF_S;
    scale = v > 1 ? (v < 100 ? v : 100) : 1;
    if (scale >= 1.05) fprintf(stderr, "time scale %.2f (calibration %.1f ms, %.1f ms on the development machine)\n",
                           scale, r[2] * 1e3, TIMESCALE_REF_S * 1e3);
    return scale;
}

/* calibrated when the test starts, never inside a measured interval (a bound's two sides are evaluated in any order) */
__attribute__((constructor)) static void timescale_init_(void) { (void)test_time_scale(); }

#endif
