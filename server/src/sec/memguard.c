/* memguard.c — the memory pressure guard (memguard.h). Files in /sys/fs/cgroup and /proc only. */
#include "memguard.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

int mg_conf_on(const char *path) {
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return 0;
    struct stat st;
    char b[8] = "";
    int ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == 0 && !(st.st_mode & 0022) && read(fd, b, 2) == 2 && !strncmp(b, "on", 2);
    close(fd);
    return ok;
}

static int id_ok(const char *s, size_t n) {
    if (!n || n > 80) return 0;
    for (size_t i = 0; i < n; i++)
        if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '-' || s[i] == '.' || s[i] == '_' || s[i] == '@')) return 0;
    return 1;
}

int mg_scope_candidate(const char *name) {
    if (!name) return 0;
    if (!strcmp(name, "lordos-net-terminal.scope")) return 1;
    static const char pre[] = "app-lordos-", suf[] = ".scope";
    size_t n = strlen(name);
    if (n <= sizeof pre - 1 + sizeof suf - 1 || strncmp(name, pre, sizeof pre - 1) || strcmp(name + n - (sizeof suf - 1), suf)) return 0;
    const char *id = name + sizeof pre - 1;
    size_t idn = n - (sizeof pre - 1) - (sizeof suf - 1);
    if (!id_ok(id, idn)) return 0;
    if (!strncmp(id, "lpk-", 4) || !strncmp(id, "lordos-", 7)) return 0;      /* .lpk apps, LordOS's own (machines, web apps, cloud) */
    if (idn == 5 && !strncmp(id, "media", 5)) return 0;                        /* lord-media */
    return 1;
}

void mg_scope_app(const char *name, char *out, size_t n) {
    if (!n) return;
    out[0] = 0;
    if (!mg_scope_candidate(name)) return;
    if (!strcmp(name, "lordos-net-terminal.scope")) { snprintf(out, n, "terminal"); return; }
    size_t l = strlen(name) - 11 - 6;
    snprintf(out, n, "%.*s", (int)l, name + 11);
}

int mg_should_act(double now, double last_kill, long avail_kb, long total_kb) {
    if (total_kb <= 0 || avail_kb < 0) return 0;
    long lim = total_kb / 8;
    if (lim > 512 * 1024) lim = 512 * 1024;
    if (avail_kb >= lim) return 0;
    return last_kill <= 0 || now - last_kill >= MG_COOLDOWN_S;
}

int mg_meminfo(long *avail_kb, long *total_kb) {
    FILE *f = fopen("/proc/meminfo", "re");
    if (!f) return -1;
    char line[128];
    int got = 0;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "MemTotal:", 9)) { *total_kb = strtol(line + 9, NULL, 10); got |= 1; }
        else if (!strncmp(line, "MemAvailable:", 13)) { *avail_kb = strtol(line + 13, NULL, 10); got |= 2; }
    }
    fclose(f);
    return got == 3 ? 0 : -1;
}

static long rss_mb_of(pid_t pid) {
    char p[48], b[128];
    snprintf(p, sizeof p, "/proc/%d/statm", (int)pid);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    ssize_t n = fd >= 0 ? read(fd, b, sizeof b - 1) : -1;
    if (fd >= 0) close(fd);
    if (n <= 0) return -1;
    b[n] = 0;
    long size, res;
    if (sscanf(b, "%ld %ld", &size, &res) != 2) return -1;
    return res * (sysconf(_SC_PAGESIZE) / 1024) / 1024;
}

static void comm_of(pid_t pid, char *out, size_t n) {
    char p[48];
    snprintf(p, sizeof p, "/proc/%d/comm", (int)pid);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    ssize_t r = fd >= 0 ? read(fd, out, n - 1) : -1;
    if (fd >= 0) close(fd);
    out[r > 0 ? r : 0] = 0;
    for (char *c = out; *c; c++) if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '-' || *c == '.' || *c == '_')) { if (*c == '\n') { *c = 0; break; } *c = '_'; }
    if (!out[0]) snprintf(out, n, "?");
}

