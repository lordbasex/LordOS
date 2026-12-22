/* fileshare_admin.c — folder sharing on the local network, as root, closed (GitHub #528; docs/FOLDER-SHARING.md; the
 * exception is in AGENTS.md, "Folder sharing").
 *
 *   fileshare-prepare                 Debian's own Samba units are masked before Samba is installed; refused when this
 *                                     computer already uses Samba by itself
 *   fileshare-set on|off              LordOS's own unit, lordos-fileshare.service, and its announcement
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
 * fields. /etc/samba and /var/lib/samba are only looked at, to see that Samba is in use. */
#include "fileshare_admin.h"
#include "shconf.h"
#include "shfile.h"
#include "shfolder.h"
#include "../sec/json.h"
#include "../users/users_admin.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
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
#include <unistd.h>

#define SYSTEMCTL  "/usr/bin/systemctl"
#define TESTPARM   "/usr/bin/testparm"
#define PDBEDIT    "/usr/bin/pdbedit"
#define SMBD       "/usr/sbin/smbd"
#define UNIT       "lordos-fileshare.service"
#define UNIT_WANTS "/etc/systemd/system/multi-user.target.wants/" UNIT
#define UNITS_DIR  "/etc/systemd/system"
#define MASKED     SH_ETC "/masked"
#define PASSDB     SH_VAR "/passdb.tdb"
#define LOCK       "/run/lordos/fileshare.lock"
#define AVAHI_DIR  "/etc/avahi/services"
#define AVAHI_FILE AVAHI_DIR "/lordos-fileshare.service"
#define PASS_MIN   10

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
    for (;;) {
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

/* ---- the system's state ---- */

static int one_at_a_time(void) {
    mkdir("/run/lordos", 0755);
    int fd = open(LOCK, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd >= 0) while (flock(fd, LOCK_EX) && errno == EINTR) {}
    return fd;                                  /* the action's process ends with it */
}

static int smbd_here(void) { return !access(SMBD, X_OK) && !access(PDBEDIT, X_OK) && !access(TESTPARM, X_OK); }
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
    int bad = fstat(fd, &st) || (st.st_uid != 0 && st.st_uid != uid) || fchown(fd, uid, gid) || fchmod(fd, mode);
    close(fd);
    return bad ? -1 : 0;
}
static int make_dirs(const ShAcct *a) {
    mkdir("/etc/lordos", 0755);
    /* the run folders are the service's own while it runs; between runs pdbedit needs its locks somewhere */
    return own_dir(SH_ETC, 0755, 0, 0) || own_dir(SH_VAR, 0700, a->uid, a->gid) || own_dir(SH_RUN, 0755, 0, 0) ||
           own_dir(SH_LOCKDIR, 0755, a->uid, a->gid) ? -1 : 0;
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
    if (!access(SMBD, F_OK)) {
        char *mine = small_file("/etc/samba/smb.conf", 65536), *theirs = small_file("/usr/share/samba/smb.conf", 65536);
        int differ = mine && theirs && strcmp(mine, theirs);
        free(mine);
        free(theirs);
        if (differ) return 1;
    }
    return port_taken() && !unit_active(UNIT);
}

/* ---- the list, the configuration and the service ---- */

/* the configuration is written beside the old one and tried first; then the list, then the configuration takes its place.
 * NULL, or an error's code with nothing changed */
static const char *save_list(const ShAcct *a, const ShList *l) {
    size_t cap = SH_FILE_MAX;
    char *t = malloc(cap);
    const char *e = "fileshare.notReady";
    size_t n = t ? sh_smbconf(l, t, cap) : 0;
    if (n && !shfile_write(SH_CONF ".try", t, n, 0640, a->gid)) {
        const char *const check[] = { TESTPARM, "-s", SH_CONF ".try", NULL };
        int tried = access(TESTPARM, X_OK) || run_share(a, check, NULL, NULL, 0) == 0;
        if (tried && (n = sh_format(l, t, cap)) && !shfile_write(SH_SHARES, t, n, 0600, (gid_t)-1) && !rename(SH_CONF ".try", SH_CONF)) e = NULL;
        else unlink(SH_CONF ".try");
    }
    free(t);
    return e;
}

