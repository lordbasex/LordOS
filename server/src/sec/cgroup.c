/* cgroup.c — per-app cgroup v2 scope (see cgroup.h). All through files in /sys/fs/cgroup:
 * no libsystemd or D-Bus. Degrades with a warning if delegation or a controller is missing. */
#include "cgroup.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/sysinfo.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <signal.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define CG_ROOT "/sys/fs/cgroup"

static int write_file(const char *path, const char *val) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    size_t n = strlen(val);
    ssize_t w = write(fd, val, n);
    int saved = errno;
    close(fd);
    errno = saved;
    return w == (ssize_t)n ? 0 : -1;
}

/* cgroup v2 path of the process (the "0::<path>" line of /proc/self/cgroup). */
const char *cgroup_self(void) {
    static char path[PATH_MAX];
    if (path[0]) return path;
    FILE *f = fopen("/proc/self/cgroup", "r");
    if (!f) return "";
    char line[PATH_MAX];
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "0::", 3)) continue;
        char *p = line + 3, *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        snprintf(path, sizeof path, "%s", p);
        break;
    }
    fclose(f);
    return path;
}

/* Directory where the app scope is created. In the delegated session, lord-server runs in the leaf
 * ".../lordos-session-<uid>/server": scopes go as siblings, in the parent directory (which
 * has the controllers enabled). If the parent isn't writable, its own cgroup is tried
 * (works if it has no controllers). If neither, there's no delegated subtree. */
static int base_dir(char *out, size_t n) {
    const char *rel = cgroup_self();
    if (!rel[0]) return -1;
    char self[PATH_MAX], parent[PATH_MAX];
    if ((size_t)snprintf(self, sizeof self, CG_ROOT "%s", rel) >= sizeof self) return -1;
    snprintf(parent, sizeof parent, "%s", self);
    char *slash = strrchr(parent, '/');
    if (slash && slash != parent + strlen(CG_ROOT)) {
        *slash = 0;
        if (!access(parent, W_OK)) { snprintf(out, n, "%s", parent); return 0; }
    }
    if (!access(self, W_OK)) { snprintf(out, n, "%s", self); return 0; }
    errno = EACCES;
    return -1;
}

/* Makes sure the controller is in the base directory's cgroup.subtree_control (so memory and
 * CPU can be limited in the child scopes). Best effort. */
static void enable_controllers(const char *base) {
    char path[PATH_MAX];
    if ((size_t)snprintf(path, sizeof path, "%s/cgroup.subtree_control", base) < sizeof path) {
        write_file(path, "+memory +cpu +pids");
        /* (docs/VIRTUALIZATION.md 3.7) io on its own write: the machines' slice weighs disk I/O with it, and a kernel
         * without it must not lose the other three */
        write_file(path, "+io");
    }
}

/* Writes val into file `leaf` inside directory dirfd (openat avoids building long paths). */
static int write_at(int dirfd, const char *leaf, const char *val) {
    int fd = openat(dirfd, leaf, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    size_t n = strlen(val);
    ssize_t w = write(fd, val, n);
    int saved = errno;
    close(fd);
    errno = saved;
    return w == (ssize_t)n ? 0 : -1;
}

static void write_low(int dirfd, const char *leaf, long mb);

/* Is this a scope name lord-sessiond agrees to create? "app-lordos-<id>.scope" (Linux and .lpk
 * apps, lord-media) or "lordos-<helper>.scope" (lord-doc, lord-vault), never "lordos-session-…". */
int cgroup_scope_name_ok(const char *name) {
    size_t n = name ? strlen(name) : 0;
    if (n < 8 || n > 90 || strcmp(name + n - 6, ".scope")) return 0;
    if (strncmp(name, "app-lordos-", 11) && (strncmp(name, "lordos-", 7) || !strncmp(name, "lordos-session-", 15))) return 0;
    for (const char *p = name; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '.' || *p == '_' || *p == '@')) return 0;
    return !strstr(name, "..");
}

#define VM_SCOPE_PREFIX "app-lordos-lordos-vm-"

int cgroup_scope_in_machines(const char *name) {
    return cgroup_scope_name_ok(name) && !strncmp(name, VM_SCOPE_PREFIX, sizeof VM_SCOPE_PREFIX - 1)
        && strlen(name) > sizeof VM_SCOPE_PREFIX - 1 + 6 && strlen(name) <= sizeof VM_SCOPE_PREFIX - 1 + 4 + 36 + 6;   /* "tor-" and a UUID at most */
}

/* Ask lord-sessiond (root) over CGROUP_SOCK to move THIS process into the scope. Returns 0 when
 * placed, -1 when refused or unanswered, -2 when there is no lord-sessiond (development). In a
 * lord-sessiond session (LORDOS_SESSIOND) it waits up to 3 s for a restarting lord-sessiond. */
