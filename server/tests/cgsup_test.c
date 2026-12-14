/* cgsup_test.c — lord-sessiond's cgroup placement child and the shared state (src/remote/cgsup.c).
 *
 * QA 2026-12-14, B-1: from 0.8.10-beta to 0.8.10.1 lord-sessiond forked that child before it mapped rd_shared, so the
 * child's copy of the pointer was NULL and its first OOM-score sweep died in pthread_mutex_lock(NULL) ("segfault at
 * 10 ... in libc.so.6" in the kernel log at every start of the service). Checked here:
 *   - without the shared state sd_cgroup_keep() answers -1 (no sweep) instead of locking through a NULL pointer;
 *   - sd_cgroup_start() forks nothing before the shared state exists;
 *   - lord-sessiond's main() starts the child after the mapping and after the live sessions are listed (from the source);
 *   - with it, the kept pids are the sessions' and the login screen's lord-server, never pid 0 or 1.
 * rd_lock here is lord-sessiond's own (sessiond.c), so the NULL case is the real crash when the check is missing.
 *   make -C server build/cgsup-test */
#include "../src/remote/sessiond.h"

#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

/* ---- what cgsup.c takes from sessiond.c ---- */
RdShared *rd_shared;
RdConfig rd_conf;
double rd_now(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return (double)t.tv_sec + t.tv_nsec / 1e9; }
void rd_lock(void) {
    if (pthread_mutex_lock(&rd_shared->lock) == EOWNERDEAD) pthread_mutex_consistent(&rd_shared->lock);
}
void rd_unlock(void) { pthread_mutex_unlock(&rd_shared->lock); }
static char last_log[256];
void sd_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(last_log, sizeof last_log, fmt, ap);
    va_end(ap);
}

/* sd_cgroup_keep() in a child of its own: how it ended (the exit code is its answer + 1; a signal is negative) */
static int keep_in_child(void) {
    fflush(NULL);
    pid_t c = fork();
    if (c == 0) {
        pid_t keep[SD_MAX_SESSIONS + 1];
        _exit(sd_cgroup_keep(keep) + 1);
    }
    int st = 0;
    if (c < 0 || waitpid(c, &st, 0) != c) return -1000;
    return WIFSIGNALED(st) ? -WTERMSIG(st) : WEXITSTATUS(st);
}

int main(void) {
    /* 1. no shared state (the child forked before the mmap): no lock through NULL, and nothing to sweep */
    rd_shared = NULL;
    int r = keep_in_child();
    CHECK(r != -SIGSEGV, "sd_cgroup_keep() without rd_shared died with SIGSEGV (B-1)");
    CHECK(r == 0, "sd_cgroup_keep() without rd_shared: expected -1, got %d", r - 1);

    /* 2. and the child is not even started then (not as root: a missing check would start the real service) */
    if (geteuid() != 0) {
        last_log[0] = 0;
        sd_cgroup_start();
        errno = 0;
        pid_t w = waitpid(-1, NULL, 0);
        CHECK(w == -1 && errno == ECHILD, "sd_cgroup_start() forked a child (pid %d) before rd_shared existed", (int)w);
        CHECK(strstr(last_log, "shared state") != NULL, "sd_cgroup_start() without rd_shared said nothing: \"%s\"", last_log);
        sd_cgroup_tick();                        /* the start is tried again later, and refused again while there is none */
        errno = 0;
        w = waitpid(-1, NULL, 0);
        CHECK(w == -1 && errno == ECHILD, "sd_cgroup_tick() started the service without rd_shared");
    }

    /* 2b. lord-sessiond's main() starts the child only after it mapped the shared state and listed the sessions that
     * stayed alive (the order that was wrong); read from the source, run from server/ */
    {
        static char src[400000];
        FILE *f = fopen("src/remote/sessiond.c", "r");
        size_t len = f ? fread(src, 1, sizeof src - 1, f) : 0;
        if (f) fclose(f);
        src[len] = 0;
        const char *map = strstr(src, "rd_shared = mmap("), *init = strstr(src, "pthread_mutex_init(&rd_shared->lock");
        const char *adopt = strstr(src, "session is still open"), *start = strstr(src, "sd_cgroup_start();");
        CHECK(len > 0 && len < sizeof src - 1, "src/remote/sessiond.c not read (run from server/)");
        CHECK(map && init && adopt && start, "sessiond.c: the marks of the start order were not found");
        if (map && init && adopt && start) {
            CHECK(start > map && start > init, "main() starts the cgroup child before rd_shared is mapped and its lock made (B-1)");
            CHECK(start > adopt, "main() starts the cgroup child before the sessions that stayed alive are listed");
            CHECK(!strstr(start + 1, "sd_cgroup_start();"), "main() starts the cgroup child twice");
        }
    }

    /* 3. with the shared state, as lord-sessiond makes it */
    rd_shared = mmap(NULL, sizeof *rd_shared, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (rd_shared == MAP_FAILED) { perror("mmap"); return 1; }
    memset(rd_shared, 0, sizeof *rd_shared);
    pthread_mutexattr_t ma;
    pthread_mutexattr_init(&ma);
    pthread_mutexattr_setpshared(&ma, PTHREAD_PROCESS_SHARED);
    pthread_mutexattr_setrobust(&ma, PTHREAD_MUTEX_ROBUST);
    pthread_mutex_init(&rd_shared->lock, &ma);

    pid_t keep[SD_MAX_SESSIONS + 1];
    CHECK(sd_cgroup_keep(keep) == 0, "an empty table keeps nobody");
    CHECK(keep_in_child() == 1, "a forked child reads the same (shared) table");
    rd_shared->sessions[0].pid = 4242;
    rd_shared->sessions[1].pid = 1;              /* never init */
    rd_shared->sessions[2].pid = -5;
    rd_shared->sessions[SD_MAX_SESSIONS - 1].pid = 4343;
    rd_shared->greeter_pid = 77;
    int n = sd_cgroup_keep(keep);
    CHECK(n == 3 && keep[0] == 4242 && keep[1] == 4343 && keep[2] == 77, "kept %d: %d %d %d", n, (int)keep[0], (int)keep[1], (int)keep[2]);
    CHECK(keep_in_child() == 4, "the child sees the pids written after it could have been forked");
    rd_shared->greeter_pid = 1;
    CHECK(sd_cgroup_keep(keep) == 2, "greeter pid 1 is nobody");
    for (int i = 0; i < SD_MAX_SESSIONS; i++) rd_shared->sessions[i].pid = 5000 + i;
    rd_shared->greeter_pid = 9000;
    n = sd_cgroup_keep(keep);
    CHECK(n == SD_MAX_SESSIONS + 1 && keep[SD_MAX_SESSIONS] == 9000, "a full table fits keep[]: %d", n);
    /* the lock was released each time */
    CHECK(pthread_mutex_trylock(&rd_shared->lock) == 0, "sd_cgroup_keep() left the shared lock held");
    pthread_mutex_unlock(&rd_shared->lock);

    printf("cgsup-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
