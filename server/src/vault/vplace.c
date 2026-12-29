/* vplace.c — see vplace.h. */
#include "vplace.h"
#include "vlist.h"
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
#include <sys/vfs.h>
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

/* vault: whose it is, 32 hex digits lord-vault reads inside it once it opens; "" until then. What is kept here of a vault is in
 * v-<that>, and nowhere else */
typedef struct { char kind[8]; char path[PATH_MAX]; char disk[PATH_MAX]; char vault[33]; int in; } Where;          /* disk: its mount point when it isn't the home's. in: that identity is in the file (the others' only) */
typedef struct {
    Where now, old;             /* now.path "" : the default vault. old: the one before a conversion, until the person deletes it */
    long long old_date;
    char made[33];              /* the identity of the vault that was made from old, in the write that made it the one of now. Another version drops it when it
                                 * writes this record, as anything it doesn't know: then nobody can say any more what old is to now */
} Record;
/* now was converted from old: only then everything in old is in now, and old may be deleted, or be written with what now has */
static int converted(const Record *r) { return r->old.path[0] && r->now.path[0] && r->made[0] && !strcmp(r->made, r->now.vault); }
static char g_home[PATH_MAX], g_user[80], g_dir[PATH_MAX];       /* g_dir: ~/.local/share/lordos/vault */
static int ready;

#define KEPT_LIST 64

/* One of the person's vaults (docs/PASSWORDS-VAULTS.md; AGENTS.md "Several vaults", V1). vps[0] is the principal, the one of
 * always, whose record is "place"; the others' are in the list ("vaults", vlist.h), and each has its folder, others/<no>.
 * Each is served by its own thread, so a slow disk only makes its own vault wait; V is the one this thread is about. */
typedef struct {
    int used, serving;                                           /* serving: threads that still use it */
    int fresh;                                                   /* being added: not in the list until it is used */
    unsigned no;
    pthread_mutex_t mu;
    Record r;
    uint8_t seen[32];                                            /* the version lord-vault last read or wrote */
    int have_seen;
    uint8_t got[32];                                             /* and the file it was last given to open, the vault's or a chosen one */
    int have_got;
    int alien;                                                   /* what it opened isn't the vault of the list this is (op_who) */
    uint8_t staged[32];                                          /* see save() */
    int have_staged;
    int buf_fd;                                                  /* the memory file lord-vault is filling */
    int wake_fd, running;
    int record_bad;                                              /* there is a record and it can't be read, or isn't one: where the vault is isn't known */
    _Atomic int same;                                            /* the number of the vault of the list this one was found to be a copy of, or -1 */
    VItem it;                                                    /* fresh: its name, colour and icon */
    /* room for the answers and the lists of kept versions of the thread that serves it. Never _Thread_local: every thread of
     * lord-server pays for that with its own stack */
    char kept[4][KEPT_LIST][280], nm[2 * PATH_MAX], od[2 * PATH_MAX + 200], dk[PATH_MAX];
} Vp;
static Vp vps[VLIST_MAX] = { { .used = 1, .mu = PTHREAD_MUTEX_INITIALIZER, .buf_fd = -1, .wake_fd = -1, .same = -1 } };
static _Thread_local Vp *V = &vps[0];
#define R (V->r)
static void (*notify_fn)(const char *json);                      /* the principal's lord-vault */
static void (*_Atomic notify_of_fn)(unsigned no, const char *json);      /* another's */

/* The list. list.v[0] is the principal, as "place" has it; on the disk from the second on. lmu: after a vault's own mu, never
 * before, and nothing slow is done with it held but writing the list itself */
static VList list;
static pthread_mutex_t lmu = PTHREAD_MUTEX_INITIALIZER;
static char list_home[PATH_MAX];                                 /* whose it is: read once for each home */
static void (*list_fn)(void);
static VPlaceCloud cloud;                                        /* a vault in step with an account (vcloud.c); set once, before any lord-vault */
static void cloud_event(int what) { if (cloud.event && R.now.vault[0]) cloud.event(R.now.vault, what); }

typedef struct { unsigned token; int existing, made, suggested, offered; unsigned long nth; time_t at; char path[PATH_MAX]; uint8_t sha[32]; } Cand;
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
    if (V->record_bad) return;                               /* what was protected stays so */
    if (V->no) { fsops_protect_vault(V->no, R.now.path); return; }
    fsops_protect_file(FSOPS_PF_VAULT, R.now.path);
    fsops_protect_file(FSOPS_PF_VAULT_OLD, R.old.path);
}

static int vault_ok(const char *v) { return strlen(v) == 32 && strspn(v, "0123456789abcdef") == 32; }
_Static_assert(VLIST_MAX - 1 == FSOPS_PF_COUNT - FSOPS_PF_VAULT_MORE, "a protected file for each vault");
static int path_ok(const char *p) {
    if (p[0] != '/' || strlen(p) >= PATH_MAX - 64) return 0;
    for (; *p; p++) if ((unsigned char)*p < 0x20 || *p == 0x7f) return 0;
    return 1;
}

static void record_read(void) {
    char p[PATH_MAX];
    memset(&R, 0, sizeof R);
    V->record_bad = 0;
    if (joined(p, sizeof p, g_dir, "place")) return;
    int fd = open(p, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    static char b[4 * PATH_MAX + 512];
    if (fd < 0) { V->record_bad = errno != ENOENT; return; }
    V->record_bad = 1;
    ssize_t n = fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || st.st_size >= (off_t)sizeof b ? -1 : read(fd, b, sizeof b - 1);
    close(fd);
    if (n <= 0) return;
    b[n] = 0;
    if (strncmp(b, "lordos-vault-place 1\n", 21)) return;
    V->record_bad = 0;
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
        else if (!strcmp(k, "made") && w == &R.old && vault_ok(v)) memcpy(R.made, v, 33);
        else if (!strcmp(k, "vault") && vault_ok(v)) memcpy(w->vault, v, 33);
    }
}

static void old_none(void) { memset(&R.old, 0, sizeof R.old); R.old_date = 0; R.made[0] = 0; }

/* the principal's whole record, new, then one rename: the moment a vault changes place */
static int place_write(void) {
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
    if (R.now.path[0] && R.now.vault[0]) fprintf(f, "vault %s\n", R.now.vault);
    if (R.old.path[0] && R.old.vault[0]) fprintf(f, "old-vault %s\n", R.old.vault);
    if (R.old.path[0] && R.made[0]) fprintf(f, "old-made %s\n", R.made);
    int bad = fflush(f) || fsync(fd);
    fclose(f);
    STEP("record-written");
    if (bad || rename(t, p)) { unlink(t); return -1; }
    STEP("record-renamed");
    int d = open(g_dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (d >= 0) { fsync(d); close(d); }
    return 0;
}

/* ---- the list ---- */

/* LordOS's folder of the vaults: where every other one is reached from. ~/.local may be a link of the person's; from here on none is
 * followed, one component at a time: another vault's lord-vault writes in others/<no>, and what it leaves there is only its own */
static int base_open(void) { return open(g_dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC); }
/* name in at, a folder of ours; made if it isn't there. at is closed. -1: errno */
static int down(int at, const char *name, int make) {
    struct stat st;
    if (at < 0) return -1;
    if (make) mkdirat(at, name, 0700);
    int fd = openat(at, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), e = errno;
    if (fd >= 0 && (fstat(fd, &st) || st.st_uid != geteuid())) { close(fd); fd = -1; e = EACCES; }
    close(at);
    errno = e;
    return fd;
}
/* a vault's folder: this one for the principal, others/<no> for each other */
static int vault_dir(unsigned no, int make) {
    char n[16];
    snprintf(n, sizeof n, "%u", no);
    return no ? down(down(base_open(), "others", make), n, make) : base_open();
}
static void own_name(const char *vault, char out[36]) { snprintf(out, 36, "v-%.32s", vault); }

/* root group hash and whether the identity is in the file, from what lord-vault keeps of a vault (vkdbx.c copy_write). 0 */
static int ways_head(unsigned no, const char *vault, int *id_in, uint8_t root[16]) {
    char n[36];
    uint8_t b[26];
    own_name(vault, n);
    int d = down(vault_dir(no, 0), n, 0), fd = d >= 0 ? openat(d, "ways", O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC) : -1;
    if (d >= 0) close(d);
    int ok = fd >= 0 && read(fd, b, sizeof b) == (ssize_t)sizeof b && !memcmp(b, "LORDWAY2", 8);
    if (fd >= 0) close(fd);
    if (ok) { *id_in = b[9]; memcpy(root, b + 10, 16); }
    return ok ? 0 : -1;
}
/* With lmu held: the vault of the list that this is, other than no: the same file, whatever its name; the same identity; or, when
 * one of the two hasn't an identity in its file, the same root group. Its number, or -1 */
static int listed(const char *path, const char *vault, int id_in, const uint8_t *root, unsigned no) {
    struct stat a, b;
    int there = path && path[0] && !stat(path, &a);
    for (int i = 0; i < list.n; i++) {
        const VItem *v = &list.v[i];
        if (v->no == no) continue;
        if (path && path[0] && v->path[0] && (!strcmp(v->path, path) || (there && !stat(v->path, &b) && a.st_dev == b.st_dev && a.st_ino == b.st_ino))) return (int)v->no;
        if (vault && vault[0] && !strcmp(v->vault, vault)) return (int)v->no;
        int in = 0;
        uint8_t r[16];
        if (root && v->vault[0] && !ways_head(v->no, v->vault, &in, r) && !(in && id_in) && !memcmp(r, root, 16)) return (int)v->no;
    }
    return -1;
}

static int list_file(const char *name, VList *to) {          /* 0 read; 1 there is none; -1 there is, and it isn't a list */
    char p[PATH_MAX];
    struct stat st;
    if (joined(p, sizeof p, g_dir, name)) return -1;
    int fd = open(p, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC), r = -1;
    if (fd < 0) return errno == ENOENT ? 1 : -1;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() && st.st_size > 0 && st.st_size <= (off_t)VLIST_TEXT) {
        char *b = malloc((size_t)st.st_size);
        size_t at = 0;
        for (ssize_t n; b && at < (size_t)st.st_size && (n = read(fd, b + at, (size_t)st.st_size - at)) != 0;) { if (n < 0) { if (errno == EINTR) continue; break; } at += (size_t)n; }
        if (b && at == (size_t)st.st_size) r = vlist_parse(to, b, at);
        free(b);
    }
    close(fd);
    return r;
}

