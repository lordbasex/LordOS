/* winprobe_test.c — Windows, BitLocker, hibernation and dirty NTFS detection (src/install/winprobe.c) on
 * synthetic images: a fake root (sysfs, udev's database, /dev as small image files with the signatures at their
 * offsets, the probe mount as a prepared folder, ntfs3's volinfo) under /var/tmp/lordos-install/img. Never a real
 * disk, never a mount. Any doubt has to end in a warning. */
#include "install/winprobe.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define T(c) do { checks++; if (!(c)) { fails++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

static char base[256];

static void mkdirs(const char *path) {
    char p[512];
    snprintf(p, sizeof p, "%s", path);
    for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
    mkdir(p, 0755);
}

static void put(const char *root, const char *rel, const void *data, size_t n) {
    char p[512], d[512];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    snprintf(d, sizeof d, "%s", p);
    *strrchr(d, '/') = 0;
    mkdirs(d);
    unlink(p);
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0 || write(fd, data, n) != (ssize_t)n) { printf("cannot write %s: %s\n", p, strerror(errno)); exit(1); }
    close(fd);
}
static void puts_(const char *root, const char *rel, const char *s) { put(root, rel, s, strlen(s)); }

enum { IMG_ZERO, IMG_NTFS, IMG_FVE, IMG_FVE7, IMG_TOGO, IMG_FAT, IMG_SHORT, IMG_TOGO_META, IMG_TOGO_BADMETA };

/* A partition: sysfs entry, udev data, its image (8 KiB) and optionally the "mounted" tree. */
static void part(const char *root, const char *disk, const char *name, int num, int minor, const char *fs, const char *type, int img) {
    char rel[256], s[256];
    snprintf(rel, sizeof rel, "sys/class/block/%s/%s/partition", disk, name); snprintf(s, sizeof s, "%d\n", num); puts_(root, rel, s);
    snprintf(rel, sizeof rel, "sys/class/block/%s/%s/dev", disk, name); snprintf(s, sizeof s, "8:%d\n", minor); puts_(root, rel, s);
    snprintf(rel, sizeof rel, "run/udev/data/b8:%d", minor);
    snprintf(s, sizeof s, "S:disk/by-id/x\nE:ID_FS_TYPE_EXTRA=no\nE:ID_FS_TYPE=%s\nE:ID_PART_ENTRY_TYPE=%s\nG:systemd\n", fs, type);
    puts_(root, rel, s);
    unsigned char b[8192];
    memset(b, 0, sizeof b);
    b[0] = 0xeb; b[1] = 0x52; b[2] = 0x90;
    static const unsigned char guid[16] = { 0x3b, 0xd6, 0x67, 0x49, 0x29, 0x2e, 0xd8, 0x4a, 0x83, 0x99, 0xf6, 0xa3, 0x39, 0xe3, 0xd0, 0x01 };
    switch (img) {
    case IMG_NTFS: memcpy(b + 3, "NTFS    ", 8); break;
    case IMG_FVE:  memcpy(b + 3, "-FVE-FS-", 8); break;
    case IMG_FVE7: b[1] = 0x58; memcpy(b + 3, "-FVE-FS-", 8); memcpy(b + 0xa0, guid, 16); b[177] = 0x10; memcpy(b + 4096, "-FVE-FS-", 8); break;
    case IMG_TOGO: b[1] = 0x58; memcpy(b + 3, "MSWIN4.1", 8); memcpy(b + 0x1a8, guid, 16); break;
    case IMG_FAT:  b[1] = 0x58; memcpy(b + 3, "MSWIN4.1", 8); break;
    /* libblkid's To Go: no GUID needed, the metadata offset at 440 (4096 here) and "-FVE-FS-" there */
    case IMG_TOGO_META: case IMG_TOGO_BADMETA:
        b[1] = 0x58; memcpy(b + 3, "MSWIN4.1", 8); b[441] = 0x10;
        memcpy(b + 4096, img == IMG_TOGO_META ? "-FVE-FS-" : "-FVE-FX-", 8);
        break;
    }
    b[510] = 0x55; b[511] = 0xaa;
    snprintf(rel, sizeof rel, "dev/%s", name);
    put(root, rel, b, img == IMG_SHORT ? 5 : sizeof b);
}

