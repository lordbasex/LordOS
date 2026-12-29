/* samedisk.c — what jobs.h asks a disk: are two folders on the same physical disk, is a source on the home's own file system, and which
 * other backups are there?
 * (docs/BACKUP-JOBS.md 3.3, 16.2.) It only reads: names and folders of /sys, the mount table and stat. */
#include "jobs.h"
#include "engine.h"
#include "crypt.h"
#include "bkfiles.h"
#include "store.h"
#include "../errcode.h"
#include "../sec/json.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#ifndef BKJ_MOUNTS                          /* (a test's build has another: none of them looks at the disks of the computer it runs on) */
#define BKJ_MOUNTS "/proc/self/mountinfo"
#endif
const char *bkj_sys = "/sys", *bkj_mounts = BKJ_MOUNTS;

/* ---- the physical disks a folder is on ---- */

#define DISKS 32
#define DEEP  16                        /* a file system on LVM on LUKS on RAID on partitions is 5 */
typedef struct { int n; char v[DISKS][PATH_MAX]; } Disks;      /* each one by its folder in /sys/devices */

__attribute__((format(printf, 2, 3)))
static int pathf(char out[PATH_MAX], const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(out, PATH_MAX, fmt, ap);
    va_end(ap);
    return r < 0 || r >= PATH_MAX ? -1 : 0;
}

static int of_path(Disks *o, const char *path, int deep);

/* a block device by its folder: 0, or -1 when what is under it can't be told */
static int of_block(Disks *o, const char *in, int deep) {
    char dir[PATH_MAX], p[PATH_MAX], to[PATH_MAX];
    if (deep > DEEP || pathf(dir, "%s", in) || pathf(p, "%s/partition", dir)) return -1;
    if (!access(p, F_OK)) *strrchr(dir, '/') = 0;

    /* LUKS, LVM, RAID: what it is made of */
    if (pathf(p, "%s/slaves", dir)) return -1;
    DIR *d = opendir(p);
    int bad = 0, under = 0;
    for (struct dirent *e; d && !bad && (e = readdir(d));) {
        if (e->d_name[0] == '.') continue;
        under = 1;
        bad = pathf(p, "%s/slaves/%s", dir, e->d_name) || !realpath(p, to) || of_block(o, to, deep + 1);
    }
    if (d) closedir(d);
    if (bad) return -1;
    if (under) return 0;

    /* a file as a disk: where the file is */
    if (pathf(p, "%s/loop/backing_file", dir)) return -1;
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        ssize_t n = read(fd, to, sizeof to - 1);
        close(fd);
        if (n <= 0) return -1;
        to[n] = 0;
        to[strcspn(to, "\n")] = 0;
        return to[0] == '/' ? of_path(o, to, deep + 1) : -1;
    }

    /* what is made by software and doesn't say of what: a network's disk, memory. (NVMe with several ways is real) */
    if (strstr(dir, "/devices/virtual/") && !strstr(dir, "/devices/virtual/nvme-subsystem/")) return -1;
    for (int i = 0; i < o->n; i++) if (!strcmp(o->v[i], dir)) return 0;
    return o->n >= DISKS ? -1 : pathf(o->v[o->n++], "%s", dir);
}

static int of_dev(Disks *o, dev_t dev, int deep) {
    char p[PATH_MAX], to[PATH_MAX];
    return pathf(p, "%s/dev/block/%u:%u", bkj_sys, major(dev), minor(dev)) || !realpath(p, to) ? -1 : of_block(o, to, deep);
}

