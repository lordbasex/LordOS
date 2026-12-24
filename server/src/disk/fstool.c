/* fstool.c — a file-system tool on one partition, contained (fstool.h, sec/sandbox.h sandbox_exec_fs_tool). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "fstool.h"
#include "disk.h"
#include "safedm.h"
#include "../sec/sandbox.h"

#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef RZ_TEST
int fstool_test_plain, fstool_test_any, fstool_test_kill_ms;
#endif

#define MKFS_EXT4 "/usr/sbin/mkfs.ext4"
static const char *const PROGS[] = {
    "/usr/sbin/ntfsresize", "/usr/sbin/resize2fs", "/usr/sbin/e2fsck", "/usr/sbin/e2label",
    "/usr/sbin/ntfslabel", "/usr/sbin/fatlabel", "/usr/sbin/exfatlabel",
    MKFS_EXT4,
};

int fstool_allowed(const char *prog) {
    for (size_t i = 0; prog && i < sizeof PROGS / sizeof *PROGS; i++) if (!strcmp(prog, PROGS[i])) return 1;
    return 0;
}

/* dm-N is taken only when it is the mapping of an open safe (safe_admin.c makes it, its uuid says so), and only to make its file
 * system, to check it or to cut its free end (safe_grow.c); making one is for nothing else */
static int safe_mapping(const char *part) {
    char p[64], u[160];
    snprintf(p, sizeof p, "/sys/block/%s/dm/uuid", part);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    ssize_t n = fd >= 0 ? read(fd, u, sizeof u - 1) : -1;
    if (fd >= 0) close(fd);
    if (n <= 0) return 0;
    u[n] = 0;
    u[strcspn(u, "\n")] = 0;
    unsigned uid;
    SafeId id;
    return !safedm_parse(u, &uid, &id, NULL);
}
static int device_ok(const char *prog, const char *part) {
    int mk = !strcmp(prog, MKFS_EXT4);
    if (part && safedm_devname(part)) return (mk || !strcmp(prog, "/usr/sbin/e2fsck") || !strcmp(prog, "/usr/sbin/resize2fs")) && safe_mapping(part);
    return !mk && disk_valid_name(part);
}

static void log_line(const char *kind, const char *s, size_t n) {
    while (n && (s[n - 1] == '\r' || s[n - 1] == ' ')) n--;
    if (!n) return;
    char line[2048];
    size_t o = 0;
    for (size_t i = 0; i < n && o + 1 < sizeof line; i++) line[o++] = (s[i] == '\r' || s[i] == '\t') ? ' ' : s[i];
    line[o] = 0;
    admin_say("LOG", "%s %s", kind, line);   /* i18n-ok: a program's own output, shown as is in the command log */
}

void fstool_log_out(const char *text) {
    for (const char *p = text; p && *p;) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        /* progress lines overwrite themselves with \r: keep the last piece */
        const char *cr = memrchr(p, '\r', n);
        if (cr && (size_t)(cr - p) + 1 < n) { n -= (size_t)(cr - p) + 1; p = cr + 1; }
        log_line("out", p, n);
        p = e ? e + 1 : NULL;
    }
}

void fstool_log_cmd(const char *const argv[]) {
    char line[1024];
    size_t o = 0;
    for (int i = 0; argv[i] && o + 4 < sizeof line; i++) {
        int q = strchr(argv[i], ' ') != NULL;
        o += (size_t)snprintf(line + o, sizeof line - o, "%s%s%s%s", i ? " " : "", q ? "'" : "", argv[i], q ? "'" : "");
        if (o >= sizeof line) o = sizeof line - 1;
    }
    admin_say("LOG", "cmd %s", line);   /* i18n-ok: the command line, shown as is */
}

