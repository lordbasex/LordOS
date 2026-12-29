/* freepart.h — "install in free space": looking at a disk and creating the one new partition, with
 * its undo. Used by install.c; the decisions are in freespace.c. */
#ifndef LORD_FREEPART_H
#define LORD_FREEPART_H

#include "freespace.h"

#define FP_BOOT_FOLDER "LordOS"                 /* EFI/LordOS on the existing ESP */

/* A disk's boot structures, byte for byte. */
typedef struct {
    int ok;                                     /* both GPT copies read and sound */
    const char *why;                            /* when not: fsp_gpt_why's key (#361) */
    unsigned lsec;
    uint64_t total;
    uint8_t mbr[512], hdr1[4096], hdr2[4096], ent1[FSP_MAX_PARTS * FSP_ENTRY_SIZE], ent2[FSP_MAX_PARTS * FSP_ENTRY_SIZE];
    FspGpt g1, g2;
} FpSnap;

typedef struct {
    FspFacts facts;
    FspTable table;
    FpSnap snap;
    FspChoice choice;
    const char *why;                            /* NULL: it qualifies */
    int esps;
    FspRegion region;                           /* largest free one, even when refused */
} FpProbe;

/* What has to be undone if a later step fails. */
typedef struct {
    int active;
    char dev[48], backup[96], esp[48], root[48];
    unsigned num, esp_num;
    unsigned bios_num;                          /* the bios_grub partition GRUB i386-pc goes into (BIOS), 0 on UEFI */
    int bios, bios_new;                         /* booted through BIOS; the bios_grub partition is one this made */
    uint64_t bios_off, bios_len;                /* that partition, in bytes */
    FpSnap before;
    int blank;                                  /* the table is a new one on a blank disk (manual mode): undo = blank again */
    char blank_tag[48];                         /* fp_blank's tag before the write */
} FpUndo;

/* Legacy BIOS on a shared disk (AGENTS.md, exception E1): what GRUB i386-pc is about to write, saved
 * just before it runs: the whole first sector and the whole bios_grub partition. Kept in memory and in
 * files under `dir` (for the person or support when even the restore fails). */
typedef struct {
    int active;
    char dev[64];                               /* the disk (or an image file, in tests) */
    char mbr_file[128], bios_file[128];
    uint8_t mbr[512];
    uint64_t bios_off, bios_len;                /* bytes */
    uint8_t *bios;                              /* bios_len bytes, at most FSP_BIOS_MAX */
} FpBoot;

/* Saves sector 0 and bios_len bytes at bios_off of `dev`. 0, or -1 (nothing is then active). */
int  fp_boot_save(const char *dev, uint64_t bios_off, uint64_t bios_len, const char *dir, FpBoot *b);
/* After GRUB wrote: the partition table bytes of the first sector (440..511) are what they were. 0 when so. */
int  fp_boot_table_kept(const FpBoot *b);
/* Writes both back and proves them byte for byte, read again past the page cache. 0 when proven; the
 * saved files are then removed, otherwise kept and their paths logged. No-op when not active. */
int  fp_boot_restore(FpBoot *b);
/* GRUB's write stays: forget the copies. */
void fp_boot_commit(FpBoot *b);

/* GRUB i386-pc on a shared disk, as install-run's very last step: saves sector 0 and the bios_grub
 * partition (off, len bytes) into memory and `dir`, runs `grub` (0 = it worked), then proves that the
 * partition table bytes of sector 0 and both GPT copies are exactly as before. On any failure both saved
 * areas are written back and proven, and the code to show is returned. NULL on success: the caller then
 * calls fp_boot_commit(b), or fp_boot_restore(b) if something later fails. */
const char *fp_bios_grub(const char *disk, uint64_t off, uint64_t len, const char *dir,
                         int (*grub)(const char *dev, void *ctx), void *ctx, FpBoot *b);
/* The partition table (headers and entries of both copies) is the same in two snapshots, whatever sector 0 holds. */
int  fp_same_table(const FpSnap *a, const FpSnap *b);

