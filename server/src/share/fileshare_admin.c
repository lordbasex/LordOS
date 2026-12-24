/* fileshare_admin.c — folder sharing on the local network, as root, closed (GitHub #528; docs/FOLDER-SHARING.md; the
 * exception is in AGENTS.md, "Folder sharing").
 *
 *   fileshare-prepare                 Debian's own Samba units are masked before Samba is installed; refused when this
 *                                     computer already uses Samba by itself
 *   fileshare-set on|off              LordOS's own units and the announcement. "on" also notes the networks connected now
 *                                     (/etc/lordos/fileshare/networks): sharing is paused on any other
 *   fileshare-set on \n id \n id…     while it is on, "Share here too": adds the networks connected now, only if each one that
 *                                     isn't known yet is among those the person was shown (shnet.h shn_id). Root looks at the
 *                                     networks by itself: the ids only take away, and nothing of them is written
 *   fileshare-folder set \n name \n path \n ro|rw \n people \n 0|1        one share of the calling administrator's
 *   fileshare-folder remove \n name
 *   fileshare-password set \n user \n password  |  remove \n user         Samba's own database, never the login password
 *   fileshare-devices recent|older    the lowest version of the protocol
 *   fileshare-status                  read only: LOG lines with JSON
 *   fileshare-remove                  everything of folder sharing's, but never a shared folder
 *
 * smbd never runs as root and never runs here: only the unit starts it, as lordos-share. The programs are systemctl, and
 * testparm and pdbedit as lordos-share, at fixed paths with fixed arguments; the only text of a person in one is an
 * account name found in passwd. The password goes to pdbedit's standard input. smb.conf comes from shconf.c's closed
 * fields.
 *
 * A change made of several steps (change_open … change_close), one at a time on the whole computer (one_at_a_time). First
 * /etc/lordos/fileshare/pending is on the disk, and from then on nothing starts smbd (the unit's ConditionPathExists=!, and
 * lord-sharemount again). Then the service is stopped whatever state it seems to be in: one that was already starting, or
 * waiting to be restarted after a crash, is stopped too, and nothing changes until no process of it is left. So once a
 * change has been made, nobody is being served with what was there before. The file goes when the change is whole, and only
 * then does the service start again: a helper killed halfway, or a power cut, leaves sharing off and not half changed. The
 * next action finds the file, takes back or finishes what it names, and leaves sharing off for the person to turn on again
 * (recover).
 *
 * /etc/samba and /var/lib/samba are only looked at, to see that Samba is in use. */
#include "fileshare_admin.h"
#include "shconf.h"
#include "shnet.h"
#include "shfile.h"
#include "shfolder.h"
#include "../net/net.h"
#include "../sec/json.h"
#include "../users/users_admin.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define SYSTEMCTL  "/usr/bin/systemctl"
#define TESTPARM   "/usr/bin/testparm"
#define PDBEDIT    "/usr/bin/pdbedit"
#define SMBD       "/usr/sbin/smbd"
#define UNIT       "lordos-fileshare.service"
#define PATH_UNIT  "lordos-fileshare.path"      /* starts the service when it is (docs/FOLDER-SHARING.md section 11.2) */
#define CGROUP     SH_PREFIX "/sys/fs/cgroup/system.slice/" UNIT "/cgroup.events"
#define UNITS_DIR  SH_PREFIX "/etc/systemd/system"
#define NET_UNIT   "lordos-fileshare-net.service"       /* lord-sharenet: is this a network where it was turned on? */
#define UNIT_WANTS UNITS_DIR "/multi-user.target.wants/" NET_UNIT
#define NETWORKS   SH_ETC "/networks"
#define MASKED     SH_ETC "/masked"
#define PASSDB     SH_VAR "/passdb.tdb"
#define LOCK_DIR   SH_PREFIX "/run/lordos"
#define LOCK       LOCK_DIR "/fileshare.lock"
#define AVAHI_DIR  SH_PREFIX "/etc/avahi/services"
#define AVAHI_FILE AVAHI_DIR "/lordos-fileshare.service"
#define PASS_MIN   10
/* what every pdbedit and testparm starts with: the service's configuration, and a folder of their own for their locks. The
 * service's (SH_LOCKDIR) is systemd's to make and to take away, and it takes it away a moment after a stop has answered */
#define TOOL_LOCKS "--option=lock directory=" SH_TOOLS, "--option=cache directory=" SH_TOOLS, "--option=pid directory=" SH_TOOLS

/* tests/fileshare_admin_test.c makes each step fail, or the helper die there, in turn: every step that changes something
 * asks STEP first. In LordOS it is nothing */
#ifdef FILESHARE_TEST
int fileshare_test_step(const char *what);
int fileshare_test_run(const char *const argv[], const char *input, char *out, size_t cap);
int fileshare_test_have(const char *program);
int fileshare_test_networks(ShSeen *v);
#define STEP(what) fileshare_test_step(what)
#define HAVE(program) fileshare_test_have(program)
#define ROOT_UID geteuid()
#else
#define STEP(what) 0
#define HAVE(program) (!access(program, X_OK))
#define ROOT_UID 0
#endif

static const char *const debian_units[] = { "smbd.service", "nmbd.service", "winbind.service", "samba-ad-dc.service", NULL };

/* the announcement (mDNS): the computer's name, which avahi announces already, and the port. Nothing of the shares */
static const char avahi_text[] =
    "<?xml version=\"1.0\" standalone='no'?>\n"
    "<!DOCTYPE service-group SYSTEM \"avahi-service.dtd\">\n"
    "<!-- LordOS, Settings > Sharing: only while folder sharing is on. docs/FOLDER-SHARING.md -->\n"
    "<service-group>\n"
    "  <name replace-wildcards=\"yes\">%h</name>\n"
    "  <service>\n"
    "    <type>_smb._tcp</type>\n"
    "    <port>445</port>\n"
    "  </service>\n"
    "</service-group>\n";

/* ---- the account the service runs as ---- */

typedef struct { uid_t uid; gid_t gid; } ShAcct;
static int share_account(ShAcct *a) {
    struct passwd *pw = getpwnam(SH_USER);
    if (!pw || !pw->pw_uid || !pw->pw_gid || pw->pw_uid >= 1000) return -1;
    a->uid = pw->pw_uid;
    a->gid = pw->pw_gid;
    return 0;
}

/* a program as lordos-share: no groups, no privileges, a clean environment; input (NULL: none) on its standard input,
 * and what it prints in out (NULL: thrown away). Its exit code */