static void mounted(const char *root, const char *name, int windows, const char *hiber, const char *volinfo) {
    char rel[256];
    snprintf(rel, sizeof rel, "mnt/%s/pagefile.sys", name); puts_(root, rel, "x");
    if (windows) { snprintf(rel, sizeof rel, "mnt/%s/Windows/System32/ntoskrnl.exe", name); puts_(root, rel, "MZ"); }
    if (hiber) { snprintf(rel, sizeof rel, "mnt/%s/hiberfil.sys", name); puts_(root, rel, hiber); }
    if (volinfo) { snprintf(rel, sizeof rel, "proc/fs/ntfs3/%s/volinfo", name); puts_(root, rel, volinfo); }
}

static const char *cur_root;
static int mounts, umounts;
static int fake_mount(const char *dev, const char *p, char *dir, size_t n) {
    mounts++;
    char want[512];
    snprintf(want, sizeof want, "%s/dev/%s", cur_root, p);
    if (strcmp(dev, want)) return -1;               /* the device of that partition, nothing else */
    snprintf(dir, n, "%s/mnt/%s", cur_root, p);
    struct stat st;
    return stat(dir, &st) || !S_ISDIR(st.st_mode) ? -1 : 0;
}
static void fake_umount(const char *dir) { (void)dir; umounts++; }

static void use_root(const char *r) { cur_root = r; winprobe_set_root(r); }

static char *json_of(const WpDisk *d, const WpPart *p) {
    static char buf[1024];
    FILE *f = fmemopen(buf, sizeof buf, "w");
    if (p) winprobe_json_part(f, p); else winprobe_json_disk(f, d);
    fclose(f);
    return buf;
}

#define CLEAN "ntfs3.1\n4096\n1000\n256\n100\nclean\nro\n"
#define DIRTY "ntfs3.1\n4096\n1000\n256\n100\ndirty\nro\n"
#define GPT_BASIC "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7"
#define GPT_RECOV "de94bba4-06d1-4d40-a16a-bfd50179d6ac"
#define GPT_ESP   "c12a7328-f81f-11d2-ba4b-00a0c93ec93b"
#define GPT_MSR   "e3c9e316-0b5c-4db8-817d-f92df00215ae"
#define GPT_LINUX "0fc63daf-8483-4772-8e79-3d69d8477de4"

