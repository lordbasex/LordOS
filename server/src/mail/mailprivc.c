/* mailprivc.c — lord-server's side of lord-mailpriv (mailprivc.h): starts it for one job with the descriptors it was
 * given (the key and the passphrase come from lord-vault through pipes that lord-server hands on without reading),
 * waits with a deadline, reads its one answer line strictly (mailpriv_answer_parse) and returns its outputs as sealed
 * memfds. The helper is killed and reaped after its answer: one job per run. */
#include "mailprivc.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define DEADLINE_MS 40000

static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

int mailpriv_helper_path(char *out, size_t cap) {
    char self[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n <= 0) return -1;
    self[n] = 0;
    char *slash = strrchr(self, '/');
    if (!slash) return -1;
    *slash = 0;
    if ((size_t)snprintf(out, cap, "%s/lord-mailpriv", self) >= cap) return -1;
    struct stat st;
    if (stat(out, &st) || !S_ISREG(st.st_mode) || !(st.st_mode & S_IXUSR)) return -1;
    if ((st.st_uid != 0 && st.st_uid != getuid()) || (st.st_mode & 022)) return -1;
    return 0;
}

static int empty_fd(void) {
    int fd = memfd_create("lord-mailpriv-empty", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd >= 0) fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
    return fd;
}

/* a memfd or file we hand on: from the start */
static int from_start(int fd) {
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st)) return -1;
    if (S_ISREG(st.st_mode)) lseek(fd, 0, SEEK_SET);
    return 0;
}

static int sealed_out(int fd, size_t max) {
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || st.st_size < 0 || (size_t)st.st_size > max || lseek(fd, 0, SEEK_SET) != 0 ||
        fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL)) return -1;
    return 0;
}

int mailpriv_run(const char *helper, int job, int64_t now, const MailPrivFds *fds, MailPrivAnswer *ans, int *out1, int *out2) {
    memset(ans, 0, sizeof *ans);
    ans->type = MPA_ERROR;
    snprintf(ans->reason, sizeof ans->reason, "helper");
    if (out1) *out1 = -1;
    if (out2) *out2 = -1;
    if (!mailpriv_job_name(job)) return -1;
    int given[5] = { fds->key, fds->in, fds->pass, fds->keys, fds->args }, own[5] = { -1, -1, -1, -1, -1 }, use[5];
    for (int i = 0; i < 5; i++) {
        if (given[i] >= 0 && !from_start(given[i])) use[i] = given[i];
        else use[i] = own[i] = empty_fd();
    }
    int o1 = memfd_create("lord-mailpriv-out", MFD_CLOEXEC | MFD_ALLOW_SEALING), o2 = memfd_create("lord-mailpriv-pub", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    int inp[2] = { -1, -1 }, outp[2] = { -1, -1 };
    int rc = -1;
    pid_t pid = 0;
    int bad = o1 < 0 || o2 < 0 || pipe2(inp, O_CLOEXEC) || pipe2(outp, O_CLOEXEC);
    for (int i = 0; i < 5; i++) if (use[i] < 0) bad = 1;
    if (bad) goto done;
    {
        /* every source above the targets first: a dup2 onto 3..9 must never overwrite a source still to be moved */
        int src[9] = { inp[0], outp[1], use[0], use[1], o1, use[2], use[3], use[4], o2 }, dst[9] = { 0, 1, 3, 4, 5, 6, 7, 8, 9 }, hi[9];
        int b = 0;
        for (int i = 0; i < 9; i++) { hi[i] = fcntl(src[i], F_DUPFD_CLOEXEC, 16); if (hi[i] < 0) b = 1; }
        if (b) { for (int i = 0; i < 9; i++) if (hi[i] >= 0) close(hi[i]); goto done; }
        posix_spawn_file_actions_t fa;
        posix_spawn_file_actions_init(&fa);
        for (int i = 0; i < 9; i++) posix_spawn_file_actions_adddup2(&fa, hi[i], dst[i]);
        posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
        posix_spawnattr_t at;
        posix_spawnattr_init(&at);
        sigset_t none, all;
        sigemptyset(&none);
        sigfillset(&all);
        posix_spawnattr_setsigmask(&at, &none);
        posix_spawnattr_setsigdefault(&at, &all);
        posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
        char *argv[] = { "lord-mailpriv", NULL }, *envp[] = { NULL };
        int e = posix_spawn(&pid, helper, &fa, &at, argv, envp);
        posix_spawn_file_actions_destroy(&fa);
        posix_spawnattr_destroy(&at);
        for (int i = 0; i < 9; i++) close(hi[i]);
        close(inp[0]); inp[0] = -1;
        close(outp[1]); outp[1] = -1;
        if (e) { pid = 0; goto done; }
    }
    {
        char req[96];
        mailpriv_request_line(job, now, req, sizeof req);
        if (write(inp[1], req, strlen(req)) != (ssize_t)strlen(req)) goto done;
        close(inp[1]); inp[1] = -1;
        char line[MAILPRIV_LINE_MAX + 2];
        size_t n = 0;
        long until = now_ms() + DEADLINE_MS;
        for (;;) {
            long left = until - now_ms();
            if (left <= 0) break;
            struct pollfd p = { outp[0], POLLIN, 0 };
            int pr = poll(&p, 1, (int)left);
            if (pr < 0 && errno == EINTR) continue;
            if (pr <= 0) break;
            ssize_t r = read(outp[0], line + n, sizeof line - 1 - n);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) break;
            n += (size_t)r;
            if (n >= sizeof line - 1 || memchr(line, '\n', n)) break;
        }
        line[n] = 0;
        MailPrivAnswer a;
        if (mailpriv_answer_parse(line, n, &a)) { snprintf(ans->reason, sizeof ans->reason, "answer"); goto done; }
        *ans = a;
        rc = 0;
    }
done:
    if (pid > 0) {
        kill(pid, SIGKILL);
        while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) { }
    }
    if (inp[0] >= 0) close(inp[0]);
    if (inp[1] >= 0) close(inp[1]);
    if (outp[0] >= 0) close(outp[0]);
    if (outp[1] >= 0) close(outp[1]);
    for (int i = 0; i < 5; i++) if (own[i] >= 0) close(own[i]);
    if (rc == 0 && ans->type != MPA_ERROR) {
        if (out1 && !sealed_out(o1, MAILPRIV_OUT_MAX)) { *out1 = o1; o1 = -1; }
        if (out2 && !sealed_out(o2, MAILPRIV_OUT_MAX)) { *out2 = o2; o2 = -1; }
    }
    if (o1 >= 0) close(o1);
    if (o2 >= 0) close(o2);
    return rc;
}
