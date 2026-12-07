/* cgsup.c — lord-sessiond's cgroup placement service (see sec/cgroup.h, docs/PRIVACY.md).
 *
 * A small root child of lord-sessiond listens on /run/lordos/cgroup.sock. lord-server (and the
 * children it forks right before exec: Linux apps, .lpk apps, lord-media, lord-doc…) ask it to be
 * placed into their app scope. The scopes and their cgroup.procs are root-owned, so a process of
 * the user can never move itself out of its scope. The child runs serially with short timeouts
 * and dies with its parent (PR_SET_PDEATHSIG): a lord-sessiond restart starts a fresh one.
 *
 * It also keeps the compositor's low OOM score from spreading (sec/cgroup.h, "Memory protection of the desktop"):
 * after each request and every second it puts back to 0, as root, every process of the lordos.service tree whose
 * score is negative, except the lord-server pids lord-sessiond started (rd_shared: the sessions and the login screen),
 * and only while that pid still runs lord-server (or, between the score's write and the exec, lord-sessiond's own
 * binary). */
#include "sessiond.h"
#include "../sec/cgroup.h"
#include "../sec/memguard.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static pid_t cg_pid = -1;
static double cg_restart_at;

/* 1 if pid's executable is one of the two (a binary replaced while it runs reads "<path> (deleted)") */
static int exe_is(pid_t pid, const char *a, const char *b) {
    char p[48], exe[PATH_MAX];
    snprintf(p, sizeof p, "/proc/%d/exe", (int)pid);
    ssize_t l = readlink(p, exe, sizeof exe - 1);
    if (l <= 0) return 0;
    exe[l] = 0;
    static const char del[] = " (deleted)";
    size_t el = strlen(exe);
    if (el > sizeof del - 1 && !strcmp(exe + el - (sizeof del - 1), del)) exe[el - (sizeof del - 1)] = 0;
    return (a[0] && !strcmp(exe, a)) || (b[0] && !strcmp(exe, b));
}

static void oom_sweep(const char *server_exe, const char *self_exe) {
    pid_t keep[SD_MAX_SESSIONS + 1];
    int n = 0;
    rd_lock();
    for (int i = 0; i < SD_MAX_SESSIONS; i++) if (rd_shared->sessions[i].pid > 1) keep[n++] = rd_shared->sessions[i].pid;
    if (rd_shared->greeter_pid > 1) keep[n++] = rd_shared->greeter_pid;
    rd_unlock();
    int m = 0;
    for (int i = 0; i < n; i++) if (exe_is(keep[i], server_exe, self_exe)) keep[m++] = keep[i];
    int put = cgroup_oom_sweep(keep, m);
    if (put) sd_log("cgroup: %d process(es) had the compositor's OOM score; put back to 0", put);
}

/* ---- the memory pressure guard (sec/memguard.h; off unless MG_CONF says "on") ---- */

#define MG_MAX 8
static struct { unsigned uid; int fd; } mg_trig[MG_MAX];
static int mg_n, mg_locked;
static double mg_last_kill;

static double mono_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void mg_close_all(void) {
    for (int i = 0; i < mg_n; i++) close(mg_trig[i].fd);
    mg_n = 0;
}

/* a PSI trigger on each session's «server» leaf that has none yet; triggers of gone sessions closed */
static void mg_refresh(void) {
    if (!mg_conf_on(MG_CONF)) { if (mg_n) { mg_close_all(); sd_log("memory guard: off"); } return; }
    if (!mg_locked) { mg_locked = !mlockall(MCL_CURRENT | MCL_FUTURE); }   /* it must not wait in reclaim itself */
    char svc[PATH_MAX];
    if (cgroup_service_dir(svc, sizeof svc)) return;
    DIR *d = opendir(svc);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        unsigned uid;
        char tail;
        if (sscanf(e->d_name, "lordos-session-%u%c", &uid, &tail) != 1) continue;
        int have = 0;
        for (int i = 0; i < mg_n; i++) if (mg_trig[i].uid == uid) have = 1;
        if (have || mg_n >= MG_MAX) continue;
        char p[PATH_MAX + 64], spec[64];
        snprintf(p, sizeof p, "%s/lordos-session-%u/server/memory.pressure", svc, uid);
        int fd = open(p, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        int n = snprintf(spec, sizeof spec, "some %d %d", MG_TRIGGER_STALL_US, MG_TRIGGER_WINDOW_US);
        if (fd >= 0 && write(fd, spec, (size_t)n + 1) == n + 1) {
            mg_trig[mg_n].uid = uid;
            mg_trig[mg_n++].fd = fd;
            sd_log("memory guard: watching session %u's compositor", uid);
        } else if (fd >= 0) close(fd);
    }
    if (d) closedir(d);
}