int fstool_run(const char *prog, const char *const args[], const char *part, const char *input, char *cap, size_t capn, int quiet) {
    if (cap && capn) cap[0] = 0;
    int allowed = fstool_allowed(prog);
#ifdef RZ_TEST
    if (fstool_test_any) allowed = 1;
#endif
    if (!allowed || !device_ok(prog, part)) return -1;
    char dev[48];
    snprintf(dev, sizeof dev, "/dev/%s", part);
    const char *argv[24];
    int n = 0;
    argv[n++] = prog;
    for (int i = 0; args && args[i] && n < 23; i++) argv[n++] = args[i];
    argv[n] = NULL;
    if (!quiet) fstool_log_cmd(argv);

    struct group *g = getgrnam("disk");
    gid_t disk_gid = g ? g->gr_gid : 0;
    /* the program root runs is the root-owned file at that path, not something a user could have changed */
    int bin = open(prog, O_RDONLY | O_CLOEXEC);
    struct stat bs;
    if (bin < 0 || fstat(bin, &bs) || !S_ISREG(bs.st_mode) || bs.st_uid != 0 || (bs.st_mode & 022)) { if (bin >= 0) close(bin); return -1; }
    int pfd = open(dev, O_RDWR | O_CLOEXEC);
    /* a safe opened only to be read: its mapping can't be written, and e2fsck -n doesn't need to */
    if (pfd < 0 && (errno == EACCES || errno == EROFS || errno == EPERM) && safedm_devname(part) && !strcmp(prog, "/usr/sbin/e2fsck")) pfd = open(dev, O_RDONLY | O_CLOEXEC);
    int dfd = open(dev, O_PATH | O_NOFOLLOW | O_CLOEXEC);
    struct stat a, b;
    if (pfd < 0 || dfd < 0 || fstat(pfd, &a) || fstat(dfd, &b) || !S_ISBLK(a.st_mode) || !S_ISBLK(b.st_mode) || a.st_rdev != b.st_rdev) {
        if (pfd >= 0) close(pfd);
        if (dfd >= 0) close(dfd);
        close(bin);
        return -1;
    }
    int in[2], out[2], st[2];
    if (pipe2(in, O_CLOEXEC) || pipe2(out, O_CLOEXEC) || pipe2(st, O_CLOEXEC)) { close(pfd); close(dfd); close(bin); return -1; }
    pid_t pid = fork();
    if (pid == 0) {
        /* fds: 0 1 2 the pipes, 3 the partition, 4 the program, 5 the device's O_PATH, 6 the status pipe */
        int fds[] = { in[0], out[1], out[1], pfd, bin, dfd, st[1] };
        int hi[7];
        for (int i = 0; i < 7; i++) hi[i] = fcntl(fds[i], F_DUPFD_CLOEXEC, 64);
        for (int i = 0; i < 7; i++) if (hi[i] < 0 || dup2(hi[i], i) < 0) _exit(127);
        fcntl(4, F_SETFD, FD_CLOEXEC);
        fcntl(5, F_SETFD, FD_CLOEXEC);
        fcntl(6, F_SETFD, FD_CLOEXEC);
        syscall(SYS_close_range, 7u, ~0u, 0u);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        signal(SIGTERM, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);
        if (chdir("/")) _exit(127);
#ifdef RZ_TEST
        if (fstool_test_plain) {
            static char *const env[] = { "PATH=/usr/sbin:/usr/bin", "LANG=C", "LC_ALL=C", NULL };
            syscall(SYS_execveat, 4, "", (char *const *)argv, env, AT_EMPTY_PATH);
            _exit(127);
        }
#endif
        SandboxFsToolCfg cfg = { .bin_fd = 4, .dev_fd = 5, .disk_gid = disk_gid };
        sandbox_exec_fs_tool(&cfg, (char *const *)argv);
        char x = 'S';
        if (write(6, &x, 1) < 0) { /* the parent sees EOF and an exit code instead */ }
        _exit(126);
    }
    close(in[0]);
    close(out[1]);
    close(st[1]);
    close(pfd);
    close(dfd);
    close(bin);
    if (pid < 0) { close(in[1]); close(out[0]); close(st[0]); return -1; }
#ifdef RZ_TEST
    if (fstool_test_kill_ms > 0) {
        pid_t helper = getpid();
        if (fork() == 0) { usleep((useconds_t)fstool_test_kill_ms * 1000); kill(helper, SIGKILL); kill(pid, SIGKILL); _exit(0); }
    }
#endif
    if (input) {
        size_t len = strlen(input), off = 0;
        while (off < len) {
            ssize_t w = write(in[1], input + off, len - off);
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) break;
            off += (size_t)w;
        }
    }
    close(in[1]);
    size_t used = 0;
    char line[4096];
    size_t ll = 0;
    char buf[4096];
    for (;;) {
        ssize_t r = read(out[0], buf, sizeof buf);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        if (cap && capn) {
            size_t k = (size_t)r < capn - 1 - used ? (size_t)r : capn - 1 - used;
            memcpy(cap + used, buf, k);
            used += k;
            cap[used] = 0;
        }
        for (ssize_t i = 0; i < r; i++) {
            if (buf[i] == '\n' || ll + 1 >= sizeof line) {
                line[ll] = 0;
                if (!quiet) fstool_log_out(line);
                ll = 0;
                if (buf[i] == '\n') continue;
            }
            line[ll++] = buf[i];
        }
    }
    if (ll && !quiet) { line[ll] = 0; fstool_log_out(line); }
    close(out[0]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    char x = 0;
    ssize_t sr;
    while ((sr = read(st[0], &x, 1)) < 0 && errno == EINTR) {}
    close(st[0]);
    int rc = sr == 1 ? FSTOOL_SANDBOX_FAILED : WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
    if (!quiet) {
        if (rc == FSTOOL_SANDBOX_FAILED) admin_log("disk.resize.sandboxFailed", NULL);
        else admin_say("LOG", "exit %d", rc);   /* i18n-ok: the program's exit code, for the command log */
    }
    return rc;
}
