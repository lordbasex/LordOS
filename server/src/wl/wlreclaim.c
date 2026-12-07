/* wlreclaim.c — lord-server asks lord-sessiond for a memory reclaim of an app scope out of sight for long (wlreclaim.h).
 *
 * Once a minute, and only in a lord-sessiond session on a computer whose swap is fast (cgroup_fast_swap: zram or zswap;
 * lord-sessiond checks again): every Wayland toplevel (wl_toplevels) is put to its app scope by its client's pid
 * (/proc/<pid>/cgroup, a scope directly in this session's folder that cgroup_reclaim_scope_ok accepts: a web app's or a
 * Linux app's; lord-server's own, helpers, .lpk apps and machines never). rcplan.h keeps when each scope was last in
 * sight. A scope that plays audio or records (snd_busy, by the stream's application.process.id; a WebKit web process's
 * stream holds every web app, as its pid is its sandbox's own; a Flatpak's stream, whose pid is its own namespace's, is
 * not recognized: its scope may be reclaimed while it plays, which takes its coldest pages only), or one of whose processes has a camera (/dev/video<N>) or a sound device (in /dev/snd) open,
 * counts as in sight. One out of sight for CG_RECLAIM_HIDDEN_S is asked for once ("reclaim <scope>"), then again only
 * after it was in sight. Nothing reaches the app: the kernel moves its coldest pages to the (fast) swap; a page it
 * touches again comes back. Each answer is one line in lord-server's log. */
#include "wlreclaim.h"
#include "rcplan.h"
#include "wl.h"
#include "../sec/cgroup.h"
#include "../sound/snd.h"

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define TICK_MS 60000.0
#define MAX_TOPS 256

static RcPlan plan;
static double last_tick = -1e12;

static int read_text(const char *path, char *buf, size_t n) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) { buf[0] = 0; return -1; }
    ssize_t r = read(fd, buf, n - 1);
    close(fd);
    buf[r > 0 ? r : 0] = 0;
    return r > 0 ? 0 : -1;
}

/* this session's folder relative to /sys/fs/cgroup: lord-server's own cgroup without its "/server" leaf */
static int session_base(char *out, size_t n) {
    const char *self = cgroup_self();
    size_t l = strlen(self);
    if (l < 8 || strcmp(self + l - 7, "/server") || l - 7 >= n) return -1;
    memcpy(out, self, l - 7);
    out[l - 7] = 0;
    return 0;
}

/* pid's app scope in this session, or -1 */
static int scope_of(int pid, const char *base, char *name, size_t n) {
    char p[64], line[PATH_MAX];
    snprintf(p, sizeof p, "/proc/%d/cgroup", pid);
    if (read_text(p, line, sizeof line)) return -1;
    if (strncmp(line, "0::", 3)) return -1;
    char *path = line + 3;
    path[strcspn(path, "\n")] = 0;
    size_t bl = strlen(base);
    if (strncmp(path, base, bl) || path[bl] != '/') return -1;
    const char *leaf = path + bl + 1;
    if (strchr(leaf, '/') || !cgroup_reclaim_scope_ok(leaf) || strlen(leaf) >= n) return -1;
    snprintf(name, n, "%s", leaf);
    return 0;
}

/* one of the scope's processes holds a camera or a sound device (a process whose fds can't be read is skipped) */
static int holds_device(const char *base, const char *name) {
    char p[PATH_MAX], procs[8192];
    if ((size_t)snprintf(p, sizeof p, "/sys/fs/cgroup%s/%s/cgroup.procs", base, name) >= sizeof p || read_text(p, procs, sizeof procs)) return 0;
    for (char *l = strtok(procs, "\n"); l; l = strtok(NULL, "\n")) {
        int pid = atoi(l);
        if (pid <= 1) continue;
        char fdd[64];
        snprintf(fdd, sizeof fdd, "/proc/%d/fd", pid);
        DIR *d = opendir(fdd);
        if (!d) continue;
        struct dirent *e;
        int held = 0;
        while (!held && (e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            char lp[64 + 256 + 2], tgt[256];
            snprintf(lp, sizeof lp, "%s/%s", fdd, e->d_name);
            ssize_t k = readlink(lp, tgt, sizeof tgt - 1);
            if (k <= 0) continue;
            tgt[k] = 0;
            held = !strncmp(tgt, "/dev/video", 10) || !strncmp(tgt, "/dev/snd/", 9);
        }
        closedir(d);
        if (held) return 1;
    }
    return 0;
}

static int scope_exists(const char *base, const char *name) {
    char p[PATH_MAX];
    struct stat st;
    return (size_t)snprintf(p, sizeof p, "/sys/fs/cgroup%s/%s", base, name) < sizeof p && !stat(p, &st) && S_ISDIR(st.st_mode);
}

void wlreclaim_tick(double now_ms) {
    if (now_ms - last_tick < TICK_MS) return;
    last_tick = now_ms;
    if (!getenv("LORDOS_SESSIOND")) return;          /* development: no lord-sessiond to ask */
    char swaps[4096], zs[8], base[PATH_MAX];
    read_text(CG_PROC_SWAPS, swaps, sizeof swaps);
    read_text(CG_ZSWAP_ENABLED, zs, sizeof zs);
    if (!cgroup_fast_swap(swaps, zs) || session_base(base, sizeof base)) return;
    double now = now_ms / 1000.0;
    static WlTopInfo tops[MAX_TOPS];
    int n = wl_toplevels(tops, MAX_TOPS);
    rcplan_begin(&plan);
    char name[RCPLAN_NAME];
    for (int i = 0; i < n; i++)
        if (!scope_of(tops[i].pid, base, name, sizeof name)) rcplan_seen(&plan, name, !tops[i].hidden, now);
    SndBusy busy[64];
    int nb = snd_busy(busy, 64);
    for (int i = 0; i < nb; i++) {
        if (busy[i].webkit) {
            for (int k = 0; k < plan.n; k++)
                if (!strncmp(plan.s[k].name, "app-lordos-lordos-web-", 22)) rcplan_hold(&plan, plan.s[k].name, now);
        } else if (busy[i].pid > 1 && !scope_of((int)busy[i].pid, base, name, sizeof name)) rcplan_hold(&plan, name, now);
    }
    for (int k = plan.n - 1; k >= 0; k--)
        if (!scope_exists(base, plan.s[k].name)) rcplan_forget(&plan, plan.s[k].name);
    const char *due = rcplan_due(&plan, now, CG_RECLAIM_HIDDEN_S);
    if (!due) return;
    char scope[RCPLAN_NAME];
    snprintf(scope, sizeof scope, "%s", due);
    if (holds_device(base, scope)) { rcplan_hold(&plan, scope, now); return; }
    long long bytes = 0;
    char why[96];
    if (cgroup_reclaim_request(scope, &bytes, why, sizeof why)) {
        fprintf(stderr, "reclaim: %s not reclaimed: %s\n", scope, why);
        if (!strcmp(why, "busy") || !strcmp(why, "too soon")) rcplan_again(&plan, scope);
        return;
    }
    fprintf(stderr, "reclaim: %s out of sight %d min: %lld MB asked back\n", scope, CG_RECLAIM_HIDDEN_S / 60, bytes >> 20);
}
