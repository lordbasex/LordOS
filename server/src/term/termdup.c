/* termdup.c — see termdup.h. */
#include "termdup.h"
#include "sshmux.h"
#include "tcapture.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static int alnum(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }

static int word_ok(const char *s, size_t max, const char *extra) {
    size_t n = 0;
    if (!s || !*s || *s == '-') return 0;
    for (; *s; s++, n++) if (n >= max || !(alnum(*s) || strchr(extra, *s))) return 0;
    return 1;
}

int termdup_host_ok(const char *h) { return word_ok(h, 127, "._:-"); }
int termdup_user_ok(const char *u) { return u && (!*u || word_ok(u, 63, "._-")); }

int termdup_port_ok(const char *p) {
    if (!p) return 0;
    if (!*p) return 1;
    if (strlen(p) > 5 || *p == '0') return 0;
    long v = 0;
    for (const char *q = p; *q; q++) { if (*q < '0' || *q > '9') return 0; v = v * 10 + (*q - '0'); }
    return v >= 1 && v <= 65535;
}

int termdup_sock_ok(const char *sock, const char *dir) {
    if (!sock || !*sock) return 1;
    if (!dir || dir[0] != '/') return 0;
    size_t dl = strlen(dir);
    if (strlen(sock) >= sizeof ((struct sockaddr_un *)0)->sun_path || strncmp(sock, dir, dl) || sock[dl] != '/') return 0;
    for (const char *s = sock; *s; s++) if (!(alnum(*s) || strchr("._/-", *s))) return 0;
    if (strstr(sock, "/..") || strstr(sock, "//")) return 0;
    return sshmux_name_ok(sock + dl + 1);
}

static int put(char *line, size_t n, size_t *o, const char *w) {
    size_t l = strlen(w);
    if (*o + (*o ? 1 : 0) + l >= n) return -1;
    if (*o) line[(*o)++] = ' ';
    memcpy(line + *o, w, l + 1);
    *o += l;
    return 0;
}

int termdup_line(const TermDup *d, const char *dir, char *line, size_t n) {
    if (!line || !n) return -1;
    line[0] = 0;
    if (!d || !termdup_host_ok(d->host) || !termdup_user_ok(d->user) || !termdup_port_ok(d->port) || !termdup_sock_ok(d->sock, dir))
        return -1;
    size_t o = 0;
    int rc = put(line, n, &o, "ssh");
    if (d->sock[0]) {
        rc |= put(line, n, &o, "-S");
        rc |= put(line, n, &o, d->sock);
        rc |= put(line, n, &o, "-o");
        rc |= put(line, n, &o, "ControlMaster=no");
    }
    if (d->port[0]) { rc |= put(line, n, &o, "-p"); rc |= put(line, n, &o, d->port); }
    if (d->user[0]) { rc |= put(line, n, &o, "-l"); rc |= put(line, n, &o, d->user); }
    rc |= put(line, n, &o, "--");
    rc |= put(line, n, &o, d->host);
    if (rc) { line[0] = 0; return -1; }
    return 0;
}

/* ---- the foreground ssh, from /proc ---- */

static ssize_t read_file(const char *path, char *buf, size_t n) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t r = read(fd, buf, n - 1);
    close(fd);
    if (r < 0) return -1;
    buf[r] = 0;
    return r;
}

static pid_t parent_of(pid_t pid) {
    char path[64], buf[512];
    snprintf(path, sizeof path, "/proc/%d/stat", (int)pid);
    if (read_file(path, buf, sizeof buf) <= 0) return -1;
    const char *p = strrchr(buf, ')');            /* the name may hold spaces and parentheses */
    int ppid = -1;
    char state;
    if (!p || sscanf(p + 1, " %c %d", &state, &ppid) != 2) return -1;
    return ppid;
}

/* the socket's master answers: its pid in *master */
static int ask(const char *path, int timeout_ms, pid_t *master) {
    Mux m;
    if (mux_connect(&m, path, timeout_ms)) return -1;
    *master = m.master;
    mux_close(&m);
    return *master > 0 ? 0 : -1;
}

