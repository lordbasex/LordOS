/* vplace.c — see vplace.h. */
#include "vplace.h"
#include "vwire.h"
#include "../fsops.h"
#include "../pkg/crypto.h"
#include "../sec/json.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#ifndef RENAME_NOREPLACE
#define RENAME_NOREPLACE 1
#endif
#ifndef RENAME_EXCHANGE
#define RENAME_EXCHANGE 2
#endif

#define TMP_SUFFIX ".lordos-tmp"
#define DEFAULT_FILE "contrasenas.lvault"

#ifdef VPLACE_TEST
void (*vplace_step)(const char *where);
const char *vplace_test_fs;
int vplace_test_noswap;
#define STEP(w) do { if (vplace_step) vplace_step(w); } while (0)
#else
#define STEP(w) do { } while (0)
#define vplace_test_noswap 0
#endif

typedef struct { char kind[8]; char path[PATH_MAX]; char disk[PATH_MAX]; } Where;          /* disk: its mount point when it isn't the home's */
static struct {
    Where now, old;             /* now.path "" : the default vault. old: the one before a conversion, until the person deletes it */
    long long old_date;
} R;
static char g_home[PATH_MAX], g_user[80], g_dir[PATH_MAX];       /* g_dir: ~/.local/share/lordos/vault */
static int ready;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static uint8_t seen[32];                                         /* the version lord-vault last read or wrote */
static int have_seen;
static int buf_fd = -1;                                          /* the memory file lord-vault is filling */
static void (*notify_fn)(const char *json);
static int (*lent_fn)(const char *dir);
static int wake_fd = -1, running;
static pthread_t srv_thread;

void vplace_set_lent(int (*fn)(const char *)) { lent_fn = fn; }

typedef struct { unsigned token; int existing, made, suggested; time_t at; char path[PATH_MAX]; uint8_t sha[32]; } Cand;
static Cand cands[6];
static pthread_mutex_t cmu = PTHREAD_MUTEX_INITIALIZER;            /* cands alone: the desktop adds one while the thread waits for a disk */

/* ---- small things ---- */

static int joined(char *out, size_t n, const char *a, const char *b) { return snprintf(out, n, "%s/%s", a, b) < (int)n ? 0 : -1; }
static const char *base_of(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static int parent_of(const char *p, char *out, size_t n) {
    const char *s = strrchr(p, '/');
    if (!s || (size_t)(s - p) + 2 > n) return -1;
    size_t l = s == p ? 1 : (size_t)(s - p);
    memcpy(out, p, l);
    out[l] = 0;
    return 0;
}
static int under(const char *p, const char *root) { size_t n = strlen(root); return n > 1 && !strncmp(p, root, n) && (!p[n] || p[n] == '/'); }

static int sha_fd(int fd, uint8_t out[32]) {
    static const size_t N = 1u << 16;
    uint8_t *b = malloc(N);
    Sha256 s;
    off_t at = 0;
    if (!b) return -1;
    sha256_init(&s);
    for (;;) {
        ssize_t r = pread(fd, b, N, at);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) { free(b); return -1; }
        if (!r) break;
        sha256_update(&s, b, (size_t)r);
        at += r;
        if (at > (off_t)VPLACE_MAX) { free(b); return -1; }
    }
    sha256_final(&s, out);
    free(b);
    return 0;
}

