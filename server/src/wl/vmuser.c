/* vmuser.c — VMware's clipboard agent for a LordOS guest (see vmuser.h; GitHub #76).
 *
 * Off by default. Only when settings.json "vmwareClipboard" is true (read here, in C), DMI's sys_vendor is exactly
 * "VMware, Inc." (read here, never a value from JS) and /usr/bin/vmware-user-suid-wrapper is a regular file of
 * root's that its group and others can't write, lord-server runs that fixed path, with no arguments and a fixed
 * environment (HOME, XDG_RUNTIME_DIR, DISPLAY, XAUTHORITY, PATH, LANG: no XDG_SESSION_TYPE, so the wrapper opens no
 * /dev/uinput), outside the apps' sandbox: the wrapper is setuid root (it opens vmblock for drag and drop), so
 * no_new_privs can't be set on it. Nothing from JS reaches the path, its arguments or its environment.
 *
 * The keeper. The wrapper forks the agent (/usr/bin/vmtoolsd -n vmusr) and exits at once, so lord-server can't
 * know the agent's pid from fork(). A forked copy of lord-server that never execs, the keeper, starts it instead:
 * it enters lordos-vmware-user.scope, becomes a child subreaper (PR_SET_CHILD_SUBREAPER) and forks the wrapper in
 * its own process group. When the wrapper exits, the agent is reparented to the keeper, and only the wrapper's
 * descendants can be: so "its parent is the keeper lord-server holds a pidfd of" says the process is the one
 * lord-server started. The keeper stays non-dumpable (as lord-server: nobody of the session can ptrace it to
 * fork something else), reaps its children, stops them (SIGTERM, then SIGKILL after 3 s) when lord-server asks or
 * dies (PR_SET_PDEATHSIG), and exits when none is left. Its output and the agent's go to vmware-user.log in the
 * user's log folder.
 *
 * Why the parent and not only /proc/<pid>/exe: the agent is started through a setuid program, so it is not
 * dumpable; its exe and root links (and dndg_pid_sandboxed) can't be read by lord-server at all. Those checks are
 * still made: an exe that can be read must be /usr/bin/vmtoolsd and a process that can be looked at must not be
 * sandboxed; one that can't be read passes only because the parent check already holds (vmgate.h).
 *
 * Once per session: started when the session begins with the setting on, or when the person turns it on; if the
 * agent exits on its own it is not started again until the setting is turned off and on (or the next session).
 * Turned off: xwm.c stops answering at once (every answer asks vmuser_requestor_ok, which reads the setting),
 * LordOS stops holding CLIPBOARD for it and the agent is stopped. See docs/WAYLAND.md, "VMware Tools". */
#include "vmuser.h"
#include "vmgate.h"
#include "dndgate.h"
#include "xwayland.h"
#include "../lordlog.h"
#include "../sec/cgroup.h"
#include "../sec/json.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-server-core.h>

struct wl_display *wl__display(void);

#define SETTINGS_READ_MAX (4u << 20)
#define KEY "vmwareClipboard"

static struct {
    int inited, guest, enabled;
    pid_t keeper;                       /* the keeper's pid, 0 if none is alive */
    int pidfd;
    int stop_asked;                     /* the setting was turned off: the keeper was told to stop */
    struct wl_event_source *pev;
} V = { .pidfd = -1 };

static void start(void);

static int read_small_fd(int fd, char *buf, size_t n) {
    size_t got = 0;
    while (got < n) {
        ssize_t r = read(fd, buf + got, n - got);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        got += (size_t)r;
    }
    return (int)got;
}

