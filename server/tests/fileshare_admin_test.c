/* fileshare_admin_test.c — the fileshare-* actions with every step failing in turn, and with the helper dying before every
 * step in turn (src/share/fileshare_admin.c; docs/FOLDER-SHARING.md section 6.2). No root, no Samba, no systemd: the real
 * actions, compiled with SH_PREFIX in a scratch folder, over a made-up systemctl and a made-up pdbedit that keep what the
 * real ones do (the VM test, fileshare_vm.sh, checks those against the real ones).
 *
 * What must hold after any failure or death, and again after the next action:
 *   - the service runs only with a whole state: no SH_PENDING, and smb.conf is exactly the one the list gives;
 *   - what doesn't run can't start either while something is halfway;
 *   - an action that answered ERR never leaves the new password working, nor the old one when it says there is none;
 *   - a password is never there without the limit on guessing;
 *   - an action that answered OK did all of it.
 * The scratch folder is /tmp/lord-fileshare-admin-<uid>, written over at every run: nothing is removed. */
#include "../src/share/fileshare_admin.h"
#include "../src/share/shconf.h"
#include "../src/share/shfile.h"
#include "../src/share/shfolder.h"
#include "../src/share/shnet.h"
#include "../src/net/net.h"

#include <arpa/inet.h>

#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int checks, bad;

/* ---- the made-up machine: in memory shared with the children that run the actions ---- */
typedef struct { char user[33], pass[64]; } Entry;
typedef struct {
    int active, samba;                          /* the unit: 0 stopped, 1 runs, 2 on its way (starting, or waiting to be
                                                 * restarted): it runs at the action's next step unless it is stopped; the package is here */
    char ran_conf[16384];                       /* the configuration it read when it started */
    Entry db[8];
    int policy;                                 /* of the three limits on guessing, how many are set */
    int ndb_policy_when_added;                  /* and how many were when a password was last added */
    int net, why, wifi;                         /* the network it is on (0: none), how it is seen (ShWhy), and whether it is a Wi-Fi */
    int steps, fail_at, kill_at;                /* the step that fails, or where the helper dies; 0 none */
    char last[4096];                            /* the action's answer */
} World;
static World *w;

int fileshare_test_step(const char *what) {
    (void)what;
    w->steps++;
    if (w->active == 2) w->active = 1;          /* what had begun to start before the note was there gets there */
    if (w->kill_at == w->steps) _exit(99);
    return w->fail_at == w->steps;
}
int fileshare_test_have(const char *program) { (void)program; return w->samba; }

static int there(const char *p) { struct stat st; return !lstat(p, &st); }
#define WANTS SH_PREFIX "/etc/systemd/system/multi-user.target.wants/lordos-fileshare-net.service"

int fileshare_test_networks(ShSeen *v) {
    if (!w->net) return 0;
    memset(v, 0, sizeof *v);
    v->why = (ShWhy)w->why;
    v->net.family = AF_INET;
    v->net.gw[0] = 10; v->net.gw[3] = 1; v->net.mac[5] = (uint8_t)w->net;
    if (w->why == SHN_OPEN || w->wifi) { v->net.wifi = 1; v->net.ssid_len = 4; memcpy(v->net.ssid, "Cafe", 4); }
    return 1;
}
/* "Share here too" as the page asks for it: "on" and the network that was on the screen */
static const char *on_in(int net, int wifi) {
    char t[64];
    World was = *w;
    ShSeen v[1];
    char id[SHN_ID];
    w->net = net; w->why = SHN_FULL; w->wifi = wifi;
    fileshare_test_networks(v);
    *w = was;
    shn_id(&v[0].net, id);
    snprintf(t, sizeof t, "on\n%s", id);
    return strdup(t);
}
static int known_here(void) {                   /* lord-sharenet's answer */
    ShNet k[SHN_KNOWN];
    ShSeen v[1];
    size_t n;
    char *t = shfile_read(SH_ETC "/networks", SHN_FILE_MAX, &n);
    int c = t ? shn_parse(t, n, k, SHN_KNOWN) : 0, in = 0;
    free(t);
    if (fileshare_test_networks(v) != 1 || v[0].why != SHN_FULL) return 0;
    for (int i = 0; i < c; i++) in |= shn_same(&k[i], &v[0].net);
    return in;
}