static int write_all(int fd, const void *p, size_t n) {
    const char *b = p;
    while (n) {
        ssize_t w = write(fd, b, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        b += w;
        n -= (size_t)w;
    }
    return 0;
}

static void jstr(char *out, size_t n, const char *s) {        /* the inside of a JSON string */
    size_t o = 0;
    for (; *s && o + 7 < n; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { out[o++] = '\\'; out[o++] = (char)c; }
        else if (c < 0x20 || c == 0x7f) o += (size_t)snprintf(out + o, n - o, "\\u%04x", c);
        else out[o++] = (char)c;
    }
    out[o] = 0;
}

/* the mount a path is on: its point and file system, from /proc/self/mountinfo */
static int mount_of(const char *path, char *point, size_t pn, char *fs, size_t fn) {
#ifdef VPLACE_TEST
    if (vplace_test_fs) { snprintf(fs, fn, "%s", vplace_test_fs); snprintf(point, pn, "%s", g_home); return 0; }
#endif
    FILE *f = fopen("/proc/self/mountinfo", "re");
    char *line = NULL;
    size_t cap = 0, best = 0;
    if (!f) return -1;
    fs[0] = point[0] = 0;
    while (getline(&line, &cap, f) > 0) {
        char mp[PATH_MAX], ty[64];
        int off = 0;
        if (sscanf(line, "%*d %*d %*s %*s %4095s%n", mp, &off) != 1) continue;
        char *dash = strstr(line + off, " - ");
        if (!dash || sscanf(dash + 3, "%63s", ty) != 1) continue;
        char *o = mp;                                        /* \040 and friends */
        for (char *p = mp; *p; p++) {
            if (p[0] == '\\' && p[1] >= '0' && p[1] <= '3' && isdigit((unsigned char)p[2]) && isdigit((unsigned char)p[3])) { *o++ = (char)((p[1] - '0') * 64 + (p[2] - '0') * 8 + (p[3] - '0')); p += 3; }
            else *o++ = *p;
        }
        *o = 0;
        size_t l = strlen(mp);
        int hit = !strcmp(mp, "/") || (!strncmp(path, mp, l) && (!path[l] || path[l] == '/'));
        if (!hit || l < best) continue;                      /* the last one mounted on a point is the one in use */
        best = l;
        snprintf(point, pn, "%s", mp);
        snprintf(fs, fn, "%s", ty);
    }
    free(line);
    fclose(f);
    return fs[0] ? 0 : -1;
}

/* ---- the record ---- */

static void protect(void) {
    fsops_protect_file(FSOPS_PF_VAULT, R.now.path);
    fsops_protect_file(FSOPS_PF_VAULT_OLD, R.old.path);
}

static int path_ok(const char *p) {
    if (p[0] != '/' || strlen(p) >= PATH_MAX - 64) return 0;
    for (; *p; p++) if ((unsigned char)*p < 0x20 || *p == 0x7f) return 0;
    return 1;
}

static void record_read(void) {
    char p[PATH_MAX];
    memset(&R, 0, sizeof R);
    if (joined(p, sizeof p, g_dir, "place")) return;
    int fd = open(p, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    static char b[4 * PATH_MAX + 512];
    if (fd < 0) return;
    ssize_t n = fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || st.st_size >= (off_t)sizeof b ? -1 : read(fd, b, sizeof b - 1);
    close(fd);
    if (n <= 0) return;
    b[n] = 0;
    if (strncmp(b, "lordos-vault-place 1\n", 21)) return;
    for (char *s = b + 21, *e; (e = strchr(s, '\n')); s = e + 1) {
        *e = 0;
        char *v = strchr(s, ' ');
        if (!v) continue;
        *v++ = 0;
        Where *w = !strncmp(s, "old-", 4) ? &R.old : &R.now;
        const char *k = w == &R.old ? s + 4 : s;
        if (!strcmp(k, "kind")) snprintf(w->kind, sizeof w->kind, "%s", !strcmp(v, "lvault") ? "lvault" : "kdbx");
        else if (!strcmp(k, "path") && path_ok(v)) snprintf(w->path, sizeof w->path, "%s", v);
        else if (!strcmp(k, "disk") && path_ok(v)) snprintf(w->disk, sizeof w->disk, "%s", v);
        else if (!strcmp(k, "date") && w == &R.old) R.old_date = atoll(v);
    }
}

/* the whole record, new, then one rename: the moment a vault changes place */
static int record_write(void) {
    char p[PATH_MAX], t[PATH_MAX];
    if (joined(p, sizeof p, g_dir, "place") || joined(t, sizeof t, g_dir, "place.tmp")) return -1;
    if (!R.now.path[0] && !R.old.path[0]) { STEP("record-gone"); return unlink(p) && errno != ENOENT ? -1 : 0; }
    unlink(t);
    int fd = open(t, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    FILE *f = fd < 0 ? NULL : fdopen(fd, "w");
    if (!f) { if (fd >= 0) close(fd); return -1; }
    fprintf(f, "lordos-vault-place 1\n");
    if (R.now.path[0]) fprintf(f, "kind %s\npath %s\n", R.now.kind, R.now.path);
    if (R.now.path[0] && R.now.disk[0]) fprintf(f, "disk %s\n", R.now.disk);
    if (R.old.path[0]) fprintf(f, "old-kind %s\nold-path %s\nold-date %lld\n", R.old.kind, R.old.path, R.old_date);
    if (R.old.path[0] && R.old.disk[0]) fprintf(f, "old-disk %s\n", R.old.disk);
    int bad = fflush(f) || fsync(fd);
    fclose(f);
    STEP("record-written");
    if (bad || rename(t, p)) { unlink(t); return -1; }
    STEP("record-renamed");
    int d = open(g_dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (d >= 0) { fsync(d); close(d); }
    return 0;
}

/* ---- which places ---- */

static int fs_local(const char *fs) {
    static const char *const ok[] = { "ext2", "ext3", "ext4", "btrfs", "xfs", "f2fs", "jfs", "bcachefs", "zfs", "nilfs2", "reiserfs",
                                      "vfat", "msdos", "exfat", "ntfs3", "ntfs", "fuseblk", "hfsplus", "hfs", "udf", "overlay", NULL };
    for (int i = 0; ok[i]; i++) if (!strcmp(fs, ok[i])) return 1;
    return 0;
}

const char *vplace_check(const char *path, int existing, char *real, size_t n, unsigned *warn) {
    char dir[PATH_MAX], rdir[PATH_MAX], point[PATH_MAX], fs[64], cloud[PATH_MAX + 16];
    const char *name = path ? base_of(path) : NULL;
    struct stat st;
    if (warn) *warn = 0;
    if (!path || !path_ok(path) || !name[0] || name[0] == '.' || strlen(name) > 200) return "name";
    if (existing) {                                          /* the file itself, a link followed: that is what is kept and swapped */
        if (!realpath(path, real) || stat(real, &st)) return "gone";
        if (!S_ISREG(st.st_mode)) return "notfile";
        if (st.st_size > (off_t)VPLACE_MAX) return "big";
        name = base_of(real);
        if (name[0] == '.' || !path_ok(real)) return "name";
        if (parent_of(real, rdir, sizeof rdir)) return "name";
    } else {
        if (parent_of(path, dir, sizeof dir) || !realpath(dir, rdir)) return "nofolder";
        if (snprintf(real, n, "%s/%s", strcmp(rdir, "/") ? rdir : "", name) >= (int)n || !path_ok(real)) return "name";
        if (!lstat(real, &st)) return "exists";
    }
    if (mount_of(rdir, point, sizeof point, fs, sizeof fs)) return "network";
    if (!strncmp(fs, "fuse.rclone", 11)) return "cloud";
    snprintf(cloud, sizeof cloud, "%s/Cloud", g_home);
    if (under(rdir, cloud)) return "cloud";
    /* SAFES (K8, docs/ENCRYPTED-DISKS.md; not in main yet): an open safe is ext4 on a mapped device under
     * /media/<user>, so it passes here like any disk. What goes in this place when they are: refuse one whose password
     * is kept in this vault, and have safe-close lock Passwords and wait for its save (vplace_handle "busy"). */
    if (!strcmp(fs, "tmpfs") || !strcmp(fs, "ramfs") || !strcmp(fs, "devtmpfs")) return "temp";
    if (!fs_local(fs)) return "network";
    if (!fsops_allowed(rdir)) return !strncmp(rdir, "/tmp", 4) || !strncmp(rdir, "/var/tmp", 8) ? "temp" : "outside";
    if (strstr(rdir + 1, "/.")) return strstr(rdir, "/.Trash") || strstr(rdir, "/Trash/") ? "trash" : "hidden";
    if (fsops_protected(rdir)) return "protected";
    char and[PATH_MAX + 16];
    snprintf(and, sizeof and, "%s/Android", g_home);
    if (under(rdir, and) || (lent_fn && lent_fn(rdir))) return "shared";
    if (stat(rdir, &st) || !S_ISDIR(st.st_mode)) return "nofolder";
    if (st.st_uid != geteuid() || (st.st_mode & S_IWOTH && strcmp(fs, "vfat") && strcmp(fs, "exfat") && strncmp(fs, "ntfs", 4) && strcmp(fs, "fuseblk"))) return "others";
    if (faccessat(AT_FDCWD, rdir, W_OK | X_OK, AT_EACCESS)) return "readonly";
    if (warn) {
        char m1[128], m2[128];
        snprintf(m1, sizeof m1, "/media/%s", g_user);
        snprintf(m2, sizeof m2, "/run/media/%s", g_user);
        if (under(rdir, m1) || under(rdir, m2)) *warn |= VPW_REMOVABLE;
        if (!strcmp(fs, "vfat") || !strcmp(fs, "exfat") || !strcmp(fs, "msdos")) *warn |= VPW_FAT;
    }
    return NULL;
}

/* "~/Passwords", "PENDRIVE/keys": a folder as the person knows it */
static void shown(const char *dir, char *out, size_t n) {
    char m1[128], m2[128];
    size_t h = strlen(g_home);
    snprintf(m1, sizeof m1, "/media/%s/", g_user);
    snprintf(m2, sizeof m2, "/run/media/%s/", g_user);
    if (under(dir, g_home)) snprintf(out, n, "~%s", dir + h);
    else if (!strncmp(dir, m1, strlen(m1))) snprintf(out, n, "%s", dir + strlen(m1));
    else if (!strncmp(dir, m2, strlen(m2))) snprintf(out, n, "%s", dir + strlen(m2));
    else snprintf(out, n, "%s", dir);
}

static void names_json(const char *path, char *out, size_t n) {
    char d[PATH_MAX], s[PATH_MAX], a[PATH_MAX], b[600];
    if (parent_of(path, d, sizeof d)) d[0] = 0;
    shown(d, s, sizeof s);
    jstr(a, sizeof a, s);
    jstr(b, sizeof b, base_of(path));
    snprintf(out, n, "\"name\":\"%s\",\"folder\":\"%s\"", b, a);
}

static unsigned cand_new(const char *real, int existing, int suggested, unsigned warn, char *json, size_t jn) {
    unsigned t = 0;
    while (!t) { if (getrandom(&t, sizeof t, 0) != sizeof t) return 0; t &= 0x3fffffff; }
    pthread_mutex_lock(&cmu);
    Cand *c = &cands[0];
    for (int i = 0; i < 6; i++) if (!cands[i].token || cands[i].at < c->at) { c = &cands[i]; if (!c->token) break; }
    memset(c, 0, sizeof *c);
    c->token = t;
    c->existing = existing;
    c->suggested = suggested;
    c->at = time(NULL);
    snprintf(c->path, sizeof c->path, "%s", real);
    pthread_mutex_unlock(&cmu);
    if (json) {
        static _Thread_local char nm[2 * PATH_MAX];
        names_json(real, nm, sizeof nm);
        snprintf(json, jn, "{\"token\":%u,%s,\"removable\":%s,\"fat\":%s}", t, nm, warn & VPW_REMOVABLE ? "true" : "false", warn & VPW_FAT ? "true" : "false");
    }
    return t;
}

unsigned vplace_candidate(const char *path, int existing, const char **why, char *json, size_t jn) {
    char real[PATH_MAX];
    unsigned w = 0;
    const char *e = ready ? vplace_check(path, existing, real, sizeof real, &w) : "io";
    if (e) { *why = e; return 0; }
    unsigned t = cand_new(real, existing, 0, w, json, jn);
    *why = t ? NULL : "io";
    return t;
}

static int plain(const char *s) {
    if (!s || !s[0] || s[0] == '.' || strlen(s) > 120 || strchr(s, '/')) return 0;
    for (; *s; s++) if ((unsigned char)*s < 0x20 || *s == 0x7f) return 0;
    return 1;
}

unsigned vplace_suggested(const char *folder, const char *name, const char **why, char *json, size_t jn) {
    char dir[PATH_MAX], p[PATH_MAX], real[PATH_MAX];
    struct stat st;
    unsigned w = 0;
    *why = "name";
    if (!ready || !plain(folder) || !plain(name) || joined(dir, sizeof dir, g_home, folder) || joined(p, sizeof p, dir, name)) return 0;
    if (lstat(dir, &st)) {                                   /* not there: made when it is used; the home is what is checked */
        char probe[PATH_MAX];
        if (joined(probe, sizeof probe, g_home, name)) return 0;
        const char *e = vplace_check(probe, 0, real, sizeof real, &w);
        if (e && strcmp(e, "exists")) { *why = e; return 0; }
        snprintf(real, sizeof real, "%s", p);
    } else {
        const char *e = vplace_check(p, 0, real, sizeof real, &w);
        if (e) { *why = e; return 0; }
    }
    unsigned t = cand_new(real, 0, 1, w, json, jn);
    *why = t ? NULL : "io";
    return t;
}

/* a copy of the place with this number; cand_put writes back what a request changed (token 0: it was used) */
static int cand_get(double token, Cand *out) {
    int hit = 0;
    pthread_mutex_lock(&cmu);
    for (int i = 0; i < 6 && !hit; i++) if (cands[i].token && token == (double)cands[i].token && time(NULL) - cands[i].at < 900) { *out = cands[i]; hit = 1; }
    pthread_mutex_unlock(&cmu);
    return hit;
}
static void cand_put(unsigned token, const Cand *c) {
    pthread_mutex_lock(&cmu);
    for (int i = 0; i < 6; i++) if (cands[i].token == token) cands[i] = *c;
    pthread_mutex_unlock(&cmu);
}

/* ---- the file ---- */

/* "" when the file can be looked for, "no-disk" when what it is on isn't mounted */
static const char *disk_state(const Where *w) {
    struct stat a, b;
    char up[PATH_MAX];
    if (!w->disk[0]) return "";
    if (stat(w->disk, &a) || parent_of(w->disk, up, sizeof up) || stat(up, &b)) return "no-disk";
    return a.st_dev == b.st_dev && strcmp(w->disk, "/") ? "no-disk" : "";        /* its folder may still be there, empty */
}

static int open_parent(const char *path) {
    char d[PATH_MAX], r[PATH_MAX];
    if (parent_of(path, d, sizeof d) || !realpath(d, r) || strcmp(d, r)) return -1;      /* a link put on its way since: not followed */
    return open(d, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}

static int open_file(int dfd, const char *name) {
    struct stat st;
    int fd = openat(dfd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > (off_t)VPLACE_MAX)) { close(fd); fd = -1; errno = EINVAL; }
    return fd;
}

/* The last versions, in our own folder: <time, 13 digits>-<name>. The newest is the vault as it was last read or saved
 * here, so it is what "open the last copy" opens. */
#define KEPT_LIST 64
static int kept_list(DIR *d, char v[KEPT_LIST][280]) {
    int n = 0;
    for (struct dirent *e; d && (e = readdir(d));) if (e->d_name[0] != '.' && strlen(e->d_name) > 14 && e->d_name[13] == '-' && n < KEPT_LIST) snprintf(v[n++], 280, "%.279s", e->d_name);
    for (int i = 1; i < n; i++) for (int j = i; j > 0 && strcmp(v[j - 1], v[j]) > 0; j--) { char t[280]; memcpy(t, v[j], 280); memcpy(v[j], v[j - 1], 280); memcpy(v[j - 1], t, 280); }
    return n;
}
static DIR *kept_open(void) { char dir[PATH_MAX]; return joined(dir, sizeof dir, g_dir, "kept") ? NULL : opendir(dir); }

/* the newest one of this name: its descriptor, or -1 */
static int kept_newest(const char *name) {
    static char v[KEPT_LIST][280];
    DIR *d = kept_open();
    int n = kept_list(d, v), fd = -1;
    for (int i = n - 1; i >= 0 && fd < 0; i--) if (!strncmp(v[i] + 14, name, 200)) fd = open_file(dirfd(d), v[i]);
    if (d) closedir(d);
    return fd;
}

/* a version with these contents is among the kept ones, and isn't the newest: somebody put an old one back */
static int kept_older(const char *name, const uint8_t sha[32]) {
    static char v[KEPT_LIST][280];
    DIR *d = kept_open();
    int n = kept_list(d, v), last = 1, older = 0;
    for (int i = n - 1; i >= 0; i--) {
        if (strncmp(v[i] + 14, name, 200)) continue;
        uint8_t h[32];
        int fd = open_file(dirfd(d), v[i]);
        if (fd >= 0 && !sha_fd(fd, h) && !memcmp(h, sha, 32)) { older = !last; close(fd); break; }
        if (fd >= 0) close(fd);
        last = 0;
    }
    if (d) closedir(d);
    return older;
}

/* fd's contents kept as the newest, unless they already are */
static void keep(int fd, const char *name) {
    static char v[KEPT_LIST][280];
    char dir[PATH_MAX], p[PATH_MAX + 300], t[PATH_MAX + 320];
    uint8_t h[32], o[32];
    if (joined(dir, sizeof dir, g_dir, "kept") || sha_fd(fd, h)) return;
    mkdir(dir, 0700);
    int was = kept_newest(name);
    int same = was >= 0 && !sha_fd(was, o) && !memcmp(h, o, 32);
    if (was >= 0) close(was);
    if (same) return;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    long long ms = (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    DIR *d = opendir(dir);
    int n = kept_list(d, v);
    if (n) { long long l = strtoll(v[n - 1], NULL, 10); if (ms <= l) ms = l + 1; }      /* the clock went back: still the newest */
    snprintf(p, sizeof p, "%s/%013lld-%.200s", dir, ms, name);
    snprintf(t, sizeof t, "%s/.new", dir);
    unlink(t);
    int w = open(t, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    char *b = malloc(1 << 16);
    off_t at = 0;
    int bad = !b || w < 0;
    for (ssize_t r; !bad && (r = pread(fd, b, 1 << 16, at)) != 0;) { if (r < 0) { if (errno == EINTR) continue; bad = 1; } else { bad = write_all(w, b, (size_t)r); at += r; } }
    free(b);
    bad = bad || fsync(w);
    if (w >= 0) close(w);
    if (bad || rename(t, p)) unlink(t);
    else for (int i = 0; d && i < n + 1 - VPLACE_KEPT; i++) unlinkat(dirfd(d), v[i], 0);      /* the oldest go */
    if (d) closedir(d);
}
/* after a key or a password was taken away: the copies here that it still opens go, all but the version just saved. How many
 * couldn't be removed */
static int kept_only(const uint8_t sha[32]) {
    DIR *d = kept_open();
    int left = 0;
    if (!d) return errno != ENOENT;
    /* by what is in them, whatever their name or date says; and everything in that folder is one of ours */
    for (struct dirent *e; (e = readdir(d));) {
        uint8_t h[32];
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        int fd = open_file(dirfd(d), e->d_name), same = fd >= 0 && !sha_fd(fd, h) && !memcmp(h, sha, 32);
        if (fd >= 0) close(fd);
        if (!same && unlinkat(dirfd(d), e->d_name, 0)) left++;
    }
    fsync(dirfd(d));
    closedir(d);
    return left;
}
static void keep_at(int dfd, const char *name) { int fd = open_file(dfd, name); if (fd >= 0) { keep(fd, name); close(fd); } }

static int swap_names(int dfd, const char *a, const char *b) {
    if (vplace_test_noswap) { errno = EINVAL; return -1; }
    return (int)syscall(SYS_renameat2, dfd, a, dfd, b, RENAME_EXCHANGE);
}

static const char *io_word(int e) {
    return e == ENOSPC || e == EDQUOT || e == EFBIG ? "full" : e == EROFS || e == EACCES || e == EPERM ? "readonly" : "io";
}

/* The memory file's bytes as a new file in dfd, synced: 0 and its hash; *why otherwise. */
static int write_tmp(int dfd, const char *tmp, size_t size, const char **why) {
    unlinkat(dfd, tmp, 0);                                   /* what a cut left; its contents are the vault's or the version before */
    int o = openat(dfd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (o < 0) { *why = io_word(errno); return -1; }
    STEP("tmp-made");
    void *m = size ? mmap(NULL, size, PROT_READ, MAP_PRIVATE, buf_fd, 0) : NULL;
    int bad = !size || m == MAP_FAILED;
    for (size_t at = 0; !bad && at < size;) {
        size_t n = size - at > (1u << 20) ? 1u << 20 : size - at;
        bad = write_all(o, (char *)m + at, n);
        at += n;
        STEP("tmp-writing");
    }
    int e = errno;
    if (m && m != MAP_FAILED) munmap(m, size);
    if (!bad && fsync(o)) { bad = 1; e = errno; }
    close(o);
    STEP("tmp-synced");
    if (bad) { unlinkat(dfd, tmp, 0); *why = io_word(e); return -1; }
    return 0;
}

/* a version found where we were going to write: is it the one lord-vault knows? */
static int known(int fd) { uint8_t h[32]; return have_seen && !sha_fd(fd, h) && !memcmp(h, seen, 32); }

/* Saves over the vault. 0; 1 changed by another program (*theirs: its bytes); -1 *why. again: the person said to put it
 * back where it was taken from.
 * A change of keys is saved in two steps, so that what is about to be the vault is read from the disk and opened before it
 * takes the place of the one there: SV_STAGE writes the new file beside and stops; SV_COMMIT does the rest, with that same
 * file. Between the two, the vault is the one of before. */
enum { SV_WHOLE, SV_STAGE, SV_COMMIT };
static uint8_t staged[32];
static int have_staged;
static int save(const Where *w, size_t size, const uint8_t sha[32], int again, int part, int *theirs, const char **why) {
    char tmp[300];
    const char *name = base_of(w->path), *ds = disk_state(w);
    *theirs = -1;
    if (ds[0]) { *why = ds; return -1; }
    int dfd = open_parent(w->path), r = -1;
    if (dfd < 0) { *why = "missing"; return -1; }
    snprintf(tmp, sizeof tmp, "%.255s" TMP_SUFFIX, name);
    int cur = open_file(dfd, name);
    if (cur < 0 && errno == ENOENT && !again) {              /* a program may be replacing it right now */
        for (int i = 0; i < 10 && cur < 0; i++) { usleep(100000); cur = open_file(dfd, name); }
        if (cur < 0) { *why = "missing"; goto out; }
    } else if (cur < 0 && errno != ENOENT) { *why = io_word(errno); goto out; }
    if (cur >= 0 && !known(cur)) { if (part == SV_COMMIT) unlinkat(dfd, tmp, 0); *theirs = cur; cur = -1; r = 1; goto out; }
    if (part == SV_COMMIT) {
        uint8_t h[32];
        int t = open_file(dfd, tmp), same = t >= 0 && !sha_fd(t, h) && !memcmp(h, sha, 32);
        if (t >= 0) close(t);
        if (!same) { *why = "gone"; goto out; }
    } else if (write_tmp(dfd, tmp, size, why)) goto out;
    if (part == SV_STAGE) {
        int t = open_file(dfd, tmp);
        if (t < 0) { *why = "io"; goto out; }
        posix_fadvise(t, 0, 0, POSIX_FADV_DONTNEED);         /* read from the disk, as far as the system can be told */
        *theirs = t;
        memcpy(staged, sha, 32);
        have_staged = 1;
        r = 0;
        goto out;
    }
    if (cur < 0) {                                           /* nothing there: never over something that appears now */
        if (syscall(SYS_renameat2, dfd, tmp, dfd, name, RENAME_NOREPLACE)) {
            struct stat st;
            if (errno == EEXIST || !fstatat(dfd, name, &st, AT_SYMLINK_NOFOLLOW) || renameat(dfd, tmp, dfd, name)) { *why = "io"; unlinkat(dfd, tmp, 0); goto out; }
        }
    } else if (!swap_names(dfd, tmp, name)) {
        STEP("swapped");
        int out = open_file(dfd, tmp);                       /* what was there a moment ago */
        if (out < 0 || !known(out)) {
            /* changed between the look and the swap: theirs goes back, and is merged */
            swap_names(dfd, tmp, name);
            STEP("swapped-back");
            unlinkat(dfd, tmp, 0);
            if (out >= 0) { *theirs = out; r = 1; } else *why = "io";
            goto out;
        }
        if (fsync(dfd)) { /* the swap is what matters */ }
        STEP("folder-synced");
        keep(out, name);
        close(out);
        STEP("kept");
        unlinkat(dfd, tmp, 0);
    } else {                                                 /* no swapping here (FAT): looked at once more, then over it */
        int out = open_file(dfd, name);
        if (out < 0 || !known(out)) { unlinkat(dfd, tmp, 0); if (out >= 0) { *theirs = out; r = 1; } else *why = "missing"; goto out; }
        keep(out, name);
        close(out);
        STEP("kept");
        if (renameat(dfd, tmp, dfd, name)) { *why = io_word(errno); unlinkat(dfd, tmp, 0); goto out; }
        STEP("renamed");
    }
    fsync(dfd);
    STEP("saved");
    memcpy(seen, sha, 32);
    have_seen = 1;
    keep_at(dfd, name);
    STEP("new-kept");
    r = 0;
out:
    if (cur >= 0) close(cur);
    close(dfd);
    return r;
}

/* The vault as a new file at c: never over anything. */
static int make_new(Cand *c, size_t size, const uint8_t sha[32], const char **why) {
    char d[PATH_MAX], real[PATH_MAX], tmp[300];
    unsigned w;
    if (c->suggested && !parent_of(c->path, d, sizeof d) && mkdir(d, 0700) && errno != EEXIST) { *why = io_word(errno); return -1; }
    STEP("folder-made");
    if ((*why = vplace_check(c->path, 0, real, sizeof real, &w))) return -1;     /* it may not be what it was when chosen */
    if (strcmp(real, c->path)) { *why = "gone"; return -1; }
    int dfd = open_parent(c->path);
    if (dfd < 0) { *why = "gone"; return -1; }
    snprintf(tmp, sizeof tmp, "%.255s" TMP_SUFFIX, base_of(c->path));
    int r = write_tmp(dfd, tmp, size, why);
    if (!r && syscall(SYS_renameat2, dfd, tmp, dfd, base_of(c->path), RENAME_NOREPLACE)) {
        struct stat st;
        int e = errno;
        if (e != EEXIST && fstatat(dfd, base_of(c->path), &st, AT_SYMLINK_NOFOLLOW) && !renameat(dfd, tmp, dfd, base_of(c->path))) e = 0;
        if (e) { *why = e == EEXIST ? "exists" : io_word(e); unlinkat(dfd, tmp, 0); r = -1; }
    }
    STEP("new-renamed");
    if (!r) { fsync(dfd); c->made = 1; memcpy(c->sha, sha, 32); STEP("new-synced"); }
    close(dfd);
    return r;
}

/* removes a file only if it holds exactly this */
static int remove_if(const char *path, const uint8_t sha[32]) {
    uint8_t h[32];
    int dfd = open_parent(path), fd = dfd >= 0 ? open_file(dfd, base_of(path)) : -1;
    int ok = fd >= 0 && !sha_fd(fd, h) && !memcmp(h, sha, 32) && !unlinkat(dfd, base_of(path), 0);
    if (fd >= 0) close(fd);
    if (dfd >= 0) { fsync(dfd); close(dfd); }
    return ok ? 0 : -1;
}

/* ---- requests ---- */

static double num(const JDoc *d, const char *k) { const JVal *v = json_get(d->root, k); return v && v->type == J_NUM ? v->num : 0; }
static const char *str(const JDoc *d, const char *k) { const JVal *v = json_get(d->root, k); return v && v->type == J_STR ? v->str : ""; }

/* the memory file, sealed and exactly what the request says it is */
static const char *take_buf(const JDoc *d, size_t *size, uint8_t sha[32]) {
    struct stat st;
    uint8_t want[32], sig[8];
    const char *h = str(d, "sha");
    if (buf_fd < 0 || strlen(h) != 64 || hex_decode(h, want, 32)) return "bad-request";
    if (fcntl(buf_fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL)) return "bad-request";
    if (fstat(buf_fd, &st) || st.st_size < 64 || st.st_size > (off_t)VPLACE_MAX || (double)st.st_size != num(d, "size")) return "bad-request";
    if (sha_fd(buf_fd, sha) || memcmp(sha, want, 32) || pread(buf_fd, sig, 8, 0) != 8) return "bad-request";
    /* a vault and nothing else: KDBX, or .lvault */
    if (memcmp(sig, "\x03\xd9\xa2\x9a\x67\xfb\x4b\xb5", 8) && memcmp(sig, "LORDVLT\x1a", 8)) return "bad-request";
    *size = (size_t)st.st_size;
    return NULL;
}

static void set_where(Where *w, const char *kind, const char *path) {
    char point[PATH_MAX], fs[64], hp[PATH_MAX], hf[64], dir[PATH_MAX];
    memset(w, 0, sizeof *w);
    snprintf(w->kind, sizeof w->kind, "%s", !strcmp(kind, "lvault") ? "lvault" : "kdbx");
    snprintf(w->path, sizeof w->path, "%s", path);
    if (!parent_of(path, dir, sizeof dir) && !mount_of(dir, point, sizeof point, fs, sizeof fs) && !mount_of(g_home, hp, sizeof hp, hf, sizeof hf) && strcmp(point, hp) && strcmp(point, "/"))
        snprintf(w->disk, sizeof w->disk, "%s", point);
}

static const char *state_of(const Where *w) {
    const char *s = disk_state(w);
    struct stat st;
    if (s[0]) return s;
    return lstat(w->path, &st) || !S_ISREG(st.st_mode) ? "missing" : "ok";
}

static void default_path(char *out, size_t n) { if (joined(out, n, g_dir, DEFAULT_FILE)) out[0] = 0; }

static void where_json(char *out, size_t n) {
    static char nm[2 * PATH_MAX], od[2 * PATH_MAX + 200], dk[PATH_MAX];
    char m1[128];
    snprintf(m1, sizeof m1, "/media/%s", g_user);
    od[0] = 0;
    if (R.old.path[0]) {
        char def[PATH_MAX];
        default_path(def, sizeof def);
        names_json(R.old.path, nm, sizeof nm);
        snprintf(od, sizeof od, ",\"old\":{\"kind\":\"%s\",\"date\":%lld,\"state\":\"%s\",\"own\":%s,%s}", R.old.kind, R.old_date, state_of(&R.old),
                 !strcmp(def, R.old.path) ? "true" : "false", nm);
    }
    if (!R.now.path[0]) { snprintf(out, n, "{\"ok\":true,\"state\":\"none\"%s}", od); return; }
    names_json(R.now.path, nm, sizeof nm);
    jstr(dk, sizeof dk, R.now.disk[0] ? base_of(R.now.disk) : "");
    snprintf(out, n, "{\"ok\":true,\"state\":\"%s\",\"kind\":\"%s\",\"disk\":\"%s\",\"removable\":%s,%s%s}", state_of(&R.now), R.now.kind, dk,
             under(R.now.path, m1) || !strncmp(R.now.path, "/run/media/", 11) ? "true" : "false", nm, od);
}

static void answer(char *rep, size_t n, const char *why) { if (why) snprintf(rep, n, "{\"error\":\"%s\"}", why); else snprintf(rep, n, "{\"ok\":true}"); }
static void wake(void) { if (wake_fd >= 0) { uint64_t one = 1; ssize_t r = write(wake_fd, &one, sizeof one); (void)r; } }

static void handle(const JDoc *d, char *rep, size_t rn, int *outfd) {
    const char *op = str(d, "op"), *why = NULL;
    size_t size = 0;
    uint8_t sha[32];
    if (!strcmp(op, "where")) { where_json(rep, rn); return; }
    if (!strcmp(op, "read")) {
        /* the vault, or the one before ("old") */
        const Where *w = json_get(d->root, "old") ? &R.old : &R.now;
        int dfd = -1, fd = -1, older = 0;
        if (json_get(d->root, "kept")) {                     /* the last copy: its disk isn't there, or the file is damaged */
            fd = w->path[0] ? kept_newest(base_of(w->path)) : -1;
            *outfd = fd;
            if (fd < 0) answer(rep, rn, "missing"); else snprintf(rep, rn, "{\"ok\":true,\"kind\":\"%s\"}", w->kind);
            return;
        }
        why = w->path[0] ? disk_state(w) : "none";
        if (!why[0]) {
            dfd = open_parent(w->path);
            fd = dfd >= 0 ? open_file(dfd, base_of(w->path)) : -1;
            why = fd >= 0 ? NULL : errno == EACCES ? "readonly" : "missing";
        }
        /* "peek": only to look at it. lord-vault doesn't take it in, so it isn't the version it knows, and a save goes on
         * noticing that it changed */
        if (fd >= 0 && w == &R.now && !json_get(d->root, "peek")) {
            if (sha_fd(fd, seen)) why = "io"; else { have_seen = 1; older = kept_older(base_of(w->path), seen); }
        }
        if (dfd >= 0) close(dfd);
        if (why) { if (fd >= 0) close(fd); answer(rep, rn, why); return; }
        *outfd = fd;
        snprintf(rep, rn, "{\"ok\":true,\"kind\":\"%s\"%s}", w->kind, older ? ",\"older\":true" : "");
        return;
    }
    if (!strcmp(op, "good")) {                               /* lord-vault opened what it read: that version is worth keeping */
        int dfd = R.now.path[0] && !disk_state(&R.now)[0] ? open_parent(R.now.path) : -1, fd = dfd >= 0 ? open_file(dfd, base_of(R.now.path)) : -1;
        if (fd >= 0 && known(fd)) keep(fd, base_of(R.now.path));
        if (fd >= 0) close(fd);
        if (dfd >= 0) close(dfd);
        answer(rep, rn, NULL);
        return;
    }
    if (!strcmp(op, "forget")) {
        /* a key or a password was taken away: of the copies here, only the one of the vault as it is now stays. The same however
         * many times it is asked, so an answer that gets lost is asked for again */
        int dfd = R.now.path[0] && !disk_state(&R.now)[0] ? open_parent(R.now.path) : -1, fd = dfd >= 0 ? open_file(dfd, base_of(R.now.path)) : -1;
        int left = fd >= 0 && known(fd) ? (keep(fd, base_of(R.now.path)), kept_only(seen)) : -1;
        if (fd >= 0) close(fd);
        if (dfd >= 0) close(dfd);
        if (left < 0) answer(rep, rn, "missing"); else snprintf(rep, rn, "{\"ok\":true,\"left\":%d}", left);
        return;
    }
    if (!strcmp(op, "buf")) {
        if (buf_fd >= 0) close(buf_fd);
        buf_fd = memfd_create("lordos-vault", MFD_CLOEXEC | MFD_ALLOW_SEALING);
        if (buf_fd >= 0) *outfd = fcntl(buf_fd, F_DUPFD_CLOEXEC, 3);
        answer(rep, rn, *outfd >= 0 ? NULL : "io");
        return;
    }
    if (!strcmp(op, "save")) {
        int theirs = -1, r = -1;
        const JVal *ag = json_get(d->root, "again");
        if (!R.now.path[0]) why = "none";
        else if (!(why = take_buf(d, &size, sha))) r = save(&R.now, size, sha, ag && ag->type == J_BOOL && ag->num != 0, SV_WHOLE, &theirs, &why);
        if (r == 1) {                                        /* lord-vault merges what is there now, and that is what it will know */
            if (sha_fd(theirs, seen)) { close(theirs); answer(rep, rn, "io"); return; }
            *outfd = theirs;
            snprintf(rep, rn, "{\"ok\":true,\"changed\":true}");
            return;
        }
        answer(rep, rn, r ? (why ? why : "io") : NULL);
        return;
    }
    if (!strcmp(op, "stage") || !strcmp(op, "commit") || !strcmp(op, "unstage")) {
        int theirs = -1, r = -1, part = op[0] == 's' ? SV_STAGE : SV_COMMIT;
        if (!R.now.path[0]) why = "none";
        else if (op[0] == 'u') {
            char tmp[300];
            int dfd = have_staged && !disk_state(&R.now)[0] ? open_parent(R.now.path) : -1;
            snprintf(tmp, sizeof tmp, "%.255s" TMP_SUFFIX, base_of(R.now.path));
            if (dfd >= 0) { unlinkat(dfd, tmp, 0); close(dfd); }
            r = have_staged = 0;
        } else if (part == SV_STAGE) { have_staged = 0; if (!(why = take_buf(d, &size, sha))) r = save(&R.now, size, sha, 0, part, &theirs, &why); }
        else if (!have_staged) why = "gone";
        else { memcpy(sha, staged, 32); have_staged = 0; r = save(&R.now, 0, sha, 0, part, &theirs, &why); }
        if (r == 1) {
            if (sha_fd(theirs, seen)) { close(theirs); answer(rep, rn, "io"); return; }
            *outfd = theirs;
            snprintf(rep, rn, "{\"ok\":true,\"changed\":true}");
            return;
        }
        *outfd = r ? -1 : theirs;
        answer(rep, rn, r ? (why ? why : "io") : NULL);
        return;
    }
    static Cand cc;                                          /* with mu held */
    Cand *c = cand_get(num(d, "to"), &cc) ? &cc : NULL;
    unsigned tok = c ? c->token : 0;
    if (!strcmp(op, "new")) {
        if (!c || c->existing || c->made) why = "gone";
        else if (!(why = take_buf(d, &size, sha)) && !make_new(c, size, sha, &why)) cand_put(tok, c);
        answer(rep, rn, why);
        return;
    }
    if (!strcmp(op, "check")) {                              /* the chosen file's bytes, from the disk */
        int dfd = c && (c->existing || c->made) ? open_parent(c->path) : -1, fd = dfd >= 0 ? open_file(dfd, base_of(c->path)) : -1;
        if (dfd >= 0) close(dfd);
        if (fd >= 0) { posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED); if (c->existing && sha_fd(fd, c->sha)) { close(fd); fd = -1; } else if (c->existing) cand_put(tok, c); }
        *outfd = fd;
        answer(rep, rn, fd >= 0 ? NULL : "gone");
        return;
    }
    if (!strcmp(op, "undo")) {
        if (c && c->made) { answer(rep, rn, remove_if(c->path, c->sha) ? "io" : NULL); c->token = 0; cand_put(tok, c); }
        else answer(rep, rn, "gone");
        return;
    }
    if (!strcmp(op, "use")) {
        /* this is the vault from now on. before: what becomes of the one until now: "old" (kept, a conversion), "drop" (it
         * was copied here: a move) or "leave" */
        const char *kind = str(d, "kind"), *before = str(d, "before");
        if (!c || (!c->existing && !c->made)) { answer(rep, rn, "gone"); return; }
        if (c->existing) {
            char real[PATH_MAX];
            if ((why = vplace_check(c->path, 1, real, sizeof real, NULL)) || strcmp(real, c->path)) { answer(rep, rn, why ? why : "gone"); return; }
        }
        Where was = R.now, old = R.old;
        long long od = R.old_date;
        if (!was.path[0]) { set_where(&was, "lvault", ""); default_path(was.path, sizeof was.path); }
        struct stat st;
        int had = !lstat(was.path, &st);
        if (!strcmp(before, "old") && had && !R.old.path[0]) {   /* one from before that waits is never forgotten */
            R.old = was; R.old_date = (long long)time(NULL); }
        set_where(&R.now, kind, c->path);
        if (record_write()) { R.now = was; R.old = old; R.old_date = od; char def[PATH_MAX]; default_path(def, sizeof def); if (!strcmp(R.now.path, def)) memset(&R.now, 0, sizeof R.now); answer(rep, rn, "io"); return; }
        protect();
        STEP("used");
        if (!strcmp(before, "drop") && had && strcmp(was.path, R.now.path)) {
            /* the one here now was read back from the disk and holds the same: the one there goes, and stays among the
             * last versions */
            int dfd = disk_state(&was)[0] ? -1 : open_parent(was.path), fd = dfd >= 0 ? open_file(dfd, base_of(was.path)) : -1;
            uint8_t h[32];
            char def[PATH_MAX], bak[320];
            default_path(def, sizeof def);
            int own = !strcmp(was.path, def);
            if (fd >= 0 && !sha_fd(fd, h) && (own || (have_seen && !memcmp(h, seen, 32)))) {
                keep(fd, base_of(was.path));
                STEP("moved-kept");
                unlinkat(dfd, base_of(was.path), 0);
                if (own) { snprintf(bak, sizeof bak, "%.255s.bak", base_of(was.path)); unlinkat(dfd, bak, 0); }
                fsync(dfd);
                STEP("moved-gone");
            } else snprintf(rep, rn, "{\"ok\":true,\"left\":true}");
            if (fd >= 0) close(fd);
            if (dfd >= 0) close(dfd);
        }
        memcpy(seen, c->sha, 32);
        have_seen = 1;
        c->token = 0;
        cand_put(tok, c);
        if (!rep[0]) answer(rep, rn, NULL);
        wake();
        return;
    }
    if (!strcmp(op, "back")) {                               /* to the vault from before the conversion; the .kdbx stays where it is */
        char def[PATH_MAX];
        default_path(def, sizeof def);
        if (!R.old.path[0] || strcmp(state_of(&R.old), "ok")) { answer(rep, rn, "missing"); return; }
        Where was = R.now, old = R.old;
        R.now = R.old;
        memset(&R.old, 0, sizeof R.old);
        if (!strcmp(R.now.path, def)) memset(&R.now, 0, sizeof R.now);
        if (record_write()) { R.now = was; R.old = old; answer(rep, rn, "io"); return; }
        protect();
        have_seen = 0;
        STEP("back");
        answer(rep, rn, NULL);
        wake();
        return;
    }
    if (!strcmp(op, "old-delete")) {                         /* the person's, in Settings, after confirming */
        if (!R.old.path[0]) { answer(rep, rn, "missing"); return; }
        Where old = R.old;
        int dfd = disk_state(&old)[0] ? -1 : open_parent(old.path);
        char bak[320];
        snprintf(bak, sizeof bak, "%.255s.bak", base_of(old.path));
        if (dfd < 0 || (unlinkat(dfd, base_of(old.path), 0) && errno != ENOENT)) { if (dfd >= 0) close(dfd); answer(rep, rn, "io"); return; }
        unlinkat(dfd, bak, 0);
        fsync(dfd);
        close(dfd);
        STEP("old-gone");
        memset(&R.old, 0, sizeof R.old);
        if (record_write()) { answer(rep, rn, "io"); return; }
        protect();
        answer(rep, rn, NULL);
        return;
    }
    answer(rep, rn, "bad-request");
}

void vplace_handle(const char *json, size_t len, char *rep, size_t rn, int *outfd) {
    JDoc d;
    rep[0] = 0;
    *outfd = -1;
    if (!ready || json_parse(json, len, &d, NULL, 0)) { answer(rep, rn, "bad-request"); return; }
    if (!d.root || d.root->type != J_OBJ) { json_free(&d); answer(rep, rn, "bad-request"); return; }
    pthread_mutex_lock(&mu);
    handle(&d, rep, rn, outfd);
    pthread_mutex_unlock(&mu);
    json_free(&d);
}

/* ---- the thread: lord-vault's requests, and the folder ---- */

typedef struct { int ino, wd; char dir[PATH_MAX]; char state[16]; double due; } Watch;

static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }

/* looks at the vault again: its folder watched, its state told when it changes */
static void watch_look(Watch *w, int told) {
    char dir[PATH_MAX] = "", st[16] = "none";
    pthread_mutex_lock(&mu);
    if (R.now.path[0]) { parent_of(R.now.path, dir, sizeof dir); snprintf(st, sizeof st, "%s", state_of(&R.now)); }
    pthread_mutex_unlock(&mu);
    if (strcmp(dir, w->dir) || w->wd < 0) {
        if (w->wd >= 0) inotify_rm_watch(w->ino, w->wd);
        w->wd = dir[0] && w->ino >= 0 ? inotify_add_watch(w->ino, dir, IN_CLOSE_WRITE | IN_MOVED_TO | IN_MOVED_FROM | IN_DELETE | IN_CREATE | IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR | IN_DONT_FOLLOW) : -1;
        snprintf(w->dir, sizeof w->dir, "%s", dir);
    }
    if (strcmp(st, w->state)) {
        snprintf(w->state, sizeof w->state, "%s", st);
        if (told && notify_fn) { char j[96]; snprintf(j, sizeof j, "{\"op\":\"place-state\",\"state\":\"%s\"}", st); notify_fn(j); }
    }
}

/* after a pause since the last event: is it a version lord-vault doesn't know? */
static void watch_due(Watch *w) {
    int changed = 0;
    w->due = 0;
    pthread_mutex_lock(&mu);
    if (R.now.path[0] && !disk_state(&R.now)[0]) {
        int dfd = open_parent(R.now.path), fd = dfd >= 0 ? open_file(dfd, base_of(R.now.path)) : -1;
        changed = fd >= 0 && have_seen && !known(fd);
        if (fd >= 0) close(fd);
        if (dfd >= 0) close(dfd);
    }
    pthread_mutex_unlock(&mu);
    if (changed && notify_fn) notify_fn("{\"op\":\"place-changed\"}");
}

static void *serve(void *arg) {
    int s = (int)(intptr_t)arg;
    Watch w = { inotify_init1(IN_CLOEXEC | IN_NONBLOCK), -1, "", "", 0 };
    static char rep[4 * PATH_MAX + 600];
    watch_look(&w, 0);
    for (;;) {
        struct pollfd p[3] = { { s, POLLIN, 0 }, { w.ino, POLLIN, 0 }, { wake_fd, POLLIN, 0 } };
        double now = mono();
        int wait = w.due ? (w.due > now ? (int)(w.due - now) + 1 : 0) : 2000;     /* a disk that comes and goes: looked for every 2 s */
        if (poll(p, 3, wait) < 0 && errno != EINTR) break;
        if (p[0].revents) {
            VMsg m;
            if (vw_recv(s, &m, &vw_malloc)) break;           /* lord-vault is gone: so is this thread */
            int out = -1;
            vplace_handle(m.json ? m.json : "", m.json ? m.len : 0, rep, sizeof rep, &out);
            int r = vw_send(s, VW_REP, m.id, rep, strlen(rep), &out, out >= 0 ? 1 : 0);
            if (out >= 0) close(out);
            vw_msg_free(&m, &vw_malloc);
            if (r) break;
        }
        if (p[2].revents) { uint64_t v; ssize_t r = read(wake_fd, &v, sizeof v); (void)r; if (!running) break; }
        if (p[1].revents) {
            char b[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
            char name[300] = "";
            pthread_mutex_lock(&mu);
            snprintf(name, sizeof name, "%.299s", base_of(R.now.path));
            pthread_mutex_unlock(&mu);
            for (ssize_t n; (n = read(w.ino, b, sizeof b)) > 0;) for (char *q = b; q < b + n;) {
                const struct inotify_event *e = (const struct inotify_event *)q;
                if (e->mask & (IN_IGNORED | IN_DELETE_SELF | IN_MOVE_SELF | IN_UNMOUNT)) { if (e->wd == w.wd) w.wd = -1; }
                if ((e->mask & IN_Q_OVERFLOW) || (e->len && !strcmp(e->name, name))) w.due = mono() + 400;
                q += sizeof *e + e->len;
            }
        }
        if (w.due && mono() >= w.due) watch_due(&w);
        watch_look(&w, 1);
    }
    if (w.ino >= 0) close(w.ino);
    close(s);
    return NULL;
}

int vplace_serve(int sock) {
    if (!ready) { close(sock); return -1; }
    pthread_mutex_lock(&mu);
    have_seen = 0;                                           /* a lord-vault just started knows nothing */
    running = 1;
    pthread_mutex_unlock(&mu);
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    int r = pthread_create(&srv_thread, &a, serve, (void *)(intptr_t)sock);
    pthread_attr_destroy(&a);
    if (r) close(sock);
    return r ? -1 : 0;
}

int vplace_init(const char *home, const char *user, void (*notify)(const char *json)) {
    char h[PATH_MAX];
    if (!home || !realpath(home, h)) return -1;
    pthread_mutex_lock(&mu);
    snprintf(g_home, sizeof g_home, "%s", h);
    snprintf(g_user, sizeof g_user, "%s", user && user[0] ? user : "-");
    if (joined(g_dir, sizeof g_dir, g_home, ".local/share/lordos/vault")) { pthread_mutex_unlock(&mu); return -1; }
    notify_fn = notify;
    if (wake_fd < 0) wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    record_read();
    protect();
    ready = 1;
    pthread_mutex_unlock(&mu);
    return 0;
}

void vplace_stop(void) { running = 0; wake(); }
