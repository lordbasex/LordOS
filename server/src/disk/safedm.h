/* safedm.h — what an open safe is called in the kernel (docs/ENCRYPTED-DISKS.md 16.12), shared by the root side
 * (safe_admin.c, fstool.c) and by lord-server, which reads the open ones from /sys and never asks root for them
 * (safe/safelist.c). Pure and header only.
 *
 *   name   lordos-safe-<major>.<minor>.<inode>            of the safe's FILE: opening the same file twice asks for the same
 *                                                         name, which the kernel refuses (no race and no lock file)
 *   uuid   LORDSAFE-<uid>-<major>.<minor>.<inode>         whose it is: safe-close only finds the caller's own
 *
 * and after either, "+<1-9>" when an earlier mapping of that file is still there without its key: a safe closed at sign-out while a
 * program had a file open (safe_end.c). The same file is never open twice: the lock of its owner and that list see to it.
 *
 * A safe whose file grows has one more mapping under that one, with no key and no data (safe_grow.c): lordos-safein-<…> and LORDSAFEIN-<uid>-<…>. It
 * is never taken for a safe: neither begins like a safe's.
 *
 * Neither says what the safe is called: every user of the computer can read them. */
#ifndef LORD_DISK_SAFEDM_H
#define LORD_DISK_SAFEDM_H

#include <unistd.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SAFEDM_UUID "LORDSAFE-"
#define SAFE_OPEN_MAX 8                 /* open at once, for one user */
#define SAFE_SECTOR_SIZE 4096u
#define SAFE_KEY_BYTES 64
#define SAFEDM_IN_UUID "LORDSAFEIN-"
#define SAFE_GROW_MAX (1ull << 46)      /* 64 TiB: vault/luks2.h L2_GROW_MAX */

typedef struct { unsigned maj, min; uint64_t ino; } SafeId;

#define SAFE_GEN_MAX 9          /* ('+' is one of the few signs that dmsetup, and so udev's rules, take in a name) */
static inline void safedm_gen(int gen, char out[4]) { out[0] = 0; if (gen > 0 && gen <= SAFE_GEN_MAX) { out[0] = '+'; out[1] = (char)('0' + gen); out[2] = 0; } }
static inline void safedm_name(const SafeId *s, int gen, char *out, size_t n) {
    char g[4];
    safedm_gen(gen, g);
    snprintf(out, n, "lordos-safe-%u.%u.%llu%s", s->maj, s->min, (unsigned long long)s->ino, g);
}
static inline void safedm_uuid(const SafeId *s, int gen, unsigned uid, char *out, size_t n) {
    char g[4];
    safedm_gen(gen, g);
    snprintf(out, n, SAFEDM_UUID "%u-%u.%u.%llu%s", uid, s->maj, s->min, (unsigned long long)s->ino, g);
}
static inline void safedm_in_name(const SafeId *s, int gen, char *out, size_t n) {
    char g[4];
    safedm_gen(gen, g);
    snprintf(out, n, "lordos-safein-%u.%u.%llu%s", s->maj, s->min, (unsigned long long)s->ino, g);
}
static inline void safedm_in_uuid(const SafeId *s, int gen, unsigned uid, char *out, size_t n) {
    char g[4];
    safedm_gen(gen, g);
    snprintf(out, n, SAFEDM_IN_UUID "%u-%u.%u.%llu%s", uid, s->maj, s->min, (unsigned long long)s->ino, g);
}
static inline int safedm_same(const SafeId *a, const SafeId *b) { return a->maj == b->maj && a->min == b->min && a->ino == b->ino; }

/* digits only, no sign, no leading zeros, up to max; the character after it, or NULL */
static inline const char *safedm_num(const char *p, uint64_t max, uint64_t *v) {
    const char *b = p;
    uint64_t x = 0;
    for (; *p >= '0' && *p <= '9'; p++) {
        unsigned d = (unsigned)(*p - '0');
        if (x > (max - d) / 10) return NULL;
        x = x * 10 + d;
    }
    if (p == b || (*b == '0' && p - b > 1)) return NULL;
    *v = x;
    return p;
}