static void unescape(char *s) {         /* \040 and friends */
    char *o = s;
    for (; *s; s++) {
        if (s[0] == '\\' && s[1] >= '0' && s[1] <= '3' && s[2] >= '0' && s[2] <= '7' && s[3] >= '0' && s[3] <= '7') {
            *o++ = (char)((s[1] - '0') * 64 + (s[2] - '0') * 8 + (s[3] - '0'));
            s += 3;
        } else *o++ = *s;
    }
    *o = 0;
}
/* the device a Btrfs is mounted from: its files' own numbers are of no disk. 0, or -1 (also for any other file system) */
static int btrfs_source(const char *path, char out[PATH_MAX]) {
    char real[PATH_MAX], *l = NULL;
    size_t cap = 0, best = 0;
    int r = -1;
    FILE *f = realpath(path, real) ? fopen(bkj_mounts, "re") : NULL;
    while (f && getline(&l, &cap, f) > 0) {
        char *save, *w = strtok_r(l, " \n", &save), *at = NULL, *type, *src;
        for (int i = 0; w && i < 4; i++) at = w = strtok_r(NULL, " \n", &save);          /* the fifth */
        while (w && strcmp(w, "-")) w = strtok_r(NULL, " \n", &save);
        type = w ? strtok_r(NULL, " \n", &save) : NULL;
        src = type ? strtok_r(NULL, " \n", &save) : NULL;
        if (!src) continue;
        unescape(at);
        size_t n = strcmp(at, "/") ? strlen(at) : 0;
        if (strncmp(real, at, n) || (real[n] && real[n] != '/') || n < best) continue;
        best = n;                       /* the last one of those with the longest path is the one it is on */
        unescape(src);
        r = strcmp(type, "btrfs") || src[0] != '/' ? -1 : pathf(out, "%s", src);
    }
    free(l);
    if (f) fclose(f);
    return r;
}
/* all the devices of that Btrfs: the mount table only names one */
static int of_btrfs(Disks *o, const char *path, int deep) {
    char src[PATH_MAX], p[PATH_MAX], to[PATH_MAX], name[NAME_MAX + 1];
    struct stat st;
    if (btrfs_source(path, src) || stat(src, &st) || !S_ISBLK(st.st_mode)) return -1;
    if (pathf(p, "%s/dev/block/%u:%u", bkj_sys, major(st.st_rdev), minor(st.st_rdev)) || !realpath(p, to)) return -1;
    snprintf(name, sizeof name, "%.*s", NAME_MAX, strrchr(to, '/') + 1);
    if (pathf(p, "%s/fs/btrfs", bkj_sys)) return -1;
    DIR *all = opendir(p), *d = NULL;
    for (struct dirent *e; all && !d && (e = readdir(all));) {
        if (e->d_name[0] == '.' || pathf(p, "%s/fs/btrfs/%s/devices/%s", bkj_sys, e->d_name, name) || access(p, F_OK)) continue;
        *strrchr(p, '/') = 0;
        d = opendir(p);
    }
    if (all) closedir(all);
    int bad = !d;
    size_t n = strlen(p);
    for (struct dirent *e; d && !bad && (e = readdir(d));) {
        if (e->d_name[0] == '.') continue;
        bad = (size_t)snprintf(p + n, sizeof p - n, "/%s", e->d_name) >= sizeof p - n || !realpath(p, to) || of_block(o, to, deep);
    }
    if (d) closedir(d);
    return bad ? -1 : 0;
}

static int of_path(Disks *o, const char *path, int deep) {
    struct stat st;
    if (deep > DEEP || stat(path, &st)) return -1;
    return major(st.st_dev) ? of_dev(o, st.st_dev, deep) : of_btrfs(o, path, deep);
}

/* Two disks for Linux that may be one: what one USB case shows (a disk split by the case, or a pair it joins), and the parts of
 * one NVMe */
static int maybe_one(const char *a, const char *b) {
    size_t n = 0, cut = 0;
    for (; a[n] && a[n] == b[n]; n++) if (a[n] == '/') cut = n;
    char same[PATH_MAX];
    snprintf(same, sizeof same, "%.*s", (int)cut, a);
    const char *host = strstr(same, "/host");
    if (strstr(same, "/usb") && host) return 1;
    const char *last = strrchr(same, '/');
    return last && !strncmp(last, "/nvme", 5) && last[5] && strcmp(last, "/nvme-subsystem");
}

int bkj_same_disk(const char *a, const char *b) {
    Disks *x = calloc(2, sizeof *x), *y = x + 1;
    int r = -1;
    if (x && !of_path(x, a, 0) && !of_path(y, b, 0) && x->n && y->n) {
        r = 0;
        for (int i = 0; i < x->n && !r; i++)
            for (int k = 0; k < y->n && !r; k++) {
                int one = !strcmp(x->v[i], y->v[k]);
                if (one || maybe_one(x->v[i], y->v[k])) r = one && x->n == 1 && y->n == 1 ? 1 : -1;     /* several disks: which one has it? */
            }
    }
    free(x);
    return r;
}

/* ---- a source in the home ---- */