static void pure(void) {
    unsigned char b[512];
    memset(b, 0, sizeof b);
    T(winprobe_boot_sig(NULL, 512) == WPS_OTHER);
    T(winprobe_boot_sig(b, 512) == WPS_OTHER);
    memcpy(b + 3, "-FVE-FS-", 8);
    T(winprobe_boot_sig(b, 11) == WPS_FVE);         /* exactly the 8 bytes at 3 */
    T(winprobe_boot_sig(b, 10) == WPS_OTHER);       /* short read: nothing */
    memcpy(b + 3, "-FVE-FS_", 8);
    T(winprobe_boot_sig(b, 512) == WPS_OTHER);
    memcpy(b + 3, "NTFS    ", 8);
    T(winprobe_boot_sig(b, 512) == WPS_NTFS);
    memcpy(b + 3, "MSWIN4.1", 8);
    T(winprobe_boot_sig(b, 512) == WPS_OTHER);      /* a plain FAT */
    static const unsigned char guid[16] = { 0x3b, 0xd6, 0x67, 0x49, 0x29, 0x2e, 0xd8, 0x4a, 0x83, 0x99, 0xf6, 0xa3, 0x39, 0xe3, 0xd0, 0x01 };
    memcpy(b + 0x1a8, guid, 16);
    T(winprobe_boot_sig(b, 512) == WPS_TOGO);
    T(winprobe_boot_sig(b, 0x1a8 + 15) == WPS_OTHER);   /* GUID cut short */
    b[0x1a8 + 15] ^= 1;
    T(winprobe_boot_sig(b, 512) == WPS_OTHER);

    T(winprobe_volinfo_dirty(DIRTY) == 1);
    T(winprobe_volinfo_dirty(CLEAN) == 0);
    T(winprobe_volinfo_dirty("") == -1);
    T(winprobe_volinfo_dirty(NULL) == -1);
    T(winprobe_volinfo_dirty("dirtyx\nunclean\n") == -1);
    T(winprobe_volinfo_dirty("dirty\nclean\n") == -1);  /* both: can't tell */
    T(winprobe_volinfo_dirty("ntfs3.1\ndirty") == 1);   /* no final newline */

    unsigned m;
    T(winprobe_acks_parse("", &m) == 0 && m == 0);
    T(winprobe_acks_parse(NULL, &m) == 0 && m == 0);
    T(winprobe_acks_parse("[]", &m) == 0 && m == 0);
    T(winprobe_acks_parse("[\"W1\",\"W3\"]", &m) == 0 && m == (WP_W1 | WP_W3));
    T(winprobe_acks_parse("W4, W2", &m) == 0 && m == (WP_W2 | WP_W4));
    T(winprobe_acks_parse("W1,W1", &m) == -1);
    T(winprobe_acks_parse("W5", &m) == -1);
    T(winprobe_acks_parse("W0", &m) == -1);
    T(winprobe_acks_parse("w1", &m) == -1);
    T(winprobe_acks_parse("W1W2", &m) == -1);
    T(winprobe_acks_parse("W12", &m) == -1);
    T(winprobe_acks_parse("bitlocker", &m) == -1);
    T(winprobe_acks_parse("W1;W2", &m) == -1);
    T(winprobe_acks_parse("[\"W1\":true]", &m) == -1);
    char big[400];
    memset(big, ' ', sizeof big - 3); big[sizeof big - 3] = 'W'; big[sizeof big - 2] = '1'; big[sizeof big - 1] = 0;
    T(winprobe_acks_parse(big, &m) == -1);

    WpDisk d;
    memset(&d, 0, sizeof d);
    d.warn = WP_W1 | WP_W2;
    T(winprobe_acks_check(&d, "[\"W1\",\"W2\"]") == NULL);
    T(winprobe_acks_check(&d, "[\"W2\",\"W1\"]") == NULL);
    T(winprobe_acks_check(&d, "[\"W1\"]") != NULL);                 /* one missing */
    T(winprobe_acks_check(&d, "") != NULL);
    T(winprobe_acks_check(&d, "[\"W1\",\"W2\",\"W3\"]") != NULL);   /* forged extra */
    d.warn = 0;
    T(winprobe_acks_check(&d, "") == NULL);
    T(winprobe_acks_check(&d, NULL) == NULL);
    T(winprobe_acks_check(&d, "[\"W3\"]") != NULL);                 /* forged for a disk without warnings */
    T(!strcmp(winprobe_acks_check(&d, "W9"), "install.warningNotAcknowledged"));
}