/* "<major>.<minor>.<inode>", and nothing else: 0 */
static inline int safedm_id(const char *s, SafeId *o) {
    uint64_t a, b, c;
    if (!(s = safedm_num(s, 0xfffff, &a)) || *s++ != '.' || !(s = safedm_num(s, 0xfffff, &b)) || *s++ != '.' ||
        !(s = safedm_num(s, UINT64_MAX, &c)) || *s || !c) return -1;
    o->maj = (unsigned)a; o->min = (unsigned)b; o->ino = c;
    return 0;
}
/* a mapping's uuid: 0 and whose and which when it is a safe's (gen may be NULL) */
static inline int safedm_parse(const char *uuid, unsigned *uid, SafeId *o, int *gen) {
    uint64_t u;
    char t[96];
    size_t l = strlen(uuid);
    int g = l > 2 && uuid[l - 2] == '+' && uuid[l - 1] >= '1' && uuid[l - 1] <= '0' + SAFE_GEN_MAX ? uuid[l - 1] - '0' : 0;
    if (g) l -= 2;
    if (l >= sizeof t) return -1;
    memcpy(t, uuid, l);
    t[l] = 0;
    uuid = t;
    if (gen) *gen = g;
    if (strncmp(uuid, SAFEDM_UUID, sizeof SAFEDM_UUID - 1)) return -1;
    const char *p = safedm_num(uuid + sizeof SAFEDM_UUID - 1, UINT32_MAX, &u);
    if (!p || *p++ != '-' || safedm_id(p, o)) return -1;
    *uid = (unsigned)u;
    return 0;
}

/* the two numbers root is given, against the file's real size: whole sectors, after both header copies (the format's
 * smallest: 2 x 16 KiB), room for a file system, and inside the file */
static inline int safedm_range_ok(uint64_t off, uint64_t len, uint64_t size) {
    return !(off % SAFE_SECTOR_SIZE) && !(len % SAFE_SECTOR_SIZE) && off >= 32768 && len >= (1u << 20) && off < size && len <= size - off;
}

/* how large it may get, which is written in a file anybody can edit: 0 it doesn't grow; else whole sectors, no less than there is, and no
 * more than any safe gets */
static inline int safedm_max_ok(uint64_t max, uint64_t len) { return !max || (!(max % SAFE_SECTOR_SIZE) && max >= len && max <= SAFE_GROW_MAX); }

/* a file on it can have holes, which take nothing: the others (FAT32, exFAT, NTFS as LordOS mounts it) write every byte it gets longer by */
enum { SAFE_WRITTEN, SAFE_TAKEN, SAFE_HOLES };      /* what a longer file costs there: every byte written (FAT32); its space taken, at once (exFAT, NTFS); nothing */
static inline int safedm_holes(unsigned long type) {
    type &= 0xffffffffUL;
    return type == 0xEF53 || type == 0x9123683E || type == 0x58465342 || type == 0xF2F52010 ? SAFE_HOLES : type == 0x2011BAB0 || type == 0x7366746e ? SAFE_TAKEN : SAFE_WRITTEN;
}

/* "dm-N": the only kind of name fstool.c takes besides a partition's, and only with a safe's uuid */
static inline int safedm_devname(const char *s) {
    uint64_t v;
    const char *e = strncmp(s, "dm-", 3) ? NULL : safedm_num(s + 3, 0xfffff, &v);
    return e && !*e;
}

/* Where a safe's file may be: a closed list of local file systems. No FUSE (cloud, sshfs), SMB, NFS or 9p, no memory file system
 * and no overlay (statfs's f_type) */
static inline int safedm_local_fs(unsigned long type) {
    static const unsigned long ok[] = { 0xEF53 /* ext4 */, 0x9123683E /* btrfs */, 0x58465342 /* xfs */, 0xF2F52010 /* f2fs */,
                                        0x4d44 /* FAT32 */, 0x2011BAB0 /* exFAT */, 0x7366746e /* ntfs3 */ };
    for (size_t i = 0; i < sizeof ok / sizeof *ok; i++) if ((type & 0xffffffffUL) == ok[i]) return 1;
    return 0;
}

/* The disk a safe's file is on isn't there any more: the kernel has no block device with that number. While the safe is open the number
 * isn't given to another one (its loop device holds the disk), and a stick plugged in again has a new one. sys: "/sys", or a test's. What
 * can't be known is no: a file system without a device number of its own (btrfs), or no /sys */
static inline int safedm_disk_gone(const char *sys, const SafeId *id) {
    char p[300];
    if (!id->maj || snprintf(p, sizeof p, "%s/dev/block", sys) >= (int)sizeof p || access(p, F_OK)) return 0;
    return snprintf(p, sizeof p, "%s/dev/block/%u:%u", sys, id->maj, id->min) < (int)sizeof p && access(p, F_OK) && errno == ENOENT;
}

#endif
