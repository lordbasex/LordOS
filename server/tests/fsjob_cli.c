/* fsjob_cli.c — one lord.fs copy or move job (src/fsops.c) from a shell, for tests/filecopy_loop.sh: a test tool, never
 * installed.
 *   fsjob-cli ROOT copy|move SRC DST [cancel=MS] [quiet]
 * ROOT is taken as the home folder (SRC and DST must be inside it). Prints a line a second with what the job says and
 * the kernel's dirty and writeback bytes, then:
 *   end done|failed SECONDS bytes=B total=T files=F first=MS cancel=MS maxdirty=KB error=LINE
 * cancel= is how long the job took to end after the cancel; maxdirty the most Dirty + Writeback seen. */
#include "../src/fsops.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static long dirty_kb(void) {
    FILE *f = fopen("/proc/meminfo", "re");
    char l[128];
    long sum = 0, v;
    while (f && fgets(l, sizeof l, f)) if (sscanf(l, "Dirty: %ld", &v) == 1 || sscanf(l, "Writeback: %ld", &v) == 1) sum += v;
    if (f) fclose(f);
    return sum;
}

int main(int argc, char **argv) {
    char root[PATH_MAX], err[1200] = "";
    if (argc < 5 || !realpath(argv[1], root)) { fprintf(stderr, "usage: fsjob-cli ROOT copy|move SRC DST [cancel=MS] [quiet]\n"); return 2; }
    double cancel_at = -1, cancelled = -1;
    int quiet = 0;
    for (int i = 5; i < argc; i++) {
        if (!strncmp(argv[i], "cancel=", 7)) cancel_at = atof(argv[i] + 7) / 1e3;
        else if (!strcmp(argv[i], "quiet")) quiet = 1;
    }
    fsops_init(root, "nobody-here");
    double t0 = now(), tell = 1;
    long most = 0;
    int id = fsjob_start(argv[3], argv[4], !strcmp(argv[2], "move"), err, sizeof err);
    if (id < 0) { printf("refused %s\n", err); return 1; }
    for (;;) {
        const FsJob *j = NULL;
        for (int i = 0; i < FSJOB_MAX; i++) { const FsJob *k = fsjob_get(i); if (k && k->id == id) j = k; }
        if (!j) return 3;
        double t = now() - t0;
        long d = dirty_kb();
        if (d > most) most = d;
        if (__atomic_load_n(&j->done, __ATOMIC_ACQUIRE)) {
            printf("end %s %.2f bytes=%llu total=%llu files=%llu cancel=%.0f maxdirty=%ld error=%s\n", j->failed ? "failed" : "done", t,
                   (unsigned long long)j->bytes, (unsigned long long)j->total, (unsigned long long)j->files, cancelled < 0 ? -1 : (t - cancelled) * 1e3, most, j->error);
            return j->failed;
        }
        if (cancel_at >= 0 && cancelled < 0 && t >= cancel_at) { fsjob_cancel(id); cancelled = t; if (!quiet) printf("%6.2f cancel\n", t); }
        if (!quiet && t >= tell) { printf("%6.2f bytes=%llu total=%llu dirty=%ld KB\n", t, (unsigned long long)j->bytes, (unsigned long long)j->total, d); fflush(stdout); tell += 1; }
        struct timespec ts = { 0, 5000000 };
        nanosleep(&ts, NULL);
    }
}
