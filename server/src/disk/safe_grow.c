/* safe_grow.c — a safe whose file is only as long as it needs (docs/ENCRYPTED-DISKS.md section 18; AGENTS.md "2026-12-24, Safes: a file
 * that is small and grows", G1 and G2).
 *
 *   safe-grow    <major.minor.inode>
 *                LOG frozen         little room is left inside: who writes in it waits until it has grown
 *                OK <bytes>         how much room its file system has below it now
 *                ERR safe.<word>
 *
 * Between the loop device and the cipher there is one more mapping, which holds no key and no data: `linear` over the file's part and `error` from
 * there up to the maximum. The cipher's table is as long as the maximum from the start, so growing needs no key: nobody has it any more.
 *
 * lord-server makes the file longer, as the person whose it is; root never writes in it, and is not told how much: it takes what the file has, never
 * past the maximum, which is the length of the cipher's table in the kernel, and never less than there was. Then, in this order, each one
 * useless but harmless without the next: the loop device's size, the mapping, the file system (EXT4_IOC_RESIZE_FS). Killed in between, or the power
 * goes, the safe is as it was, with a longer file; asked again, it goes on from there. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "safe_admin.h"
#include "safe_end.h"
#include "safemap.h"
#include "fstool.h"
#include "saferoom.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/dm-ioctl.h>
#include <linux/fs.h>
#include <linux/loop.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/vfs.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#ifndef EXT4_IOC_RESIZE_FS
#define EXT4_IOC_RESIZE_FS _IOW('f', 16, uint64_t)
#endif

static void no(const char *word) { admin_say("ERR", "safe.%s", word); }   /* i18n-ok */

/* ---- what is asked of the system ---- */

/* the one disk below a mapping, "loop3" or "dm-4", by its name in /sys */
static int below_of(const char *dev, char *out, size_t n) {
    char p[300];
    int k = 0;
    snprintf(p, sizeof p, "/sys/block/%.32s/slaves", dev);
    DIR *d = opendir(p);
    struct dirent *x;
    while (d && (x = readdir(d))) if (x->d_name[0] != '.') { k++; snprintf(out, n, "%.32s", x->d_name); }
    if (d) closedir(d);
    return k == 1 ? 0 : -ENODEV;
}
int safe_loop_of(unsigned minor_, char *loop, size_t n, unsigned *in) {
    char dev[40], u[160], p[96];
    unsigned ma, mi;
    if (in) *in = 0;
    snprintf(dev, sizeof dev, "dm-%u", minor_);
    int e = below_of(dev, loop, n);
    if (e || !strncmp(loop, "loop", 4)) return e;
    snprintf(p, sizeof p, "/sys/block/%.32s/dm/uuid", loop);
    if (!safedm_devname(loop) || safe_sysline(p, u, sizeof u) || strncmp(u, SAFEDM_IN_UUID, sizeof SAFEDM_IN_UUID - 1)) return -ENODEV;
    snprintf(p, sizeof p, "/sys/block/%.32s/dev", loop);
    if (safe_sysline(p, u, sizeof u) || sscanf(u, "%u:%u", &ma, &mi) != 2) return -ENODEV;
    if (in) *in = mi + 1;
    snprintf(dev, sizeof dev, "%.32s", loop);
    e = below_of(dev, loop, n);
    return !e && strncmp(loop, "loop", 4) ? -ENODEV : e;
}

