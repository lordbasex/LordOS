/* modelhost.c — starts lord-model, reads its answer, kills it on time (modelhost.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "modelhost.h"
#include "modelblob.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static char bin_override[PATH_MAX];
static int timeout_ms = LORDMODEL_TIMEOUT_MS;
static int running;

void lordmodel_set_bin(const char *path) {
    if (path && strlen(path) < sizeof bin_override) snprintf(bin_override, sizeof bin_override, "%s", path);
    else bin_override[0] = 0;
}
void lordmodel_set_timeout(int ms) { timeout_ms = ms > 0 ? ms : LORDMODEL_TIMEOUT_MS; }

static int fail(char *err, size_t errlen, const char *fmt, ...) {
    if (err && errlen) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(err, errlen, fmt, ap);
        va_end(ap);
    }
    return -1;
}

static double mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

/* lord-model next to this binary: a regular file owned by root or by us, not writable by group or others */
static int bin_path(char *out, size_t n) {
    if (bin_override[0]) {
        if (strlen(bin_override) >= n) return -1;
        memcpy(out, bin_override, strlen(bin_override) + 1);
    } else {
        ssize_t l = readlink("/proc/self/exe", out, n - 32);
        if (l <= 0) return -1;
        out[l] = 0;
        char *s = strrchr(out, '/');
        if (!s) return -1;
        snprintf(s + 1, n - (size_t)(s + 1 - out), "lord-model");
    }
    struct stat st;
    return stat(out, &st) || !S_ISREG(st.st_mode) || (st.st_uid != 0 && st.st_uid != geteuid()) || (st.st_mode & 022) ? -1 : 0;
}

static void reap(LordModelJob *j, int kill_it) {
    if (j->pid > 0) {
        if (kill_it) kill(j->pid, SIGKILL);
        while (waitpid(j->pid, NULL, 0) < 0 && errno == EINTR) {}
        j->pid = 0;
    }
    if (j->live) {
        if (j->fd >= 0) close(j->fd);
        __atomic_sub_fetch(&running, 1, __ATOMIC_SEQ_CST);
        j->live = 0;
    }
    j->fd = -1;
}

void lordmodel_cancel(LordModelJob *j) {
    if (!j) return;
    reap(j, 1);
    free(j->buf);
    j->buf = NULL;
    j->n = j->cap = 0;
}

int lordmodel_start(LordModelJob *j, int fd, char *err, size_t errlen) {
    memset(j, 0, sizeof *j);
    j->fd = -1;
    if (err && errlen) err[0] = 0;
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode)) return fail(err, errlen, "lord-model: not a regular file");
    if (st.st_size < 20 || (unsigned long long)st.st_size > GLTF_FILE_MAX) return fail(err, errlen, "lord-model: %lld bytes", (long long)st.st_size);
    int acc = fcntl(fd, F_GETFL);
    if (acc < 0 || (acc & O_ACCMODE) != O_RDONLY) return fail(err, errlen, "lord-model: the model's fd must be read-only");
    if (__atomic_add_fetch(&running, 1, __ATOMIC_SEQ_CST) > LORDMODEL_JOBS_MAX) {
        __atomic_sub_fetch(&running, 1, __ATOMIC_SEQ_CST);
        return fail(err, errlen, "lord-model: %d already running", LORDMODEL_JOBS_MAX);
    }
    j->live = 1;                        /* counted in running until reap */
    char bin[PATH_MAX];
    if (bin_path(bin, sizeof bin)) { reap(j, 0); return fail(err, errlen, "lord-model: no helper"); }
    int out[2];
    if (pipe2(out, O_CLOEXEC)) { reap(j, 0); return fail(err, errlen, "lord-model: pipe"); }
    pid_t pid = fork();
    if (pid < 0) { close(out[0]); close(out[1]); reap(j, 0); return fail(err, errlen, "lord-model: fork"); }
    if (!pid) {
        /* fds 1 (the answer), 2 (/dev/null), 3 (the model); nothing else */
        int b = fcntl(out[1], F_DUPFD, 10), m = fcntl(fd, F_DUPFD, 10), null = open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (b < 0 || m < 0 || null < 0 || dup2(null, 0) != 0 || dup2(b, 1) != 1 || dup2(null, 2) != 2 || dup2(m, 3) != 3) _exit(127);
        lseek(3, 0, SEEK_SET);
        syscall(SYS_close_range, 4, ~0u, 0);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        for (int s = 1; s < NSIG; s++) signal(s, SIG_DFL);
        char *const args[] = { "lord-model", NULL }, *const envp[] = { NULL };
        execve(bin, args, envp);
        _exit(127);
    }
    close(out[1]);
    fcntl(out[0], F_SETFL, O_NONBLOCK);
    j->pid = pid;
    j->fd = out[0];
    j->deadline = mono_ms() + timeout_ms;
    return 0;
}

