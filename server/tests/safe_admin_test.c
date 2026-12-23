/* safe_admin_test.c — safe-open and safe-close (src/disk/safe_admin.c) over a pretend kernel: the order of the steps, every one
 * of them failing, the helper killed after every one, and what is refused. What the pretend kernel does with a mapping, a loop
 * device and a key is what stage 0 measured on the real one (docs/ENCRYPTED-DISKS.md 16.1, 16.2, 16.11); the same on a real
 * kernel is tests/safe_e2e.sh, in a virtual machine. */
#include "disk/safe_admin.h"
#include "disk/fstool.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, total;
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
#define check(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

/* ---- what safe_admin.c needs of the rest of the helper ---- */
static char said[4096], all_said[1 << 16];
void admin_say(const char *kind, const char *fmt, ...) {
    char t[3000];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    snprintf(said, sizeof said, "%s %s", kind, t);
    strncat(all_said, said, sizeof all_said - strlen(all_said) - 1);
}
static int key_pipe = -1;
int admin_request_fd(void) { int f = key_pipe; key_pipe = -1; return f; }
int admin_parent_gone(void) { return 0; }
int fstool_run(const char *p, const char *const a[], const char *d, const char *i, char *c, size_t n, int q) { (void)p; (void)a; (void)d; (void)i; (void)c; (void)n; (void)q; return -1; }

/* ---- the pretend kernel ---- */
enum { F_SAFEFILE = 10, F_SAFELOCK, F_LOOP, F_DEV };
typedef struct { int used, opened, mounted, deferred, table, live, held; char name[96], uuid[128]; unsigned minor; } Map;
static Map map[32];
static struct {
    unsigned maj, min, uid; uint64_t ino, size; int regular, local, inside, missing, link;  /* the file */
    int file_open, lock, loop_fd, loop, dev_open, key_in_ring, orphan, busy;
    uint64_t loop_off, loop_len;
    int calls, fail_at;                 /* the n-th call that can fail does */
    char mounted_at[256], point[256], log[4096], params[512];
    int e2, mk;                         /* exit codes */
    int made_fs;
} K;
static const uint8_t KEY[64] = "0123456789abcdef0123456789abcdef-the-volume-key-of-this-test-xx";

static void note_(const char *s) { strncat(K.log, s, sizeof K.log - strlen(K.log) - 2); strcat(K.log, " "); }
static int fail(const char *what) { note_(what); return ++K.calls == K.fail_at; }
static Map *find(const char *name) { for (int i = 0; i < 32; i++) if (map[i].used && !strcmp(map[i].name, name)) return &map[i]; return NULL; }
/* the kernel's own rule: nobody holds a mapping that promised to go → it goes, with its key, and the loop device with it */
static void settle(void) {
    for (int i = 0; i < 32; i++) {
        Map *m = &map[i];
        if (!m->used) continue;
        m->opened = m->mounted + m->held + (m == &map[0] && K.dev_open);
        if (m->deferred && !m->opened) memset(m, 0, sizeof *m);
    }
    if (!K.loop_fd && !map[0].table) K.loop = 0;             /* autoclear */
}

