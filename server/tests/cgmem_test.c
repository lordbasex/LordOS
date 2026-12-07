/* cgmem_test.c — the desktop's memory protection (sec/cgroup.h, docs/SESSIONS.md "Memory"): the limits of a Linux app's
 * scope from the RAM, the compositor's and the login screen's memory.low, the session folder written on a stand-in
 * tree, and the OOM score: lowered for lord-server only, and root's sweep puts every child back to 0, floor included,
 * whatever started it (as root; without root that part says it skipped).
 *   make -C server build/cgmem-test */
#include "../src/sec/cgroup.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <signal.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static void limits(long total, long high, long max) {
    CgroupLimits l = { 7, 7, 0 };
    cgroup_app_mem_limits(total, 2048, &l);
    CHECK(l.mem_high_mb == high && l.mem_max_mb == max, "%ld MB of RAM: high %ld max %ld, want %ld %ld", total, l.mem_high_mb, l.mem_max_mb, high, max);
    CHECK(!l.cpu_percent, "the CPU is never limited");
    /* without swap: memory.max alone */
    cgroup_app_mem_limits(total, 0, &l);
    CHECK(l.mem_high_mb == 0 && l.mem_max_mb == max, "%ld MB, no swap: high %ld max %ld", total, l.mem_high_mb, l.mem_max_mb);
}

static long oom_adj(void) {
    char b[16] = "";
    int fd = open("/proc/self/oom_score_adj", O_RDONLY);
    if (fd < 0) return -9999;
    ssize_t n = read(fd, b, sizeof b - 1);
    close(fd);
    return n > 0 ? atol(b) : -9999;
}

static char root[256];
static void touch(const char *rel) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { perror(p); exit(1); }
    close(fd);
}
static const char *get(const char *rel) {
    static char buf[64];
    char p[512];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    FILE *f = fopen(p, "r");
    if (!f) return "(missing)";
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    buf[n] = 0;
    fclose(f);
    return buf;
}

/* ---- the OOM score in every spawn path (root) ----
 * A stand-in for lord-server: a child of this test lowers its score as lord-sessiond does (root's write: the floor goes
 * to -800 too), drops to nobody as lord-server drops to the person, and starts four children: fork (made dumpable, as
 * an exec'd program is), posix_spawn of sh, vfork + exec of sh, and sh on a pseudo-terminal (the Terminal's way). Each
 * shows the problem first (it puts itself to 0 and back to -800: allowed under that floor), then waits; the test runs
 * cgroup_oom_sweep_at over a stand-in cgroup tree listing them all with the stand-in kept; then each must be at 0 and
 * refused -1. The stand-in itself must still be at -800. */
#include <spawn.h>
#include <sys/prctl.h>
extern char **environ;

static const char SH[] =
    "read a0 < /proc/$$/oom_score_adj; echo 0 > /proc/$$/oom_score_adj; "
    "if echo -800 > /proc/$$/oom_score_adj 2>/dev/null; then b=lowered; else b=kept; fi; echo \"$a0 $b\"; read go; "
    "if echo -1 > /proc/$$/oom_score_adj 2>/dev/null; then c=lowered; else c=refused; fi; "
    "read a1 < /proc/$$/oom_score_adj; echo \"$c $a1\"";

typedef struct { pid_t pid; int in, out; const char *how; } Kid;

static int kid_line(int fd, char *buf, size_t n) {
    size_t k = 0;
    while (k + 1 < n) {
        char c;
        ssize_t r = read(fd, &c, 1);
        if (r <= 0) break;
        if (c == '\r') continue;
        if (c == '\n') { if (k) break; else continue; }
        buf[k++] = c;
    }
    buf[k] = 0;
    return (int)k;
}

