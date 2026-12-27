/* safe_admin_test.c — safe-open and safe-close (src/disk/safe_admin.c) over a pretend kernel: the order of the steps, every one
 * of them failing, the helper killed after every one, and what is refused. What the pretend kernel does with a mapping, a loop
 * device and a key is what stage 0 measured on the real one (docs/ENCRYPTED-DISKS.md 16.1, 16.2, 16.11); the same on a real
 * kernel is tests/safe_e2e.sh, in a virtual machine. */
#include "disk/safe_admin.h"
#include "disk/fstool.h"
#include "disk/safe_end.h"
#include "disk/saferoom.h"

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
#include <sys/stat.h>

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
static int parent_gone;
int admin_parent_gone(void) { return parent_gone; }
int fstool_rescue(const char *p, int o, unsigned u, uint64_t m, int (*f)(void *, uint64_t), void *d, FsToolRescue *h) { (void)p; (void)o; (void)u; (void)m; (void)f; (void)d; (void)h; return -1; }
int fstool_run(const char *p, const char *const a[], const char *d, const char *i, char *c, size_t n, int q) { (void)p; (void)a; (void)d; (void)i; (void)c; (void)n; (void)q; return -1; }

/* ---- the pretend kernel ---- */
enum { F_SAFEFILE = 10, F_SAFELOCK, F_LOOP, F_DEV, F_HOLD, F_BELOW, F_INNER, F_NEWDIR, F_TOP = 100 };
enum { T_NONE, T_CRYPT, T_ERROR, T_LINEAR };
/* table: at work; next: loaded and waiting. Either being the cipher's is the key in the kernel */
typedef struct { int used, opened, mounted, deferred, table, next, held, frozen, cover, tops; char name[96], uuid[128]; unsigned minor; char at[256]; const char *under; } Map;
static Map map[32];
static struct {
    unsigned maj, min, uid; uint64_t ino, size; int regular, local, inside, missing, link;  /* the file */
    int file_open, lock, loop_fd, loop, dev_open, dev_of, key_in_ring, orphan, busy;     /* busy: a program has a file open */
    int hold, mark, keeper, swap_fails, trims, trim_fails, sync_fails;                    /* keeper: another process has the lock; 1 lets go when asked, 2 never, 3 a growth writer stuck on the limit, lets go once it is lifted */
    uint64_t left, limit; int looks, room_at, asked_at, stuck_from, orphan_at;            /* the disk below, look by look */
    uint64_t loop_off, loop_len;
    int calls, fail_at;                 /* the n-th call that can fail does */
    char point[256], log[8192], params[512];
    int e2, mk;                         /* exit codes */
    int made_fs;
    uint64_t fs, fs_after, inner_len, inner_next, inner_max, loop_size, resized;   /* a safe that grows: its ext4; the inner table; the loop device */
    char mk_args[512];
    int in_open, in_of, ro, checks, less, less_failed, given, rescuing, rescued, meanwhile, bad_dir, asked_end; const FsToolRescue *how;
    uint64_t avail, all, grows_to, pieces, pieces_end; int looks_to_grow, no_holes;    /* room inside; how its file gets longer meanwhile */
    const char *img;                    /* a real file system in a file: the tools are the real ones */
    char tool[64], tool_args[256];
    int gone, stuck, lifted, lift_fails;   /* its disk was pulled out; a program waits for that disk until there is no limit */
} K;
static const uint8_t KEY[64] = "0123456789abcdef0123456789abcdef-the-volume-key-of-this-test-xx";

static void note_(const char *s) { strncat(K.log, s, sizeof K.log - strlen(K.log) - 2); strcat(K.log, " "); }
static int fail(const char *what) { note_(what); return ++K.calls == K.fail_at; }
static Map *find(const char *name) { for (int i = 0; i < 32; i++) if (map[i].used && !strcmp(map[i].name, name)) return &map[i]; return NULL; }
static Map *of(unsigned mi) { for (int i = 0; i < 32; i++) if (map[i].used && map[i].minor == mi) return &map[i]; return NULL; }
static int keyed(const Map *m) { return m->table == T_CRYPT || m->next == T_CRYPT; }
/* the kernel's own rule: nobody holds a mapping that promised to go → it goes, with its key, and the loop device with it */
static void settle(void) {
    int keys = 0;
  for (int again = 0; again < 2; again++) {                  /* (the one under a cipher goes after it) */
    keys = 0;
    for (int i = 0; i < 32; i++) {
        Map *m = &map[i];
        if (!m->used) continue;
        m->opened = m->mounted + m->held + m->tops + (K.dev_open && K.dev_of == i) + (K.in_open && K.in_of == i) + (m->under && find(m->under) && keyed(find(m->under)));
        if (m->deferred && !m->opened) memset(m, 0, sizeof *m);
        keys += m->used && (keyed(m) || m->table == T_LINEAR || m->next == T_LINEAR);
    }
  }
    if (!K.loop_fd && !keys) K.loop = 0;             /* autoclear */
}

