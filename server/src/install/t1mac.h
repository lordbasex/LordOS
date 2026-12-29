/* t1mac.h — the MacBook Pros with Apple's T1 chip (docs/ISO.md, "MacBook Pros with a T1 chip").
 *
 * The Touch Bar (with Escape and F1-F12), the camera, the light sensor and Touch ID of these four models hang from
 * that chip, and it has no system of its own to start from: it starts from EFI/APPLE/EMBEDDEDOS/combined.memboot
 * on the disk's EFI partition. An install that erases that partition turns all of them off until macOS is installed
 * again and started once, so install-run asks for an acknowledgement of its own first (apple_efi_check, install.c). */
#ifndef LORD_T1MAC_H
#define LORD_T1MAC_H

/* 1 if <root>/sys/class/dmi/id says "Apple Inc." and exactly MacBookPro13,2, 13,3, 14,2 or 14,3 (root NULL or "" =
 * this computer). Anything else, a missing file included, is 0: the installer then behaves as on any computer. */
int t1mac(const char *root);

#endif