static int stop_service(void) {
    unlink(AVAHI_FILE);
    const char *const a[] = { SYSTEMCTL, "disable", "--now", "--quiet", UNIT, NULL };
    return admin_run(a);
}

/* systemd stops trying after a few starts close together, so that a service that fails doesn't loop; the person's own
 * changes, one after another, are not that */
static void forget_starts(void) {
    const char *const a[] = { SYSTEMCTL, "reset-failed", UNIT, NULL };
    admin_run_quiet(a);
}

/* a change reaches the service that runs; one with nothing left to share is turned off */
static void apply_change(const ShList *l) {
    if (!l->count) { if (is_on()) stop_service(); return; }
    if (!is_on()) return;
    forget_starts();
    /* restart and not try-restart: one that failed starts again with what was just corrected */
    const char *const a[] = { SYSTEMCTL, "restart", UNIT, NULL };
    admin_run(a);
}

/* the names with a sharing password, " ana bob " */
static void with_password(const ShAcct *a, char *out, size_t cap) {
    char *t = malloc(65536);
    size_t n = 1;
    snprintf(out, cap, " ");
    const char *const list[] = { PDBEDIT, "-s", SH_CONF, "-L", NULL };
    if (t && !access(PASSDB, F_OK) && !access(PDBEDIT, X_OK) && !access(SH_CONF, F_OK) && run_share(a, list, NULL, t, 65536) == 0)
        for (char *save = NULL, *l = strtok_r(t, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
            char *c = strchr(l, ':');
            if (!c) continue;
            *c = 0;
            if (sh_user_ok(l) && n + strlen(l) + 2 < cap) n += (size_t)snprintf(out + n, cap - n, "%s ", l);
        }
    free(t);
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
    if (access(PDBEDIT, X_OK)) return unlink(PASSDB) ? -1 : 0;
    char set[4096];
    with_password(a, set, sizeof set);
    if (!has(set, name)) return 0;
    const char *const del[] = { PDBEDIT, "-s", SH_CONF, "-x", "-u", name, NULL };
    run_share(a, del, NULL, NULL, 0);
    with_password(a, set, sizeof set);
    return has(set, name) ? -1 : 0;
}

static struct passwd *person(const char *name) {
    struct passwd *pw = sh_user_ok(name) ? getpwnam(name) : NULL;
    return pw && pw->pw_uid >= 1000 && pw->pw_uid < 60000 ? pw : NULL;
}

/* what every action that changes something starts with: the account, the folders, the list. NULL, or the error's code */
static const char *begin(ShAcct *a, ShList *l) {
    if (one_at_a_time() < 0 || share_account(a) || make_dirs(a) || shfile_load(SH_SHARES, l)) return "fileshare.notReady";
    return NULL;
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
        if (shfile_write(MASKED, text, strlen(text), 0600, (gid_t)-1) || symlink("/dev/null", p)) { admin_err("fileshare.notReady", NULL); return; }
    }
    const char *const reload[] = { SYSTEMCTL, "daemon-reload", NULL };
    admin_run(reload);
    if (access(SH_CONF, F_OK) && (e = save_list(&a, &list))) { admin_err(e, NULL); return; }
    admin_ok("fileshare.prepared", NULL);
}

/* the masks must be there while Samba is: without one the package's own root smbd could start at the next boot */
static int masks_ok(void) {
    char p[128];
    return mask_link("smbd.service", p, sizeof p) == 1 && mask_link("nmbd.service", p, sizeof p) == 1;
}