static int o_open(const AdminReq *r, const char *p) { (void)r; (void)p; if (fail("open")) return -EIO; if (K.missing) return -ENOENT; if (K.link) return -ELOOP; K.file_open = 1; return F_SAFEFILE; }
static int o_stat(int fd, unsigned *a, unsigned *b, uint64_t *i, uint64_t *s, unsigned *u, int *reg) {
    (void)fd; if (fail("stat")) return -EIO;
    *a = K.maj; *b = K.min; *i = K.ino; *s = K.size; *u = K.uid; *reg = K.regular; return 0;
}
static int o_local(int fd) { (void)fd; return K.local; }
static int o_inside(unsigned a, unsigned b) { (void)a; (void)b; return K.inside; }
static int o_lock(unsigned uid) { check(uid == 1000, "whose lock"); if (fail("lock")) return -EIO; K.lock = 1; return F_SAFELOCK; }
static int o_list(unsigned uid, SafeId *ids, int max) {
    int n = 0;
    for (int i = 0; i < 32; i++) { unsigned u; SafeId d; if (map[i].used && !safedm_parse(map[i].uuid, &u, &d) && u == uid) { if (n < max) ids[n] = d; n++; } }
    return n;
}
static int o_loop(int fd, uint64_t off, uint64_t len, unsigned *a, unsigned *b) { (void)fd; if (fail("loop")) return -EBUSY; K.loop = K.loop_fd = 1; K.loop_off = off; K.loop_len = len; *a = 7; *b = 3; return F_LOOP; }
static int o_create(const char *name, const char *uuid, unsigned *mi) {
    if (fail("create")) return -EIO;
    if (find(name)) return -EBUSY;
    Map *m = &map[0];
    if (m->used) for (m = map + 1; m->used; m++) {}
    memset(m, 0, sizeof *m);
    m->used = 1; m->minor = 5;
    snprintf(m->name, sizeof m->name, "%s", name);
    snprintf(m->uuid, sizeof m->uuid, "%s", uuid);
    *mi = 5;
    return 0;
}
static int o_load(const char *name, uint64_t sect, const char *p) {
    (void)sect;
    if (fail("load")) return -EINVAL;
    check(K.key_in_ring, "the key is in the keyring when the table is loaded");
    check(!find(name)->table, "one table, once");
    find(name)->table = 1;
    snprintf(K.params, sizeof K.params, "%s", p);
    return 0;
}
static int o_dopen(unsigned mi) { (void)mi; if (fail("dev")) return -ENODEV; check(map[0].table, "/dev/dm-N is there only with a table"); K.dev_open = 1; settle(); return F_DEV; }
static int o_remove(const char *name, int deferred) {
    Map *m = find(name);
    if (deferred && fail("promise")) return -EIO;
    if (!deferred) note_("remove");
    if (!m) return -ENXIO;
    settle();
    if (m->opened) { if (!deferred) return -EBUSY; m->deferred = 1; return 0; }
    memset(m, 0, sizeof *m);
    settle();
    return deferred ? -ENXIO : 0;
}
static int o_resume(const char *name) { if (fail("resume")) return -EIO; find(name)->live = 1; return 0; }
static int o_status(const char *name, char *u, size_t n, unsigned *mi, int *op) {
    settle();
    Map *m = find(name);
    if (!m) return -ENXIO;
    if (u) snprintf(u, n, "%s", m->uuid);
    if (mi) *mi = m->minor;
    if (op) *op = m->opened;
    return 0;
}
static int o_key(uint8_t k[64]) { if (fail("key")) return -EIO; memcpy(k, KEY, 64); return 0; }
static long o_add(const char *d, const uint8_t k[64]) { if (fail("add")) return -EDQUOT; check(!memcmp(k, KEY, 64) && !strncmp(d, "lordsafe:", 9), "the key"); K.key_in_ring = 1; return 77; }
static void o_drop(long id) { check(id == 77, "that key"); note_("drop"); K.key_in_ring = 0; }
static int o_tool(const char *prog, const char *const a[], const char *dev) {
    int mk = strstr(prog, "mkfs.ext4") != NULL, last = 0;
    check(!strcmp(dev, "dm-5") && map[0].live, "a tool runs on the resumed mapping");
    check(!K.key_in_ring, "no key in the keyring while a tool runs");
    while (a[last]) last++;
    check(!strcmp(a[last - 1], FSTOOL_FD_PATH), "the tool is given a descriptor");
    if (fail(mk ? "mkfs" : "e2fsck")) return mk ? 1 : -1;
    if (mk) { K.made_fs = 1; check(!K.mk, "made once"); K.mk = 1; return 0; }
    return K.e2;
}
static int o_mkpoint(const AdminReq *r, const char *leaf, char *dir, size_t n) { if (fail("mkpoint")) return -EPERM; snprintf(dir, n, "/media/%s/%s", r->user, leaf); snprintf(K.point, sizeof K.point, "%s", dir); return 0; }
static int o_mount(const char *dev, const char *dir) { check(!strcmp(dev, "/dev/dm-5"), "%s", dev); if (fail("mount")) return -EINVAL; map[0].mounted = 1; snprintf(K.mounted_at, sizeof K.mounted_at, "%s", dir); return 0; }
static int o_own(const char *d) { (void)d; return fail("own") ? -EIO : 0; }
static int o_mounts(unsigned mi, const char *user, char *d, size_t n) { (void)user; d[0] = 0; if (mi != 5 || !map[0].mounted) return 0; snprintf(d, n, "%s\n", K.mounted_at); return 1; }
static int o_umount(const char *d) { check(!strcmp(d, K.mounted_at), "%s", d); note_("umount"); if (K.busy) return -EBUSY; map[0].mounted = 0; K.mounted_at[0] = 0; settle(); return 0; }
static void o_rm(const char *d) { check(!strcmp(d, K.point), "rmdir %s", d); K.point[0] = 0; }
static void o_close(int fd) { if (fd == F_SAFEFILE) K.file_open = 0; if (fd == F_SAFELOCK) K.lock = 0; if (fd == F_LOOP) K.loop_fd = 0; if (fd == F_DEV) K.dev_open = 0; settle(); }
static void o_nap(int ms) { (void)ms; }
static int o_orphan(void) { return K.orphan; }
static const SafeSys fake = { o_open, o_stat, o_local, o_inside, o_lock, o_list, o_loop, o_create, o_load, o_dopen, o_remove, o_resume, o_status, o_key,
                              o_add, o_drop, o_tool, o_mkpoint, o_mount, o_own, o_mounts, o_umount, o_rm, o_close, o_nap, o_orphan };

