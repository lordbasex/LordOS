/* kdfgate_test.c — the gate of lord-vault's key derivations (src/vault/kdfgate.c): what is refused, with which numbers, who
 * waits for whom and what is said meanwhile. The computer is made up: a file like /proc/meminfo with the numbers of each case. */
#include "vault/kdfgate.h"
#include "vault/smem.h"
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails, total;
#define ok(c, w) do { total++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, w); } } while (0)
static char said[1024];
static void tell(const char *j) { strncat(said, j, sizeof said - strlen(said) - 1); }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static int mem;
static void computer(long total_mb, long free_mb) {
    char b[200];
    int n = snprintf(b, sizeof b, "MemTotal:       %ld kB\nMemFree:          %ld kB\nMemAvailable:   %ld kB\nBuffers: 1 kB\n", total_mb * 1024, 9L, free_mb * 1024);
    if (ftruncate(mem, 0) || pwrite(mem, b, (size_t)n, 0) != n) abort();
}
static const char *try_(uint64_t mib, uint64_t passes) { said[0] = 0; kg_begin(); const char *r = kdf_enter(mib * 1024, passes); if (!r) kdf_leave(); return r; }
static int is(const char *a, const char *b) { return a && b ? !strcmp(a, b) : a == b; }
static int turn_file(void) { return memfd_create("turn", 0); }
static int turn_of(int f) { char p[40]; snprintf(p, sizeof p, "/proc/self/fd/%d", f); return open(p, O_RDONLY); }
static const char *bg_said;
static void *bg(void *a) { (void)a; kg_background(); bg_said = kdf_enter(64, 1); if (!bg_said) kdf_leave(); return NULL; }

int main(void) {
    uint64_t asks;
    long avail;
    ok(!kdf_enter(1u << 30, 1), "with no gate, nothing is refused");
    kdf_leave();
    mem = memfd_create("meminfo", 0);
    int f = turn_file();
    kg_init(turn_of(f), mem, tell);

    /* 2 GB: a computer of these with 900 MB available */
    computer(1950, 900);
    ok(is(try_(1024, 2), "kdf-free") && is(kg_why(), "kdf-free"), "1 GiB doesn't go in 2 GB");
    kg_numbers(&asks, &avail);
    ok(asks == 1024 && avail == 900, "how much it asks for, and how much there is");
    ok(!said[0], "nothing is said of a work that doesn't start");
    ok(!try_(640, 2) && !kg_why(), "what leaves 256 MB for the desktop goes in");
    ok(is(try_(645, 2), "kdf-free"), "and 5 MB more doesn't");
    ok(!kg_room(1024 * 1024) && kg_room(600 * 1024), "asked without entering, the same");
    computer(1950, 20);
    ok(!try_(128, 3), "up to 128 MB it is always tried, whatever is free");
    ok(is(try_(129, 3), "kdf-free"), "over that it isn't");
    computer(3900, 2000);
    ok(!try_(1024, 2), "4 GB with 2 free: it goes in");
    computer(3900, 1500);
    ok(is(try_(1024, 2), "kdf-free"), "an eighth of 4 GB stays for the desktop");
    computer(32000, 2047);
    ok(is(try_(1024, 2), "kdf-free"), "of 32 GB, never more than 1 GB");
    computer(32000, 2049);
    ok(!try_(1024, 2), "so this goes in");

    /* the ceiling */
    computer(64000, 60000);
    ok(!try_(1400, 1), "1400 MiB, under it");
    ok(is(try_(1441, 1), "kdf-memory"), "over it, however much is free");
    kg_numbers(&asks, &avail);
    ok(asks == 1441 && avail == -1, "the free memory isn't the reason");
    ok(is(try_(1ull << 40, 1), "kdf-memory"), "a number that can't be");
    void *held = sm_alloc(300u << 20);
    ok(held && is(try_(1200, 1), "kdf-memory"), "what it holds already counts");
    sm_free(held);
    ok(!try_(1200, 1), "and once it is let go, it doesn't");

    /* without /proc/meminfo: half of what the computer has */
    int none = dup(mem);
    if (ftruncate(mem, 0)) abort();
    ok(!try_(128, 1), "nobody says how much is free: the usual files open");
    close(none);

    /* what is said before a long one */
    computer(64000, 60000);
    try_(1024, 2);
    ok(strstr(said, "\"mib\":1024") && strstr(said, "\"s\":") && strstr(said, "{\"ev\":\"kdf\"}"), "a heavy one says how much and how long, and that it ended");
    try_(64, 10);
    ok(!said[0], "one of the usual ones says nothing");
    ok(kg_heavy(300 * 1024, 1) && kg_heavy(64 * 1024, 65) && !kg_heavy(64 * 1024, 40) && !kg_heavy(256 * 1024, 12) && kg_heavy(0, 700000000) && !kg_heavy(0, 60000000), "which are heavy");
    double s1 = kg_seconds(64 * 1024, 10), s2 = kg_seconds(64 * 1024, 20);
    ok(s1 > 0 && s2 > s1 * 1.9 && s2 < s1 * 2.1, "twice the work, twice the time");

    /* one at a time inside the process: a save's key made ahead doesn't wait, and doesn't make anybody wait */
    pthread_t t;
    kg_begin();
    kdf_enter(64, 1);
    pthread_create(&t, NULL, bg, NULL);
    pthread_join(t, NULL);
    ok(is(bg_said, "busy") && !kg_why(), "the work nobody awaits gives way");
    kdf_leave();
    pthread_create(&t, NULL, bg, NULL);
    pthread_join(t, NULL);
    ok(!bg_said, "and with the gate free it goes on");

    /* another process has the turn */
    for (int k = 0; k < 3; k++) {
        const int big = k == 1, room = k == 2;
        computer(8000, room ? 5000 : 2000);                  /* a big one goes in, two don't; or a small one and the largest */
        int up[2];
        if (pipe(up)) abort();
        fflush(stdout);
        pid_t p = fork();
        if (!p) { int o = turn_of(f); flock(o, LOCK_EX); if (write(up[1], "x", 1) < 0) {} usleep(big ? 18500000 : 30000000); _exit(0); }
        char x;
        if (read(up[0], &x, 1) != 1) abort();
        close(up[0]); close(up[1]);
        double t0 = now();
        const char *r = try_(big ? 900 : 64, 1);
        t0 = now() - t0;
        ok(!r, "it waits, and it is done");
        ok(strstr(said, "\"wait\":true") && strlen(said) > 30 && !strcmp(said + strlen(said) - 12, "{\"ev\":\"kdf\"}"), "it is said that it waits, and when it doesn't any more");
        if (big) ok(t0 > 18, "a big one waits as long as it takes: two wouldn't go in");
        else if (room) ok(t0 > 0.9 && t0 < 3, "where both go in, a small one goes on after a second");
        else ok(t0 > 14.5 && t0 < 17, "a small one goes on after 15 s: nobody can stop the others for ever");
        kill(p, SIGKILL);                                    /* the child of this test */
        waitpid(p, NULL, 0);
    }
    /* with the turn free it isn't said that it waits */
    try_(64, 1);
    ok(!said[0], "nothing to wait for, nothing said");
    printf("kdfgate-test: %d/%d\n", total - fails, total);
    return fails != 0;
}