/* the master of the foreground ssh: a socket named <%C>-<pid> by a shell between fg and the tab's login shell */
static int own_master(pid_t shell, pid_t fg, const char *dir, int timeout_ms, TermDup *d) {
    pid_t chain[16];
    int nc = 0, reached = 0;
    for (pid_t p = fg; p > 1 && nc < 16; p = parent_of(p)) {
        chain[nc++] = p;
        if (p == shell) { reached = 1; break; }
    }
    if (!reached) return -1;                      /* not a process of this tab */
    struct stat st, ds;
    if (lstat(dir, &st) || !S_ISDIR(st.st_mode) || st.st_uid != getuid() || (st.st_mode & 077)) return -1;
    int dfd = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dfd < 0) return -1;
    if (fstat(dfd, &ds) || ds.st_dev != st.st_dev || ds.st_ino != st.st_ino) { close(dfd); return -1; }
    DIR *dp = fdopendir(dfd);
    if (!dp) { close(dfd); return -1; }
    struct dirent *e;
    int asked = 0, looked = 0, found = -1;
    while (found < 0 && asked < 4 && looked < 4096 && (e = readdir(dp))) {
        if (e->d_name[0] == '.') continue;
        looked++;
        if (!sshmux_name_ok(e->d_name)) continue;
        long pid = strtol(strrchr(e->d_name, '-') + 1, NULL, 10);
        int ours = 0;
        for (int i = 0; i < nc && !ours; i++) ours = chain[i] == pid;
        if (!ours) continue;
        char p[sizeof ((struct sockaddr_un *)0)->sun_path];
        if ((size_t)snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= sizeof p) continue;
        if (fstatat(dfd, e->d_name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISSOCK(st.st_mode) || st.st_uid != getuid()) continue;
        asked++;
        pid_t master = 0;
        if (!ask(p, timeout_ms, &master) && master == fg && termdup_sock_ok(p, dir)) {
            snprintf(d->sock, sizeof d->sock, "%s", p);
            d->master = master;
            found = 0;
        }
    }
    closedir(dp);
    return found;
}

int termdup_find(pid_t shell, pid_t fg, const char *dir, int timeout_ms, TermDup *d) {
    memset(d, 0, sizeof *d);
    if (shell <= 0 || fg <= 0 || fg == shell) return -1;
    char path[64], exe[512], buf[4096];
    snprintf(path, sizeof path, "/proc/%d/exe", (int)fg);
    ssize_t n = readlink(path, exe, sizeof exe - 1);
    if (n <= 0) return -1;
    exe[n] = 0;
    const char *base = strrchr(exe, '/');
    struct stat xs;
    /* only a real ssh, whatever its argv[0] says: an installed one (root's, written by nobody else) */
    if (strcmp(base ? base + 1 : exe, "ssh") || stat(path, &xs) || !S_ISREG(xs.st_mode) || xs.st_uid != 0 || (xs.st_mode & 022)) return -1;
    snprintf(path, sizeof path, "/proc/%d/cmdline", (int)fg);
    ssize_t r = read_file(path, buf, sizeof buf);
    if (r <= 0) return -1;
    const char *argv[64];
    int argc = 0;
    for (ssize_t i = 0; i < r && argc < 64; i += (ssize_t)strlen(buf + i) + 1) argv[argc++] = buf + i;
    TcapTarget t;
    if (tcap_target(argv, argc, NULL, &t) || t.kind != TK_SSH || strcmp(t.program, "ssh")) return -1;
    if (!termdup_host_ok(t.host) || !termdup_user_ok(t.user) || !termdup_port_ok(t.port)) return -1;
    snprintf(d->host, sizeof d->host, "%s", t.host);
    snprintf(d->user, sizeof d->user, "%s", t.user);
    snprintf(d->port, sizeof d->port, "%s", t.port);
    if (!dir) return 0;
    /* a duplicated tab's ssh: the socket it was given with -S (a mux client: the master is the first tab's ssh) */
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--")) break;
        const char *sock = !strcmp(argv[i], "-S") && i + 1 < argc ? argv[i + 1] : !strncmp(argv[i], "-S", 2) && argv[i][2] ? argv[i] + 2 : NULL;
        if (!sock) continue;
        pid_t master = 0;
        if (termdup_sock_ok(sock, dir) && sock[0] && !ask(sock, timeout_ms, &master)) {
            snprintf(d->sock, sizeof d->sock, "%s", sock);
            d->master = master;
        }
        return 0;
    }
    own_master(shell, fg, dir, timeout_ms, d);
    return 0;
}