/* The firmware the live system booted with: 1 UEFI, 0 Legacy BIOS (tests may force either). */
int  fp_booted_uefi(void);
/* 1 when that UEFI is a 32-bit one (<root>/sys/firmware/efi/fw_platform_size is exactly "32"; root NULL: this computer):
 * the Intel Macs of 2006 to 2008 and some small PCs, whose 64-bit processor starts this same 64-bit system from a 32-bit
 * boot loader (docs/ISO.md, "64-bit computers with a 32-bit EFI"). Anything else, a missing file included, is 0, and
 * always 0 on arm64: the installer then does what it always did. */
int  fp_efi32(const char *root);

/* Reads the disk and decides. Only reads: sgdisk -v and -p, and the ESP mounted read-only. */
void fp_probe(const char *disk, FpProbe *p);

/* Checks everything again (the region has to be the one the person saw), creates exactly one ext4
 * partition there (and, on BIOS without one, a 1 MiB bios_grub partition at the region's start) and proves nothing else in the table moved. On failure the table is back as it
 * was and the code to show is returned; NULL on success, with `u` ready for fp_undo. */
const char *fp_create(const char *disk, uint64_t start, uint64_t end, FpUndo *u);

/* sgdisk's arguments for the choice: the root entry (and a new bios_grub one). -1 if they do not fit. */
int fp_create_argv(const FspChoice *c, const char *dev, char *buf, size_t n, const char *argv[24]);

/* Puts the table back and proves it, byte for byte. No-op when nothing is pending. -1 if it could
 * not be proven: the sgdisk backup is then left in place and its path was logged. */
int fp_undo(FpUndo *u);

/* The install finished: nothing is left to undo. */
void fp_commit(FpUndo *u);

/* A blank disk, for manual partitioning on a new table: no partition table of any kind (first sector without a
 * table, no "EFI PART" at either end), no partition the kernel shows, nothing mounted or held, and blkid -p finds
 * nothing on the whole disk. 1 and the tag "blank-<lsec>-<sectors>-<crc32 of every byte the new table will
 * write>" when so; 0 (tag "") otherwise. Only reads. */
int  fp_blank(const char *disk, char *tag, size_t n);

/* Shared with manual partitioning (manualpart.c). */
extern const uint8_t fp_root_type[16];          /* the architecture's Linux root type, on disk */
extern const char fp_root_code[];               /* the same as sgdisk's code */
int  fp_sys_ull(const char *path, unsigned long long *out);
/* Reads the first sector and both GPT copies; s->ok only when both are sound and agree. -1: unreadable. */
int  fp_snapshot(const char *disk, FpSnap *s);
int  fp_same_snapshot(const FpSnap *a, const FpSnap *b);
/* Something on the disk is mounted, swapped or held. */
int  fp_in_use(const char *disk);
/* A /proc/mounts or /proc/swaps line whose device is DISK or one of its partitions ("/dev/sdb", "/dev/sdb3",
 * "/dev/nvme0n1p2"; never "/dev/sdba1" for "sdb"): 1 and the kernel name in PART. */
int  fp_dev_of_disk(const char *line, const char *disk, char *part, size_t n);
/* What makes fp_in_use() say yes, for the person (#333: "something is in use" named nothing): the first
 * partition (or the disk itself) that is mounted, swapped or held, and how: how = "mount" (at = the mount
 * point), "swap", or "holder" (at = the holder: a device-mapper name such as "ventoy", else the kernel name).
 * Returns 0 when nothing holds the disk. */
typedef struct { char part[40], how[8], at[256]; } FpBusy;
int  fp_busy_what(const char *disk, FpBusy *b);
/* Mounts an EFI partition read-only to measure it (esp_fat, esp_read, esp_free, esp_has_ours). */
void fp_look_at_esp(const char *esp, FspFacts *f);
int  fp_settle(void);
/* The kernel sees partition `part` of `disk` exactly at start..end (sectors of lsec bytes). */
int  fp_kernel_sees(const char *disk, const char *part, unsigned lsec, uint64_t start, uint64_t end);

#ifdef FP_TEST
/* tests/freepart_cli.c only, never in lord-server. */
extern int fp_test_uefi;        /* 1: act as if booted through UEFI, with efibootmgr present; -1: through Legacy BIOS */
extern int fp_test_fail;        /* 1: after sgdisk wrote; 2: instead of mkfs; 3: sgdisk -n itself gets a bad type;
                                   4: after grub-install i386-pc worked (fp_bios_grub restores) */
#endif

#endif
