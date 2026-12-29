/* grubmeta.c — GRUB's firmware package on an installed system (grubmeta.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "grubmeta.h"

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__x86_64__)
#define GRUBMETA_EFI_PKG "grub-efi-amd64"
#elif defined(__aarch64__)
#define GRUBMETA_EFI_PKG "grub-efi-arm64"
#else
#define GRUBMETA_EFI_PKG NULL
#endif

const char *grubmeta_pkg(int efi) {
#if defined(__x86_64__)
    return efi == 32 ? GRUBMETA_IA32 : efi ? GRUBMETA_EFI_PKG : "grub-pc";
#else
    return efi ? GRUBMETA_EFI_PKG : NULL;
#endif
}

int grubmeta_name_ok(const char *name) {
    return name && (!strcmp(name, "grub-pc") || !strcmp(name, "grub-efi-amd64") || !strcmp(name, "grub-efi-arm64"));
}

const char *grubmeta_firmware_pkg(int i) {
    static const char *const all[] = { "grub-pc", "grub-efi-amd64", "grub-efi-arm64", GRUBMETA_IA32 };
    return i >= 0 && i < (int)(sizeof all / sizeof *all) ? all[i] : NULL;
}

static int prefix_rank(const char *name) {
    static const char *const pre[] = { "ata-", "nvme-", "scsi-", "virtio-", "usb-", "mmc-" };
    if (!strncmp(name, "nvme-eui.", 9) || !strncmp(name, "nvme-nvme.", 10)) return 6;
    for (int i = 0; i < 6; i++) if (!strncmp(name, pre[i], strlen(pre[i]))) return i;
    return 7;
}

int grubmeta_disk_id(const char *byid, const char *disk, char *out, size_t n) {
    if (!byid || !disk || !*disk || strchr(disk, '/') || !out || !n) return -1;
    DIR *d = opendir(byid);
    if (!d) return -1;
    char best[NAME_MAX + 1] = "";
    int rank = 99;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.' || strstr(e->d_name, "-part")) continue;
        char p[PATH_MAX], t[PATH_MAX];
        if (snprintf(p, sizeof p, "%s/%s", byid, e->d_name) >= (int)sizeof p) continue;
        ssize_t l = readlink(p, t, sizeof t - 1);
        if (l <= 0) continue;
        t[l] = 0;
        const char *b = strrchr(t, '/');
        b = b ? b + 1 : t;
        if (strcmp(b, disk)) continue;
        int r = prefix_rank(e->d_name);
        /* the same rank: the shorter, then the first in byte order, so the answer doesn't depend on readdir's order */
        if (r < rank || (r == rank && (strlen(e->d_name) < strlen(best) ||
                                       (strlen(e->d_name) == strlen(best) && strcmp(e->d_name, best) < 0)))) {
            rank = r;
            snprintf(best, sizeof best, "%s", e->d_name);
        }
    }
    closedir(d);
    if (!best[0]) return -1;
    return snprintf(out, n, "/dev/disk/by-id/%s", best) < (int)n ? 0 : -1;
}

static int safe_value(const char *s) {
    for (; s && *s; s++) if ((unsigned char)*s <= ' ' || *s == '\\' || *s == ',') return 0;
    return 1;
}

int grubmeta_seed(char *buf, size_t n, const char *pkg, const char *disk_id, int removable) {
    if (!pkg || (!grubmeta_name_ok(pkg) && strcmp(pkg, GRUBMETA_IA32)) || !buf || !n) return -1;
    int w;
    if (!strcmp(pkg, "grub-pc")) {
        if (!disk_id || strncmp(disk_id, "/dev/disk/by-id/", 16) || !safe_value(disk_id)) return -1;
        w = snprintf(buf, n, "grub-pc grub-pc/install_devices multiselect %s\n"
                             "grub-pc grub-pc/install_devices_empty boolean false\n", disk_id);
    } else {
        w = snprintf(buf, n, "%s grub2/update_nvram boolean false\n"
                             "%s grub2/force_efi_extra_removable boolean %s\n", pkg, pkg, removable ? "true" : "false");
    }
    return w > 0 && (size_t)w < n ? w : -1;
}

int grubmeta_read_want(const char *path, char *out, size_t n) {
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    char b[65];
    ssize_t r = -1;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == 0 && !(st.st_mode & 022) && st.st_size <= 64)
        r = read(fd, b, sizeof b - 1);
    close(fd);
    if (r <= 0) return -1;
    b[r] = 0;
    b[strcspn(b, "\n")] = 0;
    if (!grubmeta_name_ok(b) || strlen(b) >= n) return -1;
    memcpy(out, b, strlen(b) + 1);
    return 0;
}
