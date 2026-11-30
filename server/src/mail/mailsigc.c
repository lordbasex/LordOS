/* mailsigc.c — lord-server's side of Mail's signature checks (mailsigc.h, docs/MAIL.md "Signatures"): starts
 * lord-mailsig for one check with the descriptors lord-maild sent (MR_SIGCHECK), the system's CA bundle and an empty
 * memfd for an opaque message's content, waits for it with a deadline, and reads its one answer line strictly
 * (mailsig_answer_parse) before anything of it goes back to lord-maild (MQ_SIGRES). */
#include "mailsigc.h"
#include "mailsigp.h"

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

#define DEADLINE_MS 20000

static const char *const CA_BUNDLES[] = { "/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt", NULL };

static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

int mailsig_helper_path(char *out, size_t cap) {
    char self[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n <= 0) return -1;
    self[n] = 0;
    char *slash = strrchr(self, '/');
    if (!slash) return -1;
    *slash = 0;
    if ((size_t)snprintf(out, cap, "%s/lord-mailsig", self) >= cap) return -1;
    struct stat st;
    if (stat(out, &st) || !S_ISREG(st.st_mode) || !(st.st_mode & S_IXUSR)) return -1;
    if ((st.st_uid != 0 && st.st_uid != getuid()) || (st.st_mode & 022)) return -1;
    return 0;
}

static int empty_memfd(void) {
    int fd = memfd_create("lord-mailsig-empty", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd >= 0) fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
    return fd;
}

/* a foreign memfd we may read from the start: sealed against shrinking, at most max bytes */
static int usable(int fd, size_t max) {
    if (fd < 0) return 0;
    int seals = fcntl(fd, F_GET_SEALS);
    struct stat st;
    if (seals < 0 || !(seals & F_SEAL_SHRINK) || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 0 || (size_t)st.st_size > max) return 0;
    return lseek(fd, 0, SEEK_SET) == 0;
}

int mailsig_run(const char *helper, int kind, int mode, int64_t now, const char *from, int data_fd, int sig_fd, int keys_fd,
                MailSigAnswer *ans, int *content_fd) {
    return mailsig_run_ca(helper, kind, mode, now, from, data_fd, sig_fd, keys_fd, -1, ans, content_fd);
}