static int o_open(const AdminReq *r, const char *p, int ro) { (void)r; (void)p; K.ro = ro; if (fail("open")) return -EIO; if (K.missing) return -ENOENT; if (K.link) return -ELOOP; K.file_open = 1; return F_SAFEFILE; }
static int o_stat(int fd, unsigned *a, unsigned *b, uint64_t *i, uint64_t *s, unsigned *u, int *reg) {
    (void)fd; if (fail("stat")) return -EIO;
    *a = K.maj; *b = K.min; *i = K.ino; *s = K.size; *u = K.uid; *reg = K.regular; return 0;
}
static int o_local(int fd) { (void)fd; return K.local; }
static int o_inside(unsigned a, unsigned b) { (void)a; (void)b; return K.inside; }
static int o_lock(unsigned uid) { check(uid == 1000, "whose lock"); if (fail("lock")) return -EIO; K.lock = 1; return F_SAFELOCK; }
static uint64_t want_max;                                  /* of a safe that grows: 0 in the others */
static int o_list(unsigned uid, SafeMap *o, int max) {
    int n = 0;
    settle();
    for (int i = 0; i < 32; i++) {
        SafeMap x = { .opened = map[i].opened, .major = 254, .minor = map[i].minor, .ro = !!K.ro, .sectors = want_max ? want_max / 512 : 2064384, .state = map[i].table == T_CRYPT ? SAFE_LIVE : map[i].table == T_ERROR ? SAFE_DEAD : SAFE_EMPTY };
        unsigned u;
        if (!map[i].used || safedm_parse(map[i].uuid, &u, &x.id, &x.gen) || u != uid || n >= max) continue;
        snprintf(x.name, sizeof x.name, "%s", map[i].name);
        o[n++] = x;
    }
    return n;
}
static int o_loop(int fd, uint64_t off, uint64_t len, int ro, unsigned *a, unsigned *b) { (void)fd; check(ro == K.ro, "ro"); if (fail("loop")) return -EBUSY; K.loop = K.loop_fd = 1; K.loop_off = off; K.loop_len = len; K.loop_size = len ? len : K.size - off; *a = 7; *b = 3; return F_LOOP; }
static int o_create(const char *name, const char *uuid, unsigned *ma, unsigned *mi) {
    if (fail("create")) return -EIO;
    *ma = 254;
    int i = 0;
    for (; map[i].used; i++) if (!strcmp(map[i].name, name) || !strcmp(map[i].uuid, uuid)) return -EBUSY;
    map[i] = (Map){ .used = 1, .minor = 5 + (unsigned)i };
    snprintf(map[i].name, sizeof map[i].name, "%s", name);
    snprintf(map[i].uuid, sizeof map[i].uuid, "%s", uuid);
    *mi = map[i].minor;
    if (!strncmp(name, "lordos-safein-", 14)) { static char up[96]; snprintf(up, sizeof up, "lordos-safe-%s", name + 14); map[i].under = up; }
    return 0;
}
static int o_load(const char *name, uint64_t sect, const char *p, int ro) {
    check(ro == K.ro, "ro");
    (void)sect;
    if (fail("load")) return -EINVAL;
    Map *m = find(name);
    check(!K.inner_max || sect == K.inner_max, "the cipher's table is as long as the maximum");
    check(K.key_in_ring, "the key is in the keyring when the table is loaded");
    check(m->deferred && m->opened, "its removal is promised before the key is in the kernel");
    check(m->next == T_ERROR && !m->table, "after the placeholder, which was never at work");
    m->next = T_CRYPT;
    snprintf(K.params, sizeof K.params, "%s", p);
    return 0;
}
static int o_error(const char *name, uint64_t sect) {
    if (fail("error")) return -EINVAL;
    check(sect == (want_max ? want_max / 512 : 2064384), "as long as the safe: %llu", (unsigned long long)sect);
    find(name)->next = T_ERROR;
    return 0;
}
static int o_dopen(unsigned mi, int inner) { if (fail("dev")) return -ENODEV; Map *m = of(mi); check(m && (m->table || m->next), "/dev/dm-N is there only with a table"); check(!!inner == !strncmp(m->name, "lordos-safein-", 14), "which"); if (inner) { K.in_open = 1; K.in_of = (int)(m - map); settle(); return F_INNER; } K.dev_open = 1; K.dev_of = (int)(m - map); settle(); return F_DEV; }
static int o_load_in(const char *name, uint64_t len, uint64_t max, unsigned a, unsigned b, int ro) {
    check(ro == K.ro, "ro");
    if (fail("inner")) return -EINVAL;
    Map *m = find(name);
    check(m && m->deferred && m->opened, "its removal is promised before it holds the loop device");
    check(a == 7 && b == 3 && len && len <= max && len * 512 <= K.loop_size, "within the loop device: %llu", (unsigned long long)len);
    m->next = T_LINEAR; K.inner_max = max; K.inner_next = len;
    return 0;
}
static int o_given_up(int dev) { check(dev == F_DEV, "given up"); if (!K.img) return K.given; int fd = open(K.img, O_RDONLY | O_CLOEXEC), r = safe_given_up(fd); close(fd); return r; }
static int o_bytes(int dev, uint64_t *n) { check(dev == F_DEV, "bytes"); if (fail("bytes")) return -EIO; *n = K.fs; if (K.fs_after) { K.fs = K.fs_after; K.fs_after = 0; } return *n ? 0 : -ENOENT; }
static void o_sweep_in(unsigned uid) { settle(); for (int i = 0; i < 32; i++) { unsigned u; if (map[i].used && sscanf(map[i].uuid, "LORDSAFEIN-%u-", &u) == 1 && u == uid && !map[i].opened) memset(&map[i], 0, sizeof map[i]); } settle(); }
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
static int o_resume(const char *name, int quick) {
    if (fail(quick ? "resume!" : "resume")) return -EIO;
    Map *m = find(name);
    if (m->table && K.swap_fails && !quick) return -EIO;
    check(!m->table || !m->frozen, "swapped while it was frozen");
    if (m->next == T_LINEAR) K.inner_len = K.inner_next;
    if (m->next) { m->table = m->next; m->next = T_NONE; }
    settle();
    return 0;
}
static int o_status(const char *name) { settle(); return find(name) ? 0 : -ENXIO; }
static int o_key(uint8_t k[64]) { if (fail("key")) return -EIO; memcpy(k, KEY, 64); return 0; }
static long o_add(const char *d, const uint8_t k[64]) { if (fail("add")) return -EDQUOT; check(!memcmp(k, KEY, 64) && !strncmp(d, "lordsafe:", 9), "the key"); K.key_in_ring = 1; return 77; }
static void o_drop(long id) { check(id == 77, "that key"); note_("drop"); K.key_in_ring = 0; }
static int o_tool(const char *prog, const char *const a[], const char *dev) {
    int mk = strstr(prog, "mkfs.ext4") != NULL, last = 0;
    unsigned mi = 0;
    check(sscanf(dev, "dm-%u", &mi) == 1 && of(mi) && of(mi)->table == T_CRYPT, "a tool runs on the resumed mapping");
    check(!K.key_in_ring, "no key in the keyring while a tool runs");
    while (a[last]) last++;
    snprintf(K.tool, sizeof K.tool, "%s", strrchr(prog, '/') + 1); K.tool_args[0] = 0; for (int i = 0; i < last; i++) { strcat(K.tool_args, a[i]); strcat(K.tool_args, " "); }
    if (mk) { K.mk_args[0] = 0; for (int i = 0; i < last; i++) { strcat(K.mk_args, a[i]); strcat(K.mk_args, " "); } }
    check(!strcmp(a[last - (mk && want_max ? 2 : 1)], FSTOOL_FD_PATH), "the tool is given a descriptor");
    if (fail(mk ? "mkfs" : "e2fsck")) return mk ? 1 : -1;
    if (mk) { K.made_fs = 1; check(!K.mk, "made once"); K.mk = 1; return 0; }
    for (int i = 0; i < last; i++) check(strcmp(a[i], "-y"), "never a check that answers yes to everything");
    if (K.img) {
        char c[600];
        snprintf(c, sizeof c, "/usr/sbin/e2fsck %s %s %s >/dev/null 2>&1", a[0], a[1], K.img);
        K.checks++;
        int st = system(c);
        return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    }
    return K.e2;
}
static int o_mkpoint(const AdminReq *r, const char *leaf, char *dir, size_t n) { if (fail("mkpoint")) return -EPERM; snprintf(dir, n, "/media/%s/%s", r->user, leaf); snprintf(K.point, sizeof K.point, "%s", dir); return 0; }
static int o_mount(const char *dev, const char *dir, int ro) {
    check(ro == K.ro, "ro");
    unsigned mi = 0;
    check(sscanf(dev, "/dev/dm-%u", &mi) == 1, "%s", dev);
    if (fail("mount")) return -EINVAL;
    Map *m = of(mi);
    m->mounted = 1; 
    snprintf(m->at, sizeof m->at, "%s", dir);
    return 0;
}
static int o_less(unsigned a, unsigned b) { Map *m = of(b); check(a == 254 && m && m->table == T_CRYPT && !K.ro && K.inner_max, "the limit is for the cipher's mapping of one that grows: %u:%u", a, b); K.less++; return (K.less_failed = fail("less")) ? -EACCES : 0; }
static int o_own(const char *d) { (void)d; return fail("own") ? -EIO : 0; }
static int o_mounts(unsigned mi, const char *user, char *d, size_t n) { (void)user; d[0] = 0; Map *m = of(mi); if (!m || !m->mounted) return 0; snprintf(d, n, "%s\n", m->at); return 1; }
static Map *at(const char *d) { for (int i = 0; i < 32; i++) if (map[i].used && map[i].mounted && !strcmp(map[i].at, d)) return &map[i]; check(0, "nothing is mounted on %s", d); return NULL; }
/* unmounted while frozen, the file system stays in the kernel, and with it the mapping and the key */
static int covers_gone;
static int o_umount(const char *d) { note_("umount"); Map *m = at(d); if (m->cover) { m->cover--; covers_gone++; return 0; } if (K.busy || K.stuck || m->tops) return -EBUSY; m->mounted = 0; m->held += m->frozen; settle(); return 0; }
static int o_detach(const char *d) { note_("detach"); Map *m = at(d); if (m->cover) { m->cover--; return 0; } check(m->table == T_ERROR, "a lazy unmount with the key still there"); m->mounted = 0; m->held += K.busy; settle(); return 0; }
static void o_rm(const char *d) { if (!strcmp(d, K.point)) K.point[0] = 0; }
/* the top folder of it: a descriptor, which holds the mount like any other. Something of the person's mounted over it is not it */
static int o_top(const char *d, unsigned mi) { Map *m = at(d); check(m == of(mi), "another mount"); if (m->cover) return -EBUSY; m->tops++; settle(); return F_TOP + (int)(m - map); }
static Map *top(int fd) { check(fd >= F_TOP && map[fd - F_TOP].tops > 0, "on a folder that isn't open: %d", fd); return &map[fd - F_TOP]; }
static int o_trim(int fd, int ms) { top(fd); check(ms > 0 && ms <= 2000, "trim"); note_("trim"); K.trims++; return K.trim_fails ? -EOPNOTSUPP : 0; }
static int o_sync(int fd, int ms) { (void)ms; check(!top(fd)->frozen, "sync"); note_("sync"); return K.sync_fails ? -ETIMEDOUT : 0; }
static int o_hold(const char *name, int ms, int *frozen) {
    (void)name;
    note_("hold");
    if (K.keeper && (ms <= 0 || K.keeper == 2 || (K.keeper == 3 && !K.lifted))) return -EBUSY;
    if (K.keeper) { K.keeper = 0; map[0].frozen = 0; K.mark = 0; note_("keeper-thaws"); }
    if (K.rescued && K.hold) { check(ms > 0, "asked to end"); K.asked_end = 1; return -EBUSY; }
    check(!K.hold, "held twice");
    K.hold = 1;
    if (frozen) *frozen = K.mark;
    return F_HOLD;
}
static void o_mark(int h, int uid) { check(h == F_HOLD, "mark"); K.mark = uid; }
static int o_freeze(int fd, int on) {
    Map *m = top(fd);
    check(K.hold || !on, "frozen without a keeper");
    check(K.mark || !on, "frozen without its mark");
    if (on) { if (fail("freeze")) return -EIO; if (m->frozen) return -EBUSY; m->frozen = 1; } else { note_("thaw"); m->frozen = 0; }
    return 0;
}
static void o_let(int h, const char *name, int gone) { (void)name; check(h == F_HOLD && K.hold, "let go"); K.hold = 0; if (gone) K.mark = 0; }
static void o_close(int fd) { if (fd == F_SAFEFILE) K.file_open = 0; if (fd == F_SAFELOCK) K.lock = 0; if (fd == F_LOOP) K.loop_fd = 0; if (fd == F_DEV) K.dev_open = 0; if (fd == F_INNER) K.in_open = 0; if (fd >= F_TOP) top(fd)->tops--; settle(); }
static void o_nap(int ms) { (void)ms; }
static int o_gone(const SafeId *id) { return K.gone && id->maj == 8; }
static int o_no_limit(unsigned a, unsigned b) {
    Map *m = of(b);
    note_("no-limit"); K.lifted++;
    check(K.gone && !K.hold && !K.lock && a == 254 && m && m->table == T_CRYPT && m->mounted, "only the safe's own mapping, with its disk gone, before the hold is taken: %u:%u", a, b);
    if (K.lift_fails) return -EACCES;
    K.stuck = 0;
    return 0;
}
static int o_orphan(void) { return K.orphan; }
static const char *shut_while(void);
static int o_new_dir(const AdminReq *r, const char *p) { check(r->uid == 1000 && !strcmp(p, "/home/ana/Rescued"), "where: %s", p); if (K.bad_dir) return -ENOTEMPTY; return fail("folder") ? -EIO : F_NEWDIR; }
static int o_rescue(const char *dev, int out, unsigned uid, uint64_t most, int (*step)(void *, uint64_t), void *ud, FsToolRescue *how) {
    unsigned mi = 0;
    check(sscanf(dev, "dm-%u", &mi) == 1 && of(mi) && of(mi)->table == T_CRYPT && !of(mi)->mounted && K.ro && out == F_NEWDIR && uid == 1000 && most == 1056964608, "from the read-only mapping to that folder, as the person");
    check(K.hold && !K.lock && !K.key_in_ring, "the keeper's lock is held, and closing can ask");
    K.rescued++;
    memset(how, 0, sizeof *how);
    if (fail("rescue")) return -2;
    if (K.meanwhile) { K.meanwhile = 2; shut_while(); return 0; }
    check(!step(ud, 77), "nobody asked it to end");
    if (K.how) *how = *K.how; else how->unread = 3, how->bytes = 12345;
    return 0;
}
static const SafeSys fake = { o_open, o_stat, o_local, o_inside, o_loop, o_create, o_load_in, o_load, o_dopen, o_given_up, o_bytes, o_key, o_add, o_drop, o_tool, o_mkpoint, o_mount, o_less, o_own, o_close, o_orphan, o_new_dir, o_rescue };
static const SafeEndSys fake_end = { o_lock, o_list, o_sweep_in, o_status, o_remove, o_error, o_resume, o_mounts, o_umount, o_detach, o_rm, o_top, o_trim, o_sync, o_hold, o_mark, o_freeze, o_let, o_close, o_nap, o_gone, o_no_limit };
/* the disk below, for the keeper */
static int r_below(unsigned mi, const SafeId *id) { check(of(mi) && id->ino == 4242, "below"); return fail("below") ? -ESTALE : F_BELOW; }
static int r_room(int fd, uint64_t *l, uint64_t *m) { check(fd == F_BELOW, "room"); *l = K.room_at && K.looks >= K.room_at ? K.limit + SAFE_ROOM_MORE : K.left; *m = K.limit; return 0; }
static int r_stuck(void) { return K.stuck_from && K.looks >= K.stuck_from; }
static int r_orphan(void) { return K.orphan_at && K.looks >= K.orphan_at; }
static int cover_at;
static int r_wait(int ms) { if (K.rescued) { check(!ms, "a rescue only looks"); return 0; } if (cover_at && K.looks == cover_at) map[0].cover = 1; check((map[0].frozen || map[1].frozen) && ms <= 1000, "looked at once a second at least"); K.looks++; return K.looks > 200 || (K.asked_at && K.looks >= K.asked_at); }
static void r_signals(void) { note_("signals"); }
static const SafeRoomSys fake_room = { r_below, r_room, r_stuck, r_orphan, r_wait, r_signals };