/* the fork() child: lord-server's own code, then as dumpable as an exec'd program */
static void fork_kid(int in, int out) {
    prctl(PR_SET_DUMPABLE, 1);
    char b[64];
    long a0 = oom_adj();
    int fd = open("/proc/self/oom_score_adj", O_WRONLY);
    int lowered = fd >= 0 && write(fd, "0", 1) == 1 && lseek(fd, 0, SEEK_SET) == 0 && write(fd, "-800", 4) == 4;
    if (fd >= 0) close(fd);
    snprintf(b, sizeof b, "%ld %s\n", a0, lowered ? "lowered" : "kept");
    if (write(out, b, strlen(b)) < 0) _exit(1);
    kid_line(in, b, sizeof b);
    fd = open("/proc/self/oom_score_adj", O_WRONLY);
    lowered = fd >= 0 && write(fd, "-1", 2) == 2;
    if (fd >= 0) close(fd);
    snprintf(b, sizeof b, "%s %ld\n", lowered ? "lowered" : "refused", oom_adj());
    if (write(out, b, strlen(b)) < 0) _exit(1);
    _exit(0);
}

static void oom_paths(void) {
    snprintf(root, sizeof root, "/tmp/cgmem-oom-%d", (int)getpid());
    mkdir(root, 0755);
    int rep[2];                         /* the stand-in tells the test its children's pids */
    int go[2];                          /* the test tells the stand-in to let them go on */
    if (pipe(rep) || pipe(go)) { CHECK(0, "pipe"); return; }
    pid_t srv = fork();
    if (srv == 0) {
        close(rep[0]); close(go[1]);
        if (cgroup_oom_protect_self() || oom_adj() != -800) _exit(2);
        if (setgid(65534) || setuid(65534)) _exit(3);
        Kid k[4];
        int nk = 0;
        /* fork */
        { int a[2], b[2]; if (pipe(a) || pipe(b)) _exit(4);
          pid_t p = fork(); if (p == 0) { close(a[1]); close(b[0]); fork_kid(a[0], b[1]); }
          close(a[0]); close(b[1]); k[nk++] = (Kid){ p, a[1], b[0], "fork" }; }
        /* posix_spawn (as lord-server starts its helpers) */
        { int a[2], b[2]; if (pipe(a) || pipe(b)) _exit(4);
          posix_spawn_file_actions_t fa; posix_spawn_file_actions_init(&fa);
          posix_spawn_file_actions_adddup2(&fa, a[0], 0); posix_spawn_file_actions_adddup2(&fa, b[1], 1);
          char *argv[] = { "sh", "-c", (char *)SH, NULL };
          pid_t p = -1; if (posix_spawn(&p, "/bin/sh", &fa, NULL, argv, environ)) _exit(5);
          posix_spawn_file_actions_destroy(&fa);
          close(a[0]); close(b[1]); k[nk++] = (Kid){ p, a[1], b[0], "posix_spawn" }; }
        /* vfork + exec */
        { int a[2], b[2]; if (pipe(a) || pipe(b)) _exit(4);
          pid_t p = vfork();
          if (p == 0) { dup2(a[0], 0); dup2(b[1], 1); execl("/bin/sh", "sh", "-c", SH, (char *)NULL); _exit(127); }
          close(a[0]); close(b[1]); k[nk++] = (Kid){ p, a[1], b[0], "vfork" }; }
        /* sh on a pseudo-terminal, as the Terminal's shell */
        { int m = posix_openpt(O_RDWR | O_NOCTTY); if (m < 0 || grantpt(m) || unlockpt(m)) _exit(6);
          char *sn = ptsname(m); if (!sn) _exit(6);
          char sname[64]; snprintf(sname, sizeof sname, "%s", sn);
          pid_t p = fork();
          if (p == 0) { setsid(); int sl = open(sname, O_RDWR); if (sl < 0) _exit(7);
                        struct termios t; if (!tcgetattr(sl, &t)) { t.c_lflag &= ~(tcflag_t)ECHO; tcsetattr(sl, TCSANOW, &t); }
                        dup2(sl, 0); dup2(sl, 1); dup2(sl, 2); close(m); execl("/bin/sh", "sh", "-c", SH, (char *)NULL); _exit(127); }
          k[nk++] = (Kid){ p, m, m, "pty" }; }
        char line[256];
        int off = snprintf(line, sizeof line, "%d", (int)getpid());
        for (int i = 0; i < nk; i++) off += snprintf(line + off, sizeof line - off, " %d", (int)k[i].pid);
        line[off++] = '\n';
        /* the problem, as each child shows it */
        for (int i = 0; i < nk; i++) {
            char b[64];
            kid_line(k[i].out, b, sizeof b);
            off += snprintf(line + off, sizeof line - off, "%s:%s\n", k[i].how, b);
        }
        if (write(rep[1], line, strlen(line)) < 0) _exit(8);
        char g;
        if (read(go[0], &g, 1) != 1) _exit(9);
        int bad = 0;
        for (int i = 0; i < nk; i++) {
            char b[64];
            if (write(k[i].in, "go\n", 3) != 3) bad = 1;
            kid_line(k[i].out, b, sizeof b);
            if (strcmp(b, "refused 0")) { bad = 1; fprintf(stderr, "FAIL %s after the sweep: %s\n", k[i].how, b); }
        }
        for (int i = 0; i < nk; i++) waitpid(k[i].pid, NULL, 0);
        if (oom_adj() != -800) { bad = 1; fprintf(stderr, "FAIL the kept compositor lost its score: %ld\n", oom_adj()); }
        _exit(bad ? 10 : 0);
    }
    close(rep[1]); close(go[0]);
    char line[512] = "";
    ssize_t n = read(rep[0], line, sizeof line - 1);
    line[n > 0 ? n : 0] = 0;
    /* first line: the pids; the rest: "<how>:<inherited score> <lowered|kept>" */
    char *nl = strchr(line, '\n');
    CHECK(nl != NULL, "no report from the stand-in: %s", line);
    if (!nl) { kill(srv, SIGKILL); waitpid(srv, NULL, 0); return; }
    *nl = 0;
    int shown = 0;
    for (const char *h = nl + 1; *h; shown++) {
        const char *e = strchr(h, '\n');
        size_t l = e ? (size_t)(e - h) : strlen(h);
        char one[64];
        snprintf(one, sizeof one, "%.*s", (int)l, h);
        CHECK(strstr(one, ":-800 lowered") != NULL, "without the sweep a child keeps the floor (expected): %s", one);
        h += l + (e ? 1 : 0);
    }
    CHECK(shown == 4, "%d of 4 children reported", shown);
    /* a stand-in cgroup tree: the server leaf with the stand-in and its fork child, a scope with the rest */
    pid_t ps[5];
    int np = sscanf(line, "%d %d %d %d %d", &ps[0], &ps[1], &ps[2], &ps[3], &ps[4]);
    CHECK(np == 5, "pids: %s", line);
    char p[512];
    snprintf(p, sizeof p, "%s/server", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/app-lordos-x.scope", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/server/cgroup.procs", root);
    FILE *f = fopen(p, "w"); if (f) { fprintf(f, "%d\n%d\n", ps[0], ps[1]); fclose(f); }
    snprintf(p, sizeof p, "%s/app-lordos-x.scope/cgroup.procs", root);
    f = fopen(p, "w"); if (f) { fprintf(f, "%d\n%d\n%d\n", ps[2], ps[3], ps[4]); fclose(f); }
    int dfd = open(root, O_RDONLY | O_DIRECTORY);
    int put = cgroup_oom_sweep_at(dfd, &ps[0], 1);
    close(dfd);
    printf("cgmem-test: before the sweep (inherited score, then lowered back by itself):\n%s", nl + 1);
    CHECK(put == 4, "the sweep put back %d, want 4 (every child, never the kept compositor)", put);
    CHECK(cgroup_oom_zero(999999999) == -1, "a pid that doesn't exist is no success");
    if (write(go[1], "g", 1) != 1) {}
    int st = 0;
    waitpid(srv, &st, 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0, "after the sweep a child could still go under 0, or the compositor lost its score (status %d)", WIFEXITED(st) ? WEXITSTATUS(st) : -1);
    snprintf(p, sizeof p, "rm -rf %s", root);
    if (system(p)) {}
}