int main(void) {
    snprintf(base, sizeof base, "/var/tmp/lordos-install/img/winprobe-%d", (int)getpid());
    char a[300], b[300];
    snprintf(a, sizeof a, "%s/uefi", base);         /* UEFI with a TPM */
    snprintf(b, sizeof b, "%s/bios", base);         /* Legacy BIOS, TPM present */
    mkdirs(a); mkdirs(b);
    puts_(a, "sys/firmware/efi/fw_platform_size", "64\n");
    puts_(a, "sys/class/tpm/tpm0/tpm_version_major", "2\n");
    puts_(b, "sys/class/tpm/tpm0/tpm_version_major", "2\n");

    pure();
    winprobe_set_mount_hook(fake_mount, fake_umount);

    /* sda: a usual Windows 11 disk. ESP, MSR, C: hibernated (Fast Startup), recovery, and a data NTFS the
     * kernel wouldn't mount; also a Linux partition that has nothing to say. */
    part(a, "sda", "sda1", 1, 1, "vfat", GPT_ESP, IMG_ZERO);
    part(a, "sda", "sda2", 2, 2, "", GPT_MSR, IMG_ZERO);
    part(a, "sda", "sda3", 3, 3, "ntfs", GPT_BASIC, IMG_NTFS); mounted(a, "sda3", 1, "HIBRxxxx", CLEAN);
    part(a, "sda", "sda4", 4, 4, "ntfs", GPT_RECOV, IMG_NTFS); mounted(a, "sda4", 0, NULL, CLEAN);
    part(a, "sda", "sda5", 5, 5, "ntfs", GPT_BASIC, IMG_NTFS);   /* no mnt/sda5: the mount fails */
    part(a, "sda", "sda10", 10, 10, "ext4", GPT_LINUX, IMG_ZERO);
    puts_(a, "sys/class/block/sda/size", "1000\n");             /* a file, not a partition */
    use_root(a);
    WpDisk d;
    mounts = umounts = 0;
    T(winprobe_disk("sda", WP_MOUNT, &d) == 0);
    T(d.n == 3);
    T(mounts == 3 && umounts == 2);                  /* every NTFS, unmounted when it was mounted */
    const WpPart *p = winprobe_find(&d, "sda3");
    T(p && p->kind == WPK_WINDOWS && p->ntfs && !p->bitlocker && p->hib == 1 && p->dirty == 0 && p->num == 3);
    p = winprobe_find(&d, "sda4");
    T(p && p->kind == WPK_RECOVERY && p->hib == 0 && p->dirty == 0);
    p = winprobe_find(&d, "sda5");
    T(p && p->kind == WPK_UNKNOWN && p->hib == -1 && p->dirty == -1);
    T(!winprobe_find(&d, "sda1") && !winprobe_find(&d, "sda10") && !winprobe_find(&d, NULL));
    T(d.p[0].num == 3 && d.p[2].num == 5);           /* in partition order */
    T(d.windows == 1);
    T(d.warn == (WP_W2 | WP_W3 | WP_W4));
    T(!strcmp(json_of(&d, NULL), ",\"windows\":true,\"warnings\":[\"W2\",\"W3\",\"W4\"]"));
    T(!strcmp(json_of(&d, winprobe_find(&d, "sda3")), ",\"win\":\"windows\",\"enc\":\"\",\"hib\":1,\"dirty\":0"));
    T(!strcmp(json_of(&d, winprobe_find(&d, "sda5")), ",\"win\":\"unknown\",\"enc\":\"\",\"hib\":null,\"dirty\":null"));
    T(!strcmp(json_of(&d, NULL) + 0, ",\"windows\":true,\"warnings\":[\"W2\",\"W3\",\"W4\"]"));
    T(winprobe_acks_check(&d, "[\"W2\",\"W3\",\"W4\"]") == NULL);
    T(winprobe_acks_check(&d, "[\"W3\",\"W4\"]") != NULL);

    /* the same disk without the probe mount: nothing through the kernel, so everything NTFS is unknown */
    mounts = 0;
    T(winprobe_disk("sda", 0, &d) == 0 && mounts == 0);
    p = winprobe_find(&d, "sda3");
    T(p && p->kind == WPK_UNKNOWN && p->hib == -1 && p->dirty == -1);
    T(d.warn == (WP_W2 | WP_W3 | WP_W4));

    /* sdb: BitLocker by its signature alone (blkid said nothing), and the Win7 form; sdc: blkid alone */
    part(a, "sdb", "sdb1", 1, 17, "vfat", GPT_ESP, IMG_ZERO);
    part(a, "sdb", "sdb2", 2, 18, "", GPT_BASIC, IMG_FVE);
    part(a, "sdb", "sdb3", 3, 19, "BitLocker", GPT_BASIC, IMG_FVE7);
    mounted(a, "sdb2", 1, "HIBR", DIRTY);            /* there to prove a BitLocker volume is never mounted */
    mounts = 0;
    T(winprobe_disk("sdb", WP_MOUNT, &d) == 0 && mounts == 0);
    p = winprobe_find(&d, "sdb2");
    T(p && p->bitlocker == WPB_FVE && p->kind == WPK_ENCRYPTED && !p->ntfs && p->hib == -1 && p->dirty == -1);
    p = winprobe_find(&d, "sdb3");
    T(p && p->bitlocker == WPB_FVE);
    T(d.windows == 1 && d.warn == (WP_W1 | WP_W2));
    T(!strcmp(json_of(&d, winprobe_find(&d, "sdb2")), ",\"win\":\"encrypted\",\"enc\":\"bitlocker\",\"hib\":null,\"dirty\":null"));

    part(a, "sdc", "sdc1", 1, 33, "BitLocker", GPT_BASIC, IMG_ZERO);
    part(a, "sdc", "sdc2", 2, 34, "ntfs", GPT_RECOV, IMG_FVE);   /* an encrypted recovery: still BitLocker */
    T(winprobe_disk("sdc", WP_MOUNT, &d) == 0);
    p = winprobe_find(&d, "sdc1");
    T(p && p->bitlocker == WPB_BLKID && p->kind == WPK_ENCRYPTED);
    p = winprobe_find(&d, "sdc2");
    T(p && p->bitlocker == WPB_FVE && p->kind == WPK_RECOVERY && !p->ntfs);
    T(d.warn == (WP_W1 | WP_W2));

    /* sdd: BitLocker To Go on a USB stick (FAT OEM id + FVE GUID); a plain FAT beside it; a 5-byte image */
    part(a, "sdd", "sdd1", 1, 49, "vfat", "0x0c", IMG_TOGO);
    part(a, "sdd", "sdd2", 2, 50, "vfat", "0x0c", IMG_FAT);
    part(a, "sdd", "sdd3", 3, 51, "", "0x83", IMG_SHORT);
    part(a, "sdd", "sdd4", 4, 52, "", "0x0c", IMG_TOGO_META);
    part(a, "sdd", "sdd5", 5, 53, "vfat", "0x0c", IMG_TOGO_BADMETA);
    T(winprobe_disk("sdd", WP_MOUNT, &d) == 0);
    T(d.n == 2);
    p = winprobe_find(&d, "sdd4");
    T(p && p->bitlocker == WPB_TOGO);
    T(!winprobe_find(&d, "sdd5"));
    p = winprobe_find(&d, "sdd1");
    T(p && p->bitlocker == WPB_TOGO && p->kind == WPK_ENCRYPTED);
    T(d.warn == (WP_W1 | WP_W2));

    /* nvme names, an MBR recovery (0x27) and an NTFS data partition that is clean and has no Windows */
    char rel[128];
    for (int i = 1; i <= 2; i++) {
        snprintf(rel, sizeof rel, "sys/class/block/nvme0n1/nvme0n1p%d/partition", i); puts_(a, rel, i == 1 ? "1\n" : "2\n");
        snprintf(rel, sizeof rel, "sys/class/block/nvme0n1/nvme0n1p%d/dev", i); puts_(a, rel, i == 1 ? "259:1\n" : "259:2\n");
    }
    puts_(a, "run/udev/data/b259:1", "E:ID_FS_TYPE=ntfs\nE:ID_PART_ENTRY_TYPE=0x27\n");
    puts_(a, "run/udev/data/b259:2", "E:ID_FS_TYPE=ntfs\nE:ID_PART_ENTRY_TYPE=0x07\n");
    unsigned char img[1024] = { 0xeb, 0x52, 0x90, 'N', 'T', 'F', 'S', ' ', ' ', ' ', ' ' };
    put(a, "dev/nvme0n1p1", img, sizeof img);
    put(a, "dev/nvme0n1p2", img, sizeof img);
    mounted(a, "nvme0n1p1", 0, NULL, CLEAN);
    mounted(a, "nvme0n1p2", 0, "wake", CLEAN);       /* resumed: not hibernated */
    T(winprobe_disk("nvme0n1", WP_MOUNT, &d) == 0 && d.n == 2);
    T(d.p[0].kind == WPK_RECOVERY && d.p[1].kind == WPK_DATA && d.p[1].hib == 0 && d.p[1].dirty == 0);
    T(d.windows == 0 && d.warn == 0);                /* recovery + data, nothing to say */
    T(!strcmp(json_of(&d, NULL), ",\"windows\":false,\"warnings\":[]"));
    T(winprobe_acks_check(&d, "[]") == NULL && winprobe_acks_check(&d, "[\"W1\"]") != NULL);

    /* Legacy BIOS with a TPM: Windows, clean, not hibernated: no W2 (needs UEFI), nothing else */
    part(b, "sde", "sde1", 1, 65, "ntfs", "0x07", IMG_NTFS); mounted(b, "sde1", 1, NULL, CLEAN);
    use_root(b);
    T(winprobe_disk("sde", WP_MOUNT, &d) == 0 && d.windows == 1 && d.warn == 0);
    /* a dirty Windows partition, and hiberfil.sys as a link (never followed: hibernated, the safe answer) */
    part(b, "sdf", "sdf1", 1, 81, "ntfs", "0x07", IMG_NTFS); mounted(b, "sdf1", 1, NULL, DIRTY);
    char lk[400];
    snprintf(lk, sizeof lk, "%s/mnt/sdf1/hiberfil.sys", b);
    unlink(lk);
    T(symlink("/etc/hostname", lk) == 0);
    T(winprobe_disk("sdf", WP_MOUNT, &d) == 0);
    T(d.p[0].dirty == 1 && d.p[0].hib == 1 && d.warn == (WP_W3 | WP_W4));
    /* a volinfo the kernel didn't write (old kernel): dirty unknown, counts as a warning */
    part(b, "sdg", "sdg1", 1, 97, "ntfs", "0x07", IMG_NTFS); mounted(b, "sdg1", 0, NULL, NULL);
    T(winprobe_disk("sdg", WP_MOUNT, &d) == 0 && d.p[0].kind == WPK_DATA && d.p[0].dirty == -1 && d.warn == WP_W4);
    /* blkid says ntfs but the image says nothing: still probed as NTFS */
    part(b, "sdh", "sdh1", 1, 113, "ntfs", "0x07", IMG_ZERO); mounted(b, "sdh1", 0, NULL, CLEAN);
    T(winprobe_disk("sdh", WP_MOUNT, &d) == 0 && d.n == 1 && d.p[0].ntfs && d.warn == 0);

    /* names and disks that aren't there */
    T(winprobe_disk("../sda", WP_MOUNT, &d) == -1 && d.n == 0 && d.warn == 0);
    T(winprobe_disk("sda/", WP_MOUNT, &d) == -1);
    T(winprobe_disk("SDA", WP_MOUNT, &d) == -1);
    T(winprobe_disk("", WP_MOUNT, &d) == -1);
    T(winprobe_disk(NULL, WP_MOUNT, &d) == -1);
    T(winprobe_disk("sdzz", WP_MOUNT, &d) == -1);
    T(winprobe_disk("sdaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", WP_MOUNT, &d) == -1);
    /* a hostile sysfs: a dev that isn't maj:min, a partition entry pointing outside */
    puts_(b, "sys/class/block/sdi/sdi1/partition", "1\n");
    puts_(b, "sys/class/block/sdi/sdi1/dev", "../../x\n");
    T(winprobe_disk("sdi", WP_MOUNT, &d) == 0 && d.n == 0 && d.warn == 0);

    /* the same images through the real libblkid (a file, low-level probe, no root): it must call BitLocker exactly
     * what winprobe calls BitLocker; and a real NTFS made by mkntfs must read as NTFS at offset 3 */
    char cmd[1200];
    if (!access("/usr/sbin/blkid", X_OK) || !access("/sbin/blkid", X_OK)) {
        static const struct { const char *rel; int bl; } im[] = {
            { "uefi/dev/sdb2", 1 }, { "uefi/dev/sdb3", 1 }, { "uefi/dev/sdd1", 0 /* GUID form: ours only */ },
            { "uefi/dev/sdd2", 0 }, { "uefi/dev/sdd4", 1 }, { "uefi/dev/sdd5", 0 } };
        for (size_t i = 0; i < sizeof im / sizeof *im; i++) {
            snprintf(cmd, sizeof cmd, "PATH=/usr/sbin:/sbin:$PATH blkid -p -o value -s TYPE '%s/%s' 2>/dev/null | grep -qx BitLocker", base, im[i].rel);
            int bl = system(cmd) == 0;
            if (bl != im[i].bl) printf("blkid on %s: %d\n", im[i].rel, bl);
            T(bl == im[i].bl);
        }
        snprintf(cmd, sizeof cmd, "cd '%s' && truncate -s 8M real.ntfs && PATH=/usr/sbin:/sbin:$PATH mkntfs -F -Q -q real.ntfs >/dev/null 2>&1", base);
        if (!system(cmd)) {
            unsigned char sec[512];
            snprintf(cmd, sizeof cmd, "%s/real.ntfs", base);
            FILE *f = fopen(cmd, "rb");
            T(f && fread(sec, 1, sizeof sec, f) == sizeof sec && winprobe_boot_sig(sec, sizeof sec) == WPS_NTFS);
            if (f) fclose(f);
        } else printf("winprobe: mkntfs check skipped: needs ntfs-3g\n");
    } else printf("winprobe: libblkid cross-check skipped: needs blkid\n");

    snprintf(cmd, sizeof cmd, "rm -rf '%s'", base);
    if (system(cmd)) printf("could not remove %s\n", base);
    printf("winprobe: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