static int enter_via_sessiond(const char *name, const CgroupLimits *lim) {
    int managed = getenv("LORDOS_SESSIOND") != NULL;
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", CGROUP_SOCK);
    int fd = -1;
    for (int i = 0; i < 30; i++) {
        fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        if (fd < 0) return managed ? -1 : -2;
        if (!connect(fd, (struct sockaddr *)&a, sizeof a)) break;
        int e = errno;
        close(fd);
        fd = -1;
        if (!managed && e == ENOENT) return -2;
        if (e != ENOENT && e != ECONNREFUSED && e != EAGAIN) break;
        struct timespec ts = { 0, 100 * 1000 * 1000 };
        nanosleep(&ts, NULL);
    }
    if (fd < 0) { fprintf(stderr, "cgroup: lord-sessiond does not answer (%s); %s runs without a scope\n", CGROUP_SOCK, name); return -1; }
    struct timeval tv = { 3, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char req[160], rep[128];
    int n = snprintf(req, sizeof req, "enter %s %ld %ld %d", name, lim ? lim->mem_high_mb : 0, lim ? lim->mem_max_mb : 0, lim ? lim->cpu_percent : 0);
    ssize_t r = n > 0 && n < (int)sizeof req ? send(fd, req, (size_t)n, MSG_NOSIGNAL) : -1;
    if (r == n) r = recv(fd, rep, sizeof rep - 1, 0);
    close(fd);
    if (r <= 0) { fprintf(stderr, "cgroup: no reply from lord-sessiond; %s runs without a scope\n", name); return -1; }
    rep[r] = 0;
    if (strncmp(rep, "ok", 2)) { fprintf(stderr, "cgroup: lord-sessiond refused %s: %s\n", name, rep); return -1; }
    return 0;
}

int cgroup_enter(const char *name, const CgroupLimits *lim) {
    char base[PATH_MAX], scope[PATH_MAX], val[64];
    for (const char *p = name; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '.' || *p == '_' || *p == '@'))
            { fprintf(stderr, "cgroup: invalid name %s\n", name); return -1; }
    /* With lord-sessiond the scopes belong to root (root-owned cgroup.procs): it creates them and
     * moves us, so an app cannot migrate to another cgroup of the session. Without it
     * (development) we fall back to the old self-migration. */
    int via = enter_via_sessiond(name, lim);
    if (via != -2) return via;
    if (base_dir(base, sizeof base)) { fprintf(stderr, "cgroup: no delegated subtree (%s); the app runs without a scope\n", errno == EACCES ? "not writable" : strerror(errno)); return -1; }
    enable_controllers(base);
    /* (3.7) a machine's scope goes into the machines' slice here too, when we may make it (development) */
    char slice[PATH_MAX];
    if (cgroup_scope_in_machines(name) && cgroup_netperm_current(CG_NETPERM_PROCS) && (size_t)snprintf(slice, sizeof slice, "%s/" CG_MACHINES_SLICE, base) < sizeof slice
        && (!mkdir(slice, 0755) || errno == EEXIST) && !access(slice, W_OK)) {
        int sl = open(slice, O_PATH | O_DIRECTORY | O_CLOEXEC);
        if (sl >= 0) {
            write_at(sl, "cgroup.subtree_control", "+memory +cpu +pids");
            write_at(sl, "cgroup.subtree_control", "+io");
            write_at(sl, "cpu.weight", CG_MACHINES_CPU_WEIGHT);
            write_at(sl, "io.weight", CG_MACHINES_IO_WEIGHT);
            close(sl);
            snprintf(base, sizeof base, "%s", slice);
        }
    }
    if ((size_t)snprintf(scope, sizeof scope, "%s/%s", base, name) >= sizeof scope) return -1;
    if (mkdir(scope, 0755) && errno != EEXIST) { fprintf(stderr, "cgroup: could not create %s: %s\n", name, strerror(errno)); return -1; }
    int dir = open(scope, O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (dir < 0) { fprintf(stderr, "cgroup: could not open %s: %s\n", name, strerror(errno)); return -1; }
    /* limits before moving the process (best effort: the controller may be missing) */
    if (lim) {
        if (lim->mem_high_mb) { snprintf(val, sizeof val, "%ld", lim->mem_high_mb * 1024L * 1024L); write_at(dir, "memory.high", val); }
        if (lim->mem_max_mb) { snprintf(val, sizeof val, "%ld", lim->mem_max_mb * 1024L * 1024L); write_at(dir, "memory.max", val); }
        if (lim->cpu_percent) { snprintf(val, sizeof val, "%ld 100000", (long)lim->cpu_percent * 1000L); write_at(dir, "cpu.max", val); }
    }
    int r = write_at(dir, "cgroup.procs", "0");
    close(dir);
    if (r) { fprintf(stderr, "cgroup: could not enter %s: %s\n", name, strerror(errno)); return -1; }
    return 0;
}

/* chown root:root a cgroup directory and every control file in it (dirfd = that directory). */
static void chown_root_dir(int dirfd) {
    fchown(dirfd, 0, 0);
    int d = dup(dirfd);
    DIR *dir = d >= 0 ? fdopendir(d) : NULL;
    if (!dir) { if (d >= 0) close(d); return; }
    struct dirent *e;
    while ((e = readdir(dir))) if (e->d_name[0] != '.') fchownat(dirfd, e->d_name, 0, 0, AT_SYMLINK_NOFOLLOW);
    closedir(dir);
}

void cgroup_harden_session(int sessfd) {
    if (geteuid() != 0 || sessfd < 0) return;
    chown_root_dir(sessfd);
    int d = dup(sessfd);
    DIR *dir = d >= 0 ? fdopendir(d) : NULL;
    if (!dir) { if (d >= 0) close(d); return; }
    struct dirent *e;
    while ((e = readdir(dir))) {
        if (e->d_name[0] == '.' || e->d_type != DT_DIR) continue;
        int c = openat(sessfd, e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (c >= 0) { chown_root_dir(c); close(c); }
    }
    closedir(dir);
}

/* ---- restarts with live sessions on systemd 258 and later (GitHub #140) ----
 * Up to systemd 257 the new main process of lordos.service was cloned straight into DelegateSubgroup=
 * (supervisor). Since 258 it is cloned into the unit's root cgroup and moved afterwards, and a cgroup whose
 * cgroup.subtree_control lists a controller can't take a process (clone3 CLONE_INTO_CGROUP: EBUSY). The root
 * enables memory, cpu and pids for the sessions, and the sessions that survive a restart enable them for their
 * app scopes, so systemd could not clear them either (its own clean-up, 261, gives up then). cgroup_release_at()
 * runs from ExecStartPre (a control process, in the unit's ".control" subgroup): it notes the limits of every
 * session leaf and scope, then turns the controllers off, sessions first, then the root. lord-sessiond turns
 * them back on and puts the limits back (cgroup_restore_at, from cgroup_service_init). The sessions keep running
 * throughout; for that second or so their scopes are unlimited. On 257 it does the same, harmlessly. */

/* the limits that are noted, and their values when nothing was set */
static const char *const LIMIT_FILES[] = { "memory.high", "memory.max", "cpu.max", "cpu.weight" };
static int limit_default(const char *file, const char *v) {
    if (!strcmp(file, "cpu.weight")) return !strcmp(v, "100");
    if (!strcmp(file, "cpu.max")) return !strncmp(v, "max", 3);
    return !strcmp(v, "max");
}
static int limit_file_ok(const char *file) {
    for (size_t i = 0; i < sizeof LIMIT_FILES / sizeof *LIMIT_FILES; i++) if (!strcmp(file, LIMIT_FILES[i])) return 1;
    return 0;
}
/* a value as the kernel prints it: digits, "max", spaces (cpu.max "50000 100000") */
static int limit_value_ok(const char *v) {
    size_t n = strlen(v);
    if (!n || n > 40) return 0;
    for (const char *p = v; *p; p++) if (!((*p >= '0' && *p <= '9') || *p == ' ' || *p == 'm' || *p == 'a' || *p == 'x')) return 0;
    return 1;
}
static int session_dir_ok(const char *name) {
    unsigned u;
    char tail;
    return strlen(name) < 40 && sscanf(name, "lordos-session-%u%c", &u, &tail) == 1;
}
int cgroup_session_child_ok(const char *name) {
    static const char sl[] = CG_MACHINES_SLICE "/";
    if (name && !strncmp(name, sl, sizeof sl - 1)) return cgroup_scope_in_machines(name + sizeof sl - 1);
    return name && (!strcmp(name, "server") || cgroup_scope_name_ok(name));
}
#define session_child_ok cgroup_session_child_ok

int cgroup_netperm_current(const char *procs) {
    int fd = open(procs, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return 1;                           /* not running: the installed one starts next */
    char buf[64];
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    buf[n > 0 ? n : 0] = 0;
    char *end;
    long pid = strtol(buf, &end, 10);
    if (n <= 0) return 1;                           /* empty: restarting, the installed one */
    if (end == buf) return 0;
    if (pid <= 1 || (*end != '\n' && *end)) return 0;
    char p[64], exe[PATH_MAX];
    snprintf(p, sizeof p, "/proc/%ld/exe", pid);
    ssize_t l = readlink(p, exe, sizeof exe - 1);
    if (l <= 0) return 0;
    exe[l] = 0;
    const char *base = strrchr(exe, '/');
    return base && !strcmp(base, "/lord-netperm");  /* "/lord-netperm (deleted)": an older one still runs */
}

int cgroup_machines_slice(int sessfd) {
    if (sessfd < 0) return -1;
    if (mkdirat(sessfd, CG_MACHINES_SLICE, 0755) && errno != EEXIST) return -1;
    int fd = openat(sessfd, CG_MACHINES_SLICE, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    if (geteuid() == 0) chown_root_dir(fd);
    /* io first on the session (it may be missing: then only CPU is weighed), each controller its own write */
    write_at(sessfd, "cgroup.subtree_control", "+io");
    write_at(fd, "cgroup.subtree_control", "+memory +cpu +pids");
    write_at(fd, "cgroup.subtree_control", "+io");
    write_at(fd, "cpu.weight", CG_MACHINES_CPU_WEIGHT);
    write_at(fd, "io.weight", CG_MACHINES_IO_WEIGHT);
    return fd;
}

/* the whole (small) file at dirfd/leaf, without the final newline; -1 if unreadable */
static int read_at(int dirfd, const char *leaf, char *buf, size_t n) {
    int fd = openat(dirfd, leaf, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return -1;
    ssize_t r = read(fd, buf, n - 1);
    close(fd);
    if (r < 0) return -1;
    buf[r] = 0;
    buf[strcspn(buf, "\n")] = 0;
    return 0;
}

/* Turns off every controller listed in dirfd's cgroup.subtree_control (one write, all of them). 0 when none is
 * left on. A token starting with '-' is not one the kernel shows (it only reads back what is on). */
static int controllers_off_at(int dirfd) {
    char cur[256], req[300] = "";
    if (read_at(dirfd, "cgroup.subtree_control", cur, sizeof cur)) return -1;
    size_t used = 0;
    for (char *save = NULL, *t = strtok_r(cur, " ", &save); t; t = strtok_r(NULL, " ", &save)) {
        if (t[0] == '-') continue;
        for (const char *p = t; *p; p++) if (!((*p >= 'a' && *p <= 'z') || *p == '_')) { errno = EINVAL; return -1; }
        int w = snprintf(req + used, sizeof req - used, "%s-%s", used ? " " : "", t);
        if (w < 0 || (size_t)w >= sizeof req - used) { errno = E2BIG; return -1; }
        used += (size_t)w;
    }
    if (!used) return 0;
    if (write_at(dirfd, "cgroup.subtree_control", req)) return -1;
    if (read_at(dirfd, "cgroup.subtree_control", cur, sizeof cur)) return -1;
    for (char *save = NULL, *t = strtok_r(cur, " ", &save); t; t = strtok_r(NULL, " ", &save))
        if (t[0] != '-') { errno = EBUSY; return -1; }
    return 0;
}

int cgroup_release_at(int svcfd, int outfd) {
    int d = dup(svcfd);
    DIR *dir = d >= 0 ? fdopendir(d) : NULL;
    if (!dir) { if (d >= 0) close(d); return -1; }
    rewinddir(dir);                     /* a dup shares the offset: a second call on the same svcfd starts at the top too */
    struct dirent *e;
    int bad = 0;
    while ((e = readdir(dir))) {
        if (e->d_name[0] == '.' || e->d_type != DT_DIR) continue;
        int cfd = openat(svcfd, e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (cfd < 0) continue;
        if (session_dir_ok(e->d_name)) {    /* its leaf's and scopes' limits, before they go */
            int d2 = dup(cfd);
            DIR *sd = d2 >= 0 ? fdopendir(d2) : NULL;
            if (!sd && d2 >= 0) close(d2);
            struct dirent *s;
            while (sd && (s = readdir(sd))) {
                if (s->d_name[0] == '.' || s->d_type != DT_DIR) continue;
                if (!strcmp(s->d_name, CG_MACHINES_SLICE)) {     /* (3.7) the machines' scopes inside it, then its controllers */
                    int vfd = openat(cfd, s->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
                    if (vfd < 0) continue;
                    int d3 = dup(vfd);
                    DIR *vd = d3 >= 0 ? fdopendir(d3) : NULL;
                    if (!vd && d3 >= 0) close(d3);
                    struct dirent *m;
                    while (vd && (m = readdir(vd))) {
                        if (m->d_name[0] == '.' || m->d_type != DT_DIR || !cgroup_scope_in_machines(m->d_name)) continue;
                        int lfd = openat(vfd, m->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
                        if (lfd < 0) continue;
                        for (size_t i = 0; i < sizeof LIMIT_FILES / sizeof *LIMIT_FILES; i++) {
                            char v[64];
                            if (read_at(lfd, LIMIT_FILES[i], v, sizeof v) || !limit_value_ok(v) || limit_default(LIMIT_FILES[i], v)) continue;
                            if (outfd >= 0) dprintf(outfd, "%s %s/%s %s %s\n", e->d_name, CG_MACHINES_SLICE, m->d_name, LIMIT_FILES[i], v);
                        }
                        close(lfd);
                    }
                    if (vd) closedir(vd);
                    if (controllers_off_at(vfd)) { bad = 1; fprintf(stderr, "cgroup: %s/%s keeps its controllers (%s)\n", e->d_name, CG_MACHINES_SLICE, strerror(errno)); }
                    close(vfd);
                    continue;
                }
                if (!session_child_ok(s->d_name)) continue;
                int lfd = openat(cfd, s->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
                if (lfd < 0) continue;
                for (size_t i = 0; i < sizeof LIMIT_FILES / sizeof *LIMIT_FILES; i++) {
                    char v[64];
                    if (read_at(lfd, LIMIT_FILES[i], v, sizeof v) || !limit_value_ok(v) || limit_default(LIMIT_FILES[i], v)) continue;
                    if (outfd >= 0) dprintf(outfd, "%s %s %s %s\n", e->d_name, s->d_name, LIMIT_FILES[i], v);
                }
                close(lfd);
            }
            if (sd) closedir(sd);
        }
        if (controllers_off_at(cfd)) { bad = 1; fprintf(stderr, "cgroup: %s keeps its controllers (%s)\n", e->d_name, strerror(errno)); }
        close(cfd);
    }
    closedir(dir);
    if (controllers_off_at(svcfd)) { fprintf(stderr, "cgroup: the service root keeps its controllers (%s)\n", strerror(errno)); return -1; }
    return bad ? -1 : 0;
}

/* One noted line, checked: 0 and its four fields, or -1. */
static int note_parse(const char *line, char *sess, char *child, char *file, char *v) {
    int used = 0;
    if (sscanf(line, "%63s %95s %23s %n", sess, child, file, &used) != 3 || used <= 0) return -1;
    if ((size_t)snprintf(v, 64, "%s", line + used) >= 64) return -1;
    return session_dir_ok(sess) && session_child_ok(child) && limit_file_ok(file) && limit_value_ok(v) ? 0 : -1;
}
/* the leaf sess/child, open (for writing its files), or -1 when it is gone */
static int note_leaf(int svcfd, const char *sess, const char *child) {
    int sfd = openat(svcfd, sess, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    int lfd = sfd >= 0 ? openat(sfd, child, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1;
    if (sfd >= 0) close(sfd);
    return lfd;
}

int cgroup_restore_at(int svcfd, const char *saved, int *failed) {
    int n = 0, bad = 0;
    char line[256];
    for (const char *p = saved; p && *p;) {
        size_t l = strcspn(p, "\n");
        if (l < sizeof line) {
            memcpy(line, p, l);
            line[l] = 0;
            char sess[64], child[96], file[24], v[64];
            int lfd = note_parse(line, sess, child, file, v) ? -1 : note_leaf(svcfd, sess, child);
            if (lfd >= 0) {                 /* a leaf that is gone needs nothing; one that refuses is a failure */
                if (!write_at(lfd, file, v)) n++; else bad++;
                close(lfd);
            }
        }
        p += l;
        if (*p == '\n') p++;
    }
    if (failed) *failed = bad;
    return n;
}

/* key of a noted line: its first three fields and a space */
static int note_key(const char *line, size_t l, char *key, size_t kn) {
    char buf[256], sess[64], child[96], file[24], v[64];
    if (l >= sizeof buf) return -1;
    memcpy(buf, line, l);
    buf[l] = 0;
    if (note_parse(buf, sess, child, file, v)) return -1;
    return (size_t)snprintf(key, kn, "%s %s %s ", sess, child, file) < kn ? 0 : -1;
}

int cgroup_merge_notes(int svcfd, const char *old, const char *fresh, char *out, size_t cap) {
    size_t used = 0;
    if (!cap) return -1;
    out[0] = 0;
    for (int pass = 0; pass < 2; pass++) {
        const char *src = pass ? old : fresh;
        for (const char *p = src; p && *p;) {
            size_t l = strcspn(p, "\n");
            char key[200];
            int keep = !note_key(p, l, key, sizeof key);
            if (keep && pass) {
                /* an older note: only when nothing fresher was noted for it and its leaf still exists */
                size_t kl = strlen(key);
                for (const char *q = fresh; keep && q && *q;) {
                    size_t ql = strcspn(q, "\n");
                    if (ql >= kl && !strncmp(q, key, kl)) keep = 0;
                    q += ql;
                    if (*q == '\n') q++;
                }
                char sess[64], child[96];
                if (keep && sscanf(key, "%63s %95s", sess, child) != 2) keep = 0;
                if (keep) { int lfd = note_leaf(svcfd, sess, child); if (lfd < 0) keep = 0; else close(lfd); }
            }
            if (keep) {
                if (used + l + 2 > cap) return -1;
                memcpy(out + used, p, l);
                used += l;
                out[used++] = '\n';
                out[used] = 0;
            }
            p += l;
            if (*p == '\n') p++;
        }
    }
    return 0;
}

/* Service root: its own cgroup, or its parent if we're in the "supervisor" leaf created by
 * cgroup_service_init(). */
static int service_root(char *out, size_t n) {
    const char *rel = cgroup_self();
    if (!rel[0]) return -1;
    if ((size_t)snprintf(out, n, CG_ROOT "%s", rel) >= n) return -1;
    size_t l = strlen(out);
    static const char leaf[] = "/supervisor", ctl[] = "/.control";      /* .control: systemd's, for ExecStartPre */
    if (l > sizeof leaf - 1 && !strcmp(out + l - (sizeof leaf - 1), leaf)) out[l - (sizeof leaf - 1)] = 0;
    else if (l > sizeof ctl - 1 && !strcmp(out + l - (sizeof ctl - 1), ctl)) out[l - (sizeof ctl - 1)] = 0;
    return 0;
}

int cgroup_service_release(void) {
    char svc[PATH_MAX];
    if (geteuid() != 0 || service_root(svc, sizeof svc)) return -1;
    const char *base = strrchr(svc, '/');
    size_t bl = base ? strlen(base) : 0;
    if (bl < 10 || strcmp(base + bl - 8, ".service")) return -1;       /* only a service's own tree */
    int fd = open(svc, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return -1;
    mkdir("/run/lordos", 0755);
    /* Notes from an earlier start that lord-sessiond never put back (it failed before cgroup_service_init, or a
     * limit didn't take) are kept: this release can't see those limits any more, their controllers being off
     * already. The fresh notes win for a limit noted in both; notes for leaves that are gone are dropped. */
    static char old[CG_NOTES_MAX], fresh[CG_NOTES_MAX], merged[CG_NOTES_MAX];
    old[0] = fresh[0] = 0;
    int ofd = open(CG_SAVED_LIMITS, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (ofd >= 0 && !fstat(ofd, &st) && st.st_uid == 0 && S_ISREG(st.st_mode)) {
        ssize_t n = read(ofd, old, sizeof old - 1);
        old[n > 0 ? n : 0] = 0;
    }
    if (ofd >= 0) close(ofd);
    /* the fresh notes go through a memory file, then the merge decides what is written */
    int mfd = memfd_create("cgroup-notes", MFD_CLOEXEC);
    int r = cgroup_release_at(fd, mfd);
    if (mfd >= 0) {
        ssize_t n = pread(mfd, fresh, sizeof fresh - 1, 0);
        fresh[n > 0 ? n : 0] = 0;
        close(mfd);
    }
    if (cgroup_merge_notes(fd, old, fresh, merged, sizeof merged)) {
        fprintf(stderr, "cgroup: too many limits to note; the earlier notes stay\n");
        close(fd);
        return r;
    }
    close(fd);
    unlink(CG_SAVED_LIMITS ".new");
    int out = open(CG_SAVED_LIMITS ".new", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (out >= 0) {
        size_t len = strlen(merged);
        int ok = write(out, merged, len) == (ssize_t)len && !fsync(out);
        close(out);
        if (!ok || rename(CG_SAVED_LIMITS ".new", CG_SAVED_LIMITS)) unlink(CG_SAVED_LIMITS ".new");
    }
    return r;
}

int cgroup_service_init(void) {
    char svc[PATH_MAX];
    if (geteuid() != 0 || service_root(svc, sizeof svc) || access(svc, W_OK)) return -1;
    int fd = open(svc, O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return -1;
    if (mkdirat(fd, "supervisor", 0755) && errno != EEXIST) { close(fd); return -1; }
    int lfd = openat(fd, "supervisor", O_DIRECTORY | O_CLOEXEC);
    int r = lfd >= 0 ? write_at(lfd, "cgroup.procs", "0") : -1;
    if (lfd >= 0) close(lfd);
    close(fd);
    if (r) { fprintf(stderr, "cgroup: lordos.service without Delegate=yes (could not use the supervisor leaf)\n"); return -1; }
    enable_controllers(svc);        /* now the root has no processes: it can enable controllers */
    /* the login and lock screen's lord-server runs in this leaf, beside lord-sessiond (cgroup.h, "Memory protection") */
    long total = cgroup_mem_total_mb();
    int pfd = open(svc, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (pfd >= 0) {
        long sl = cgroup_supervisor_low_mb(total);
        if (sl) write_low(pfd, "supervisor", sl);
        close(pfd);
    }
    /* sessions that survived a restart (or were delegated by an older lord-sessiond): back to root */
    DIR *dir = opendir(svc);
    struct dirent *e;
    while (dir && (e = readdir(dir))) {
        unsigned u;
        char tail;
        if (sscanf(e->d_name, "lordos-session-%u%c", &u, &tail) != 1) continue;
        int sfd = openat(dirfd(dir), e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (sfd < 0) continue;
        /* its app scopes' controllers again: ExecStartPre turned them off (cgroup_service_release, #140) */
        write_at(sfd, "cgroup.subtree_control", "+memory +cpu +pids");
        /* and its memory.low, gone with the controller (not among the noted limits: it is only ever this value) */
        cgroup_protect_session(sfd, total);
        /* (3.7) the machines' slice, if this session has one: its controllers and weights again */
        struct stat vs;
        if (!fstatat(sfd, CG_MACHINES_SLICE, &vs, AT_SYMLINK_NOFOLLOW) && S_ISDIR(vs.st_mode)) {
            int vfd = cgroup_machines_slice(sfd);
            if (vfd >= 0) close(vfd);
        }
        cgroup_harden_session(sfd);
        close(sfd);
    }
    /* and the limits noted then (only root writes the file, in root's /run/lordos) */
    static char saved[CG_NOTES_MAX];
    int sv = open(CG_SAVED_LIMITS, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (sv >= 0 && dir && !fstat(sv, &st) && st.st_uid == 0 && S_ISREG(st.st_mode)) {
        ssize_t n = read(sv, saved, sizeof saved - 1);
        saved[n > 0 ? n : 0] = 0;
        int failed = 0, put = n >= 0 ? cgroup_restore_at(dirfd(dir), saved, &failed) : 0;
        if (put) fprintf(stderr, "cgroup: %d limit(s) of the sessions that stayed put back\n", put);
        /* gone only once every limit is back: otherwise the next start tries again */
        if (n >= 0 && !failed) unlink(CG_SAVED_LIMITS);
        else fprintf(stderr, "cgroup: %d limit(s) not put back; %s stays for the next start\n", failed, CG_SAVED_LIMITS);
    }
    if (sv >= 0) close(sv);
    if (dir) closedir(dir);
    return 0;
}

int cgroup_enter_root(const char *name) {
    if (geteuid() != 0 || !cgroup_scope_name_ok(name)) return -1;
    const char *self = cgroup_self();                   /* ".../lordos-session-<uid>/server" */
    char dir[PATH_MAX];
    if (!self[0] || (size_t)snprintf(dir, sizeof dir, CG_ROOT "%s", self) >= sizeof dir) return -1;
    char *sl = strrchr(dir, '/');
    unsigned uid;
    char tail;
    if (!sl || strcmp(sl, "/server")) return -1;
    *sl = 0;
    const char *sess = strrchr(dir, '/');
    if (!sess || sscanf(sess + 1, "lordos-session-%u%c", &uid, &tail) != 1) return -1;
    int fd = open(dir, O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return -1;
    int fresh = !mkdirat(fd, name, 0755);
    if (!fresh && errno != EEXIST) { close(fd); return -1; }
    int lfd = openat(fd, name, O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    int r = lfd >= 0 ? write_at(lfd, "cgroup.procs", "0") : -1;
    if (lfd >= 0) close(lfd);
    close(fd);
    if (!r && fresh) cgroup_settle();
    return r;
}

void cgroup_settle(void) {
    struct timespec ts = { 0, 250 * 1000 * 1000 };
    nanosleep(&ts, NULL);
}

int cgroup_service_leaf(const char *name) {
    if (!name || strcmp(name, "netd")) return -1;     /* the only one (docs/MONITOR.md, "Essential system traffic") */
    char svc[PATH_MAX];
    if (geteuid() != 0 || service_root(svc, sizeof svc)) return -1;
    int fd = open(svc, O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return -1;
    if (mkdirat(fd, name, 0755) && errno != EEXIST) { close(fd); return -1; }
    int lfd = openat(fd, name, O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    int r = lfd >= 0 ? write_at(lfd, "cgroup.procs", "0") : -1;
    if (lfd >= 0) close(lfd);
    close(fd);
    return r;
}

int cgroup_delegate_session(unsigned uid, unsigned gid) {
    char svc[PATH_MAX], sess[PATH_MAX];
    (void)gid;
    if (service_root(svc, sizeof svc)) return -1;
    if (access(svc, W_OK)) { fprintf(stderr, "cgroup: lordos.service without Delegate=yes; session %u runs without a subtree\n", uid); return -1; }
    enable_controllers(svc);
    if ((size_t)snprintf(sess, sizeof sess, "%s/lordos-session-%u", svc, uid) >= sizeof sess) return -1;
    if (mkdir(sess, 0755) && errno != EEXIST) { fprintf(stderr, "cgroup: could not create the subtree of session %u: %s\n", uid, strerror(errno)); return -1; }
    enable_controllers(sess);
    int sfd = open(sess, O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (sfd < 0) return -1;
    if (mkdirat(sfd, "server", 0755) && errno != EEXIST) { close(sfd); return -1; }
    int lfd = openat(sfd, "server", O_DIRECTORY | O_CLOEXEC);
    /* The compositor weighs ten times an app scope or helper: with the default weight, an app keeping
     * every core busy took half of the compositor's CPU whatever its nice value (nice only counts inside
     * one cgroup), and a Raspberry Pi 5's desktop fell from 59 to 24 frames a second
     * (docs/BENCHMARK.md, "The desktop under load"). Best effort: without the cpu controller it stays. */
    if (lfd >= 0) write_at(lfd, "cpu.weight", CG_SERVER_CPU_WEIGHT);
    if (lfd < 0 || write_at(lfd, "cgroup.procs", "0")) { fprintf(stderr, "cgroup: could not move session %u to its leaf: %s\n", uid, strerror(errno)); if (lfd >= 0) close(lfd); close(sfd); return -1; }
    /* The subtree stays root-owned (it used to be chowned to the user). lord-sessiond creates the
     * app scopes on request (cgroup_place_serve) with a root-owned cgroup.procs, so no user
     * process can migrate to another cgroup of the session (see docs/PRIVACY.md). */
    close(lfd);
    /* the compositor's pages are reclaimed last (cgroup.h, "Memory protection of the desktop") */
    long total = cgroup_mem_total_mb();
    cgroup_protect_session(sfd, total);
    cgroup_harden_session(sfd);
    close(sfd);
    fprintf(stderr, "cgroup: session %u in lordos-session-%u (root-owned scopes, memory.low %ld MB)\n", uid, uid, cgroup_server_low_mb(total));
    return 0;
}

/* ---- memory protection of the desktop (cgroup.h, docs/SESSIONS.md "Memory") ---- */

static long sysinfo_mb(int swap) {
    struct sysinfo si;
    if (sysinfo(&si) || !si.mem_unit) return 0;
    return (long)((unsigned long long)(swap ? si.totalswap : si.totalram) * si.mem_unit / (1024ULL * 1024ULL));
}
long cgroup_mem_total_mb(void) { return sysinfo_mb(0); }
long cgroup_swap_total_mb(void) { return sysinfo_mb(1); }

static long clamp_mb(long v, long lo, long hi) { return v < lo ? lo : v > hi ? hi : v; }
long cgroup_server_low_mb(long total_mb) { return total_mb > 0 ? clamp_mb(total_mb / 12, 128, 512) : 0; }
long cgroup_supervisor_low_mb(long total_mb) { return total_mb > 0 ? clamp_mb(total_mb / 24, 64, 256) : 0; }

void cgroup_app_mem_limits(long total_mb, long swap_mb, CgroupLimits *lim) {
    lim->mem_high_mb = lim->mem_max_mb = 0;
    if (total_mb < 1024) return;            /* unknown, or nothing to keep back */
    long mx = total_mb - clamp_mb(total_mb / 3, 1536, 4096);
    if (mx < total_mb / 2) mx = total_mb / 2;
    lim->mem_max_mb = mx;
    /* without swap an app's anonymous memory can't be reclaimed: memory.high would only slow it down, for minutes
     * (GNOME Web stayed frozen 8 minutes between the two on VM 146), before memory.max ends it anyway */
    if (swap_mb > 0) lim->mem_high_mb = mx - mx / 10;
}

static void write_low(int dirfd, const char *leaf, long mb) {
    char val[32];
    snprintf(val, sizeof val, "%lld", (long long)mb * 1024LL * 1024LL);
    int fd = openat(dirfd, leaf, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return;
    if (write_at(fd, "memory.low", val)) fprintf(stderr, "cgroup: memory.low of %s: %s\n", leaf, strerror(errno));
    close(fd);
}

void cgroup_protect_session(int sessfd, long total_mb) {
    long low = cgroup_server_low_mb(total_mb);
    if (sessfd < 0 || !low) return;
    /* the session folder as much as its server leaf: the apps share only what the leaf doesn't use */
    write_low(sessfd, ".", low);
    write_low(sessfd, "server", low);
}

int cgroup_oom_protect_self(void) {
    return write_file("/proc/self/oom_score_adj", CG_SERVER_OOM_ADJ);
}

static long read_adj(pid_t pid, int *ok) {
    char p[48], b[16] = "";
    snprintf(p, sizeof p, "/proc/%d/oom_score_adj", (int)pid);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    ssize_t n = fd >= 0 ? read(fd, b, sizeof b - 1) : -1;
    if (fd >= 0) close(fd);
    *ok = n > 0;
    return n > 0 ? strtol(b, NULL, 10) : 0;
}

int cgroup_oom_zero(pid_t pid) {
    char p[48];
    int ok;
    if (pid <= 1) return -1;
    snprintf(p, sizeof p, "/proc/%d/oom_score_adj", (int)pid);
    write_file(p, "0");
    return read_adj(pid, &ok) == 0 && ok ? 0 : -1;
}

static int in_keep(pid_t pid, const pid_t *keep, int nkeep) {
    for (int i = 0; i < nkeep; i++) if (keep[i] > 0 && keep[i] == pid) return 1;
    return 0;
}

static int sweep_depth(int dirfd, const pid_t *keep, int nkeep, int depth) {
    int put = 0;
    int pfd = openat(dirfd, "cgroup.procs", O_RDONLY | O_CLOEXEC);
    if (pfd >= 0) {
        FILE *f = fdopen(pfd, "r");
        if (f) {
            char line[32];
            while (fgets(line, sizeof line, f)) {
                pid_t pid = (pid_t)strtol(line, NULL, 10);
                int ok;
                if (pid > 1 && !in_keep(pid, keep, nkeep) && read_adj(pid, &ok) < 0 && ok && !cgroup_oom_zero(pid)) put++;
            }
            fclose(f);
        } else close(pfd);
    }
    if (depth >= 8) return put;                 /* session / scope / a machine's leaves: never deeper */
    int d = openat(dirfd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *dir = d >= 0 ? fdopendir(d) : NULL;
    if (!dir) { if (d >= 0) close(d); return put; }
    struct dirent *e;
    while ((e = readdir(dir))) {
        if (e->d_name[0] == '.' || e->d_type != DT_DIR) continue;
        int c = openat(dirfd, e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (c >= 0) { put += sweep_depth(c, keep, nkeep, depth + 1); close(c); }
    }
    closedir(dir);
    return put;
}

int cgroup_oom_sweep_at(int dirfd, const pid_t *keep, int nkeep) { return dirfd < 0 ? 0 : sweep_depth(dirfd, keep, nkeep, 0); }

int cgroup_service_dir(char *out, size_t n) { return service_root(out, n); }

int cgroup_oom_sweep(const pid_t *keep, int nkeep) {
    char svc[PATH_MAX];
    if (geteuid() != 0 || service_root(svc, sizeof svc)) return 0;
    int fd = open(svc, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    int put = cgroup_oom_sweep_at(fd, keep, nkeep);
    if (fd >= 0) close(fd);
    return put;
}

int app_scope_enter(const char *id) {
    char name[96];
    if (snprintf(name, sizeof name, "app-lordos-%s.scope", id) >= (int)sizeof name || !cgroup_scope_name_ok(name)) {
        fprintf(stderr, "cgroup: %s can't be an app scope\n", id);
        return -1;
    }
    /* Linux apps: memory.max (and memory.high with swap) from the RAM (cgroup_app_mem_limits), no CPU limit */
    CgroupLimits lim = { .mem_high_mb = 0, .mem_max_mb = 0, .cpu_percent = 0 };
    cgroup_app_mem_limits(cgroup_mem_total_mb(), cgroup_swap_total_mb(), &lim);
    return cgroup_enter(name, &lim);
}

/* ---- lord-sessiond side: placing a session process into its app scope ---- */

/* "0::<path>" of /proc/<pid>/cgroup, or -1. */
static int proc_cgroup(pid_t pid, char *out, size_t n) {
    char p[64], line[PATH_MAX];
    snprintf(p, sizeof p, "/proc/%d/cgroup", (int)pid);
    FILE *f = fopen(p, "re");
    if (!f) return -1;
    int r = -1;
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "0::", 3)) continue;
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        if ((size_t)snprintf(out, n, "%s", line + 3) < n) r = 0;
        break;
    }
    fclose(f);
    return r;
}

/* The executable of the peer must be a LordOS binary from bindir (lord-server, lord-media,
 * lord-doc…). A binary replaced while it runs shows up as "<path> (deleted)": still accepted. */
static int exe_trusted(pid_t pid, const char *bindir, int insecure) {
    char p[64], exe[PATH_MAX];
    snprintf(p, sizeof p, "/proc/%d/exe", (int)pid);
    ssize_t l = readlink(p, exe, sizeof exe - 1);
    if (l <= 0) return 0;
    exe[l] = 0;
    static const char del[] = " (deleted)";
    size_t el = strlen(exe);
    if (el > sizeof del - 1 && !strcmp(exe + el - (sizeof del - 1), del)) exe[el - (sizeof del - 1)] = 0;
    char *slash = strrchr(exe, '/');
    if (!slash) return 0;
    *slash = 0;
    if (strcmp(exe, bindir)) return 0;
    if (insecure) return 1;
    struct stat st;
    return stat(bindir, &st) == 0 && st.st_uid == 0 && !(st.st_mode & (S_IWGRP | S_IWOTH));
}

static void reply(int fd, const char *msg) { send(fd, msg, strlen(msg), MSG_NOSIGNAL | MSG_DONTWAIT); }

/* ---- reclaim (cgroup.h) ---- */

int cgroup_reclaim_scope_ok(const char *name) {
    static const char web[] = "app-lordos-lordos-web-", app[] = "app-lordos-";
    if (!cgroup_scope_name_ok(name) || strncmp(name, app, sizeof app - 1)) return 0;
    if (!strncmp(name, web, sizeof web - 1)) {
        /* a web app's: app-lordos-lordos-web-<app id>.scope, the id as webreg_id_ok has it (a lowercase letter or digit,
         * then those and '-', at most 40); the probe's is app-lordos-lordos-webprobe.scope, never this */
        const char *id = name + sizeof web - 1;
        size_t n = strlen(id) - 6;
        if (n < 1 || n > 40) return 0;
        for (size_t i = 0; i < n; i++)
            if (!((id[i] >= 'a' && id[i] <= 'z') || (id[i] >= '0' && id[i] <= '9') || (i && id[i] == '-'))) return 0;
        return 1;
    }
    char id[96];
    size_t n = strlen(name) - (sizeof app - 1) - 6;
    if (n < 1 || n >= sizeof id) return 0;
    memcpy(id, name + sizeof app - 1, n);
    id[n] = 0;
    /* a Linux app's (.desktop) or a Flatpak's (fp-); never a .lpk's, a machine's or one of LordOS's own helpers
     * (app_scope_reserved: lordos-rclone, lordos-cloud, lordos-rdesk, lpk-…, lordos-vm…, lordos-web…; lord-media's
     * media and studio), nor anything else named lordos-… */
    if (!strncmp(id, "fp-", 3)) return n > 3;
    /* LordOS's own helpers placed as app-lordos-<id> (lord-media's media and studio, media/helper/lm_main.c) */
    if (!strcmp(id, "media") || !strcmp(id, "studio")) return 0;
    return !app_scope_reserved(id) && strncmp(id, "lordos", 6);
}

static int zswap_on(const char *zswap) {
    return zswap && (zswap[0] == 'Y' || zswap[0] == 'y' || zswap[0] == '1');
}

long long cgroup_zram_room(const char *swaps) {
    if (!swaps) return 0;
    /* "Filename Type Size Used Priority" (KiB): the kernel fills the swap of the highest priority first, so a zram
     * device counts only ahead of every other swap (LordOS's own zram is 100, a swap file or partition -2 or so); at
     * an equal priority pages would also go to the disk */
    long long room = 0, other = LLONG_MIN, zprio[16], zfree[16];
    int nz = 0;
    for (const char *l = swaps; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        char dev[128], type[32];
        long long size = 0, used = 0, prio = 0;
        if (sscanf(l, "%127s %31s %lld %lld %lld", dev, type, &size, &used, &prio) != 5) continue;
        if (!strncmp(dev, "/dev/zram", 9) && dev[9] >= '0' && dev[9] <= '9' && !strcmp(type, "partition")) {
            if (size > 0 && used >= 0 && used <= size && nz < 16) { zprio[nz] = prio; zfree[nz] = size - used; nz++; }
        } else if (prio > other) other = prio;
    }
    for (int i = 0; i < nz; i++) if (zprio[i] > other && zfree[i] <= (LLONG_MAX >> 10) - room) room += zfree[i];
    return room << 10;
}

int cgroup_fast_swap(const char *swaps, const char *zswap) {
    if (zswap_on(zswap)) return 1;
    return cgroup_zram_room(swaps) >= CG_RECLAIM_MIN + CG_ZRAM_KEEP;
}

long long cgroup_reclaim_fit(long long amount, const char *swaps, const char *zswap) {
    if (amount <= 0) return 0;
    if (!zswap_on(zswap)) {
        long long room = cgroup_zram_room(swaps) - CG_ZRAM_KEEP;
        if (amount > room) amount = room & ~4095LL;
    }
    return amount >= CG_RECLAIM_MIN ? amount : 0;
}

long long cgroup_reclaim_amount(long long current) {
    if (current <= 0) return 0;
    long long a = current / 2;
    if (a > CG_RECLAIM_MAX) a = CG_RECLAIM_MAX;
    if (a < CG_RECLAIM_MIN) return 0;
    return a & ~4095LL;
}

int cgroup_reclaim_allow(CgReclaimLimit *l, unsigned uid, const char *name, double now) {
    if (!l || !name) return 0;
    if (l->last > 0 && now - l->last < CG_RECLAIM_GAP_S && now >= l->last) return 0;
    int slot = -1, oldest = 0;
    for (int i = 0; i < CG_RECLAIM_SLOTS; i++) {
        if (l->e[i].name[0] && l->e[i].uid == uid && !strcmp(l->e[i].name, name)) { slot = i; break; }
        if (l->e[i].at < l->e[oldest].at) oldest = i;
    }
    if (slot >= 0 && now - l->e[slot].at < CG_RECLAIM_SCOPE_GAP_S && now >= l->e[slot].at) return 0;
    if (slot < 0) slot = oldest;                   /* the slot used longest ago (an empty one has at 0) */
    l->e[slot].uid = uid;
    snprintf(l->e[slot].name, sizeof l->e[slot].name, "%s", name);
    l->e[slot].at = now;
    l->last = now;
    return 1;
}

static int read_small(const char *path, char *buf, size_t n) {
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) { buf[0] = 0; return -1; }
    ssize_t r = read(fd, buf, n - 1);
    close(fd);
    buf[r > 0 ? r : 0] = 0;
    return r > 0 ? 0 : -1;
}

static double mono_s(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + t.tv_nsec / 1e9;
}

static CgReclaimLimit reclaim_limit;
static pid_t reclaim_child = -1;
static double reclaim_started;
#define RECLAIM_WRITE_MAX_S 60          /* a write still running after this is ended (a kernel that never returns) */

#ifndef SO_PEERPIDFD
#define SO_PEERPIDFD 77
#endif
static int peer_still_there(int cfd) {
    int pidfd = -1;
    socklen_t l = sizeof pidfd;
    if (getsockopt(cfd, SOL_SOCKET, SO_PEERPIDFD, &pidfd, &l) || pidfd < 0) return 1;
    int alive = syscall(SYS_pidfd_send_signal, pidfd, 0, NULL, 0) == 0;
    close(pidfd);
    return alive;
}

/* the last reclaim's writer, reaped as soon as it ended (called with every request) */
static void reclaim_reap(void) {
    if (reclaim_child > 0 && waitpid(reclaim_child, NULL, WNOHANG) == reclaim_child) reclaim_child = -1;
}

static int reclaim_serve(int cfd, const char *svc, unsigned uid, const char *name) {
    char swaps[4096], zs[8];
    read_small(CG_PROC_SWAPS, swaps, sizeof swaps);
    read_small(CG_ZSWAP_ENABLED, zs, sizeof zs);
    if (!cgroup_fast_swap(swaps, zs)) { reply(cfd, "err no fast swap"); return -1; }
    char sess[PATH_MAX];
    if ((size_t)snprintf(sess, sizeof sess, "%s/lordos-session-%u", svc, uid) >= sizeof sess) return -1;
    int sfd = open(sess, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (sfd < 0) { reply(cfd, "err no session subtree"); return -1; }
    int dfd = openat(sfd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);   /* never made here */
    close(sfd);
    if (dfd < 0) { reply(cfd, "err no such scope"); return -1; }
    char cur[64];
    int cf = openat(dfd, "memory.current", O_RDONLY | O_CLOEXEC);
    ssize_t r = cf >= 0 ? read(cf, cur, sizeof cur - 1) : -1;
    if (cf >= 0) close(cf);
    cur[r > 0 ? r : 0] = 0;
    long long amount = cgroup_reclaim_amount(r > 0 ? atoll(cur) : 0);
    if (!amount) { close(dfd); reply(cfd, "ok 0"); return 0; }
    /* no more than the zram swap still has room for: what doesn't fit would go to the disk swap behind it */
    amount = cgroup_reclaim_fit(amount, swaps, zs);
    if (!amount) { close(dfd); reply(cfd, "err fast swap full"); return -1; }
    /* one at a time: the last write still running means busy, unless it has run too long */
    reclaim_reap();
    if (reclaim_child > 0 && mono_s() - reclaim_started > RECLAIM_WRITE_MAX_S) {
        kill(reclaim_child, SIGKILL);
        waitpid(reclaim_child, NULL, 0);
        reclaim_child = -1;
    }
    if (reclaim_child > 0) { close(dfd); reply(cfd, "err busy"); return -1; }
    if (faccessat(dfd, "memory.reclaim", W_OK, 0)) { close(dfd); reply(cfd, "err no memory.reclaim"); return -1; }
    if (!cgroup_reclaim_allow(&reclaim_limit, uid, name, mono_s())) { close(dfd); reply(cfd, "err too soon"); return -1; }
    pid_t c = fork();
    if (c < 0) { close(dfd); reply(cfd, "err fork"); return -1; }
    if (c == 0) {
        /* nothing of the placement process's but the scope's folder (not its listening socket, not the client's) */
        if (dfd > 3) syscall(SYS_close_range, 3, (unsigned)dfd - 1, 0);
        syscall(SYS_close_range, (unsigned)dfd + 1, ~0u, 0);
        /* the kernel reclaims until done or it can't (EAGAIN): either is fine */
        char v[32];
        snprintf(v, sizeof v, "%lld", amount);
        write_at(dfd, "memory.reclaim", v);
        _exit(0);
    }
    close(dfd);
    reclaim_child = c;
    reclaim_started = mono_s();
    char ok[48];
    snprintf(ok, sizeof ok, "ok %lld", amount);
    reply(cfd, ok);
    fprintf(stderr, "cgroup: reclaim of %lld MB asked for %s (session %u)\n", amount >> 20, name, uid);
    return 0;
}

/* lord-server's side */
int cgroup_reclaim_request(const char *scope, long long *bytes, char *why, size_t wn) {
    if (bytes) *bytes = 0;
    if (why && wn) why[0] = 0;
    if (!cgroup_reclaim_scope_ok(scope)) { if (why) snprintf(why, wn, "not a scope that may be reclaimed"); return -1; }
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", CGROUP_SOCK);
    if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof a)) { if (fd >= 0) close(fd); if (why) snprintf(why, wn, "no lord-sessiond"); return -1; }
    struct timeval tv = { 1, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char req[128], rep[96];
    int n = snprintf(req, sizeof req, "reclaim %s", scope);
    ssize_t r = n > 0 && n < (int)sizeof req ? send(fd, req, (size_t)n, MSG_NOSIGNAL) : -1;
    if (r == n) r = recv(fd, rep, sizeof rep - 1, 0);
    close(fd);
    if (r <= 0) { if (why) snprintf(why, wn, "no answer"); return -1; }
    rep[r] = 0;
    if (strncmp(rep, "ok", 2)) { if (why) snprintf(why, wn, "%s", !strncmp(rep, "err ", 4) ? rep + 4 : rep); return -1; }
    if (bytes) *bytes = atoll(rep + 2);
    return 0;
}

int cgroup_place_serve(int cfd, const char *bindir, int insecure) {
    reclaim_reap();
    struct ucred cr;
    socklen_t cl = sizeof cr;
    if (getsockopt(cfd, SOL_SOCKET, SO_PEERCRED, &cr, &cl) || cr.pid <= 0) { reply(cfd, "err peer"); return -1; }
    struct timeval tv = { 1, 0 };
    setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char req[256], name[96];
    ssize_t r = recv(cfd, req, sizeof req - 1, 0);
    if (r <= 0) return -1;
    req[r] = 0;
    long mh = 0, mm = 0;
    int cpu = 0, end = 0;
    int reclaim = !strncmp(req, "reclaim ", 8);
    if (reclaim) {
        /* exactly "reclaim <name>": one word, nothing after it */
        if (sscanf(req, "reclaim %95s%n", name, &end) != 1 || req[end] || !cgroup_reclaim_scope_ok(name)) { reply(cfd, "err request"); return -1; }
    } else if (sscanf(req, "enter %95s %ld %ld %d", name, &mh, &mm, &cpu) != 4 || !cgroup_scope_name_ok(name)) { reply(cfd, "err request"); return -1; }
    if (cr.uid < 1000 || cr.uid >= 60000) { reply(cfd, "err uid"); return -1; }
    /* The peer must still be in its session's «server» leaf: lord-server itself, or a child it
     * forked right before exec. A process already in an app scope (an app) can never ask. */
    char svc[PATH_MAX], want[PATH_MAX], have[PATH_MAX];
    if (service_root(svc, sizeof svc)) { reply(cfd, "err service"); return -1; }
    const char *rel = svc + strlen(CG_ROOT);
    if ((size_t)snprintf(want, sizeof want, "%s/lordos-session-%u/server", rel, (unsigned)cr.uid) >= sizeof want) return -1;
    if (proc_cgroup(cr.pid, have, sizeof have) || strcmp(have, want)) { reply(cfd, "err not in the session leaf"); return -1; }
    if (!exe_trusted(cr.pid, bindir, insecure)) { reply(cfd, "err untrusted executable"); return -1; }
    /* SO_PEERCRED's pid is the one that connected: the process the checks above read must still be that very one, not
     * a later one that got its number (the peer may have exited meanwhile). A pidfd from the connection says so (kernel
     * 6.5 and later; on an older one the pid is trusted as before) */
    if (!peer_still_there(cfd)) { reply(cfd, "err peer gone"); return -1; }
    if (reclaim) return reclaim_serve(cfd, svc, (unsigned)cr.uid, name);
    char sess[PATH_MAX];
    if ((size_t)snprintf(sess, sizeof sess, "%s/lordos-session-%u", svc, (unsigned)cr.uid) >= sizeof sess) return -1;
    int sfd = open(sess, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (sfd < 0) { reply(cfd, "err no session subtree"); return -1; }
    if (cgroup_scope_in_machines(name) && cgroup_netperm_current(CG_NETPERM_PROCS)) {
        /* (3.7) a machine's scope goes inside the machines' slice; where the slice can't be made, beside the server
         * leaf as before (both places are machines' to lord-netperm, Monitor and Sentinela) */
        int vfd = cgroup_machines_slice(sfd);
        if (vfd >= 0) { close(sfd); sfd = vfd; }
        else fprintf(stderr, "cgroup: the machines' slice of session %u: %s; %s goes beside the server leaf\n", (unsigned)cr.uid, strerror(errno), name);
    }
    if (mkdirat(sfd, name, 0755) && errno != EEXIST) { close(sfd); reply(cfd, "err mkdir"); return -1; }
    int dfd = openat(sfd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    close(sfd);
    if (dfd < 0) { reply(cfd, "err open"); return -1; }
    chown_root_dir(dfd);            /* a scope left by an older lord-sessiond may be the user's */
    char val[64];
    if (mh > 0 && mh <= CG_LIMIT_MAX_MB) { snprintf(val, sizeof val, "%ld", mh * 1024L * 1024L); write_at(dfd, "memory.high", val); }
    if (mm > 0 && mm <= CG_LIMIT_MAX_MB) { snprintf(val, sizeof val, "%ld", mm * 1024L * 1024L); write_at(dfd, "memory.max", val); }
    if (cpu > 0 && cpu <= 6400) { snprintf(val, sizeof val, "%ld 100000", (long)cpu * 1000L); write_at(dfd, "cpu.max", val); }
    /* lord-server's low OOM score (CG_SERVER_OOM_ADJ) and its floor are inherited by whatever it starts: a process
     * placed in a scope gets 0 for both, written by root and read back, before it is placed (cgroup.h, "Memory
     * protection"). Refused if that fails: the process would keep the compositor's protection. */
    if (cgroup_oom_zero(cr.pid)) { close(dfd); fprintf(stderr, "cgroup: the OOM score of pid %d: %s\n", (int)cr.pid, strerror(errno)); reply(cfd, "err oom"); return -1; }
    snprintf(val, sizeof val, "%d", (int)cr.pid);
    int w = write_at(dfd, "cgroup.procs", val);
    close(dfd);
    if (w) { reply(cfd, "err move"); return -1; }
    /* the peer is blocked waiting for this reply, so the pid cannot have been reused meanwhile */
    reply(cfd, "ok");
    return 0;
}