static void unit_start(void) {
    size_t n;
    if (w->active || there(SH_PENDING) || !there(SH_CONF) || !w->samba || !known_here()) return;     /* the unit's conditions */
    char *t = shfile_read(SH_CONF, sizeof w->ran_conf - 1, &n);
    if (!t) return;
    memcpy(w->ran_conf, t, n + 1);
    free(t);
    w->active = 1;
}

int admin_run(const char *const a[]) {
    if (strcmp(a[0], "/usr/bin/systemctl")) return 127;
    if (!strcmp(a[1], "enable")) return strcmp(a[3], "lordos-fileshare-net.service") ? 0 : symlink("x", WANTS) && errno != EEXIST;
    if (!strcmp(a[1], "disable")) return strcmp(a[3], "lordos-fileshare-net.service") ? 0 : unlink(WANTS) && errno != ENOENT;
    if (!strcmp(a[1], "stop")) { w->active = 0; return 0; }
    if (!strcmp(a[1], "restart")) { if (strcmp(a[3], "lordos-fileshare.path")) w->active = 0; else unit_start(); return 0; }     /* a condition that isn't met is not a failure, as in systemd */
    if (!strcmp(a[1], "is-active")) return w->active == 1 && !strcmp(a[3], "lordos-fileshare.service") ? 0 : 3;
    return strcmp(a[1], "daemon-reload") && strcmp(a[1], "reset-failed");
}
int admin_run_quiet(const char *const a[]) { return admin_run(a); }
int admin_run_capture(const char *const a[], char *out, size_t cap) { (void)a; snprintf(out, cap, "%s\n", w->active == 2 ? "activating" : w->active ? "active" : "inactive"); return 0; }

static Entry *entry(const char *u) { for (int i = 0; i < 8; i++) if (!strcmp(w->db[i].user, u)) return &w->db[i]; return NULL; }

int fileshare_test_run(const char *const argv[], const char *input, char *out, size_t cap) {
    /* the program, then the three options that say where its locks are, then its own words */
    const char *a[12] = { argv[0] };
    if (strcmp(argv[1], "--option=lock directory=" SH_TOOLS) || strncmp(argv[2], "--option=cache", 14) || strncmp(argv[3], "--option=pid", 12)) return 1;
    for (int i = 4; argv[i] && i < 14; i++) a[i - 3] = argv[i];
    if (!strcmp(a[0], "/usr/bin/testparm")) return !there(a[2]);
    if (strcmp(a[0], "/usr/bin/pdbedit") || strcmp(a[2], SH_CONF) || !there(SH_CONF) || !there(SH_TOOLS)) return 1;
    if (!there(SH_VAR "/passdb.tdb")) { memset(w->db, 0, sizeof w->db); w->policy = 0; close(open(SH_VAR "/passdb.tdb", O_CREAT | O_WRONLY, 0600)); }
    if (!strcmp(a[3], "-L")) { size_t n = 0; for (int i = 0; i < 8; i++) if (w->db[i].user[0]) n += (size_t)snprintf(out + n, cap - n, "%s:1:\n", w->db[i].user); return 0; }
    if (!strcmp(a[3], "-P")) { w->policy++; return 0; }
    if (!strcmp(a[3], "-x")) { Entry *e = entry(a[5]); if (e) memset(e, 0, sizeof *e); return !e; }
    if (!strcmp(a[3], "-t") && !strcmp(a[4], "-a")) {
        Entry *e = entry(a[6]);
        if (!e) e = entry("");
        snprintf(e->user, sizeof e->user, "%s", a[6]);
        snprintf(e->pass, sizeof e->pass, "%.*s", (int)strcspn(input, "\n"), input);
        w->ndb_policy_when_added = w->policy;
        return 0;
    }
    return 1;
}

void admin_say(const char *kind, const char *fmt, ...) {
    va_list ap;
    if (strcmp(kind, "OK") && strcmp(kind, "ERR")) return;
    size_t n = (size_t)snprintf(w->last, sizeof w->last, "%s ", kind);
    va_start(ap, fmt);
    vsnprintf(w->last + n, sizeof w->last - n, fmt, ap);
    va_end(ap);
}