int mg_pick(int sessfd, const char *sessrel, MgVictim *v) {
    memset(v, 0, sizeof *v);
    int d = sessfd >= 0 ? dup(sessfd) : -1;
    DIR *dir = d >= 0 ? fdopendir(d) : NULL;
    if (!dir) { if (d >= 0) close(d); return -1; }
    rewinddir(dir);
    struct dirent *e;
    while ((e = readdir(dir))) {
        if (e->d_type != DT_DIR || strlen(e->d_name) >= sizeof v->scope || !mg_scope_candidate(e->d_name)) continue;
        int sfd = openat(sessfd, e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        int pfd = sfd >= 0 ? openat(sfd, "cgroup.procs", O_RDONLY | O_CLOEXEC) : -1;
        if (sfd >= 0) close(sfd);
        FILE *f = pfd >= 0 ? fdopen(pfd, "r") : NULL;
        if (!f) { if (pfd >= 0) close(pfd); continue; }
        char line[32];
        while (fgets(line, sizeof line, f)) {
            pid_t pid = (pid_t)strtol(line, NULL, 10);
            long mb = pid > 1 ? rss_mb_of(pid) : -1;
            if (mb > v->rss_mb) {
                v->pid = pid;
                v->rss_mb = mb;
                snprintf(v->scope, sizeof v->scope, "%.95s", e->d_name);
            }
        }
        fclose(f);
    }
    closedir(dir);
    if (!v->pid || v->rss_mb < MG_MIN_RSS_MB) { v->pid = 0; return -1; }
    if (!sessrel || (size_t)snprintf(v->cgpath, sizeof v->cgpath, "0::%s/%s", sessrel, v->scope) >= sizeof v->cgpath) { v->pid = 0; return -1; }
    mg_scope_app(v->scope, v->app, sizeof v->app);
    comm_of(v->pid, v->comm, sizeof v->comm);
    return 0;
}

int mg_kill_at(const char *proc, const MgVictim *v) {
    if (!v || v->pid <= 1 || !mg_scope_candidate(v->scope) || strncmp(v->cgpath, "0::/", 4)) return -1;
    size_t cpl = strlen(v->cgpath), sl = strlen(v->scope);
    if (cpl <= sl + 1 || v->cgpath[cpl - sl - 1] != '/' || strcmp(v->cgpath + cpl - sl, v->scope)) return -1;
    /* the pidfd first: from here on it is this very process, whatever happens to the number */
    int pfd = (int)syscall(SYS_pidfd_open, v->pid, 0);
    if (pfd < 0) return -1;
    char p[96], cg[600];
    snprintf(p, sizeof p, "%s/%d/cgroup", proc, (int)v->pid);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    ssize_t n = fd >= 0 ? read(fd, cg, sizeof cg - 1) : -1;
    if (fd >= 0) close(fd);
    int ok = 0;
    if (n > 0) {
        cg[n] = 0;
        char *nl = strchr(cg, '\n');
        if (nl) *nl = 0;
        ok = !strcmp(cg, v->cgpath);                 /* the whole path: that session's own scope, nothing else */
    }
    /* still alive as the process the pidfd holds? (a pid reused after the read would not be this pidfd's) */
    int r = ok ? (int)syscall(SYS_pidfd_send_signal, pfd, 0, NULL, 0) : -1;
    if (!r) r = (int)syscall(SYS_pidfd_send_signal, pfd, SIGKILL, NULL, 0);
    close(pfd);
    return r ? -1 : 0;
}

int mg_kill(const MgVictim *v) { return mg_kill_at("/proc", v); }

int mg_pick_session(const long long *current, const double *last_kill, int n, double now) {
    int best = -1;
    for (int i = 0; i < n; i++) if (current[i] > 0 && (best < 0 || current[i] > current[best])) best = i;
    if (best < 0) return -1;
    if (last_kill[best] > 0 && now - last_kill[best] < MG_COOLDOWN_S) return -1;
    return best;
}

int mg_record(const char *dir, unsigned uid, const MgVictim *v, long epoch) {
    if (mkdir(dir, 0755) && errno != EEXIST) return -1;
    char p[256], line[256];
    snprintf(p, sizeof p, "%s/%u", dir, uid);
    struct stat st;
    int flags = O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC;
    if (!lstat(p, &st) && st.st_size > MG_RECORD_MAX) flags |= O_TRUNC;
    int fd = open(p, flags, 0644);
    if (fd < 0) return -1;
    int n = snprintf(line, sizeof line, "%ld %d %s %s %ld\n", epoch, (int)v->pid, v->app[0] ? v->app : "?", v->comm[0] ? v->comm : "?", v->rss_mb);
    int ok = n > 0 && n < (int)sizeof line && write(fd, line, (size_t)n) == n;
    fchmod(fd, 0644);
    close(fd);
    return ok ? 0 : -1;
}

int mg_parse_record(const char *line, long *epoch, char *app, size_t an, char *comm, size_t cn, long *rss_mb) {
    char a[96], c[20];
    int pid;
    if (!line || sscanf(line, "%ld %d %95s %19s %ld", epoch, &pid, a, c, rss_mb) != 5) return -1;
    if (!id_ok(a, strlen(a)) && strcmp(a, "?")) return -1;
    snprintf(app, an, "%s", a);
    snprintf(comm, cn, "%s", c);
    for (char *q = comm; *q; q++) if (!((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') || *q == '-' || *q == '.' || *q == '_' || *q == '?')) *q = '_';
    return 0;
}