/* Folder by folder, as the walk of engine.c goes: it enters none on another file system than the home's, and follows no link */
int bkj_source_check(const char *home, const char *rel, char *err, size_t en) {
    char p[PATH_MAX], *next = p, *w;
    struct stat h, st;
    if (!bk_rel_valid(rel) || pathf(p, "%s", rel)) { lerr_set(err, en, "backup.badPath", NULL); return -1; }
    int fd = open(home, O_PATH | O_DIRECTORY | O_CLOEXEC);
    const char *why = fd < 0 || fstat(fd, &h) ? "backup.sourceUnreadable" : NULL;
    while (!why && rel[0] && (w = strsep(&next, "/"))) {
        int in = openat(fd, w, O_PATH | O_NOFOLLOW | O_CLOEXEC);
        if (in < 0) { why = errno == ENOENT || errno == ENOTDIR ? "backup.sourceMissing" : "backup.sourceUnreadable"; break; }
        close(fd);
        fd = in;
        if (fstat(fd, &st)) why = "backup.sourceUnreadable";
        else if (S_ISLNK(st.st_mode) || st.st_dev != h.st_dev) why = "backup.sourceOutside";
        else if (!S_ISDIR(st.st_mode) && (next || !S_ISREG(st.st_mode))) why = "backup.sourceMissing";
    }
    if (fd >= 0) close(fd);
    if (why) lerr_set(err, en, why, NULL);
    return why ? -1 : 0;
}

/* ---- other backups on a disk (16.3) ---- */