static int run_share(const ShAcct *a, const char *const argv[], const char *input, char *out, size_t cap) {
    /* one that hangs (a database held by something) is ended: it would keep every other action waiting, "off" too */
    enum { LIMIT = 60 };
#ifdef FILESHARE_TEST
    (void)a;
    return fileshare_test_run(argv, input, out, cap);
#endif
    static char *const env[] = { "PATH=/usr/bin:/bin", "LANG=C.UTF-8", NULL };
    int in[2], o[2];
    if (out && cap) out[0] = 0;
    if (pipe2(in, O_CLOEXEC)) return -1;
    if (pipe2(o, O_CLOEXEC)) { close(in[0]); close(in[1]); return -1; }
    pid_t p = fork();
    if (!p) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        int null = open("/dev/null", O_RDWR | O_CLOEXEC);
        dup2(in[0], 0);
        dup2(o[1], 1);
        dup2(null, 2);
        syscall(SYS_close_range, 3, ~0u, 0);
        signal(SIGPIPE, SIG_DFL);
        umask(077);
        if (chdir("/") || setgroups(0, NULL) || setresgid(a->gid, a->gid, a->gid) || setresuid(a->uid, a->uid, a->uid) || !setuid(0)) _exit(126);
        prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
        prctl(PR_SET_PDEATHSIG, SIGKILL);       /* becoming another account clears it */
        execve(argv[0], (char *const *)argv, env);
        _exit(127);
    }
    close(in[0]);
    close(o[1]);
    if (p > 0 && input) {
        void (*was)(int) = signal(SIGPIPE, SIG_IGN);
        for (size_t k = 0, n = strlen(input); k < n;) {
            ssize_t w = write(in[1], input + k, n - k);
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) break;
            k += (size_t)w;
        }
        signal(SIGPIPE, was);
    }
    close(in[1]);
    size_t n = 0;
    char junk[1024];
    time_t end = time(NULL) + LIMIT;
    for (;;) {
        struct pollfd pf = { .fd = o[0], .events = POLLIN };
        time_t now = time(NULL);
        int ready = now < end ? poll(&pf, 1, (int)(end - now) * 1000) : 0;
        if (ready < 0 && errno == EINTR) continue;
        if (ready <= 0) { if (p > 0) kill(p, SIGKILL); break; }
        int room = p > 0 && out && n + 1 < cap;
        ssize_t r = read(o[0], room ? out + n : junk, room ? cap - 1 - n : sizeof junk);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        if (room) n += (size_t)r;
    }
    if (out && cap) out[n] = 0;
    close(o[0]);
    if (p < 0) return -1;
    int st = 0;
    while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
    explicit_bzero(junk, sizeof junk);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128;
}

/* the administration log says which step it was (never a name, a path or a word of a password) */
static int failed(const char *step) { fprintf(stderr, "admin: fileshare: %s failed (%s)\n", step, strerror(errno)); return -1; }

/* ---- the system's state ---- */

/* One action at a time on this computer, whichever session it comes from: the lock goes with this action's process. The
 * programs it runs don't inherit it. -1: another one has had it for too long, or it can't be made */