void fileshare_act_set(const AdminReq *r, const char *arg, size_t len) {
    ShAcct a;
    char w[8], *f[1];
    if (len >= sizeof w) { admin_err("admin.invalidArgument", NULL); return; }
    memcpy(w, arg, len);
    if (sh_lines(w, len, f, 1) || (strcmp(w, "on") && strcmp(w, "off"))) { admin_err("admin.invalidArgument", NULL); return; }
    if (!strcmp(w, "off")) {
        if (one_at_a_time() < 0 || (is_on() || unit_active(UNIT) ? stop_service() : (unlink(AVAHI_FILE), 0))) { admin_err("sys.programError", "program", "systemctl", NULL); return; }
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
    with_password(&a, set, sizeof set);
    for (int i = 0; i < list.count; i++) if (has(set, list.s[i].user)) ready = 1;
    if (!ready) { admin_err("fileshare.needsPassword", "name", r->user, NULL); return; }
    if ((e = save_list(&a, &list))) { admin_err(e, NULL); return; }
    forget_starts();
    const char *const on[] = { SYSTEMCTL, "enable", "--now", "--quiet", UNIT, NULL };
    if (admin_run(on) || !unit_active(UNIT)) { stop_service(); admin_err("fileshare.startFailed", NULL); return; }
    struct stat st;
    if (!lstat(AVAHI_DIR, &st) && S_ISDIR(st.st_mode)) shfile_write(AVAHI_FILE, avahi_text, strlen(avahi_text), 0644, (gid_t)-1);
    admin_ok("fileshare.on", NULL);
}

static const char *folder_error(ShFolder f) {
    switch (f) {
    case SHF_HOME: return "fileshare.folderHome";
    case SHF_OWNER: return "fileshare.folderOwner";
    case SHF_PROTECTED: return "fileshare.folderProtected";
    case SHF_FS: return "fileshare.folderFs";
    default: return "fileshare.folderGone";
    }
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
    const char *e = save_list(a, &list);
    if (e) { admin_err(e, NULL); return; }
    apply_change(&list);
    admin_ok("fileshare.saved", NULL);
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
            if ((e = save_list(&a, &list))) admin_err(e, NULL);
            else { apply_change(&list); admin_ok("fileshare.saved", NULL); }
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
    if (access(SH_CONF, F_OK) && save_list(a, &list)) { admin_err("fileshare.notReady", NULL); return; }
    char in[2 * 256 + 3];
    int n = snprintf(in, sizeof in, "%s\n%s\n", pass, pass);
    const char *const add[] = { PDBEDIT, "-s", SH_CONF, "-t", "-a", "-u", user, NULL };
    int rc = n > 0 && (size_t)n < sizeof in ? run_share(a, add, in, NULL, 0) : -1;
    explicit_bzero(in, sizeof in);
    /* and an account blocked by wrong ones is open again with the new one */
    const char *const open_it[] = { PDBEDIT, "-s", SH_CONF, "-c", "[]", "-u", user, NULL };
    if (!rc) rc = run_share(a, open_it, NULL, NULL, 0);
    if (rc) { admin_err("fileshare.passwordFailed", NULL); return; }
    /* ten wrong ones block that account for five minutes, from the network only */
    static const char *const policy[][2] = { { "bad lockout attempt", "10" }, { "lockout duration", "5" }, { "reset count minutes", "5" } };
    for (size_t i = 0; i < sizeof policy / sizeof policy[0]; i++) {
        const char *const p[] = { PDBEDIT, "-s", SH_CONF, "-P", policy[i][0], "-C", policy[i][1], NULL };
        if (run_share(a, p, NULL, NULL, 0)) { drop_password(a, user); admin_err("fileshare.passwordFailed", NULL); return; }
    }
    admin_ok("fileshare.passwordSet", "name", user, NULL);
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
    else if (drop_password(&a, f[1])) admin_err("fileshare.passwordFailed", NULL);
    else { apply_change(&list); admin_ok("fileshare.saved", NULL); }        /* and whoever is connected with it is cut */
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
    if (!e) { list.older = w[0] == 'o'; e = save_list(&a, &list); }
    if (e) { admin_err(e, NULL); return; }
    apply_change(&list);
    admin_ok("fileshare.saved", NULL);
}

/* Read only. LOG lines of JSON: "fileshare {…}" once, then "share {…}" for each. Another administrator's folders are named
 * with their owner and without a path. Never a hash, never whether a password is anything but set. */
void fileshare_act_status(const AdminReq *r, const char *arg, size_t len) {
    (void)arg;
    ShAcct a;
    if (len) { admin_err("admin.invalidArgument", NULL); return; }
    int lk = one_at_a_time();
    int broken = lk < 0 || share_account(&a) || shfile_load(SH_SHARES, &list);
    char set[4096] = " ";
    if (!broken) with_password(&a, set, sizeof set);
    int active = unit_active(UNIT);
    char *o = malloc(ADMIN_LINE_MAX);
    if (!o) { admin_err("admin.actionFailed", NULL); return; }
    size_t n = (size_t)snprintf(o, ADMIN_LINE_MAX, "fileshare {\"installed\":%s,\"on\":%s,\"active\":%s,\"broken\":%s,\"devices\":\"%s\",\"passwords\":[",
                                smbd_here() ? "true" : "false", is_on() ? "true" : "false", active ? "true" : "false", broken ? "true" : "false", list.older ? "older" : "recent");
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
    admin_ok("fileshare.ready", NULL);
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

void fileshare_act_remove(const AdminReq *r, const char *arg, size_t len) {
    (void)r; (void)arg;
    if (len) { admin_err("admin.invalidArgument", NULL); return; }
    if (one_at_a_time() < 0 || ((is_on() || unit_active(UNIT)) && stop_service()) || unit_active(UNIT)) { admin_err("sys.programError", "program", "systemctl", NULL); return; }
    unlink(AVAHI_FILE);
    /* the shared folders are never here: the unit took its mounts off, and one that stayed keeps SH_MOUNTS from going */
    int bad = 0;
    struct stat s, u;
    char p[128];
    for (int n = 1; n <= SH_MAX; n++) {
        snprintf(p, sizeof p, SH_MOUNTS "/%d", n);
        if (lstat(p, &s)) continue;
        if (lstat(SH_MOUNTS, &u) || s.st_dev != u.st_dev || rmdir(p)) bad = 1;
    }
    if (rmdir(SH_MOUNTS) && errno != ENOENT) bad = 1;
    if (remove_dir(SH_LOCKDIR) || (rmdir(SH_RUN) && errno != ENOENT)) bad = 1;
    if (remove_dir(SH_VAR)) bad = 1;
    /* Samba still here (something else needs it): LordOS's masks stay, so its root smbd doesn't start by itself */
    int keep = !access(SMBD, F_OK);
    if (!keep) {
        size_t n = 0;
        char *t = shfile_read(MASKED, 1024, &n);
        for (int i = 0; t && debian_units[i]; i++) if (strstr(t, debian_units[i]) && mask_link(debian_units[i], p, sizeof p) == 1) unlink(p);
        free(t);
        unlink(MASKED);
        const char *const reload[] = { SYSTEMCTL, "daemon-reload", NULL };
        admin_run(reload);
    }
    static const char *const files[] = { SH_SHARES, SH_SHARES ".new", SH_CONF, SH_CONF ".try", SH_CONF ".try.new", MASKED ".new", NULL };
    for (int i = 0; files[i]; i++) if (unlink(files[i]) && errno != ENOENT) bad = 1;
    if (!keep && rmdir(SH_ETC) && errno != ENOENT) bad = 1;
    if (bad) { admin_err("fileshare.notReady", NULL); return; }
    admin_ok(keep ? "fileshare.removedKept" : "fileshare.removed", NULL);
}

/* ---- accounts that come and go ---- */

int fileshare_user_gone(uid_t uid, const char *name) {
    struct stat st;
    if (lstat(SH_ETC, &st) && lstat(SH_VAR, &st)) return 0;     /* never used here */
    ShAcct a;
    const char *e = begin(&a, &list);
    if (e) return -1;
    int bad = 0;
    if (sh_drop_user(&list, uid, name)) { if (save_list(&a, &list)) bad = 1; else apply_change(&list); }
    if (sh_user_ok(name) && drop_password(&a, name)) bad = 1;
    return bad ? -1 : 0;
}
