/* covfuzz.h — a small fuzzer guided by coverage, with nothing but gcc (-fsanitize-coverage=trace-pc). The program that
 * includes it defines MAXN (the largest case), COVFUZZ_CASE (where a case that fails is left) and static void one(const
 * uint8_t *, size_t), which runs a case. */
#ifndef COVFUZZ_H
#define COVFUZZ_H

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* ---- coverage ---- */

static uint8_t hits[65536], seen[65536];                    /* by pair of consecutive places; seen: one bit per magnitude */
static uintptr_t last_pc;
void __sanitizer_cov_trace_pc(void);
__attribute__((no_sanitize_coverage, no_sanitize_address)) void __sanitizer_cov_trace_pc(void) {
    uintptr_t pc = (uintptr_t)__builtin_return_address(0);
    uint8_t *h = &hits[(pc ^ last_pc >> 1) & 65535];
    if (*h < 255) ++*h;
    last_pc = pc;
}
/* runs a case; 1 if it went somewhere new */
__attribute__((no_sanitize_coverage)) static int runs_new(const uint8_t *p, size_t n) {
    memset(hits, 0, sizeof hits);
    last_pc = 0;
    one(p, n);
    int fresh = 0;
    for (size_t i = 0; i < sizeof hits; i++) if (hits[i]) {
        uint8_t h = hits[i], b = (uint8_t)(h < 2 ? 1 : h < 3 ? 2 : h < 4 ? 4 : h < 8 ? 8 : h < 16 ? 16 : h < 32 ? 32 : h < 128 ? 64 : 128);
        if (!(seen[i] & b)) { seen[i] |= b; fresh = 1; }
    }
    return fresh;
}

static uint8_t cur[MAXN];
static size_t curn;
/* called by the sanitizers and abort: leaves the case that did it */
static void on_death(void) {
    FILE *f = fopen(COVFUZZ_CASE, "wb");
    if (f) { fwrite(cur, 1, curn, f); fclose(f); fprintf(stderr, "the case is in " COVFUZZ_CASE "\n"); }
}
static void on_abort(int sig) { (void)sig; on_death(); _exit(1); }
#if defined(__SANITIZE_ADDRESS__)
void __sanitizer_set_death_callback(void (*f)(void));
#else
#define __sanitizer_set_death_callback(f) (void)(f)
#endif

#endif