static void reset(void) {
    memset(&K, 0, sizeof K); memset(map, 0, sizeof map); all_said[0] = 0;
    K.maj = 8; K.min = 1; K.uid = 1000; K.ino = 4242; K.size = 1ull << 30; K.regular = K.local = 1;
}
static const AdminReq me = { .user = "ana", .home = "/home/ana", .uid = 1000, .gid = 1000 };
#define LEN "1056964608"        /* 1 GiB - 16 MiB */
static const char *ask(const char *arg) { said[0] = 0; safe_act_open(&me, arg, strlen(arg)); return said; }
static const char *shut(const char *arg) { said[0] = 0; safe_act_close(&me, arg, strlen(arg)); return said; }
#define OLD "old\n16777216\n" LEN "\n8.1.4242\n/home/ana/Papers.safe"
#define NEW "new\n16777216\n" LEN "\n8.1.4242\n/home/ana/Papers.safe"
static int nothing_left(void) { settle(); return !map[0].used && !K.loop && !K.key_in_ring && !K.file_open && !K.lock && !K.dev_open && !K.mounted_at[0] && !K.point[0]; }

static jmp_buf dead;
static int kill_at;
static void killer(int step) { if (step == kill_at) longjmp(dead, 1); }
/* a killed process: its descriptors and its own keyring go, and nothing of ours runs */
static void die(void) { K.file_open = K.lock = K.loop_fd = K.dev_open = K.key_in_ring = 0; settle(); }

