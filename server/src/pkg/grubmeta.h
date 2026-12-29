/* grubmeta.h — GRUB's firmware package on an installed system (0.8.10, approved by the maintainer 2026-12-06).
 *
 * The live ISO carries GRUB's binaries for both firmwares (grub-pc-bin, grub-efi-amd64-bin) and the installer writes the
 * boot loader itself. Without Debian's grub-pc or grub-efi-amd64, a GRUB security update replaced /usr/lib/grub but
 * never the boot loader on the disk. So the installed system gets exactly one of them, for the firmware it was
 * installed with (never both: they conflict), with debconf answers that keep the installer's choices:
 *
 *   grub-pc         grub-pc/install_devices = the boot disk by its /dev/disk/by-id name (a /dev/sdX name can change)
 *   grub-efi-*      (grub-efi-ia32 on a 64-bit computer whose firmware is 32-bit) grub2/update_nvram = false (the installer made, or chose not to make, the firmware entry) and
 *                   grub2/force_efi_extra_removable = whether the installer gave GRUB the whole removable path EFI/BOOT
 *                   (a disk LordOS had alone, or an EFI partition it formatted), never on a shared EFI partition: there
 *                   LordOS's marked copy (efifallback.h, only where EFI/BOOT didn't exist) is refreshed by the package
 *                   engine while it is ours, and another system's EFI/BOOT is never rewritten
 *
 * The installer installs the package from the copies the ISO keeps in GRUBMETA_DEB_DIR (install.c); a system installed
 * before 0.8.10 gets it from migration 014 (packaging/migrations/014-0.8.10-grub-meta.sh), which writes the answers and
 * names the package in GRUBMETA_WANT, and the engine's next upgrade installs it (pkg.c pkg_act_upgrade). */
#ifndef LORD_PKG_GRUBMETA_H
#define LORD_PKG_GRUBMETA_H

#include <stddef.h>

#define GRUBMETA_DEB_DIR "/usr/lib/lordos/installer/grub"   /* on the live ISO (tools/iso/build.sh) */
#define GRUBMETA_WANT    "/var/lib/lordos/grub-meta.want"    /* written by migration 014, root only */

/* What the installer adds only on a 64-bit computer with a 32-bit EFI: the boot loader's own files, before grub-install.
 * Their .deb files wait in GRUBMETA_DEB_DIR beside the others; no other computer gets them. */
#define GRUBMETA_IA32      "grub-efi-ia32"
#define GRUBMETA_IA32_BIN  "grub-efi-ia32-bin"
#define GRUBMETA_IA32_RAW  "grub-efi-ia32-unsigned"

/* The package for the firmware: efi 1 → grub-efi-amd64 / grub-efi-arm64; efi 32 (x86-64 only, fp_efi32) → grub-efi-ia32;
 * efi 0 → grub-pc (x86-64), NULL elsewhere. */
const char *grubmeta_pkg(int efi);
/* Is name grub-pc, grub-efi-amd64 or grub-efi-arm64 (and nothing else)? What migration 014 may ask for: never
 * grub-efi-ia32, which only the installer installs. */
int grubmeta_name_ok(const char *name);
/* Every package that is a firmware's GRUB, one by one (they conflict: a system has one at most); NULL past the last.
 * When one is installed, whatever GRUBMETA_WANT asks for is dropped. */
const char *grubmeta_firmware_pkg(int i);
/* The /dev/disk/by-id name of the whole disk "sda" (or "nvme0n1"): a link in byid (normally /dev/disk/by-id) without
 * "-part" that resolves to /dev/<disk>; ata-, nvme-, scsi-, virtio-, usb-, mmc- names first, then the rest (wwn-,
 * nvme-eui.). out gets "/dev/disk/by-id/<name>". 0 found, -1 none. */
int grubmeta_disk_id(const char *byid, const char *disk, char *out, size_t n);
/* The debconf selections for pkg (debconf-set-selections' format). disk_id: grub-pc only; removable: grub-efi only.
 * Returns the length, or -1 if it doesn't fit or the arguments are wrong. */
int grubmeta_seed(char *buf, size_t n, const char *pkg, const char *disk_id, int removable);
/* The package GRUBMETA_WANT (path) names: a regular file owned by root, not writable by others, at most 64 bytes, one
 * allowed name. 0 and out filled, -1 otherwise. */
int grubmeta_read_want(const char *path, char *out, size_t n);

#endif