/* With lmu held: the whole list, new, then one rename, with the one before beside it. With only the principal there is no list. */
static int list_write(void) {
    char p[PATH_MAX], t[PATH_MAX], o[PATH_MAX];
    if (joined(p, sizeof p, g_dir, "vaults") || joined(t, sizeof t, g_dir, "vaults.tmp") || joined(o, sizeof o, g_dir, "vaults.old")) return -1;
    char *b = malloc(VLIST_TEXT);
    int n = b ? vlist_text(&list, b, VLIST_TEXT) : -1;
    unlink(t);
    int fd = n > 0 ? open(t, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600) : -1;
    int bad = fd < 0 || write_all(fd, b, (size_t)n) || fsync(fd);
    static VList back;
    bad = bad || vlist_parse(&back, b, (size_t)n);           /* one that the next start wouldn't take is said now: the one there is goes on being it */
    if (fd >= 0) close(fd);
    free(b);
    STEP("list-written");
    if (bad) { unlink(t); return -1; }
    unlink(o);
    if (link(p, o)) { /* there was none, or this disk has no hard links: only the new one, then */ }
    STEP("list-kept");
    if (rename(t, p)) { unlink(t); return -1; }
    STEP("list-renamed");
    if (list.n < 2) { unlink(o); unlink(p); STEP("list-gone"); }      /* what it was before the second one */
    int d = open(g_dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (d >= 0) { fsync(d); close(d); }
    return 0;
}

static void item_where(VItem *v, const Where *w) {
    snprintf(v->kind, sizeof v->kind, "%s", w->path[0] ? w->kind : "lvault");
    snprintf(v->path, sizeof v->path, "%s", w->path);
    snprintf(v->disk, sizeof v->disk, "%s", w->path[0] ? w->disk : "");
    snprintf(v->vault, sizeof v->vault, "%s", w->path[0] ? w->vault : "");
    v->in = w->in;
}
static void where_item(Where *w, const VItem *v) {
    memset(w, 0, sizeof *w);
    if (!v->path[0]) return;
    snprintf(w->kind, sizeof w->kind, "%s", v->kind);
    snprintf(w->path, sizeof w->path, "%s", v->path);
    snprintf(w->disk, sizeof w->disk, "%s", v->disk);
    snprintf(w->vault, sizeof w->vault, "%s", v->vault);
    w->in = v->in;
}
/* the principal's name, colour and icon until somebody says others */
static void first_look(VItem *v) {
    if (!v->name[0]) vlist_name_of_file(v->path[0] ? v->path : "Passwords", v->name);
    if (!v->color[0]) snprintf(v->color, sizeof v->color, "%s", vlist_color_for(0));
    if (!v->icon[0]) snprintf(v->icon, sizeof v->icon, "%s", vlist_icon_or("person"));
}

/* where this thread's vault is, written. The principal's: "place", and the list follows it (if that fails, the next start puts it
 * right: settle). Another's: the list, which it enters now if it was being added. 0, or -1 and it isn't */
static int record_write(void) {
    int r = 0, told = 0;
    if (!V->no && place_write()) return -1;
    pthread_mutex_lock(&lmu);
    VItem *v = vlist_find(&list, V->no), was;
    int n = list.n;
    if (v) was = *v;
    else if (V->no && V->fresh && n > 0 && n < VLIST_MAX) { v = &list.v[list.n++]; *v = V->it; v->no = V->no; }
    if (!v) r = V->no ? -1 : 0;
    else if (R.now.path[0] || !V->no) {
        item_where(v, &R.now);
        first_look(&list.v[0]);
        if (list.n > 1) r = list_write();
        if (r && V->no) { if (n < list.n) list.n = n; else *v = was; } else { V->fresh = 0; r = 0; told = 1; }
    } else r = -1;
    pthread_mutex_unlock(&lmu);
    if (told && list_fn) list_fn();
    return r;
}

/* ---- which places ---- */

static int fs_local(const char *fs) {
    static const char *const ok[] = { "ext2", "ext3", "ext4", "btrfs", "xfs", "f2fs", "jfs", "bcachefs", "zfs", "nilfs2", "reiserfs",
                                      "vfat", "msdos", "exfat", "ntfs3", "ntfs", "fuseblk", "hfsplus", "hfs", "udf", "overlay", NULL };
    for (int i = 0; ok[i]; i++) if (!strcmp(fs, ok[i])) return 1;
    return 0;
}

static int (*_Atomic shared_fn)(const char *dir);
void vplace_set_shared(int (*fn)(const char *)) { shared_fn = fn; }
static int (*_Atomic safe_fn)(const char *dir);
void vplace_set_safe(int (*fn)(const char *)) { safe_fn = fn; }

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
    /* An open safe is ext4 on a mapped device under /media/<user>, like any disk, but it goes away when it closes, by itself too
     * (the screen's lock): the vault would be locked inside, and with it the safe's own password when Passwords keeps it. Having it
     * there, with the safe waiting for Passwords, is K8 (docs/PASSWORDS-KDBX.md 11), not approved yet */
    int (*sf)(const char *) = safe_fn;
    if (sf && sf(rdir)) return "safe";
    if (!strcmp(fs, "tmpfs") || !strcmp(fs, "ramfs") || !strcmp(fs, "devtmpfs")) return "temp";
    if (!fs_local(fs)) return "network";
    if (!fsops_allowed(rdir)) return !strncmp(rdir, "/tmp", 4) || !strncmp(rdir, "/var/tmp", 8) ? "temp" : "outside";
    if (strstr(rdir + 1, "/.")) return strstr(rdir, "/.Trash") || strstr(rdir, "/Trash/") ? "trash" : "hidden";
    if (fsops_protected(rdir)) return "protected";
    char and[PATH_MAX + 16];
    snprintf(and, sizeof and, "%s/Android", g_home);
    int (*sh)(const char *) = shared_fn;
    if (under(rdir, and) || (sh && sh(rdir))) return "shared";
    if (stat(rdir, &st) || !S_ISDIR(st.st_mode)) return "nofolder";
    if (st.st_uid != geteuid() || (st.st_mode & S_IWOTH && strcmp(fs, "vfat") && strcmp(fs, "exfat") && strncmp(fs, "ntfs", 4) && strcmp(fs, "fuseblk"))) return "others";
    if (faccessat(AT_FDCWD, rdir, W_OK | X_OK, AT_EACCESS)) return "readonly";
    if (!strcmp(rdir, g_home)) return "home";               /* the last one: vplace_suggested. Other apps can be kept out of a folder, not of the home (fsops_vault_cover) */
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
    /* a free one; else the oldest proposed while a name is typed (one for each letter); else the oldest */
    static unsigned long nth;
    Cand *c = NULL;
    for (int i = 0; i < 6; i++) {
        Cand *k = &cands[i];
        if (!k->token) { c = k; break; }
        int mere = k->suggested && !k->made, was = c && c->suggested && !c->made;
        if (!c || mere > was || (mere == was && k->nth < c->nth)) c = k;
    }
    memset(c, 0, sizeof *c);
    c->token = t;
    c->existing = existing;
    c->suggested = suggested;
    c->at = time(NULL);
    c->nth = ++nth;
    snprintf(c->path, sizeof c->path, "%s", real);
    pthread_mutex_unlock(&cmu);
    if (json) {
        static _Thread_local char nm[2 * PATH_MAX];
        names_json(real, nm, sizeof nm);
        snprintf(json, jn, "{\"token\":%u,%s,\"removable\":%s,\"fat\":%s}", t, nm, warn & VPW_REMOVABLE ? "true" : "false", warn & VPW_FAT ? "true" : "false");
    }
    return t;
}

static unsigned candidate(const char *path, int existing, int offered, const char **why, char *json, size_t jn);
static char loose[PATH_MAX];                               /* the last one refused for being loose in the home (vplace_bring) */
static int plain(const char *s) {
    if (!s || !s[0] || s[0] == '.' || strlen(s) > 120 || strchr(s, '/')) return 0;
    for (; *s; s++) if ((unsigned char)*s < 0x20 || *s == 0x7f) return 0;
    return 1;
}

unsigned vplace_candidate(const char *path, int existing, const char **why, char *json, size_t jn) { return candidate(path, existing, 0, why, json, jn); }
/* offered: opened from outside. The dialog's loose file isn't forgotten because of it */
static unsigned candidate(const char *path, int existing, int offered, const char **why, char *json, size_t jn) {
    char real[PATH_MAX];
    unsigned w = 0;
    const char *e = ready ? vplace_check(path, existing, real, sizeof real, &w) : "io";
    pthread_mutex_lock(&cmu);
    if (!offered) snprintf(loose, sizeof loose, "%s", e && existing && !strcmp(e, "home") ? path : "");
    pthread_mutex_unlock(&cmu);
    if (e) { *why = e; return 0; }
    unsigned t = cand_new(real, existing, 0, w, json, jn);
    pthread_mutex_lock(&cmu);
    for (int i = 0; i < 6; i++) if (t && cands[i].token == t) cands[i].offered = offered;
    pthread_mutex_unlock(&cmu);
    *why = t ? NULL : "io";
    return t;
}