int main(void) {
    safe_sys = &fake;

    /* it opens, and in this order */
    reset();
    check(!strcmp(ask(OLD), "OK /media/ana/Papers"), "%s", said);
    check(!strcmp(K.log, "open stat key lock loop create add load dev promise drop resume e2fsck mkpoint mount "), "%s", K.log);
    check(!strcmp(K.params, "aes-xts-plain64 :64:logon:lordsafe:lordos-safe-8.1.4242 0 7:3 0 1 sector_size:4096"), "%s", K.params);
    check(!strstr(K.params, "discard"), "no discards: not approved");
    check(K.loop_off == 16777216 && K.loop_len == 1056964608, "the loop device starts at the data");
    check(!strcmp(map[0].uuid, "LORDSAFE-1000-8.1.4242"), "%s", map[0].uuid);
    check(map[0].mounted && map[0].deferred && !K.file_open && !K.lock && !K.loop_fd && !K.dev_open && !K.key_in_ring, "only the mount holds it");
    check(!K.made_fs, "an old one is never formatted");
    /* opened twice */
    K.log[0] = 0;
    check(!strcmp(ask(OLD), "ERR safe.in-use"), "%s", said);
    check(map[0].mounted && !strstr(K.log, "loop") && !strstr(K.log, "remove"), "the open one isn't touched: %s", K.log);
    /* and it closes */
    K.log[0] = 0;
    check(!strcmp(shut("8.1.4242"), "OK closed"), "%s", said);
    check(!strcmp(K.log, "lock umount "), "a plain unmount and nothing else: %s", K.log);
    check(nothing_left(), "nothing is left");
    check(!strcmp(shut("8.1.4242"), "ERR safe.missing"), "%s", said);

    /* a new one: made, checked, its folder its owner's */
    reset();
    check(!strcmp(ask(NEW), "OK /media/ana/Papers") && K.made_fs, "%s", said);
    check(strstr(K.log, "mkfs e2fsck mkpoint mount own ") != NULL, "%s", K.log);

    /* every call failing: an error, and nothing left behind, for an old one and a new one */
    for (int fresh = 0; fresh < 2; fresh++) {
        int n = 0;
        for (int i = 1; i < 60; i++) {
            reset();
            K.fail_at = i;
            const char *a = ask(fresh ? NEW : OLD);
            if (K.calls < i) { check(!strncmp(a, "OK", 2), "%s", a); break; }
            n++;
            check(!strncmp(a, "ERR safe.", 9), "call %d: %s", i, a);
            check(nothing_left(), "call %d (%s) left something", i, K.log);
        }
        check(n == (fresh ? 16 : 14), "%d calls were made to fail", n);
    }
    /* e2fsck's answers: 0 and 1 go on; anything else is not mounted */
    int codes[] = { 1, 2, 4, 8, 12, 16, 32, 128, 137, -2 };
    for (size_t i = 0; i < sizeof codes / sizeof *codes; i++) {
        reset();
        K.e2 = codes[i];
        ask(OLD);
        if (codes[i] == 1) check(!strncmp(said, "OK", 2), "%s", said);
        else { check(!strcmp(said, codes[i] < 0 ? "ERR safe.failed" : "ERR safe.check"), "%d: %s", codes[i], said); check(nothing_left(), "%d left something", codes[i]); }
    }
    /* the session went away while it was being checked: not mounted for nobody */
    reset(); K.orphan = 1;
    check(!strcmp(ask(OLD), "ERR safe.failed") && nothing_left(), "%s", said);

    /* killed after each step (safe_admin.c's table) */
    safe_test_step = killer;
    for (int fresh = 0; fresh < 2; fresh++) for (kill_at = 1; kill_at <= 8; kill_at++) {
        reset();
        if (!setjmp(dead)) { ask(fresh ? NEW : OLD); check(0, "step %d was not reached", kill_at); continue; }
        die();
        int stays = map[0].used, keyed = map[0].table;
        if (kill_at == 3) check(stays && !keyed && !K.loop, "3: an empty mapping");
        else if (kill_at == 4) check(stays && keyed && K.loop, "4: the key stays: the one bad moment");
        else if (kill_at == 8) check(map[0].mounted, "8: open");
        else check(!stays && !K.loop, "%d: nothing", kill_at);
        if (kill_at == 8) {
            kill_at = 0;
            check(!strcmp(shut("8.1.4242"), "OK closed") && !map[0].used && !K.loop, "8: closing cleans everything (%s)", said);
            kill_at = 8;
            continue;
        }
        /* what stayed goes with the next opening of another safe of that person, or with a safe-close of it */
        int k = kill_at;
        kill_at = 0;
        Map was = map[0];
        K.mk = 0;
        if (stays) { check(!strcmp(shut("8.1.4242"), "OK closed") && !map[0].used && !K.loop, "%d: safe-close cleans it (%s)", k, said); map[0] = was; K.loop = was.table; }
        check(!strcmp(ask(fresh ? NEW : OLD), "OK /media/ana/Papers"), "%d: it opens again: %s", k, said);
        map[1] = (Map){ .used = 1, .table = 1 };
        snprintf(map[1].name, sizeof map[1].name, "lordos-safe-8.1.99");
        snprintf(map[1].uuid, sizeof map[1].uuid, "LORDSAFE-1000-8.1.99");
        map[2] = map[1];
        snprintf(map[2].name, sizeof map[2].name, "lordos-safe-8.1.98");
        snprintf(map[2].uuid, sizeof map[2].uuid, "LORDSAFE-1001-8.1.98");
        ask(OLD);
        check(!map[1].used && map[2].used, "a leftover of theirs goes, another person's stays");
        kill_at = k;
    }
    /* closing, killed after the unmount */
    reset();
    kill_at = 0;
    ask(OLD);
    kill_at = 9;
    if (!setjmp(dead)) { shut("8.1.4242"); check(0, "9 was not reached"); }
    die();
    check(!map[0].used && !K.loop, "9: the kernel finishes it");
    safe_test_step = NULL;

    /* refused */
#define REFUSE(set, arg, want) do { reset(); set; ask(arg); check(!strcmp(said, "ERR safe." want), "%s: %s", #set, said); check(nothing_left() && !strstr(K.log, "loop"), "%s: something was made", #set); } while (0)
    REFUSE(K.uid = 1001, OLD, "place");                       /* another user's file (readable or not) */
    REFUSE(K.uid = 0, OLD, "place");
    REFUSE(K.link = 1, OLD, "place");                         /* a link */
    REFUSE(K.regular = 0, OLD, "place");                      /* a device, a pipe, a folder */
    REFUSE(K.local = 0, OLD, "place");                        /* a network or FUSE mount */
    REFUSE(K.inside = 1, OLD, "place");                       /* inside another safe */
    REFUSE(K.missing = 1, OLD, "missing");
    REFUSE(K.ino = 4243, OLD, "changed");                     /* not the file lord-vault read */
    REFUSE(K.min = 2, OLD, "changed");
    REFUSE(K.size = 900u << 20, OLD, "numbers");              /* past the end of the file */
#define NUM(off, len) "old\n" off "\n" len "\n8.1.4242\n/home/ana/Papers.safe"
    REFUSE(, NUM("0", LEN), "numbers");                       /* the header would be on the device */
    REFUSE(, NUM("16384", LEN), "numbers");
    REFUSE(, NUM("16777217", LEN), "numbers");
    REFUSE(, NUM("16777728", LEN), "numbers");                /* 512, not 4096 */
    REFUSE(, NUM("16777216", "1056964096"), "numbers");
    REFUSE(, NUM("16777216", "1056968704"), "numbers");
    REFUSE(, NUM("16777216", "0"), "numbers");
    REFUSE(, NUM("16777216", "4096"), "numbers");
    REFUSE(, NUM("9223372036854771712", "9223372036854771712"), "numbers");
    REFUSE(, NUM("18446744073709547520", "8192"), "numbers");
    REFUSE(, NUM("-4096", LEN), "numbers");
    REFUSE(, NUM(" 16777216", LEN), "numbers");
    REFUSE(, NUM("0x1000000", LEN), "numbers");
    REFUSE(, NUM("016777216", LEN), "numbers");
    static const char *const bad[] = { "", "old", "OLD\n16777216\n" LEN "\n8.1.4242\n/a.safe", "old\n16777216\n" LEN "\n8.1\n/a.safe",
        "old\n16777216\n" LEN "\n8.1.4242\nrelative.safe", "old\n16777216\n" LEN "\n8.1.4242\n", "old\n16777216\n" LEN "\n8.1.4242\n/a.safe\nmore",
        "old\n16777216\n" LEN "\n8.1.0\n/a.safe", "old\n16777216\n" LEN "\n8.1.4242 \n/a.safe" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) { reset(); check(!strcmp(ask(bad[i]), "ERR safe.numbers") && !K.calls, "%zu: %s", i, said); }
    static const char *const badc[] = { "", "/media/ana/Papers", "8.1", "8.1.4242.1", "8.1.4242\n", "-8.1.4242", "*", "8.1.0" };
    for (size_t i = 0; i < sizeof badc / sizeof *badc; i++) { reset(); check(!strcmp(shut(badc[i]), "ERR safe.numbers") && !K.calls, "%zu: %s", i, said); }

    /* the 9th */
    reset();
    for (int i = 1; i <= 8; i++) {
        map[i] = (Map){ .used = 1, .mounted = 1, .opened = 1, .table = 1 };
        snprintf(map[i].name, sizeof map[i].name, "lordos-safe-8.1.%d", i);
        snprintf(map[i].uuid, sizeof map[i].uuid, "LORDSAFE-1000-8.1.%d", i);
    }
    check(!strcmp(ask(OLD), "ERR safe.too-many"), "%s", said);
    snprintf(map[8].uuid, sizeof map[8].uuid, "LORDSAFE-1001-8.1.8");
    check(!strncmp(ask(OLD), "OK", 2), "another person's don't count: %s", said);

    /* closing: in use, held after the unmount, another person's */
    reset(); ask(OLD); K.busy = 1; K.log[0] = 0;
    check(!strcmp(shut("8.1.4242"), "ERR safe.busy") && map[0].mounted, "%s", said);
    K.busy = 0; map[0].held = 1;
    check(!strcmp(shut("8.1.4242"), "ERR safe.held") && map[0].used && !map[0].mounted, "unmounted and the key still there is said: %s", said);
    check(!strcmp(shut("8.1.4242"), "ERR safe.held"), "%s", said);
    map[0].held = 0;
    settle();
    check(!map[0].used, "it goes when the holder does");
    reset(); ask(OLD); snprintf(map[0].uuid, sizeof map[0].uuid, "LORDSAFE-1001-8.1.4242");
    check(!strcmp(shut("8.1.4242"), "ERR safe.missing") && map[0].mounted, "another person's: %s", said);

    /* the folder's name */
    static const char *const names[][2] = { { "/a/Papers.safe", "Papers" }, { "/a/P.SAFE", "P" }, { "/a/.safe", "_safe" }, { "/a/..safe", "_" },
        { "/a/x\ty.safe", "x_y" }, { "/a/plain", "plain" }, { "/a/a.safe.safe", "a.safe" }, { "/a/Año nuevo.safe", "Año nuevo" } };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        char arg[256], want[256];
        reset();
        snprintf(arg, sizeof arg, "old\n16777216\n" LEN "\n8.1.4242\n%s", names[i][0]);
        snprintf(want, sizeof want, "OK /media/ana/%s", names[i][1]);
        check(!strcmp(ask(arg), want), "%s: %s", names[i][0], said);
    }
    /* the key is in nothing that was said or passed on */
    check(!strstr(all_said, "0123456789abcdef") && !strstr(K.params, "0123456789abcdef"), "the key was written somewhere");

    /* the real ones: the key is read against one clock, however slowly it is fed, and one person's lock is not another's */
    uint8_t k[64];
    double took;