/* accounts and folders */
struct passwd *getpwnam(const char *n) {
    static struct passwd p;
    static char name[40];
    static const struct { const char *n; uid_t u; } t[] = { { SH_USER, 990 }, { "ana", 1000 }, { "bob", 1001 }, { "carla", 1002 } };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) if (!strcmp(t[i].n, n)) {
        snprintf(name, sizeof name, "%s", n);
        p = (struct passwd){ .pw_name = name, .pw_dir = (char *)"/home/x", .pw_uid = t[i].u, .pw_gid = i ? t[i].u : getegid() };
        return &p;
    }
    return NULL;
}
int fchown(int fd, uid_t u, gid_t g) { (void)fd; (void)u; (void)g; return 0; }
int users_same_as_login(const char *user, uid_t uid, const char *pass, long long *secs) { (void)user; (void)uid; *secs = 0; return !strcmp(pass, "the-login-one"); }
ShFolder shf_open(const char *path, const char *home, const char *user, uid_t uid, gid_t gid, int *fd, uint64_t *ino) {
    (void)path; (void)home; (void)user; (void)uid; (void)gid;
    *fd = open("/", O_RDONLY | O_CLOEXEC);
    *ino = 7;
    return SHF_OK;
}
int net_ssid_text(const unsigned char *raw, size_t len, char *out, size_t n) { snprintf(out, n, "%.*s", (int)len, (const char *)raw); return 1; }
const char *shf_word(ShFolder r) { return r == SHF_OK ? "ok" : "gone"; }

/* ---- running one ---- */
typedef struct { const char *user; uid_t uid; void (*fn)(const AdminReq *, const char *, size_t); const char *arg; } Act;
static int run(const Act *a, int fail_at, int kill_at) {        /* the steps it took; w->last is "" when it died */
    w->steps = 0; w->fail_at = fail_at; w->kill_at = kill_at; w->last[0] = 0;
    fflush(stdout);
    pid_t p = fork();
    if (!p) {
        AdminReq r = { .id = 1, .user = a->user, .home = "/home/x", .uid = a->uid, .gid = a->uid, .admin = 1 };
        if (a->fn) a->fn(&r, a->arg, strlen(a->arg)); else snprintf(w->last, sizeof w->last, "%s", fileshare_user_gone(a->uid, a->arg) ? "ERR" : "OK");
        _exit(0);
    }
    int st;
    waitpid(p, &st, 0);
    if (!WIFEXITED(st) || (WEXITSTATUS(st) != 0 && WEXITSTATUS(st) != 99)) { bad++; printf("FAIL the action crashed\n"); }
    w->fail_at = w->kill_at = 0;
    return w->steps;
}

/* ---- the state between runs ---- */
typedef struct { char *shares, *conf, *masked, *pending, *nets; int wants, avahi, passdb; World w; } Saved;
static char *text(const char *p) { size_t n; return shfile_read(p, 1 << 20, &n); }
static void save(Saved *s) {
    s->shares = text(SH_SHARES); s->conf = text(SH_CONF); s->masked = text(SH_ETC "/masked"); s->pending = text(SH_PENDING); s->nets = text(SH_ETC "/networks");
    s->wants = there(WANTS); s->avahi = there(SH_PREFIX "/etc/avahi/services/lordos-fileshare.service"); s->passdb = there(SH_VAR "/passdb.tdb");
    s->w = *w;
}
static void put(const char *p, const char *t) { if (t) shfile_write(p, t, strlen(t), 0600, (gid_t)-1); else unlink(p); }
static const char *const units[] = { "smbd", "nmbd", "winbind", "samba-ad-dc" };
static void folders(void) {
    static const char *const d[] = { "", "/etc", "/etc/lordos", "/etc/lordos/fileshare", "/etc/avahi", "/etc/avahi/services", "/etc/systemd", "/etc/systemd/system", "/etc/systemd/system/multi-user.target.wants",
        "/var", "/var/lib", "/var/lib/lordos-fileshare", "/run", "/run/lordos", "/run/lordos-fileshare", "/run/lordos-fileshare/lock", "/run/lordos-fileshare/tools", NULL };
    char p[256];
    for (int i = 0; d[i]; i++) { snprintf(p, sizeof p, SH_PREFIX "%s", d[i]); mkdir(p, 0755); }
}
static void masks(int on) {
    char p[256];
    for (int i = 0; i < 4; i++) { snprintf(p, sizeof p, SH_PREFIX "/etc/systemd/system/%s.service", units[i]); unlink(p); if (on && symlink("/dev/null", p)) bad++; }
}
static void load(const Saved *s) {
    folders();
    put(SH_SHARES, s->shares); put(SH_CONF, s->conf); put(SH_ETC "/masked", s->masked); put(SH_PENDING, s->pending); put(SH_ETC "/networks", s->nets);
    put(SH_PREFIX "/etc/avahi/services/lordos-fileshare.service", s->avahi ? "x" : NULL);
    put(SH_VAR "/passdb.tdb", s->passdb ? "x" : NULL);
    unlink(SH_CONF ".try");
    unlink(WANTS);
    if (s->wants && symlink("x", WANTS)) bad++;
    masks(s->masked != NULL);
    *w = s->w;
}