static int g_loop(unsigned mi, const SafeId *id, uint64_t *off) {
    char loop[40], p[64];
    unsigned in;
    struct loop_info64 i;
    int e = safe_loop_of(mi, loop, sizeof loop, &in);
    if (e) return e;
    if (!in) return -EOPNOTSUPP;                                   /* one of a fixed size */
    snprintf(p, sizeof p, "/dev/%.32s", loop);
    int fd = open(p, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return -errno;
    /* the file by the numbers the kernel has for it, and up to its end */
    if (ioctl(fd, LOOP_GET_STATUS64, &i)) e = -errno;
    else if (major(i.lo_device) != id->maj || minor(i.lo_device) != id->min || i.lo_inode != id->ino || i.lo_sizelimit || i.lo_offset % SAFE_SECTOR_SIZE) e = -ESTALE;
    *off = i.lo_offset;
    if (e) { close(fd); return e; }
    return fd;
}
static int g_file(unsigned mi, const SafeId *id, uint64_t *size) {
    struct stat st;
    int fd = safe_room_sys->below(mi, id), e = fd < 0 ? fd : fstat(fd, &st) ? -errno : 0;
    if (fd >= 0) close(fd);
    if (!e) *size = st.st_size > 0 ? (uint64_t)st.st_size : 0;
    return e;
}
static int g_capacity(int loop) { return ioctl(loop, LOOP_SET_CAPACITY, 0) ? -errno : 0; }
static int g_loop_size(int loop, uint64_t *n) { return ioctl(loop, BLKGETSIZE64, n) ? -errno : 0; }
static int g_numbers(int loop, unsigned *ma, unsigned *mi) {
    struct stat st;
    if (fstat(loop, &st) || !S_ISBLK(st.st_mode)) return -ENODEV;
    *ma = major(st.st_rdev); *mi = minor(st.st_rdev);
    return 0;
}
/* how much of the inner mapping is the file's: its first target, `linear` */
static int g_inner(const char *name, uint64_t *sectors) {
    struct { struct dm_ioctl d; char x[1024]; } b;
    memset(&b, 0, sizeof b);
    int e = safe_dm_call(DM_TABLE_STATUS, name, NULL, DM_NOFLUSH_FLAG, &b, sizeof b);
    if (e) return e;
    if (!(b.d.flags & DM_ACTIVE_PRESENT_FLAG) || !b.d.target_count || b.d.data_start + sizeof(struct dm_target_spec) > sizeof b) return -ENODEV;
    const struct dm_target_spec *t = (const void *)((const char *)&b + b.d.data_start);
    if (strncmp(t->target_type, "linear", sizeof t->target_type)) return -ENODEV;
    *sectors = t->length;
    return 0;
}
int safe_load_inner(const char *name, uint64_t len, uint64_t max, unsigned lmaj, unsigned lmin, int ro) {
    struct { struct dm_ioctl d; struct dm_target_spec t; char p[64]; struct dm_target_spec e; char q[8]; } b;
    memset(&b, 0, sizeof b);
    if (!len || len > max) return -EINVAL;
    b.d.target_count = max > len ? 2 : 1;
    b.t.length = len;
    b.t.next = (uint32_t)(sizeof b.t + sizeof b.p);
    snprintf(b.t.target_type, sizeof b.t.target_type, "linear");
    snprintf(b.p, sizeof b.p, "%u:%u 0", lmaj, lmin);
    b.e.sector_start = len;
    b.e.length = max - len;
    b.e.next = (uint32_t)(sizeof b.e + sizeof b.q);
    snprintf(b.e.target_type, sizeof b.e.target_type, "error");
    return safe_dm_call(DM_TABLE_LOAD, name, NULL, ro ? DM_READONLY_FLAG : 0, &b, sizeof b);
}
/* The size in ext4's superblock (block count and block size, nothing else of it), against how much of the file there is. The mapping of a safe that grows
 * is as long as its maximum, so neither the kernel nor e2fsck would notice a copy that was cut short */
int safe_super(int dev, uint64_t *n, uint64_t *free_) {
    uint8_t b[4096] __attribute__((aligned(4096)));
#define LE32(o) ((uint32_t)b[1024 + (o)] | (uint32_t)b[1025 + (o)] << 8 | (uint32_t)b[1026 + (o)] << 16 | (uint32_t)b[1027 + (o)] << 24)
    if (pread(dev, b, sizeof b, 0) != (ssize_t)sizeof b) return -EIO;
    if (b[1024 + 0x38] != 0x53 || b[1024 + 0x39] != 0xef) return -ENOENT;
    uint32_t log = LE32(0x18);
    uint64_t blocks = LE32(4) | (LE32(0x60) & 0x80 ? (uint64_t)LE32(0x150) << 32 : 0);
    if (log > 6 || blocks > UINT64_MAX >> (10 + log)) return -EUCLEAN;
    if (n) *n = blocks << (10 + log);
    if (free_) *free_ = (LE32(0x0c) | (LE32(0x60) & 0x80 ? (uint64_t)LE32(0x158) << 32 : 0)) << (10 + log);
#undef LE32
    return 0;
}

/* resize2fs marks a file system as having errors before its first change and takes the mark off after its last one. The kernel, when it is the one that finds an error, counts it
 * too: with the mark and no count it was resize2fs, whose changes are all of the free end (cut_before saw to it) */
int safe_half_cut(int dev) {
    uint8_t b[4096] __attribute__((aligned(4096)));
    if (pread(dev, b, sizeof b, 0) != (ssize_t)sizeof b || b[1024 + 0x38] != 0x53 || b[1024 + 0x39] != 0xef) return 0;
    return (b[1024 + 0x3a] & 2) && !b[1024 + 0x194] && !b[1024 + 0x195] && !b[1024 + 0x196] && !b[1024 + 0x197];
}

static int g_resize(int top, uint64_t blocks) { return ioctl(top, EXT4_IOC_RESIZE_FS, &blocks) ? -errno : 0; }
static int g_inside(int top, uint64_t *avail, uint64_t *free_) {
    struct statvfs v;
    if (fstatvfs(top, &v)) return -errno;
    *avail = (uint64_t)v.f_bavail * v.f_frsize;
    *free_ = (uint64_t)v.f_bfree * v.f_frsize;
    return 0;
}
static int g_holes(unsigned mi, const SafeId *id) {
    struct statfs s;
    int fd = safe_room_sys->below(mi, id), r = fd >= 0 && !fstatfs(fd, &s) ? safedm_holes((unsigned long)s.f_type) : SAFE_HOLES;
    if (fd >= 0) close(fd);
    return r;
}
static int g_end(int top, uint64_t *n) { return safemap_end(top, n, NULL); }
/* ext4's list of groups, right after its superblock: of each group that stays, its two bitmaps and its table of files are before the cut; and each one that goes
 * has no file. Only numbers that are compared; a layout that isn't the one mkfs.ext4 gives a safe isn't cut */
static int g_beyond(int dev, uint64_t bytes) {
    uint8_t s[4096] __attribute__((aligned(4096))), d[4096] __attribute__((aligned(4096)));
#define U32(b, o) ((uint64_t)(b)[o] | (uint64_t)(b)[(o) + 1] << 8 | (uint64_t)(b)[(o) + 2] << 16 | (uint64_t)(b)[(o) + 3] << 24)
#define U16(b, o) ((uint64_t)(b)[o] | (uint64_t)(b)[(o) + 1] << 8)
    if (pread(dev, s, sizeof s, 0) != (ssize_t)sizeof s) return -EIO;
    const uint8_t *b = s + 1024;
    const uint64_t incompat = U32(b, 0x60), per = U32(b, 0x20), files = U32(b, 0x28), isize = U16(b, 0x58), dsize = incompat & 0x80 ? U16(b, 0xfe) : 32;
    const uint64_t blocks = U32(b, 4) | (incompat & 0x80 ? U32(b, 0x150) << 32 : 0), cut = bytes / 4096;
    if (U16(b, 0x38) != 0xef53 || U32(b, 0x18) != 2 || U32(b, 0x14) || per != 32768 || !files || files > 32768 || (isize != 256 && isize != 128) || (dsize != 64 && dsize != 32) ||
        (incompat & 0x10) || blocks / per > SAFE_GROW_MAX / 4096 / 32768) return -EUCLEAN;      /* (0x10: the list is in pieces, meta_bg) */
    const uint64_t groups = (blocks + per - 1) / per, table = (files * isize + 4095) / 4096;
    for (uint64_t g = 0; g < groups; g++) {
        const size_t at = (size_t)(g * dsize % 4096);
        if (!at && pread(dev, d, sizeof d, (off_t)(4096 + g * dsize)) != (ssize_t)sizeof d) return -EIO;
        const uint8_t *x = d + at;
        const uint64_t hi = dsize == 64, bb = U32(x, 0) | (hi ? U32(x, 0x20) << 32 : 0), ib = U32(x, 4) | (hi ? U32(x, 0x24) << 32 : 0), it = U32(x, 8) | (hi ? U32(x, 0x28) << 32 : 0);
        const uint64_t none = U16(x, 0x0e) | (hi ? U16(x, 0x2e) << 16 : 0);
        if (g * per < cut ? bb >= cut || ib >= cut || it >= cut || table > cut - it : !(U16(x, 0x12) & 1) && none != files) return 1;      /* 1: INODE_UNINIT */
    }
#undef U32
#undef U16
    return 0;
}
static int g_fs_free(int dev, uint64_t *n) { return safe_super(dev, NULL, n); }
/* the mapping's own, which goes down to the file */
static int g_sync(int dev) { return fsync(dev) ? -errno : 0; }

#ifndef SAFE_TEST
static
#endif
const SafeGrowSys safe_grow_kernel = { g_loop, g_file, g_capacity, g_loop_size, g_numbers, g_inner, safe_load_inner, g_resize, g_inside, g_holes, g_end, g_beyond, g_fs_free, g_sync };
const SafeGrowSys *safe_grow_sys = &safe_grow_kernel;

/* ---- the action ---- */

#define GROW_LOOK_MS 20
#define GROW_STILL_MS 1500
#define GROW_WAIT_MS 120000                 /* 512 MB on a slow FAT32 stick */
static int thaw(int top, int h) {
    int e = 0;
    for (int t = 0; (e = safe_end_sys->freeze(top, 0)) && t < 20; t++) safe_end_sys->nap(100);
    if (!e) safe_end_sys->mark(h, 0);
    return e;
}

void safe_act_grow(const AdminReq *r, const char *arg, size_t len) {
    const SafeGrowSys *g = safe_grow_sys;
    const SafeEndSys *s = safe_end_sys;
    static char dir[PATH_MAX * 2];
    char inner[96];
    SafeId id;
    SafeMap m;
    uint64_t off = 0, size = 0, have = 0, was = 0, to = 0;
    unsigned lmaj = 0, lmin = 0;
    uint64_t avail = 0, all = 0;
    int loop = -1, h = -1, top = -1, frozen = 0, e = 0, waits = 0, asked = 0, kind = SAFE_HOLES;
    const SafeRoomSys *k = safe_room_sys;
    const char *step = NULL;
    if (len > 80 || safedm_id(arg, &id)) { no("numbers"); return; }
    if (safe_live((unsigned)r->uid, &id, &m) || s->mounts(m.minor, r->user, dir, sizeof dir) <= 0) { no("missing"); return; }
    *strchr(dir, '\n') = 0;
    /* not while it is being closed, and not while it is frozen: the file system couldn't grow, and its keeper has this lock */
    if ((h = s->hold(m.name, 0, &frozen)) < 0 || frozen) { if (h >= 0) s->let_go(h, m.name, 0); no("in-use"); return; }
#define DO(what, call) do { if ((e = (call)) < 0) { step = what; goto out; } } while (0)
    DO("its folder", top = s->top(dir, m.minor));
    DO("its loop device", loop = g->loop(m.minor, &id, &off));
    DO("its file", g->file(m.minor, &id, &size));
    DO("its loop device", g->numbers(loop, &lmaj, &lmin));
    safedm_in_name(&id, m.gen, inner, sizeof inner);
    DO("its inner mapping", g->inner(inner, &was));
    DO("the loop device's size", g->loop_size(loop, &have));
    /* 0 little room is left inside: who writes waits until there is more (FIFREEZE, as in safe_room.c, with the same mark and the same lock). lord-server is
     * making the file longer at the same time, which on a stick without holes takes a while */
    if (have / 512 < m.sectors && !g->inside(top, &avail, &all) && avail < saferoom_grow_low(kind = g->holes(m.minor, &id))) {
        k->signals();
        s->mark(h, r->uid);
        if ((e = s->freeze(top, 1))) { s->mark(h, 0); step = "freezing it"; goto out; }        /* (its keeper, if there was one, had this lock) */
        waits = 1;
        SAFE_STEP(44);
        admin_say("LOG", "frozen");                              /* i18n-ok */
        /* until there is a good deal more, or as much as there can be, or it hasn't got longer for a while: whoever makes it longer has ended */
        const uint64_t enough = have + saferoom_grow_step(kind) < m.sectors * 512 ? have + saferoom_grow_step(kind) : m.sectors * 512;
        uint64_t last = size;
        for (int t = 0, still = 0, stuck = 0; size < off + enough && (size <= off + have || still < GROW_STILL_MS); t += GROW_LOOK_MS) {
            if (t >= GROW_WAIT_MS || k->wait(GROW_LOOK_MS) || k->orphan() || (stuck = k->stuck() ? stuck + 1 : 0) * GROW_LOOK_MS >= 1000) { asked = 1; break; }
            if ((e = g->file(m.minor, &id, &size))) { step = "its file"; goto out; }
            still = size == last ? still + GROW_LOOK_MS : 0;
            last = size;
        }
    }
    /* 1 only ever longer: a file that somebody made shorter is not followed */
    if (size > off && size - off > have) {
        DO("the loop device's new size", g->capacity(loop));
        DO("the loop device's size", g->loop_size(loop, &have));
    }
    SAFE_STEP(40);
    to = have / SAFE_SECTOR_SIZE * (SAFE_SECTOR_SIZE / 512);
    if (to > m.sectors) to = m.sectors;                          /* the maximum: the cipher's table */
    /* 2 */
    if (to > was) {
        DO("the longer mapping", g->load_inner(inner, to, m.sectors, lmaj, lmin, 0));
        SAFE_STEP(41);
        DO("the longer mapping's swap", s->dm_resume(inner, 1));
        SAFE_STEP(42);
    } else to = was;
    if (waits && (e = thaw(top, h))) { step = "thawing it"; waits = 2; goto out; }
    waits = 0;
    if (asked && to == was) { e = -EAGAIN; step = "waiting for a longer file"; goto out; }
    /* 3 also when nothing was longer: an earlier one may have been cut here. The same size is no change for the kernel */
    DO("the file system", g->resize(top, to / (SAFE_SECTOR_SIZE / 512)));
    SAFE_STEP(43);
out:
#undef DO
    if (waits == 1 && thaw(top, h)) safe_failed("thawing it", -EIO);    /* the mark stays: whoever looks next goes on trying (safe_thaw) */
    if (top >= 0) s->close(top);                                 /* before the lock: who waits for it unmounts next */
    if (loop >= 0) s->close(loop);
    s->let_go(h, m.name, 0);
    if (step) { safe_failed(step, e); no(e == -EOPNOTSUPP ? "fixed" : e == -EBUSY ? "in-use" : "failed"); }
    else admin_say("OK", "%llu", (unsigned long long)to * 512);  /* i18n-ok */
}

/* ---- the cut at closing (safe_end.c safe_end_to; SAFE_CUT_ON) ---- */

/* The number comes from lord-server, so it is anybody's. It is taken only if nothing that the file system uses is past it, by the kernel's own word while it is mounted and by its own list of groups after; if it isn't more
 * than the file has; and if what it gives back is worth it. After the unmount the free space has to be what it was here: if something was
 * written in between, it isn't cut this time. Nothing that is in use is ever moved */
static uint64_t free_before;
static int cut_before(const SafeMap *m, int top, uint64_t cut) {
    const SafeGrowSys *g = safe_grow_sys;
    char inner[96];
    uint64_t have = 0, end = 0, avail, fs = 0;
    int dev, e;
    if (!SAFE_CUT_ON) return -1;
    safedm_in_name(&m->id, m->gen, inner, sizeof inner);
    if (cut % SAFE_SECTOR_SIZE || cut < (1u << 20) || g->inner(inner, &have) || cut > have * 512) return -1;
    if ((e = g->inside(top, &avail, &free_before)) || (e = g->end(top, &end))) { safe_failed("asking where it ends", e); return -1; }
    if (end > cut) return -1;
    /* a disk without a journal of its own (exFAT, FAT32) can be left without the file at all when it is made shorter and the power goes (tests/safe_replay.py): never there */
    if (g->holes(m->minor, &m->id) != SAFE_HOLES) return -1;
    if ((dev = safe_sys->dm_open(m->minor, 0)) < 0) return -1;
    if (safe_sys->fs_bytes(dev, &fs) || fs < cut + SAFE_CUT_LEAST) { safe_end_sys->close(dev); return -1; }
    return dev;
}
static int cut_after(const SafeMap *m, int dev, uint64_t cut) {
    uint64_t now = 0, fs = 0;
    char dm[24], blocks[24];
    int e;
    SAFE_STEP(50);
    if (safe_grow_sys->fs_free(dev, &now) || now != free_before) return 0;
    if ((e = safe_grow_sys->beyond(dev, cut))) { if (e < 0) safe_failed("looking past the cut", e); return 0; }
    snprintf(dm, sizeof dm, "dm-%u", m->minor);
    snprintf(blocks, sizeof blocks, "%llu", (unsigned long long)(cut / 4096));
    const char *const ck[] = { "-p", "-f", FSTOOL_FD_PATH, NULL }, *const rs[] = { FSTOOL_FD_PATH, blocks, NULL };
    e = safe_sys->tool("/usr/sbin/e2fsck", ck, dm);
    if (e != 0 && e != 1) { fprintf(stderr, "safe: e2fsck before the cut: %d\n", e); return 0; }
    SAFE_STEP(51);
    if ((e = safe_sys->tool("/usr/sbin/resize2fs", rs, dm))) { fprintf(stderr, "safe: resize2fs: %d\n", e); return 0; }
    SAFE_STEP(52);
    /* said only when it is so, and when it is on the disk: the file is made shorter next */
    if (safe_sys->fs_bytes(dev, &fs) || fs > cut || (e = safe_grow_sys->sync(dev))) { fprintf(stderr, "safe: it wasn't cut\n"); return 0; }
    SAFE_STEP(53);
    return 1;
}
const SafeCut safe_grow_cut = { cut_before, cut_after };