#define KEYFED(want, ...) do { int p[2]; if (pipe2(p, O_CLOEXEC)) return 1; fflush(NULL); pid_t c = fork(); if (!c) { close(p[0]); __VA_ARGS__; _exit(0); } close(p[1]); \
        key_pipe = p[0]; took = now_ms(); int r_ = safe_kernel.read_key(k); took = now_ms() - took; check(r_ == (want), "read_key %d", r_); kill(c, SIGKILL); waitpid(c, NULL, 0); } while (0)
#define FEED(n) do { if (write(p[1], KEY, n) < 0) _exit(1); } while (0)
    KEYFED(0, FEED(64));
    check(!memcmp(k, KEY, 64) && took < 200, "the key");
    KEYFED(0, FEED(10); usleep(20000); FEED(54));
    KEYFED(-ETIMEDOUT, for (int i = 0; i < 40; i++) { FEED(1); usleep(50000); });       /* a byte now and then: SAFE_KEY_MS in all */
    check(took >= SAFE_KEY_MS - 20 && took < SAFE_KEY_MS + 250, "one deadline for the whole key: %.0f ms", took);
    KEYFED(-ETIMEDOUT, FEED(64); usleep(2000000));                                      /* the key, and its end never comes */
    KEYFED(-EIO, FEED(63));
    KEYFED(-E2BIG, FEED(64); FEED(1));
    KEYFED(-EIO, (void)0);
    int mine = safe_kernel.lock(1000), other, again;
    took = now_ms();
    other = safe_kernel.lock(1001);
    check(mine >= 0 && other >= 0 && now_ms() - took < 100, "another person's lock is another one");
    again = safe_kernel.lock(1000);
    took = now_ms() - took;
    check(again == -EBUSY && took < SAFE_LOCK_MS + 300, "the lock is waited for so long and no more: %d, %.0f ms", again, took);
    close(mine); close(other);
    again = safe_kernel.lock(1000);
    check(again >= 0, "free again");
    close(again);
    unlink(SAFE_LOCK_DIR "/safe-1000.lock"); unlink(SAFE_LOCK_DIR "/safe-1001.lock");

    /* the closed list of tools */
    check(safedm_devname("dm-0") && safedm_devname("dm-12") && !safedm_devname("dm-") && !safedm_devname("dm-01") && !safedm_devname("dm-1p1") &&
          !safedm_devname("sda1") && !safedm_devname("dm-../sda") && !safedm_devname("dm--1"), "dm-N");
    unsigned u; SafeId d;
    check(!safedm_parse("LORDSAFE-1000-8.1.4242", &u, &d) && u == 1000 && d.ino == 4242, "a safe's uuid");
    static const char *const baduuid[] = { "", "LORDSAFE-", "LORDSAFE-1000", "LORDSAFE-1000-8.1", "CRYPT-LUKS2-x", "LORDSAFE-01000-8.1.4242", "LORDSAFE-1000-8.1.4242x", "LORDSAFE-4294967296-8.1.4" };
    for (size_t i = 0; i < sizeof baduuid / sizeof *baduuid; i++) check(safedm_parse(baduuid[i], &u, &d), "%s", baduuid[i]);

    printf("safe-admin-test: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