/* ---- what must hold ---- */
static const Saved *before;                     /* what this case started from */
static int same_text(const char *a, const char *path) { char *b = text(path); int r = a && b ? !strcmp(a, b) : !a && !b; free(b); return r; }
static const char *whole(void) {                /* NULL, or what is wrong */
    static ShList l;
    static char want[16384];
    if (there(SH_PENDING)) {
        /* noted, and not stopped yet: then nothing at all has changed, and what runs is the whole old state. It must not
         * be able to start again all the same */
        if (w->active) {
            if (!before || !same_text(before->shares, SH_SHARES) || !same_text(before->conf, SH_CONF) || memcmp(before->w.db, w->db, sizeof w->db) || strcmp(before->w.ran_conf, w->ran_conf)) return "it runs with a change halfway";
            World was = *w;
            w->active = 0;
            unit_start();
            const char *e = w->active ? "it can start again with a change halfway" : NULL;
            *w = was;
            return e;
        }
        unit_start();
        return w->active ? "it can start with a change halfway" : NULL;
    }
    if (!there(SH_CONF)) return w->active ? "it runs without a configuration" : NULL;
    char *c = text(SH_CONF);
    int same = c && !shfile_load(SH_SHARES, &l) && sh_smbconf(&l, want, sizeof want) && !strcmp(c, want);
    free(c);
    if (!same) return "smb.conf isn't the list's";
    if (w->active && strcmp(w->ran_conf, want)) return "it runs with an older configuration";
    if (w->active && !l.count) return "it runs with nothing to share";
    if (w->active && !there(WANTS)) return "it runs and is not on";
    if (w->active == 1 && !known_here()) return "it runs on a network where it was not turned on";
    for (int i = 0; i < 8; i++) if (w->db[i].user[0] && w->policy < 3) return "a password without the limit on guessing";
    return NULL;
}
static void check(const char *name, const char *how, int step, const char *why) {
    checks++;
    if (why) { bad++; printf("FAIL %s, %s step %d: %s   [%s]\n", name, how, step, why, w->last); }
}
#define NEW "brand-new-one"
#define OLD "the-old-one-1"

static const char *answer(const Act *a, const char *user) {     /* what the answer promised about a password */
    Entry *e = entry(user);
    const char *now = e && e->user[0] ? e->pass : NULL;
    if (a->fn != fileshare_act_password || !w->last[0]) return NULL;
    int set = !strncmp(a->arg, "set", 3);
    if (!strncmp(w->last, "OK ", 3)) return set ? (!now || strcmp(now, NEW) ? "OK without the new password" : w->ndb_policy_when_added < 3 ? "added before the limit" : NULL) : now ? "OK and still there" : NULL;
    if (now && !strcmp(now, NEW) && !there(SH_PENDING)) return "refused, and the new password works";
    if (now && strstr(w->last, "passwordFailed")) return "says there is none, and there is one";
    if (now && strstr(w->last, "passwordStuck") && (w->active || !there(SH_PENDING))) return "couldn't take it back, and sharing isn't held off";
    return NULL;
}

