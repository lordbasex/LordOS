/* resize_admin.c — the disk-resize-probe and disk-resize actions of the privileged helper (Disks, phase 1).
 *
 *   disk-resize-probe <part>                      read-only: what can be done, as one JSON object (OK)
 *   disk-resize <part>\n<bytes>\n<tag>[\n<mode>]  mode apply (default) or dry
 *
 * The admin JSON API is in docs/SYSTEM.md, "Disks: resize". Rules, all on the root side:
 *   - a partition only, never the system disk or the live medium, an administrator for an internal disk
 *     (disk_admin_partition: the target() check of every disk-* action);
 *   - free by disk_part_use() and by an O_EXCL probe; a GPT data entry, never a reserved one; GPT only (phase 1);
 *   - the table read by hand (both copies, fp_snapshot) and believed only when the copies agree and the kernel sees
 *     the partition exactly where the entry says; the tag the app sends back is that table's (disk GUID + entries
 *     CRC): any change since the probe is refused;
 *   - BitLocker (any form) is always refused; an NTFS that is hibernated, closed with Fast Startup, dirty, or that
 *     couldn't be checked is refused. Those facts come from fixed-offset signatures (winprobe) and from the kernel's
 *     ntfs3 through the #122 read-only probe mount; root never parses NTFS;
 *   - the file-system tools that parse a volume (ntfsresize, resize2fs, e2fsck) run contained (fstool.c); btrfs is
 *     resized by the kernel (BTRFS_IOC_RESIZE) and xfs grown by the kernel (XFS_IOC_FSGROWFSDATA), both on a root-only
 *     probe mount; no program runs as root on the volume or the table, root only makes system calls;
 *   - an administrator on every disk, removable ones too;
 *   - shrink: the file system first, then the table; grow: the table first, then the file system;
 *   - before any write the table is saved from the bytes just read (sgdisk's backup format, sent to the app); the entry is
 *     changed by our own editor (resize.c: one entry's end LBA, both copies, both CRCs), proven byte for byte or
 *     written back; the kernel learns the new size through BLKPG_RESIZE_PARTITION;
 *   - on battery below 50 % nothing is written. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "disk.h"
#include "fstool.h"
#include "resize.h"
#include "../install/winprobe.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <signal.h>
#include <linux/blkpg.h>
#include <linux/btrfs.h>
#include <linux/fs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* xfs: the kernel's own grow (XFS_IOC_FSGROWFSDATA), as declared in xfsprogs' xfs_fs.h (not a build dependency) */
struct rz_xfs_geom_v1 {
    uint32_t blocksize, rtextsize, agblocks, agcount, logblocks, sectsize, inodesize, imaxpct;
    uint64_t datablocks, rtblocks, rtextents, logstart;
    unsigned char uuid[16];
    uint32_t sunit, swidth;
    int32_t version;
    uint32_t flags, logsectsize, rtsectsize, dirblocksize;
};
struct rz_xfs_growfs_data { uint64_t newblocks; uint32_t imaxpct; };
#define RZ_XFS_IOC_FSGEOMETRY_V1 _IOR('X', 100, struct rz_xfs_geom_v1)
#define RZ_XFS_IOC_FSGROWFSDATA  _IOW('X', 110, struct rz_xfs_growfs_data)
/* btrfs: what the kernel needs besides the data already allocated on the device (a chunk of each kind and slack);
 * BTRFS_IOC_RESIZE itself refuses (ENOSPC) a shrink it can't do */
#define RZ_BTRFS_SLACK (256ull << 20)
#define NTFSRESIZE "/usr/sbin/ntfsresize"
#define RESIZE2FS  "/usr/sbin/resize2fs"
#define E2FSCK     "/usr/sbin/e2fsck"
#define RUNDIR     "/run/lordos/disk-resize"
#define TEXT_MAX   65536

#ifdef RZ_TEST
/* tests only (build/disk-cli -DRZ_TEST, never lord-server): a fake /sys/class/power_supply under this root, and
 * where to stop dead as a power cut would: 1 after the backup copy of the table was written, 2 in the middle of the
 * file system tool (SIGKILL to it and to us). */
const char *rz_test_power_root = "";
int rz_test_die;
#endif

typedef struct {
    DiskTarget t;
    unsigned num;
    char fs[32];
    int kind;
    FpSnap snap;
    RzFacts f;
    RzLimits l;
    const char *why;                    /* refusal code, or NULL */
    char why_param[2][96];              /* key, value for it */
    char tag[64];
    const char *prog;
    int battery, pct;
    int btrfs_devid;
    uint64_t used;
} Probe;

static Probe P, Q;                      /* large (two tables): not on the stack */

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | (uint64_t)rd32(p + 4) << 32; }

static int sys_ull(const char *part, const char *leaf, unsigned long long *v) {
    char p[160];
    snprintf(p, sizeof p, "/sys/class/block/%s/%s", part, leaf);
    return fp_sys_ull(p, v);
}

/* The type GUID as udev writes it (lowercase, dashes), from its bytes on disk. */
static void guid_text(const uint8_t *g, char *out, size_t n) {
    snprintf(out, n, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             g[3], g[2], g[1], g[0], g[5], g[4], g[7], g[6], g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15]);
}

