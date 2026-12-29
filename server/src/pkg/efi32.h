/* efi32.h — is this a 64-bit computer whose firmware is a 32-bit EFI (some of 2006 to 2015, docs/ISO.md)? The one place
 * that decides it, for the installer (install/freepart.h fp_efi32) and for the package engine (resolve.c). */
#ifndef LORD_PKG_EFI32_H
#define LORD_PKG_EFI32_H

#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

/* 1 only when the kernel says exactly 32 in /sys/firmware/efi/fw_platform_size, on x86-64; 0 on every other computer,
 * whatever that file holds. root: NULL for this computer, or a made-up one (tests). */
static inline int efi32_firmware(const char *root) {
#if defined(__x86_64__)
    char p[512], b[8];
    int w = snprintf(p, sizeof p, "%s/sys/firmware/efi/fw_platform_size", root ? root : "");
    if (w < 0 || (size_t)w >= sizeof p) return 0;
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    ssize_t r = read(fd, b, sizeof b);
    close(fd);
    return (r == 2 || (r == 3 && b[2] == '\n')) && b[0] == '3' && b[1] == '2';
#else
    (void)root;
    return 0;
#endif
}

#endif