/* the file the person has just chosen, loose in the home: moved to its folder as it is, never over another (docs/PASSWORDS-VAULTS.md 5) */
unsigned vplace_bring(const char *folder, const char **why, char *json, size_t jn) {
    char from[PATH_MAX], dir[PATH_MAX], to[PATH_MAX], real[PATH_MAX];
    unsigned char b[8] = { 0 };
    static const unsigned char sig[8] = { 0x03, 0xd9, 0xa2, 0x9a, 0x67, 0xfb, 0x4b, 0xb5 };
    struct stat st, s2;
    pthread_mutex_lock(&cmu);
    snprintf(from, sizeof from, "%s", loose);
    loose[0] = 0;
    pthread_mutex_unlock(&cmu);
    *why = "gone";
    if (!from[0] || !realpath(from, real)) return 0;
    char *base = strrchr(real, '/');
    *why = "name";
    if (!base || !plain(folder) || !plain(base + 1) || joined(dir, sizeof dir, g_home, folder) || joined(to, sizeof to, dir, base + 1)) return 0;
    *why = "notfile";
    int fd = open(real, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    int ours = fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() && read(fd, b, 8) == 8 && !memcmp(b, sig, 8);
    if (fd >= 0) close(fd);
    if (!ours) return 0;
    *why = "io";
    if (mkdir(dir, 0700) && errno != EEXIST) return 0;
    if (renameat2(AT_FDCWD, real, AT_FDCWD, to, RENAME_NOREPLACE)) { *why = errno == EEXIST ? "exists" : "io"; return 0; }
    unsigned t = !lstat(to, &s2) && s2.st_ino == st.st_ino && s2.st_dev == st.st_dev ? vplace_candidate(to, 1, why, json, jn) : 0;
    if (!t) renameat2(AT_FDCWD, to, AT_FDCWD, real, RENAME_NOREPLACE);       /* that folder can't hold it: back where it was */
    return t;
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
        if (e && strcmp(e, "exists") && strcmp(e, "home")) { *why = e; return 0; }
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
static _Atomic int away;                                   /* vplace_set_alone */
void vplace_set_alone(int yes) { away = !yes; }
int vplace_here(void) { return !away; }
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

/* The last versions of a vault, in its own folder here, v-<vault>/kept: <time, 13 digits>-<name>. The newest is the vault as it
 * was last read or saved here, so it is what "open the last copy" opens. A vault that hasn't said who it is keeps none. */
static int kept_list(DIR *d, char v[KEPT_LIST][280]) {
    int n = 0;
    for (struct dirent *e; d && (e = readdir(d));) if (e->d_name[0] != '.' && strlen(e->d_name) > 14 && e->d_name[13] == '-' && n < KEPT_LIST) snprintf(v[n++], 280, "%.279s", e->d_name);
    for (int i = 1; i < n; i++) for (int j = i; j > 0 && strcmp(v[j - 1], v[j]) > 0; j--) { char t[280]; memcpy(t, v[j], 280); memcpy(v[j], v[j - 1], 280); memcpy(v[j - 1], t, 280); }
    return n;
}
/* its folder, made if make; kept: the one inside */
static int own_dir(const Where *w, int kept, int make) {
    char n[36];
    if (!vault_ok(w->vault)) return -1;
    own_name(w->vault, n);
    int fd = down(vault_dir(V->no, make), n, make);
    if (kept) fd = down(fd, "kept", make);
    return fd;
}
static DIR *kept_open(const Where *w, int make) {
    int fd = own_dir(w, 1, make);
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d && fd >= 0) close(fd);
    return d;
}

/* the newest one (at 0), or the one before it (1)…: its descriptor, or -1 */
static int kept_at(const Where *w, int at) {
    char (*v)[280] = V->kept[0];
    DIR *d = kept_open(w, 0);
    int n = kept_list(d, v), fd = at >= 0 && at < n ? open_file(dirfd(d), v[n - 1 - at]) : -1;
    if (d) closedir(d);
    return fd;
}
static int kept_newest(const Where *w) { return kept_at(w, 0); }

/* The newest one stays until the person takes it out, apart from the last ones: it may be nowhere else ("later-…") */
static void kept_apart(const Where *w) {
    char (*v)[280] = V->kept[1];
    DIR *d = kept_open(w, 0);
    int n = kept_list(d, v);
    char p[300];
    if (n) { snprintf(p, sizeof p, "later-%.280s", v[n - 1]); syscall(SYS_renameat2, dirfd(d), v[n - 1], dirfd(d), p, RENAME_NOREPLACE); }
    if (d) closedir(d);
}

/* the version that was the last one when an older one was put back in its place */
static int kept_later(const Where *w) {
    DIR *d = kept_open(w, 0);
    char best[280] = "";
    for (struct dirent *e; d && (e = readdir(d));) if (!strncmp(e->d_name, "later-", 6) && strcmp(e->d_name, best) > 0) snprintf(best, sizeof best, "%.279s", e->d_name);
    int fd = best[0] ? open_file(dirfd(d), best) : -1;
    if (d) closedir(d);
    return fd;
}

/* a version with these contents is among the kept ones, and isn't the newest: somebody put an old one back */
static int kept_older(const Where *w, const uint8_t sha[32], int pin) {
    char (*v)[280] = V->kept[2];
    DIR *d = kept_open(w, 0);
    int n = kept_list(d, v), older = 0;
    for (int i = n - 1; i >= 0; i--) {
        uint8_t h[32];
        int fd = open_file(dirfd(d), v[i]), same = fd >= 0 && !sha_fd(fd, h) && !memcmp(h, sha, 32);
        if (fd >= 0) close(fd);
        if (same) { older = i < n - 1; break; }
    }
    /* what is later than it may be nowhere else now: it stays until the person takes it out ("later-…", not counted in keep) */
    if (older && pin) { char p[300]; snprintf(p, sizeof p, "later-%.280s", v[n - 1]); syscall(SYS_renameat2, dirfd(d), v[n - 1], dirfd(d), p, RENAME_NOREPLACE); }
    if (d) closedir(d);
    return older;
}

/* fd's contents kept as the newest, unless they already are; and then the oldest go, over VPLACE_KEPT */
static void keep(const Where *w, int fd) {
    char (*v)[280] = V->kept[3];
    char p[300];
    uint8_t h[32], o[32];
    DIR *d = sha_fd(fd, h) ? NULL : kept_open(w, 1);
    if (!d) return;
    int was = kept_newest(w), same = was >= 0 && !sha_fd(was, o) && !memcmp(h, o, 32);
    if (was >= 0) close(was);
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    long long ms = (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    int n = kept_list(d, v);
    if (n) { long long l = strtoll(v[n - 1], NULL, 10); if (ms <= l) ms = l + 1; }      /* the clock went back: still the newest */
    if (same || ms > 9999999999999LL) { closedir(d); return; }
    snprintf(p, sizeof p, "%013lld-%.200s", ms, base_of(w->path));
    unlinkat(dirfd(d), ".new", 0);
    int f = openat(dirfd(d), ".new", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    char *b = malloc(1 << 16);
    off_t at = 0;
    int bad = !b || f < 0;
    for (ssize_t r; !bad && (r = pread(fd, b, 1 << 16, at)) != 0;) { if (r < 0) { if (errno == EINTR) continue; bad = 1; } else { bad = write_all(f, b, (size_t)r); at += r; } }
    free(b);
    bad = bad || fsync(f);
    if (f >= 0) close(f);
    if (bad || syscall(SYS_renameat2, dirfd(d), ".new", dirfd(d), p, RENAME_NOREPLACE)) unlinkat(dirfd(d), ".new", 0);
    else for (int i = 0; i < n + 1 - VPLACE_KEPT; i++) unlinkat(dirfd(d), v[i], 0);
    closedir(d);
}
/* the person took a key or a password away: of this vault's copies here, only the one with these contents stays, which is there.
 * By what is in them, whatever their name or date says. How many couldn't be removed */
static int kept_only(const Where *w, const uint8_t sha[32]) {
    DIR *d = kept_open(w, 0);
    int left = 0;
    if (!d) return 1;
    for (struct dirent *e; (e = readdir(d));) {
        uint8_t h[32];
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        int fd = open_file(dirfd(d), e->d_name), same = fd >= 0 && !sha_fd(fd, h) && !memcmp(h, sha, 32);
        if (fd >= 0) close(fd);
        if (!same && (!strncmp(e->d_name, "later-", 6) || unlinkat(dirfd(d), e->d_name, 0))) left++;      /* a later version than one put back isn't thrown away: it is said */
    }
    fsync(dirfd(d));
    closedir(d);
    return left;
}
static void keep_at(const Where *w, int dfd, const char *name) { int fd = open_file(dfd, name); if (fd >= 0) { keep(w, fd); close(fd); } }

/* lord-vault says whose the vault here is, once it has opened it: its folder is there from then on, with the file's name, for
 * the person to know it by */
static int vault_is(Where *w, const char *id) {
    if (!vault_ok(id)) return -1;
    Where is = *w;
    int fresh = strcmp(w->vault, id) != 0;
    memcpy(is.vault, id, 33);
    int fd = own_dir(&is, 0, 1);
    if (fd < 0) return -1;
    memcpy(w->vault, id, 33);
    int f = openat(fd, "name", O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0600);
    if (f >= 0) { write_all(f, base_of(w->path), strlen(base_of(w->path))); close(f); }
    close(fd);
    return fresh;
}
/* One of the others is whose it was from the day it was added. Its identity changes once at most: when the file had none, and what
 * it was given here gives way to the one another computer had put in it (vkdbx.c adopt_id). in: lord-vault read it in the file */
static int whose_ok(const Where *w, const char *id, int in) { return !V->no || !w->vault[0] || !strcmp(w->vault, id) || (in && !w->in); }

/* ---- the temporary file ----
 * It is ours until the moment the two names are swapped; from then on it is what was there: the version we knew, or one another
 * program had just written, which goes back at once. If both of us are killed in between, that version is only there. So before
 * swapping, v-<vault>/swap says what is being written and over what, and a temporary that is neither is never removed. */
static int swap_note(const Where *w, const uint8_t now[32], const uint8_t was[32]) {
    char t[2 * 65 + 2], a[65], b[65];
    int fd = own_dir(w, 0, 1), bad = 1;
    if (fd < 0) return w->vault[0] ? -1 : 0;                 /* one that hasn't said who it is yet: nothing of anybody's is in the file but ours */
    if (!now) bad = unlinkat(fd, "swap", 0) && errno != ENOENT;
    else {
        hex_encode(now, 32, a); hex_encode(was, 32, b);
        snprintf(t, sizeof t, "%s %s\n", a, b);
        unlinkat(fd, ".swap", 0);
        int f = openat(fd, ".swap", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        bad = f < 0 || write_all(f, t, strlen(t)) || fsync(f);
        if (f >= 0) close(f);
        bad = bad || renameat(fd, ".swap", fd, "swap") || fsync(fd);      /* before the swap it speaks of */
    }
    close(fd);
    return bad ? -1 : 0;
}
/* After a file took a name: the name, then the file again. On FAT a name says where the file starts and how long it is, and the
 * kernel only writes that in the name's place with the file itself: with the folder alone synced, a cut in the next seconds left
 * the vault empty (200 cuts, 2026-12-23). In this order the old version is whole until the new one is there; whoever replaces a
 * file keeps it open until this is done, so that its room isn't given to anything else before. */
static void name_synced(int dfd, const char *name) {
    fsync(dfd);
    int f = open_file(dfd, name);
    if (f >= 0) { fsync(f); close(f); }
    fsync(dfd);
}
/* Two names can't be exchanged safely: neither has a journal, and for a moment both would lead to the same file, which one of
 * them is about to remove. (The kernel does offer it on FAT.) */
static int no_exchange(int dfd) {
    struct statfs f;
    unsigned long t = fstatfs(dfd, &f) ? 0 : (unsigned long)f.f_type & 0xffffffff;
#ifdef VPLACE_TEST
    if (vplace_test_noswap) return 1;
#endif
    return t == 0x4d44 || t == 0x2011bab0;
}

static int swap_names(int dfd, const char *a, const char *b);
/* A temporary left by a cut: removed when it is known to be ours or the version before; put back in its place when it is the one
 * another program had just written; and otherwise left beside, as "<name>.1.kdbx": of the vault's family, so no app touches it
 * (fsops.c), and the person is told of it ("beside" in where_json). 0 when there is none any more. */
static int tmp_settle(const Where *w, int dfd) {
    char tmp[300], t[140] = "", seen_as[320];
    uint8_t now[32], was[32], h[32], c[32];
    const char *name = base_of(w->path);
    struct stat st;
    snprintf(tmp, sizeof tmp, "%.255s" TMP_SUFFIX, name);
    if (fstatat(dfd, tmp, &st, AT_SYMLINK_NOFOLLOW)) return errno == ENOENT ? 0 : -1;
    int o = own_dir(w, 0, 0), f = o >= 0 ? openat(o, "swap", O_RDONLY | O_NOFOLLOW | O_CLOEXEC) : -1;
    ssize_t n = f >= 0 ? read(f, t, sizeof t - 1) : -1;
    if (f >= 0) close(f);
    if (o >= 0) close(o);
    if (n != 130 || t[64] != ' ') return unlinkat(dfd, tmp, 0) ? -1 : 0;     /* no swap was under way: an unfinished write of ours */
    t[64] = t[129] = 0;
    int fd = open_file(dfd, tmp), cur = open_file(dfd, name);
    int ok = fd >= 0 && !hex_decode(t, now, 32) && !hex_decode(t + 65, was, 32) && !sha_fd(fd, h);
    int mine = ok && (!memcmp(h, now, 32) || !memcmp(h, was, 32));
    int back = ok && !mine && cur >= 0 && !sha_fd(cur, c) && !memcmp(c, now, 32);
    if (fd >= 0) close(fd);
    if (cur >= 0) close(cur);
    if (back && no_exchange(dfd)) back = 0;                  /* left beside instead */
    if (back) { if (swap_names(dfd, tmp, name)) return -1; fsync(dfd); }
    if (mine || back) return unlinkat(dfd, tmp, 0) ? -1 : 0;
    for (int i = 1; i < 100; i++) {
        snprintf(seen_as, sizeof seen_as, "%.240s.%d.kdbx", name, i);
        if (!syscall(SYS_renameat2, dfd, tmp, dfd, seen_as, RENAME_NOREPLACE)) return 0;
        if (errno != EEXIST) return -1;
    }
    return -1;
}

static int swap_names(int dfd, const char *a, const char *b) {
    if (vplace_test_noswap) { errno = EINVAL; return -1; }
    return (int)syscall(SYS_renameat2, dfd, a, dfd, b, RENAME_EXCHANGE);
}

static const char *io_word(int e) {
    return e == ENOSPC || e == EDQUOT || e == EFBIG ? "full" : e == EROFS || e == EACCES || e == EPERM ? "readonly" : "io";
}

/* The memory file's bytes as a new file in dfd, synced: 0 and its hash; *why otherwise. */
static int write_tmp(int dfd, const char *tmp, size_t size, const char **why) {
    int o = openat(dfd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (o < 0) { *why = io_word(errno); return -1; }
    STEP("tmp-made");
    void *m = size ? mmap(NULL, size, PROT_READ, MAP_PRIVATE, V->buf_fd, 0) : NULL;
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
static int same_file(int a, int fd) {                      /* a is closed */
    uint8_t x[32], y[32];
    int r = a >= 0 && !sha_fd(a, x) && !sha_fd(fd, y) && !memcmp(x, y, 32);
    if (a >= 0) close(a);
    return r;
}
static int known(int fd) { uint8_t h[32]; return V->have_seen && !sha_fd(fd, h) && !memcmp(h, V->seen, 32); }

/* Saves over the vault. 0; 1 changed by another program (*theirs: its bytes); -1 *why. again: the person said to put it
 * back where it was taken from.
 * A change of keys is saved in two steps, so that what is about to be the vault is read from the disk and opened before it
 * takes the place of the one there: SV_STAGE writes the new file beside and stops; SV_COMMIT does the rest, with that same
 * file. Between the two, the vault is the one of before. */
enum { SV_WHOLE, SV_STAGE, SV_COMMIT };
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
    if (part != SV_COMMIT) {                                 /* it may put another program's version back in its place: before looking */
        int had = cur >= 0;
        if (tmp_settle(w, dfd)) { *why = "io"; goto out; }
        if (had) { close(cur); cur = open_file(dfd, name); if (cur < 0) { *why = "missing"; goto out; } }
    }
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
        memcpy(V->staged, sha, 32);
        V->have_staged = 1;
        r = 0;
        goto out;
    }
    if (cur < 0) {                                           /* nothing there: never over something that appears now */
        if (syscall(SYS_renameat2, dfd, tmp, dfd, name, RENAME_NOREPLACE)) {
            struct stat st;
            if (errno == EEXIST || !fstatat(dfd, name, &st, AT_SYMLINK_NOFOLLOW) || renameat(dfd, tmp, dfd, name)) { *why = "io"; unlinkat(dfd, tmp, 0); goto out; }
        }
    } else if (swap_note(w, sha, V->seen)) { *why = "io"; unlinkat(dfd, tmp, 0); goto out; }
    else if (!no_exchange(dfd) && !swap_names(dfd, tmp, name)) {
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
        keep(w, out);
        close(out);
        STEP("kept");
        unlinkat(dfd, tmp, 0);
    } else {                                                 /* no swapping here (FAT): looked at once more, then over it */
        keep(w, cur);                                        /* the one we know, which is what goes */
        STEP("kept");
        int out = open_file(dfd, name);                      /* the last thing before the rename: what is left is that instant */
        if (out < 0 || !known(out)) { unlinkat(dfd, tmp, 0); if (out >= 0) { *theirs = out; r = 1; } else *why = "missing"; goto out; }
        close(out);
        if (renameat(dfd, tmp, dfd, name)) { *why = io_word(errno); unlinkat(dfd, tmp, 0); goto out; }
        STEP("renamed");
    }
    name_synced(dfd, name);                                  /* cur, the version before, is still open */
    STEP("saved");
    memcpy(V->seen, sha, 32);
    V->have_seen = 1;
    keep_at(w, dfd, name);
    STEP("new-kept");
    r = 0;
out:
    if (part != SV_STAGE) { struct stat t; if (fstatat(dfd, tmp, &t, AT_SYMLINK_NOFOLLOW) && errno == ENOENT) swap_note(w, NULL, NULL); }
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
    struct stat left;
    if (!fstatat(dfd, tmp, &left, AT_SYMLINK_NOFOLLOW)) { close(dfd); *why = "exists"; return -1; }      /* somebody's: not ours to remove */
    int r = write_tmp(dfd, tmp, size, why);
    if (!r && syscall(SYS_renameat2, dfd, tmp, dfd, base_of(c->path), RENAME_NOREPLACE)) {
        struct stat st;
        int e = errno;
        if (e != EEXIST && fstatat(dfd, base_of(c->path), &st, AT_SYMLINK_NOFOLLOW) && !renameat(dfd, tmp, dfd, base_of(c->path))) e = 0;
        if (e) { *why = e == EEXIST ? "exists" : io_word(e); unlinkat(dfd, tmp, 0); r = -1; }
    }
    STEP("new-renamed");
    if (!r) { name_synced(dfd, base_of(c->path)); c->made = 1; memcpy(c->sha, sha, 32); STEP("new-synced"); }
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
    if (V->buf_fd < 0 || strlen(h) != 64 || hex_decode(h, want, 32)) return "bad-request";
    if (fcntl(V->buf_fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL)) return "bad-request";
    if (fstat(V->buf_fd, &st) || st.st_size < 64 || st.st_size > (off_t)VPLACE_MAX || (double)st.st_size != num(d, "size")) return "bad-request";
    if (sha_fd(V->buf_fd, sha) || memcmp(sha, want, 32) || pread(V->buf_fd, sig, 8, 0) != 8) return "bad-request";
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

/* a version of the vault left beside it by tmp_settle: its name, or "" */
static void beside(const Where *w, char *out, size_t n) {
    int dfd = w->path[0] && !disk_state(w)[0] ? open_parent(w->path) : -1;
    struct stat st;
    out[0] = 0;
    for (int i = 1; dfd >= 0 && i < 100 && !out[0]; i++) { snprintf(out, n, "%.240s.%d.kdbx", base_of(w->path), i); if (fstatat(dfd, out, &st, AT_SYMLINK_NOFOLLOW)) { out[0] = 0; if (i > 3) break; } }
    if (dfd >= 0) close(dfd);
}

static void where_json(char *out, size_t n) {
    char *nm = V->nm, *od = V->od, *dk = V->dk;
    char m1[128];
    snprintf(m1, sizeof m1, "/media/%s", g_user);
    od[0] = 0;
    if (R.old.path[0]) {
        char def[PATH_MAX];
        default_path(def, sizeof def);
        names_json(R.old.path, nm, sizeof V->nm);
        snprintf(od, sizeof V->od, ",\"old\":{\"kind\":\"%s\",\"date\":%lld,\"state\":\"%s\",\"own\":%s,\"made\":%s,%s}", R.old.kind, R.old_date, state_of(&R.old),
                 !strcmp(def, R.old.path) ? "true" : "false", converted(&R) ? "true" : "false", nm);
    }
    if (!R.now.path[0]) { snprintf(out, n, "{\"ok\":true,\"state\":\"none\"%s}", od); return; }
    names_json(R.now.path, nm, sizeof V->nm);
    jstr(dk, sizeof V->dk, R.now.disk[0] ? base_of(R.now.disk) : "");
    char bs[300], bj[700], bm[760] = "";
    beside(&R.now, bs, sizeof bs);
    jstr(bj, sizeof bj, bs);
    if (bs[0]) snprintf(bm, sizeof bm, "\"beside\":\"%s\",", bj);
    snprintf(out, n, "{\"ok\":true,\"state\":\"%s\",\"kind\":\"%s\",\"vault\":\"%s\",\"disk\":\"%s\",\"removable\":%s,%s%s%s}", state_of(&R.now), R.now.kind, R.now.vault, dk,
             under(R.now.path, m1) || !strncmp(R.now.path, "/run/media/", 11) ? "true" : "false", bm, nm, od);
}

static void answer(char *rep, size_t n, const char *why) { if (why) snprintf(rep, n, "{\"error\":\"%s\"}", why); else snprintf(rep, n, "{\"ok\":true}"); }
static void wake_close(Vp *v) { if (v->wake_fd >= 0) close(v->wake_fd); v->wake_fd = -1; }       /* the number doesn't stay: it is somebody else's next */
static void wake(void) { if (V->wake_fd >= 0) { uint64_t one = 1; ssize_t r = write(V->wake_fd, &one, sizeof one); (void)r; } }

static int several(void) { pthread_mutex_lock(&lmu); int n = list.n; pthread_mutex_unlock(&lmu); return n > 1; }
/* with several vaults: is the one with this identity in the list already, as another one? */
static int another(const char *id) {
    if (!vault_ok(id)) return 0;
    pthread_mutex_lock(&lmu);
    int n = list.n > 1 || V->no ? listed(NULL, id, 0, NULL, V->no) : -1;
    pthread_mutex_unlock(&lmu);
    if (n >= 0) V->same = n;
    return n >= 0;
}

static int dup_cloexec(int fd) { return fd < 0 ? -1 : fcntl(fd, F_DUPFD_CLOEXEC, 3); }
/* ---- what is kept of a vault, from the principal's folder to its own ----
 * "Open Another…" with one vault leaves v-<identity>/ beside the principal's, with changes that may be waiting. Once that vault is
 * one of the list it goes to others/<no>/: in one rename; and if there is one there already (it was in the list, and an earlier
 * version opened it), file by file: what waits and the copies take names nobody has, the lists of what was taken away are put
 * together, and of the rest the one from here, which is later, stays. Doing it twice is the same as once.
 * And from others/<m>/, when no vault of the list has that number: it was in the list, and the list was lost or is an old one, or the
 * person didn't finish adding it. All the ones there are, each joined to the others; of the rest, the later one by its date. */
enum { OF_MAIN, OF_OLD, OF_KEPT };
static int bring_file(int from, int to, const char *n, int of) {
    char t[300];
    struct stat st;
    if (!strcmp(n, "forget") || !strcmp(n, "mail")) {        /* both, one after the other */
        size_t rec = n[0] == 'f' ? 16 : 17;
        uint8_t b[17 * 128];
        ssize_t got = 0;
        for (int k = 0; k < 2; k++) {
            int f = openat(k ? from : to, n, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
            ssize_t g = f >= 0 ? read(f, b + got, sizeof b - (size_t)got) : 0;
            if (f >= 0) close(f);
            if (g < 0 || got + g == (ssize_t)sizeof b) return -1;
            got += g - g % (ssize_t)rec;
        }
        unlinkat(to, ".list", 0);
        int f = openat(to, ".list", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        int bad = f < 0 || write_all(f, b, (size_t)got) || fsync(f);
        if (f >= 0) close(f);
        return bad || renameat(to, ".list", to, n) || fsync(to) || unlinkat(from, n, 0) ? -1 : 0;
    }
    if (!strcmp(n, "swap") && !fstatat(to, n, &st, AT_SYMLINK_NOFOLLOW)) return unlinkat(from, n, 0);
    if (!strncmp(n, "pending", 7)) {
        snprintf(t, sizeof t, "pending.kdbx");
        for (int i = 1; i < 1000 && syscall(SYS_renameat2, from, n, to, t, RENAME_NOREPLACE); i++) { if (errno != EEXIST) return -1; snprintf(t, sizeof t, "pending-%d.kdbx", i); }
        return !fstatat(from, n, &st, AT_SYMLINK_NOFOLLOW) ? -1 : 0;
    }
    if (of == OF_KEPT) {                                     /* its name says when it was: the same name is the same one, or the next moment that is free */
        char *rest = NULL;
        long long ms = strtoll(strncmp(n, "later-", 6) ? n : n + 6, &rest, 10);
        snprintf(t, sizeof t, "%.255s", n);
        for (int i = 1; i < 1000 && syscall(SYS_renameat2, from, n, to, t, RENAME_NOREPLACE); i++) {
            if (errno != EEXIST) return -1;
            int f = open_file(from, n), same = f >= 0 && same_file(open_file(to, t), f);
            if (f >= 0) close(f);
            if (same) return unlinkat(from, n, 0);
            snprintf(t, sizeof t, "%s%013lld%.200s", n[0] == 'l' ? "later-" : "", ms + i, rest ? rest : "");
        }
        return !fstatat(from, n, &st, AT_SYMLINK_NOFOLLOW) ? -1 : 0;
    }
    struct stat a;
    if (of == OF_OLD && !fstatat(to, n, &a, AT_SYMLINK_NOFOLLOW) && !fstatat(from, n, &st, AT_SYMLINK_NOFOLLOW) &&
        (a.st_mtim.tv_sec != st.st_mtim.tv_sec ? a.st_mtim.tv_sec > st.st_mtim.tv_sec : a.st_mtim.tv_nsec >= st.st_mtim.tv_nsec)) return unlinkat(from, n, 0);
    return renameat(from, n, to, n);
}
static int bring_from(int from, const char *id, int of) {    /* from is closed */
    char n[36];
    struct stat st;
    own_name(id, n);
    int to = vault_dir(V->no, 1), bad = from < 0 || to < 0;
    if (bad) goto out;
    if (fstatat(from, n, &st, AT_SYMLINK_NOFOLLOW)) { bad = errno != ENOENT; goto out; }
    if (!S_ISDIR(st.st_mode)) { bad = 1; goto out; }
    if (!syscall(SYS_renameat2, from, n, to, n, RENAME_NOREPLACE)) { STEP("brought"); goto out; }
    if (errno != EEXIST && errno != ENOTEMPTY) { bad = 1; goto out; }
    for (int k = 0; k < 2 && !bad; k++) {                    /* its copies, and then the folder itself */
        int f = down(dup_cloexec(from), n, 0), t = down(dup_cloexec(to), n, 1), up = k ? dup_cloexec(from) : dup_cloexec(f);
        if (!k) { f = down(f, "kept", 0); int e = errno; t = down(t, "kept", 1); errno = e; }
        if (f < 0) { bad = k || errno != ENOENT || t < 0; if (t >= 0) close(t); if (up >= 0) close(up); continue; }
        DIR *d = t >= 0 ? fdopendir(f) : NULL;
        if (!d) { close(f); if (t >= 0) close(t); if (up >= 0) close(up); bad = 1; continue; }
        for (struct dirent *e; !bad && (e = readdir(d));) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || (k && !strcmp(e->d_name, "kept"))) continue;
            bad = bring_file(f, t, e->d_name, k ? of : OF_KEPT) != 0;
            STEP("brought-one");
        }
        fsync(t);
        closedir(d);
        close(t);
        if (!bad) bad = unlinkat(up, k ? n : "kept", AT_REMOVEDIR) != 0;
        if (up >= 0) close(up);
    }
out:
    if (from >= 0) close(from);
    if (to >= 0) close(to);
    return bad ? -1 : 0;
}
static Vp *vp_of(unsigned no);
/* with lmu held: from every place where there may be something of it, to this vault's folder */
static int bring(const char *id) {
    char n[36], p[60];
    struct stat st;
    int bad = 0;
    if (!vault_ok(id)) return 0;
    own_name(id, n);
    for (unsigned last = 1000000000, m; last; last = m) {    /* the last number first: what it had there is the latest */
        int o = down(base_open(), "others", 0);
        DIR *d = o >= 0 ? fdopendir(o) : NULL;
        m = 0;
        if (!d) { if (o >= 0) close(o); break; }
        for (struct dirent *e; (e = readdir(d));) {
            char *end;
            unsigned long k = strtoul(e->d_name, &end, 10);
            if (e->d_name[0] < '1' || e->d_name[0] > '9' || *end || k >= last || k <= m || k == V->no || vlist_find(&list, (unsigned)k) || vp_of((unsigned)k)) continue;
            snprintf(p, sizeof p, "%lu/%s", k, n);
            if (!fstatat(dirfd(d), p, &st, AT_SYMLINK_NOFOLLOW)) m = (unsigned)k;
        }
        if (m) {
            bad |= bring_from(vault_dir(m, 0), id, OF_OLD) != 0;
            snprintf(p, sizeof p, "%u", m);
            unlinkat(dirfd(d), p, AT_REMOVEDIR);             /* if there is nothing else in it */
        }
        closedir(d);
    }
    if (V->no) bad |= bring_from(base_open(), id, OF_MAIN) != 0;
    return bad ? -1 : 0;
}

#define KIN_MAX 64
/* the identities of the v-<identity> in folder no; only the ones with a change that waits, if that is asked for. How many */
static int own_names(unsigned no, int waiting, char v[KIN_MAX][33]) {
    int fd = vault_dir(no, 0), n = 0;
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d) { if (fd >= 0) close(fd); return 0; }
    for (struct dirent *e; n < KIN_MAX && (e = readdir(d));) {
        if (strncmp(e->d_name, "v-", 2) || !vault_ok(e->d_name + 2)) continue;
        int hit = !waiting, f = hit ? -1 : down(dup_cloexec(dirfd(d)), e->d_name, 0);
        DIR *in = f >= 0 ? fdopendir(f) : NULL;
        if (!in && f >= 0) close(f);
        for (struct dirent *x; in && !hit && (x = readdir(in));) hit = !strncmp(x->d_name, "pending", 7);
        if (in) closedir(in);
        if (hit) snprintf(v[n++], 33, "%.32s", e->d_name + 2);
    }
    closedir(d);
    return n;
}
/* With lmu held: the changes that wait in the folder of a number that no vault of the list has, beside the principal's. There its lord-vault says
 * that they were never saved (vkdbx.c strays), and the vault they are of finds them when it is added (bring) */
static void waits_told(unsigned no) {
    char v[KIN_MAX][33];
    Vp *me = V;
    V = &vps[0];
    for (int i = 0, n = own_names(no, 1, v); i < n; i++) bring_from(vault_dir(no, 0), v[i], OF_OLD);
    V = me;
}
static void waits_told_all(void) {
    unsigned no[64];
    int n = 0, o = down(base_open(), "others", 0);
    DIR *d = o >= 0 ? fdopendir(o) : NULL;
    if (!d) { if (o >= 0) close(o); return; }
    for (struct dirent *e; n < 64 && (e = readdir(d));) {
        char *end;
        unsigned long k = strtoul(e->d_name, &end, 10);
        if (e->d_name[0] >= '1' && e->d_name[0] <= '9' && !*end && k < 1000000000 && !vlist_find(&list, (unsigned)k)) no[n++] = (unsigned)k;
    }
    for (int i = 0; i < n; i++) {
        char p[16];
        waits_told(no[i]);
        snprintf(p, sizeof p, "%u", no[i]);
        unlinkat(dirfd(d), p, AT_REMOVEDIR);                 /* if there is nothing else in it */
    }
    closedir(d);
}

/* ---- a file that doesn't say who it is ----
 * LordOS gives it an identity that is only here until its first save, so the next time it is added it would have another, and what was kept
 * under the first would be nobody's. It is known again by its root group; but a copy of the file has that too. So:
 *   the newest version kept is this very file, byte for byte: it is that vault. as: the identity it had
 *   it isn't, and there are changes that wait: they come to this vault's folder under the identity they have, and nothing of them goes in.
 *     lord-vault says so, and the person says whether it is that vault or a copy (vkdbx.c strays, op_join_kin)
 *   it isn't, and nothing waits: the versions stay where they are.
 * One that is being added looks in the folders of the ones of the list too: another copy of the file may have been told of those changes before, and
 * the person left them for this one. What a vault has under its own identity is never looked at.
 * With lmu held. 0; -1: something couldn't be brought */
static int kin(const char *id, int id_in, const uint8_t root[16], char as[33]) {
    static char v[KIN_MAX][33], w[KIN_MAX][33];
    unsigned no[65] = { 0 };
    int n = 1, bad = 0;                                      /* the principal's, and each folder that is nobody's in the list; or every one */
    int o = down(base_open(), "others", 0);
    DIR *d = o >= 0 ? fdopendir(o) : NULL;
    if (!d && o >= 0) close(o);
    for (struct dirent *e; d && n < 65 && (e = readdir(d));) {
        char *end;
        unsigned long k = strtoul(e->d_name, &end, 10);
        if (e->d_name[0] >= '1' && e->d_name[0] <= '9' && !*end && k < 1000000000 && k != V->no && (vlist_find(&list, (unsigned)k) ? V->fresh : !vp_of((unsigned)k))) no[n++] = (unsigned)k;
    }
    if (d) closedir(d);
    as[0] = 0;
    for (int f = 0; f < n; f++) {
        int c = own_names(no[f], 0, v), waits = own_names(no[f], 1, w);
        const VItem *whose = vlist_find(&list, no[f]);
        for (int i = 0; i < c; i++) {
            int in = 0, hit = 0;
            uint8_t r[16];
            char p[36];
            if (!strcmp(v[i], id) || (whose && !strcmp(v[i], whose->vault)) || ways_head(no[f], v[i], &in, r) || in || memcmp(r, root, 16)) continue;
            if (!as[0] && !id_in && V->have_got && (!V->no || !R.now.vault[0])) {
                uint8_t h[32];
                own_name(v[i], p);
                int at = down(down(vault_dir(no[f], 0), p, 0), "kept", 0), fd = -1;
                DIR *kd = at >= 0 ? fdopendir(at) : NULL;
                if (!kd && at >= 0) close(at);
                int q = kept_list(kd, V->kept[0]);
                if (q > 0) fd = open_file(dirfd(kd), V->kept[0][q - 1]);
                if (kd) closedir(kd);
                hit = fd >= 0 && !sha_fd(fd, h) && !memcmp(h, V->got, 32);
                if (fd >= 0) close(fd);
            }
            if (hit) memcpy(as, v[i], 33);
            else { for (int j = 0; j < waits && !hit; j++) hit = !strcmp(w[j], v[i]); if (!hit) continue; }
            bad |= (no[f] && whose ? bring_from(vault_dir(no[f], 0), v[i], OF_OLD) : bring(v[i])) != 0;
        }
    }
    return bad ? -1 : 0;
}

/* what is in that place isn't the vault the list says: another identity, and not the first that this file has; or another root group. Nothing is brought
 * for it, and nothing of the one that is of the list is given to it ("good") */
static int alien(const char *id, int in, const uint8_t root[16]) {
    int is = 0;
    uint8_t r[16];
    if (!V->no || !R.now.vault[0] || !strcmp(R.now.vault, id)) return 0;
    return !whose_ok(&R.now, id, in) || (!ways_head(V->no, R.now.vault, &is, r) && memcmp(r, root, 16));
}
/* {"op":"who","vault":…,"in":…,"root":…}: another vault than the principal, or one that is opened in its place, just decrypted: before lord-vault
 * looks for anything kept of it. "copy": it is one of the list already (section 7), and it isn't opened as another. "as": the identity
 * it was given here another time (kin) */
static void op_who(const JDoc *d, char *rep, size_t rn) {
    const char *id = str(d, "vault"), *rh = str(d, "root");
    const JVal *in = json_get(d->root, "in");
    uint8_t root[16];
    int id_in = in && in->type == J_BOOL && in->num != 0;
    if (!vault_ok(id) || strlen(rh) != 32 || hex_decode(rh, root, 16)) { answer(rep, rn, "bad-request"); return; }
    pthread_mutex_lock(&lmu);
    char as[33] = "", others[33];
    uint8_t was[16];
    int in_was = 0;
    /* the file of one of the list, chosen where it is now, and neither says who it is: the person says it, and its root group */
    if (V->no && !id_in && vault_ok(R.now.vault) && strcmp(R.now.vault, id) && !R.now.in && !ways_head(V->no, R.now.vault, &in_was, was) && !in_was && !memcmp(was, root, 16)) { memcpy(as, R.now.vault, 33); id = as; }
    V->alien = alien(id, id_in, root);
    int n = V->no || list.n > 1 ? listed(NULL, id, id_in, root, V->no) : -1, bad = n < 0 && !V->alien && (bring(id) || kin(id, id_in, root, as[0] ? others : as));
    pthread_mutex_unlock(&lmu);
    V->same = n;
    if (n < 0 && !bad && as[0]) snprintf(rep, rn, "{\"ok\":true,\"as\":\"%s\"}", as);
    else answer(rep, rn, n >= 0 ? "copy" : bad ? "io" : NULL);
}

/* is something kept under that identity in a folder that isn't this vault's: the principal's, or another's, listed or not */
static int kept_elsewhere(const char *id) {
    char n[36];
    struct stat st;
    own_name(id, n);
    int b = base_open(), hit = b < 0 || !fstatat(b, n, &st, AT_SYMLINK_NOFOLLOW) || errno != ENOENT;
    int o = hit ? -1 : openat(b, "others", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (!hit && o < 0) hit = errno != ENOENT;
    if (b >= 0) close(b);
    DIR *d = o >= 0 ? fdopendir(o) : NULL;
    if (o >= 0 && !d) { close(o); return 1; }
    for (struct dirent *e; d && !hit && (e = readdir(d));) {
        char p[300];
        if (e->d_name[0] == '.' || (unsigned)atoi(e->d_name) == V->no) continue;
        snprintf(p, sizeof p, "%s/%s", e->d_name, n);
        hit = !fstatat(dirfd(d), p, &st, AT_SYMLINK_NOFOLLOW);
    }
    if (d) closedir(d);
    return hit;
}
/* the versions kept under the identity it was given here, to the one its file says (whose_ok). The rest of that folder is lord-vault's,
 * which has moved it already (vkdbx.c carry_own). Cut anywhere, doing it again goes on */
static int kept_follow(const char *was, const char *id) {
    char a[36], b[36];
    own_name(was, a);
    own_name(id, b);
    int up = down(vault_dir(V->no, 0), a, 0), e = errno, f = down(dup_cloexec(up), "kept", 0), bad = 0;
    if (up < 0) return e == ENOENT ? 0 : -1;
    if (f < 0) { bad = errno != ENOENT; close(up); return bad ? -1 : 0; }
    int t = down(down(vault_dir(V->no, 1), b, 1), "kept", 1);
    DIR *d = t >= 0 ? fdopendir(f) : NULL;
    if (!d) { close(f); if (t >= 0) close(t); close(up); return -1; }
    for (struct dirent *n; !bad && (n = readdir(d));) {
        if (!strcmp(n->d_name, ".") || !strcmp(n->d_name, "..")) continue;
        bad = renameat(dirfd(d), n->d_name, t, n->d_name) != 0;      /* its name says when it was: the same name is the same version */
        STEP("kept-one");
    }
    bad = bad || fsync(t);
    closedir(d);
    close(t);
    if (!bad) unlinkat(up, "kept", AT_REMOVEDIR);
    close(up);
    return bad ? -1 : 0;
}

static int says_in(const JDoc *d) { const JVal *v = json_get(d->root, "in"); return v && v->type == J_BOOL && v->num != 0; }
static void handle(const JDoc *d, char *rep, size_t rn, int *outfd) {
    const char *op = str(d, "op"), *why = NULL;
    size_t size = 0;
    uint8_t sha[32];
    if (V->record_bad) { record_read(); protect(); }
    if (V->record_bad) {                                        /* said, never taken for "in the usual place"; the person may still open a file (check, use) */
        if (!strcmp(op, "where")) { snprintf(rep, rn, "{\"ok\":true,\"state\":\"unknown\"}"); return; }
        if (strcmp(op, "check") && strcmp(op, "use")) { answer(rep, rn, "io"); return; }
    }
    if (!strcmp(op, "where")) { where_json(rep, rn); return; }
    if (!strcmp(op, "who")) { op_who(d, rep, rn); return; }
    if (!strcmp(op, "read") && json_get(d->root, "cloud")) { /* what came from its account: this vault's, and only once it is known which it is */
        *outfd = cloud.open && R.now.vault[0] && !V->alien ? cloud.open(R.now.vault) : -1;
        answer(rep, rn, *outfd >= 0 ? NULL : "gone");
        return;
    }
    if (!strcmp(op, "cloud-done")) {
        const JVal *ch = json_get(d->root, "theirs");
        memset(sha, 0, 32);
        if (hex_decode(str(d, "sum"), sha, 32) || strlen(str(d, "sum")) != 64) memset(sha, 0, 32);
        if (cloud.done && R.now.vault[0]) cloud.done(R.now.vault, str(d, "result"), sha, ch && ch->type == J_BOOL && ch->num != 0);
        answer(rep, rn, NULL);
        return;
    }
    if (!strcmp(op, "read")) {
        /* the vault, or the one before ("old") */
        const Where *w = json_get(d->root, "old") ? &R.old : &R.now;
        if (json_get(d->root, "over") && !converted(&R)) { answer(rep, rn, "other"); return; }      /* old is going to be written with what now has: never another vault */
        int dfd = -1, fd = -1, older = 0;
        if (json_get(d->root, "kept")) {                     /* the last copy: its disk isn't there, or the file is damaged */
            fd = !w->path[0] ? -1 : json_get(d->root, "later") ? kept_later(w) : kept_at(w, (int)num(d, "n"));
            *outfd = fd;
            if (fd < 0) answer(rep, rn, "missing"); else snprintf(rep, rn, "{\"ok\":true,\"kind\":\"%s\"}", w->kind);
            return;
        }
        why = w->path[0] ? disk_state(w) : "none";
        if (!why[0]) {
            dfd = open_parent(w->path);
            if (dfd >= 0 && w == &R.now && !V->have_staged && !json_get(d->root, "peek")) tmp_settle(w, dfd);
            fd = dfd >= 0 ? open_file(dfd, base_of(w->path)) : -1;
            why = fd >= 0 ? NULL : errno == EACCES ? "readonly" : "missing";
        }
        /* "peek": only to look at it. lord-vault doesn't take it in, so it isn't the version it knows, and a save goes on
         * noticing that it changed */
        if (fd >= 0 && w == &R.now && !json_get(d->root, "peek")) {
            if (sha_fd(fd, V->seen)) why = "io"; else { V->have_seen = V->have_got = 1; memcpy(V->got, V->seen, 32); older = kept_older(w, V->seen, 0); }
        }
        if (dfd >= 0) close(dfd);
        if (why) { if (fd >= 0) close(fd); answer(rep, rn, why); return; }
        *outfd = fd;
        snprintf(rep, rn, "{\"ok\":true,\"kind\":\"%s\"%s}", w->kind, older ? ",\"older\":true" : "");
        return;
    }
    if (!strcmp(op, "good")) {                               /* lord-vault opened what it read: that version is worth keeping */
        int dfd = R.now.path[0] && !disk_state(&R.now)[0] ? open_parent(R.now.path) : -1, fd = dfd >= 0 ? open_file(dfd, base_of(R.now.path)) : -1;
        /* it opened, and it is this vault: another one may have been put in that place */
        const char *id = str(d, "vault");
        int in = says_in(d), moves = V->no && R.now.vault[0] && vault_ok(id) && strcmp(R.now.vault, id);
        why = !R.now.path[0] ? NULL : another(id) ? "copy" : V->alien || !whose_ok(&R.now, id, in) || (moves && kept_elsewhere(id)) ? "other" : moves && kept_follow(R.now.vault, id) ? "io" : NULL;
        if (why) { if (fd >= 0) close(fd); if (dfd >= 0) close(dfd); answer(rep, rn, why); return; }
        Where was = R.now;
        int fresh = R.now.path[0] ? vault_is(&R.now, id) : -1;
        if (fresh >= 0 && V->no && in && !R.now.in) fresh = R.now.in = 1;
        if (fresh > 0 && record_write()) { R.now = was; fresh = -1; }
        if (fresh >= 0 && fd >= 0 && known(fd)) { if (json_get(d->root, "apart") && !same_file(kept_newest(&R.now), fd)) kept_apart(&R.now); kept_older(&R.now, V->seen, 1); keep(&R.now, fd); }
        if (fd >= 0) close(fd);
        if (dfd >= 0) close(dfd);
        answer(rep, rn, fresh < 0 ? "io" : NULL);
        if (fresh >= 0) cloud_event(VPC_OPENED);
        return;
    }
    if (!strcmp(op, "forget")) {
        /* a key or a password was taken away: of the copies here, only the one of the vault as it is now stays. The same however
         * many times it is asked, so an answer that gets lost is asked for again. The vault is named: if it isn't the one in this
         * place, or none is named, the copies here are another's and none is touched */
        if (!R.now.vault[0] || strcmp(str(d, "vault"), R.now.vault)) { answer(rep, rn, "other"); return; }
        int dfd = R.now.path[0] && !disk_state(&R.now)[0] ? open_parent(R.now.path) : -1, fd = dfd >= 0 ? open_file(dfd, base_of(R.now.path)) : -1;
        if (fd >= 0 && known(fd)) keep(&R.now, fd);
        if (fd >= 0) close(fd);
        /* they are in our folder, so the vault's disk isn't needed; but not one goes until the version of now is among them */
        uint8_t h[32];
        fd = V->have_seen && R.now.path[0] ? kept_newest(&R.now) : -1;
        int left = fd >= 0 && !sha_fd(fd, h) && !memcmp(h, V->seen, 32) ? kept_only(&R.now, V->seen) : -1;
        if (fd >= 0) close(fd);
        if (dfd >= 0) close(dfd);
        if (left < 0) answer(rep, rn, "missing"); else snprintf(rep, rn, "{\"ok\":true,\"left\":%d}", left);
        return;
    }
    if (!strcmp(op, "buf")) {
        if (V->buf_fd >= 0) close(V->buf_fd);
        V->buf_fd = memfd_create("lordos-vault", MFD_CLOEXEC | MFD_ALLOW_SEALING);
        if (V->buf_fd >= 0) *outfd = fcntl(V->buf_fd, F_DUPFD_CLOEXEC, 3);
        answer(rep, rn, *outfd >= 0 ? NULL : "io");
        return;
    }
    if (!strcmp(op, "save")) {
        int theirs = -1, r = -1;
        const JVal *ag = json_get(d->root, "again");
        if (!R.now.path[0]) why = "none";
        else if (!(why = take_buf(d, &size, sha))) r = save(&R.now, size, sha, ag && ag->type == J_BOOL && ag->num != 0, SV_WHOLE, &theirs, &why);
        if (r == 1) {                                        /* lord-vault merges what is there now, and that is what it will know */
            if (sha_fd(theirs, V->seen)) { close(theirs); answer(rep, rn, "io"); return; }
            *outfd = theirs;
            snprintf(rep, rn, "{\"ok\":true,\"changed\":true}");
            return;
        }
        answer(rep, rn, r ? (why ? why : "io") : NULL);
        if (!r) cloud_event(VPC_SAVED);
        return;
    }
    if (!strcmp(op, "stage") || !strcmp(op, "commit") || !strcmp(op, "unstage")) {
        int theirs = -1, r = -1, part = op[0] == 's' ? SV_STAGE : SV_COMMIT;
        if (!R.now.path[0]) why = "none";
        else if (op[0] == 'u') {
            char tmp[300];
            int dfd = V->have_staged && !disk_state(&R.now)[0] ? open_parent(R.now.path) : -1;
            snprintf(tmp, sizeof tmp, "%.255s" TMP_SUFFIX, base_of(R.now.path));
            if (dfd >= 0) { unlinkat(dfd, tmp, 0); close(dfd); }
            r = V->have_staged = 0;
        } else if (part == SV_STAGE) { V->have_staged = 0; if (!(why = take_buf(d, &size, sha))) r = save(&R.now, size, sha, 0, part, &theirs, &why); }
        else if (!V->have_staged) why = "gone";
        else { memcpy(sha, V->staged, 32); V->have_staged = 0; r = save(&R.now, 0, sha, 0, part, &theirs, &why); }
        if (r == 1) {
            if (sha_fd(theirs, V->seen)) { close(theirs); answer(rep, rn, "io"); return; }
            *outfd = theirs;
            snprintf(rep, rn, "{\"ok\":true,\"changed\":true}");
            return;
        }
        *outfd = r ? -1 : theirs;
        answer(rep, rn, r ? (why ? why : "io") : NULL);
        if (!r && op[0] == 'c') cloud_event(VPC_SAVED);
        return;
    }
    static _Thread_local Cand cc;
    Cand *c = cand_get(num(d, "to"), &cc) ? &cc : NULL;
    unsigned tok = c ? c->token : 0;
    if (c && c->offered && away) { answer(rep, rn, "remote"); return; }       /* a file opened from outside: nothing is done with it but by the person, here */
    if (!strcmp(op, "new")) {
        if (!c || c->existing || c->made) why = "gone";
        else if (!(why = take_buf(d, &size, sha)) && !make_new(c, size, sha, &why)) cand_put(tok, c);
        answer(rep, rn, why);
        return;
    }
    if (!strcmp(op, "check")) {                              /* the chosen file's bytes, from the disk */
        int dfd = c && (c->existing || c->made) ? open_parent(c->path) : -1, fd = dfd >= 0 ? open_file(dfd, base_of(c->path)) : -1;
        if (dfd >= 0) close(dfd);
        if (fd >= 0) { posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED); if (c->existing && sha_fd(fd, c->sha)) { close(fd); fd = -1; } else if (c->existing) { cand_put(tok, c); memcpy(V->got, c->sha, 32); V->have_got = 1; } }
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
        /* again now, for one made here too: a folder may have been given to a machine since it was chosen */
        char real[PATH_MAX];
        if ((why = vplace_check(c->path, 1, real, sizeof real, NULL)) || strcmp(real, c->path)) { answer(rep, rn, why ? why : "gone"); return; }
        const Record was_all = R;
        const JVal *mk = json_get(d->root, "made");
        const int made = mk && mk->type == J_BOOL && mk->num != 0 && !strcmp(before, "old") && !strcmp(kind, "kdbx");      /* a conversion, read back and compared by lord-vault */
        Where was = R.now;
        const char *id = str(d, "vault");
        if (another(id)) { answer(rep, rn, "copy"); return; }
        if (V->no) {
            /* another vault than the principal: a .kdbx, and the same one from the day it was added */
            if (strcmp(kind, "kdbx")) { answer(rep, rn, "lvault-main"); return; }
            if (!whose_ok(&was, id, 0)) { answer(rep, rn, "other"); return; }
            if (!strcmp(before, "old")) before = "leave";
        } else if (several() && was.vault[0] && strcmp(was.vault, id) && strcmp(was.kind, "lvault")) { answer(rep, rn, "other"); return; }      /* with several, the principal isn't changed for another: that one is added */
        else if (several() && (!was.path[0] || !strcmp(was.kind, "lvault")) && !strcmp(kind, "kdbx") && !made) { answer(rep, rn, "other"); return; }      /* nor the .lvault, but for what it is converted to */
        pthread_mutex_lock(&lmu);
        int dup = V->no || list.n > 1 ? listed(c->path, NULL, 0, NULL, V->no) : -1;
        pthread_mutex_unlock(&lmu);
        if (dup >= 0) { V->same = dup; answer(rep, rn, "copy"); return; }
        int had_default = !was.path[0] && !V->no;
        if (had_default) { set_where(&was, "lvault", ""); default_path(was.path, sizeof was.path); }
        struct stat st;
        int had = was.path[0] && !lstat(was.path, &st);
        if (!strcmp(before, "old") && had && !R.old.path[0]) {   /* one from before that waits is never forgotten */
            R.old = was; R.old_date = (long long)time(NULL); R.made[0] = 0; }
        if (made && had && !strcmp(R.old.path, was.path) && vault_ok(id)) memcpy(R.made, id, 33);
        set_where(&R.now, kind, c->path);
        if (vault_is(&R.now, str(d, "vault")) < 0) { R = was_all; answer(rep, rn, "bad-request"); return; }
        R.now.in = V->no && (was.in || says_in(d));
        if (record_write()) { R = was_all; answer(rep, rn, "io"); return; }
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
            if (fd >= 0 && !sha_fd(fd, h) && !memcmp(h, c->sha, 32)) {      /* the very bytes that are in the new place, read back from it */
                Where *kw = was.vault[0] ? &was : &R.now;
                snprintf(bak, sizeof bak, "%.255s.bak", base_of(was.path));
                if (own) keep_at(kw, dfd, bak);
                keep(kw, fd);
                STEP("moved-kept");
                unlinkat(dfd, base_of(was.path), 0);
                if (own) unlinkat(dfd, bak, 0);
                fsync(dfd);
                STEP("moved-gone");
            } else snprintf(rep, rn, "{\"ok\":true,\"left\":true}");
            if (fd >= 0) close(fd);
            if (dfd >= 0) close(dfd);
        }
        memcpy(V->seen, c->sha, 32);
        V->have_seen = 1;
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
        const Record was_all = R;
        R.now = R.old;
        old_none();
        if (!strcmp(R.now.path, def)) memset(&R.now, 0, sizeof R.now);
        if (record_write()) { R = was_all; answer(rep, rn, "io"); return; }
        protect();
        V->have_seen = 0;
        STEP("back");
        answer(rep, rn, NULL);
        wake();
        return;
    }
    if (!strcmp(op, "old-delete")) {                         /* the person's, in Settings, after confirming */
        if (!R.old.path[0]) { answer(rep, rn, "missing"); return; }
        if (!converted(&R)) { answer(rep, rn, "other"); return; }                        /* nobody knows that what is in it is in the one of now */
        if (strcmp(state_of(&R.now), "ok")) { answer(rep, rn, "missing"); return; }      /* not while the one of now isn't there: it could be the only one */
        Where old = R.old;
        int dfd = disk_state(&old)[0] ? -1 : open_parent(old.path);
        char bak[320];
        snprintf(bak, sizeof bak, "%.255s.bak", base_of(old.path));
        if (dfd < 0 || (unlinkat(dfd, base_of(old.path), 0) && errno != ENOENT)) { if (dfd >= 0) close(dfd); answer(rep, rn, "io"); return; }
        unlinkat(dfd, bak, 0);
        fsync(dfd);
        close(dfd);
        STEP("old-gone");
        old_none();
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
    pthread_mutex_lock(&V->mu);
    handle(&d, rep, rn, outfd);
    pthread_mutex_unlock(&V->mu);
    json_free(&d);
}

/* ---- the thread: lord-vault's requests, and the folder ---- */

typedef struct { int ino, wd; char dir[PATH_MAX]; char state[16]; double due;  dev_t dev; ino_t inode; } Watch;

static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }

static void tell(const char *json) {
    void (*of)(unsigned, const char *) = notify_of_fn;
    if (V->no) { if (of) of(V->no, json); } else if (notify_fn) notify_fn(json);
}

/* looks at the vault again: its folder watched, its state told when it changes */
static void watch_look(Watch *w, int told) {
    char dir[PATH_MAX] = "", st[16] = "none";
    pthread_mutex_lock(&V->mu);
    if (R.now.path[0]) { parent_of(R.now.path, dir, sizeof dir); snprintf(st, sizeof st, "%s", state_of(&R.now)); }
    pthread_mutex_unlock(&V->mu);
    /* the folder of that name may be another one: a disk mounted over the one that was being looked at */
    struct stat at = { .st_ino = 0 };
    if (dir[0]) (void)!stat(dir, &at);
    int moved = w->wd >= 0 && (at.st_dev != w->dev || at.st_ino != w->inode);
    if (strcmp(dir, w->dir) || w->wd < 0 || moved) {
        if (w->wd >= 0) inotify_rm_watch(w->ino, w->wd);
        w->wd = dir[0] && w->ino >= 0 ? inotify_add_watch(w->ino, dir, IN_CLOSE_WRITE | IN_MOVED_TO | IN_MOVED_FROM | IN_DELETE | IN_CREATE | IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR | IN_DONT_FOLLOW) : -1;
        snprintf(w->dir, sizeof w->dir, "%s", dir);
        w->dev = at.st_dev;
        w->inode = at.st_ino;
        if (told && w->wd >= 0 && !w->due) w->due = mono() + 400;     /* what changed while nobody was looking */
    }
    if (strcmp(st, w->state)) {
        snprintf(w->state, sizeof w->state, "%s", st);
        if (told) { char j[96]; snprintf(j, sizeof j, "{\"op\":\"place-state\",\"state\":\"%s\"}", st); tell(j); }
    }
}

/* after a pause since the last event: is it a version lord-vault doesn't know? */
static void watch_due(Watch *w) {
    int changed = 0;
    w->due = 0;
    pthread_mutex_lock(&V->mu);
    if (R.now.path[0] && !disk_state(&R.now)[0]) {
        int dfd = open_parent(R.now.path), fd = dfd >= 0 ? open_file(dfd, base_of(R.now.path)) : -1;
        changed = fd >= 0 && V->have_seen && !known(fd);
        if (fd >= 0) close(fd);
        if (dfd >= 0) close(dfd);
    }
    pthread_mutex_unlock(&V->mu);
    if (changed) tell("{\"op\":\"place-changed\"}");
}

#define REP_MAX (4 * PATH_MAX + 600)
typedef struct { int s; Vp *v; } Served;
static void *serve(void *arg) {
    int s = ((Served *)arg)->s;
    V = ((Served *)arg)->v;
    free(arg);
    Watch w = { .ino = inotify_init1(IN_CLOEXEC | IN_NONBLOCK), .wd = -1 };
    char *rep = malloc(REP_MAX);                             /* its own: the thread of the one before may still be answering */
    watch_look(&w, 0);
    while (rep) {
        struct pollfd p[3] = { { s, POLLIN, 0 }, { w.ino, POLLIN, 0 }, { V->wake_fd, POLLIN, 0 } };
        double now = mono();
        int wait = w.due ? (w.due > now ? (int)(w.due - now) + 1 : 0) : 2000;     /* a disk that comes and goes: looked for every 2 s */
        if (poll(p, 3, wait) < 0 && errno != EINTR) break;
        if (p[0].revents) {
            VMsg m;
            if (vw_recv(s, &m, &vw_malloc)) break;           /* lord-vault is gone: so is this thread */
            int out = -1;
            vplace_handle(m.json ? m.json : "", m.json ? m.len : 0, rep, REP_MAX, &out);
            int r = vw_send(s, VW_REP, m.id, rep, strlen(rep), &out, out >= 0 ? 1 : 0);
            if (out >= 0) close(out);
            vw_msg_free(&m, &vw_malloc);
            if (r) break;
        }
        if (p[2].revents) { uint64_t v; ssize_t r = read(V->wake_fd, &v, sizeof v); (void)r; if (!V->running) break; }
        if (p[1].revents) {
            char b[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
            char name[300] = "";
            pthread_mutex_lock(&V->mu);
            snprintf(name, sizeof name, "%.299s", base_of(R.now.path));
            pthread_mutex_unlock(&V->mu);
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
    free(rep);
    if (w.ino >= 0) close(w.ino);
    close(s);
    pthread_mutex_lock(&V->mu);
    /* the next lord-vault may have its thread already: what is there is that one's */
    if (!--V->serving) { if (V->buf_fd >= 0) close(V->buf_fd); V->buf_fd = -1; cloud_event(VPC_CLOSED); }
    else cloud_event(VPC_GONE);
    pthread_mutex_unlock(&V->mu);
    return NULL;
}

static Vp *vp_of(unsigned no) { for (int i = 0; i < VLIST_MAX; i++) if (vps[i].used && vps[i].no == no) return &vps[i]; return NULL; }

int vplace_serve_of(unsigned no, int sock) {
    pthread_mutex_lock(&lmu);
    Vp *v = ready ? vp_of(no) : NULL;
    pthread_mutex_unlock(&lmu);
    Served *a = v ? malloc(sizeof *a) : NULL;
    if (!a) { close(sock); return -1; }
    a->s = sock;
    a->v = v;
    pthread_mutex_lock(&v->mu);
    v->have_seen = v->have_got = v->alien = 0;               /* a lord-vault just started knows nothing */
    v->have_staged = 0;
    v->running = 1;
    v->serving++;
    pthread_mutex_unlock(&v->mu);
    pthread_t t;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    int r = pthread_create(&t, &at, serve, a);
    pthread_attr_destroy(&at);
    if (r) { free(a); close(sock); pthread_mutex_lock(&v->mu); v->serving--; pthread_mutex_unlock(&v->mu); }
    return r ? -1 : 0;
}
int vplace_serve(int sock) { return vplace_serve_of(0, sock); }

/* ---- the list, for lord-server's own thread (vclient.c, ui/js_vault.c) ----
 * It never looks at a disk: what each vault's place is like is found out by a thread, while somebody is looking (looker). */

static char states[VLIST_MAX][12];                           /* by place in vps; "": not known yet. lmu */
static int look_fd = -1;
static _Atomic long long asked;                              /* when the list was last asked for */

static void *looker(void *arg) {
    (void)arg;
    for (;;) {
        struct pollfd p = { look_fd, POLLIN, 0 };
        int idle = (long long)time(NULL) - asked > 5;
        if (poll(&p, 1, idle ? -1 : 2000) > 0) { uint64_t x; ssize_t r = read(look_fd, &x, sizeof x); (void)r; }
        int changed = 0;
        for (int i = 0; i < VLIST_MAX; i++) {
            Where w;
            pthread_mutex_lock(&lmu);
            const VItem *it = vps[i].used ? vlist_find(&list, vps[i].no) : NULL;
            if (it) where_item(&w, it);
            pthread_mutex_unlock(&lmu);
            const char *s = !it ? "" : !w.path[0] ? "ok" : state_of(&w);
            pthread_mutex_lock(&lmu);
            if (strcmp(states[i], s)) { snprintf(states[i], sizeof states[i], "%s", s); changed = 1; }
            pthread_mutex_unlock(&lmu);
        }
        if (changed && list_fn) list_fn();
    }
    return NULL;
}
static void look_soon(void) {
    asked = (long long)time(NULL);
    if (look_fd < 0) {
        look_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        pthread_t t;
        if (look_fd < 0 || pthread_create(&t, NULL, looker, NULL)) return;
        pthread_detach(t);
    }
    uint64_t one = 1;
    ssize_t r = write(look_fd, &one, sizeof one);
    (void)r;
}

int vplace_count(void) { pthread_mutex_lock(&lmu); int n = list.n; pthread_mutex_unlock(&lmu); return n; }
void vplace_set_notify(void (*fn)(unsigned no, const char *json)) { notify_of_fn = fn; }
void vplace_set_list(void (*fn)(void)) { list_fn = fn; }

/* the person has seen which one left the list */
void vplace_told(void) {
    pthread_mutex_lock(&lmu);
    int had = list.gone[0] != 0;
    list.gone[0] = 0;
    if (had && list.n > 1) list_write();                     /* if it can't be, it is said once more the next time */
    pthread_mutex_unlock(&lmu);
    if (had && list_fn) list_fn();
}

#define CLOUD_TEXT 6144
/* "more" says what else goes with each: whether it is open (vclient.c) */
char *vplace_list_json(void (*more)(unsigned no, char *out, size_t n)) {
    size_t cap = VLIST_MAX * (4 * PATH_MAX + 2048 + CLOUD_TEXT) + 128, o = 0;
    char *b = malloc(cap);
    static char nm[2 * PATH_MAX], dk[PATH_MAX], na[6 * VLIST_NAME], cl[CLOUD_TEXT];
    if (!b) return NULL;
    look_soon();
    pthread_mutex_lock(&lmu);
    o += (size_t)snprintf(b, cap, "{\"max\":%d,\"save\":%u,", VLIST_MAX, list.save);
    if (list.gone[0]) { jstr(na, sizeof na, list.gone); o += (size_t)snprintf(b + o, cap - o, "\"gone\":\"%s\",", na); }
    o += (size_t)snprintf(b + o, cap - o, "\"vaults\":[");
    for (int i = 0; i < list.n; i++) {
        const VItem *v = &list.v[i];
        const Vp *p = vp_of(v->no);
        char m[96] = "", m1[128];
        jstr(na, sizeof na, v->name);
        jstr(dk, sizeof dk, v->disk[0] ? base_of(v->disk) : "");
        if (v->path[0]) names_json(v->path, nm, sizeof nm); else snprintf(nm, sizeof nm, "\"file\":\"\",\"folder\":\"\"");
        memcpy(nm, "\"file\"", 6);                           /* names_json says "name", which here is the vault's */
        snprintf(m1, sizeof m1, "/media/%s", g_user);
        if (more) more(v->no, m, sizeof m);
        cl[0] = 0;
        if (cloud.json) cloud.json(v->vault, cl, sizeof cl);
        o += (size_t)snprintf(b + o, cap - o, "%s{\"no\":%u,\"title\":\"%s\",\"color\":\"%s\",\"icon\":\"%s\",\"typed\":%s,\"used\":%lld,\"kind\":\"%s\",\"state\":\"%s\",\"disk\":\"%s\",\"removable\":%s,%s%s%s}",
                              i ? "," : "", v->no, na, v->color, v->icon, v->typed ? "true" : "false", v->used, v->kind, p ? states[p - vps] : "", dk,
                              under(v->path, m1) || !strncmp(v->path, "/run/media/", 11) ? "true" : "false", nm, m, cl);
    }
    pthread_mutex_unlock(&lmu);
    snprintf(b + o, cap - o, "]}");
    return b;
}

/* what it is, by its first bytes: NULL when it begins as a .kdbx */
static const char *begins(const char *path) {
    uint8_t b[12];
    struct stat st;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) return errno == ENOENT ? "gone" : "io";
    ssize_t n = fstat(fd, &st) || !S_ISREG(st.st_mode) ? -1 : pread(fd, b, sizeof b, 0);
    close(fd);
    if (n < 0) return "io";
    if (!n) return "empty";
    if (n < (ssize_t)sizeof b || memcmp(b, "\x03\xd9\xa2\x9a", 4)) return "notvault";
    if (!memcmp(b + 4, "\x65\xfb\x4b\xb5", 4)) return "kdb1";
    return memcmp(b + 4, "\x67\xfb\x4b\xb5", 4) ? "notvault" : NULL;
}
void vplace_offer(const char *path, char *json, size_t jn) {
    char real[PATH_MAX], nm[600];
    const char *why = NULL;
    if (!ready || !path || !path_ok(path)) why = "name";
    else if (!realpath(path, real)) why = "gone";
    else {
        pthread_mutex_lock(&lmu);
        int n = listed(real, NULL, 0, NULL, VPLACE_NONE);
        pthread_mutex_unlock(&lmu);
        if (n >= 0) { snprintf(json, jn, "{\"listed\":%d}", n); return; }
        /* the place first: a file that is only in the cloud isn't brought here to look at it */
        unsigned w = 0;
        char to[PATH_MAX];
        why = vplace_check(real, 1, to, sizeof to, &w);
        const char *is = !why || !strcmp(why, "home") ? begins(real) : NULL;
        if (is) why = is;
        else if (!why) {                                     /* one loose in the home is only told so: vplace_bring is for the one chosen in the dialog */
            if (candidate(real, 1, 1, &why, json, jn)) return;
        }
    }
    jstr(nm, sizeof nm, path && path_ok(path) ? base_of(path) : "");
    snprintf(json, jn, "{\"why\":\"%s\",\"name\":\"%s\"}", why ? why : "io", nm);
}
int vplace_same(unsigned token) {
    Cand c;
    if (!cand_get(token, &c)) return -1;
    pthread_mutex_lock(&lmu);
    int n = listed(c.path, NULL, 0, NULL, VPLACE_NONE);
    pthread_mutex_unlock(&lmu);
    return n;
}

/* a number no vault has, nor any folder of one that was taken out of the list and left its copies */
static unsigned free_no(void) {
    unsigned n = list.next > 1 ? list.next : 1, got = 0;
    char p[16];
    struct stat st;
    int o = down(base_open(), "others", 1);
    for (; o >= 0 && !got && n < 1000000; n++) {
        snprintf(p, sizeof p, "%u", n);
        if (!vp_of(n) && !vlist_find(&list, n) && fstatat(o, p, &st, AT_SYMLINK_NOFOLLOW) && errno == ENOENT) got = n;
    }
    if (o >= 0) close(o);
    return got;
}
/* ---- whose a number's folder is ----
 * The list may be an old one that somebody put back, or have been lost: its number says nothing by itself, and what is kept of a vault may be
 * nowhere else. The folder says whose it is, by the v-<identity> in it. */
enum { FOLDER_NONE, FOLDER_BARE, FOLDER_OWN, FOLDER_OTHERS };        /* not there; nobody's name in it; this vault's; only another's */
static int folder_of(unsigned no, const char *id) {
    char own[36];
    struct dirent *e;
    int fd = vault_dir(no, 0), r = FOLDER_BARE;
    if (fd < 0) return errno == ENOENT ? FOLDER_NONE : FOLDER_OTHERS;      /* what can't be looked at isn't this one's */
    DIR *d = fdopendir(fd);
    if (!d) { close(fd); return FOLDER_OTHERS; }
    own_name(id, own);
    while (r != FOLDER_OWN && (e = readdir(d))) if (!strncmp(e->d_name, "v-", 2)) r = vault_ok(id) && !strcmp(e->d_name, own) ? FOLDER_OWN : FOLDER_OTHERS;
    closedir(d);
    return r;
}
/* the number of the folder where this vault's things are, if it is nobody else's in the list; the last one it had. 0: none */
static unsigned folder_with(const char *id) {
    unsigned got = 0;
    int o = vault_ok(id) ? down(base_open(), "others", 0) : -1;
    DIR *d = o >= 0 ? fdopendir(o) : NULL;
    if (o >= 0 && !d) close(o);
    for (struct dirent *e; d && (e = readdir(d));) {
        char *end;
        unsigned long n = strtoul(e->d_name, &end, 10);
        if (e->d_name[0] < '1' || e->d_name[0] > '9' || *end || n >= 1000000000 || n <= got) continue;
        if (!vlist_find(&list, (unsigned)n) && folder_of((unsigned)n, id) == FOLDER_OWN) got = (unsigned)n;
    }
    if (d) closedir(d);
    return got;
}
/* Each vault of the list with a folder that isn't another's: the one its things are in, or a new one. fresh: the place in the list of one that has just
 * entered it, whose number nobody had looked at. 1: some number changed */
static int folders_right(int fresh) {
    int changed = 0;
    for (int i = 1; i < list.n; i++) {
        VItem *it = &list.v[i];
        int is = folder_of(it->no, it->vault);
        if (is == FOLDER_OWN) continue;
        unsigned no = folder_with(it->vault);
        if (!no && (is == FOLDER_NONE || (is == FOLDER_BARE && i != fresh))) continue;
        if (!no) no = free_no();
        if (!no) continue;
        if (list.save == it->no) list.save = no;
        it->no = no;
        if (list.next <= no) list.next = no + 1;
        changed = 1;
    }
    return changed;
}
static int look_ok(const char *name, const char *color, const char *icon, char nm[VLIST_NAME]) { return vlist_name(name, nm) && vlist_color_ok(color) && vlist_icon_ok(icon); }

int vplace_new(const char *name, const char *color, const char *icon) {
    char nm[VLIST_NAME];
    int r = -1;
    if (!ready || !look_ok(name, color, icon, nm)) return -1;
    pthread_mutex_lock(&lmu);
    Vp *v = NULL;
    int n = 0;
    for (int i = 0; i < VLIST_MAX; i++) { n += vps[i].used; if (!v && i && !vps[i].used && !vps[i].serving) v = &vps[i]; }
    unsigned no = v && n < VLIST_MAX ? free_no() : 0;
    if (!no) { pthread_mutex_unlock(&lmu); return n >= VLIST_MAX ? VPLACE_FULL : -1; }
    wake_close(v);                                           /* of the one that was in this place */
    memset(v, 0, sizeof *v);
    pthread_mutex_init(&v->mu, NULL);
    v->no = no;
    v->fresh = 1;
    v->buf_fd = -1;
    v->same = -1;
    v->wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    v->it.typed = 1;
    memcpy(v->it.name, nm, sizeof v->it.name);
    snprintf(v->it.color, sizeof v->it.color, "%s", color);
    snprintf(v->it.icon, sizeof v->it.icon, "%s", icon);
    int fd = vault_dir(no, 1);
    if (fd >= 0) { close(fd); v->used = 1; if (list.next <= no) list.next = no + 1; r = (int)no; }
    else wake_close(v);
    pthread_mutex_unlock(&lmu);
    return r;
}

/* a folder of ours and all in it, two levels: what lord-vault and this file make */
static void folder_gone(int at, const char *name, int depth) {
    int fd = openat(at, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d) { if (fd >= 0) close(fd); return; }
    for (struct dirent *e; (e = readdir(d));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (unlinkat(fd, e->d_name, 0) && (errno == EISDIR || errno == EPERM) && depth) folder_gone(fd, e->d_name, depth - 1);
    }
    closedir(d);
    unlinkat(at, name, AT_REMOVEDIR);
}

/* What is kept of a vault that goes: its own, and the number's folder once nothing of another's is in it */
static void versions_gone(int others, unsigned no, const char *vault) {
    char p[36], n[16];
    struct dirent *e;
    snprintf(n, sizeof n, "%u", no);
    int fd = down(dup_cloexec(others), n, 0), theirs = 0;
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d) { if (fd >= 0) close(fd); return; }
    if (vault_ok(vault)) { own_name(vault, p); folder_gone(dirfd(d), p, 1); unlinkat(dirfd(d), p, 0); }      /* (a link: itself, and not what it leads to) */
    while ((e = readdir(d))) theirs |= !strncmp(e->d_name, "v-", 2) && unlinkat(dirfd(d), e->d_name, AT_REMOVEDIR) && errno != ENOENT;      /* one with nothing in it is nobody's */
    closedir(d);
    if (!theirs) folder_gone(others, n, 2);
}

/* is there anything of a vault's in that folder that isn't made again when it is opened: what waits to be saved, a version, what was taken away, its keys? What
 * can't be looked at counts */
static int holds(int others, unsigned no) {
    char n[16];
    snprintf(n, sizeof n, "%u", no);
    int fd = down(dup_cloexec(others), n, 0), r = fd < 0 && errno != ENOENT;
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (fd >= 0 && !d) { close(fd); return 1; }
    for (struct dirent *e; d && !r && (e = readdir(d));) {
        if (strncmp(e->d_name, "v-", 2)) continue;
        for (int k = 0; k < 2 && !r; k++) {
            int f = down(dup_cloexec(dirfd(d)), e->d_name, 0);
            if (k) f = down(f, "kept", 0);
            DIR *in = f >= 0 ? fdopendir(f) : NULL;
            if (!in) { r = f >= 0 || errno != ENOENT; if (f >= 0) close(f); continue; }
            for (struct dirent *x; !r && (x = readdir(in));) { const char *f = x->d_name; r = k ? f[0] != '.' : !strncmp(f, "pending", 7) || !strncmp(f, "known", 5) || !strcmp(f, "forget") || !strcmp(f, "mail"); }
            closedir(in);
        }
    }
    if (d) closedir(d);
    return r;
}

/* Out of the list; its file stays where it is. versions: what is kept of it here goes too, but not without its file at hand ("no-file"): it may be
 * all there is of it. Its lord-vault has ended already (vclient.c). "waiting": it has changes that aren't in the file */
const char *vplace_remove(unsigned no, int versions) {
    char p[36];
    if (!no || !ready) return "main";
    pthread_mutex_lock(&lmu);
    Vp *v = vp_of(no);
    if (!v) { pthread_mutex_unlock(&lmu); return "not-found"; }
    VItem *it = vlist_find(&list, no);
    int fresh = !it, bad = 0;
    char whose[33];
    snprintf(whose, sizeof whose, "%s", it ? it->vault : "");
    if (it && it->vault[0]) {
        own_name(it->vault, p);
        int fd = down(vault_dir(no, 0), p, 0);
        DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
        if (!d) { bad = fd >= 0 || (errno != ENOENT && errno != ENOTDIR && errno != ELOOP); if (fd >= 0) close(fd); }
        for (struct dirent *e; d && (e = readdir(d));) bad |= !strncmp(e->d_name, "pending", 7);
        if (d) closedir(d);
        if (bad) { pthread_mutex_unlock(&lmu); return "waiting"; }
    }
    if (it && versions) {
        static Where w;
        where_item(&w, it);
        if (strcmp(state_of(&w), "ok") || begins(w.path)) { pthread_mutex_unlock(&lmu); return "no-file"; }
    }
    if (it) {
        static VList was;
        was = list;
        vlist_drop(&list, no);
        if (list.save == no) list.save = 0;
        if (list_write()) { list = was; pthread_mutex_unlock(&lmu); return "io"; }
    }
    int o = down(base_open(), "others", 0);
    snprintf(p, sizeof p, "%u", no);
    if (o >= 0 && fresh) waits_told(no);                     /* the person left: what waits is told where it was before it came along */
    if (o >= 0 && fresh) { if (!holds(o, no)) folder_gone(o, p, 2); }      /* made for it when it was begun (vplace_new). What came along with it stays, for when it is opened (bring) */
    else if (o >= 0 && versions) versions_gone(o, no, whose);
    else if (o >= 0) unlinkat(o, p, AT_REMOVEDIR);           /* nothing in it: nothing to keep */
    if (o >= 0) close(o);
    fsops_protect_vault(no, "");
    v->used = v->running = 0;
    if (v->wake_fd >= 0) { uint64_t one = 1; ssize_t r = write(v->wake_fd, &one, sizeof one); (void)r; }
    states[v - vps][0] = 0;
    pthread_mutex_unlock(&lmu);
    if (list_fn) list_fn();
    return NULL;
}

int vplace_set(unsigned no, const char *name, const char *color, const char *icon, int typed) {
    char nm[VLIST_NAME];
    int r = -1;
    if (!look_ok(name, color, icon, nm)) return -1;
    pthread_mutex_lock(&lmu);
    VItem *v = vlist_find(&list, no);
    Vp *p = vp_of(no);
    if (!v && p && p->fresh) v = &p->it;
    if (v) {
        VItem was = *v;
        memcpy(v->name, nm, sizeof v->name);
        snprintf(v->color, sizeof v->color, "%s", color);
        snprintf(v->icon, sizeof v->icon, "%s", icon);
        v->typed = typed;
        r = list.n > 1 && v != &p->it ? list_write() : 0;
        if (r) *v = was;
    }
    pthread_mutex_unlock(&lmu);
    if (!r && list_fn) list_fn();
    return r;
}
void vplace_used(unsigned no) {
    pthread_mutex_lock(&lmu);
    VItem *v = vlist_find(&list, no);
    long long now = (long long)time(NULL);
    if (v && list.n > 1 && v->used != now) { for (int i = 0; i < list.n; i++) if (list.v[i].used >= now) now = list.v[i].used + 1; v->used = now; list_write(); }
    pthread_mutex_unlock(&lmu);
}
int vplace_known(unsigned no) { pthread_mutex_lock(&lmu); Vp *v = vp_of(no); int r = v != NULL; pthread_mutex_unlock(&lmu); return r; }
int vplace_is_fresh(unsigned no) { pthread_mutex_lock(&lmu); Vp *v = vp_of(no); int r = v && v->fresh; pthread_mutex_unlock(&lmu); return r; }
int vplace_copy_of(unsigned no) { pthread_mutex_lock(&lmu); Vp *v = vp_of(no); int r = v ? v->same : -1; pthread_mutex_unlock(&lmu); return r; }
int vplace_folder(unsigned no) {
    pthread_mutex_lock(&lmu);
    int fd = no && vp_of(no) ? vault_dir(no, 1) : -1;
    pthread_mutex_unlock(&lmu);
    return fd;
}

/* ---- a vault in step with an account (vcloud.c), by its identity ---- */

void vplace_set_cloud(const VPlaceCloud *h) { cloud = *h; }
static Vp *vp_with(const char *id) {                         /* lmu held. The list says whose each is; one alone isn't in it on the disk, but it is here */
    for (int i = 0; vault_ok(id) && i < list.n; i++) if (!strcmp(list.v[i].vault, id)) return vp_of(list.v[i].no);
    return NULL;
}
unsigned vplace_with(const char *id) { pthread_mutex_lock(&lmu); Vp *v = vp_with(id); unsigned n = v ? v->no : VPLACE_NONE; pthread_mutex_unlock(&lmu); return n; }
const char *vplace_identity(unsigned no, char id[33]) {
    char kind[8] = "";
    int in = 0, is = 0;
    uint8_t root[16];
    pthread_mutex_lock(&lmu);
    const VItem *it = vlist_find(&list, no);
    if (it) { snprintf(kind, sizeof kind, "%s", it->kind); snprintf(id, 33, "%s", it->vault); in = it->in; }
    pthread_mutex_unlock(&lmu);
    if (!it) return "none";
    if (strcmp(kind, "kdbx")) return "lvault";
    return vault_ok(id) && (in || (!ways_head(no, id, &is, root) && is)) ? NULL : "unsaved";
}
int vplace_file(const char *id, uint8_t sha[32], int *ours) {
    Where w;
    uint8_t h[32];
    pthread_mutex_lock(&lmu);
    Vp *v = vp_with(id), *me = V;
    pthread_mutex_unlock(&lmu);
    if (!v) return -1;
    V = v;
    pthread_mutex_lock(&v->mu);
    w = R.now;
    int dfd = !strcmp(w.vault, id) && w.path[0] && !disk_state(&w)[0] ? open_parent(w.path) : -1, fd = dfd >= 0 ? open_file(dfd, base_of(w.path)) : -1;
    if (dfd >= 0) close(dfd);
    if (fd >= 0 && sha_fd(fd, sha)) { close(fd); fd = -1; }
    int k = fd >= 0 ? kept_newest(&w) : -1;
    *ours = k >= 0 && !sha_fd(k, h) && !memcmp(h, sha, 32);
    if (k >= 0) close(k);
    pthread_mutex_unlock(&v->mu);
    V = me;
    if (fd >= 0) lseek(fd, 0, SEEK_SET);
    return fd;
}
int vplace_tell(const char *id, const char *json) {
    pthread_mutex_lock(&lmu);
    Vp *v = vp_with(id), *me = V;
    pthread_mutex_unlock(&lmu);
    if (!v) return -1;
    pthread_mutex_lock(&v->mu);
    int on = v->serving > 0;
    pthread_mutex_unlock(&v->mu);
    if (!on) return -1;
    V = v;
    tell(json);
    V = me;
    return 0;
}
unsigned vplace_came(int fd, const char *folder, const char *name, const char **why, char *json, size_t jn) {
    char dir[PATH_MAX], p[PATH_MAX], real[PATH_MAX], tmp[300], b[65536];
    unsigned w = 0;
    *why = "name";
    if (!ready || !plain(folder) || !plain(name) || joined(dir, sizeof dir, g_home, folder) || joined(p, sizeof p, dir, name)) return 0;
    *why = "io";
    if (mkdir(dir, 0700) && errno != EEXIST) return 0;
    if ((*why = vplace_check(p, 0, real, sizeof real, &w))) return 0;
    *why = "io";
    int dfd = open_parent(real), bad = 1;
    if (dfd < 0) return 0;
    snprintf(tmp, sizeof tmp, "%.255s" TMP_SUFFIX, base_of(real));
    int to = openat(dfd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (to < 0) { if (errno == EEXIST) *why = "exists"; close(dfd); return 0; }
    ssize_t n;
    while ((n = read(fd, b, sizeof b)) > 0 && !write_all(to, b, (size_t)n)) {}
    bad = n != 0 || fsync(to);
    close(to);
    if (!bad && syscall(SYS_renameat2, dfd, tmp, dfd, base_of(real), RENAME_NOREPLACE)) {
        struct stat st;
        bad = errno == EEXIST ? 2 : fstatat(dfd, base_of(real), &st, AT_SYMLINK_NOFOLLOW) && !renameat(dfd, tmp, dfd, base_of(real)) ? 0 : 1;      /* FAT has no such rename */
    }
    if (bad) { *why = bad == 2 ? "exists" : io_word(errno); unlinkat(dfd, tmp, 0); } else name_synced(dfd, base_of(real));
    close(dfd);
    return bad ? 0 : vplace_candidate(real, 1, why, json, jn);
}

/* With V->mu and lmu held, before any lord-vault of this session: the list, and "place" against it (vlist_settle) */
static void settle(void) {
    char p[PATH_MAX], def[PATH_MAX];
    struct stat st;
    static VList got;
    for (int i = 1; i < VLIST_MAX; i++) { vps[i].used = 0; wake_close(&vps[i]); }
    memset(&list, 0, sizeof list);
    memset(states, 0, sizeof states);
    int a = list_file("vaults", &got), b = a ? list_file("vaults.old", &got) : 1;
    if (a < 0 && b) { char t[PATH_MAX]; if (!joined(p, sizeof p, g_dir, "vaults") && !joined(t, sizeof t, g_dir, "vaults.bad")) rename(p, t); }      /* kept, for whoever has to look at it */
    if (!a || !b) list = got;
    if (!list.n) {                                           /* one vault: what is in memory is written when there is a second one */
        list.n = 1;
        list.next = 1;
        item_where(&list.v[0], &R.now);
        first_look(&list.v[0]);
        waits_told_all();                                    /* there was a list, and it was lost */
        return;
    }
    static VList was;
    int other = -1, wrote = a != 0, fresh = -1, back = 0;
    was = list;
    if (!V->record_bad) {
        default_path(def, sizeof def);
        VPlaceIs now = { R.now.kind, R.now.path, R.now.disk, R.now.vault, converted(&R) }, old = { R.old.kind, R.old.path, R.old.disk, R.old.vault, 0 };
        const unsigned next = list.next;
        int r = vlist_settle(&list, &now, &old, def, !lstat(def, &st), &other);
        wrote |= memcmp(&was, &list, sizeof list) != 0;
        if (other > 0 && other < list.n && list.v[other].no >= next) fresh = other;
        back = r == VLS_BACK;
    }
    wrote |= folders_right(fresh);
    /* the list first: cut between the two, "place" still says which file it was opened with, and the next start does the same again */
    int bad = wrote && list_write();
    if (back) {
        const Record was_all = R;
        where_item(&R.now, &list.v[0]);
        if (R.old.path[0] && !strcmp(R.old.path, R.now.path[0] ? R.now.path : def)) old_none();      /* it is the vault of now, not one from before */
        if (bad || place_write()) { R = was_all; list = was; }      /* as it was: the next start tries again */
    }
    unsigned nos[VLIST_MAX];
    Vp *me = V;
    for (int i = 1; i < list.n; i++) {
        Vp *v = &vps[i];
        memset(v, 0, sizeof *v);
        pthread_mutex_init(&v->mu, NULL);
        v->no = list.v[i].no;
        v->buf_fd = v->wake_fd = -1;
        v->same = -1;
        where_item(&v->r.now, &list.v[i]);
        int fd = vault_dir(v->no, 1);
        if (fd >= 0) close(fd);
        v->wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        v->used = 1;
        V = v;
        bring(v->r.now.vault);
        protect();
        V = me;
        nos[i - 1] = v->no;
    }
    waits_told_all();
    fsops_protect_vaults_only(nos, list.n - 1);              /* once each of these is */
}

int vplace_init(const char *home, const char *user, void (*notify)(const char *json)) {
    char h[PATH_MAX];
    if (!home || !realpath(home, h)) return -1;
    V = &vps[0];
    pthread_mutex_lock(&V->mu);
    snprintf(g_home, sizeof g_home, "%s", h);
    snprintf(g_user, sizeof g_user, "%s", user && user[0] ? user : "-");
    if (joined(g_dir, sizeof g_dir, g_home, ".local/share/lordos/vault")) { pthread_mutex_unlock(&V->mu); return -1; }
    notify_fn = notify;
    static int once;
    if (!once) for (int i = once = 1; i < VLIST_MAX; i++) vps[i].buf_fd = vps[i].wake_fd = -1;       /* 0 is somebody's descriptor */
    if (V->wake_fd < 0) V->wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    record_read();
    /* the list, once: the principal's lord-vault may be started again with the others at work */
    pthread_mutex_lock(&lmu);
    if (strcmp(list_home, g_home)) { snprintf(list_home, sizeof list_home, "%s", g_home); settle(); }
    pthread_mutex_unlock(&lmu);
    protect();
    ready = 1;
    pthread_mutex_unlock(&V->mu);
    return 0;
}

void vplace_stop(void) { for (int i = 0; i < VLIST_MAX; i++) if (vps[i].used) { V = &vps[i]; V->running = 0; wake(); } V = &vps[0]; }
#ifdef VPLACE_TEST
void vplace_test_again(void) { list_home[0] = 0; }           /* as if the session started now */
void vplace_test_as(unsigned no) { Vp *v = vp_of(no); V = v ? v : &vps[0]; }
#endif
