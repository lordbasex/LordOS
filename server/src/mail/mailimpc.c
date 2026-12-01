/* mailimpc.c — lord-server's side of Mail's import (mailimpc.h). The helper gets the person's file read-only and an
 * empty memfd; its answer line is read strictly (mi_answer_parse) and the memfd is sealed before lord-maild sees it. */
#include "mailimpc.h"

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

#define DEADLINE_MS 120000

static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

int mailimp_helper_path(char *out, size_t cap) {
    char self[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n <= 0) return -1;
    self[n] = 0;
    char *slash = strrchr(self, '/');
    if (!slash) return -1;
    *slash = 0;
    if ((size_t)snprintf(out, cap, "%s/lord-mailimport", self) >= cap) return -1;
    struct stat st;
    if (stat(out, &st) || !S_ISREG(st.st_mode) || !(st.st_mode & S_IXUSR)) return -1;
    if ((st.st_uid != 0 && st.st_uid != getuid()) || (st.st_mode & 022)) return -1;
    return 0;
}

int mailimp_run(const char *helper, int fmt, uint64_t cursor, uint64_t max, int file_fd, MiResult *ans, int *frames_fd) {
    memset(ans, 0, sizeof *ans);
    snprintf(ans->error, sizeof ans->error, "helper");
    *frames_fd = -1;
    char req[MI_LINE_MAX + 2];
    struct stat st;
    if (mi_request_line(fmt, cursor, max, req, sizeof req) || file_fd < 0 || fstat(file_fd, &st) || !S_ISREG(st.st_mode)) {
        snprintf(ans->error, sizeof ans->error, "request");
        return -1;
    }
    /* never reopened (a reopen could read what the sender couldn't): an ordinary read descriptor, duplicated; the
     * helper maps it, so the shared offset doesn't matter */
    int fl = fcntl(file_fd, F_GETFL);
    if (fl < 0 || (fl & O_PATH) || (fl & O_ACCMODE) == O_WRONLY) { snprintf(ans->error, sizeof ans->error, "request"); return -1; }
    int ro = fcntl(file_fd, F_DUPFD_CLOEXEC, 3);
    if (ro < 0) return -1;
    int out = memfd_create("lord-mailimport-out", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    int inp[2] = { -1, -1 }, outp[2] = { -1, -1 }, rc = -1;
    pid_t pid = 0;
    if (out < 0 || pipe2(inp, O_CLOEXEC) || pipe2(outp, O_CLOEXEC)) goto done;
    {
        int src[4] = { inp[0], outp[1], ro, out }, hi[4], bad = 0;
        for (int i = 0; i < 4; i++) { hi[i] = fcntl(src[i], F_DUPFD_CLOEXEC, 16); if (hi[i] < 0) bad = 1; }
        if (bad) { for (int i = 0; i < 4; i++) if (hi[i] >= 0) close(hi[i]); goto done; }
        posix_spawn_file_actions_t fa;
        posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_adddup2(&fa, hi[0], 0);
        posix_spawn_file_actions_adddup2(&fa, hi[1], 1);
        posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
        posix_spawn_file_actions_adddup2(&fa, hi[2], 3);
        posix_spawn_file_actions_adddup2(&fa, hi[3], 4);
        posix_spawnattr_t at;
        posix_spawnattr_init(&at);
        sigset_t none, all;
        sigemptyset(&none);
        sigfillset(&all);
        posix_spawnattr_setsigmask(&at, &none);
        posix_spawnattr_setsigdefault(&at, &all);
        posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
        char *argv[] = { "lord-mailimport", NULL }, *envp[] = { NULL };
        int e = posix_spawn(&pid, helper, &fa, &at, argv, envp);
        posix_spawn_file_actions_destroy(&fa);
        posix_spawnattr_destroy(&at);
        for (int i = 0; i < 4; i++) close(hi[i]);
        close(inp[0]); inp[0] = -1;
        close(outp[1]); outp[1] = -1;
        if (e) { pid = 0; goto done; }
    }
    {
        if (write(inp[1], req, strlen(req)) != (ssize_t)strlen(req)) goto done;
        close(inp[1]); inp[1] = -1;
        char line[MI_LINE_MAX + 2];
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
        MiResult a;
        if (mi_answer_parse(line, n, &a)) { snprintf(ans->error, sizeof ans->error, "answer"); goto done; }
        *ans = a;
        rc = a.error[0] ? -1 : 0;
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
    close(ro);
    if (rc == 0 && out >= 0) {
        struct stat os;
        if (!fstat(out, &os) && os.st_size > 0 && (uint64_t)os.st_size <= (uint64_t)MI_CHUNK_MAX + MI_MSG_MAX + 4096 &&
            !fcntl(out, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL) && lseek(out, 0, SEEK_SET) == 0) {
            *frames_fd = out;
            out = -1;
        }
    }
    if (out >= 0) close(out);
    return rc;
}