static int read_dmi(void) {
    char buf[64];
    int fd = open("/sys/class/dmi/id/sys_vendor", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    int n = read_small_fd(fd, buf, sizeof buf);
    close(fd);
    return n > 0 && vmg_dmi_vmware(buf, (size_t)n);
}

/* "vmwareClipboard" in the settings' text: 1 only for a JSON object whose member is the literal true. Anything
 * else (missing, not a boolean, text that isn't JSON) is off. */
static int setting_in(const char *json, size_t len) {
    if (!json || !len || !memmem(json, len, KEY, sizeof KEY - 1)) return 0;
    JDoc doc;
    if (json_parse(json, len, &doc, NULL, 0)) return 0;
    const JVal *v = doc.root && doc.root->type == J_OBJ ? json_get(doc.root, KEY) : NULL;
    int on = v && v->type == J_BOOL && v->num == 1;
    json_free(&doc);
    return on;
}

static int setting_from_file(void) {
    struct passwd *pw = getpwuid(getuid());
    char path[PATH_MAX];
    if (!pw || !pw->pw_dir || (size_t)snprintf(path, sizeof path, "%s/.config/lordos/settings.json", pw->pw_dir) >= sizeof path) return 0;
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return 0;
    char *text = malloc(SETTINGS_READ_MAX);
    int n = text ? read_small_fd(fd, text, SETTINGS_READ_MAX) : 0;
    close(fd);
    int on = n > 0 && (size_t)n < SETTINGS_READ_MAX && setting_in(text, (size_t)n);
    free(text);
    return on;
}

static int wrapper_ok(void) {
    struct stat st;
    return !stat(VMG_WRAPPER, &st) && vmg_root_binary(st.st_mode, st.st_uid);
}

/* the keeper is alive: its pidfd isn't readable yet */
static int alive(void) {
    if (V.keeper <= 0 || V.pidfd < 0) return 0;
    struct pollfd p = { V.pidfd, POLLIN, 0 };
    return poll(&p, 1, 0) == 0;
}

static void reaped(void) {
    int st = 0;
    if (V.keeper > 0 && waitpid(V.keeper, &st, WNOHANG) == 0) return;      /* not yet */
    if (V.pev) { wl_event_source_remove(V.pev); V.pev = NULL; }
    if (V.pidfd >= 0) { close(V.pidfd); V.pidfd = -1; }
    if (V.keeper > 0) fprintf(stderr, "vmware: the clipboard agent ended (%s %d)%s\n",
                              WIFSIGNALED(st) ? "signal" : "status", WIFSIGNALED(st) ? WTERMSIG(st) : WEXITSTATUS(st),
                              V.stop_asked ? "" : "; not started again until the setting is turned off and on");
    V.keeper = 0;
    /* turned off and on again before the old one had stopped: the new start waited for this */
    int again = V.stop_asked && V.enabled;
    V.stop_asked = 0;
    if (again) start();
}

static int on_pidfd(int fd, uint32_t mask, void *data) {
    (void)fd; (void)mask; (void)data;
    reaped();
    return 0;
}

/* ---- the keeper (a forked copy of lord-server, never execs; only async-signal-safe calls after fork) ---- */

/* Its children (the wrapper, then the agent and any orphan reparented to it): the kernel's list of them. Only without
 * that list (CONFIG_PROC_CHILDREN), the wrapper's process group, which the agent shares. */
static void kill_children(int sig, pid_t group) {
    char buf[512];
    int fd = open("/proc/thread-self/children", O_RDONLY | O_CLOEXEC);     /* the keeper has one thread */
    if (fd < 0) { if (group > 0) kill(-group, sig); return; }
    int n = read_small_fd(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0) return;
    buf[n] = 0;
    long v = 0;
    int in = 0;
    for (char *c = buf; ; c++) {
        if (*c >= '0' && *c <= '9') { v = v * 10 + (*c - '0'); in = 1; if (v > INT_MAX) return; continue; }
        if (in && v > 0) kill((pid_t)v, sig);
        v = 0; in = 0;
        if (!*c) break;
    }
}

static void say(const char *m) { if (write(2, m, strlen(m)) < 0) {} }

static void __attribute__((noreturn)) keeper(pid_t parent, int logfd, char *const envp[], int managed) {
    sigset_t all;
    sigfillset(&all);
    sigprocmask(SIG_SETMASK, &all, NULL);
    for (int s = 1; s < 32; s++) if (s != SIGKILL && s != SIGSTOP) signal(s, SIG_DFL);
    setsid();
    prctl(PR_SET_PDEATHSIG, SIGTERM, 0, 0, 0);
    if (getppid() != parent) _exit(0);                      /* lord-server is already gone */
    int null = open("/dev/null", O_RDWR | O_CLOEXEC);
    if (null < 0) _exit(126);
    dup2(null, 0);
    dup2(logfd >= 0 ? logfd : null, 1);
    dup2(logfd >= 0 ? logfd : null, 2);
    syscall(SYS_close_range, 3, ~0u, 0);
    /* its own scope: never lord-server's (the firewall and the Monitor tell it apart) */
    CgroupLimits lim = { 0, 0, 0 };
    if (cgroup_enter(VMG_SCOPE, &lim) && managed) { say("vmware: could not enter " VMG_SCOPE ": not started\n"); _exit(126); }
    if (prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0)) { say("vmware: no child subreaper: not started\n"); _exit(126); }
    pid_t w = fork();
    if (w == 0) {
        setpgid(0, 0);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        char *argv[] = { "vmware-user-suid-wrapper", NULL };
        execve(VMG_WRAPPER, argv, envp);
        say("vmware: could not run " VMG_WRAPPER "\n");
        _exit(127);
    }
    if (w < 0) _exit(126);
    setpgid(w, w);
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGCHLD); sigaddset(&set, SIGTERM); sigaddset(&set, SIGINT); sigaddset(&set, SIGHUP); sigaddset(&set, SIGALRM);
    int stopping = 0;
    for (;;) {
        siginfo_t si;
        int s = sigwaitinfo(&set, &si);
        if (s == SIGCHLD) {
            pid_t r;
            while ((r = waitpid(-1, NULL, WNOHANG)) > 0) {}
            if (r < 0 && errno == ECHILD) _exit(0);         /* no wrapper, no agent: done */
            if (stopping) kill_children(SIGTERM, w);        /* one reparented to it meanwhile */
        } else if (s == SIGTERM || s == SIGINT || s == SIGHUP) {
            kill_children(SIGTERM, w);
            if (!stopping) alarm(3);
            stopping = 1;
        } else if (s == SIGALRM) {
            kill_children(SIGKILL, w);
            alarm(1);
        }
    }
}