/* growing: the loop device, the file and the file system below an open one */
static int g_loop(unsigned mi, const SafeId *id, uint64_t *off) { check(of(mi) && id->ino == 4242, "loop"); if (fail("loop")) return -EIO; if (!K.inner_max) return -EOPNOTSUPP; K.loop_fd = 1; *off = 16777216; return F_LOOP; }
static int g_file(unsigned mi, const SafeId *id, uint64_t *n) { (void)mi; (void)id; if (fail("file")) return -ESTALE; if (K.grows_to && K.looks >= K.looks_to_grow) K.size = K.grows_to; if (K.pieces && (!K.pieces_end || K.size < K.pieces_end) && K.looks) K.size += K.pieces; *n = K.size; return 0; }
static int g_cap(int l) { check(l == F_LOOP, "cap"); if (fail("capacity")) return -EIO; check(K.size - 16777216 > K.loop_size, "never shorter"); K.loop_size = K.size - 16777216; return 0; }
static int g_lsize(int l, uint64_t *n) { check(l == F_LOOP, "size"); if (fail("size")) return -EIO; *n = K.loop_size; return 0; }
static int g_nums(int l, unsigned *a, unsigned *b) { check(l == F_LOOP, "nums"); if (fail("numbers")) return -EIO; *a = 7; *b = 3; return 0; }
static int g_inner(const char *name, uint64_t *n) { Map *m = find(name); if (fail("asked")) return -EIO; if (!m) return -ENXIO; check(m && m->table == T_LINEAR, "%s", name); *n = K.inner_len; return 0; }
static int g_load(const char *name, uint64_t len, uint64_t max, unsigned a, unsigned b, int ro) { uint64_t was = K.inner_len; int e = o_load_in(name, len, max, a, b, ro); if (!e) check(len > was, "only longer"); return e; }
static int g_resize(int fd, uint64_t blocks) { check(top(fd) == &map[1] && !map[1].frozen, "the safe's own top folder, and not frozen: ext4 couldn't"); if (fail("resize")) return -ENOSPC; check(map[0].table == T_LINEAR && !map[0].next && blocks * 8 <= K.inner_len, "inside the mapping that is at work: %llu", (unsigned long long)blocks); check(blocks * 4096 >= K.fs, "never smaller"); K.fs = blocks * 4096; K.resized++; return 0; }
static int g_inside(int fd, uint64_t *a, uint64_t *f) { top(fd); *a = K.avail; *f = K.all; return 0; }
static int g_holes(unsigned mi, const SafeId *id) { (void)mi; (void)id; return K.no_holes ? SAFE_WRITTEN : SAFE_HOLES; }
static int g_longer(const SafeId *id) { check(id->ino == 4242, "longer"); return K.pieces && (!K.pieces_end || K.size < K.pieces_end); }
static const SafeGrowSys fake_grow = { g_loop, g_file, g_cap, g_lsize, g_nums, g_inner, g_load, g_resize, g_inside, g_holes, g_longer };

static void reset(void) {
    want_max = 0;
    memset(&K, 0, sizeof K); memset(map, 0, sizeof map); all_said[0] = 0;
    K.maj = 8; K.min = 1; K.uid = 1000; K.ino = 4242; K.size = 1ull << 30; K.regular = K.local = 1; K.avail = K.all = 2ull << 30;
}
static const AdminReq me = { .user = "ana", .home = "/home/ana", .uid = 1000, .gid = 1000 };
#define LEN "1056964608"        /* 1 GiB - 16 MiB */
static const char *ask(const char *arg) { said[0] = 0; safe_act_open(&me, arg, strlen(arg)); return said; }
static const char *shut(const char *arg) { said[0] = 0; safe_act_close(&me, arg, strlen(arg)); return said; }
#define OLD "old\n16777216\n" LEN "\n0\n8.1.4242\n/home/ana/Papers.safe"
#define NEW "new\n16777216\n" LEN "\n0\n8.1.4242\n/home/ana/Papers.safe"
static const char *shut_while(void) {
    const char *grow = (said[0] = 0, safe_act_grow(&me, "8.1.4242", 8), said);
    check(!strncmp(grow, "ERR safe.", 9) && !K.resized, "larger meanwhile: %s", grow);
    const int was = K.ro;
    check(!strcmp(ask("old\n16777216\n" LEN "\n107374182400\n8.1.4242\n/home/ana/Papers.safe"), "ERR safe.in-use"), "opened to write in it meanwhile: %s", said);
    K.ro = was;
    check(!strcmp(shut("8.1.4242"), "ERR safe.held") && K.asked_end, "closing asks it to end: %s", said);
    return said;
}
static const char *freeze_(const char *arg) { said[0] = 0; safe_act_freeze(&me, arg, strlen(arg)); return said; }
static const char *thaw_(const char *arg) { said[0] = 0; safe_act_thaw(&me, arg, strlen(arg)); return said; }
static const SafeId ID = { 8, 1, 4242 };
static const char *end_(int how) { const char *w = safe_end(1000, "ana", &ID, how); return w ? w : "closed"; }
static int nothing_left(void) { settle(); return !map[0].used && !K.loop && !K.key_in_ring && !K.file_open && !K.lock && !K.dev_open && !K.in_open && !map[1].used && !K.point[0] && !K.hold && !K.mark; }

static jmp_buf dead;
static int kill_at;
static void killer(int step) { if (step == kill_at) longjmp(dead, 1); }
/* a killed process: its descriptors and its own keyring go, and nothing of ours runs */
static void die(void) { K.file_open = K.lock = K.loop_fd = K.in_open = K.dev_open = K.key_in_ring = K.hold = 0; for (int i = 0; i < 32; i++) map[i].tops = 0; settle(); }