#define FOUND_ENTRIES 4096              /* of LordOS-Backups: whoever filled it with more doesn't stop anybody */
static int name_ok(const char *s) {
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) { if (*p < 0x20 || *p == 0x7f || (*p == 0xc2 && p[1] >= 0x80 && p[1] < 0xa0)) return 0; n += (*p & 0xc0) != 0x80; }
    return n <= BKJ_NAME;
}
/* the job's name in <folder>/job.json */
static void name_of(int fd, const char *id, char *out, size_t n) {
    char b[2048];
    JDoc d;
    struct stat st;
    int f = openat(fd, "job.json", O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    ssize_t k = f >= 0 && !fstat(f, &st) && S_ISREG(st.st_mode) ? read(f, b, sizeof b) : -1;
    if (f >= 0) close(f);
    if (k <= 0 || k == (ssize_t)sizeof b || json_parse(b, (size_t)k, &d, NULL, 0)) return;
    const char *i = json_str(d.root, "id"), *t = json_str(d.root, "name");
    if (i && t && !strcmp(i, id) && strlen(t) < n && name_ok(t)) memcpy(out, t, strlen(t) + 1);
    json_free(&d);
}
/* the key set of a folder whose backups open with one. 0 there is one */
static int set_at(int fd, BkjFound *o) {
    BkfSet v[BKF_FILES];
    int n = bkf_list(fd, v, BKF_FILES);
    _Static_assert(BKF_WAYS <= BKJ_WAYS, "every way fits");
    if (n > 0) {
        bkf_hex(v[0].set, o->set);
        o->kn = v[0].n;
        o->mode = v[0].mode;
        o->nw = v[0].nw;
        for (int i = 0; i < o->nw; i++) { o->w[i].kind = v[0].w[i].kind; o->w[i].pin = v[0].w[i].pin; }
    }
    for (int i = 0; i < n; i++) bkf_free(&v[i]);
    return n > 0 ? 0 : -1;
}
int bkj_set_in(const char *dest, const char *folder, char set[33]) {
    BkjFound f = { .n = 0 };
    char p[PATH_MAX], at[BK_AT];
    set[0] = 0;
    if (!bkj_folder_ok(folder) || pathf(p, "%s/" BK_DIRNAME "/%s", dest, folder)) { errno = EINVAL; return -1; }
    int fd = bk_open(p, 0, at), r = fd >= 0 ? !set_at(fd, &f) : -1, e = errno;
    if (fd >= 0) close(fd);
    memcpy(set, f.set, sizeof f.set);
    errno = e;
    return r;
}
/* fd: LordOS-Backups */
static int found_at(int fd, const char *folder, char (*ids)[BK_ID_LEN], BkjFound *o) {
    memset(o, 0, sizeof *o);
    if (!bkj_folder_ok(folder)) { errno = EINVAL; return -1; }
    int d = openat(fd, folder, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (d < 0) { int e = errno; errno = !fstatat(fd, folder, &st, AT_SYMLINK_NOFOLLOW) && S_ISLNK(st.st_mode) ? ELOOP : e; return -1; }
    char at[BK_AT];
    uint8_t salt[BKC_SALT], chk[16];
    snprintf(at, sizeof at, "/proc/self/fd/%d", d);
    int v2 = bkj_is_v2(folder);
    o->n = v2 ? bst_names(d, ids, BK_MAX_SNAPS) : bk_list(at, ids, BK_MAX_SNAPS);
    if (o->n > 0) {
        char id[BKJ_ID] = "";
        if (strchr(folder, '~')) snprintf(id, sizeof id, "%.8s", strchr(folder, '~') + 1);
        memcpy(o->folder, folder, strlen(folder) + 1);
        memcpy(o->last, ids[o->n - 1], BK_ID_LEN);
        o->enc = v2 || bkc_info_read(at, salt, chk) != 1;
        if (v2) set_at(d, o);
        if (id[0]) name_of(d, id, o->name, sizeof o->name);
    }
    close(d);
    errno = ENOENT;
    return o->n > 0 ? 0 : -1;
}
static int backups_dir(const char *dest) {
    char p[PATH_MAX], at[BK_AT];
    if (pathf(p, "%s/" BK_DIRNAME, dest)) { errno = ENAMETOOLONG; return -1; }
    return bk_open(p, 0, at);
}
int bkj_found_in(const char *dest, const char *folder, BkjFound *out) {
    char (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids);
    int fd = ids ? backups_dir(dest) : -1, r = fd >= 0 ? found_at(fd, folder, ids, out) : -1, e = errno;
    if (fd >= 0) close(fd);
    free(ids);
    errno = e;
    return r;
}
int bkj_found(const char *dest, BkjFound *out, int max) {
    char (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids);
    int fd = ids ? backups_dir(dest) : -1, dfd = fd >= 0 ? openat(fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC) : -1, n = 0, seen = 0;
    DIR *d = dfd >= 0 ? fdopendir(dfd) : NULL;
    BkjFound one;
    for (struct dirent *e; d && seen++ < FOUND_ENTRIES && (e = readdir(d));) {
        if (found_at(fd, e->d_name, ids, &one)) continue;
        int k = n;
        while (k > 0 && (strcmp(out[k - 1].last, one.last) < 0 || (!strcmp(out[k - 1].last, one.last) && strcmp(out[k - 1].folder, one.folder) > 0))) k--;
        if (k >= max) continue;
        if (n < max) n++;
        memmove(&out[k + 1], &out[k], (size_t)(n - 1 - k) * sizeof *out);
        out[k] = one;
    }
    if (d) closedir(d); else if (dfd >= 0) close(dfd);
    if (fd >= 0) close(fd);
    free(ids);
    return n;
}

/* the folders there whose name is of backups that open with a key set, also without a backup yet */
int bkj_key_folders(const char *dest, char (*out)[PATH_MAX], int max) {
    int fd = backups_dir(dest), n = 0, seen = 0;
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    for (struct dirent *e; d && n < max && seen++ < FOUND_ENTRIES && (e = readdir(d));)
        if (bkj_folder_ok(e->d_name) && bkj_is_v2(e->d_name) && !pathf(out[n], "%s/" BK_DIRNAME "/%s", dest, e->d_name)) n++;
    if (d) closedir(d); else if (fd >= 0) close(fd);
    return n;
}
/* where the disks that are in are mounted: a device of this computer, and not the network's nor a program's */
int bkj_disks(int (*ok)(const char *path), char (*out)[PATH_MAX], int max) {
    char *l = NULL;
    size_t cap = 0;
    int n = 0;
    FILE *f = fopen(bkj_mounts, "re");
    while (f && n < max && getline(&l, &cap, f) > 0) {
        char *save, *w = strtok_r(l, " \n", &save), *at = NULL, *type, *src;
        for (int i = 0; w && i < 4; i++) at = w = strtok_r(NULL, " \n", &save);          /* the fifth */
        while (w && strcmp(w, "-")) w = strtok_r(NULL, " \n", &save);
        type = w ? strtok_r(NULL, " \n", &save) : NULL;
        src = type ? strtok_r(NULL, " \n", &save) : NULL;
        if (!src || strncmp(src, "/dev/", 5) || (!strncmp(type, "fuse", 4) && strcmp(type, "fuseblk"))) continue;
        unescape(at);
        if (ok(at) && !pathf(out[n], "%s", at)) n++;
    }
    free(l);
    if (f) fclose(f);
    return n;
}