int lordmodel_start_mem(LordModelJob *j, const uint8_t *glb, size_t len, char *err, size_t errlen) {
    memset(j, 0, sizeof *j);
    j->fd = -1;
    if (!glb || len < 20 || len > GLTF_FILE_MAX) return fail(err, errlen, "lord-model: %zu bytes", len);
    int fd = memfd_create("lordos-model", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return fail(err, errlen, "lord-model: memfd");
    size_t o = 0;
    while (o < len) {
        ssize_t w = write(fd, glb + o, len - o);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) { close(fd); return fail(err, errlen, "lord-model: memfd write"); }
        o += (size_t)w;
    }
    if (fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL)) { close(fd); return fail(err, errlen, "lord-model: seal"); }
    /* a read-only descriptor of it for the helper */
    char p[64];
    snprintf(p, sizeof p, "/proc/self/fd/%d", fd);
    int ro = open(p, O_RDONLY | O_CLOEXEC);
    close(fd);
    if (ro < 0) return fail(err, errlen, "lord-model: memfd reopen");
    int rc = lordmodel_start(j, ro, err, errlen);
    close(ro);
    return rc;
}

/* reads everything the pipe has now: 1 open, 0 EOF, -1 too much or an error */
static int drain(LordModelJob *j) {
    for (;;) {
        if (j->n == j->cap) {
            if (j->cap >= MODELBLOB_MAX) { j->over = 1; return -1; }
            size_t c = j->cap ? j->cap * 2 : 65536;
            if (c > MODELBLOB_MAX) c = MODELBLOB_MAX;
            uint8_t *nb = realloc(j->buf, c);
            if (!nb) return -1;
            j->buf = nb; j->cap = c;
        }
        ssize_t r = read(j->fd, j->buf + j->n, j->cap - j->n);
        if (r > 0) { j->n += (size_t)r; continue; }
        if (r == 0) return 0;
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) return 1;
        return -1;
    }
}

int lordmodel_poll(LordModelJob *j, GltfModel *out, char *err, size_t errlen) {
    memset(out, 0, sizeof *out);
    if (err && errlen) err[0] = 0;
    if (!j->live) return fail(err, errlen, "lord-model: no job");
    int d = drain(j);
    if (d == 1 && mono_ms() < j->deadline) return 1;
    int timed_out = d == 1;
    int status = 0;
    if (d == 0 && j->pid > 0) {
        /* EOF: the helper closed its end (it exited, or is about to); give it the rest of its time to exit */
        while (j->pid > 0) {
            pid_t w = waitpid(j->pid, &status, WNOHANG);
            if (w == j->pid) { j->pid = 0; break; }
            if (w < 0 && errno != EINTR) { j->pid = 0; status = 127 << 8; break; }
            if (mono_ms() >= j->deadline) { timed_out = 1; break; }
            struct timespec ts = { 0, 2000000 };
            nanosleep(&ts, NULL);
        }
    }
    reap(j, 1);
    int rc;
    if (timed_out) rc = fail(err, errlen, "lord-model: killed after %d ms", timeout_ms);
    else if (j->over) rc = fail(err, errlen, "lord-model: an answer larger than %u bytes", MODELBLOB_MAX);
    else if (d < 0) rc = fail(err, errlen, "lord-model: reading its answer failed");
    else if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)   /* whatever it wrote is not used */
        rc = fail(err, errlen, "lord-model: %s %d", WIFEXITED(status) ? "exited" : "killed by signal", WIFEXITED(status) ? WEXITSTATUS(status) : WTERMSIG(status));
    else rc = modelblob_decode(j->buf, j->n, out, err, errlen);
    if (rc) gltf_free(out);
    free(j->buf);
    j->buf = NULL;
    j->n = j->cap = 0;
    return rc;
}

static int wait_job(LordModelJob *j, GltfModel *out, char *err, size_t errlen) {
    for (;;) {
        int r = lordmodel_poll(j, out, err, errlen);
        if (r != 1) return r;
        double left = j->deadline - mono_ms();
        struct pollfd p = { j->fd, POLLIN, 0 };
        poll(&p, 1, left > 0 ? (int)left + 1 : 0);
    }
}

int lordmodel_parse(const uint8_t *glb, size_t len, GltfModel *out, char *err, size_t errlen) {
    LordModelJob j;
    memset(out, 0, sizeof *out);
    if (lordmodel_start_mem(&j, glb, len, err, errlen)) return -1;
    return wait_job(&j, out, err, errlen);
}

int lordmodel_parse_fd(int fd, GltfModel *out, char *err, size_t errlen) {
    LordModelJob j;
    memset(out, 0, sizeof *out);
    if (lordmodel_start(&j, fd, err, errlen)) return -1;
    return wait_job(&j, out, err, errlen);
}
