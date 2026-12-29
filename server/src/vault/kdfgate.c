/* kdfgate.c — see kdfgate.h */
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/sysinfo.h>
#include <time.h>
#include <unistd.h>
#include "kdfgate.h"
#include "kdbx.h"
#include "smem.h"
#include "../../third_party/monocypher/monocypher.h"

static int turn_fd = -1, mem_fd = -1, told;
static void (*tell_fn)(const char *);
static pthread_t main_th;
static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;      /* one of this process's threads at a time */
static _Thread_local int behind;
static const char *why;
static uint64_t why_mb;
static long why_free;
static double argon_rate, aes_rate;                          /* seconds for a KiB·pass, and for a round; 0: not measured yet */
static double t0;
static uint64_t now_kib, now_passes;

static double secs(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void nap(void) { nanosleep(&(struct timespec){ 0, 50000000 }, NULL); }
static int is_main(void) { return tell_fn && pthread_equal(pthread_self(), main_th); }

/* MemTotal and MemAvailable, in MB: what programs could still take without anybody being pushed out. sysinfo doesn't say it */
static long meminfo(long *total) {
    char b[1024], *p;
    ssize_t n = mem_fd >= 0 ? pread(mem_fd, b, sizeof b - 1, 0) : -1;
    *total = 0;
    if (n > 0) {
        b[n] = 0;
        if ((p = strstr(b, "MemTotal:"))) *total = atol(p + 9) / 1024;
        if ((p = strstr(b, "MemAvailable:")) && *total > 0) return atol(p + 13) / 1024;
    }
    /* nobody told us: half of what there is */
    struct sysinfo si;
    if (sysinfo(&si)) return -1;
    *total = (long)((uint64_t)si.totalram * si.mem_unit >> 20);
    return *total / 2;
}

static uint64_t mb(uint64_t kib) { return (kib + 1023) / 1024; }
static int fits(uint64_t kib, long more, long *avail) {
    long total, keep;
    *avail = meminfo(&total);
    keep = total / 8 < 256 ? 256 : total / 8 > 1024 ? 1024 : total / 8;          /* the desktop's */
    return *avail < 0 || (long)mb(kib) + keep + more <= *avail;
}
int kg_room(uint64_t kib) { long a; return kib <= KG_ALWAYS_KIB || fits(kib, 0, &a); }

static long mine(void) {                                     /* what this process holds already, in MB */
    SmStats s;
    sm_stats(&s);
    struct mallinfo2 m = mallinfo2();
    return (long)((s.in_use + m.uordblks + m.hblkhd) >> 20);
}

static const char *no(const char *w, uint64_t kib, long avail) {
    if (is_main()) { why = w; why_mb = mb(kib); why_free = avail; }
    return w;
}

double kg_seconds(uint64_t kib, uint64_t passes) {
    if (!kib) {
        if (!aes_rate) {
            uint8_t a[32] = { 0 }, o[32];
            double t = secs();
            kdbx_aes_kdf(a, a, 1000000, o);
            aes_rate = (secs() - t) / 1e6;
        }
        return aes_rate * (double)passes;
    }
    if (!argon_rate) {
        const uint32_t k = 32 * 1024;
        void *w = sm_alloc((size_t)k * 1024);
        uint8_t o[32], salt[16] = { 0 };
        if (!w) return 0;
        double t = secs();
        crypto_argon2(o, 32, w, (crypto_argon2_config){ CRYPTO_ARGON2_ID, k, 2, 1 }, (crypto_argon2_inputs){ (const uint8_t *)"measure", salt, 7, 16 }, crypto_argon2_no_extras);
        argon_rate = (secs() - t) / (2.0 * k) * 1.3;         /* a large area is slower for each KiB: the caches don't help */
        sm_free(w);
    }
    return argon_rate * (double)kib * (double)passes;
}

static void tell(const char *json) { if (is_main()) { tell_fn(json); told = 1; } }

#ifdef VKDBX_TEST
int kg_test_refuse, kg_test_seen;      /* n: the n-th from now, and every one after it, finds no memory */
#endif
static const char *enter(uint64_t kib, uint64_t passes) {
#ifdef VKDBX_TEST
    if (kib && !behind) kg_test_seen++;
    if (kib && kg_test_refuse && (kg_test_refuse == 1 || !--kg_test_refuse)) return no("kdf-free", kib, 0);
#endif
    const int m = is_main();
    const double start = secs();
    long avail = -1;
    if (kib > KG_ALWAYS_KIB && (long)mb(kib) + mine() + KG_SELF_MB > KG_MAX_MB) return no("kdf-memory", kib, -1);
    if (behind ? pthread_mutex_trylock(&one) : pthread_mutex_lock(&one)) return "busy";
    for (int said = 0; turn_fd >= 0 && flock(turn_fd, LOCK_EX | LOCK_NB) && (errno == EWOULDBLOCK || errno == EINTR); nap()) {
        if (behind) { pthread_mutex_unlock(&one); return "busy"; }
        double t = secs() - start;
        if (!said && t > 0.3) { said = 1; tell("{\"ev\":\"kdf\",\"wait\":true}"); }
        /* The turn is for the memory: where both go in, a small one waits no more than a second. This process answers for the
         * session's keyring too (Mail, Cloud), which gives up after four. And a process can't stop another for ever: 15 s */
        const int small = kib <= KG_ALWAYS_KIB;
        if ((small && t > 15) || (t > (small ? 1 : 15) && fits(kib, KG_MAX_MB, &avail))) break;
    }
    if (kib > KG_ALWAYS_KIB && !fits(kib, 0, &avail)) {      /* with the turn: nobody else is about to take that memory */
        if (turn_fd >= 0) flock(turn_fd, LOCK_UN);
        pthread_mutex_unlock(&one);
        if (m && told) { told = 0; tell_fn("{\"ev\":\"kdf\"}"); }
        return no("kdf-free", kib, avail);
    }
    if (m && kg_heavy(kib, passes)) {
        char j[96];
        snprintf(j, sizeof j, "{\"ev\":\"kdf\",\"mib\":%llu,\"s\":%.0f}", (unsigned long long)mb(kib), ceil(kg_seconds(kib, passes)));
        tell(j);
    } else if (m && told) tell("{\"ev\":\"kdf\"}");
    now_kib = kib;
    now_passes = passes;
    t0 = secs();
    return NULL;
}

static void leave(void) {
    double t = secs() - t0;
    if (t > 0.5) { if (now_kib) argon_rate = t / ((double)now_kib * (double)now_passes); else aes_rate = t / (double)now_passes; }
    if (turn_fd >= 0) flock(turn_fd, LOCK_UN);
    pthread_mutex_unlock(&one);
    if (is_main() && told) { told = 0; tell_fn("{\"ev\":\"kdf\"}"); }
}

static const KdfGate gate = { enter, leave };
void kg_init(int turn, int mem, void (*fn)(const char *)) {
    turn_fd = turn;
    mem_fd = mem;
    tell_fn = fn;
    main_th = pthread_self();
    kdf_gate = &gate;
}
void kg_begin(void) { why = NULL; }
const char *kg_why(void) { return why; }
void kg_numbers(uint64_t *asks, long *avail) { *asks = why_mb; *avail = why_free; }
void kg_background(void) { behind = 1; }