static void start(void) {
    const char *disp = xwl_display();
    if (!vmg_may_start(V.enabled, V.guest, wrapper_ok(), disp && *disp, alive())) return;
    if (V.keeper > 0) { V.stop_asked = 0; reaped(); }       /* an old one, already gone: this start replaces it */
    char e_home[PATH_MAX + 8], e_rt[PATH_MAX + 24], e_disp[32], e_xa[PATH_MAX + 16];
    struct passwd *pw = getpwuid(getuid());
    const char *home = pw && pw->pw_dir ? pw->pw_dir : "/";
    const char *rt = getenv("XDG_RUNTIME_DIR"), *xa = getenv("XAUTHORITY");
    snprintf(e_home, sizeof e_home, "HOME=%s", home);
    snprintf(e_rt, sizeof e_rt, "XDG_RUNTIME_DIR=%s", rt && rt[0] == '/' ? rt : "/tmp");
    snprintf(e_disp, sizeof e_disp, "DISPLAY=%s", disp);
    int with_xa = xa && xa[0] == '/' && strlen(xa) < PATH_MAX;
    if (with_xa) snprintf(e_xa, sizeof e_xa, "XAUTHORITY=%s", xa);
    char *envp[] = { e_home, e_rt, e_disp, "PATH=/usr/bin:/bin", "LANG=C.UTF-8", with_xa ? e_xa : NULL, NULL };
    int logfd = -1;
    char lp[PATH_MAX];
    if (!lordlog_path(NULL, "vmware-user", lp, sizeof lp)) {
        logfd = lordlog_open(lp);
        lordlog_write(logfd, "INFO", "vmware", "starting %s for the clipboard with the VMware host (DISPLAY %s)", VMG_WRAPPER, disp);
    }
    int managed = getenv("LORDOS_SESSIOND") != NULL;
    pid_t parent = getpid();
    pid_t pid = fork();
    if (pid == 0) keeper(parent, logfd, envp, managed);
    if (logfd >= 0) close(logfd);
    if (pid < 0) { fprintf(stderr, "vmware: could not start the clipboard agent: %s\n", strerror(errno)); return; }
    V.keeper = pid;
    V.pidfd = (int)syscall(SYS_pidfd_open, pid, 0);
    struct wl_display *dpy = wl__display();
    if (V.pidfd < 0 || !dpy) {
        /* without a pidfd the keeper's pid could be reused unseen: it isn't trusted, so it is stopped */
        kill(pid, SIGTERM);
        waitpid(pid, NULL, 0);
        if (V.pidfd >= 0) { close(V.pidfd); V.pidfd = -1; }
        V.keeper = 0;
        fprintf(stderr, "vmware: no pidfd: the clipboard agent is not started\n");
        return;
    }
    V.pev = wl_event_loop_add_fd(wl_display_get_event_loop(dpy), V.pidfd, WL_EVENT_READABLE, on_pidfd, NULL);
    fprintf(stderr, "vmware: clipboard agent started (keeper pid %d, %s)\n", (int)pid, VMG_WRAPPER);
}

