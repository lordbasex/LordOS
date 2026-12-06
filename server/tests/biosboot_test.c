/* biosboot_test.c — Legacy BIOS on a shared disk (AGENTS.md, exception E1): what GRUB i386-pc may
 * overwrite (sector 0's boot code and the bios_grub partition) is saved before, its partition-table
 * bytes are checked after, and a failure writes both back and proves them byte for byte. Runs on an
 * image file in a new scratch folder: no root, no device, nothing else is touched. */
#include "install/freepart.h"
#include "admin.h"

#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void admin_say(const char *kind, const char *fmt, ...) { (void)kind; (void)fmt; }
int admin_run(const char *const argv[]) { (void)argv; return 1; }
int admin_run_capture(const char *const argv[], char *out, size_t cap) { (void)argv; (void)cap; out[0] = 0; return 1; }

static int fails, checks;
#define T(c) do { checks++; if (!(c)) { fails++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

#define IMG_BYTES (16u << 20)
#define BOFF (1u << 20)                 /* the bios_grub partition: 2048..4095 */
#define BLEN (1u << 20)

static char dir[256], img[300];
static uint8_t orig[IMG_BYTES];

static void put(uint64_t off, const void *b, size_t n) {
    int fd = open(img, O_WRONLY);
    T(fd >= 0 && pwrite(fd, b, n, (off_t)off) == (ssize_t)n);
    if (fd >= 0) close(fd);
}
static int same_as_orig(void) {
    static uint8_t now[IMG_BYTES];
    int fd = open(img, O_RDONLY);
    if (fd < 0 || pread(fd, now, sizeof now, 0) != (ssize_t)sizeof now) { if (fd >= 0) close(fd); return 0; }
    close(fd);
    return !memcmp(now, orig, sizeof now);
}
static void fresh(void) {
    srand(7);
    for (size_t i = 0; i < sizeof orig; i++) orig[i] = (uint8_t)rand();
    orig[510] = 0x55; orig[511] = 0xaa; orig[446 + 4] = 0xee;            /* a protective MBR */
    int fd = open(img, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    T(fd >= 0 && write(fd, orig, sizeof orig) == (ssize_t)sizeof orig);
    if (fd >= 0) close(fd);
}

int main(void) {
    static FpBoot b;
    snprintf(dir, sizeof dir, "/tmp/biosboot-test.XXXXXX");
    if (!mkdtemp(dir)) { printf("biosboot-test: no scratch folder\n"); return 1; }
    snprintf(img, sizeof img, "%s/disk.img", dir);

    /* a GRUB that writes only what it may: boot code and bios_grub; the table bytes are kept */
    fresh();
    T(fp_boot_save(img, BOFF, BLEN, dir, &b) == 0 && b.active);
    { struct stat st; T(!stat(b.mbr_file, &st) && st.st_size == 512 && (st.st_mode & 0777) == 0600);
      T(!stat(b.bios_file, &st) && st.st_size == BLEN); }
    { uint8_t code[440]; memset(code, 0xeb, sizeof code); put(0, code, sizeof code);
      static uint8_t core[64 << 10]; memset(core, 0x47, sizeof core); put(BOFF, core, sizeof core); }
    T(fp_boot_table_kept(&b) == 0);
    T(!same_as_orig());
    /* a failure after it: both put back, proven, the copies gone */
    T(fp_boot_restore(&b) == 0 && !b.active);
    T(same_as_orig());
    T(access(b.mbr_file, F_OK) != 0);

    /* a GRUB that touched the partition table bytes: noticed, and put back */
    fresh();
    T(fp_boot_save(img, BOFF, BLEN, dir, &b) == 0);
    { uint8_t x = 0x99; put(450, &x, 1); }
    T(fp_boot_table_kept(&b) != 0);
    { uint8_t x = 0x00; put(510, &x, 1); }
    T(fp_boot_table_kept(&b) != 0);
    T(fp_boot_restore(&b) == 0 && same_as_orig());

    /* commit: GRUB's write stays, the copies go */
    fresh();
    T(fp_boot_save(img, BOFF, BLEN, dir, &b) == 0);
    char mf[128]; snprintf(mf, sizeof mf, "%s", b.mbr_file);
    { uint8_t code[440]; memset(code, 0x11, sizeof code); put(0, code, sizeof code); }
    fp_boot_commit(&b);
    T(!b.active && access(mf, F_OK) != 0 && !same_as_orig());
    T(fp_boot_restore(&b) == 0);                                        /* nothing pending: no-op */

    /* a restore that can't write: reported, and the saved files are kept for a manual restore */
    if (geteuid() != 0) {
        fresh();
        T(fp_boot_save(img, BOFF, BLEN, dir, &b) == 0);
        snprintf(mf, sizeof mf, "%s", b.mbr_file);
        chmod(img, 0400);
        T(fp_boot_restore(&b) != 0 && !b.active);
        T(access(mf, F_OK) == 0);
        chmod(img, 0600);
        unlink(mf);
        char bf[300]; snprintf(bf, sizeof bf, "%.200s/biosgrub-disk.img.bin", dir); unlink(bf);
    }

    /* what is refused before anything is read */
    T(fp_boot_save(img, BOFF, 0, dir, &b) != 0 && !b.active);
    T(fp_boot_save(img, BOFF, FSP_BIOS_MAX + 512, dir, &b) != 0);
    T(fp_boot_save(img, 0, BLEN, dir, &b) != 0);                        /* bios_grub over sector 0 */
    T(fp_boot_save("/nonexistent/disk", BOFF, BLEN, dir, &b) != 0);
    T(fp_boot_save(img, IMG_BYTES - 4096, BLEN, dir, &b) != 0);         /* past the end */
    T(fp_boot_table_kept(&b) != 0);                                     /* nothing saved: nothing proven */

    /* fp_dev_of_disk: whole device names in /proc/mounts and /proc/swaps lines (sdb is not sdba) */
    { char pt[40];
      T(fp_dev_of_disk("/dev/sdb1 /media/x ext4 rw 0 0\n", "sdb", pt, sizeof pt) && !strcmp(pt, "sdb1"));
      T(fp_dev_of_disk("/dev/sdb /mnt ext4 rw 0 0\n", "sdb", pt, sizeof pt) && !strcmp(pt, "sdb"));
      T(!fp_dev_of_disk("/dev/sdba1 /media/x ext4 rw 0 0\n", "sdb", pt, sizeof pt));
      T(!fp_dev_of_disk("/dev/sdb1x /media/x ext4 rw 0 0\n", "sdb", pt, sizeof pt));
      T(fp_dev_of_disk("/dev/nvme0n1p2 /boot vfat rw 0 0\n", "nvme0n1", pt, sizeof pt) && !strcmp(pt, "nvme0n1p2"));
      T(!fp_dev_of_disk("/dev/nvme0n10p2 /boot vfat rw 0 0\n", "nvme0n1", pt, sizeof pt));
      T(fp_dev_of_disk("/dev/sdb5\tpartition\t1048572\t0\t-2\n", "sdb", pt, sizeof pt) && !strcmp(pt, "sdb5"));
      T(!fp_dev_of_disk("/dev/mapper/ventoy /run/live/medium iso9660 ro 0 0\n", "sdb", pt, sizeof pt));
      T(!fp_dev_of_disk("sysfs /sys sysfs rw 0 0\n", "sdb", pt, sizeof pt)); }

    unlink(img);
    rmdir(dir);
    printf("biosboot-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
