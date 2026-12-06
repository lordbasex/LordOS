/* cgmem_test.c — the desktop's memory protection (sec/cgroup.h, docs/SESSIONS.md "Memory"): the limits of a Linux app's
 * scope from the RAM, the compositor's and the login screen's memory.low, the session folder written on a stand-in
 * tree, and the OOM score: lowered for lord-server only, back to 0 in every child it forks (as root; without root
 * that part says it skipped).
 *   make -C server build/cgmem-test */
#include "../src/sec/cgroup.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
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

    /* the OOM score: a child raises its own and cgroup_oom_reset_self puts 0 back (no privilege needed) */
    pid_t c = fork();
    if (c == 0) {
        int fd = open("/proc/self/oom_score_adj", O_WRONLY);
        if (fd < 0 || write(fd, "300", 3) != 3) _exit(2);
        close(fd);
        if (oom_adj() != 300) _exit(3);
        cgroup_oom_reset_self();
        _exit(oom_adj() == 0 ? 0 : 4);
    }
    int st = 0;
    waitpid(c, &st, 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0, "reset: child status %d", st);

    if (geteuid() == 0) {
        /* lord-sessiond's child lowers it; lord-server's forks go back to 0, the server keeps it */
        c = fork();
        if (c == 0) {
            if (cgroup_oom_protect_self() || oom_adj() != atol(CG_SERVER_OOM_ADJ)) _exit(2);
            cgroup_oom_reset_atfork();
            pid_t g = fork();
            if (g == 0) _exit(oom_adj() == 0 ? 0 : 1);
            int gs = 0;
            waitpid(g, &gs, 0);
            if (!WIFEXITED(gs) || WEXITSTATUS(gs)) _exit(3);
            _exit(oom_adj() == atol(CG_SERVER_OOM_ADJ) ? 0 : 4);
        }
        waitpid(c, &st, 0);
        CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0, "protect + atfork: child status %d", WIFEXITED(st) ? WEXITSTATUS(st) : -1);
    } else {
        printf("cgmem-test: the OOM protection part skipped: needs root\n");
        /* without a lowered score nothing is registered: a plain fork keeps the parent's score */
        cgroup_oom_reset_atfork();
    }

    if (fails) { fprintf(stderr, "cgmem-test: %d failure(s)\n", fails); return 1; }
    printf("cgmem-test: ok\n");
    return 0;
}