static void every_step(const char *name, const Saved *from, const Act *a, const char *user) {
    static const Act next = { "ana", 1000, fileshare_act_prepare, "" };
    before = from;
    load(from);
    int n = run(a, 0, 0);
    check(name, "no fault", 0, strncmp(w->last, "OK", 2) ? "it doesn't work" : whole());
    check(name, "no fault", 0, answer(a, user));
    if (n < 2) { bad++; printf("FAIL %s: only %d steps\n", name, n); }
    for (int mode = 0; mode < 2; mode++) for (int i = 1; i <= n + 12; i++) {
        load(from);
        int took = mode ? run(a, 0, i) : run(a, i, 0);
        if (took < i) break;                    /* past the last one */
        const char *how = mode ? "killed at" : "failed at";
        if (mode && w->last[0] && strcmp(w->last, "")) { check(name, how, i, "it answered and was killed after"); }
        check(name, how, i, whole());
        check(name, how, i, answer(a, user));
        int half = there(SH_PENDING);
        if (half) {                             /* it reads as off, and the next action puts it right and leaves it off */
            static const Act status = { "ana", 1000, fileshare_act_status, "" };
            run(&status, 0, 0);
            check(name, how, i, whole());
            run(&next, 0, 0);
            check(name, how, i, strncmp(w->last, "OK", 2) ? "the next action doesn't put it right" : there(SH_PENDING) ? "still halfway after the next action" : w->active || there(WANTS) ? "on by itself after being put right" : whole());
            Entry *e = entry(user);
            if (a->fn == fileshare_act_password && !strncmp(a->arg, "set", 3)) check(name, how, i, e && e->user[0] && user[0] ? "a password of a change that was left halfway" : NULL);
        }
    }
}

