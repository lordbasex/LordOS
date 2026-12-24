/* safe_grow.c — a safe whose file is only as long as it needs (docs/ENCRYPTED-DISKS.md section 18; AGENTS.md "2026-12-24, Safes: a file
 * that is small and grows", G1 and G2).
 *
 *   safe-grow    <major.minor.inode>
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
int safe_load_inner(const char *name, uint64_t len, uint64_t max, unsigned lmaj, unsigned lmin) {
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
    return safe_dm_call(DM_TABLE_LOAD, name, NULL, 0, &b, sizeof b);
}
static int g_resize(int top, uint64_t blocks) { return ioctl(top, EXT4_IOC_RESIZE_FS, &blocks) ? -errno : 0; }

#ifndef SAFE_TEST
static
#endif
const SafeGrowSys safe_grow_kernel = { g_loop, g_file, g_capacity, g_loop_size, g_numbers, g_inner, safe_load_inner, g_resize };
const SafeGrowSys *safe_grow_sys = &safe_grow_kernel;

/* ---- the action ---- */

void safe_act_grow(const AdminReq *r, const char *arg, size_t len) {
    const SafeGrowSys *g = safe_grow_sys;
    const SafeEndSys *s = safe_end_sys;
    static char dir[PATH_MAX * 2];
    char inner[96];
    SafeId id;
    SafeMap m;
    uint64_t off = 0, size = 0, have = 0, was = 0, to = 0;
    unsigned lmaj = 0, lmin = 0;
    int loop = -1, h = -1, top = -1, frozen = 0, e = 0;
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
        DO("the longer mapping", g->load_inner(inner, to, m.sectors, lmaj, lmin));
        SAFE_STEP(41);
        DO("the longer mapping's swap", s->dm_resume(inner, 1));
        SAFE_STEP(42);
    } else to = was;
    /* 3 also when nothing was longer: an earlier one may have been cut here. The same size is no change for the kernel */
    DO("the file system", g->resize(top, to / (SAFE_SECTOR_SIZE / 512)));
    SAFE_STEP(43);
out:
#undef DO
    if (top >= 0) s->close(top);                                 /* before the lock: who waits for it unmounts next */
    if (loop >= 0) s->close(loop);
    s->let_go(h, m.name, 0);
    if (step) { safe_failed(step, e); no(e == -EOPNOTSUPP ? "fixed" : e == -EBUSY ? "in-use" : "failed"); }
    else admin_say("OK", "%llu", (unsigned long long)to * 512);  /* i18n-ok */
}