static int read_dev(const char *dev, void *buf, size_t n, uint64_t off) {
    int fd = open(dev, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    size_t got = 0;
    while (got < n) {
        ssize_t r = pread(fd, (char *)buf + got, n - got, (off_t)(off + got));
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        got += (size_t)r;
    }
    close(fd);
    return got == n ? 0 : -1;
}

/* ---- the root-only probe mount (#122) ---- */

static int probe_mount(const char *dev, const char *type, int rw, char *dir, size_t n) {
    mkdir("/run/lordos", 0755);
    char d[] = "/run/lordos/disk-probe-XXXXXX";
    if (!mkdtemp(d)) return -1;
    if (mount(dev, d, type, (rw ? 0 : MS_RDONLY) | MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL)) { int e = errno; rmdir(d); errno = e; return -1; }
    snprintf(dir, n, "%s", d);
    return 0;
}

static void probe_umount(const char *dir) {
    if (umount2(dir, UMOUNT_NOFOLLOW)) umount2(dir, MNT_DETACH | UMOUNT_NOFOLLOW);
    rmdir(dir);
}

/* NTFS through the kernel only: hiberfil.sys's first bytes and ntfs3's dirty line (as winprobe does). */
static void ntfs_facts(const Probe *p, int *hib, int *dirty) {
    *hib = *dirty = -1;
    char dir[64];
    if (probe_mount(p->t.dev, "ntfs3", 0, dir, sizeof dir)) return;
    int dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (dfd >= 0) {
        *hib = disk_ntfs_hibernated(dfd);
        close(dfd);
        char vp[128], vt[1024] = "";
        snprintf(vp, sizeof vp, "/proc/fs/ntfs3/%s/volinfo", p->t.name);
        FILE *f = fopen(vp, "re");
        size_t k = f ? fread(vt, 1, sizeof vt - 1, f) : 0;
        if (f) fclose(f);
        vt[k] = 0;
        *dirty = k ? winprobe_volinfo_dirty(vt) : -1;
    }
    probe_umount(dir);
}

/* btrfs: the kernel's own answers on a mounted file system: how many devices, and this one's id and size. */
static int btrfs_dev(int dfd, int *devices, int *devid, uint64_t *bytes, uint64_t *used) {
    struct btrfs_ioctl_fs_info_args fi;
    memset(&fi, 0, sizeof fi);
    if (ioctl(dfd, BTRFS_IOC_FS_INFO, &fi)) return -1;
    *devices = (int)fi.num_devices;
    for (uint64_t id = 1; id <= fi.max_id && id < 4096; id++) {
        struct btrfs_ioctl_dev_info_args di;
        memset(&di, 0, sizeof di);
        di.devid = id;
        if (!ioctl(dfd, BTRFS_IOC_DEV_INFO, &di)) { *devid = (int)id; *bytes = di.total_bytes; if (used) *used = di.bytes_used; return 0; }
    }
    return -1;
}

static void btrfs_facts(Probe *p) {
    char dir[64];
    if (probe_mount(p->t.dev, "btrfs", 0, dir, sizeof dir)) { p->f.btrfs_devices = 0; return; }
    int dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    uint64_t bytes = 0, used = 0;
    int devices = 0, devid = 0;
    /* the kernel's numbers only: the chunks allocated on this device, plus slack; no program parses the volume */
    if (dfd >= 0 && !btrfs_dev(dfd, &devices, &devid, &bytes, &used)) {
        p->f.btrfs_devices = devices;
        p->btrfs_devid = devid;
        if (devices == 1 && used) p->f.tool_min = used + RZ_BTRFS_SLACK;
        p->used = used;
    }
    if (dfd >= 0) close(dfd);
    probe_umount(dir);
}

/* Everything known about the partition, read again from the disk each time. -1 after admin_err (the partition can't
 * even be looked at); 0 otherwise, with p->why set when it can't be resized. */
static int probe(const AdminReq *r, const char *name, Probe *p) {
    memset(p, 0, sizeof *p);
    if (disk_admin_partition(r, name, &p->t)) return -1;
    unsigned long long num = 0, start = 0;
    if (sys_ull(p->t.name, "partition", &num) || sys_ull(p->t.name, "start", &start) || !num || num > FSP_MAX_PARTS) {
        admin_err("disk.notPartition", "name", p->t.name, NULL);
        return -1;
    }
    p->num = (unsigned)num;
    p->f.start = start * 512;
    p->f.size = p->t.size;
    disk_udev_prop(p->t.name, "ID_FS_TYPE", p->fs, sizeof p->fs);
    for (char *c = p->fs; *c; c++) if (!isalnum((unsigned char)*c) && *c != '_') *c = '_';
    p->f.fs = p->fs;
    p->kind = rz_fs_kind(p->fs);
    p->f.ext_fsck = 0;                  /* e2fsck -f -p runs at apply time, never in a read-only probe */
    p->used = 0;

    /* the table, by hand */
    if (fp_snapshot(p->t.disk, &p->snap)) p->f.table = FSP_MBR_NONE;
    else p->f.table = (int)fsp_mbr_kind(p->snap.mbr);
    unsigned idx = p->num - 1;
    if (p->snap.ok && idx < p->snap.g1.count) {
        const uint8_t *e = p->snap.ent1 + (size_t)idx * FSP_ENTRY_SIZE;
        uint64_t s = rd64(e + 32), en = rd64(e + 40), lsec = p->snap.lsec;
        uint64_t limit = rz_gpt_limit(&p->snap, idx);
        /* believed only when the kernel sees exactly that entry */
        if (limit && s * lsec == p->f.start && (en - s + 1) * lsec == p->f.size) {
            p->f.table_ok = 1;
            p->f.limit = (limit + 1) * lsec;
            char type[40], flags[24];
            guid_text(e, type, sizeof type);
            snprintf(flags, sizeof flags, "0x%" PRIx64, rd64(e + 48));
            p->f.reserved = disk_part_type_reserved("gpt", type, flags);
        }
        rz_tag(&p->snap.g1, p->tag, sizeof p->tag);
    }

    p->f.use = disk_part_use("", p->t.name, 0);
    int fd = open(p->t.dev, O_RDONLY | O_EXCL | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0 && errno == EBUSY) p->f.busy = 1;
    if (fd >= 0) close(fd);

    /* BitLocker on any file system: fixed-offset signatures and blkid, no mount */
    static WpDisk wd;
    if (!winprobe_disk(p->t.disk, 0, &wd)) {
        const WpPart *wp = winprobe_find(&wd, p->t.name);
        if (wp && wp->bitlocker) p->f.bitlocker = 1;
    }
    rz_power_read(
#ifdef RZ_TEST
        rz_test_power_root,
#else
        "",
#endif
        &p->battery, &p->pct);

    /* the file system's own facts, only for a partition nothing holds */
    int free_now = p->f.use == DISK_USE_FREE && !p->f.busy && !p->f.bitlocker && p->f.table_ok && !p->f.reserved;
    static char out[TEXT_MAX];
    switch (p->kind) {
    case RZ_FS_NTFS:
        p->prog = NTFSRESIZE;
        p->f.ntfs_hib = p->f.ntfs_dirty = -1;
        if (access(NTFSRESIZE, X_OK)) { p->f.tool_missing = 1; break; }
        if (!free_now) break;
        ntfs_facts(p, &p->f.ntfs_hib, &p->f.ntfs_dirty);
        if (p->f.ntfs_hib || p->f.ntfs_dirty) break;
        { const char *const a[] = { "--info", "--no-progress-bar", FSTOOL_FD_PATH, NULL };
          int rc = fstool_run(NTFSRESIZE, a, p->t.name, NULL, out, sizeof out, 1);
          if (rc == FSTOOL_SANDBOX_FAILED) { p->why = "disk.resize.sandboxFailed"; return 0; }
          if (!rc) p->f.tool_min = rz_ntfs_min(out); }
        break;
    case RZ_FS_EXT:
        p->prog = RESIZE2FS;
        if (access(RESIZE2FS, X_OK) || access(E2FSCK, X_OK)) { p->f.tool_missing = 1; if (access(RESIZE2FS, X_OK)) p->prog = E2FSCK; break; }
        if (!free_now) break;
        { uint8_t sb[1024];
          RzExt x;
          if (read_dev(p->t.dev, sb, sizeof sb, 1024) || rz_ext_super(sb, sizeof sb, &x)) break;
          p->used = (x.blocks - x.free_blocks) * x.block;
          const char *const a[] = { "-P", FSTOOL_FD_PATH, NULL };
          int rc = fstool_run(RESIZE2FS, a, p->t.name, NULL, out, sizeof out, 1);
          if (rc == FSTOOL_SANDBOX_FAILED) { p->why = "disk.resize.sandboxFailed"; return 0; }
          uint64_t blocks = rc ? 0 : rz_ext_min_blocks(out);
          if (blocks && blocks < UINT64_MAX / x.block) p->f.tool_min = blocks * x.block; }
        break;
    case RZ_FS_BTRFS:
        p->prog = "";
        if (free_now) btrfs_facts(p);
        break;
    case RZ_FS_XFS:
        p->prog = "";
        break;
    default:
        p->prog = "";
        break;
    }
    if (!p->why) p->why = rz_decide(&p->f, &p->l);
    else { RzFacts none = p->f; none.bitlocker = 1; rz_decide(&none, &p->l); }
    if (p->why && !strcmp(p->why, "disk.resize.fsUnsupported")) { snprintf(p->why_param[0], 96, "fs"); snprintf(p->why_param[1], 96, "%s", p->fs); }
    if (p->why && !strcmp(p->why, "disk.missingTool")) { snprintf(p->why_param[0], 96, "program"); snprintf(p->why_param[1], 96, "%s", p->prog); }
    if (p->why && !strcmp(p->why, "disk.resize.minUnknown")) { snprintf(p->why_param[0], 96, "program"); snprintf(p->why_param[1], 96, "%s", p->prog[0] ? p->prog : "BTRFS_IOC_DEV_INFO"); }   /* i18n-ok */
    /* the catalogs name the other system through {win}, like the installer's warnings */
    if (p->why && (!strcmp(p->why, "disk.resize.bitlocker") || !strcmp(p->why, "disk.resize.hibernated") || !strcmp(p->why, "disk.resize.ntfsDirty") ||
                   !strcmp(p->why, "disk.resize.ntfsUnchecked"))) { snprintf(p->why_param[0], 96, "win"); snprintf(p->why_param[1], 96, "Windows"); }   /* i18n-ok */
    if (p->why && (!strcmp(p->why, "disk.alreadyMounted") || !strcmp(p->why, "disk.partInUse"))) { snprintf(p->why_param[0], 96, "name"); snprintf(p->why_param[1], 96, "%s", p->t.name); }
    return 0;
}

static void refuse_err(const Probe *p) {
    if (p->why_param[0][0]) admin_err(p->why, p->why_param[0], p->why_param[1], NULL);
    else admin_err(p->why, NULL);
}

void disk_act_resize_probe(const AdminReq *r, const char *arg, size_t len) {
    (void)len;
    if (probe(r, arg, &P)) return;
    const Probe *p = &P;
    static char j[8192];
    size_t o = 0;
#define J(...) do { o += (size_t)snprintf(j + o, o < sizeof j ? sizeof j - o : 0, __VA_ARGS__); } while (0)
    J("{\"part\":\"%s\",\"disk\":\"%s\",\"num\":%u,\"fs\":\"%s\",\"table\":\"%s\",\"lsec\":%u", p->t.name, p->t.disk, p->num, p->fs,
      fsp_mbr_name((FspMbr)p->f.table), p->snap.lsec);
    J(",\"start\":%" PRIu64 ",\"size\":%" PRIu64 ",\"min\":%" PRIu64 ",\"max\":%" PRIu64 ",\"align\":%llu", p->f.start, p->f.size, p->l.min,
      p->l.max, (unsigned long long)RZ_ALIGN);
    J(",\"used\":%lld,\"canShrink\":%s,\"canGrow\":%s,\"tag\":\"%s\"", p->used ? (long long)p->used : -1LL,
      !p->why && p->l.can_shrink ? "true" : "false", !p->why && p->l.can_grow ? "true" : "false", p->tag);
    J(",\"refuse\":\"%s\",\"refuseParams\":{", p->why ? p->why : "");
    if (p->why && p->why_param[0][0]) J("\"%s\":\"%s\"", p->why_param[0], p->why_param[1]);
    J("},\"warn\":[");
    int first = 1;
#define W(code) do { J("%s\"%s\"", first ? "" : ",", code); first = 0; } while (0)
    if (!p->why) {
        if (p->kind == RZ_FS_NTFS) W("disk.resize.windowsChkdsk");
        if (p->kind == RZ_FS_XFS) W("disk.resize.xfsGrowOnly");
        if (p->l.can_shrink) W("disk.resize.backupFirst");
        if (p->battery) W(rz_power_check(p->battery, p->pct) ? "disk.resize.batteryLow" : "disk.resize.plugIn");
    }
#undef W
    J("],\"power\":{\"battery\":%s,\"pct\":%d},\"program\":\"%s\"}", p->battery ? "true" : "false", p->pct, p->prog ? p->prog : "");
#undef J
    if (o >= sizeof j) { admin_err("disk.resize.tableDamaged", NULL); return; }
    admin_say("OK", "%s", j);   /* i18n-ok: JSON for the app */
}

/* ---- writing the table ---- */

static int write_all(int fd, const void *b, size_t n, uint64_t off) {
    size_t done = 0;
    while (done < n) {
        ssize_t w = pwrite(fd, (const char *)b + done, n - done, (off_t)(off + done));
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        done += (size_t)w;
    }
    return 0;
}

/* The backup copy first, then the primary one: a cut in between leaves one sound copy of either table, and both
 * describe a partition at least as large as the file system on it. */
static int write_table(int fd, const FpSnap *s) {
    size_t bytes = (size_t)s->g1.count * FSP_ENTRY_SIZE;
    if (write_all(fd, s->ent2, bytes, s->g2.entries_lba * s->lsec) || write_all(fd, s->hdr2, s->lsec, (s->total - 1) * s->lsec) || fsync(fd)) return -1;
#ifdef RZ_TEST
    if (rz_test_die == 1) _exit(137);
#endif
    if (write_all(fd, s->ent1, bytes, s->g1.entries_lba * s->lsec) || write_all(fd, s->hdr1, s->lsec, s->lsec) || fsync(fd)) return -1;
    return 0;
}

/* The kernel's view of the partition: BLKPG_RESIZE_PARTITION works while other partitions of the disk are in use. */
static int kernel_resize(int fd, unsigned num, uint64_t start, uint64_t bytes) {
    struct blkpg_partition bp;
    memset(&bp, 0, sizeof bp);
    bp.start = (long long)start;
    bp.length = (long long)bytes;
    bp.pno = (int)num;
    struct blkpg_ioctl_arg a = { .op = BLKPG_RESIZE_PARTITION, .flags = 0, .datalen = sizeof bp, .data = &bp };
    return ioctl(fd, BLKPG, &a);
}

static int kernel_sees(const char *part, uint64_t start, uint64_t bytes) {
    unsigned long long s = 0, n = 0;
    for (int i = 0; i < 30; i++) {
        if (!sys_ull(part, "start", &s) && !sys_ull(part, "size", &n) && s * 512 == start && n * 512 == bytes) return 1;
        usleep(100000);
    }
    return 0;
}

static const char b64c[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static void b64(const uint8_t *in, size_t n, char *out) {
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = b64c[v >> 18 & 63];
        out[o++] = b64c[v >> 12 & 63];
        out[o++] = i + 1 < n ? b64c[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? b64c[v & 63] : '=';
    }
    out[o] = 0;
}

/* The table as fp_snapshot read and validated it, saved in sgdisk's backup format (rz_backup_file: so a person can
 * load it with sgdisk --load-backup) in a root-only folder, and sent to the app (LOG "backup <name> <base64>"). No
 * program runs. The path is left in place until the action ends well. */
static int save_backup(const Probe *p, char *path, size_t pn) {
    mkdir("/run/lordos", 0755);
    mkdir(RUNDIR, 0700);
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    char name[96];
    snprintf(name, sizeof name, "gpt-%s-%04d%02d%02d-%02d%02d%02d.backup", p->t.disk, tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
             tm.tm_hour, tm.tm_min, tm.tm_sec);
    snprintf(path, pn, RUNDIR "/%s", name);
    static uint8_t raw[RZ_BACKUP_MAX];
    static char enc[RZ_BACKUP_MAX * 4 / 3 + 8];
    size_t k = rz_backup_file(&p->snap, raw, sizeof raw);
    if (!k) return -1;
    unlink(path);
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    int bad = write_all(fd, raw, k, 0) || fsync(fd);
    close(fd);
    if (bad) { unlink(path); return -1; }
    admin_log("disk.resize.tableSaved", "path", path, NULL);
    if (k * 4 / 3 + 4 < ADMIN_LINE_MAX - 256) {
        b64(raw, k, enc);
        admin_say("LOG", "backup %s %s", name, enc);   /* i18n-ok: the saved table, for the app to keep */
    }
    return 0;
}

/* Puts the table back as it was in `before` with our own writer, and the kernel's size; proven byte for byte (two
 * tries). 0 restored. */
static int restore_table(int fd, const Probe *p, const FpSnap *before) {
    admin_log("disk.resize.restoringTable", NULL);
    static FpSnap now;
    int ok = 0;
    for (int i = 0; i < 2 && !ok; i++) ok = !write_table(fd, before) && !fp_snapshot(p->t.disk, &now) && fp_same_snapshot(before, &now);
    kernel_resize(fd, p->num, p->f.start, p->f.size);
    if (ok) admin_log("disk.resize.tableRestored", NULL);
    return ok ? 0 : -1;
}

/* What set_table writes and asks the kernel, as LOG lines: the two table copies ("write {...}", from s, the bytes the
 * decision was made on) and the BLKPG call. The dry run says them too, so its list is every write (rc1 dual-boot test).
 * 0, or -1 when the new end can't go into this table. */
static int say_table(const Probe *p, const FpSnap *s, uint64_t want) {
    char w[2][RZ_WRITE_LINE];
    if (!s->lsec || (p->f.start + want) % s->lsec) return -1;
    if (rz_table_writes(s, p->num - 1, (p->f.start + want) / s->lsec - 1, w) != 2) return -1;
    admin_say("LOG", "write %s", w[0]);   /* i18n-ok: JSON for the app */
    admin_say("LOG", "write %s", w[1]);   /* i18n-ok: JSON for the app */
    admin_say("LOG", "cmd ioctl BLKPG_RESIZE_PARTITION %s start=%" PRIu64 " length=%" PRIu64, p->t.name, p->f.start, want);   /* i18n-ok: what the kernel is asked, for the log */
    return 0;
}

/* The new end into the table, proven; then the kernel. NULL or the error code (the table is then back as it was,
 * unless the code is disk.resize.restoreFailed). */
static const char *set_table(const Probe *p, uint64_t want) {
    admin_say("LOG", "progress phase=table");   /* i18n-ok */
    static FpSnap again, edited, now;
    /* the bytes once more, against the ones the decision was made on */
    if (fp_snapshot(p->t.disk, &again) || !fp_same_snapshot(&p->snap, &again)) return "disk.resize.diskChanged";
    edited = again;
    unsigned idx = p->num - 1;
    uint64_t end = (p->f.start + want) / again.lsec - 1;
    if ((p->f.start + want) % again.lsec || rz_gpt_set_end(&edited, idx, end) || say_table(p, &again, want)) return "disk.resize.tableWriteFailed";
    char disk[48];
    snprintf(disk, sizeof disk, "/dev/%s", p->t.disk);
    int fd = open(disk, O_RDWR | O_CLOEXEC);
    if (fd < 0) return "disk.resize.tableWriteFailed";
    admin_log("disk.resize.writingTable", NULL);
    if (write_table(fd, &edited) || fp_snapshot(p->t.disk, &now) || rz_gpt_proven(&again, &now, idx, end)) {
        const char *code = restore_table(fd, p, &again) ? "disk.resize.restoreFailed" : "disk.resize.tableWriteFailed";
        close(fd);
        return code;
    }
    admin_say("LOG", "progress phase=kernel");   /* i18n-ok */
    int kr = kernel_resize(fd, p->num, p->f.start, want);
    int ke = errno;
    if (kr || !kernel_sees(p->t.name, p->f.start, want)) {
        admin_log("disk.resize.kernelRefused", "errno", lerr_errno(kr ? ke : EIO), NULL);
        const char *code = restore_table(fd, p, &again) ? "disk.resize.restoreFailed" : "disk.resize.kernelFailed";
        close(fd);
        return code;
    }
    close(fd);
    disk_admin_reread(p->t.name);
    return NULL;
}

/* ---- the file systems ---- */


/* e2fsck -f -p (apply) or -n (dry): resize2fs wants a fresh check. 0 fine. */
static int ext_check(const Probe *p, int dry) {
    const char *const a[] = { "-f", dry ? "-n" : "-p", FSTOOL_FD_PATH, NULL };
    static char out[TEXT_MAX];
    int rc = fstool_run(E2FSCK, a, p->t.name, NULL, out, sizeof out, 0);
    if (rc == FSTOOL_SANDBOX_FAILED) { admin_err("disk.resize.sandboxFailed", NULL); return -1; }
    if (rc < 0 || rc >= 4) { admin_err("disk.resize.extNeedsFsck", "code", lerr_int(rc), NULL); return -1; }
    return 0;
}

static int tool_failed(int rc, const char *prog) {
    if (rc == FSTOOL_SANDBOX_FAILED) admin_err("disk.resize.sandboxFailed", NULL);
    else admin_err("disk.resize.fsFailed", "program", prog, "code", lerr_int(rc), NULL);
    return -1;
}

/* Shrinks (want < size) or grows (want == 0: fill the partition) the file system. dry: no-write mode. 0 done. */
static int fs_resize(const Probe *p, uint64_t want, int dry) {
    static char out[TEXT_MAX];
    char sz[32];
    int rc;
    admin_say("LOG", "progress phase=%s", want ? "fs" : "grow");   /* i18n-ok */
    admin_log(want ? "disk.resize.shrinkingFs" : "disk.resize.growingFs", NULL);
    switch (p->kind) {
    case RZ_FS_NTFS: {
        snprintf(sz, sizeof sz, "%" PRIu64, want);
        /* never --force: ntfsresize itself refuses a volume Windows didn't close cleanly */
        const char *shrink[] = { "--no-progress-bar", "-s", sz, FSTOOL_FD_PATH, NULL };
        const char *shrink_dry[] = { "--no-action", "--no-progress-bar", "-s", sz, FSTOOL_FD_PATH, NULL };
        const char *grow[] = { "--no-progress-bar", FSTOOL_FD_PATH, NULL };
        const char *grow_dry[] = { "--no-action", "--no-progress-bar", FSTOOL_FD_PATH, NULL };
        const char **a = want ? (dry ? shrink_dry : shrink) : (dry ? grow_dry : grow);
#ifdef RZ_TEST
        if (rz_test_die == 2 && !dry) fstool_test_kill_ms = 150;
#endif
        rc = fstool_run(NTFSRESIZE, (const char *const *)a, p->t.name, "y\n", out, sizeof out, 0);
        if (rc) return tool_failed(rc, NTFSRESIZE);
        if (want && !dry) {
            uint8_t b[512];
            uint64_t bytes;
            if (read_dev(p->t.dev, b, sizeof b, 0) || rz_ntfs_boot(b, sizeof b, &bytes) || bytes > want) { admin_err("disk.resize.fsNotShrunk", NULL); return -1; }
        }
        return 0;
    }
    case RZ_FS_EXT: {
        if (ext_check(p, dry)) return -1;
        if (dry) {
            const char *const a[] = { "-P", FSTOOL_FD_PATH, NULL };
            rc = fstool_run(RESIZE2FS, a, p->t.name, NULL, out, sizeof out, 0);
            return rc ? tool_failed(rc, RESIZE2FS) : 0;
        }
        snprintf(sz, sizeof sz, "%" PRIu64 "K", want / 1024);
        const char *const shrink[] = { FSTOOL_FD_PATH, sz, NULL }, *const grow[] = { FSTOOL_FD_PATH, NULL };
#ifdef RZ_TEST
        if (rz_test_die == 2) fstool_test_kill_ms = 40;
#endif
        rc = fstool_run(RESIZE2FS, want ? shrink : grow, p->t.name, NULL, out, sizeof out, 0);
        if (rc) return tool_failed(rc, RESIZE2FS);
        if (want) {
            uint8_t sb[1024];
            RzExt x;
            if (read_dev(p->t.dev, sb, sizeof sb, 1024) || rz_ext_super(sb, sizeof sb, &x) || x.blocks * x.block > want) {
                admin_err("disk.resize.fsNotShrunk", NULL);
                return -1;
            }
        }
        return 0;
    }
    case RZ_FS_BTRFS: {
        if (dry) return 0;
        char dir[64];
        if (probe_mount(p->t.dev, "btrfs", 1, dir, sizeof dir)) { admin_err("disk.mountFailed", "name", p->t.name, "errno", lerr_errno(errno), NULL); return -1; }
        int dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        struct btrfs_ioctl_vol_args va;
        memset(&va, 0, sizeof va);
        if (want) snprintf(va.name, sizeof va.name, "%d:%" PRIu64, p->btrfs_devid, want);
        else snprintf(va.name, sizeof va.name, "%d:max", p->btrfs_devid);
        admin_say("LOG", "cmd ioctl BTRFS_IOC_RESIZE %s", va.name);   /* i18n-ok: what the kernel is asked, for the log */
        rc = dfd >= 0 ? ioctl(dfd, BTRFS_IOC_RESIZE, &va) : -1;
        int e = errno;
        int devices = 0, devid = 0;
        uint64_t bytes = 0;
        int got = dfd >= 0 && !btrfs_dev(dfd, &devices, &devid, &bytes, NULL);
        if (dfd >= 0) { syncfs(dfd); close(dfd); }
        probe_umount(dir);
        admin_say("LOG", "exit %d", rc ? e : 0);   /* i18n-ok */
        if (rc) { admin_err("disk.resize.fsFailed", "program", "BTRFS_IOC_RESIZE", "code", lerr_int(e), NULL); return -1; }   /* i18n-ok */
        if (want && (!got || bytes > want)) { admin_err("disk.resize.fsNotShrunk", NULL); return -1; }
        return 0;
    }
    case RZ_FS_XFS: {
        if (want) { admin_err("disk.resize.xfsNoShrink", NULL); return -1; }
        if (dry) return 0;
        char dir[64];
        if (probe_mount(p->t.dev, "xfs", 1, dir, sizeof dir)) { admin_err("disk.mountFailed", "name", p->t.name, "errno", lerr_errno(errno), NULL); return -1; }
        /* the kernel grows it: the geometry, then the new block count = the partition's size in its blocks */
        int dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        struct rz_xfs_geom_v1 g;
        memset(&g, 0, sizeof g);
        rc = dfd >= 0 ? ioctl(dfd, RZ_XFS_IOC_FSGEOMETRY_V1, &g) : -1;
        int e = errno;
        if (!rc && (g.blocksize < 512 || g.blocksize > 65536)) { rc = -1; e = EINVAL; }
        uint64_t part = 0;
        { unsigned long long n = 0; if (!sys_ull(p->t.name, "size", &n)) part = (uint64_t)n * 512; }
        struct rz_xfs_growfs_data gd = { .newblocks = rc ? 0 : part / g.blocksize, .imaxpct = g.imaxpct };
        if (!rc) {
            admin_say("LOG", "cmd ioctl XFS_IOC_FSGROWFSDATA newblocks=%" PRIu64 " (was %" PRIu64 ")", gd.newblocks, g.datablocks);   /* i18n-ok */
            if (gd.newblocks > g.datablocks) { rc = ioctl(dfd, RZ_XFS_IOC_FSGROWFSDATA, &gd); e = errno; }
        }
        if (dfd >= 0) { syncfs(dfd); close(dfd); }
        probe_umount(dir);
        admin_say("LOG", "exit %d", rc ? e : 0);   /* i18n-ok */
        if (rc) { admin_err("disk.resize.fsFailed", "program", "XFS_IOC_FSGROWFSDATA", "code", lerr_int(e), NULL); return -1; }   /* i18n-ok */
        return 0;
    }
    default:
        admin_err("disk.resize.fsUnsupported", "fs", p->fs, NULL);
        return -1;
    }
}

static int parse_size(const char *s, uint64_t *v) {
    if (!*s || strlen(s) > 20) return -1;
    for (const char *c = s; *c; c++) if (!isdigit((unsigned char)*c)) return -1;
    if (s[0] == '0') return -1;
    errno = 0;
    unsigned long long x = strtoull(s, NULL, 10);
    if (errno) return -1;
    *v = x;
    return 0;
}

void disk_act_resize(const AdminReq *r, const char *arg, size_t len) {
    /* <part>\n<bytes>\n<tag>[\n<mode>] */
    char buf[256];
    if (len >= sizeof buf) { admin_err("admin.invalidArgument", NULL); return; }
    memcpy(buf, arg, len);
    buf[len] = 0;
    char *f[4] = { NULL, NULL, NULL, NULL };
    int nf = 0;
    for (char *s = buf; s && nf < 5; ) {
        if (nf == 4) { nf = 5; break; }
        f[nf++] = s;
        char *nl = strchr(s, '\n');
        if (nl) *nl = 0;
        s = nl ? nl + 1 : NULL;
    }
    uint64_t want = 0;
    int dry = nf == 4 && !strcmp(f[3], "dry");
    if (nf < 3 || nf > 4 || (nf == 4 && !dry && strcmp(f[3], "apply")) || parse_size(f[1], &want) || strlen(f[2]) >= sizeof P.tag || !f[2][0]) {
        admin_err("admin.invalidArgument", NULL);
        return;
    }
    char name[32], tag[64];
    snprintf(name, sizeof name, "%.31s", f[0]);
    snprintf(tag, sizeof tag, "%s", f[2]);

    admin_say("LOG", "progress phase=check");   /* i18n-ok */
    Probe *p = &Q;
    if (probe(r, name, p)) return;
    if (p->why) { refuse_err(p); return; }
    if (strcmp(tag, p->tag)) { admin_err("disk.resize.diskChanged", NULL); return; }
    if (p->kind == RZ_FS_XFS && want < p->f.size) { admin_err("disk.resize.xfsNoShrink", NULL); return; }
    const char *bad = rz_check_size(&p->l, p->f.start, p->f.size, want);
    if (bad) {
        if (!strcmp(bad, "disk.resize.tooSmall")) admin_err(bad, "min", lerr_int((long long)p->l.min), NULL);
        else if (!strcmp(bad, "disk.resize.tooLarge")) admin_err(bad, "max", lerr_int((long long)p->l.max), NULL);
        else admin_err(bad, NULL);
        return;
    }
    if (!dry && rz_power_check(p->battery, p->pct)) { admin_err("disk.resize.battery", "pct", lerr_int(p->pct), NULL); return; }

    disk_admin_job_begin(r, p->t.disk);
    int shrink = want < p->f.size;
    char backup[PATH_MAX] = "";
    if (!dry) {
        admin_say("LOG", "progress phase=backup");   /* i18n-ok */
        if (save_backup(p, backup, sizeof backup)) { disk_admin_job_end(p->t.disk); admin_err("disk.resize.backupFailed", NULL); return; }
    }
    if (disk_admin_cancelled()) { disk_admin_job_end(p->t.disk); admin_err("disk.resize.cancelled", NULL); return; }

    if (shrink) {
        if (fs_resize(p, want, dry)) { disk_admin_job_end(p->t.disk); return; }
        if (dry && say_table(p, &p->snap, want)) { disk_admin_job_end(p->t.disk); admin_err("disk.resize.tableWriteFailed", NULL); return; }
        if (!dry) {
            /* nothing may have claimed it while the tool ran */
            int fd = open(p->t.dev, O_RDONLY | O_EXCL | O_NONBLOCK | O_CLOEXEC);
            if (fd < 0 && errno == EBUSY) { disk_admin_job_end(p->t.disk); admin_err("disk.busy", "name", p->t.name, NULL); return; }
            if (fd >= 0) close(fd);
            const char *e = set_table(p, want);
            if (e) {
                disk_admin_job_end(p->t.disk);
                if (!strcmp(e, "disk.resize.restoreFailed")) admin_err(e, "path", backup, NULL);
                else if (!strcmp(e, "disk.resize.kernelFailed")) admin_err(e, "errno", lerr_errno(EIO), NULL);
                else admin_err(e, NULL);
                return;
            }
        }
    } else {
        if (dry && say_table(p, &p->snap, want)) { disk_admin_job_end(p->t.disk); admin_err("disk.resize.tableWriteFailed", NULL); return; }
        if (!dry) {
            const char *e = set_table(p, want);
            if (e) {
                disk_admin_job_end(p->t.disk);
                if (!strcmp(e, "disk.resize.restoreFailed")) admin_err(e, "path", backup, NULL);
                else if (!strcmp(e, "disk.resize.kernelFailed")) admin_err(e, "errno", lerr_errno(EIO), NULL);
                else admin_err(e, NULL);
                return;
            }
            if (disk_admin_cancelled()) { disk_admin_job_end(p->t.disk); admin_err("disk.resize.cancelled", NULL); return; }
        }
        if (fs_resize(p, 0, dry)) { disk_admin_job_end(p->t.disk); return; }
    }
    /* after: an ext file system is checked read-only once more */
    if (!dry && p->kind == RZ_FS_EXT) {
        admin_say("LOG", "progress phase=verify");   /* i18n-ok */
        const char *const a[] = { "-f", "-n", FSTOOL_FD_PATH, NULL };
        static char out[TEXT_MAX];
        int rc = fstool_run(E2FSCK, a, p->t.name, NULL, out, sizeof out, 0);
        if (rc) { disk_admin_job_end(p->t.disk); admin_err("disk.resize.fsCheckFailed", "program", E2FSCK, "code", lerr_int(rc), NULL); return; }
    }
    disk_admin_job_end(p->t.disk);
    if (!dry) { disk_admin_reread(p->t.name); if (backup[0]) unlink(backup); }
    admin_say("LOG", "progress phase=done");   /* i18n-ok */
    admin_say("OK", "{\"part\":\"%s\",\"size\":%" PRIu64 ",\"dry\":%s}", p->t.name, want, dry ? "true" : "false");   /* i18n-ok: JSON */
}