int mailsig_run_ca(const char *helper, int kind, int mode, int64_t now, const char *from, int data_fd, int sig_fd, int keys_fd, int ca_fd,
                   MailSigAnswer *ans, int *content_fd) {
    memset(ans, 0, sizeof *ans);
    ans->status = MAILSIG_ERROR;
    snprintf(ans->reason, sizeof ans->reason, "helper");
    if (content_fd) *content_fd = -1;
    if ((kind != MAILSIG_PGP && kind != MAILSIG_SMIME) || mode < MAILSIG_DETACHED || mode > MAILSIG_OPAQUE) return -1;
    if (!usable(data_fd, MAILSIG_DATA_MAX)) { snprintf(ans->reason, sizeof ans->reason, "too-large"); return -1; }
    int own_sig = -1, own_keys = -1, ca = -1, out = -1;
    if (mode == MAILSIG_DETACHED) { if (!usable(sig_fd, MAILSIG_SIG_MAX)) { snprintf(ans->reason, sizeof ans->reason, "too-large"); return -1; } }
    else sig_fd = own_sig = empty_memfd();
    if (kind == MAILSIG_PGP) { if (keys_fd >= 0 && !usable(keys_fd, MAILSIG_KEYS_MAX)) keys_fd = -1; if (keys_fd < 0) keys_fd = own_keys = empty_memfd(); }
    else keys_fd = own_keys = empty_memfd();
    if (kind == MAILSIG_SMIME && ca_fd >= 0) ca = fcntl(ca_fd, F_DUPFD_CLOEXEC, 10);
    else if (kind == MAILSIG_SMIME) for (int i = 0; CA_BUNDLES[i] && ca < 0; i++) ca = open(CA_BUNDLES[i], O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (ca < 0) ca = empty_memfd();
    out = memfd_create("lord-mailsig-out", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    int inp[2] = { -1, -1 }, outp[2] = { -1, -1 };
    int rc = -1;
    pid_t pid = 0;
    if (sig_fd < 0 || keys_fd < 0 || ca < 0 || out < 0 || pipe2(inp, O_CLOEXEC) || pipe2(outp, O_CLOEXEC)) goto done;
    {
        /* every source above the targets first: a dup2 onto 3..7 must never overwrite a source still to be moved */
        int src[7] = { inp[0], outp[1], data_fd, sig_fd, keys_fd, ca, out }, hi[7];
        int bad = 0;
        for (int i = 0; i < 7; i++) { hi[i] = fcntl(src[i], F_DUPFD_CLOEXEC, 16); if (hi[i] < 0) bad = 1; }
        if (bad) { for (int i = 0; i < 7; i++) if (hi[i] >= 0) close(hi[i]); goto done; }
        posix_spawn_file_actions_t fa;
        posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_adddup2(&fa, hi[0], 0);
        posix_spawn_file_actions_adddup2(&fa, hi[1], 1);
        posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
        posix_spawn_file_actions_adddup2(&fa, hi[2], 3);
        posix_spawn_file_actions_adddup2(&fa, hi[3], 4);
        posix_spawn_file_actions_adddup2(&fa, hi[4], 5);
        posix_spawn_file_actions_adddup2(&fa, hi[5], 6);
        posix_spawn_file_actions_adddup2(&fa, hi[6], 7);
        posix_spawnattr_t at;
        posix_spawnattr_init(&at);
        sigset_t none, all;
        sigemptyset(&none);
        sigfillset(&all);
        posix_spawnattr_setsigmask(&at, &none);
        posix_spawnattr_setsigdefault(&at, &all);
        posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
        char *argv[] = { "lord-mailsig", NULL }, *envp[] = { NULL };
        int e = posix_spawn(&pid, helper, &fa, &at, argv, envp);
        posix_spawn_file_actions_destroy(&fa);
        posix_spawnattr_destroy(&at);
        for (int i = 0; i < 7; i++) close(hi[i]);
        close(inp[0]); inp[0] = -1;
        close(outp[1]); outp[1] = -1;
        if (e) { pid = 0; goto done; }
    }
    {
        char req[400];
        mailsig_request_line(kind, mode, now, from, req, sizeof req);
        if (write(inp[1], req, strlen(req)) != (ssize_t)strlen(req)) goto done;
        close(inp[1]); inp[1] = -1;
        char line[MAILSIG_LINE_MAX + 2];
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
        MailSigAnswer a;
        if (mailsig_answer_parse(line, n, &a)) { snprintf(ans->reason, sizeof ans->reason, "answer"); goto done; }
        *ans = a;
        rc = 0;
    }
done:
    if (pid > 0) {
        /* one check: it has said all it may say */
        kill(pid, SIGKILL);
        while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) { }
    }
    if (inp[0] >= 0) close(inp[0]);
    if (inp[1] >= 0) close(inp[1]);
    if (outp[0] >= 0) close(outp[0]);
    if (outp[1] >= 0) close(outp[1]);
    if (own_sig >= 0) close(own_sig);
    if (own_keys >= 0) close(own_keys);
    if (ca >= 0) close(ca);
    /* an opaque message's content, or a clearsigned text as verified, for lord-maild: only when the signature is intact */
    if (rc == 0 && content_fd && out >= 0 && ((mode == MAILSIG_OPAQUE && (ans->status == MAILSIG_VALID || ans->status == MAILSIG_UNKNOWN)) ||
                                              (mode == MAILSIG_CLEAR && ans->status == MAILSIG_VALID))) {
        struct stat st;
        if (!fstat(out, &st) && st.st_size > 0 && (size_t)st.st_size <= MAILSIG_OUT_MAX && lseek(out, 0, SEEK_SET) == 0 &&
            !fcntl(out, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL)) { *content_fd = out; out = -1; }
    }
    if (out >= 0) close(out);
    return rc;
}
