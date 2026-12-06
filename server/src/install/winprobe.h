/* winprobe.h — what the installer must say before touching a disk that holds Windows (root side).
 *
 * Per partition: Windows system partition, recovery, NTFS data, BitLocker (and BitLocker To Go), hibernation or
 * Fast Startup, and the NTFS dirty flag. Per disk: the warnings W1..W4 the person must acknowledge (study §c2) and
 * the check install-run makes against the plan's "acks".
 *
 * Root never parses NTFS here. It reads the first 512 bytes of each partition and compares fixed-offset
 * signatures, and blkid's answers through udev (ID_FS_TYPE, ID_PART_ENTRY_TYPE). What needs the file system
 * comes only from the kernel, through the read-only probe mount of #122 (WP_MOUNT): 4 bytes of hiberfil.sys,
 * whether Windows/System32 exists, and ntfs3's own /proc/fs/ntfs3/<dev>/volinfo "dirty"/"clean" line. Anything
 * that can't be read that way is unknown (-1), and unknown counts as a warning. */
#ifndef LORD_INSTALL_WINPROBE_H
#define LORD_INSTALL_WINPROBE_H

#include <stddef.h>
#include <stdio.h>

#define WP_W1 1u    /* BitLocker on a partition of the disk */
#define WP_W2 2u    /* Windows may turn on encryption by itself: UEFI, and BitLocker or Windows with a TPM */
#define WP_W3 4u    /* an NTFS hibernated or closed with Fast Startup, or that couldn't be checked */
#define WP_W4 8u    /* an NTFS marked dirty (needs chkdsk), or that couldn't be checked */
#define WP_ALL (WP_W1 | WP_W2 | WP_W3 | WP_W4)

#define WP_MOUNT 1  /* winprobe_disk flag: allow the read-only ntfs3 probe mount */

#define WP_MAX_PARTS 128

enum { WPK_NONE, WPK_WINDOWS, WPK_RECOVERY, WPK_DATA, WPK_ENCRYPTED, WPK_UNKNOWN };

enum { WPB_NONE, WPB_FVE, WPB_TOGO, WPB_BLKID };   /* how BitLocker was seen */

enum { WPS_OTHER, WPS_NTFS, WPS_FVE, WPS_TOGO };   /* winprobe_boot_sig() */

typedef struct {
    char name[40];      /* "sda3", "nvme0n1p3" */
    int  kind;          /* WPK_*: WINDOWS has Windows/System32, ENCRYPTED is BitLocker (unreadable, Windows assumed),
                           UNKNOWN an NTFS whose contents couldn't be checked */
    int  bitlocker;     /* WPB_*: 0 none, "-FVE-FS-" at 3, To Go form (FAT OEM id with the FVE GUID at 0x1a8, or
                           libblkid's way: the offset at 440 pointing at "-FVE-FS-"), or only blkid said so */
    int  ntfs;          /* blkid TYPE=ntfs or "NTFS    " at offset 3 */
    int  hib, dirty;    /* -1 unknown, 0, 1 (NTFS only; a BitLocker volume stays -1, W1 covers it) */
    int  win_dir;       /* Windows/System32 seen through the probe mount: -1 unknown, 0, 1 */
    unsigned num;       /* partition number (sysfs) */
} WpPart;

typedef struct {
    int n;
    WpPart p[WP_MAX_PARTS];
    int windows;        /* the disk holds Windows, BitLocker, or an NTFS that couldn't be checked */
    unsigned warn;      /* WP_W1..WP_W4 */
} WpDisk;

/* Probes every partition of /sys/class/block/<disk>. 0, or -1 for a bad name or a disk sysfs doesn't know
 * (out is then empty, with no warnings). */
int winprobe_disk(const char *disk, int flags, WpDisk *out);
const WpPart *winprobe_find(const WpDisk *d, const char *part);

/* JSON fragments for install-disks (each begins with a comma). */
void winprobe_json_part(FILE *f, const WpPart *p);
void winprobe_json_disk(FILE *f, const WpDisk *d);

/* The plan's acknowledgements: '["W1","W3"]', 'W1,W3' or empty. -1 for an unknown id, a duplicate or junk. */
int winprobe_acks_parse(const char *s, unsigned *mask);
/* NULL when acks are exactly the disk's warnings, else "install.warningNotAcknowledged". */
const char *winprobe_acks_check(const WpDisk *d, const char *acks);

/* Pure pieces (tests). */
int winprobe_boot_sig(const unsigned char *b, size_t n);           /* WPS_* of a partition's first sector */
unsigned winprobe_warnings(const WpDisk *d, int uefi, int tpm);
int winprobe_volinfo_dirty(const char *text);                      /* 1 dirty, 0 clean, -1 can't tell */
unsigned long long winprobe_togo_meta(const unsigned char *b, size_t n); /* To Go metadata offset, 0 if none */

/* Test seams; never set in lord-server. root prefixes every path (/sys, /run/udev, /dev, /proc). The hook
 * replaces the real probe mount: it fills dir with a folder holding the volume and returns 0, or -1. */
typedef int (*WpMountHook)(const char *dev, const char *part, char *dir, size_t n);
typedef void (*WpUmountHook)(const char *dir);
void winprobe_set_root(const char *root);
void winprobe_set_mount_hook(WpMountHook m, WpUmountHook u);

#endif
