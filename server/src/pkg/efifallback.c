/* efifallback.c — LordOS's copy of GRUB on the removable path of a shared EFI partition (efifallback.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "efifallback.h"
#include "crypto.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MARK_HEAD  "LordOS removable-path fallback (a copy of EFI/LordOS's GRUB)\n"
#define MARK_MAX   512
#define LOADER_MAX (64u << 20)          /* a GRUB image is a few MiB */
#define TMP_LOADER "LORDOS.NEW"
#define TMP_MARKER "LORDOS.TMP"

/* the removable path's name for the GRUB src */
static const char *loader_of(const char *src) {
    const char *b = strrchr(src, '/');
    return strcmp(b ? b + 1 : src, EFIFB_GRUB_IA32) ? EFIFB_LOADER : EFIFB_LOADER_IA32;
}

static int open_dir(int at, const char *path) {
    return openat(at, path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}

/* SHA-256 of the regular file at/name. 0 ok. */
static int hash_file(int at, const char *name, uint8_t out[32]) {
    int fd = openat(at, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || (unsigned long long)st.st_size > LOADER_MAX) { close(fd); return -1; }
    Sha256 s;
    sha256_init(&s);
    char buf[65536];
    ssize_t r;
    while ((r = read(fd, buf, sizeof buf)) > 0) sha256_update(&s, buf, (size_t)r);
    close(fd);
    if (r < 0) return -1;
    sha256_final(&s, out);
    return 0;
}

/* The hashes the marker in the open EFI/BOOT records (1 or 2). 0 when it is no marker of ours. */
static int read_marker(int boot, uint8_t h[2][32]) {
    int fd = openat(boot, EFIFB_MARKER, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return 0;
    struct stat st;
    char b[MARK_MAX + 1];
    ssize_t r = -1;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size <= MARK_MAX) r = read(fd, b, MARK_MAX);
    close(fd);
    if (r <= 0) return 0;
    b[r] = 0;
    size_t hl = strlen(MARK_HEAD);
    if (strncmp(b, MARK_HEAD, hl)) return 0;
    int n = 0;
    for (char *p = b + hl; *p;) {
        char *nl = strchr(p, '\n');
        if (!nl || n == 2 || nl - p != 7 + 64 || strncmp(p, "sha256 ", 7)) return 0;
        *nl = 0;
        if (hex_decode(p + 7, h[n], 32)) return 0;
        n++;
        p = nl + 1;
    }
    return n;
}

static int sync_rename(int dir, int fd, const char *tmp, const char *name) {
    int bad = fsync(fd);
    if (close(fd)) bad = -1;
    if (bad || renameat(dir, tmp, dir, name)) { unlinkat(dir, tmp, 0); return -1; }
    fsync(dir);
    return 0;
}

static int write_marker(int boot, const uint8_t *a, const uint8_t *b) {
    char txt[MARK_MAX], hx[65];
    int w = snprintf(txt, sizeof txt, "%s", MARK_HEAD);
    hex_encode(a, 32, hx);
    w += snprintf(txt + w, sizeof txt - (size_t)w, "sha256 %s\n", hx);
    if (b) { hex_encode(b, 32, hx); w += snprintf(txt + w, sizeof txt - (size_t)w, "sha256 %s\n", hx); }
    int fd = openat(boot, TMP_MARKER, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) return -1;
    if (write(fd, txt, (size_t)w) != w) { close(fd); unlinkat(boot, TMP_MARKER, 0); return -1; }
    return sync_rename(boot, fd, TMP_MARKER, EFIFB_MARKER);
}

/* Copies the regular file esp/src to boot/loader_of(src) (through a temporary name); its hash in h. */
static int copy_loader(int esp, const char *src, int boot, uint8_t h[32]) {
    int in = openat(esp, src, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (in < 0) return -1;
    struct stat st;
    if (fstat(in, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || (unsigned long long)st.st_size > LOADER_MAX) { close(in); return -1; }
    int out = openat(boot, TMP_LOADER, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (out < 0) { close(in); return -1; }
    Sha256 s;
    sha256_init(&s);
    char buf[65536];
    ssize_t r;
    int bad = 0;
    while (!bad && (r = read(in, buf, sizeof buf)) > 0) {
        sha256_update(&s, buf, (size_t)r);
        for (ssize_t o = 0; o < r;) {
            ssize_t w = write(out, buf + o, (size_t)(r - o));
            if (w <= 0) { bad = 1; break; }
            o += w;
        }
    }
    if (r < 0) bad = 1;
    close(in);
    if (bad) { close(out); unlinkat(boot, TMP_LOADER, 0); return -1; }
    sha256_final(&s, h);
    return sync_rename(boot, out, TMP_LOADER, loader_of(src));
}

/* Is the open EFI/BOOT ours, with that loader? cur gets the loader's hash. */
static int is_ours(int boot, const char *loader, uint8_t cur[32]) {
    uint8_t h[2][32];
    int n = read_marker(boot, h);
    if (!n || hash_file(boot, loader, cur)) return 0;
    for (int i = 0; i < n; i++) if (!memcmp(h[i], cur, 32)) return 1;
    return 0;
}

/* The loader of ours in the open EFI/BOOT, NULL when it isn't ours */
static const char *our_loader(int boot, uint8_t cur[32]) {
    return is_ours(boot, EFIFB_LOADER, cur) ? EFIFB_LOADER : is_ours(boot, EFIFB_LOADER_IA32, cur) ? EFIFB_LOADER_IA32 : NULL;
}

EfifbState efifb_state(const char *esp) {
    int e = open_dir(AT_FDCWD, esp);
    if (e < 0) return EFIFB_OTHER;
    struct stat st;
    if (fstatat(e, EFIFB_DIR, &st, AT_SYMLINK_NOFOLLOW)) { int gone = errno == ENOENT; close(e); return gone ? EFIFB_ABSENT : EFIFB_OTHER; }
    int b = open_dir(e, EFIFB_DIR);
    close(e);
    if (b < 0) return EFIFB_OTHER;
    uint8_t cur[32];
    int ours = our_loader(b, cur) != NULL;
    close(b);
    return ours ? EFIFB_OURS : EFIFB_OTHER;
}

int efifb_write(const char *esp, const char *src) {
    int e = open_dir(AT_FDCWD, esp);
    if (e < 0) return -1;
    int efi = open_dir(e, "EFI");
    if (efi < 0) { close(e); return -1; }
    /* the one test: a folder another system left (even empty, in any case) makes this fail with EEXIST */
    if (mkdirat(efi, "BOOT", 0755)) { int ex = errno == EEXIST; close(efi); close(e); return ex ? 1 : -1; }
    int b = open_dir(efi, "BOOT");
    uint8_t h[32];
    int bad = b < 0 || copy_loader(e, src, b, h) || write_marker(b, h, NULL);
    if (bad) {
        if (b >= 0) { unlinkat(b, loader_of(src), 0); unlinkat(b, EFIFB_MARKER, 0); close(b); }
        unlinkat(efi, "BOOT", AT_REMOVEDIR);
        b = -1;
    }
    if (b >= 0) close(b);
    fsync(efi);
    close(efi);
    close(e);
    return bad ? -1 : 0;
}

int efifb_refresh(const char *esp, const char *src) {
    int e = open_dir(AT_FDCWD, esp);
    if (e < 0) return 1;
    int b = open_dir(e, EFIFB_DIR);
    uint8_t cur[32], want[32], got[32];
    int rc = 1;
    if (b >= 0 && is_ours(b, loader_of(src), cur) && !hash_file(e, src, want) && memcmp(cur, want, 32)) {
        rc = -1;
        /* both hashes first: whichever loader a crash leaves is still ours */
        if (!write_marker(b, cur, want) && !copy_loader(e, src, b, got))
            rc = write_marker(b, got, NULL) ? -1 : 0;
    }
    if (b >= 0) close(b);
    close(e);
    return rc;
}

int efifb_ours(const char *esp, const char *src) {
    int e = open_dir(AT_FDCWD, esp);
    if (e < 0) return 0;
    int b = open_dir(e, EFIFB_DIR);
    uint8_t cur[32];
    int ours = b >= 0 && is_ours(b, loader_of(src), cur);
    if (b >= 0) close(b);
    close(e);
    return ours;
}

int efifb_has(const char *esp, const char *src) {
    int e = open_dir(AT_FDCWD, esp);
    if (e < 0) return 0;
    int b = open_dir(e, EFIFB_DIR);
    uint8_t cur[32], want[32];
    int has = b >= 0 && is_ours(b, loader_of(src), cur) && !hash_file(e, src, want) && !memcmp(cur, want, 32);
    if (b >= 0) close(b);
    close(e);
    return has;
}

int efifb_follow(const char *esp) {
    int r = efifb_refresh(esp, EFIFB_SOURCE);
#if defined(__x86_64__)
    if (r > 0) r = efifb_refresh(esp, EFIFB_SOURCE_IA32);
#endif
    return r;
}

int efifb_remove(const char *esp) {
    int e = open_dir(AT_FDCWD, esp);
    if (e < 0) return 1;
    int b = open_dir(e, EFIFB_DIR);
    uint8_t cur[32];
    int rc = 1;
    const char *mine = b >= 0 ? our_loader(b, cur) : NULL;
    if (mine) {
        int dup_fd = dup(b), others = 0;
        DIR *d = dup_fd >= 0 ? fdopendir(dup_fd) : NULL;
        struct dirent *x;
        while (d && (x = readdir(d)))
            if (strcmp(x->d_name, ".") && strcmp(x->d_name, "..") && strcasecmp(x->d_name, mine) && strcasecmp(x->d_name, EFIFB_MARKER)) others = 1;
        if (d) closedir(d); else if (dup_fd >= 0) close(dup_fd);
        if (d && !others && !unlinkat(b, mine, 0) && !unlinkat(b, EFIFB_MARKER, 0) && !unlinkat(e, EFIFB_DIR, AT_REMOVEDIR)) rc = 0;
    }
    if (b >= 0) close(b);
    close(e);
    return rc;
}