int main(void) {
    char t[128];
    snprintf(t, sizeof t, "%s", SH_PREFIX);
    struct stat st;
    if ((mkdir(t, 0700) && errno != EEXIST) || lstat(t, &st) || !S_ISDIR(st.st_mode) || st.st_uid != getuid() || (st.st_mode & 022)) { printf("FAIL %s isn't a folder of this user's\n", t); return 1; }
    snprintf(t, sizeof t, "%s/lock", SH_PREFIX);
    int lk = open(t, O_RDWR | O_CREAT | O_CLOEXEC, 0600);       /* one run at a time: other suites of this user share it */
    if (lk < 0 || flock(lk, LOCK_EX)) return 1;
    w = mmap(NULL, sizeof *w, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (w == MAP_FAILED) return 1;

    static const Act prepare = { "ana", 1000, fileshare_act_prepare, "" }, on = { "ana", 1000, fileshare_act_set, "on" }, off = { "ana", 1000, fileshare_act_set, "off" },
        add = { "ana", 1000, fileshare_act_folder, "set\nPhotos\n/home/x/P\nrw\nbob:ro\n0" }, add2 = { "bob", 1001, fileshare_act_folder, "set\nWork\n/home/x/W\nrw\nana:rw\n0" },
        change = { "ana", 1000, fileshare_act_folder, "set\nPhotos\n/home/x/P\nro\n\n0" }, drop = { "ana", 1000, fileshare_act_folder, "remove\nPhotos" }, drop2 = { "bob", 1001, fileshare_act_folder, "remove\nWork" },
        pw = { "ana", 1000, fileshare_act_password, "set\nana\n" OLD }, pwb = { "ana", 1000, fileshare_act_password, "set\nbob\n" OLD }, pwnew = { "ana", 1000, fileshare_act_password, "set\nana\n" NEW },
        pwfirst = { "ana", 1000, fileshare_act_password, "set\ncarla\n" NEW }, pwrm = { "ana", 1000, fileshare_act_password, "remove\nbob" }, older = { "ana", 1000, fileshare_act_devices, "older" },
        removal = { "ana", 1000, fileshare_act_remove, "" }, bobgone = { "ana", 1001, NULL, "bob" }, login = { "ana", 1000, fileshare_act_password, "set\nana\nthe-login-one" };
    /* nothing yet; prepared with Samba; one folder and a password, off; on with two people's */
    static Saved zero, ready, stopped, running, last;
    folders();
    memset(w, 0, sizeof *w);
    w->samba = 1;
    save(&zero);
    free(zero.shares); free(zero.conf); free(zero.masked); free(zero.pending);
    memset(&zero, 0, sizeof zero);
    zero.w.samba = 1;
    zero.w.net = 1;
#define GO(a) do { run(&a, 0, 0); checks++; if (strncmp(w->last, "OK", 2)) { bad++; printf("FAIL %s: %s\n", #a, w->last); } } while (0)
    load(&zero); GO(prepare); save(&ready);
    GO(add); GO(pw); save(&stopped);
    GO(on); checks++; if (!w->active) { bad++; printf("FAIL on, and it doesn't run\n"); } save(&last);
    GO(add2); GO(pwb); save(&running);

    every_step("prepare", &zero, &prepare, "");
    every_step("a first folder", &ready, &add, "");
    every_step("a first password", &ready, &pwfirst, "carla");
    every_step("on", &stopped, &on, "");
    every_step("off", &running, &off, "");
    every_step("another folder while on", &last, &add2, "");
    every_step("a folder changed while on", &running, &change, "");
    every_step("a folder removed while on", &running, &drop, "");
    every_step("the last folder removed", &last, &drop, "");
    every_step("a first password while on", &running, &pwfirst, "carla");
    every_step("a password replaced while on", &running, &pwnew, "ana");
    every_step("a password removed while on", &running, &pwrm, "bob");
    every_step("older devices", &running, &older, "");
    every_step("an account that goes", &running, &bobgone, "bob");
    every_step("everything removed, Samba stays", &running, &removal, "");
    running.w.samba = 0;
    every_step("everything removed", &running, &removal, "");
    every_step("an account that goes, without Samba", &running, &bobgone, "bob");
    running.w.samba = 1;
    /* the same revocations while the service is on its way: it isn't "active", and it would come up with the old state */
    running.w.active = 2;
    every_step("a folder changed while it starts", &running, &change, "");
    every_step("a folder removed while it starts", &running, &drop, "");
    every_step("a password replaced while it starts", &running, &pwnew, "ana");
    every_step("a password removed while it starts", &running, &pwrm, "bob");
    every_step("an account that goes while it starts", &running, &bobgone, "bob");
    every_step("off while it starts", &running, &off, "");
    every_step("everything removed while it starts", &running, &removal, "");
    running.w.active = 1;
    /* on another network: paused, and every change works and leaves it paused */
    static Saved paused;
    paused = running;
    paused.w.active = 0;
    paused.w.net = 2;
    every_step("a folder removed while it is paused", &paused, &drop, "");
    every_step("a password replaced while it is paused", &paused, &pwnew, "ana");
    load(&paused);
    run(&drop, 0, 0);
    check("paused", "no fault", 0, w->active ? "a change started it on another network" : !there(WANTS) ? "a change turned it off" : NULL);
    /* "Share here too": there and here; off and on again: only here */
    Act here = { "ana", 1000, fileshare_act_set, on_in(2, 0) };
    every_step("share here too", &paused, &here, "");
    /* only the network that was on the screen: another one by now, or a request that doesn't say which, changes nothing */
    static const struct { const char *arg, *want; } ask[] = {
        { "on", "ERR fileshare.networkChanged" }, { NULL, "ERR fileshare.networkChanged" }, { "on\n", "ERR fileshare.networkChanged" },
        { "on\nx", "ERR admin.invalidArgument" }, { "on\n0123456789abcdef0123456789abcde", "ERR admin.invalidArgument" }, { "on\n0123456789abcdef0123456789abcdef0", "ERR admin.invalidArgument" },
        { "on\n0123456789ABCDEF0123456789abcdef", "ERR admin.invalidArgument" }, { "on\n\n0123456789abcdef0123456789abcdef", "ERR admin.invalidArgument" },
        { "on\n0123456789abcdef0123456789abcdef x", "ERR admin.invalidArgument" }, { "on 0123456789abcdef0123456789abcdef", "ERR admin.invalidArgument" },
        { "off\n0123456789abcdef0123456789abcdef", "ERR admin.invalidArgument" }, { "", "ERR admin.invalidArgument" }, { "ON", "ERR admin.invalidArgument" } };
    for (size_t i = 0; i < sizeof ask / sizeof ask[0]; i++) {
        load(&paused);
        Act a = { "ana", 1000, fileshare_act_set, ask[i].arg ? ask[i].arg : on_in(3, 0) };
        run(&a, 0, 0);
        check("share here too, asked wrongly", ask[i].arg ? ask[i].arg : "the id of another network", (int)i,
              strcmp(w->last, ask[i].want) ? "not refused" : w->active || !there(WANTS) || there(SH_PENDING) || !same_text(paused.nets, SH_ETC "/networks") ? "something changed" : whole());
    }
    char many[8 + 17 * 33] = "on";
    for (int i = 0; i < 17; i++) strcat(many, "\n0123456789abcdef0123456789abcdef");
    load(&paused);
    Act toomany = { "ana", 1000, fileshare_act_set, many };
    run(&toomany, 0, 0);
    check("share here too, too many", "refused", 0, strcmp(w->last, "ERR admin.invalidArgument") ? "not refused" : NULL);
    many[2 + 16 * 33] = 0;                      /* sixteen: fits, and none of them is this one */
    run(&toomany, 0, 0);
    check("share here too, sixteen others", "refused", 0, strcmp(w->last, "ERR fileshare.networkChanged") ? "not refused" : NULL);
    /* the answer says where */
    load(&paused);
    run(&here, 0, 0);
    check("share here too", "the answer", 0, strcmp(w->last, "OK fileshare.onWired") ? "doesn't say it is a cable" : NULL);
    run(&on, 0, 0);
    check("said again with nothing new", "the answer", 0, strcmp(w->last, "OK fileshare.on") ? "not a plain yes" : NULL);
    load(&paused);
    w->wifi = 1;
    Act wifi = { "ana", 1000, fileshare_act_set, on_in(2, 1) };
    run(&wifi, 0, 0);
    check("share here too", "the answer", 0, strcmp(w->last, "OK fileshare.onWifi name=Cafe") ? "doesn't name the Wi-Fi" : NULL);
    load(&paused);
    run(&here, 0, 0);
    check("share here too", "no fault", 0, w->active != 1 ? "it isn't on" : NULL);
    w->net = 1;
    check("share here too", "no fault", 0, !known_here() ? "the first network was forgotten" : NULL);
    w->net = 2;
    run(&off, 0, 0); run(&on, 0, 0);
    check("off and on again", "no fault", 0, w->active != 1 ? "it isn't on" : NULL);
    w->net = 1;
    check("off and on again", "no fault", 0, known_here() ? "an older network is still known" : NULL);
    /* where it can't be recognised later it isn't turned on */
    load(&stopped);
    w->why = SHN_OPEN; run(&on, 0, 0);
    check("on an open Wi-Fi", "refused", 0, strcmp(w->last, "ERR fileshare.networkOpen name=Cafe") ? "not refused" : w->active || there(WANTS) || there(SH_PENDING) ? "something changed" : whole());
    w->why = SHN_ROUTER; run(&on, 0, 0);
    check("without a router", "refused", 0, strcmp(w->last, "ERR fileshare.networkUnknown") ? "not refused" : w->active || there(WANTS) ? "something changed" : whole());
    w->net = 0; run(&on, 0, 0);
    check("without a network", "refused", 0, strcmp(w->last, "ERR fileshare.networkUnknown") ? "not refused" : w->active || there(WANTS) ? "something changed" : whole());

    /* refused before anything changes: the old password and the service go on */
    load(&running);
    run(&login, 0, 0);
    check("the login password", "refused", 0, strcmp(w->last, "ERR fileshare.sameAsLogin") ? "not refused" : !w->active || strcmp(entry("ana")->pass, OLD) ? "something changed" : whole());
    run(&drop2, 0, 0);
    check("after it", "no fault", 0, strncmp(w->last, "OK", 2) ? "doesn't work" : whole());
    printf("fileshare-admin: %d checks passed, %d failed\n", checks - bad, bad);
    return bad != 0;
}
