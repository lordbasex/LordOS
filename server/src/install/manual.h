/* manual.h — the pure decisions of "choose the partitions yourself" (docs/ISO.md, "Manual
 * partitioning"): reading the plan's fields, checking them against the disk's table, numbering the
 * new partitions, building sgdisk's arguments and proving afterwards that the table changed exactly
 * as planned and in no other way. No I/O here: tests/manual_test.c feeds it hostile input. The part
 * that touches a disk is manualpart.c. */
#ifndef LORD_MANUAL_H
#define LORD_MANUAL_H

#include "freespace.h"

#define MP_ROOT_MIN      FSP_MIN_BYTES   /* 8 GiB, what an erase install requires of the whole disk */
#define MP_HOME_MIN      (1ull << 30)
#define MP_SWAP_MIN      (256ull << 20)
#define MP_SWAP_MAX      (64ull << 30)
#define MP_ESP_NEW_MIN   (100ull << 20)  /* a new EFI partition */
#define MP_ESP_FMT_MIN   (64ull << 20)   /* an existing one that gets formatted */
#define MP_BOOT_MIN      (512ull << 20)
#define MP_VAR_MIN       (2ull << 30)    /* /var and /var/lib */
#define MP_SMALL_MIN     (512ull << 20)  /* /var/log, /srv, /opt */
#define MP_LIST_MAX      1024            /* the plan's text fields */

/* The closed list of what a partition can be (docs: /var/tmp contract, AGENTS.md install entry). The
 * first four keep their old numbers. MP_BIOS is the bios_grub partition GRUB i386-pc needs on a GPT
 * disk booted through Legacy BIOS: it has no mount point and never gets a file system. */
typedef enum { MP_ROOT, MP_HOME, MP_SWAP, MP_ESP, MP_BOOT, MP_VAR, MP_VARLIB, MP_VARLOG, MP_SRV, MP_OPT, MP_BIOS, MP_ROLES } MpRole;

/* File systems a new one may get. ext4 always; xfs and btrfs only when their mkfs is on the live system. */
typedef enum { MP_FS_EXT4, MP_FS_XFS, MP_FS_BTRFS, MP_FS_COUNT } MpFs;

/* Where one role goes. num 0: the role is not used (only root, and the ESP on UEFI or bios on BIOS, are required). */
typedef struct {
    unsigned num;
    int is_new;                 /* a partition this plan creates */
    uint64_t start, end;        /* sectors, inclusive */
    int format;                 /* it gets a new file system: always but for a kept /home or EFI partition */
} MpSlot;

typedef struct {
    unsigned del[FSP_MAX_PARTS];
    int ndel;
    struct { MpRole role; uint64_t start, end; unsigned num; } add[MP_ROLES];
    int nadd;
    unsigned part[MP_ROLES];    /* existing partitions chosen for a role, 0 = none (never for MP_BIOS: found on the disk) */
    int home_format, esp_format;
    long swap_file;             /* MiB of /swapfile */
    MpFs fs[MP_ROLES];          /* the file system a formatted role gets (MP_FS_EXT4 unless "fs" says otherwise) */
    unsigned fs_named;          /* bit r: "fs" named role r */
    MpSlot slot[MP_ROLES];      /* filled by mp_decide */
    int new_table;              /* set by mp_decide, never by the plan: the disk is blank and the table is a new GPT */
} MpPlan;

/* What the disk says. Everything defaults to "no". fstype[n] is blkid's TYPE of partition n. */
typedef struct {
    int uefi, boot_tool, busy;  /* uefi 0: the live system booted through Legacy BIOS */
    unsigned fs_avail;          /* bit MpFs: its mkfs exists (MP_FS_EXT4 is always taken as there) */
    FspMbr mbr;
    int table_ok;
    const char *table_why;      /* when not table_ok: an "install.gpt.*" key saying why, or NULL */
    const FspTable *table;
    int blank;                  /* fp_blank: no table and nothing on the disk; `table` is then the new GPT's empty
                                   usable area (fsp_new_gpt), with no partitions */
    char fstype[FSP_MAX_PARTS + 1][16];
    /* the existing EFI partition chosen to be kept, looked at read-only */
    int esp_fat, esp_read, esp_has_ours;
    uint64_t esp_free;
} MpFacts;

/* "root", "home", "swap", "esp", "boot", "var", "varlib", "varlog", "srv", "opt" or "bios"; -1 for anything else. */
int mp_role(const char *s);
const char *mp_role_name(MpRole r);
/* "/", "/home", "swap", "/boot/efi", "/boot", "/var", "/var/lib", "/var/log", "/srv", "/opt", "" (bios). */
const char *mp_role_mount(MpRole r);
/* The role holds a file system mounted somewhere (not swap, not bios). */
int mp_role_mounted(MpRole r);
/* "ext4", "xfs", "btrfs". */
const char *mp_fs_name(MpFs f);
/* "root:ext4,home:xfs": the file system of roles that get a new one. 0, or -1 if malformed. */
int mp_parse_fs(const char *s, MpPlan *pl);
/* Existing partitions the plan erases (deleted, or given a new file system or swap), after mp_decide.
 * Returns how many were written to out (at most max). */
int mp_erased(const MpPlan *pl, unsigned *out, int max);

/* "2,5": partitions to delete. 0, or -1 for anything but distinct numbers 1..128 joined by commas. */
int mp_parse_delete(const char *s, MpPlan *pl);
/* "root:2048:16779263,swap:...": new partitions, one per role at most. 0 or -1. */
int mp_parse_create(const char *s, MpPlan *pl);

/* The disk's reasons not to offer manual partitioning at all; NULL when it can be offered. */
const char *mp_disk_why(const MpFacts *f);

/* NULL when the plan can be carried out on this disk, otherwise the error code to show. Fills
 * pl->slot and the new partitions' numbers (the lowest free ones after the deletions). */
const char *mp_decide(const MpFacts *f, MpPlan *pl);

/* Does the plan change the table? (no: only existing partitions get formatted) */
int mp_changes_table(const MpPlan *pl);

/* sgdisk's arguments for every deletion and creation, in one call; on a blank disk (new_table) `-o` first,
 * the new empty GPT the partitions go in. root_code is the architecture's
 * root type ("8304"/"8305"). Pointers into `buf`; argv ends with NULL. Returns the count, -1 if it
 * doesn't fit. */
#define MP_ARGV_MAX (5 + FSP_MAX_PARTS * 2 + MP_ROLES * 6)
int mp_sgdisk_argv(const MpPlan *pl, const char *sgdisk, const char *dev, const char *root_code,
                   char *buf, size_t n, const char *argv[MP_ARGV_MAX]);

/* After the write: deleted entries are empty, new ones carry their type and sectors, and every other
 * entry is byte for byte what it was. 0 when so. root_type is the architecture's root GUID on disk. */
int mp_entries_proven(const uint8_t *before, const uint8_t *after, uint32_t count, const MpPlan *pl,
                      const uint8_t *root_type);

/* What install-disks reports and install-run must get back: the disk's GUID and the CRC of its
 * entries, so any change to the table between the two is noticed. */
void mp_table_tag(const FspGpt *g, char *out, size_t n);

/* File systems a kept /home may have, and their fstab check pass. */
int mp_home_fs_ok(const char *fstype);
int mp_fsck_pass(const char *fstype);

/* An EFI folder name that may be shown as it is: [A-Za-z0-9._-], 1..32 characters. */
int mp_loader_name_ok(const char *s);

#endif
