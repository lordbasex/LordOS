/* efifallback.h — LordOS's copy of GRUB on the removable path EFI/BOOT of a shared EFI partition (approved by the
 * maintainer 2026-12-21).
 *
 * The installer's shared modes ("Beside what is there", and manual mode keeping an existing EFI partition) put GRUB in
 * EFI/LordOS and add a firmware entry. Firmware that forgets its entries (or a person who deletes ours) then finds no
 * boot loader: the firmware only looks at the removable path EFI/BOOT/BOOTX64.EFI (BOOTAA64.EFI on arm64). So:
 *
 *   - write: only when EFI/BOOT doesn't exist at all on that EFI partition (mkdir() itself decides: EEXIST, an empty
 *     folder or a file of that name, in any case on FAT, is another system's and nothing is written), a copy of
 *     EFI/LordOS's GRUB goes to EFI/BOOT/BOOT<arch>.EFI, and the marker EFI/BOOT/LORDOS.TXT records its SHA-256;
 *   - ours: the marker is a regular file of our format and the loader's SHA-256 is one it records. A marker beside a
 *     loader another system replaced is not ours, and neither is a folder without the marker;
 *   - refresh (after the package engine's dpkg runs, src/pkg/pkg.c): when it is ours and EFI/LordOS's GRUB changed
 *     (a GRUB update rewrote it), the copy follows; otherwise nothing is touched. Debian's own
 *     grub2/force_efi_extra_removable stays false there, since it would rewrite EFI/BOOT without asking whose it is;
 *   - remove (a failed install's undo): only when it is ours.
 *
 * Every function takes the EFI partition's mount point, so tests run on a plain folder. Files are written to a
 * temporary name, synced and renamed. A refresh first records both hashes in the marker, so a crash at any point
 * leaves the copy ours. */
#ifndef LORD_PKG_EFIFALLBACK_H
#define LORD_PKG_EFIFALLBACK_H

#if defined(__x86_64__)
#define EFIFB_LOADER "BOOTX64.EFI"
#define EFIFB_GRUB   "grubx64.efi"
#elif defined(__aarch64__)
#define EFIFB_LOADER "BOOTAA64.EFI"
#define EFIFB_GRUB   "grubaa64.efi"
#else
#define EFIFB_LOADER "BOOT.EFI"
#define EFIFB_GRUB   "grub.efi"
#endif
/* a 64-bit computer with a 32-bit EFI (install/freepart.h fp_efi32) starts these instead; the source's name says which */
#define EFIFB_LOADER_IA32 "BOOTIA32.EFI"
#define EFIFB_GRUB_IA32   "grubia32.efi"
#define EFIFB_DIR     "EFI/BOOT"
#define EFIFB_MARKER  "LORDOS.TXT"
#define EFIFB_SOURCE  "EFI/LordOS/" EFIFB_GRUB       /* freepart.h FP_BOOT_FOLDER; Debian's grub-install writes the same */
#define EFIFB_SOURCE_IA32 "EFI/LordOS/" EFIFB_GRUB_IA32
#define EFIFB_ESP     "/boot/efi"                    /* an installed system's EFI partition */

typedef enum { EFIFB_ABSENT, EFIFB_OURS, EFIFB_OTHER } EfifbState;

/* What EFI/BOOT on the EFI partition mounted at esp is. */
EfifbState efifb_state(const char *esp);
/* Copies esp/src (relative, EFIFB_SOURCE or EFIFB_SOURCE_IA32) to the removable path when EFI/BOOT doesn't exist: to
 * EFIFB_LOADER, or to EFIFB_LOADER_IA32 for the 32-bit one.
 * 0 written; 1 not written, EFI/BOOT exists (left as it was); -1 failed (what it made is removed again). */
int efifb_write(const char *esp, const char *src);
/* Brings our copy in line with esp/src. 0 refreshed; 1 nothing to do (not ours, already the same, no src); -1 failed
 * (the copy left is still ours, the old or the new one). */
int efifb_refresh(const char *esp, const char *src);
/* Is EFI/BOOT ours with the loader named after src (efifb_state doesn't say which one)? The copy may be an older one. */
int efifb_ours(const char *esp, const char *src);
/* Is esp/src's GRUB what the computer finds in EFI/BOOT: our marked copy, under src's own name, the same as src now? */
int efifb_has(const char *esp, const char *src);
/* The package engine's step after dpkg: our copy follows EFI/LordOS's GRUB, the native one or, on a computer with a 32-bit
 * EFI (only there does it exist), the 32-bit one. As efifb_refresh. */
int efifb_follow(const char *esp);
/* Removes EFI/BOOT when it is ours and holds nothing else. 0 removed, 1 left (not ours, or other files in it). */
int efifb_remove(const char *esp);

#endif
