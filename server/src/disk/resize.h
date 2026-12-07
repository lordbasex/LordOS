/* resize.h — Disks' partition resize, phase 1 (docs/SYSTEM.md, "Disks: resize").
 *
 * The pure part, no I/O (tests/resize_test.c feeds it hostile input):
 *   - which partitions may be resized and between which sizes (rz_decide), and whether a requested
 *     size is one of them (rz_check_size);
 *   - our own GPT single-entry editor: the end LBA of one entry, in both copies, with both CRCs
 *     (rz_gpt_set_end), and the proof that nothing else changed (rz_gpt_proven);
 *   - the tools' answers (ntfsresize --info, resize2fs -P) and the fixed fields of an ext superblock
 *     and an NTFS boot sector, read to check a shrink really happened;
 *   - the power rule and the table tag.
 * The root side is resize_admin.c; the contained run of the file-system tools is fstool.c. */
#ifndef LORD_DISK_RESIZE_H
#define LORD_DISK_RESIZE_H

#include <stddef.h>
#include <stdint.h>

#include "../install/freepart.h"

#define RZ_ALIGN        (1ull << 20)   /* the partition's end lands on 1 MiB of the disk */
#define RZ_MARGIN_PCT   10             /* the tool's minimum + 10 % */
#define RZ_MIN_BYTES    (32ull << 20)  /* never smaller than this, whatever a tool says */
#define RZ_BATTERY_MIN  50             /* on battery below this, no resize */

enum { RZ_FS_NONE = 0, RZ_FS_NTFS, RZ_FS_EXT, RZ_FS_BTRFS, RZ_FS_XFS };

/* udev's ID_FS_TYPE → RZ_FS_*. */
int rz_fs_kind(const char *fs);

/* Everything known about a partition when deciding. Defaults (0) are the safe answers only where noted. */
typedef struct {
    int table;                  /* FspMbr of the disk's first sector */
    int table_ok;               /* both GPT copies read, sound and in agreement */
    int reserved;               /* disk_part_type_reserved() said so */
    int use;                    /* DISK_USE_* */
    int busy;                   /* the O_EXCL probe saw EBUSY */
    const char *fs;             /* udev's ID_FS_TYPE */
    int bitlocker;              /* any form (WPB_*) */
    int ntfs_hib, ntfs_dirty;   /* winprobe: -1 unknown, 0, 1 */
    int ext_fsck;               /* e2fsck -f -p's exit code (ext only; -1: not run) */
    int btrfs_devices;          /* the kernel's count, 0 unknown */
    int tool_missing;           /* the program the fs needs isn't installed */
    uint64_t start, size;       /* the partition, bytes */
    uint64_t limit;             /* bytes: where the next partition starts, or the end of the usable area */
    uint64_t tool_min;          /* bytes the fs needs at least, from its tool; 0 unknown */
    uint64_t used;              /* bytes in use, 0 unknown */
} RzFacts;

typedef struct {
    const char *refuse;         /* NULL or an errors.* code */
    uint64_t min, max;          /* allowed partition sizes; both = size when it can't move that way */
    int can_shrink, can_grow;
} RzLimits;

/* NULL when it can be resized, else the code; l is always filled (min = max = size when refused). */
const char *rz_decide(const RzFacts *f, RzLimits *l);
/* NULL when want is an allowed new size: min..max, not the current one, the end on 1 MiB (or exactly max). */
const char *rz_check_size(const RzLimits *l, uint64_t start, uint64_t size, uint64_t want);

/* ---- tool output ---- */
/* ntfsresize --info: "You might resize at N bytes" → N; 0 when absent or nonsense. */
uint64_t rz_ntfs_min(const char *text);
/* resize2fs -P: "Estimated minimum size of the filesystem: N" (blocks) → N; 0 when absent. */
uint64_t rz_ext_min_blocks(const char *text);

/* ---- fixed fields, no parsing beyond them ---- */
typedef struct { uint32_t block; uint64_t blocks, free_blocks; } RzExt;
/* sb: the 1024 bytes at offset 1024 of the partition. 0 when it is an ext2/3/4 superblock. */
int rz_ext_super(const uint8_t *sb, size_t n, RzExt *e);
/* b: the first 512 bytes. 0 when it is an NTFS boot sector; bytes = the volume's size (sectors × bytes per sector). */
int rz_ntfs_boot(const uint8_t *b, size_t n, uint64_t *bytes);

/* ---- GPT ---- */
/* The tag the app sends back: the disk GUID in hex, "-", the entries CRC32 in hex. */
void rz_tag(const FspGpt *g, char *out, size_t n);
/* Where entry idx (0-based) may end at most: the sector before the next entry's start, or the last usable one.
 * 0 when the entry is empty or the table is nonsense (overlaps). */
uint64_t rz_gpt_limit(const FpSnap *s, unsigned idx);
/* In memory: entry idx's end LBA becomes end in both copies, then the entries CRC and the header CRC of
 * both headers. -1 (s untouched) when s isn't a sound table, idx is empty, end < start, or end passes the
 * next entry or the last usable LBA. */
int rz_gpt_set_end(FpSnap *s, unsigned idx, uint64_t end);
/* The proof: a and b differ in nothing but entry idx's end LBA (now end), the two entries CRCs and the two
 * header CRCs, which are right. 0 when proven. */
int rz_gpt_proven(const FpSnap *a, const FpSnap *b, unsigned idx, uint64_t end);
/* The table write as the dry run and the run's log name it (rc1 dual-boot test: the dry run listed the file system
 * tool and not the table): one `{"op":"gpt",...}` JSON object per copy, the backup copy first (the order the helper
 * writes them in), each with the entry (1-based), its last LBA now and after, and where that copy's entries are. The
 * app shows them as "write" lines (apps/disks/resizemodel.js parseLog). Returns 2, or 0 (nothing written to out) when
 * rz_gpt_set_end would refuse the same change. */
#define RZ_WRITE_LINE 192
int rz_table_writes(const FpSnap *s, unsigned idx, uint64_t end, char out[2][RZ_WRITE_LINE]);

/* sgdisk's backup file, built from the bytes fp_snapshot read and validated: the first sector (512), the primary and the
 * backup header (512 bytes each, the head of their sector), then the entries (count × 128). Returns its length, 0 when
 * s isn't sound or cap is too small. */
#define RZ_BACKUP_MAX (3 * 512 + FSP_MAX_PARTS * FSP_ENTRY_SIZE)
size_t rz_backup_file(const FpSnap *s, uint8_t *out, size_t cap);

/* ---- power ---- */
/* root: "" for the real /sys, a fake tree in tests. battery: running on battery now; pct: its charge,
 * -1 unknown. A wireless mouse's battery (scope Device) doesn't count. */
void rz_power_read(const char *root, int *battery, int *pct);
/* NULL, or "disk.resize.battery" on battery below RZ_BATTERY_MIN (unknown charge on battery counts as low). */
const char *rz_power_check(int battery, int pct);

#endif