int main(void) {
    safe_sys = &fake;
    safe_end_sys = &fake_end;
    safe_room_sys = &fake_room;
    safe_grow_sys = &fake_grow;

    /* it opens, and in this order */
    reset();
    check(!strcmp(ask(OLD), "OK /media/ana/Papers"), "%s", said);
    check(!strcmp(K.log, "open stat key lock loop create error dev promise add load drop resume e2fsck mkpoint mount "), "%s", K.log);
    check(!strcmp(K.params, "aes-xts-plain64 :64:logon:lordsafe:lordos-safe-8.1.4242 0 7:3 0 2 sector_size:4096 allow_discards"), "%s", K.params);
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
    check(!strcmp(K.log, "lock hold trim umount "), "space given back, a plain unmount and nothing else: %s", K.log);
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
        check(n == (fresh ? 17 : 15), "%d calls were made to fail", n);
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
    for (int fresh = 0; fresh < 2; fresh++) for (kill_at = 1; kill_at <= 9; kill_at++) {
        reset();
        if (!setjmp(dead)) { ask(fresh ? NEW : OLD); check(0, "step %d was not reached", kill_at); continue; }
        die();
        int stays = map[0].used;
        if (kill_at == 3 || kill_at == 4) check(stays && !keyed(&map[0]) && !K.loop, "%d: an empty mapping, and no key", kill_at);
        else if (kill_at == 9) check(map[0].mounted, "9: open");
        else check(!stays && !K.loop, "%d: nothing", kill_at);
        if (kill_at == 9) {
            kill_at = 0;
            check(!strcmp(shut("8.1.4242"), "OK closed") && !map[0].used && !K.loop, "9: closing cleans everything (%s)", said);
            kill_at = 9;
            continue;
        }
        /* what stayed goes with the next opening of another safe of that person, or with a safe-close of it */
        int k = kill_at;
        kill_at = 0;
        Map was = map[0];
        K.mk = 0;
        if (stays) { check(!strcmp(shut("8.1.4242"), "OK closed") && !map[0].used && !K.loop, "%d: safe-close cleans it (%s)", k, said); map[0] = was; }
        check(!strcmp(ask(fresh ? NEW : OLD), "OK /media/ana/Papers"), "%d: it opens again: %s", k, said);
        map[1] = (Map){ .used = 1, .next = T_ERROR, .minor = 50 };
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
    kill_at = 19;
    if (!setjmp(dead)) { shut("8.1.4242"); check(0, "19 was not reached"); }
    die();
    check(!map[0].used && !K.loop, "19: the kernel finishes it");
    safe_test_step = NULL;

    /* ---- a file that grows (section 18): one more mapping, and the cipher's as long as the maximum ---- */
#define MAXI "107374182400"
#define GROW reset(); want_max = 107374182400ull; K.fs = 1056964608ull
#define GOLD "old\n16777216\n" LEN "\n" MAXI "\n8.1.4242\n/home/ana/Papers.safe"
#define GNEW "new\n16777216\n" LEN "\n" MAXI "\n8.1.4242\n/home/ana/Papers.safe"
    GROW;
    check(!strcmp(ask(GOLD), "OK /media/ana/Papers"), "%s", said);
    check(!strcmp(K.log, "open stat key lock loop create error dev promise inner resume create error dev promise add load drop resume less bytes e2fsck bytes mkpoint mount "), "%s", K.log);
    check(!strcmp(map[0].name, "lordos-safein-8.1.4242") && !strcmp(map[0].uuid, "LORDSAFEIN-1000-8.1.4242") && !strcmp(map[1].uuid, "LORDSAFE-1000-8.1.4242"), "%s %s", map[0].name, map[1].uuid);
    check(!strcmp(K.params, "aes-xts-plain64 :64:logon:lordsafe:lordos-safe-8.1.4242 0 254:5 0 2 sector_size:4096 allow_discards"), "%s", K.params);
    check(K.loop_len == 0 && K.inner_len * 512 == 1056964608 && K.inner_max == want_max / 512 && map[0].deferred && !K.in_open, "the file's part, and nothing up to the maximum");
    check(!strcmp(ask(GOLD), "ERR safe.in-use"), "opened twice: %s", said);
    /* it grows: longer, and never by itself */
#define GROW_(a) (said[0] = 0, safe_act_grow(&me, a, strlen(a)), said)
    K.log[0] = 0; K.size = 3ull << 30;
    check(!strcmp(GROW_("8.1.4242"), "OK 3204448256") && K.fs == 3204448256ull && K.inner_len * 512 == K.fs, "%s", said);
    check(!strcmp(K.log, "hold loop file numbers asked size capacity size inner resume! resize "), "the file, the loop device, the mapping, the file system: %s", K.log);
    check(!strcmp(GROW_("8.1.4242"), "OK 3204448256") && !K.hold && !map[1].tops && !K.loop_fd, "asked again: %s", said);
    K.size = 2ull << 30;
    check(!strcmp(GROW_("8.1.4242"), "OK 3204448256") && K.loop_size == 3204448256ull, "a file that somebody cut is not followed: %s", said);
    K.size = 200ull << 30;
    check(!strcmp(GROW_("8.1.4242"), "OK " MAXI) && K.inner_len == K.inner_max, "never past the maximum: %s", said);
    K.log[0] = 0;
    check(!strcmp(shut("8.1.4242"), "OK closed") && nothing_left(), "it closes as the others, and its two mappings and the loop device go: %s: %s", said, K.log);
    check(!strcmp(GROW_("8.1.4242"), "ERR safe.missing"), "%s", said);
    /* a new one: as large as its file */
    GROW;
    check(!strcmp(ask(GNEW), "OK /media/ana/Papers") && strstr(K.mk_args, "-E root_owner=1000:1000,nodiscard,lazy_itable_init=0,resize=26214400 " FSTOOL_FD_PATH " 258048 "), "%s: %s", said, K.mk_args);
    /* every call failing, at opening and at growing */
    for (int fresh = 0; fresh < 2; fresh++) for (int i = 1; i < 60; i++) {
        GROW; K.fail_at = i;
        const char *a = ask(fresh ? GNEW : GOLD);
        if (K.calls < i) { check(!strncmp(a, "OK", 2) && i > 20, "%d: %s", i, a); break; }
        /* (only the limit on what waits to be written isn't needed) */
        if (K.less && !strncmp(a, "OK", 2) && strstr(K.log, "less ") && K.less_failed) continue;
        if (!strncmp(a, "OK", 2)) { check(0, "call %d (%s) failed and it opened", i, K.log); continue; }
        check(!strncmp(a, "ERR safe.", 9) && nothing_left(), "call %d (%s): %s", i, K.log, a);
    }
    for (int i = 1; i < 30; i++) {
        GROW; ask(GOLD); K.size = 3ull << 30; K.fail_at = K.calls + i;
        const char *a = GROW_("8.1.4242");
        if (K.calls < K.fail_at) { check(!strncmp(a, "OK", 2) && i > 8, "%d: %s", i, a); break; }
        check(!strncmp(a, "ERR safe.", 9) && !K.hold && !map[1].tops && !K.loop_fd && map[1].mounted && map[1].table == T_CRYPT, "%d: %s: open as it was", i, a);
        K.fail_at = 0;
        check(!strcmp(GROW_("8.1.4242"), "OK 3204448256") && K.fs == 3204448256ull, "%d: asked again it goes on from there: %s", i, said);
        check(!strcmp(shut("8.1.4242"), "OK closed") && nothing_left(), "%d: %s", i, said);
    }
    /* killed at every step */
    safe_test_step = killer;
    static const int steps[] = { 2, 10, 11, 12, 3, 4, 5, 6, 7, 8, 9 };
    for (static size_t i = 0; i < sizeof steps / sizeof *steps; i++) {
        GROW; kill_at = steps[i];
        if (!setjmp(dead)) { ask(GOLD); check(0, "step %d was not reached", steps[i]); }
        die();
        kill_at = 0;
        if (steps[i] == 9) { check(map[1].mounted, "9: open"); check(!strcmp(shut("8.1.4242"), "OK closed") && nothing_left(), "9: %s", said); continue; }
        for (int k = 0; k < 32; k++) check(!map[k].used || (!keyed(&map[k]) && map[k].table != T_LINEAR && map[k].next != T_LINEAR), "%d: %s stayed with something", steps[i], map[k].name);
        check(!K.loop, "%d: the loop device", steps[i]);
        check(!strcmp(ask(GOLD), "OK /media/ana/Papers"), "%d: it opens again: %s", steps[i], said);
        check(!strcmp(shut("8.1.4242"), "OK closed") && nothing_left(), "%d: nothing is left: %s", steps[i], said);
    }
    for (static int k = 40; k <= 43; k++) {
        GROW; ask(GOLD); K.size = 3ull << 30; kill_at = k;
        if (!setjmp(dead)) { GROW_("8.1.4242"); check(0, "step %d was not reached", k); }
        die();
        kill_at = 0;
        check(map[1].mounted && map[1].table == T_CRYPT, "%d: open as it was", k);
        check(!strcmp(GROW_("8.1.4242"), "OK 3204448256") && K.fs == 3204448256ull, "%d: the next one goes on: %s", k, said);
    }
    safe_test_step = NULL;
    /* refused, or left alone */
    GROW; ask(GOLD); snprintf(map[1].uuid, 128, "LORDSAFE-1001-8.1.4242"); check(!strcmp(GROW_("8.1.4242"), "ERR safe.missing") && !K.resized, "another person's: %s", said);
    GROW; ask(GOLD); K.keeper = 1; check(!strcmp(GROW_("8.1.4242"), "ERR safe.in-use") && !K.resized && K.keeper, "while it waits for room or is being closed: %s", said);
    GROW; ask(GOLD); map[1].cover = 1; check(!strcmp(GROW_("8.1.4242"), "ERR safe.in-use") && !K.resized && !K.hold, "covered by something of the person's: %s", said);
    reset(); ask(OLD); check(!strcmp(GROW_("8.1.4242"), "ERR safe.fixed") && !K.resized && !K.hold, "one of today's: %s", said);
    static const char *const badg[] = { "", "8.1", "/home/ana/Papers.safe", "8.1.4242\n107374182400", "*" };
    for (size_t i = 0; i < sizeof badg / sizeof *badg; i++) { reset(); check(!strcmp(GROW_(badg[i]), "ERR safe.numbers") && !K.calls, "%zu: %s", i, said); }
    /* little room left inside: who writes waits until the file is longer and the mapping has it, and not while the file system grows */
#define TIGHT GROW; ask(GOLD); K.avail = 100ull << 20; K.log[0] = all_said[0] = 0; K.looks = 0
    TIGHT; K.grows_to = 3ull << 30; K.looks_to_grow = 4;
    check(!strcmp(GROW_("8.1.4242"), "OK 3204448256") && strstr(all_said, "LOG frozen") && K.looks == 4 && !map[1].frozen && !K.mark && !K.hold, "%s: %s", said, K.log);
    { const char *f = strstr(K.log, "freeze "), *in = strstr(K.log, "inner "), *t = strstr(K.log, "thaw "), *z = strstr(K.log, "resize ");
      check(strstr(K.log, "signals ") < f && f < in && in < t && t < z, "frozen, longer, goes on, and then the file system: %s", K.log); }
    /* a stick, where it gets longer a piece at a time: not at the first one */
    TIGHT; K.no_holes = 1; K.pieces = 16 << 20; K.pieces_end = (1ull << 30) + (256 << 20);
    check(!strcmp(GROW_("8.1.4242"), "OK 1325400064") && K.looks == 16, "not before whoever makes it longer has ended: %s, %d looks", said, K.looks);
    TIGHT; K.no_holes = 1; K.pieces = 16 << 20; K.pieces_end = (1ull << 30) + (48 << 20);
    check(!strcmp(GROW_("8.1.4242"), "OK 1107296256") && K.looks < 10, "whoever made it longer has ended: with what there is, at once: %s, %d", said, K.looks);
    TIGHT; K.size = 3ull << 30; check(!strcmp(GROW_("8.1.4242"), "OK 3204448256") && !K.looks && !map[1].frozen, "the file is longer already: %s", said);
    GROW; ask(GOLD); K.size = 3ull << 30; K.log[0] = 0; check(!strcmp(GROW_("8.1.4242"), "OK 3204448256") && !strstr(K.log, "freeze"), "with room it never waits: %s", K.log);
    GROW; ask(GOLD); K.avail = 3ull << 30; K.no_holes = 1; K.size = 3ull << 30; K.log[0] = 0; check(!strcmp(GROW_("8.1.4242"), "OK 3204448256") && !strstr(K.log, "freeze"), "a stick: the same: %s", K.log);
    TIGHT; K.asked_at = 3; check(!strcmp(GROW_("8.1.4242"), "ERR safe.failed") && !map[1].frozen && !K.mark && !K.hold && !K.resized, "asked to let go (⏏, a sleep, a sign-out): %s", said);
    TIGHT; K.orphan_at = 3; check(!strcmp(GROW_("8.1.4242"), "ERR safe.failed") && !map[1].frozen && !K.mark, "who asked died: %s", said);
    TIGHT; K.stuck_from = 1; check(!strcmp(GROW_("8.1.4242"), "ERR safe.failed") && !map[1].frozen && K.looks <= 52, "the desktop itself waited for it: %d", K.looks);
    for (int i = 1; i < 30; i++) {
        TIGHT; K.grows_to = 3ull << 30; K.fail_at = K.calls + i;
        const char *a = GROW_("8.1.4242");
        if (K.calls < K.fail_at) { check(!strncmp(a, "OK", 2) && i > 9, "%d: %s", i, a); break; }
        check(!strncmp(a, "ERR safe.", 9) && !map[1].frozen && !K.mark && !K.hold && !map[1].tops, "%d (%s): never left frozen: %s", i, K.log, a);
    }
    /* killed while it waits: its mark says so, and whoever comes thaws, as with the other keeper */
    safe_test_step = killer; kill_at = 44;
    TIGHT;
    if (!setjmp(dead)) { GROW_("8.1.4242"); check(0, "44 was not reached"); }
    die(); kill_at = 0; safe_test_step = NULL;
    check(map[1].frozen && K.mark == 1000, "left frozen");
    check(!strcmp(GROW_("8.1.4242"), "ERR safe.in-use") && K.mark == 1000, "%s", said);
    check(!strcmp(thaw_("8.1.4242"), "OK thawed") && !map[1].frozen && !K.mark, "%s", said);

    /* only to be read: everything is, and the check changes nothing */
#define GRO "ro\n16777216\n" LEN "\n0\n8.1.4242\n/home/ana/Papers.safe"
    reset(); check(!strcmp(ask(GRO), "OK /media/ana/Papers") && K.ro && !strcmp(K.tool_args, "-n -f " FSTOOL_FD_PATH " ") && !K.made_fs, "%s: %s", said, K.tool_args);
    check(!strcmp(K.params, "aes-xts-plain64 :64:logon:lordsafe:lordos-safe-8.1.4242 0 7:3 0 1 sector_size:4096"), "nothing is given back either: %s", K.params);
    check(!strcmp(shut("8.1.4242"), "OK closed") && nothing_left(), "%s", said);
    reset(); K.e2 = 1; check(!strcmp(ask(GRO), "ERR safe.check") && nothing_left(), "one that would have to be repaired isn't opened so: %s", said);
    GROW; check(!strcmp(ask("ro\n16777216\n" LEN "\n" MAXI "\n8.1.4242\n/home/ana/Papers.safe"), "OK /media/ana/Papers") && K.ro, "one that grows too: %s", said);
    reset(); check(!strcmp(ask("rw\n16777216\n" LEN "\n0\n8.1.4242\n/home/ana/Papers.safe"), "ERR safe.numbers"), "%s", said);

    /* a rescue: only of one that a check gave up and that has errors, everything read-only, and never mounted: its files are copied out and everything goes */
#define RES_(m) "rescue\n16777216\n" LEN "\n" m "\n8.1.4242\n/home/ana/Papers.safe\n/home/ana/Rescued"
#define RES(m) (K.rescuing = 1, RES_(m))
    for (int k = 0; k < 2; k++) for (int mark = 1; mark <= 2; mark++) {
        if (k) { GROW; } else reset();
        K.given = mark; K.e2 = 4;
        check(!strcmp(ask(k ? RES(MAXI) : RES("0")), "OK 3 12345 all") && K.ro == 1 && !strcmp(K.tool_args, "-n -f " FSTOOL_FD_PATH " ") && !K.less, "%d %d: %s: %s", k, mark, said, K.tool_args);
        check(!strstr(K.log, "mount") && !strstr(K.log, "mkpoint") && K.rescued == 1 && nothing_left(), "never mounted, and nothing of it is left: %s", K.log);
        check(strstr(K.params, " 1 sector_size:4096") && !strstr(K.params, "discards"), "%s", K.params);
        check(strstr(all_said, "LOG rescued 77"), "it says how far it is: %s", all_said);
    }
    static const struct { FsToolRescue h; const char *say; } ways[] = { { { .stopped = 1 }, "OK 0 0 stopped" }, { { .no_space = 1, .unread = 1, .bytes = 9 }, "OK 1 9 space" }, { { .too_much = 1 }, "OK 0 0 much" }, { { .died = 1 }, "OK 0 0 died" } };
    for (size_t i = 0; i < sizeof ways / sizeof *ways; i++) { reset(); K.given = 1; K.e2 = 4; K.how = &ways[i].h; check(!strcmp(ask(RES("0")), ways[i].say) && nothing_left(), "%s", said); }
    /* while its files come out: it can't be opened, nor made larger, and closing it asks for the end of it */
    GROW; K.given = 1; K.e2 = 4; K.meanwhile = 1; ask(RES(MAXI)); check(K.meanwhile == 2 && nothing_left(), "%s", said);
    reset(); K.given = 1; K.e2 = 4; K.bad_dir = 1; check(!strcmp(ask(RES("0")), "ERR safe.folder") && !K.rescued && nothing_left(), "a folder that isn't empty, or isn't theirs: %s", said);
    reset(); K.e2 = 4; check(!strcmp(ask(RES("0")), "ERR safe.failed") && !strstr(K.log, "e2fsck") && !K.rescued && nothing_left(), "one that no check gave up: %s", said);
    static const int ends_[] = { 1, 2, 3, 5, 8, 12, 16, 32, 64, 126, 127, 128, 134, 137, 139, 255 };
    for (size_t i = 0; i < sizeof ends_ / sizeof *ends_; i++) { reset(); K.given = 1; K.e2 = ends_[i]; check(!strcmp(ask(RES("0")), "ERR safe.check") && !K.rescued && nothing_left(), "the check didn't end finding errors, %d: %s", ends_[i], said); }
    reset(); K.given = 1; K.e2 = 0; check(!strcmp(ask(RES("0")), "ERR safe.failed") && !K.rescued && nothing_left(), "one without errors: %s", said);
    reset(); K.given = 1; K.e2 = 4; check(!strcmp(ask(OLD), "ERR safe.check") && !strstr(K.log, "e2fsck") && nothing_left(), "and to write in it, it isn't opened: %s", said);
    static const char *const badres[] = { "rescue\n16777216\n" LEN "\n0\n8.1.4242\n/home/ana/Papers.safe", "rescue\n16777216\n" LEN "\n0\n8.1.4242\n/home/ana/Papers.safe\n", "rescue\n16777216\n" LEN "\n0\n8.1.4242\n/home/ana/Papers.safe\nRescued",
        "rescue\n16777216\n" LEN "\n0\n8.1.4242\n/home/ana/Papers.safe\n/home/ana/R\n/etc", "old\n16777216\n" LEN "\n0\n8.1.4242\n/home/ana/Papers.safe\n/home/ana/R", "ro\n16777216\n" LEN "\n0\n8.1.4242\n/home/ana/Papers.safe\n/home/ana/R" };
    for (size_t i = 0; i < sizeof badres / sizeof *badres; i++) { reset(); check(!strcmp(ask(badres[i]), "ERR safe.numbers") && !strstr(K.log, "open"), "%zu: %s", i, said); }
    for (int i = 1; i < 60; i++) {
        GROW; K.given = 1; K.e2 = 4; K.fail_at = i;
        const char *a = ask(RES(MAXI));
        if (K.calls < i) { check(!strncmp(a, "OK", 2) && i > 15, "%d: %s", i, a); break; }
        check(!strncmp(a, "ERR safe.", 9) && nothing_left(), "rescue, %d (%s): %s", i, K.log, a);
    }
    /* what waits to be written: a limit for each one that grows, and it opens without it too */
    GROW; check(!strcmp(ask(GOLD), "OK /media/ana/Papers") && K.less == 1, "%s: %d", said, K.less);
    reset(); check(!strcmp(ask(OLD), "OK /media/ana/Papers") && !K.less, "not for the others: %d", K.less);
    { GROW; int at_ = 0; for (int i = 1; i < 60 && !at_; i++) { GROW; K.fail_at = i; ask(GOLD); size_t l = strlen(K.log); (void)l; if (K.less) { at_ = i; check(!strcmp(said, "OK /media/ana/Papers"), "the kernel didn't take it: %s", said); } else check(!strncmp(said, "ERR", 3), "%d: %s", i, said); } check(at_, "never reached"); }

    /* a file that was cut: what is inside goes past its end, before or after its journal is read */
    GROW; K.fs += 4096; check(!strcmp(ask(GOLD), "ERR safe.check") && !strstr(K.log, "e2fsck") && nothing_left(), "%s: %s", said, K.log);
    GROW; K.fs_after = K.fs + 4096; check(!strcmp(ask(GOLD), "ERR safe.check") && nothing_left(), "%s", said);
    /* the maximum is text of the file's: only one that can be */
#define MAXN(m) "old\n16777216\n" LEN "\n" m "\n8.1.4242\n/home/ana/Papers.safe"
    static const char *const badmax[] = { MAXN("4096"), MAXN("1056960512"), MAXN("107374182401"), MAXN("107374182912"), MAXN("70368744181760"), MAXN("9223372036854771712"),
        MAXN("18446744073709547520"), MAXN("-1"), MAXN(""), MAXN("0107374182400"), MAXN("1e12"), MAXN(" 107374182400") };
    for (size_t i = 0; i < sizeof badmax / sizeof *badmax; i++) { reset(); check(!strcmp(ask(badmax[i]), "ERR safe.numbers") && nothing_left() && !strstr(K.log, "loop"), "%zu: %s", i, said); }
    reset(); want_max = 1056964608; check(!strcmp(ask(MAXN(LEN)), "OK /media/ana/Papers") && K.inner_len == K.inner_max, "at its maximum already: %s", said);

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
#define NUM(off, len) "old\n" off "\n" len "\n0\n8.1.4242\n/home/ana/Papers.safe"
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
    static const char *const bad[] = { "", "old", "OLD\n16777216\n" LEN "\n0\n8.1.4242\n/a.safe", "old\n16777216\n" LEN "\n0\n8.1\n/a.safe",
        "old\n16777216\n" LEN "\n0\n8.1.4242\nrelative.safe", "old\n16777216\n" LEN "\n0\n8.1.4242\n", "old\n16777216\n" LEN "\n0\n8.1.4242\n/a.safe\nmore",
        "old\n16777216\n" LEN "\n0\n8.1.0\n/a.safe", "old\n16777216\n" LEN "\n0\n8.1.4242 \n/a.safe" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) { reset(); check(!strcmp(ask(bad[i]), "ERR safe.numbers") && !K.calls, "%zu: %s", i, said); }
    static const char *const badc[] = { "", "/media/ana/Papers", "8.1", "8.1.4242.1", "8.1.4242\n", "-8.1.4242", "*", "8.1.0" };
    for (size_t i = 0; i < sizeof badc / sizeof *badc; i++) { reset(); check(!strcmp(shut(badc[i]), "ERR safe.numbers") && !K.calls, "%zu: %s", i, said); }

    /* the 9th */
    reset();
    for (int i = 1; i <= 8; i++) {
        map[i] = (Map){ .used = 1, .mounted = 1, .opened = 1, .table = T_CRYPT, .minor = 50u + (unsigned)i };
        snprintf(map[i].name, sizeof map[i].name, "lordos-safe-8.1.%d", i);
        snprintf(map[i].uuid, sizeof map[i].uuid, "LORDSAFE-1000-8.1.%d", i);
    }
    check(!strcmp(ask(OLD), "ERR safe.too-many"), "%s", said);
    snprintf(map[8].uuid, sizeof map[8].uuid, "LORDSAFE-1001-8.1.8");
    check(!strncmp(ask(OLD), "OK", 2), "another person's don't count: %s", said);

    /* its disk was pulled out, and a program waits for it: who writes goes on, and then it closes. With the disk there, nothing is touched */
    for (int how = SAFE_PLAIN; how <= SAFE_CERTAIN; how++) {
        reset(); ask(OLD); K.log[0] = 0; K.gone = K.stuck = 1;
        check(!strcmp(end_(how), "closed") && K.lifted == 1 && nothing_left(), "its disk is gone, %d: %s", how, K.log);
        const char *l = strstr(K.log, "no-limit"), *u = strstr(K.log, "umount");
        check(l && l < strstr(K.log, "hold") && strstr(K.log, "hold") < u, "lifted before the hold, and both before the unmount: %s", K.log);
    }
    reset(); ask(OLD); K.stuck = 1;
    check(!strcmp(end_(SAFE_PLAIN), "busy") && !K.lifted && map[0].mounted && !K.hold, "the disk is there: in use, and its limit stays");
    /* the look itself, over a pretend /sys: gone, and then another disk is given the same number. That is a disk that is there: nothing is written */
    {
        char d[] = "/tmp/lordos-gone-XXXXXX", p[3][80];
        check(mkdtemp(d) != NULL, "a folder");
        snprintf(p[0], sizeof p[0], "%s/dev", d); snprintf(p[1], sizeof p[1], "%s/dev/block", d); snprintf(p[2], sizeof p[2], "%s/dev/block/8:1", d);
        check(!safedm_disk_gone(d, &ID), "no /sys: not known");
        mkdir(p[0], 0700); mkdir(p[1], 0700);
        K.gone = safedm_disk_gone(d, &ID);
        check(K.gone == 1, "its number isn't there");
        mkdir(p[2], 0700);
        K.gone = safedm_disk_gone(d, &ID);
        check(!K.gone && !strcmp(end_(SAFE_PLAIN), "busy") && !K.lifted && K.stuck, "another disk with its number: present, and nothing is written");
        for (int i = 2; i >= 0; i--) rmdir(p[i]);
        rmdir(d);
    }
    K.gone = K.lift_fails = 1;
    check(!strcmp(end_(SAFE_PLAIN), "busy") && K.lifted == 1 && !K.hold, "it can't be lifted: in use, as before");
    K.lift_fails = 0; K.busy = 1;
    check(!strcmp(end_(SAFE_PLAIN), "busy") && !K.stuck && map[0].mounted, "a program that keeps its file open: in use, and it waits no more");
    K.busy = 0;
    check(!strcmp(end_(SAFE_PLAIN), "closed") && nothing_left(), "and it closes once that one ends");
    /* its disk is gone AND a keeper genuinely won't let go even after the limit is lifted: the lift runs first (it can't hurt and drops no data), then the hold
     * fails, so a plain close says "failed" and lord-server's close-by-itself tries again. The growth's own stuck writer is the freed-keeper case right below */
    reset(); ask(OLD); K.gone = 1; K.keeper = 2; K.log[0] = 0;
    check(!strcmp(end_(SAFE_PLAIN), "failed") && K.lifted == 1, "disk gone, keeper truly stuck: lifted first, then failed (%s)", K.log);
    /* the freed keeper: its disk is gone and the keeper is the growth's own writer, stuck waiting on the limit. Lifting the limit first lets it go on, get its error
     * and end; the hold then takes it and the safe closes. The lift comes before the hold in the log */
    reset(); ask(OLD); K.gone = 1; K.keeper = 3; K.log[0] = 0;
    check(!strcmp(end_(SAFE_PLAIN), "closed") && K.lifted == 1 && strstr(K.log, "keeper-thaws") && nothing_left(), "disk gone, keeper freed by the lift: closed (%s)", K.log);
    { const char *l = strstr(K.log, "no-limit"); check(l && l < strstr(K.log, "hold"), "the limit is lifted before the hold: %s", K.log); }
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

    /* ---- closing for certain (c), which only lord-sessiond asks for, after a sign-out ---- */
    reset(); ask(OLD); K.log[0] = 0;
    check(!strcmp(end_(SAFE_CERTAIN), "closed") && nothing_left() && !strstr(K.log, "error") && !strstr(K.log, "detach"), "nothing used it: the plain way is enough: %s", K.log);
    reset(); ask(OLD); K.busy = 1; K.log[0] = 0;
    check(!strcmp(end_(SAFE_CERTAIN), "closed"), "with a file open");
    check(strstr(K.log, "umount sync error resume detach ") != NULL, "in this order: %s", K.log);
    check(map[0].used && map[0].table == T_ERROR && !map[0].mounted && !K.loop && !K.hold, "no key and no loop device; the program keeps a mapping of nothing");
    /* and that program is still there when the person comes back: the safe opens again, under another name */
    K.busy = 0;
    check(!strcmp(ask(OLD), "OK /media/ana/Papers"), "it opens again: %s", said);
    check(!strcmp(map[1].name, "lordos-safe-8.1.4242+1") && !strcmp(map[1].uuid, "LORDSAFE-1000-8.1.4242+1") && map[1].table == T_CRYPT && map[0].table == T_ERROR, "%s", map[1].name);
    check(!strcmp(ask(OLD), "ERR safe.in-use"), "once: %s", said);
    check(!strcmp(shut("8.1.4242"), "OK closed") && !map[1].used && map[0].used, "the one that is open closes: %s", said);
    check(!strcmp(shut("8.1.4242"), "ERR safe.missing"), "what is left isn't an open safe: %s", said);
    map[0].held = 0; settle();
    check(nothing_left(), "it goes when that program ends");
    /* nine of those, and no more; and they don't count as open */
    reset();
    for (int i = 0; i < 9; i++) { ask(OLD); K.busy = 1; check(!strcmp(end_(SAFE_CERTAIN), "closed"), "%d", i); K.busy = 0; }
    check(!strncmp(ask(OLD), "OK", 2), "the ninth left and it opens: %s", said);
    K.busy = 1; end_(SAFE_CERTAIN); K.busy = 0;
    check(!strcmp(ask(OLD), "ERR safe.in-use"), "ten left: %s", said);
    /* never on ⏏, on lock or on sleep: root's own action can't ask for it */
    reset(); ask(OLD); K.busy = 1; K.log[0] = 0;
    check(!strcmp(shut("8.1.4242"), "ERR safe.busy") && map[0].table == T_CRYPT && map[0].mounted && !strstr(K.log, "error") && !strstr(K.log, "sync"), "%s: %s", said, K.log);
    /* held by a program with a view of the disks of its own: unmounted, and then the swap */
    reset(); ask(OLD); map[0].held = 1;
    check(!strcmp(end_(SAFE_CERTAIN), "closed") && map[0].table == T_ERROR && !K.loop, "a private view");
    /* a disk that doesn't answer, and a file system that can't be written: the key goes all the same */
    reset(); ask(OLD); K.busy = K.sync_fails = K.swap_fails = 1; K.log[0] = 0;
    check(!strcmp(end_(SAFE_CERTAIN), "closed") && map[0].table == T_ERROR && strstr(K.log, "resume! "), "%s", K.log);
    for (int i = 1; i < 8; i++) {
        reset(); ask(OLD); K.busy = 1; K.fail_at = K.calls + i;
        const char *w = end_(SAFE_CERTAIN);
        if (!strcmp(w, "closed")) check(map[0].table == T_ERROR && !keyed(&map[0]), "%d: closed is said only without a key", i);
        else check(map[0].table == T_CRYPT && !K.hold && !K.lock, "%d: %s", i, w);
        if (K.calls < K.fail_at) break;
    }
    /* killed in the middle of it */
    safe_test_step = killer;
    for (kill_at = 20; kill_at <= 22; kill_at++) {
        reset(); K.busy = 0; int k = kill_at; kill_at = 0; ask(OLD); kill_at = k; K.busy = 1;
        if (!setjmp(dead)) { end_(SAFE_CERTAIN); check(0, "%d was not reached", k); }
        die();
        kill_at = 0;
        if (k == 20) check(map[0].table == T_CRYPT && map[0].mounted, "20: open as it was");
        else check(!keyed(&map[0]), "%d: no key", k);
        check(!safe_end_all(1000, "ana", SAFE_CERTAIN) && !keyed(&map[0]) && !map[0].mounted && !K.loop, "%d: the next look finishes it", k);
        kill_at = k;
    }
    kill_at = 0; safe_test_step = NULL;
    /* all of one person's, and nobody else's */
    reset(); ask(OLD);
    map[1] = map[0]; map[1].minor = 60; snprintf(map[1].name, 96, "lordos-safe-8.1.7"); snprintf(map[1].uuid, 128, "LORDSAFE-1000-8.1.7"); snprintf(map[1].at, 256, "/media/ana/Other");
    map[2] = map[1]; map[2].minor = 61; snprintf(map[2].name, 96, "lordos-safe-8.1.8"); snprintf(map[2].uuid, 128, "LORDSAFE-1001-8.1.8"); snprintf(map[2].at, 256, "/media/bruno/His");
    map[3] = (Map){ .used = 1, .next = T_ERROR, .minor = 62 }; snprintf(map[3].name, 96, "lordos-safe-8.1.9"); snprintf(map[3].uuid, 128, "LORDSAFE-1000-8.1.9");
    check(!safe_end_all(1000, "ana", SAFE_PLAIN) && !map[0].used && !map[1].used && !map[3].used && map[2].mounted, "both, and a leftover; another person's stays");
    reset(); ask(OLD); K.busy = 1;
    check(safe_end_all(1000, "ana", SAFE_PLAIN) == 1 && map[0].table == T_CRYPT && map[0].mounted, "a lord-server that died: with a file open it stays, and is said");

    /* ---- giving space back (a) ---- */
    reset(); ask(OLD); K.trim_fails = 1;
    check(!strcmp(shut("8.1.4242"), "OK closed") && K.trims == 1, "a disk that can't (FAT32): %s", said);

    /* ---- a full disk (e) ---- */
#define FULL reset(); ask(OLD); K.limit = 600ull << 20; K.left = 500ull << 20; K.log[0] = all_said[0] = 0
    reset(); ask(OLD); K.limit = K.left = 600ull << 20;
    check(!strcmp(freeze_("8.1.4242"), "OK room") && !strstr(K.log, "freeze"), "lord-server says so and it isn't: %s", said);
    FULL; K.room_at = 5;
    check(!strcmp(freeze_("8.1.4242"), "OK room") && strstr(all_said, "LOG frozen") && K.looks == 5 && !map[0].frozen && !K.mark && !K.hold, "until there is room: %s", all_said);
    check(strstr(K.log, "signals") < strstr(K.log, "freeze"), "a signal in the middle doesn't end it: %s", K.log);
    FULL; K.asked_at = 3;
    check(!strcmp(freeze_("8.1.4242"), "OK asked") && !map[0].frozen && !K.mark, "asked: %s", said);
    FULL; K.orphan_at = 3;
    check(!strcmp(freeze_("8.1.4242"), "OK asked") && !map[0].frozen && K.looks == 3, "who asked died");
    FULL; K.stuck_from = 2;
    check(!strcmp(freeze_("8.1.4242"), "OK stuck") && !map[0].frozen && K.looks <= 8, "the desktop itself was waiting for it: %d looks", K.looks);
    FULL; check(!strcmp(freeze_("8.1.4243"), "ERR safe.missing"), "another one: %s", said);
    FULL; snprintf(map[0].uuid, 128, "LORDSAFE-1001-8.1.4242");
    check(!strcmp(freeze_("8.1.4242"), "ERR safe.missing") && !map[0].frozen && !strcmp(thaw_("8.1.4242"), "ERR safe.missing") && !strstr(K.log, "thaw"), "another person's");
    FULL; check(!strcmp(freeze_("/media/ana/Papers"), "ERR safe.numbers") && !strcmp(thaw_("*"), "ERR safe.numbers"), "%s", said);
    FULL; K.keeper = 1; check(!strcmp(freeze_("8.1.4242"), "ERR safe.in-use") && !map[0].frozen, "never two: %s", said);
    for (int i = 1; i <= 2; i++) { FULL; K.fail_at = K.calls + i; check(!strcmp(freeze_("8.1.4242"), "ERR safe.failed") && !map[0].frozen && !K.mark && !K.hold, "%d: %s", i, said); }
    FULL; map[0].frozen = 1;                                    /* fsfreeze, by hand, as root */
    check(!strcmp(freeze_("8.1.4242"), "ERR safe.failed") && map[0].frozen && !K.mark, "not ours: not thawed either");
    /* its keeper is killed: the mark says so, and whoever comes thaws */
#define KILLED FULL; safe_test_step = killer; kill_at = 30; if (!setjmp(dead)) { freeze_("8.1.4242"); check(0, "30 was not reached"); } die(); kill_at = 0; safe_test_step = NULL; \
    check(map[0].frozen && K.mark == 1000, "left frozen"); K.log[0] = 0
    KILLED; check(!strcmp(thaw_("8.1.4242"), "OK thawed") && !map[0].frozen && !K.mark, "lord-server asks: %s", said);
    /* somebody else asks: nothing is touched, and above all not its mark, by which lord-sessiond finds it */
    KILLED; check(safe_thaw(1001, "bruno", &ID, 1) == -ENXIO && map[0].frozen && K.mark == 1000 && !K.hold, "another person: %d, mark %d", map[0].frozen, K.mark);
    KILLED; memset(&map[0], 0, sizeof map[0]); check(safe_thaw(1000, "ana", &ID, 0) == -ENXIO && !K.mark, "closed since: its own mark goes");
    KILLED; check(!safe_thaw(1000, "ana", &ID, 0) && !map[0].frozen && !K.mark, "lord-sessiond looks");
    KILLED; check(!strcmp(shut("8.1.4242"), "OK closed") && nothing_left(), "closing thaws first: %s: %s", said, K.log);
    KILLED; K.busy = 1; check(!strcmp(end_(SAFE_CERTAIN), "closed") && !keyed(&map[0]) && !map[0].frozen, "a sign-out too: %s", K.log);
    KILLED; K.asked_at = K.looks + 1; check(!strcmp(freeze_("8.1.4242"), "OK asked") && !map[0].frozen, "another keeper takes it: %s", said);
    /* with one that is alive: it is told to let go, whoever wants it closed; and lord-sessiond, which only looks for lost ones, leaves it */
    FULL; map[0].frozen = 1; K.mark = 1000; K.keeper = 1;
    check(safe_thaw(1000, "ana", &ID, 0) == -EBUSY && map[0].frozen, "its keeper is there");
    check(!strcmp(shut("8.1.4242"), "OK closed") && strstr(K.log, "keeper-thaws") && nothing_left(), "%s: %s", said, K.log);
    FULL; map[0].frozen = 1; K.mark = 1000; K.keeper = 2;
    check(!strcmp(shut("8.1.4242"), "ERR safe.failed") && map[0].mounted, "one that doesn't let go: nothing is unmounted while frozen: %s", said);
    /* in use and frozen: as little time as needed without it, and nothing is trimmed */
    KILLED; K.busy = 1; check(!strcmp(shut("8.1.4242"), "ERR safe.busy") && !K.trims && !map[0].frozen, "%s: %s", said, K.log);

    /* the person mounts something of theirs over the safe's folder, which is theirs to do: it is never taken for the safe */
    reset(); ask(OLD); map[0].cover = 2; K.log[0] = 0; covers_gone = 0;
    check(!strcmp(shut("8.1.4242"), "ERR safe.busy") && map[0].cover == 2 && !covers_gone && map[0].mounted && !K.trims, "⏏: it stays, and so does what is theirs: %s: %s", said, K.log);
    check(!strcmp(end_(SAFE_CERTAIN), "closed") && !keyed(&map[0]) && !map[0].mounted && !K.loop, "a sign-out: the key goes, whatever is on top: %s", K.log);
    FULL; map[0].cover = 1; check(!strcmp(freeze_("8.1.4242"), "ERR safe.failed") && !map[0].frozen && !K.mark, "nothing of theirs is frozen: %s", said);
    FULL; cover_at = 2; K.asked_at = 5; check(!strcmp(freeze_("8.1.4242"), "OK asked") && !map[0].frozen && !map[0].tops, "covered while it was frozen: thawed all the same, by what it was frozen with: %s", said);
    cover_at = 0;
    KILLED; map[0].cover = 1; K.busy = 1; check(!strcmp(end_(SAFE_CERTAIN), "closed") && !keyed(&map[0]), "covered, frozen and without a keeper: the key goes: %s", K.log);

    /* the limit measured in stage 0 */
    check(saferoom_limit("MemTotal:  1 kB\nDirty:   1024 kB\nWriteback:  2048 kB\nWritebackTmp: 9 kB\n") == (3ull << 20) + (512ull << 20), "Dirty + Writeback + 512 MB");
    check(saferoom_limit("") == 1ull << 30 && saferoom_limit("Dirty: 5 kB\n") == 1ull << 30, "without the numbers");

    /* the folder's name */
    static const char *const names[][2] = { { "/a/Papers.safe", "Papers" }, { "/a/P.SAFE", "P" }, { "/a/.safe", "_safe" }, { "/a/..safe", "_" },
        { "/a/x\ty.safe", "x_y" }, { "/a/plain", "plain" }, { "/a/a.safe.safe", "a.safe" }, { "/a/Año nuevo.safe", "Año nuevo" } };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        char arg[256], want[256];
        reset();
        snprintf(arg, sizeof arg, "old\n16777216\n" LEN "\n0\n8.1.4242\n%s", names[i][0]);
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
    int mine = safe_end_kernel.lock(1000), other, again;
    took = now_ms();
    other = safe_end_kernel.lock(1001);
    check(mine >= 0 && other >= 0 && now_ms() - took < 100, "another person's lock is another one");
    again = safe_end_kernel.lock(1000);
    took = now_ms() - took;
    check(again == -EBUSY && took < SAFE_LOCK_MS + 300, "the lock is waited for so long and no more: %d, %.0f ms", again, took);
    close(mine); close(other);
    again = safe_end_kernel.lock(1000);
    check(again >= 0, "free again");
    close(again);
    unlink(SAFE_LOCK_DIR "/safe-1000.lock"); unlink(SAFE_LOCK_DIR "/safe-1001.lock");

    /* the real lock of a keeper: asked it lets go, killed it leaves its mark, and the lock is free either way */
    for (int how = 0; how < 3; how++) {
        int p[2], fz = 0;
        char b;
        if (pipe2(p, O_CLOEXEC)) return 1;
        fflush(NULL);
        pid_t c = fork();
        if (!c) {
            signal(SIGTERM, how == 2 ? SIG_IGN : SIG_DFL);
            int h = safe_end_kernel.hold("lordos-safe-test", 0, NULL);
            safe_end_kernel.mark(h, 1000);
            if (write(p[1], "x", 1) < 0) _exit(1);
            pause();
            for (;;) pause();
        }
        if (read(p[0], &b, 1) != 1) return 1;
        check(safe_end_kernel.hold("lordos-safe-test", 0, NULL) == -EBUSY && !waitpid(c, NULL, WNOHANG), "%d: there is a keeper, and it isn't bothered", how);
        if (how == 1) { kill(c, SIGKILL); waitpid(c, NULL, 0); }
        int h = safe_end_kernel.hold("lordos-safe-test", 400, &fz);
        check(how == 2 ? h == -EBUSY : h >= 0 && fz, "%d: %d, frozen %d", how, h, fz);
        if (how != 1) { kill(c, SIGKILL); waitpid(c, NULL, 0); }
        if (h >= 0) safe_end_kernel.let_go(h, "lordos-safe-test", 1);
        close(p[0]); close(p[1]);
        check(how == 2 || access(SAFE_LOCK_DIR "/safe-room-lordos-safe-test", F_OK), "%d: and its file goes", how);
    }
    unlink(SAFE_LOCK_DIR "/safe-room-lordos-safe-test");

    /* one that is to be closed, and a new keeper took the place of the one that let go: that one is asked too */
    {
        int p[2], fz = 0;
        char b;
        if (pipe2(p, O_CLOEXEC)) return 1;
        fflush(NULL);
        pid_t c[2];
        for (int i = 0; i < 2; i++) if (!(c[i] = fork())) {
            signal(SIGTERM, SIG_DFL);
            int h;
            while ((h = safe_end_kernel.hold("lordos-safe-test", 0, NULL)) < 0) usleep(200);
            if (write(p[1], "x", 1) < 0) _exit(1);
            for (;;) pause();
        }
        if (read(p[0], &b, 1) != 1) return 1;
        int h = safe_end_kernel.hold("lordos-safe-test", 3000, &fz);
        check(h >= 0, "the second keeper lets go as well: %d", h);
        if (h >= 0) safe_end_kernel.let_go(h, "lordos-safe-test", 1);
        for (int i = 0; i < 2; i++) { kill(c[i], SIGKILL); waitpid(c[i], NULL, 0); }
        close(p[0]); close(p[1]);
        unlink(SAFE_LOCK_DIR "/safe-room-lordos-safe-test");
    }

    /* a safe that is damaged: a check that can't lose anything, once; and when that can't repair it, it isn't opened, and not one byte of it is ever changed again */
    if (!access("/usr/sbin/mkfs.ext4", X_OK) && !access("/usr/sbin/debugfs", X_OK) && !access("/usr/sbin/e2fsck", X_OK)) {
        char img[] = "/var/tmp/lordos-damaged-XXXXXX", cmd[1200];
        int fd = mkstemp(img);
#define RUN(...) (snprintf(cmd, sizeof cmd, __VA_ARGS__), system(cmd))
#define SUM(out) do { FILE *p_ = popen((snprintf(cmd, sizeof cmd, "sha256sum < %s", img), cmd), "r"); if (!p_ || !fgets(out, sizeof out, p_)) out[0] = 0; if (p_) pclose(p_); } while (0)
        char was[100], now[100];
        uint64_t n = 0, fr = 0;
        check(fd >= 0 && !ftruncate(fd, 200 << 20) && !RUN("/usr/sbin/mkfs.ext4 -q -F -b 4096 -d ../sdk %s", img), "made, with files in it");
        check(!safe_super(fd, &n, &fr) && n == 200u << 20 && fr && fr < n && !safe_given_up(fd), "%llu, %llu free", (unsigned long long)n, (unsigned long long)fr);
        reset(); K.img = img;
        check(!strcmp(ask(OLD), "OK /media/ana/Papers") && K.checks == 1, "a good one: %s", said);
        /* its top folder is gone: what e2fsck -p stops at, and -y "repairs" by leaving every file without its name */
        check(!RUN("/usr/sbin/debugfs -w -R 'clri <2>' %s >/dev/null 2>&1", img), "damaged");
        reset(); K.img = img;
        check(!strcmp(ask(OLD), "ERR safe.check") && K.checks == 1 && nothing_left(), "it isn't opened: %s, %d checks", said, K.checks);
        check(safe_given_up(fd) == 1, "e2fsck says so in it");
        SUM(was);
        for (int i = 0; i < 3; i++) {
            reset(); K.img = img; usleep(400000);
            check(!strcmp(ask(OLD), "ERR safe.check") && !K.checks && nothing_left(), "again: %s, %d checks", said, K.checks);
            SUM(now);
            check(was[0] && !strcmp(was, now), "byte for byte the same: %s %s", was, now);
        }
        /* one of the kernel's own, counted, is for e2fsck -p to look at, as always */
        uint8_t one_[4] = { 1, 0, 0, 0 };
        check(pwrite(fd, one_, 4, 1024 + 0x194) == 4 && safe_given_up(fd) == 2, "counted by the kernel");
        close(fd);
        /* a rescue of another: a folder's contents are gone and e2fsck -p gives up, and the rest can still be read */
        reset();
        check(!RUN("/usr/sbin/mkfs.ext4 -q -F -b 4096 -d ../sdk %s", img) && !RUN("/usr/sbin/debugfs -w -R 'set_inode_field <2> block[0] 9' %s >/dev/null 2>&1", img), "damaged in another way");
        K.img = img; check(!strcmp(ask(OLD), "ERR safe.check") && K.checks == 1, "%s", said);
        SUM(was);
        for (int i = 0; i < 3; i++) {
            reset(); K.img = img; K.given = 1;
            check(!strcmp(ask(RES("0")), "OK 3 12345 all") && K.checks == 1 && nothing_left(), "a rescue: %s", said);
            SUM(now);
            check(was[0] && !strcmp(was, now), "not one byte: %s %s", was, now);
        }
        unlink(img);
    } else puts("safe-admin-test: skipped: a damaged one needs mkfs.ext4, debugfs and e2fsck");

#define A_FORK 1                       /* (admin.c's own) */
#define A_ANYONE 2
    /* JavaScript can ask for none of root's actions of a safe, whichever there are (lord.admin.request, adminjs.h) */
    {
        static const struct { const char *name; void (*fn)(const AdminReq *, const char *, size_t); int flags; } acts[] = { SAFE_ADMIN_ACTIONS };
        const int n = (int)(sizeof acts / sizeof *acts);
        check(n >= 5, "%d", n);
        for (int i = 0; i < n; i++) check(!strncmp(acts[i].name, "safe-", 5) && acts[i].fn && admin_js_refused(acts[i].name), "%s: JavaScript could ask for it", acts[i].name);
        check(!admin_js_refused("safe") && !admin_js_refused("safer") && !admin_js_refused("disk-mount"), "and nothing else is refused by it");
    }

    /* the closed list of tools */
    check(safedm_devname("dm-0") && safedm_devname("dm-12") && !safedm_devname("dm-") && !safedm_devname("dm-01") && !safedm_devname("dm-1p1") &&
          !safedm_devname("sda1") && !safedm_devname("dm-../sda") && !safedm_devname("dm--1"), "dm-N");
    unsigned u; SafeId d;
    check(!safedm_parse("LORDSAFE-1000-8.1.4242", &u, &d, NULL) && u == 1000 && d.ino == 4242, "a safe's uuid");
    static const char *const baduuid[] = { "", "LORDSAFE-", "LORDSAFE-1000", "LORDSAFE-1000-8.1", "CRYPT-LUKS2-x", "LORDSAFE-01000-8.1.4242", "LORDSAFE-1000-8.1.4242x", "LORDSAFE-4294967296-8.1.4", "LORDSAFE-1000-8.1.4242+", "LORDSAFE-1000-8.1.4242+0", "LORDSAFE-1000-8.1.4242+10", "LORDSAFE-1000-8.1.4242+1+2", "LORDSAFE-1000-+1", "+1", "LORDSAFE-1000-8.1.4242~1" };
    for (size_t i = 0; i < sizeof baduuid / sizeof *baduuid; i++) check(safedm_parse(baduuid[i], &u, &d, NULL), "%s", baduuid[i]);

    printf("safe-admin-test: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
