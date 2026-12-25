/* sess.c — what the monitor and the remote desktop share in lord-sessiond: accounts,
 * passwords, waits after failed attempts and the session list (one lord-server --headless
 * per user; see docs/SESSIONS.md).
 *
 * A session belongs to a single user and can be viewed from anywhere: the monitor and the browsers that
 * log in with that user connect to the same socket ($XDG_RUNTIME_DIR/lordos/remote.sock).
 * So that two places at once don't create two sessions of the same user, creation goes through a
 * per-user lock (/run/lordos/spawn-<uid>.lock). */
#include "sessiond.h"
#include "safesup.h"
#include "adopt.h"
#include "../sec/cgroup.h"
#include "rsec.h"
#include "../par.h"
#include "../conffile.h"
#include "../lordlog.h"
#include "../sigwho.h"

#include <crypt.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <limits.h>
#include <shadow.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static char log_prefix[96] = "lord-sessiond";
char sd_gpu_env[24];
char sd_cursor_env[24];
char sd_main_display[64];
char sd_main_scale[64];
int sd_input_debug;
char sd_tune_env[SD_TUNE_N][32];

void sd_log_prefix(const char *prefix) { snprintf(log_prefix, sizeof log_prefix, "%s", prefix); }

/* A whole line in one go (several processes share the journal). */
void sd_log(const char *fmt, ...) {
    char line[1200];
    int n = snprintf(line, sizeof line, "%s: ", log_prefix);
    va_list ap;
    va_start(ap, fmt);
    if (n > 0 && (size_t)n < sizeof line) n += vsnprintf(line + n, sizeof line - (size_t)n, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if ((size_t)n >= sizeof line - 1) n = sizeof line - 2;
    line[n++] = '\n';
    if (write(2, line, (size_t)n) < 0) { /* no logging */ }
}

/* ---- accounts and passwords ---- */

static int ct_equal(const char *a, const char *b) {
    size_t la = strlen(a), lb = strlen(b);
    unsigned char d = (unsigned char)(la != lb);
    for (size_t i = 0; i < la && i < lb; i++) d |= (unsigned char)(a[i] ^ b[i]);
    return d == 0;
}

int sd_valid_username(const char *u) { return rs_valid_username(u); }

/* is the shell a real login shell? (listed in /etc/shells, and not nologin/false) */
static int login_shell(const char *sh) {
    if (!sh || !sh[0] || strstr(sh, "nologin") || strstr(sh, "/false")) return 0;
    int ok = 0;
    setusershell();
    for (char *s; (s = getusershell());) if (!strcmp(s, sh)) { ok = 1; break; }
    endusershell();
    return ok;
}

int sd_user_allowed(const struct passwd *pw, int remote) {
    if (!pw || pw->pw_uid < 1000 || pw->pw_uid >= 60000) return 0;
    if (!pw->pw_shell || strstr(pw->pw_shell, "nologin") || strstr(pw->pw_shell, "/false")) return 0;
    if (!remote) return 1;
    /* from the network, stricter: never root's name or group, and a shell from /etc/shells */
    if (!strcmp(pw->pw_name, "root") || pw->pw_gid == 0 || !login_shell(pw->pw_shell)) return 0;
    if (!rd_conf.group_only) return 1;
    struct group *g = getgrnam("lordos-remote");
    if (!g) return 0;
    gid_t groups[256];
    int n = 256;
    if (getgrouplist(pw->pw_name, pw->pw_gid, groups, &n) < 0) return 0;
    for (int i = 0; i < n; i++) if (groups[i] == g->gr_gid) return 1;
    return 0;
}

/* is it the autologin user (/etc/lordos/session.conf)? */
static int is_autologin(const char *user) {
    char u[64];
    conf_file_value(SD_SESSION_CONF, "AUTOLOGIN", 1, u, sizeof u);
    return u[0] && !strcmp(u, user);
}

/* A hash setting with the cost of a real one, to spend the same time on unknown or refused
 * accounts as on a wrong password (no user enumeration by timing). Taken once at startup from the
 * first hash in /etc/shadow (only its "$id$params$salt" part), or libxcrypt's default. */
static char dummy[128];

void sd_dummy_init(void) {
    dummy[0] = 0;
    setspent();
    for (struct spwd *sp; (sp = getspent());) {
        const char *h = sp->sp_pwdp, *last = h ? strrchr(h, '$') : NULL;
        if (!h || h[0] != '$' || !last || last == h || (size_t)(last - h) >= sizeof dummy) continue;
        memcpy(dummy, h, (size_t)(last - h));
        dummy[last - h] = 0;
        break;
    }
    endspent();
    if (!dummy[0] && !crypt_gensalt_rn(NULL, 0, NULL, 0, dummy, sizeof dummy)) snprintf(dummy, sizeof dummy, "$6$lordos.dummy");
}

static void waste(const char *pass) {
    struct crypt_data cd;
    memset(&cd, 0, sizeof cd);
    const char *h = crypt_r(pass, dummy[0] ? dummy : "$6$lordos.dummy", &cd);
    volatile int x = h ? ct_equal(h, "*") : 0;
    (void)x;
    explicit_bzero(&cd, sizeof cd);
}

/* Shadow restrictions for logins from the network: no /etc/nologin, password set and not locked,
 * not forced to change (last change 0), not expired (max days) and the account not expired. */
static int shadow_ok_remote(const struct spwd *sp) {
    struct stat st;
    if (!stat("/etc/nologin", &st)) return 0;
    if (!sp || !sp->sp_pwdp || !sp->sp_pwdp[0] || sp->sp_pwdp[0] == '!' || sp->sp_pwdp[0] == '*') return 0;
    long today = (long)(time(NULL) / 86400);
    if (sp->sp_lstchg == 0) return 0;
    if (sp->sp_lstchg > 0 && sp->sp_max >= 0 && sp->sp_max < 99999 && today > sp->sp_lstchg + sp->sp_max) return 0;
    if (sp->sp_expire > 0 && sp->sp_expire <= today) return 0;
    return 1;
}

int sd_remote_account_ok(const char *user) {
    struct passwd *pw = sd_valid_username(user) ? getpwnam(user) : NULL;
    if (!sd_user_allowed(pw, 1)) return 0;
    return shadow_ok_remote(getspnam(user));
}

int sd_check_password(const char *user, const char *pass, int remote) {
    if (!sd_valid_username(user) || strlen(pass) > 1024) return 0;
    struct passwd *pw = getpwnam(user);
    struct spwd *sp = sd_user_allowed(pw, remote) ? getspnam(user) : NULL;
    /* account without a password (the live ISO user): only on the monitor, only if it's the autologin
     * user and with the field empty (to come back after locking). Never from the network. */
    if (!remote && sp && sp->sp_pwdp && !sp->sp_pwdp[0] && !pass[0] && is_autologin(user)) return 1;
    int usable = sp && sp->sp_pwdp && sp->sp_pwdp[0] && sp->sp_pwdp[0] != '!' && sp->sp_pwdp[0] != '*' &&
                 !(sp->sp_expire > 0 && sp->sp_expire <= (long)(time(NULL) / 86400));
    if (usable && remote) usable = shadow_ok_remote(sp);
    if (!usable) { waste(pass); return 0; }       /* same work as a wrong password */
    struct crypt_data cd;
    memset(&cd, 0, sizeof cd);
    const char *h = crypt_r(pass, sp->sp_pwdp, &cd);
    int ok = h && h[0] != '*' && ct_equal(h, sp->sp_pwdp);
    explicit_bzero(&cd, sizeof cd);
    return ok;
}

/* Failed attempts (per IP on the network, per user on the monitor): the first two don't wait;
 * then 1, 2, 4… seconds, up to 5 minutes. */
double sd_fail_wait(const char *key) {
    double w = 0, now = rd_now();
    rd_lock();
    for (int i = 0; i < 128; i++)
        if (!strcmp(rd_shared->fails[i].key, key) && rd_shared->fails[i].until > now) w = rd_shared->fails[i].until - now;
    rd_unlock();
    return w;
}

int sd_fail_count(const char *key) {
    int n = 0;
    rd_lock();
    for (int i = 0; i < 128; i++) if (!strcmp(rd_shared->fails[i].key, key)) n = rd_shared->fails[i].fails;
    rd_unlock();
    return n;
}

void sd_fail_note(const char *key, int failed) {
    double now = rd_now();
    rd_lock();
    int slot = -1, oldest = 0;
    for (int i = 0; i < 128; i++) {
        if (!strcmp(rd_shared->fails[i].key, key)) { slot = i; break; }
        if (rd_shared->fails[i].until < rd_shared->fails[oldest].until) oldest = i;
    }
    if (failed) {
        if (slot < 0) {
            slot = oldest;
            memset(&rd_shared->fails[slot], 0, sizeof rd_shared->fails[slot]);
            snprintf(rd_shared->fails[slot].key, sizeof rd_shared->fails[slot].key, "%s", key);
        }
        RdFail *f = &rd_shared->fails[slot];
        f->fails++;
        f->until = now + (f->fails < 3 ? 0 : f->fails >= 12 ? 300 : (double)(1 << (f->fails - 3)));
    } else if (slot >= 0) memset(&rd_shared->fails[slot], 0, sizeof rd_shared->fails[slot]);
    rd_unlock();
}

int sd_run_wait(const char *const argv[]) {
    pid_t pid = fork();
    if (pid == 0) {
        int null = open("/dev/null", O_RDWR);
        dup2(null, 0); dup2(null, 1); dup2(null, 2);
        char *const env[] = { "PATH=/usr/sbin:/usr/bin:/sbin:/bin", NULL };
        execve(argv[0], (char *const *)argv, env);
        _exit(127);
    }
    int st = 0;
    if (pid > 0) while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    return pid > 0 && WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

struct passwd *sd_system_user(const char *name, const char *home) {
    struct passwd *pw = getpwnam(name);
    if (!pw) {
        const char *const a[] = { "/usr/sbin/useradd", "--system", "--home-dir", home, "--create-home", "--shell", "/usr/sbin/nologin",
                                  "--comment", "LordOS", name, NULL };
        sd_run_wait(a);
        pw = getpwnam(name);
        if (pw) sd_log("system user %s created", name);
    }
    return pw && pw->pw_uid != 0 ? pw : NULL;
}

/* ---- sessions ---- */

const char *sd_exe(void) {
    static char exe[PATH_MAX];
    if (exe[0]) return exe;
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    exe[n > 0 ? n : 0] = 0;
    char *gone = strstr(exe, " (deleted)");                     /* upgraded under us: the reapers' is compared without it too */
    if (gone && !gone[10]) *gone = 0;
    return exe;
}

/* Who answers has to be the lord-server that was started from here for that account (adopt.h). A full one is tried again for a while: the
 * session is there, busy, and a second one would leave what is open in it behind. fd, or -1 */
static int connect_path(const char *p, uid_t uid, int patient) {
    int e = -1;
    for (int i = 0; i < (patient ? 250 : 1); i++) {             /* 5 s */
        if (i) usleep(20000);
        e = sess_connect(p, "/proc", sd_exe(), uid);
        if (e != -EAGAIN) break;
    }
    if (e >= 0) return e;
    if (patient && (e == -EPERM || e == -EAGAIN)) sd_log("%s: %s", p, e == -EPERM ? "who answers there isn't a session started from here: not used" : "it doesn't take anybody in");
    return -1;
}

static void sess_path(uid_t uid, char *p, size_t n) { snprintf(p, n, "/run/user/%u/lordos/remote.sock", (unsigned)uid); }

int sd_session_running(uid_t uid) {
    int r = 0;
    rd_lock();
    for (int i = 0; i < SD_MAX_SESSIONS; i++) {
        SdSession *s = &rd_shared->sessions[i];
        if (s->pid && s->uid == uid && kill(s->pid, 0) == 0) r = 1;
    }
    rd_unlock();
    return r;
}

/* "LANG=<value>" from a locale.conf-style file (conffile.h); out stays as it was when the file has none. follow: 1 for
 * /etc/default/locale, a link to /etc/locale.conf on Debian 13 (with O_NOFOLLOW the login screen always got en_US); 0
 * for the person's own file, read here as root. */
static void read_lang(const char *path, int follow, char *out, size_t n) {
    char v[41];
    if (conf_file_value(path, "LANG", follow, v, sizeof v) && v[0]) snprintf(out, n, "LANG=%s", v);
}

static int binary_ok(void) {
    struct stat st;
    if (stat(rd_conf.server, &st) || (!rd_conf.insecure_dev && (st.st_uid != 0 || (st.st_mode & 022)))) {
        sd_log("%s does not exist or is not owned by root (see insecure_dev in docs/SESSIONS.md)", rd_conf.server);
        return 0;
    }
    return 1;
}

/* The parent of a session's lord-server, and only that (0.8.9.6.3): it waits for it and logs how it ended, its exit
 * status or the signal that killed it, which nobody could tell before (the session was reparented to PID 1). Nothing of
 * lord-sessiond's stays open in it but its log (stderr) and the record of that session; it leaves with the session, once the
 * safes the session left open are closed (safesup.h). It is not a subreaper: lord-server's own children still go to PID 1 when it ends, so their "getppid() == 1" checks (admin.c,
 * doc/helper.c, monitor/nvgpu_main.c) keep working. */
static void session_reaper(pid_t pid, uid_t uid, const char *user, int greeter, int record) {
    /* (all but the record, which keeps its number: its lock goes with the first descriptor of it that is closed) */
    if (record > 3) syscall(SYS_close_range, 3, (unsigned)record - 1, 0);
    syscall(SYS_close_range, record >= 0 ? (unsigned)record + 1 : 3u, ~0u, 0);
    prctl(PR_SET_NAME, "lord-sessreap");
    signal(SIGHUP, SIG_IGN);                /* lord-sessiond's reload and stop are not for it */
    signal(SIGTERM, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    int st = 0;
    pid_t r;
    while ((r = waitpid(pid, &st, 0)) < 0 && errno == EINTR) {}
    sd_safes_session_over(record);          /* that session is over; another one of theirs has its own */
    if (greeter) {                          /* no longer the login screen's: the OOM sweep keeps nothing for it */
        rd_lock();
        if (rd_shared->greeter_pid == pid) rd_shared->greeter_pid = 0;
        rd_unlock();
    }
    if (r == pid) {
        char how[64];
        sigwho_status(st, how, sizeof how);
        if (greeter) sd_log("the login screen (lord-server pid %d, as %s) ended: %s", (int)pid, user, how);
        else sd_log("%s's session (lord-server pid %d) ended: %s", user, (int)pid, how);
    }
    /* the safes it left open (safesup.h): a clean end is a sign-out; anything else, a lord-server that died */
    if (!greeter) sd_safes_ended(uid, user, r == pid && WIFEXITED(st) && !WEXITSTATUS(st));
    _exit(0);
}

/* lord-server --headless as that user (starts as root and drops privileges with --user,
 * same as the monitor's). The great-grandchild records itself in the shared list before exec; its parent is
 * session_reaper. */
static void spawn(const struct passwd *pw, const char *rt, const char *lang, int w, int h, int greeter) {
    char size[32], xdg[128], user[40], home[600];
    snprintf(size, sizeof size, "%dx%d", w & ~1, h & ~1);
    snprintf(xdg, sizeof xdg, "XDG_RUNTIME_DIR=%s", rt);
    snprintf(user, sizeof user, "%s", pw->pw_name);
    snprintf(home, sizeof home, "HOME=%s", pw->pw_dir);
    uid_t uid = pw->pw_uid;
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        if (fork() != 0) _exit(0);         /* grandchild: not left as anyone's child here */
        int record = greeter ? -1 : sd_safes_session(uid);      /* before it starts: that they have a session (safesup.h) */
        if (!greeter && record < 0) sd_log("no record of %s's session: safes left open are closed under it", user);
        /* the reaper above the session: by it lord-sessiond knows its own (adopt.h), so with no memory for it there is no session */
        pid_t sp = fork();
        if (sp < 0) { sd_log("%s: %s", user, strerror(errno)); _exit(1); }
        if (sp > 0) session_reaper(sp, uid, user, greeter, record);
        if (record >= 0) close(record);     /* lord-server's copy: without the lock, which is the process's above */
        signal(SIGTERM, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        if (greeter) {                      /* the one login screen whose low OOM score the sweep keeps (cgsup.c) */
            rd_lock();
            rd_shared->greeter_pid = getpid();
            rd_unlock();
        }
        if (!greeter) {
            rd_lock();
            for (int i = 0; i < SD_MAX_SESSIONS; i++) {
                SdSession *s = &rd_shared->sessions[i];
                if (s->pid && kill(s->pid, 0) == 0) continue;
                *s = (SdSession){ .pid = getpid(), .uid = uid, .since = rd_now() };
                snprintf(s->user, sizeof s->user, "%.32s", user);
                break;
            }
            rd_shared->version++;
            rd_unlock();
        }
        int null = open("/dev/null", O_RDWR);
        dup2(null, 0); dup2(null, 1); dup2(null, 2);
        for (int fd = 3; fd < 1024; fd++) close(fd);
        if (chdir(rd_conf.workdir)) { /* paths are absolute */ }
        /* GPU: the session uses it while it's on the monitor; lordos.gpu=0 (or the service's LORD_GPU)
         * turns it off in all of them */
        char *env[11 + SD_TUNE_N];
        int ne = 0;
        /* fallback-bin last: fastfetch and neofetch run lordos-fetch until the real package is installed
         * (packaging/fallback-bin/fastfetch); the Terminal's zsh and fish keep this PATH, bash re-adds it from
         * /etc/profile.d/lordos-fallback.sh */
        env[ne++] = "PATH=/usr/local/bin:/usr/bin:/bin:/usr/games:/usr/lib/lordos/fallback-bin";
        env[ne++] = (char *)lang;
        env[ne++] = xdg;
        env[ne++] = home;
        env[ne++] = "LORDOS_SESSIOND=1";
        if (sd_gpu_env[0]) env[ne++] = sd_gpu_env;
        if (sd_cursor_env[0]) env[ne++] = sd_cursor_env;
        if (sd_input_debug && !greeter) env[ne++] = "LORD_INPUT_DEBUG=1";   /* key latency trace, never the login screen */
        if (greeter) env[ne++] = "LORD_GPU_DRAG=0";   /* no windows to drag there: no self-test at boot */
        if (greeter && sd_main_display[0]) env[ne++] = sd_main_display;
        if (greeter && sd_main_scale[0]) env[ne++] = sd_main_scale;      /* #242: only the login screen */
        for (int i = 0; i < SD_TUNE_N && !greeter; i++) if (sd_tune_env[i][0]) env[ne++] = sd_tune_env[i];
        env[ne] = NULL;
        if (!greeter) cgroup_delegate_session(uid, pw->pw_gid);   /* cgroup subtree for the apps (docs/SESSIONS.md) */
        /* the global OOM killer takes an app before the compositor or the login and lock screen. This pid is in
         * rd_shared (sessions[] or greeter_pid) before the write, so lord-sessiond's OOM sweep keeps it; every other
         * process of the session, which inherits the score and its floor, is put back to 0 by root (cgroup.h,
         * "Memory protection of the desktop") */
        if (cgroup_oom_protect_self()) sd_log("could not lower the OOM score of %s's lord-server: %s", user, strerror(errno));
        /* real-time priority for the compositor's threads: lord-server takes it in par_init and lowers
         * the limit to 0 before it starts anything, so no app inherits it; a thread that runs 5 s
         * without blocking gets SIGXCPU and goes back to the normal policy (par.h) */
        struct rlimit rtp = { PAR_RT_PRIO, PAR_RT_PRIO }, rtt = { PAR_RT_TIME_US, RLIM_INFINITY };
        setrlimit(RLIMIT_RTPRIO, &rtp);
        setrlimit(RLIMIT_RTTIME, &rtt);
        const char *const a_user[] = { rd_conf.server, "--headless", size, "--user", user, "--theme", rd_conf.theme,
                                       "--fonts", rd_conf.fonts, "--shell", rd_conf.shell, NULL };
        const char *const a_greeter[] = { rd_conf.server, "--headless", size, "--greeter", "--user", user, "--theme", rd_conf.greeter_theme,
                                          "--fonts", rd_conf.fonts, "--shell", rd_conf.shell, NULL };
        execve(rd_conf.server, (char *const *)(greeter ? a_greeter : a_user), env);
        _exit(127);
    }
    if (pid > 0) while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
}

static int wait_socket(const char *path, uid_t uid) {
    for (int i = 0; i < 1000; i++) {              /* up to 20 s while the theme loads, every 20 ms */
        int fd = connect_path(path, uid, 0);
        if (fd >= 0) return fd;
        usleep(20000);
    }
    return -1;
}

/* logind must have a session of that account for as long as this one lasts, or /run/user/<uid> goes 10 s after any other of
 * theirs ends (SSH, su, a text console), and what is open here is lost at the next lock. lordos-keep@.service is that session: a
 * process that sleeps. It is started here and never stopped: it ends with the restart (docs/SESSIONS.md, "The runtime
 * folder is held"). Without it (a system without the unit) the session starts all the same. */
static void keep_runtime(uid_t uid) {
    char unit[64];
    snprintf(unit, sizeof unit, "lordos-keep@%u.service", (unsigned)uid);
    const char *const a[] = { "/usr/bin/systemctl", "start", unit, NULL };
    int r = sd_run_wait(a);
    if (r) sd_log("%s did not start (systemctl: %d): another sign-in of uid %u that ends can take its session's folder away", unit, r, (unsigned)uid);
}

int sd_session_get(const struct passwd *pw, int w, int h) {
    mkdir(SD_RUN_DIR, 0755);
    char lockp[96];
    snprintf(lockp, sizeof lockp, SD_RUN_DIR "/spawn-%u.lock", (unsigned)pw->pw_uid);
    int lk = open(lockp, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (lk >= 0) flock(lk, LOCK_EX);
    keep_runtime(pw->pw_uid);               /* also on the way back: a session from before this existed, or one whose unit was ended */
    char sock[64];
    sess_path(pw->pw_uid, sock, sizeof sock);
    int fd = connect_path(sock, pw->pw_uid, 1);
    if (fd < 0 && binary_ok()) {
        char rt[64];
        snprintf(rt, sizeof rt, "/run/user/%u", (unsigned)pw->pw_uid);
        struct stat st;
        char bus[80];
        snprintf(bus, sizeof bus, "%s/bus", rt);
        if (stat(bus, &st)) {
            /* no logind session, or one whose service manager is still starting (autologin at
             * boot): /run/user/<uid> comes first, from user-runtime-dir@, and the session bus
             * socket a moment later, from user@. A session started before the bus has no Secret
             * Service and no notification server for its whole life (lord-vault and notifyd
             * connect once), and the first app asking for org.freedesktop.secrets gets
             * gnome-keyring by D-Bus activation when it is installed. "systemctl start" returns
             * once the manager is up (its dbus.socket listening); then wait for the socket. */
            char unit[64];
            snprintf(unit, sizeof unit, "user@%u.service", (unsigned)pw->pw_uid);
            const char *const a[] = { "/usr/bin/systemctl", "start", unit, NULL };
            sd_run_wait(a);
            for (int i = 0; i < 50 && stat(bus, &st); i++) usleep(100000);
            if (stat(bus, &st)) sd_log("no session bus at %s: the session starts without it", bus);
        }
        if (stat(rt, &st) || st.st_uid != pw->pw_uid) sd_log("no %s", rt);
        else {
            char lang[64] = "LANG=en_US.UTF-8", p[600];
            read_lang("/etc/default/locale", 1, lang, sizeof lang);
            snprintf(p, sizeof p, "%s/.config/locale.conf", pw->pw_dir);
            read_lang(p, 0, lang, sizeof lang);
            sd_log("new session for %s (%dx%d)", pw->pw_name, w, h);
            /* its log folder, /var/log/lordos/users/<user> (lordlog.h); without it, ~/.cache/lordos */
            if (lordlog_prepare_user(pw->pw_name, pw->pw_uid, pw->pw_gid))
                sd_log("no " LORDLOG_ROOT "/users/%s (%s): the session logs to ~/.cache/lordos", pw->pw_name, strerror(errno));
            spawn(pw, rt, lang, w, h, 0);
            fd = wait_socket(sock, pw->pw_uid);
            if (fd < 0) sd_log("%s's session did not start (see " LORDLOG_ROOT "/users/%s/compositor.log)", pw->pw_name, pw->pw_name);
        }
    }
    if (lk >= 0) close(lk);
    return fd;
}

int sd_greeter_get(int w, int h) {
    const char *sock = SD_GREETER_RUN "/lordos/remote.sock";
    struct passwd *pw = getpwnam(SD_GREETER_USER);
    int fd = pw ? connect_path(sock, pw->pw_uid, 1) : -1;
    if (fd >= 0 || !binary_ok()) return fd;
    pw = sd_system_user(SD_GREETER_USER, "/var/lib/" SD_GREETER_USER);
    if (!pw) { sd_log("no user %s", SD_GREETER_USER); return -1; }
    uid_t uid = pw->pw_uid;
    gid_t gid = pw->pw_gid;
    mkdir(SD_RUN_DIR, 0755);
    mkdir(SD_GREETER_RUN, 0700);
    struct stat st;
    if (lstat(SD_GREETER_RUN, &st) || !S_ISDIR(st.st_mode) || chown(SD_GREETER_RUN, uid, gid) || chmod(SD_GREETER_RUN, 0700)) {
        sd_log("could not prepare %s", SD_GREETER_RUN);
        return -1;
    }
    char lang[64] = "LANG=en_US.UTF-8";
    read_lang("/etc/default/locale", 1, lang, sizeof lang);
    if (lordlog_prepare_user(pw->pw_name, uid, gid)) sd_log("no " LORDLOG_ROOT "/users/%s (%s)", pw->pw_name, strerror(errno));
    spawn(pw, SD_GREETER_RUN, lang, w, h, 1);
    fd = wait_socket(sock, uid);
    if (fd < 0) sd_log("the login screen did not start (see " LORDLOG_ROOT "/users/%s/compositor.log)", SD_GREETER_USER);
    return fd;
}

/* ---- messages between the main process and the monitor ---- */

int sd_ctl_send(int ctl, const char *text, int fd) {
    struct iovec iov = { (void *)text, strlen(text) };
    char ctlbuf[CMSG_SPACE(sizeof(int))];
    memset(ctlbuf, 0, sizeof ctlbuf);
    struct msghdr mh = { .msg_iov = &iov, .msg_iovlen = 1 };
    if (fd >= 0) {
        mh.msg_control = ctlbuf;
        mh.msg_controllen = sizeof ctlbuf;
        struct cmsghdr *cm = CMSG_FIRSTHDR(&mh);
        cm->cmsg_level = SOL_SOCKET;
        cm->cmsg_type = SCM_RIGHTS;
        cm->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(cm), &fd, sizeof(int));
    }
    ssize_t r;
    while ((r = sendmsg(ctl, &mh, MSG_NOSIGNAL)) < 0 && errno == EINTR) {}
    return r == (ssize_t)iov.iov_len ? 0 : -1;
}

int sd_ctl_recv(int ctl, char *buf, size_t cap, int *fd) {
    *fd = -1;
    struct iovec iov = { buf, cap - 1 };
    char ctlbuf[CMSG_SPACE(sizeof(int) * 4)];
    struct msghdr mh = { .msg_iov = &iov, .msg_iovlen = 1, .msg_control = ctlbuf, .msg_controllen = sizeof ctlbuf };
    ssize_t r;
    while ((r = recvmsg(ctl, &mh, MSG_CMSG_CLOEXEC)) < 0 && errno == EINTR) {}
    if (r < 0) return -1;
    for (struct cmsghdr *cm = CMSG_FIRSTHDR(&mh); cm; cm = CMSG_NXTHDR(&mh, cm)) {
        if (cm->cmsg_level != SOL_SOCKET || cm->cmsg_type != SCM_RIGHTS) continue;
        int n = (int)((cm->cmsg_len - CMSG_LEN(0)) / sizeof(int));
        for (int i = 0; i < n; i++) {
            int f;
            memcpy(&f, CMSG_DATA(cm) + i * sizeof(int), sizeof(int));
            if (*fd < 0) *fd = f; else close(f);
        }
    }
    if (mh.msg_flags & MSG_TRUNC) { if (*fd >= 0) close(*fd); *fd = -1; return -1; }
    buf[r] = 0;
    return (int)r;
}