static void stop_agent(void) {
    if (V.keeper <= 0) return;
    if (alive()) {
        if (syscall(SYS_pidfd_send_signal, V.pidfd, SIGTERM, NULL, 0)) kill(V.keeper, SIGTERM);
        V.stop_asked = 1;
        fprintf(stderr, "vmware: stopping the clipboard agent (the setting is off)\n");
    }
}

void vmuser_init(void) {
    if (V.inited) return;
    V.inited = 1;
    V.guest = read_dmi();
    if (!V.guest) return;                                   /* nothing else, ever, outside a VMware guest */
    V.enabled = setting_from_file();
    fprintf(stderr, "vmware: a VMware guest; sharing the clipboard with the host is %s%s\n", V.enabled ? "on" : "off",
            wrapper_ok() ? "" : " (open-vm-tools-desktop's wrapper is missing or not root's)");
    start();
}

void vmuser_stop(void) {
    if (V.keeper <= 0) return;
    if (alive()) {
        syscall(SYS_pidfd_send_signal, V.pidfd, SIGTERM, NULL, 0);
        for (int i = 0; i < 20 && waitpid(V.keeper, NULL, WNOHANG) == 0; i++) usleep(10000);
    }
    if (V.pev) { wl_event_source_remove(V.pev); V.pev = NULL; }
    if (V.pidfd >= 0) { close(V.pidfd); V.pidfd = -1; }
    V.keeper = 0;
}

void vmuser_settings_saved(const char *json, size_t len) {
    if (!V.inited || !V.guest) return;
    int on = setting_in(json, len);
    if (on == V.enabled) return;
    V.enabled = on;
    fprintf(stderr, "vmware: sharing the clipboard with the host turned %s\n", on ? "on" : "off");
    if (on) start();
    else stop_agent();
}

int vmuser_guest(void) { return V.inited ? V.guest : read_dmi(); }
int vmuser_tools(void) { return wrapper_ok(); }
int vmuser_enabled(void) { return V.enabled; }
int vmuser_running(void) { return alive(); }
int vmuser_clip_active(void) { return V.enabled && V.guest && alive(); }

/* the whole (small) file at procfd/leaf; -1 if unreadable */
static int read_at(int procfd, const char *leaf, char *buf, size_t n) {
    int fd = openat(procfd, leaf, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    int r = read_small_fd(fd, buf, n);
    close(fd);
    return r;
}

int vmuser_requestor_ok(int pid) {
    VmgFacts f = { 0 };
    f.enabled = V.enabled;
    f.guest = V.guest;
    f.agent_pid = alive() ? V.keeper : 0;
    f.my_uid = (long)getuid();
    f.exe = VMG_OTHER;
    f.sandbox = VMG_SB_YES;
    if (!vmuser_clip_active() || pid <= 0) return 0;
    char path[32];
    snprintf(path, sizeof path, "/proc/%d", pid);
    int procfd = open(path, O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (procfd < 0) return 0;
    /* everything below is read through procfd: that process's, even if its pid is someone else's by then */
    char st[4096], cmd[512];
    int n = read_at(procfd, "status", st, sizeof st);
    f.status_ok = n > 0 && (size_t)n < sizeof st && !vmg_parse_status(st, (size_t)n, &f.st);
    n = read_at(procfd, "cmdline", cmd, sizeof cmd);
    f.cmdline_ok = n > 0 && (size_t)n < sizeof cmd && vmg_cmdline_ok(cmd, (size_t)n);
    struct stat bs;
    f.vmtoolsd_ok = !stat(VMG_VMTOOLSD, &bs) && vmg_root_binary(bs.st_mode, bs.st_uid);
    char exe[PATH_MAX];
    ssize_t el = readlinkat(procfd, "exe", exe, sizeof exe - 1);
    if (el > 0) { exe[el] = 0; f.exe = !strcmp(exe, VMG_VMTOOLSD) ? VMG_MATCH : VMG_OTHER; }
    else f.exe = errno == EACCES || errno == EPERM ? VMG_UNREADABLE : VMG_OTHER;
    int root = openat(procfd, "root", O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (root >= 0) { close(root); f.sandbox = dndg_proc_sandboxed(procfd) ? VMG_SB_YES : VMG_SB_NO; }
    else f.sandbox = errno == EACCES || errno == EPERM ? VMG_SB_UNREADABLE : VMG_SB_YES;
    /* the process is still there (a reply read from a pid that ended says nothing) */
    int still = read_at(procfd, "status", st, 64) > 0;
    close(procfd);
    return still && vmg_requestor_ok(&f);
}