int main(void) {
    /* a Linux app: RAM less a third kept back (1.5 GB to 4 GB), never under half; memory.high a tenth lower, only with swap */
    limits(0, 0, 0);                    /* unknown: no limit, as before */
    limits(900, 0, 0);                  /* too small to keep anything back */
    limits(1900, 855, 950);             /* a 2 GB Raspberry Pi: half */
    limits(3800, 2038, 2264);           /* 4 GB: 1.5 GB kept back */
    limits(5864, 3519, 3910);           /* the QA machine (VM 146): a third, 1.95 GB */
    limits(7800, 4680, 5200);
    limits(15800, 10534, 11704);        /* 16 GB: 4 GB kept back */
    limits(64000, 53914, 59904);
    limits(1L << 22, 3771188, 4190208); /* 4 TB: still under the largest value lord-sessiond writes */
    CgroupLimits big;
    cgroup_app_mem_limits(1L << 22, 0, &big);
    CHECK(big.mem_max_mb <= CG_LIMIT_MAX_MB, "a 4 TB machine's limit is dropped by lord-sessiond");

    CHECK(cgroup_server_low_mb(0) == 0, "unknown RAM: no protection");
    CHECK(cgroup_server_low_mb(1900) == 158, "2 GB: %ld", cgroup_server_low_mb(1900));
    CHECK(cgroup_server_low_mb(1000) == 128, "the floor: %ld", cgroup_server_low_mb(1000));
    CHECK(cgroup_server_low_mb(5864) == 488, "VM 146: %ld", cgroup_server_low_mb(5864));
    CHECK(cgroup_server_low_mb(64000) == 512, "the ceiling: %ld", cgroup_server_low_mb(64000));
    CHECK(cgroup_supervisor_low_mb(5864) == 244 && cgroup_supervisor_low_mb(1000) == 64 && cgroup_supervisor_low_mb(64000) == 256,
          "login screen: %ld %ld %ld", cgroup_supervisor_low_mb(5864), cgroup_supervisor_low_mb(1000), cgroup_supervisor_low_mb(64000));
    /* what lordos.service and system.slice reserve (MemoryLow=12.5%) covers one session and the login screen */
    for (long t = 1024; t <= 65536; t *= 2)
        CHECK(cgroup_server_low_mb(t) + cgroup_supervisor_low_mb(t) <= t / 8 + 1 || t < 2048, "%ld MB: %ld + %ld over 12.5%%", t, cgroup_server_low_mb(t), cgroup_supervisor_low_mb(t));
    CHECK(cgroup_mem_total_mb() > 0, "sysinfo");

    /* the session folder and its server leaf, on a stand-in tree */
    snprintf(root, sizeof root, "/tmp/cgmem-test-%d", (int)getpid());
    char p[512];
    mkdir(root, 0755);
    snprintf(p, sizeof p, "%s/server", root);
    mkdir(p, 0755);
    touch("memory.low");
    touch("server/memory.low");
    int sfd = open(root, O_RDONLY | O_DIRECTORY);
    cgroup_protect_session(sfd, 5864);
    CHECK(!strcmp(get("memory.low"), "511705088"), "session folder: %s", get("memory.low"));
    CHECK(!strcmp(get("server/memory.low"), "511705088"), "server leaf: %s", get("server/memory.low"));
    touch("memory.low");
    cgroup_protect_session(sfd, 0);
    CHECK(!strcmp(get("memory.low"), ""), "unknown RAM writes nothing: %s", get("memory.low"));
    close(sfd);
    snprintf(p, sizeof p, "rm -rf %s", root);
    if (system(p)) {}

    /* the OOM score: lord-server's -800 (and its floor) reaches every child by every spawn path; root's sweep puts each
     * back to 0, floor included, and keeps only the listed compositor */
    if (geteuid() == 0) oom_paths();
    else printf("cgmem-test: the OOM score part skipped: needs root (sudo build/cgmem-test)\n");

    if (fails) { fprintf(stderr, "cgmem-test: %d failure(s)\n", fails); return 1; }
    printf("cgmem-test: ok\n");
    return 0;
}