/* the compositor of session uid waited on memory: end the largest Linux app process of that session, if it is time */
static void mg_fired(unsigned uid) {
    long avail = -1, total = 0;
    double now = mono_s();
    if (mg_meminfo(&avail, &total) || !mg_should_act(now, mg_last_kill, avail, total)) return;
    char svc[PATH_MAX], p[PATH_MAX + 32];
    if (cgroup_service_dir(svc, sizeof svc)) return;
    snprintf(p, sizeof p, "%s/lordos-session-%u", svc, uid);
    int sfd = open(p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    MgVictim v;
    int found = sfd >= 0 && !mg_pick(sfd, &v);
    if (sfd >= 0) close(sfd);
    if (!found) { sd_log("memory guard: session %u's compositor waits on memory (%ld MB available), no app to end", uid, avail / 1024); mg_last_kill = now; return; }
    if (mg_kill(&v)) return;
    mg_last_kill = now;
    sd_log("memory guard: session %u's compositor waited on memory (%ld MB available): ended %s (pid %d, %s, %ld MB)", uid, avail / 1024, v.comm, (int)v.pid, v.app, v.rss_mb);
    mg_record(MG_DIR, uid, &v, (long)time(NULL));
}

static void serve(void) {
    syscall(SYS_close_range, 3, ~0u, 0);        /* no monitor fds, no worker sockets */
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    signal(SIGTERM, SIG_DFL);
    signal(SIGHUP, SIG_DFL);
    if (getppid() == 1) _exit(0);
    char bindir[512];
    snprintf(bindir, sizeof bindir, "%s", rd_conf.server);
    char *slash = strrchr(bindir, '/');
    if (!slash) _exit(1);
    *slash = 0;
    char real[PATH_MAX];
    if (realpath(bindir, real) && strlen(real) < sizeof bindir) memcpy(bindir, real, strlen(real) + 1);
    int lfd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", CGROUP_SOCK);
    unlink(CGROUP_SOCK);
    mode_t old = umask(0);
    int ok = lfd >= 0 && !bind(lfd, (struct sockaddr *)&a, sizeof a) && !listen(lfd, 32);
    umask(old);
    if (!ok) { sd_log("cgroup: could not listen on %s: %s", CGROUP_SOCK, strerror(errno)); _exit(1); }
    chmod(CGROUP_SOCK, 0666);                   /* anyone may ask; SO_PEERCRED decides */
    sd_log("cgroup: root-owned scopes (service on %s, binaries from %s)", CGROUP_SOCK, bindir);
    char server_exe[PATH_MAX], self_exe[PATH_MAX];
    if (!realpath(rd_conf.server, server_exe)) snprintf(server_exe, sizeof server_exe, "%s", rd_conf.server);
    ssize_t sl = readlink("/proc/self/exe", self_exe, sizeof self_exe - 1);
    self_exe[sl > 0 ? sl : 0] = 0;
    for (;;) {
        mg_refresh();
        struct pollfd pf[1 + MG_MAX];
        pf[0] = (struct pollfd){ lfd, POLLIN, 0 };
        for (int i = 0; i < mg_n; i++) pf[1 + i] = (struct pollfd){ mg_trig[i].fd, POLLPRI, 0 };
        int n = poll(pf, (nfds_t)(1 + mg_n), 1000);
        if (n < 0 && errno != EINTR) _exit(1);
        if (n > 0 && (pf[0].revents & POLLIN)) {
            int c = accept4(lfd, NULL, NULL, SOCK_CLOEXEC);
            if (c < 0 && errno != EINTR && errno != EAGAIN && errno != ECONNABORTED) _exit(1);
            if (c >= 0) { cgroup_place_serve(c, bindir, rd_conf.insecure_dev); close(c); }
        }
        for (int i = n > 0 ? 0 : mg_n; i < mg_n; i++) {
            if (pf[1 + i].revents & (POLLERR | POLLNVAL | POLLHUP)) {       /* the session is gone */
                close(mg_trig[i].fd);
                mg_trig[i] = mg_trig[--mg_n];
                pf[1 + i] = pf[1 + mg_n];
                i--;
                continue;
            }
            if (pf[1 + i].revents & POLLPRI) mg_fired(mg_trig[i].uid);
        }
        oom_sweep(server_exe, self_exe);
    }
}

void sd_cgroup_start(void) {
    pid_t p = fork();
    if (p == 0) { serve(); _exit(0); }
    cg_pid = p;
}

int sd_cgroup_reaped(pid_t pid, int status) {
    (void)status;
    if (pid != cg_pid) return 0;
    cg_pid = -1;
    cg_restart_at = rd_now() + 1;
    return 1;
}

void sd_cgroup_tick(void) {
    if (cg_pid < 0 && cg_restart_at > 0 && rd_now() >= cg_restart_at) { cg_restart_at = 0; sd_cgroup_start(); }
}