static int one_at_a_time(void) {
    mkdir(LOCK_DIR, 0755);
    int fd = open(LOCK, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return failed("the lock");
    for (int i = 0; flock(fd, LOCK_EX | LOCK_NB); i++) {
        if ((errno != EWOULDBLOCK && errno != EINTR) || i > 1200) { close(fd); return failed("waiting for another action"); }
        usleep(100000);
    }
    return fd;
}

static int smbd_here(void) { return HAVE(SMBD) && HAVE(PDBEDIT) && HAVE(TESTPARM); }
static int is_on(void) { struct stat st; return !lstat(UNIT_WANTS, &st); }
static int unit_active(const char *unit) {
    const char *const a[] = { SYSTEMCTL, "is-active", "--quiet", unit, NULL };
    return admin_run_quiet(a) == 0;
}

/* a folder of root's (or of the share account's) at a path whose parents are root's: made when missing */
static int own_dir(const char *path, mode_t mode, uid_t uid, gid_t gid) {
    struct stat st;
    if (mkdir(path, 0700) && errno != EEXIST) return -1;
    int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    int bad = fstat(fd, &st) || (st.st_uid != ROOT_UID && st.st_uid != uid) || fchown(fd, uid, gid) || fchmod(fd, mode);
    close(fd);
    return bad ? -1 : 0;
}
static int make_dirs(const ShAcct *a) {
    mkdir(SH_PREFIX "/etc/lordos", 0755);
    return own_dir(SH_ETC, 0755, ROOT_UID, 0) || own_dir(SH_VAR, 0700, a->uid, a->gid) || own_dir(SH_RUN, 0755, ROOT_UID, 0) ||
           own_dir(SH_TOOLS, 0700, a->uid, a->gid) ? failed("making the folders") : 0;
}

/* does somebody listen on TCP 445? */
static int port_taken(void) {
    static const char *const files[] = { "/proc/net/tcp", "/proc/net/tcp6", NULL };
    int found = 0;
    for (int i = 0; files[i]; i++) {
        FILE *f = fopen(files[i], "re");
        char line[512];
        while (f && fgets(line, sizeof line, f)) {
            unsigned port = 0, state = 0;
            if (sscanf(line, " %*d: %*[0-9A-Fa-f]:%x %*[0-9A-Fa-f]:%*x %x", &port, &state) == 2 && port == 445 && state == 0x0a) found = 1;
        }
        if (f) fclose(f);
    }
    return found;
}

static int mask_link(const char *unit, char *path, size_t n) {      /* 1: it is a mask, 0: nothing there, -1: something else */
    char to[64];
    snprintf(path, n, UNITS_DIR "/%s", unit);
    ssize_t k = readlink(path, to, sizeof to - 1);
    if (k < 0) return errno == ENOENT ? 0 : -1;
    to[k] = 0;
    return !strcmp(to, "/dev/null") ? 1 : -1;
}

static char *small_file(const char *path, size_t max) {
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    struct stat st;
    char *b = fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && (size_t)st.st_size <= max ? malloc(max + 1) : NULL;
    ssize_t r = b ? read(fd, b, max) : -1;
    if (fd >= 0) close(fd);
    if (r < 0) { free(b); return NULL; }
    b[r] = 0;
    return b;
}

/* Does this computer already share with a Samba of its own? Its units on or running, a unit file somebody wrote, a
 * smb.conf that isn't the package's while smbd is installed, or something else on port 445. LordOS never adopts it. */
static int other_samba(void) {
    for (int i = 0; debian_units[i]; i++) {
        char p[128], w[160];
        struct stat st;
        int m = mask_link(debian_units[i], p, sizeof p);
        if (m < 0) return 1;
        if (m) continue;
        snprintf(w, sizeof w, UNITS_DIR "/multi-user.target.wants/%s", debian_units[i]);
        if (!lstat(w, &st) || unit_active(debian_units[i])) return 1;
    }
    if (HAVE(SMBD)) {
        char *mine = small_file("/etc/samba/smb.conf", 65536), *theirs = small_file("/usr/share/samba/smb.conf", 65536);
        int differ = mine && theirs && strcmp(mine, theirs);
        free(mine);
        free(theirs);
        if (differ) return 1;
    }
    return port_taken() && !unit_active(UNIT);
}

/* ---- the list, the configuration and the service ---- */

/* a step that changes the system: systemctl with these words */
static int ctl(const char *verb, const char *more, const char *unit) {
    const char *const a[] = { SYSTEMCTL, verb, more ? more : "--quiet", unit, NULL };
    return STEP(verb) ? 1 : admin_run(a);
}
static int gone(const char *path) { return STEP("unlink") || (unlink(path) && errno != ENOENT) ? -1 : 0; }

/* The configuration is written beside the old one and tried; then the list and the configuration take their places. Only
 * between change_open and change_close. NULL; or an error's code, with *touched when something had already changed */
static const char *save_list(const ShAcct *a, const ShList *l, int *touched) {
    char *t = malloc(SH_FILE_MAX);
    const char *e = "fileshare.notReady";
    size_t n = t ? sh_smbconf(l, t, SH_FILE_MAX) : 0;
    *touched = 0;
    if (n && !STEP("write") && !shfile_write(SH_CONF ".try", t, n, 0640, a->gid)) {
        const char *const check[] = { TESTPARM, TOOL_LOCKS, "-s", SH_CONF ".try", NULL };
        int tried = !HAVE(TESTPARM) || (!STEP("testparm") && run_share(a, check, NULL, NULL, 0) == 0);
        if (tried && (n = sh_format(l, t, SH_FILE_MAX)) && !STEP("write") && !shfile_write(SH_SHARES, t, n, 0600, (gid_t)-1)) {
            *touched = 1;
            if (!STEP("rename") && !rename(SH_CONF ".try", SH_CONF)) { shfile_sync(SH_CONF); e = NULL; }
        }
        if (e) { failed(tried ? "saving the list" : "testparm"); unlink(SH_CONF ".try"); }
    }
    free(t);
    return e;
}

/* Is nothing of the service left? Its state is one of rest ("inactive" or "failed": not "activating", which is also a
 * service waiting to be restarted, nor "deactivating"), and its control group holds no process. */
static int at_rest(void) {
    for (int i = 0; i < 30; i++) {
        const char *const a[] = { SYSTEMCTL, "show", "--property=ActiveState", "--value", UNIT, NULL };
        char st[64] = "";
        int rc = admin_run_capture(a, st, sizeof st);
        st[strcspn(st, "\n")] = 0;
        char *g = small_file(CGROUP, 4096);
        int people = g && strstr(g, "populated 1");
        free(g);
        if (!rc && !people && (!strcmp(st, "inactive") || !strcmp(st, "failed"))) return 1;
        usleep(100000);
    }
    return 0;
}

/* Stops it whatever it seems to be doing. What starts it is stopped first, so it isn't started again behind this. 0 only
 * when nothing of it is left */
static int stop_all(void) {
    /* somebody else's start can take a stop's place in systemd's queue: with the note there it won't start, so once more */
    for (int i = 0; i < 5; i++) {
        int rc = ctl("stop", NULL, PATH_UNIT) | ctl("stop", NULL, NET_UNIT) | ctl("stop", NULL, UNIT);
        if (STEP("at rest")) return -1;
        if (!rc && at_rest()) return 0;
    }
    return -1;
}

/* off, for good: not running, not at the next start, not announced. 0, or -1 when something of it stayed */
static int turn_off(void) {
    int bad = gone(AVAHI_FILE);
    unlink(AVAHI_FILE ".new");
    if (is_on() && (ctl("disable", NULL, PATH_UNIT) || ctl("disable", NULL, NET_UNIT))) bad = -1;
    if (stop_all()) bad = -1;
    return is_on() ? -1 : bad;
}

/* systemd stops trying after a few starts close together, so that a service that fails doesn't loop; the person's own
 * changes, one after another, are not that */
static void forget_starts(void) {
    static const char *const u[] = { UNIT, NET_UNIT, PATH_UNIT, NULL };
    for (int i = 0; u[i]; i++) { const char *const a[] = { SYSTEMCTL, "reset-failed", u[i], NULL }; admin_run_quiet(a); }
}

/* ---- the networks where it is on ---- */

/* the ones this computer is on now, as lord-sharenet will see them. A router may not have been heard from yet, right after
 * connecting: a few seconds are given. How many; -1: it couldn't be asked */
static int networks_now(ShSeen *v) {
#ifdef FILESHARE_TEST
    return fileshare_test_networks(v);
#endif
    static ShLook k;
    int n = -1;
    if (shn_open(&k)) return -1;
    for (int i = 0; i < 20; i++) {
        n = shn_look(&k, v, SHN_SEEN);
        int wait = 0;
        for (int j = 0; j < n; j++) wait |= v[j].why == SHN_ROUTER;
        if (n > 0 && !wait) break;
        usleep(200000);
    }
    shn_close(&k);
    return n;
}
static int networks_read(ShNet *v) {
    size_t len = 0;
    char *t = shfile_read(NETWORKS, SHN_FILE_MAX, &len);
    int n = t ? shn_parse(t, len, v, SHN_KNOWN) : 0;
    free(t);
    return n < 0 ? 0 : n;                       /* unreadable: none, so it is paused everywhere */
}
static int is_known(const ShNet *k, int n, const ShSeen *s) {
    for (int i = 0; i < n; i++) if (s->why == SHN_FULL && shn_same(&k[i], &s->net)) return 1;
    return 0;
}
/* will lord-sharenet say "here"? */
static int on_known_network(void) {
    static ShNet k[SHN_KNOWN];
    static ShSeen v[SHN_SEEN];
    int nk = networks_read(k), n = nk ? networks_now(v) : 0;
    for (int i = 0; i < n; i++) if (!is_known(k, nk, &v[i])) return 0;
    return n > 0;
}
/* adds the networks of now to the ones there were (keep), or to none: turned on anew, only this one counts. The oldest one
 * goes when there are too many. 0, or -1 */
static int networks_add(const ShSeen *v, int n, int keep) {
    static ShNet k[SHN_KNOWN];
    static char t[SHN_FILE_MAX];
    int nk = keep ? networks_read(k) : 0;
    for (int i = 0; i < n; i++) {
        if (is_known(k, nk, &v[i])) continue;
        if (nk == SHN_KNOWN) memmove(k, k + 1, sizeof k[0] * (size_t)--nk);
        k[nk++] = v[i].net;
    }
    size_t len = shn_format(k, nk, t, sizeof t);
    return !len || STEP("write") || shfile_write(NETWORKS, t, len, 0600, (gid_t)-1) ? -1 : 0;
}

/* a change begins: noted on the disk, then nothing of the service is left. 0; or -1 with nothing changed, and then the
 * caller turns sharing off (change_broken) */
static int change_open(const ShAcct *a, const char *what) {
    char line[128];
    int n = snprintf(line, sizeof line, "%s\n", what);
    if (n < 0 || (size_t)n >= sizeof line || STEP("write") || shfile_write(SH_PENDING, line, (size_t)n, 0600, (gid_t)-1)) return failed("noting the change");
    shfile_sync(SH_PENDING);
    /* always, not only when it looks active: the note stops every start after it, and this every one before it */
    if (stop_all()) return failed("stopping the service");
    return make_dirs(a);
}

/* it is whole: the note goes, and if sharing is on it starts again, by its own way: lord-sharenet looks at the network,
 * and systemd starts smbd if it is a known one. Elsewhere it stays paused, which is no failure. With nothing left to share,
 * or with Samba removed meanwhile, it is off */
static int change_close(const ShList *l) {
    if (is_on() && (!l->count || !smbd_here()) && turn_off()) return -1;
    if (gone(SH_PENDING)) return -1;
    shfile_sync(SH_PENDING);
    if (!is_on()) return 0;
    forget_starts();
    if (ctl("restart", NULL, NET_UNIT) || ctl("restart", NULL, PATH_UNIT)) return failed("starting the service");
    for (int i = 0; i < 80 && on_known_network(); i++) {
        if (unit_active(UNIT)) return 0;
        usleep(100000);
    }
    return on_known_network() ? failed("starting the service") : 0;
}

/* it can't be made whole: off. The note stays, so nothing starts, and the next action puts it right */
static void change_broken(void) { if (turn_off()) failed("turning it off"); }

/* the names with a sharing password, " ana bob ". 0; -1 when the database is there and couldn't be read */
static int with_password(const ShAcct *a, char *out, size_t cap) {
    char *t = malloc(65536);
    size_t n = 1;
    snprintf(out, cap, " ");
    const char *const list[] = { PDBEDIT, TOOL_LOCKS, "-s", SH_CONF, "-L", NULL };
    int r = access(PASSDB, F_OK) ? 0 : -1;
    if (r && t && HAVE(PDBEDIT) && !access(SH_CONF, F_OK) && !STEP("pdbedit -L") && run_share(a, list, NULL, t, 65536) == 0) {
        r = 0;
        for (char *save = NULL, *l = strtok_r(t, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
            char *c = strchr(l, ':');
            if (!c) continue;
            *c = 0;
            if (sh_user_ok(l) && n + strlen(l) + 2 < cap) n += (size_t)snprintf(out + n, cap - n, "%s ", l);
        }
    }
    free(t);
    return r;
}
static int has(const char *set, const char *name) {
    char w[SH_USER_MAX + 3];
    snprintf(w, sizeof w, " %s ", name);
    return strstr(set, w) != NULL;
}

/* takes a name out of the password database. Without pdbedit (Samba was removed) nothing can take out one name, so the
 * whole database goes: nothing reads it, and a later account of that name must not find it */
static int drop_password(const ShAcct *a, const char *name) {
    if (access(PASSDB, F_OK)) return 0;
    if (!HAVE(PDBEDIT)) return gone(PASSDB);
    char set[4096];
    if (!sh_user_ok(name) || with_password(a, set, sizeof set)) return -1;
    if (!has(set, name)) return 0;
    const char *const del[] = { PDBEDIT, TOOL_LOCKS, "-s", SH_CONF, "-x", "-u", name, NULL };
    if (!STEP("pdbedit -x")) run_share(a, del, NULL, NULL, 0);
    return with_password(a, set, sizeof set) || has(set, name) ? -1 : 0;
}

static struct passwd *person(const char *name) {
    struct passwd *pw = sh_user_ok(name) ? getpwnam(name) : NULL;
    return pw && pw->pw_uid >= 1000 && pw->pw_uid < 60000 ? pw : NULL;
}

static int remove_everything(int *kept);
static int forget_person(const ShAcct *a, ShList *l, uid_t uid, const char *name);

/* A change that was left halfway (SH_PENDING). Off first, whatever it was; then:
 *   password <user>     that person has none: which of the two would be there is not known
 *   user <uid> <name>   the account's things go, as they were going
 *   remove              the removal is finished
 * and the configuration is made again from the list. 0, or -1: still halfway, still off */
static int recover(const ShAcct *a, ShList *l) {
    size_t n = 0;
    char *t = shfile_read(SH_PENDING, 256, &n), name[SH_USER_MAX] = "";
    unsigned uid = 0;
    int kept, touched, bad = turn_off();
    if (t && !strcmp(t, "remove\n")) { free(t); return bad || remove_everything(&kept) || make_dirs(a) || shfile_load(SH_SHARES, l) ? -1 : 0; }
    if (bad || make_dirs(a) || shfile_load(SH_SHARES, l)) { free(t); return -1; }
    if (t && sscanf(t, "password %32s", name) == 1) bad = drop_password(a, name);
    else if (t && sscanf(t, "user %u %32s", &uid, name) == 2) bad = forget_person(a, l, (uid_t)uid, name);
    free(t);
    if (bad || save_list(a, l, &touched) || gone(SH_PENDING)) return -1;
    shfile_sync(SH_PENDING);
    return 0;
}

/* what every action that changes something starts with: the account, the folders, the list, and nothing left halfway.
 * NULL, or the error's code */
static const char *begin(ShAcct *a, ShList *l) {
    struct stat st;
    if (one_at_a_time() < 0 || share_account(a)) return "fileshare.notReady";
    if (!lstat(SH_PENDING, &st)) return recover(a, l) ? "fileshare.notReady" : NULL;
    return make_dirs(a) || shfile_load(SH_SHARES, l) ? "fileshare.notReady" : NULL;
}

static ShList list;                             /* 170 KB: not on the stack. An action is its own process */

/* ---- actions ---- */

void fileshare_act_prepare(const AdminReq *r, const char *arg, size_t len) {
    (void)r; (void)arg;
    ShAcct a;
    if (len) { admin_err("admin.invalidArgument", NULL); return; }
    const char *e = begin(&a, &list);
    if (e) { admin_err(e, NULL); return; }
    if (other_samba()) { admin_err("fileshare.otherSamba", NULL); return; }
    size_t n = 0;
    char *was = shfile_read(MASKED, 1024, &n), text[1024];
    snprintf(text, sizeof text, "%s", was ? was : "");
    free(was);
    /* noted before it is made: a mask of LordOS's is always one the list has */
    for (int i = 0; debian_units[i]; i++) {
        char p[128];
        if (mask_link(debian_units[i], p, sizeof p) != 0) continue;
        if (!strstr(text, debian_units[i])) { strncat(text, debian_units[i], sizeof text - strlen(text) - 1); strncat(text, "\n", sizeof text - strlen(text) - 1); }
        if (STEP("write") || shfile_write(MASKED, text, strlen(text), 0600, (gid_t)-1) || STEP("mask") || symlink("/dev/null", p)) { admin_err("fileshare.notReady", NULL); return; }
    }
    const char *const reload[] = { SYSTEMCTL, "daemon-reload", NULL };
    admin_run(reload);
    /* pdbedit needs a configuration; an interrupted one is only a file nothing uses yet */
    int touched;
    if (access(SH_CONF, F_OK) && (e = save_list(&a, &list, &touched))) { admin_err(e, NULL); return; }
    admin_ok("fileshare.saved", NULL);
}

/* all the masks must be there while Samba is (a prepare killed halfway makes only some): without one, the package's own
 * root smbd could start at the next boot */
static int masks_ok(void) {
    char p[PATH_MAX];
    for (int i = 0; debian_units[i]; i++) if (mask_link(debian_units[i], p, sizeof p) != 1) return 0;
    return 1;
}

/* the answer to "on": the networks it was said of, by their names */
static void say_on(const ShSeen *v, const int *fresh, int n) {
    char all[SHN_SEEN * 40] = "";
    int wired = 0, any = 0;
    for (int i = 0; i < n; i++) if (fresh[i]) {
        char name[33];
        if (!v[i].net.wifi) { wired = 1; continue; }
        if (!net_ssid_text(v[i].net.ssid, (size_t)v[i].net.ssid_len, name, sizeof name)) snprintf(name, sizeof name, "Wi-Fi");
        size_t k = strlen(all);
        snprintf(all + k, sizeof all - k, "%s%s", any++ ? ", " : "", name);
    }
    if (any) admin_ok(wired ? "fileshare.onBoth" : "fileshare.onWifi", "name", all, NULL);
    else admin_ok(wired ? "fileshare.onWired" : "fileshare.on", NULL);
}

void fileshare_act_set(const AdminReq *r, const char *arg, size_t len) {
    ShAcct a;
    char w[8 + SHN_SEEN * SHN_ID], *f[1 + SHN_SEEN];
    int ids = 0;
    if (!len || len >= sizeof w) { admin_err("admin.invalidArgument", NULL); return; }
    memcpy(w, arg, len);
    for (size_t i = 0; i + 1 < len; i++) ids += w[i] == '\n';
    if (ids > SHN_SEEN || sh_lines(w, len, f, 1 + ids) || (strcmp(w, "on") && (strcmp(w, "off") || ids))) { admin_err("admin.invalidArgument", NULL); return; }
    for (int i = 1; i <= ids; i++) if (!shn_id_ok(f[i])) { admin_err("admin.invalidArgument", NULL); return; }
    if (!strcmp(w, "off")) {
        /* noted while it is halfway, where there is something to note it in: a shutdown in the middle doesn't leave it on */
        int noted = 0;
        if (one_at_a_time() >= 0 && !access(SH_ETC, F_OK) && access(SH_PENDING, F_OK)) noted = !STEP("write") && !shfile_write(SH_PENDING, "off\n", 4, 0600, (gid_t)-1);
        if (turn_off()) { admin_err("sys.programError", "program", "systemctl", NULL); return; }
        if (noted) { gone(SH_PENDING); shfile_sync(SH_PENDING); }
        admin_ok("fileshare.off", NULL);
        return;
    }
    const char *e = begin(&a, &list);
    if (e) { admin_err(e, NULL); return; }
    if (!smbd_here()) { admin_err("fileshare.notInstalled", NULL); return; }
    if (!masks_ok()) { admin_err("fileshare.otherSamba", NULL); return; }
    if (!list.count) { admin_err("fileshare.needsFolder", NULL); return; }
    char set[4096];
    int ready = 0;
    if (with_password(&a, set, sizeof set)) { admin_err("fileshare.notReady", NULL); return; }
    for (int i = 0; i < list.count; i++) if (has(set, list.s[i].user)) ready = 1;
    if (!ready) { admin_err("fileshare.needsPassword", "name", r->user, NULL); return; }
    /* where: every network of now must be one that can be recognised later. Otherwise it isn't turned on at all, rather than
     * on in a place that any other network could pass for */
    static ShSeen now[SHN_SEEN];
    int nn = networks_now(now), keep = is_on();
    for (int i = 0; i < nn; i++) if (now[i].why == SHN_OPEN) {
        char name[33];
        admin_err("fileshare.networkOpen", "name", net_ssid_text(now[i].net.ssid, (size_t)now[i].net.ssid_len, name, sizeof name) ? name : "Wi-Fi", NULL);
        return;
    }
    for (int i = 0; i < nn; i++) if (now[i].why != SHN_FULL) nn = -1;
    if (nn <= 0) { admin_err("fileshare.networkUnknown", NULL); return; }
    /* while it is on this approves another network: only the ones that were on the screen when the person said yes. A notice
     * can be hours old, and a computer that moved is in a place nobody chose */
    static ShNet had[SHN_KNOWN];
    int fresh[SHN_SEEN], nh = keep ? networks_read(had) : 0;
    for (int i = 0; i < nn; i++) {
        char id[SHN_ID];
        int shown = !keep && !ids;
        shn_id(&now[i].net, id);
        fresh[i] = !is_known(had, nh, &now[i]);
        for (int k = 1; k <= ids; k++) shown |= !strcmp(f[k], id);
        if (fresh[i] && !shown) { admin_err("fileshare.networkChanged", NULL); return; }
    }
    /* enabled while the note keeps it from starting, and started when all of it is there */
    int touched;
    struct stat st;
    if (change_open(&a, "on")) { change_broken(); admin_err("fileshare.notReady", NULL); return; }
    if ((e = save_list(&a, &list, &touched))) { change_broken(); admin_err(e, NULL); return; }
    int bad = networks_add(now, nn, keep) || ctl("enable", NULL, PATH_UNIT) || ctl("enable", NULL, NET_UNIT);
    /* being found by name is a comfort: without the announcement the address works */
    if (!bad && !lstat(AVAHI_DIR, &st) && S_ISDIR(st.st_mode) && !STEP("write")) shfile_write(AVAHI_FILE, avahi_text, strlen(avahi_text), 0644, (gid_t)-1);
    if (bad || change_close(&list)) { change_broken(); admin_err("fileshare.startFailed", NULL); return; }
    say_on(now, fresh, nn);
}

static const char *folder_error(ShFolder f) {
    switch (f) {
    case SHF_HOME: return "fileshare.folderHome";
    case SHF_OWNER: return "fileshare.folderOwner";
    case SHF_PROTECTED: return "fileshare.folderProtected";
    case SHF_VAULT: return "fileshare.folderVault";
    case SHF_FS: return "fileshare.folderFs";
    default: return "fileshare.folderGone";
    }
}

/* the list as it now is, whole or not at all; the answer to the person */
static void save_change(const ShAcct *a, const char *what) {
    int touched = 0;
    if (change_open(a, what)) { change_broken(); admin_err("fileshare.notReady", NULL); return; }
    const char *e = save_list(a, &list, &touched);
    if (e && touched) { change_broken(); admin_err(e, NULL); return; }
    /* refused before anything changed: the old list and the old configuration go on together */
    if (e && shfile_load(SH_SHARES, &list)) { change_broken(); admin_err(e, NULL); return; }
    if (change_close(&list)) { change_broken(); admin_err("fileshare.startFailed", NULL); return; }
    if (e) admin_err(e, NULL); else admin_ok("fileshare.saved", NULL);
}

static void folder_set(const AdminReq *r, const ShAcct *a, char *const f[5]) {
    static ShShare s;
    if (!sh_name_ok(f[0])) { admin_err("fileshare.badName", NULL); return; }
    if (r->uid < 1000 || r->uid >= 60000 || sh_folder_args(f, r->user, &s)) { admin_err("admin.invalidArgument", NULL); return; }
    for (int i = 0; i < s.npeople; i++) if (!person(s.people[i].name)) { admin_err("users.invalid", NULL); return; }
    ShShare *was = sh_find(&list, s.name);
    if (was && was->uid != r->uid) { admin_err("fileshare.nameTaken", "name", s.name, NULL); return; }
    int n = was ? was->n : sh_free_number(&list);
    if (!n) { admin_err("fileshare.tooMany", "count", lerr_int(SH_MAX), NULL); return; }
    int fd;
    ShFolder ok = shf_open(s.path, r->home, r->user, r->uid, r->gid, &fd, &s.ino);
    if (ok != SHF_OK) { admin_err(folder_error(ok), NULL); return; }
    close(fd);
    s.n = n;
    s.uid = r->uid;
    if (was) *was = s; else list.s[list.count++] = s;
    save_change(a, "folder");
}

void fileshare_act_folder(const AdminReq *r, const char *arg, size_t len) {
    ShAcct a;
    char *buf = len < SH_FILE_MAX ? malloc(len + 1) : NULL, *f[6];
    if (!buf) { admin_err("admin.invalidArgument", NULL); return; }
    memcpy(buf, arg, len);
    int set = len > 4 && !memcmp(arg, "set\n", 4), rem = len > 7 && !memcmp(arg, "remove\n", 7);
    if (sh_lines(buf, len, f, set ? 6 : 2) || (!set && !rem)) { admin_err("admin.invalidArgument", NULL); free(buf); return; }
    const char *e = begin(&a, &list);
    if (e) admin_err(e, NULL);
    else if (set) folder_set(r, &a, f + 1);
    else {
        ShShare *s = sh_name_ok(f[1]) ? sh_find(&list, f[1]) : NULL;
        if (!s || s->uid != r->uid) admin_err("admin.invalidArgument", NULL);
        else {
            memmove(s, s + 1, (size_t)(&list.s[list.count] - (s + 1)) * sizeof *s);
            list.count--;
            save_change(&a, "folder");
        }
    }
    free(buf);
}

/* typed text of a password: no line break, no control character, a sane size */
static int pass_ok(const char *s) {
    size_t n = strlen(s);
    if (n > 256) return 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) if (*p < 32 || *p == 127) return 0;
    return 1;
}
static size_t characters(const char *s) {
    size_t n = 0;
    for (; *s; s++) if (((unsigned char)*s & 0xc0) != 0x80) n++;
    return n;
}

static void password_set(const ShAcct *a, const char *user, const char *pass) {
    long long secs = 0;
    struct passwd *pw = person(user);
    if (!pw) { admin_err("users.invalid", NULL); return; }
    uid_t uid = pw->pw_uid;
    if (!pass_ok(pass)) { admin_err("admin.invalidArgument", NULL); return; }
    if (characters(pass) < PASS_MIN) { admin_err("fileshare.passwordShort", "count", lerr_int(PASS_MIN), NULL); return; }
    if (!smbd_here()) { admin_err("fileshare.notInstalled", NULL); return; }
    /* Samba keeps an unsalted hash, so it must not be one of the login password. The answer tells whether a guess is that
     * password: it goes under the same limit on guessing as every other place that could (verify_limit.h) */
    int same = users_same_as_login(user, uid, pass, &secs);
    if (same < 0) {
        if (secs > 0) { char s[24]; snprintf(s, sizeof s, "%lld", secs); admin_err("users.verifyLocked", "seconds", s, NULL); }
        else admin_err("users.rescueBusy", NULL);
        return;
    }
    if (same) { admin_err("fileshare.sameAsLogin", NULL); return; }
    /* The limit on guessing first, so no password is ever there without it: ten wrong ones block that account for five
     * minutes, from the network only. Then the old one goes, and last the new one comes: pdbedit writes the account, its
     * password and that it may be used in one transaction (it can't add one that is switched off: "-a" always leaves the
     * account usable), so there is nothing to finish after it. The service is stopped all along. If anything fails, that
     * person has no sharing password and is told so: never the old one still working, never one half made */
    static const char *const policy[][2] = { { "bad lockout attempt", "10" }, { "lockout duration", "5" }, { "reset count minutes", "5" } };
    char what[64], in[2 * 256 + 3];
    snprintf(what, sizeof what, "password %s", user);
    int touched, rc = 0;
    if (change_open(a, what)) { change_broken(); admin_err("fileshare.notReady", NULL); return; }
    if (access(SH_CONF, F_OK) && save_list(a, &list, &touched)) { change_broken(); admin_err("fileshare.notReady", NULL); return; }
    for (size_t i = 0; i < sizeof policy / sizeof policy[0] && !rc; i++) {
        const char *const p[] = { PDBEDIT, TOOL_LOCKS, "-s", SH_CONF, "-P", policy[i][0], "-C", policy[i][1], NULL };
        rc = STEP("pdbedit -P") ? 1 : run_share(a, p, NULL, NULL, 0);
    }
    if (!rc) rc = drop_password(a, user);
    if (!rc) {
        int n = snprintf(in, sizeof in, "%s\n%s\n", pass, pass);
        const char *const add[] = { PDBEDIT, TOOL_LOCKS, "-s", SH_CONF, "-t", "-a", "-u", user, NULL };
        rc = n > 0 && (size_t)n < sizeof in && !STEP("pdbedit -a") ? run_share(a, add, in, NULL, 0) : -1;
        explicit_bzero(in, sizeof in);
        char set[4096];
        if (!rc && (with_password(a, set, sizeof set) || !has(set, user))) rc = -1;
    }
    if (rc && drop_password(a, user)) { change_broken(); admin_err("fileshare.passwordStuck", "name", user, NULL); return; }
    if (change_close(&list)) {
        /* saved, but sharing doesn't start with it: taken back like any other failure, under a note of its own again */
        change_broken();
        snprintf(in, sizeof in, "%s\n", what);
        int held = !shfile_write(SH_PENDING, in, strlen(in), 0600, (gid_t)-1);
        int stuck = make_dirs(a) || drop_password(a, user);
        if (!stuck && held) { gone(SH_PENDING); shfile_sync(SH_PENDING); }
        admin_err(stuck ? "fileshare.passwordStuck" : "fileshare.passwordFailed", "name", user, NULL);
        return;
    }
    if (rc) admin_err("fileshare.passwordFailed", "name", user, NULL); else admin_ok("fileshare.saved", NULL);
}

static void password_remove(const ShAcct *a, const char *user) {
    char what[64];
    snprintf(what, sizeof what, "password %s", user);
    if (change_open(a, what)) { change_broken(); admin_err("fileshare.notReady", NULL); return; }
    if (drop_password(a, user)) { change_broken(); admin_err("fileshare.passwordStuck", "name", user, NULL); return; }
    if (change_close(&list)) { change_broken(); admin_err("fileshare.startFailed", NULL); return; }     /* and whoever was connected with it is cut */
    admin_ok("fileshare.saved", NULL);
}

void fileshare_act_password(const AdminReq *r, const char *arg, size_t len) {
    (void)r;
    ShAcct a;
    char buf[512], *f[3];
    int set = len > 4 && !memcmp(arg, "set\n", 4), rem = len > 7 && !memcmp(arg, "remove\n", 7);
    if (len >= sizeof buf) { admin_err("admin.invalidArgument", NULL); return; }
    memcpy(buf, arg, len);
    const char *e = NULL;
    if ((!set && !rem) || sh_lines(buf, len, f, set ? 3 : 2)) admin_err("admin.invalidArgument", NULL);
    else if ((e = begin(&a, &list))) admin_err(e, NULL);
    else if (set) password_set(&a, f[1], f[2]);
    else if (!person(f[1])) admin_err("users.invalid", NULL);
    else password_remove(&a, f[1]);
    explicit_bzero(buf, sizeof buf);
}

void fileshare_act_devices(const AdminReq *r, const char *arg, size_t len) {
    (void)r;
    ShAcct a;
    char w[8], *f[1];
    if (len >= sizeof w) { admin_err("admin.invalidArgument", NULL); return; }
    memcpy(w, arg, len);
    if (sh_lines(w, len, f, 1) || (strcmp(w, "recent") && strcmp(w, "older"))) { admin_err("admin.invalidArgument", NULL); return; }
    const char *e = begin(&a, &list);
    if (e) { admin_err(e, NULL); return; }
    list.older = w[0] == 'o';
    save_change(&a, "devices");
}

/* Read only. LOG lines of JSON: "fileshare {…}" once, then "share {…}" for each. Another administrator's folders are named
 * with their owner and without a path. Never a hash, never whether a password is anything but set. */
void fileshare_act_status(const AdminReq *r, const char *arg, size_t len) {
    (void)arg;
    ShAcct a;
    if (len) { admin_err("admin.invalidArgument", NULL); return; }
    int lk = one_at_a_time();
    struct stat half;
    /* a change left halfway reads as broken and off: the unit doesn't start, and the next change puts it right */
    int broken = lk < 0 || share_account(&a) || shfile_load(SH_SHARES, &list) || !lstat(SH_PENDING, &half);
    char set[4096] = " ";
    if (!broken && with_password(&a, set, sizeof set)) broken = 1;
    int active = unit_active(UNIT);
    char *o = malloc(ADMIN_LINE_MAX);
    if (!o) { admin_err("admin.actionFailed", NULL); return; }
    size_t n = (size_t)snprintf(o, ADMIN_LINE_MAX, "fileshare {\"installed\":%s,\"on\":%s,\"active\":%s,\"broken\":%s,\"devices\":\"%s\",\"passwords\":[",
                                smbd_here() ? "true" : "false", is_on() && !broken ? "true" : "false", active ? "true" : "false", broken ? "true" : "false", list.older ? "older" : "recent");
    int k = 0;
    for (char *save = NULL, *u = strtok_r(set, " ", &save); u; u = strtok_r(NULL, " ", &save)) n += (size_t)snprintf(o + n, ADMIN_LINE_MAX - n, "%s\"%s\"", k++ ? "," : "", u);
    snprintf(o + n, ADMIN_LINE_MAX - n, "]}");
    admin_say("LOG", "%s", o);                  /* i18n-ok: data, read by sdk/filesharemodel.js */
    for (int i = 0; i < list.count; i++) {
        const ShShare *s = &list.s[i];
        int mine = s->uid == r->uid;
        ShFolder st = SHF_OK;
        if (active) {                           /* what the service really has: a mount at its number */
            char p[64], up[64];
            struct stat x, y;
            snprintf(p, sizeof p, SH_MOUNTS "/%d", s->n);
            snprintf(up, sizeof up, SH_MOUNTS);
            if (lstat(p, &x) || lstat(up, &y) || x.st_dev == y.st_dev) st = SHF_GONE;
        }
        if (mine && (!active || st != SHF_OK)) {
            int fd;
            uint64_t ino;
            ShFolder c = shf_open(s->path, r->home, r->user, r->uid, r->gid, &fd, &ino);
            if (c == SHF_OK) { close(fd); if (ino != s->ino) c = SHF_MOVED; }
            if (c != SHF_OK) st = c;
        }
        n = (size_t)snprintf(o, ADMIN_LINE_MAX, "share {\"name\":");
        n += json_quote(o + n, ADMIN_LINE_MAX - n, s->name);
        n += (size_t)snprintf(o + n, ADMIN_LINE_MAX - n, ",\"owner\":\"%s\",\"mine\":%s,\"access\":\"%s\",\"guests\":%s,\"state\":\"%s\"", s->user, mine ? "true" : "false",
                              s->rw ? "rw" : "ro", s->guests ? "true" : "false", shf_word(st));
        if (mine) {
            n += (size_t)snprintf(o + n, ADMIN_LINE_MAX - n, ",\"path\":");
            n += json_quote(o + n, ADMIN_LINE_MAX - n, s->path);
            n += (size_t)snprintf(o + n, ADMIN_LINE_MAX - n, ",\"people\":{");
            for (int j = 0; j < s->npeople; j++) n += (size_t)snprintf(o + n, ADMIN_LINE_MAX - n, "%s\"%s\":\"%s\"", j ? "," : "", s->people[j].name, s->people[j].rw ? "rw" : "ro");
            n += (size_t)snprintf(o + n, ADMIN_LINE_MAX - n, "}");
        }
        snprintf(o + n, ADMIN_LINE_MAX - n, "}");
        admin_say("LOG", "%s", o);              /* i18n-ok: data */
    }
    free(o);
    admin_ok("fileshare.saved", NULL);
}

/* what is in a folder of the share account's own: it may hold anything a break-in left, so nothing is followed, another
 * file system is never entered, and the depth is bounded */
static int empty_dir(int dir, dev_t dev, int depth) {
    DIR *d = fdopendir(dir);
    if (!d) { close(dir); return -1; }
    int bad = 0;
    for (struct dirent *e; (e = readdir(d));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        struct stat st;
        if (fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW)) { bad = 1; continue; }
        if (!S_ISDIR(st.st_mode)) { if (unlinkat(dirfd(d), e->d_name, 0)) bad = 1; continue; }
        int sub = depth < 8 && st.st_dev == dev ? openat(dirfd(d), e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1;
        if (sub < 0 || fstat(sub, &st) || st.st_dev != dev) { if (sub >= 0) close(sub); bad = 1; continue; }
        if (empty_dir(sub, dev, depth + 1) || unlinkat(dirfd(d), e->d_name, AT_REMOVEDIR)) bad = 1;
    }
    closedir(d);
    return bad ? -1 : 0;
}
static int remove_dir(const char *path) {
    struct stat st;
    int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return errno == ENOENT ? 0 : -1;
    if (fstat(fd, &st)) { close(fd); return -1; }
    return empty_dir(fd, st.st_dev, 0) || rmdir(path) ? -1 : 0;
}

/* Off is already certain. The configuration goes first and the note last, so no step leaves something that can start */
static int remove_everything(int *kept) {
    /* the shared folders are never here: the unit took its mounts off, and one that stayed keeps SH_MOUNTS from going */
    int bad = 0;
    struct stat s, u;
    char p[PATH_MAX];
    static const char *const files[] = { SH_CONF, SH_CONF ".try", SH_CONF ".try.new", SH_SHARES, SH_SHARES ".new", NETWORKS, NETWORKS ".new", MASKED ".new", NULL };
    for (int i = 0; files[i]; i++) if (gone(files[i])) bad = 1;
    for (int n = 1; n <= SH_MAX; n++) {
        snprintf(p, sizeof p, SH_MOUNTS "/%d", n);
        if (lstat(p, &s)) continue;
        if (lstat(SH_MOUNTS, &u) || s.st_dev != u.st_dev || rmdir(p)) bad = 1;
    }
    if (rmdir(SH_MOUNTS) && errno != ENOENT) bad = 1;
    if (STEP("rmdir") || remove_dir(SH_LOCKDIR) || remove_dir(SH_TOOLS) || (rmdir(SH_RUN) && errno != ENOENT)) bad = 1;
    if (STEP("rmdir") || remove_dir(SH_VAR)) bad = 1;
    /* Samba still here (something else needs it): LordOS's masks stay, so its root smbd doesn't start by itself */
    *kept = HAVE(SMBD);
    if (!*kept && !bad) {
        size_t n = 0;
        char *t = shfile_read(MASKED, 1024, &n);
        for (int i = 0; t && debian_units[i]; i++) if (strstr(t, debian_units[i]) && mask_link(debian_units[i], p, sizeof p) == 1 && gone(p)) bad = 1;
        free(t);
        if (!bad && gone(MASKED)) bad = 1;
        const char *const reload[] = { SYSTEMCTL, "daemon-reload", NULL };
        admin_run(reload);
    }
    if (bad || gone(SH_PENDING)) return -1;
    shfile_sync(SH_PENDING);
    if (!*kept && rmdir(SH_ETC) && errno != ENOENT) return -1;
    return 0;
}

void fileshare_act_remove(const AdminReq *r, const char *arg, size_t len) {
    (void)r; (void)arg;
    ShAcct a;
    int kept = 0;
    struct stat st;
    if (len) { admin_err("admin.invalidArgument", NULL); return; }
    if (one_at_a_time() < 0 || share_account(&a)) { admin_err("fileshare.notReady", NULL); return; }
    /* noted first here too: what was asked is that nothing of it is left, and a half removal must not come back on */
    int noted = lstat(SH_ETC, &st) || (!STEP("write") && !shfile_write(SH_PENDING, "remove\n", 7, 0600, (gid_t)-1));
    if (turn_off()) { admin_err("sys.programError", "program", "systemctl", NULL); return; }
    if (!noted || remove_everything(&kept)) { admin_err("fileshare.notReady", NULL); return; }
    admin_ok(kept ? "fileshare.removedKept" : "fileshare.removed", NULL);
}

/* ---- accounts that come and go ---- */

/* their shares, their name on the others' and their password. Between change_open and change_close, or in recover */
static int forget_person(const ShAcct *a, ShList *l, uid_t uid, const char *name) {
    int touched, bad = 0;
    if (sh_drop_user(l, uid, name) && save_list(a, l, &touched)) bad = 1;
    if (sh_user_ok(name) && drop_password(a, name)) bad = 1;
    return bad ? -1 : 0;
}

int fileshare_user_gone(uid_t uid, const char *name) {
    struct stat st;
    if (lstat(SH_ETC, &st) && lstat(SH_VAR, &st)) return 0;     /* never used here */
    ShAcct a;
    char what[64], set[4096];
    /* a list that can't be read may be the one that shares what is theirs: it doesn't go on */
    if (begin(&a, &list)) { change_broken(); return -1; }
    /* nothing of theirs: the service isn't touched */
    static ShList copy;
    copy = list;
    int unread = with_password(&a, set, sizeof set);
    if (!sh_drop_user(&copy, uid, name) && !unread && !has(set, name) && (HAVE(PDBEDIT) || access(PASSDB, F_OK))) return 0;
    snprintf(what, sizeof what, "user %u %s", (unsigned)uid, name);
    if (change_open(&a, what) || forget_person(&a, &list, uid, name) || change_close(&list)) { change_broken(); return -1; }
    return 0;
}
