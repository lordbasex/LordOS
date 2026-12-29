/* grubmeta_test.c — GRUB's firmware package choices (src/pkg/grubmeta.c): the package per firmware, the boot disk's
 * /dev/disk/by-id name, the debconf answers and the migration's request file. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../src/pkg/grubmeta.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int ok, bad;
#define CHECK(c, what) do { if (c) ok++; else { bad++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static void link_to(const char *dir, const char *name, const char *target) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    if (symlink(target, p)) perror(p);
}

int main(void) {
    char dir[] = "/tmp/grubmeta-test-XXXXXX";
    if (!mkdtemp(dir)) return 2;
#if defined(__x86_64__)
    CHECK(!strcmp(grubmeta_pkg(0), "grub-pc") && !strcmp(grubmeta_pkg(1), "grub-efi-amd64"), "amd64 packages");
    CHECK(!strcmp(grubmeta_pkg(32), "grub-efi-ia32"), "a 64-bit computer with a 32-bit EFI");
#elif defined(__aarch64__)
    CHECK(!grubmeta_pkg(0) && !strcmp(grubmeta_pkg(1), "grub-efi-arm64"), "arm64 packages");
    CHECK(!strcmp(grubmeta_pkg(32), "grub-efi-arm64"), "arm64 has no 32-bit EFI");
#endif
    CHECK(grubmeta_name_ok("grub-pc") && grubmeta_name_ok("grub-efi-amd64") && grubmeta_name_ok("grub-efi-arm64"), "allowed names");
    CHECK(!grubmeta_name_ok("grub-pc ") && !grubmeta_name_ok("grub-efi") && !grubmeta_name_ok("bash") && !grubmeta_name_ok(NULL), "other names refused");
    CHECK(!grubmeta_name_ok("grub-efi-ia32") && !grubmeta_name_ok("grub-efi-ia32-bin"), "the migration's request can't name the 32-bit loader");

    /* by-id: the whole disk's best name, never a partition's or another disk's */
    link_to(dir, "wwn-0x5000c500a1b2c3d4", "../../sda");
    link_to(dir, "ata-WDC_WD10EZEX_WD-ABC123", "../../sda");
    link_to(dir, "ata-WDC_WD10EZEX_WD-ABC123-part1", "../../sda1");
    link_to(dir, "ata-Other_disk_XYZ", "../../sdb");
    link_to(dir, "nvme-eui.0025385b71b0a1b2", "../../nvme0n1");
    link_to(dir, "nvme-Samsung_SSD_970_S1", "../../nvme0n1");
    link_to(dir, "scsi-0QEMU_QEMU_HARDDISK_drive-scsi0", "../../sdc");
    char out[512];
    CHECK(!grubmeta_disk_id(dir, "sda", out, sizeof out) && !strcmp(out, "/dev/disk/by-id/ata-WDC_WD10EZEX_WD-ABC123"), "sda: the ata- name");
    CHECK(!grubmeta_disk_id(dir, "nvme0n1", out, sizeof out) && !strcmp(out, "/dev/disk/by-id/nvme-Samsung_SSD_970_S1"), "nvme: the model name before eui");
    CHECK(!grubmeta_disk_id(dir, "sdc", out, sizeof out) && !strcmp(out, "/dev/disk/by-id/scsi-0QEMU_QEMU_HARDDISK_drive-scsi0"), "Proxmox scsi disk");
    CHECK(grubmeta_disk_id(dir, "sdd", out, sizeof out) == -1, "a disk without a by-id name");
    CHECK(grubmeta_disk_id(dir, "sda1", out, sizeof out) == -1, "a partition is never answered");
    CHECK(grubmeta_disk_id(dir, "../sda", out, sizeof out) == -1, "a path is refused");
    CHECK(grubmeta_disk_id(dir, "sda", out, 10) == -1, "too small");

    /* any firmware's GRUB package installed drops the request of migration 014, the 32-bit EFI's too */
    { int n = 0, ia32 = 0, both[2] = { 0, 0 };
      const char *g;
      for (; (g = grubmeta_firmware_pkg(n)); n++) {
          if (!strcmp(g, GRUBMETA_IA32)) ia32++;
          for (int e = 0; e < 2; e++) if (grubmeta_pkg(e) && !strcmp(g, grubmeta_pkg(e))) both[e]++;
          CHECK(grubmeta_name_ok(g) == !!strcmp(g, GRUBMETA_IA32), "only the installer's isn't one the migration may ask for");
      }
      CHECK(n == 4 && ia32 == 1 && both[1] == 1 && both[0] == (grubmeta_pkg(0) != NULL) && !grubmeta_firmware_pkg(-1), "every firmware's GRUB package, once each"); }

    /* the debconf answers */
    char s[512];
    CHECK(grubmeta_seed(s, sizeof s, "grub-pc", "/dev/disk/by-id/ata-WDC_WD10EZEX_WD-ABC123", 0) > 0 &&
          !strcmp(s, "grub-pc grub-pc/install_devices multiselect /dev/disk/by-id/ata-WDC_WD10EZEX_WD-ABC123\n"
                     "grub-pc grub-pc/install_devices_empty boolean false\n"), "grub-pc answers");
    CHECK(grubmeta_seed(s, sizeof s, "grub-pc", "/dev/sda", 0) == -1, "grub-pc needs a by-id name");
    CHECK(grubmeta_seed(s, sizeof s, "grub-pc", "/dev/disk/by-id/a b", 0) == -1, "no space in the device");
    CHECK(grubmeta_seed(s, sizeof s, "grub-pc", "/dev/disk/by-id/a,b", 0) == -1, "no second device");
    CHECK(grubmeta_seed(s, sizeof s, "grub-pc", NULL, 0) == -1, "grub-pc without a disk");
    CHECK(grubmeta_seed(s, sizeof s, "grub-efi-amd64", NULL, 1) > 0 &&
          !strcmp(s, "grub-efi-amd64 grub2/update_nvram boolean false\ngrub-efi-amd64 grub2/force_efi_extra_removable boolean true\n"),
          "grub-efi answers, removable path");
    CHECK(grubmeta_seed(s, sizeof s, "grub-efi-amd64", NULL, 0) > 0 && strstr(s, "force_efi_extra_removable boolean false"), "shared EFI partition: no removable path");
    CHECK(grubmeta_seed(s, sizeof s, "grub-efi-ia32", NULL, 1) > 0 &&
          !strcmp(s, "grub-efi-ia32 grub2/update_nvram boolean false\ngrub-efi-ia32 grub2/force_efi_extra_removable boolean true\n"),
          "grub-efi-ia32's answers");
    CHECK(grubmeta_seed(s, sizeof s, "shim-signed", NULL, 0) == -1 && grubmeta_seed(s, sizeof s, "grub-efi-ia32-bin", NULL, 0) == -1 &&
          grubmeta_seed(s, sizeof s, NULL, NULL, 0) == -1, "only those packages");
    CHECK(grubmeta_seed(s, 20, "grub-efi-amd64", NULL, 0) == -1, "too small");

    /* the request file: one allowed name, root's only (a test running as a person always gets -1) */
    char w[600], name[32];
    snprintf(w, sizeof w, "%s/want", dir);
    int fd = open(w, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) { if (write(fd, "grub-pc\n", 8) != 8) bad++; close(fd); }
    int r = grubmeta_read_want(w, name, sizeof name);
    if (geteuid() == 0) CHECK(r == 0 && !strcmp(name, "grub-pc"), "root's request file read");
    else CHECK(r == -1, "a request file not owned by root is ignored");
    CHECK(grubmeta_read_want("/nonexistent/grub-meta.want", name, sizeof name) == -1, "no file");
    char l[600];
    snprintf(l, sizeof l, "%s/link", dir);
    if (symlink(w, l)) perror(l);
    CHECK(grubmeta_read_want(l, name, sizeof name) == -1, "a symlink is refused");

    char cmd[700];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd)) bad++;
    printf("grubmeta-test: %d ok, %d failed\n", ok, bad);
    return bad ? 1 : 0;
}
