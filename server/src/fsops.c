/* fsops.c — file operations for lord.fs (the Files app).
 *
 * Roots: everything works only inside the home folder and the user's mounts
 * (/media/$USER/… and /run/media/$USER/…: USB sticks and disks), and never writes in the
 * protected folders (fsops_protected: the launcher's, the installed apps and the settings).
 *
 * - Copy and move: in a dedicated thread per job (FsJob), so a large copy does not freeze the
 *   interface; JS polls the progress with lord.fs.jobs(). Recursive, keeps permissions and
 *   dates, never overwrites anything (O_EXCL) and copies symbolic links as links. Each file
 *   is a reflink where the file system can, else copy_file_range, else read/write; small
 *   files go to a few threads of the job at once. Moving is a rename; across different disks
 *   it copies and then deletes the original.
 * - Trash: the freedesktop.org specification (the same as GNOME and KDE): the home folder's
 *   in ~/.local/share/Trash and, for mounted disks, $mount/.Trash-$uid. Each
 *   item goes in files/ with its .trashinfo (Path, DeletionDate) in info/. Deleting for real
 *   is only possible inside a trash: there is no general "delete".
 * - Walks (folder size, search, recents) bounded by time, count and
 *   depth, and without following links. */

#include "fsops.h"
#include "fsprotect.h"
#include "errcode.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <linux/fs.h>
#include <linux/openat2.h>
#include <poll.h>
#include <stdint.h>
#include <sys/vfs.h>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <ftw.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/statvfs.h>
#include <sys/xattr.h>
#include <time.h>
#include <stdarg.h>
#include <unistd.h>

/* snprintf for paths: if it does not fit, leaves the string empty (and returns -1). */
__attribute__((format(printf, 3, 4)))
static int pathf(char *out, size_t n, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(out, n, fmt, ap);
    va_end(ap);
    if (r < 0 || (size_t)r >= n) { if (n) out[0] = 0; return -1; }
    return r;
}

/* numbers for the paths of a list that isn't as lord-server writes it: no vault has them */
#define VAULT_ODD 0x80000000u
static int vault_set(unsigned no, const char *real, int said);
static char home[PATH_MAX], media1[PATH_MAX], media2[PATH_MAX], remote_root[PATH_MAX];

/* a text of the vault's folder, whole ("" when it isn't there; NULL: it is, and it can't be read): freed by the caller */
static char *vault_text(const char *name, size_t max) {
    char p[PATH_MAX + 64];
    struct stat st;
    pathf(p, sizeof p, "%s%s/%s", home, VAULT_DIR, name);
    errno = ENOENT;
    int fd = home[0] ? open(p, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK) : -1;
    if (fd < 0) return errno == ENOENT || errno == ENOTDIR ? calloc(1, 1) : NULL;
    size_t at = 0, cap = !fstat(fd, &st) && S_ISREG(st.st_mode) && (size_t)st.st_size < max ? (size_t)st.st_size : 0;
    char *b = cap || (S_ISREG(st.st_mode) && !st.st_size) ? malloc(cap + 1) : NULL;
    for (ssize_t n; b && at < cap && (n = read(fd, b + at, cap - at)) != 0;) { if (n < 0) { if (errno == EINTR) continue; free(b); b = NULL; break; } at += (size_t)n; }
    close(fd);
    if (b) b[at] = 0;
    return b;
}

/* Where the Passwords vaults are, for the processes that aren't lord-server and share these rules (vault/vplace.c's record,
 * "path …", "old-path …"; and the list of several, vault/vlist.h, "path …" of each). lord-server's own changes go through
 * fsops_protect_file and fsops_protect_vault.
 *   lord-server comes here again with the vaults in use (another theme): what it says of each vault is what counts, so of the list only
 * those it hasn't said anything of are taken. What can't be read takes no protection off. */
static void vault_place(int other_home) {
    if (other_home) fsops_protect_vaults_only(NULL, 0);
    char *l = vault_text("vaults", FSOPS_VAULTS * (2 * PATH_MAX + 512)), *b = vault_text("place", 4 * PATH_MAX + 512);
    unsigned no = 0, had[FSOPS_VAULTS];
    int nh = 0, first = 0;
    /* any "path" there is protected, whether the list is well written or not: too much is no harm. The principal's is in "place" */
    for (char *s = l ? l : (char *)"", *e; (e = strchr(s, '\n')); s = e + 1) {
        *e = 0;
        if (!strncmp(s, "vault ", 6) && strspn(s + 6, "0123456789") == strlen(s + 6) && strlen(s + 6) < 10) { no = (unsigned)atoi(s + 6); first = !no; }
        if (first || strncmp(s, "path /", 6)) continue;
        int twice = !no;
        for (int i = 0; i < nh; i++) twice |= had[i] == no;
        if (nh < FSOPS_VAULTS && !twice) had[nh++] = no;
        vault_set(twice ? VAULT_ODD : no, s + 5, 1);
    }
    free(l);
    if (!b || (!b[0] && !other_home)) { free(b); return; }
    const char *now = "", *old = "";
    for (char *s = b, *e; (e = strchr(s, '\n')); s = e + 1) {
        *e = 0;
        if (!strncmp(s, "path /", 6)) now = s + 5;
        else if (!strncmp(s, "old-path /", 10)) old = s + 9;
    }
    fsops_protect_file(FSOPS_PF_VAULT, now);                 /* set once each: another thread never sees it empty in between */
    fsops_protect_file(FSOPS_PF_VAULT_OLD, old);
    free(b);
}

static void vault_forget(void);
void fsops_init(const char *h, const char *user) {
    int other = strcmp(home, h) != 0;
    pathf(home, sizeof home, "%s", h);
    pathf(remote_root, sizeof remote_root, "%s/.local/share/lordos/remote", home);
    pathf(media1, sizeof media1, "/media/%s", user && *user ? user : "-");
    pathf(media2, sizeof media2, "/run/media/%s", user && *user ? user : "-");
    vault_place(other);
    vault_forget();
}

/* the Passwords vault is out of every root: lord-vault's and vault/vplace.c's alone */
int fsops_allowed(const char *real) { return (fsprotect_under(real, home) || fsprotect_under(real, media1) || fsprotect_under(real, media2)) && !fsops_vault(real); }
const char *fsops_home(void) { return home; }

/* Reading only (0.8.5, Files → This computer): the whole tree as the session user, so the system's
 * own permissions decide, except the kernel's and the runtime's pseudo-filesystems: /proc (this
 * process's memory, environment and open files), /sys, /dev and /run (the session's sockets and
 * runtime files; /run/media/$USER stays a root). Writing keeps fsops_allowed. */
/* each slot has two texts, so that one can be set in vault/vplace.c's thread while the others read */
static char pbuf[FSOPS_PF_COUNT][2][PATH_MAX];
static _Atomic int pcur[FSOPS_PF_COUNT];
#define PFILE(i) (pbuf[i][pcur[i]])
#define VFILE(k) PFILE(FSOPS_PF_VAULT + (k))             /* the vaults' own: the principal, the one from before, and the others' */
static _Atomic int nvf;                                  /* one more than the last of those in use: with one vault nothing more is looked at than it takes */

static int family_match(const char *real, const char *file) {
    size_t n = strlen(file);
    return n && !strncmp(real, file, n) && (real[n] == 0 || real[n] == '.');
}

/* Hands' action log folder where it really is (handslog_dir_real): with ~/.local or ~/.local/state a link to another
 * disk the lexical path below doesn't match what realpath gave lord.fs */
static char hands_real[PATH_MAX];
void fsops_protect_hands(const char *real) {
    if (!real || real[0] != '/' || snprintf(hands_real, sizeof hands_real, "%s", real) >= (int)sizeof hands_real) hands_real[0] = 0;
}

/* ---- is this the Passwords vault, or does it hold it? ----
 * The one answer every gate asks for (docs/PASSWORDS-KDBX.md 6.4 lists them; AGENTS.md "Passwords on a .kdbx", K3). Three
 * things are the vault: the file where the person keeps it, with its family ("v.kdbx.lordos-tmp"); the one from before a
 * conversion; and the folder of the vaults LordOS keeps, whole. They are recognised by what they are, device and inode, and
 * by text too: a FAT, exFAT or NTFS disk opens V.KDBX for v.kdbx, a hard link or a bind mount gives a file another path,
 * and ~/.local may be a link to another disk.
 *   Nothing is remembered from the start of the process: where things are is looked at every 50 ms while somebody asks, so
 * a disk mounted later or a link changed while running count; and the folder lord-vault has open goes on counting wherever
 * the link points afterwards (fsops_vault_open). A link to a disk that isn't there protects the place it names. A path that
 * can't be followed (a loop) protects any ".../lordos/vault". Every thread asks (fsasync.c's workers): vmu. */
#define VAULT_UP 48
static void unescape_mount(char *s);
static int remote_type(const char *ty);
typedef struct { dev_t dev; ino_t ino; } Id;
/* up[0]: the folder itself, when it is there; then the ones above. mnt: the mount it is reached through (0: not known).
 * fold: names on its way may not tell upper from lower case */
typedef struct { char path[PATH_MAX]; Id up[VAULT_UP]; int n, there, fold; uint64_t mnt; } Place;
/* the file, and the one from before: itself (file), the folder it is in and the ones above (in) */
typedef struct { Place in; Id file; int has; char name[NAME_MAX + 1]; } Filed;
static struct { Place now, open; Filed f[FSOPS_VAULTS]; int lost, openfd, looked; unsigned tick; double at; } vault = { .openfd = -1 };
static pthread_mutex_t vmu = PTHREAD_MUTEX_INITIALIZER;
/* the mounts that decide whether a path is on a server: every network one, and what is mounted under them. Read again only
 * when the kernel says that the mounts changed */
typedef struct { char *path; size_t len; int remote; } Mount;
static struct { Mount *m; int n, fd; } mounts = { .fd = -1 };

/* another home, perhaps: where the path leads is looked at again. The folder that is open stays (a new theme calls
 * fsops_init again with lord-vault running) */
static void vault_forget(void) {
    pthread_mutex_lock(&vmu);
    vault.looked = 0;
    if (mounts.fd >= 0) close(mounts.fd);
    mounts.fd = -1;
    pthread_mutex_unlock(&vmu);
}
static double coarse(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC_COARSE, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static int id_same(const Id *a, const Id *b) { return a->ino == b->ino && a->dev == b->dev; }

/* what path is, or what fd is open on (path ""), and through which mount. 0, or -1 */
static int look_at(int fd, const char *path, Id *id, uint64_t *mnt) {
    struct statx x;
    if (statx(fd, path, AT_EMPTY_PATH | AT_NO_AUTOMOUNT | AT_STATX_DONT_SYNC, STATX_INO | STATX_MNT_ID, &x)) return -1;
    id->dev = makedev(x.stx_dev_major, x.stx_dev_minor);
    id->ino = x.stx_ino;
    if (mnt) *mnt = x.stx_mask & STATX_MNT_ID ? x.stx_mnt_id : 0;
    return 0;
}

/* the identities of dir (o[0], *there) and of the folders above it */
static int ids_up(const char *dir, Id *o, int max, int *there) {
    char p[PATH_MAX];
    int n = 0;
    if (there) *there = 0;
    pathf(p, sizeof p, "%s", dir);
    for (int first = 1; p[0] && n < max; first = 0) {
        if (!look_at(AT_FDCWD, p, &o[n], NULL)) { n++; if (first && there) *there = 1; }
        char *s = strrchr(p, '/');
        if (!s || s == p) break;
        *s = 0;
    }
    return n;
}

/* with vmu held */
static void mounts_look(void) {
    struct pollfd pf = { .fd = mounts.fd, .events = POLLPRI };
    if (mounts.fd >= 0 && poll(&pf, 1, 0) == 0) return;
    if (mounts.fd < 0) mounts.fd = open("/proc/self/mounts", O_RDONLY | O_CLOEXEC);
    for (int i = 0; i < mounts.n; i++) free(mounts.m[i].path);
    mounts.n = 0;
    int fd = mounts.fd < 0 ? -1 : fcntl(mounts.fd, F_DUPFD_CLOEXEC, 0);
    if (fd < 0) return;
    lseek(fd, 0, SEEK_SET);
    FILE *f = fdopen(fd, "r");
    if (!f) { close(fd); return; }
    char line[4096], mnt[2048], ty[64];
    int servers = 0;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "%*s %2047s %63s", mnt, ty) != 2) continue;
        unescape_mount(mnt);
        Mount *q = realloc(mounts.m, sizeof *q * (size_t)(mounts.n + 1));
        char *d = q ? strdup(mnt) : NULL;
        if (q) mounts.m = q;
        if (!d) continue;
        q[mounts.n++] = (Mount){ d, strlen(d), remote_type(ty) };
        servers += remote_type(ty);
    }
    fclose(f);
    if (!servers) { for (int i = 0; i < mounts.n; i++) free(mounts.m[i].path); mounts.n = 0; }     /* what most have: nothing to compare with */
}

/* with vmu held: fsops_remote_path, from the list kept */
static int on_server(const char *real) {
    size_t best = 0;
    int remote = 0;
    for (int i = 0; i < mounts.n; i++) {
        const Mount *m = &mounts.m[i];
        if (m->len < best || (strcmp(m->path, "/") && (strncmp(real, m->path, m->len) || (real[m->len] && real[m->len] != '/')))) continue;
        best = m->len;
        remote = m->remote;
    }
    return remote;
}

/* p with every link on its way followed by hand, so that what doesn't exist (yet) has a path all the same. 0, or -1: a
 * loop, or too long */
static int follow(const char *p, char *out, size_t n) {
    char todo[PATH_MAX * 2], done[PATH_MAX] = "";
    int links = 0;
    if (snprintf(todo, sizeof todo, "%s", p) >= (int)sizeof todo) return -1;
    for (char *c = todo; *c;) {
        while (*c == '/') c++;
        size_t l = strcspn(c, "/");
        if (!l) break;
        char part[NAME_MAX + 1], at[PATH_MAX], to[PATH_MAX], rest[PATH_MAX * 2];
        if (l >= sizeof part) return -1;
        memcpy(part, c, l);
        part[l] = 0;
        c += l;
        if (!strcmp(part, ".")) continue;
        if (!strcmp(part, "..")) { char *s = strrchr(done, '/'); if (s) *s = 0; continue; }
        if (snprintf(at, sizeof at, "%s/%s", done, part) >= (int)sizeof at) return -1;
        ssize_t k = readlink(at, to, sizeof to - 1);
        if (k < 0) { memcpy(done, at, sizeof done); continue; }
        to[k] = 0;
        if (++links > 40 || snprintf(rest, sizeof rest, "%s%s", to, c) >= (int)sizeof rest) return -1;
        if (to[0] == '/') done[0] = 0;
        memcpy(todo, rest, sizeof todo);
        c = todo;
    }
    return snprintf(out, n, "%s", done[0] ? done : "/") >= (int)n ? -1 : 0;
}

#ifdef FSOPS_TEST
int fsops_test_fold, fsops_test_mode;                          /* mode: 1 the texts and nothing else; 2 every folder above, always */
#define TEST_MODE fsops_test_mode
#define FOLD_ALWAYS 1
#else
#define FOLD_ALWAYS 0
#define TEST_MODE 0
#endif
static int folds(const char *dir) {
    struct statfs f;
#ifdef FSOPS_TEST
    if (fsops_test_fold) return 1;
#endif
    if (statfs(dir, &f)) return 0;
    unsigned long t = (unsigned long)f.f_type & 0xffffffff;
    if (t == 0x4d44 /* vfat */ || t == 0x2011bab0 /* exfat */ || t == 0x5346544e || t == 0x7366746e /* ntfs, ntfs3 */ || t == 0x65735546 /* fuseblk: ntfs-3g */) return 1;
    char p[PATH_MAX];                                        /* ext4 and f2fs have it folder by folder */
    pathf(p, sizeof p, "%s", dir);
    for (char *s; p[0]; *s = 0) {
        int fd = open(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NONBLOCK), fl = 0;
        int yes = fd >= 0 && !ioctl(fd, FS_IOC_GETFLAGS, &fl) && (fl & FS_CASEFOLD_FL);
        if (fd >= 0) close(fd);
        if (yes) return 1;
        if (!(s = strrchr(p, '/'))) break;
    }
    return 0;
}

/* a name of the family of base ("v.kdbx", "v.kdbx.lordos-tmp"); fold: upper and lower case alike, and any letter that
 * isn't ASCII taken as alike too, since each file system has its own idea of those */
static int family_name(const char *name, const char *base, int fold) {
    for (; *base; name++, base++) {
        unsigned char a = (unsigned char)*name, b = (unsigned char)*base;
        if (a == b) continue;
        if (!fold || !a) return 0;
        if (a >= 0x80 && b >= 0x80) continue;
        if (tolower(a) != tolower(b)) return 0;
    }
    return !*name || *name == '.';
}

/* with vmu held: what the folder p->path is now */
static void place_look(Place *p) {
    Id was[2] = { p->up[0], p->up[1] }, me;
    uint64_t mnt = 0;
    int before = p->there, n = p->n;
    p->n = ids_up(p->path, p->up, VAULT_UP, &p->there);
    p->mnt = p->there && !look_at(AT_FDCWD, p->path, &me, &mnt) ? mnt : 0;
    if (!p->there) p->fold = 0;
    else if (FOLD_ALWAYS || !before || n != p->n || !id_same(&was[0], &p->up[0]) || (n > 1 && !id_same(&was[1], &p->up[1]))) p->fold = folds(p->path);
}

/* With vmu held: where the vault is, at most every 50 ms (whether there is one or not), and at once when lord-server says
 * that it changed. In between, what is asked costs no look at the vault's own places. */
static void vault_look(void) {
    double t = coarse();
    char p[PATH_MAX + 64];
    if (vault.looked && t - vault.at < 0.05 && t >= vault.at) return;
    vault.looked = 1;
    vault.at = t;
    vault.tick++;
    mounts_look();
    pathf(p, sizeof p, "%s%s", home, VAULT_DIR);
    vault.lost = home[0] && follow(p, vault.now.path, sizeof vault.now.path);
    if (!home[0] || vault.lost) vault.now.path[0] = 0;
    place_look(&vault.now);
    if (vault.openfd >= 0) {                                 /* moved while it was open: where it is now */
        char l[64], r[PATH_MAX];
        snprintf(l, sizeof l, "/proc/self/fd/%d", vault.openfd);
        ssize_t n = readlink(l, r, sizeof r - 1);
        r[n > 0 ? n : 0] = 0;
        if (r[0] == '/' && strcmp(r, vault.open.path)) {
            Id self = vault.open.up[0];
            pathf(vault.open.path, sizeof vault.open.path, "%s", r);
            place_look(&vault.open);
            if (!vault.open.there || !id_same(&self, &vault.open.up[0])) { vault.open.up[0] = self; vault.open.n = vault.open.there = 1; vault.open.mnt = 0; }
        }
    }
    for (int k = 0; k < FSOPS_VAULTS; k++) {
        Filed *f = &vault.f[k];
        if (k >= nvf && !f->in.path[0]) continue;
        char d[PATH_MAX];
        struct stat st;
        pathf(d, sizeof d, "%s", VFILE(k));
        f->has = d[0] && !stat(d, &st) && S_ISREG(st.st_mode);
        if (f->has) { f->file.dev = st.st_dev; f->file.ino = st.st_ino; }
        char *s = strrchr(d, '/');
        if (!s) { f->in.path[0] = f->name[0] = 0; f->in.n = f->in.there = f->in.fold = 0; continue; }
        *s = 0;
        snprintf(f->name, sizeof f->name, "%.*s", NAME_MAX, s + 1);
        pathf(f->in.path, sizeof f->in.path, "%s", d[0] ? d : "/");
        place_look(&f->in);
    }
}

/* lord-server has just opened the folder it gives lord-vault (vault/vclient.c, before it starts): this one is protected
 * for as long as that descriptor is in use, whatever the path leads to later. -1: none */
void fsops_vault_open(int dirfd) {
    char l[64], r[PATH_MAX] = "";
    ssize_t n = -1;
    if (dirfd >= 0) { snprintf(l, sizeof l, "/proc/self/fd/%d", dirfd); n = readlink(l, r, sizeof r - 1); }
    r[n > 0 ? n : 0] = 0;
    pthread_mutex_lock(&vmu);
    if (vault.openfd >= 0) close(vault.openfd);
    vault.openfd = -1;
    vault.looked = 0;
    memset(&vault.open, 0, sizeof vault.open);
    if (dirfd >= 0) {
        Id self;
        vault.openfd = fcntl(dirfd, F_DUPFD_CLOEXEC, 0);
        if (r[0] == '/') { pathf(vault.open.path, sizeof vault.open.path, "%s", r); place_look(&vault.open); }
        if (!look_at(dirfd, "", &self, NULL)) {
            if (!vault.open.there || !id_same(&self, &vault.open.up[0])) { vault.open.n = 1; vault.open.mnt = 0; }
            vault.open.up[0] = self;
            vault.open.there = 1;
        }
    }
    pthread_mutex_unlock(&vmu);
}

/* Is a folder the vault's, or in it? *id: what it is (zeros: it isn't there). Its text already said no. With no link on its
 * way, on the same mount as the vault and names that tell case apart, two different texts are two different folders and that
 * is the answer. Otherwise (a link, the same disk mounted twice or bound elsewhere, a FAT disk) every folder above it is
 * compared. w: the vault's folder by its path, and the one that is open. */
typedef struct { Id id; uint64_t mnt; int there, fold; } Spot;
/* no "//", "." nor "..": a path as realpath gives it */
static int plain(const char *p) {
    for (const char *s = p; (s = strchr(s, '/')); s++)
        if (s[1] == '/' || (s[1] == '.' && (!s[2] || s[2] == '/' || (s[2] == '.' && (!s[3] || s[3] == '/'))))) return 0;
    return 1;
}
static int dir_in_vault(const char *d, const Spot w[2], Id *id) {
    struct open_how how = { .flags = O_PATH | O_DIRECTORY | O_CLOEXEC, .resolve = RESOLVE_NO_SYMLINKS };
    uint64_t mnt = 0;
    int fd = (int)syscall(SYS_openat2, AT_FDCWD, d, &how, sizeof how);
    int walk = TEST_MODE == 2 || fd < 0 || look_at(fd, "", id, &mnt) || !mnt || !plain(d);
    if (fd >= 0) close(fd);
    for (int k = 0; k < 2 && !walk; k++) {
        if (!w[k].there) continue;
        if (id_same(id, &w[k].id)) return 1;
        walk = id->dev == w[k].id.dev && (mnt != w[k].mnt || w[k].fold);
    }
    if (!walk) return 0;
    Id up[VAULT_UP];
    int there, n = ids_up(d, up, VAULT_UP, &there);
    if (there) *id = up[0]; else memset(id, 0, sizeof *id);
    for (int i = 0; i < n; i++) for (int k = 0; k < 2; k++) if (w[k].there && id_same(&up[i], &w[k].id)) return 1;
    return 0;
}

/* Asked for every file of a copy or a search, so the usual answer, no, has to be cheap: the texts, one look at what real is,
 * and for a folder that wasn't the last one asked about, one more (dir_in_vault). A path on a Cloud account or a network
 * share isn't touched: lord.fs promises not to make the interface wait for a server, and the vaults are never on one.
 * tests/fsops_test.c bounds the cost against the texts alone. */
/* lord-server's own folder about the vaults (VAULTS_DIR): the same for lord.fs as the vault's. wplinks.c opens it only when it isn't
 * a link, so its real path ends in that name, and only those are looked at twice */
static int about_vaults(const char *real) {
    char p[PATH_MAX + 64], at[PATH_MAX];
    if (!strstr(real, "/vaults")) return 0;
    pathf(p, sizeof p, "%s%s", home, VAULTS_DIR);
    return fsprotect_under(real, p) || fsprotect_resolve(p, at, sizeof at) || fsprotect_under(real, at);
}
int fsops_vault(const char *real) {
    static _Thread_local char last[PATH_MAX];
    static _Thread_local unsigned tick;
    static _Thread_local int last_in;
    static _Thread_local Id last_id;
    char p[PATH_MAX + 64];
    if (!real || !home[0]) return 0;
    pathf(p, sizeof p, "%s%s", home, VAULT_DIR);
    if (fsprotect_under(real, p) || about_vaults(real)) return 1;
    int nf = nvf;
    for (int k = 0; k < nf; k++) if (family_match(real, VFILE(k))) return 1;
    if (TEST_MODE == 1) return 0;

    Spot w[2], file[FSOPS_VAULTS], in[FSOPS_VAULTS];
    pthread_mutex_lock(&vmu);
    vault_look();
    unsigned now = vault.tick;
    int hit = 0, any = 0, remote = on_server(real);
    for (int k = 0; k < 2; k++) {
        const Place *v = k ? &vault.open : &vault.now;
        hit |= v->path[0] && fsprotect_under(real, v->path);
        w[k] = (Spot){ v->up[0], v->mnt, v->there, v->fold };
        any |= v->there;
    }
    for (int k = 0; k < nf; k++) {
        const Filed *f = &vault.f[k];
        file[k] = (Spot){ .id = f->file, .there = f->has };
        in[k] = (Spot){ .id = f->in.up[0], .there = f->in.there };
        any |= f->has || f->in.there;
    }
    for (const char *s = real; vault.lost && !hit && (s = strstr(s, "/lordos/vault")); s++) hit = !s[13] || s[13] == '/';
    pthread_mutex_unlock(&vmu);
    if (hit || remote || !any) return hit;

    Id me;
    int there = !look_at(AT_FDCWD, real, &me, NULL);
    for (int k = 0; k < 2 && there; k++) if (w[k].there && id_same(&me, &w[k].id)) return 1;
    for (int k = 0; k < nf && there; k++) if (file[k].there && id_same(&me, &file[k].id)) return 1;
    const char *b = strrchr(real, '/');
    size_t l = b ? (size_t)(b - real) : 0;
    if (!b || l >= sizeof last) return 0;
    if (!l) l = 1;
    if (tick != now || strncmp(last, real, l) || last[l]) {
        memcpy(last, real, l);
        last[l] = 0;
        tick = now;
        last_in = dir_in_vault(last, w, &last_id);
    }
    if (last_in) return 1;
    for (int k = 0; k < nf; k++) {
        if (!in[k].there || !id_same(&last_id, &in[k].id)) continue;
        pthread_mutex_lock(&vmu);
        hit |= vault.f[k].name[0] && family_name(b + 1, vault.f[k].name, vault.f[k].in.fold);
        pthread_mutex_unlock(&vmu);
    }
    return hit;
}

/* what real is, for the two questions that follow (*there: it exists and isn't on a server). Leaves vmu held */
static void what_is(const char *real, Id *me, int *there) {
    pthread_mutex_lock(&vmu);
    vault_look();
    int remote = on_server(real);
    pthread_mutex_unlock(&vmu);
    *there = !remote && !look_at(AT_FDCWD, real, me, NULL);
    pthread_mutex_lock(&vmu);
}

int fsops_vault_holds(const char *real) {
    char p[PATH_MAX + 64];
    Id me;
    if (!real || !home[0]) return 0;
    pathf(p, sizeof p, "%s%s", home, VAULT_DIR);
    int nf = nvf;
    for (int i = -1; i < nf; i++) { const char *t = i < 0 ? p : VFILE(i); if (t[0] && strcmp(t, real) && (fsprotect_under(t, real) || !strcmp(real, "/"))) return 1; }
    if (TEST_MODE == 1) return 0;
    int there, hit = 0;
    what_is(real, &me, &there);
    const Place *w[2] = { &vault.now, &vault.open };
    for (int k = 0; k < 2 && !hit; k++) {
        hit = w[k]->path[0] && strcmp(w[k]->path, real) && fsprotect_under(w[k]->path, real);
        for (int i = w[k]->there; i < w[k]->n && !hit && there; i++) hit = id_same(&me, &w[k]->up[i]);
    }
    for (int k = 0; k < nf && !hit && there; k++) for (int i = 0; i < vault.f[k].in.n && !hit; i++) hit = id_same(&me, &vault.f[k].in.up[i]);
    if (vault.lost && !hit) { size_t l = strlen(real); hit = l >= 7 && !strcmp(real + l - 7, "/lordos"); }
    pthread_mutex_unlock(&vmu);
    return hit;
}

int fsops_vault_file_in(const char *real) {
    Id me;
    int there, hit = 0;
    if (!real || !home[0]) return 0;
    int nf = nvf;
    for (int k = 0; k < nf; k++) { const char *p = VFILE(k); if (p[0] && (family_match(real, p) || fsprotect_under(p, real) || !strcmp(real, "/"))) return 1; }
    what_is(real, &me, &there);
    for (int k = 0; k < nf && !hit && there; k++) {
        hit = vault.f[k].has && id_same(&me, &vault.f[k].file);
        for (int i = 0; i < vault.f[k].in.n && !hit; i++) hit = id_same(&me, &vault.f[k].in.up[i]);
    }
    pthread_mutex_unlock(&vmu);
    return hit;
}

int fsops_vault_cover(const char *h, char (*out)[4096]) {
    int n = 0;
    for (int k = 0, nf = nvf; k < nf; k++) {
        const char *v = VFILE(k), *s = strrchr(v, '/');
        if (!v[0]) continue;
        size_t l = s ? (size_t)(s - v) : 0;
        if (v[0] != '/' || !l || l >= 4096) return -1;
        memcpy(out[n], v, l);
        out[n][l] = 0;
        if (fsprotect_under(h, out[n])) return -1;                 /* the home, or what holds it: it can't be closed */
        int in = 0;                                                /* once each, and not one inside another: closing that one is enough */
        for (int i = 0; i < n && !in; i++) in = fsprotect_under(out[n], out[i]);
        for (int i = 0; i < n && !in; i++) if (fsprotect_under(out[i], out[n])) { memmove(out[i], out[n], 4096); in = 1; for (int j = i + 1; j < n; j++) if (fsprotect_under(out[j], out[i])) { memmove(out[j], out[--n], 4096); j--; } }
        n += !in;
    }
    return n;
}

/* lord-server's own secrets that no lord.fs operation may reach, read or copy: the X cookie (xauth.h), the Passwords vault
 * (fsops_vault), Hands' action log and grant where it really is (hands_real) and where it lexically lives
 * (~/.local/state/lordos/hands), and the Japanese input method's learned words (imelearn.h). The vault was already refused
 * for both reading and copying; this is the one gate both paths share so the X cookie, Hands and the IME get the same parity. */
int fsops_secret(const char *real) {
    if (family_match(real, PFILE(FSOPS_PF_XAUTH))) return 1;       /* the X cookie (xauth.h) */
    if (fsops_vault(real)) return 1;
    if (hands_real[0] && fsprotect_under(real, hands_real)) return 1;
    { char hl[PATH_MAX + 64]; pathf(hl, sizeof hl, "%s%s", home, "/.local/state/lordos/hands"); if (home[0] && fsprotect_under(real, hl)) return 1; }
    for (int i = 0; i < 2 && home[0]; i++) { char l[PATH_MAX + 64], at[PATH_MAX]; pathf(l, sizeof l, "%s/.local/share/lordos/ime/learned%s", home, i ? ".tmp" : ""); if (fsprotect_resolve(l, at, sizeof at) || fsprotect_under(real, at)) return 1; }
    return 0;
}

int fsops_readable(const char *real) {
    /* the X cookie (xauth.h), the vault, Hands' action log and grant (hands/handslog.h; the person reads it in Settings → AI →
     * Hands, a page no agent reaches, never through lord.fs) and the Japanese input method's learned words: lord-server's alone */
    if (fsops_secret(real)) return 0;
    if (fsops_allowed(real)) return 1;
    if (real[0] != '/') return 0;
    static const char *const pseudo[] = { "/proc", "/sys", "/dev", "/run", NULL };
    for (int i = 0; pseudo[i]; i++) if (fsprotect_under(real, pseudo[i])) return 0;
    return 1;
}

/* The files' slots are written with pfm held. Whose each of the other vaults' is: its number, 0 when it is free. */
static pthread_mutex_t pfm = PTHREAD_MUTEX_INITIALIZER;
static unsigned pfno[FSOPS_PF_COUNT - FSOPS_PF_VAULT_MORE];
static void slot_set(int slot, const char *real) {
    char *b = pbuf[slot][!pcur[slot]];
    if (!real || strlen(real) >= PATH_MAX) real = "";
    if (strcmp(PFILE(slot), real)) { memcpy(b, real, strlen(real) + 1); pcur[slot] = !pcur[slot]; }
    if (slot >= FSOPS_PF_VAULT) {
        int n = 0;
        for (int k = 0; k < FSOPS_VAULTS; k++) if (VFILE(k)[0]) n = k + 1;
        nvf = n;
        vault_forget();
    }
}
void fsops_protect_file(int slot, const char *real) {
    if (slot < 0 || slot >= FSOPS_PF_VAULT_MORE) return;
    pthread_mutex_lock(&pfm);
    slot_set(slot, real);
    pthread_mutex_unlock(&pfm);
}
static int slot_of(unsigned no) { for (int i = 0; i < FSOPS_PF_COUNT - FSOPS_PF_VAULT_MORE; i++) if (pfno[i] == no) return i; return -1; }
/* said: by the list on the disk, which is taken only when there is nothing here of that vault */
static int vault_set(unsigned no, const char *real, int said) {
    int gone = !real || !real[0], odd = no >= VAULT_ODD, have = 0;
    pthread_mutex_lock(&pfm);
    int i = odd ? -1 : slot_of(no);
    if (said) have = i >= 0;
    for (int k = 0; odd && k < FSOPS_PF_COUNT - FSOPS_PF_VAULT_MORE; k++) { have |= pfno[k] && !strcmp(PFILE(FSOPS_PF_VAULT_MORE + k), real); if (pfno[k] >= no) no = pfno[k] + 1; }
    if (i < 0 && !gone && !have) {
        i = slot_of(0);
        for (int k = 0; i < 0 && !odd && k < FSOPS_PF_COUNT - FSOPS_PF_VAULT_MORE; k++) if (pfno[k] >= VAULT_ODD) i = k;      /* one of the list goes before what an odd text said */
    }
    if (i >= 0 && !have) { slot_set(FSOPS_PF_VAULT_MORE + i, gone ? "" : real); pfno[i] = gone ? 0 : no; }
    pthread_mutex_unlock(&pfm);
    return i < 0 && !gone && !have ? -1 : 0;
}
int fsops_protect_vault(unsigned no, const char *real) { return no && no < VAULT_ODD ? vault_set(no, real, 0) : -1; }
void fsops_protect_vaults_only(const unsigned *no, int n) {
    pthread_mutex_lock(&pfm);
    for (int i = 0; i < FSOPS_PF_COUNT - FSOPS_PF_VAULT_MORE; i++) {
        int is = !pfno[i];
        for (int k = 0; k < n; k++) is |= pfno[i] == no[k];
        if (!is) { slot_set(FSOPS_PF_VAULT_MORE + i, ""); pfno[i] = 0; }
    }
    pthread_mutex_unlock(&pfm);
}

/* real is one of the protected files or of its family */
static int pfile_match(const char *real) {
    for (int i = 0; i < FSOPS_PF_COUNT; i++) if (family_match(real, PFILE(i))) return 1;
    return 0;
}

static int zone_of(const char *real, int holds);
int fsops_protected(const char *real) {
    if (pfile_match(real)) return 1;
    if (hands_real[0] && fsprotect_under(real, hands_real)) return 1;
    if (fsops_vault(real)) return 1;
    for (int i = 0; fsprotect_paths[i]; i++) {
        char p[PATH_MAX + 64];
        pathf(p, sizeof p, "%s%s", home, fsprotect_paths[i]);
        if (fsprotect_under(real, p)) return 1;
    }
    const char *hosts = home[0] ? fsprotect_hosts_at(real) : NULL;
    if (!hosts) return 0;
    char c[PATH_MAX + 64], at[PATH_MAX];
    pathf(c, sizeof c, "%s/.config", home);
    if (fsprotect_under(real, c)) return fsprotect_hosts(real + strlen(c));
    if (!fsprotect_resolve(c, at, sizeof at) && fsprotect_under(real, at)) return fsprotect_hosts(real + strlen(at));      /* ~/.config, a link elsewhere */
    for (; hosts; hosts = fsprotect_hosts_at(hosts + 1)) {      /* a browser's folder, a link elsewhere: also below another of that name */
        char up[PATH_MAX];
        pathf(up, sizeof up, "%.*s", (int)(hosts - real), real);
        if (up[0] && zone_of(up, 0)) return 1;
    }
    return 0;
}

/* ---- a folder that arrives in ~/.config with a NativeMessagingHosts already in it ----
 * What a browser starts is refused by its path (above), and a folder prepared elsewhere would bring it under another one. So whatever
 * arrives there is looked at: by a rename, a move, a copy or from the Trash. "There" is ~/.config, where it really is, and what a
 * link in it leads to, two folders down as browsers keep theirs (~/.config/<browser>, ~/.config/<maker>/<browser>). */
#define ZONE_LEVELS 2
#define ZONE_MAX 200000                      /* names looked at in ~/.config: beyond it, everything is there */
typedef struct { const char *real; int best, holds; long left; } Zone;

static int server_path(const char *p) {
    pthread_mutex_lock(&vmu);
    mounts_look();
    int r = on_server(p);
    pthread_mutex_unlock(&vmu);
    return r;
}
/* where the link dir/name leads, also to nothing yet; a server isn't asked. 0, or -1: it isn't a link, or can't be told */
static int lead(const char *dir, const char *name, char *out, size_t n) {
    char l[PATH_MAX], to[PATH_MAX], at[PATH_MAX * 2];
    if (snprintf(l, sizeof l, "%s/%s", dir, name) >= (int)sizeof l) return -1;
    ssize_t k = readlink(l, to, sizeof to - 1);
    if (k <= 0) return -1;
    to[k] = 0;
    if (to[0] == '/') pathf(at, sizeof at, "%s", to); else pathf(at, sizeof at, "%s/%s", dir, to);
    if (server_path(at)) return snprintf(out, n, "%s", at) >= (int)n ? -1 : 0;
    return follow(l, out, n);
}
/* z->real is in root, which is level folders below ~/.config, or it is what will hold it */
static void zone_near(Zone *z, const char *root, int level) {
    if (fsprotect_under(z->real, root)) for (const char *s = z->real + strlen(root); *s; s++) level += *s == '/';
    else if (!z->holds || !fsprotect_under(root, z->real)) return;
    if (z->best < 0 || level < z->best) z->best = level;
}
static void zone_links(Zone *z, const char *dir, int level) {
    DIR *d = opendir(dir);
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        char p[PATH_MAX], to[PATH_MAX];
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (--z->left < 0) { z->best = 0; break; }
        if (e->d_type != DT_LNK && e->d_type != DT_DIR && e->d_type != DT_UNKNOWN) continue;
        if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p) continue;
        if (e->d_type != DT_DIR && !lead(dir, e->d_name, to, sizeof to)) {
            zone_near(z, to, level);
            if (server_path(to)) continue;
            pathf(p, sizeof p, "%s", to);
        }
        if (level < ZONE_LEVELS) zone_links(z, p, level + 1);
    }
    closedir(d);
}
/* 0: what is written at real isn't ~/.config's. Otherwise 1 + the folders from there to it. holds: nor below it, when it arrives with more inside */
static int zone_of(const char *real, int holds) {
    char c[PATH_MAX + 64], at[PATH_MAX];
    Zone z = { real, -1, holds, ZONE_MAX };
    if (!home[0]) return 0;
    pathf(c, sizeof c, "%s/.config", home);
    zone_near(&z, c, 0);
    if (z.best < 0 && !fsprotect_resolve(c, at, sizeof at)) {
        zone_near(&z, at, 0);
        if (z.best < 0) zone_links(&z, at, 1);
    }
    return z.best + 1;
}
static int zone(const char *real) { return zone_of(real, 1); }
int fsops_browser_place(const char *real) { return zone(real) > 0; }

#ifdef FSOPS_TEST
long fsops_test_names;                       /* how many names a look takes, at most */
void (*fsops_test_arriving)(int step);       /* 0: looked at, not there yet; 1: there, not looked at again */
#define ARRIVING(s) do { if (fsops_test_arriving) fsops_test_arriving(s); } while (0)
#define LOOK_NAMES (fsops_test_names ? fsops_test_names : 5000000)
#else
#define ARRIVING(s) ((void)0)
#define LOOK_NAMES 5000000
#endif
#define LOOK_DEEP 128
enum { HOLDS_NO, HOLDS_HOSTS, HOLDS_MAYBE };     /* MAYBE: it can't be told (too big, too slow, not readable, or it changed meanwhile) */
typedef struct { long left; struct timespec until; } Look;
static void look_start(Look *k) {
    k->left = LOOK_NAMES;
    clock_gettime(CLOCK_MONOTONIC, &k->until);
    k->until.tv_sec += gettid() == getpid() ? 3 : 120;      /* the interface's thread, or a worker */
}
/* is there one in the folder at/name, down to deep folders below it? whole: all of it was meant to be looked at */
static int holds_hosts(int at, const char *name, int deep, int whole, Look *k) {
    int fd = openat(at, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return errno == ENOTDIR || errno == ELOOP ? HOLDS_NO : HOLDS_MAYBE;
    DIR *d = fdopendir(fd);
    if (!d) { close(fd); return HOLDS_MAYBE; }
    int r = HOLDS_NO;
    for (struct dirent *e; !r;) {
        errno = 0;
        if (!(e = readdir(d))) { if (errno) r = HOLDS_MAYBE; break; }
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (!strcasecmp(e->d_name, FSPROTECT_HOSTS)) { r = HOLDS_HOSTS; break; }
        struct timespec t;
        if (--k->left < 0) r = HOLDS_MAYBE;
        else if (!(k->left & 255) && !clock_gettime(CLOCK_MONOTONIC, &t) && t.tv_sec > k->until.tv_sec) r = HOLDS_MAYBE;
        else if (deep && (e->d_type == DT_DIR || e->d_type == DT_UNKNOWN)) r = holds_hosts(dirfd(d), e->d_name, deep - 1, whole, k);
        else if (whole && (e->d_type == DT_DIR || e->d_type == DT_UNKNOWN)) r = HOLDS_MAYBE;
    }
    closedir(d);
    return r;
}
static int filling(const char *real);
/* who can write at to (no link on its way) or make it, by who has each folder down to it: the system alone, the person too, or somebody
 * else. missing: it isn't there */
enum { BY_SYSTEM, BY_PERSON, BY_OTHERS };
static int writers(const char *to, int *missing) {
    char p[PATH_MAX];
    int r = BY_SYSTEM;
    *missing = 0;
    pathf(p, sizeof p, "%s", to);
    for (char *s = p;; s++) {
        s += strcspn(s, "/");
        const char c = *s;
        *s = 0;
        struct stat st;
        if (lstat(p[0] ? p : "/", &st)) { *missing = errno == ENOENT; return *missing ? r : BY_OTHERS; }
        *s = c;
        if (st.st_uid && st.st_uid != geteuid()) return BY_OTHERS;
        /* (the person's own group, Debian's one for each account, is the person) */
        if ((st.st_mode & S_IWOTH) || ((st.st_mode & S_IWGRP) && st.st_gid && !(st.st_gid == getegid() && getegid() == geteuid()))) return BY_OTHERS;
        if (st.st_uid || ((st.st_mode & S_IWGRP) && st.st_gid)) r = BY_PERSON;
        if (!c || !s[1]) return r;
    }
}
/* the one link out of the home that programs keep in their folder: Chromium's and Electron's, to their socket in a folder of theirs in /tmp,
 * which may be gone by now. By that name alone, on both ends: no browser takes a SingletonSocket for its folder or for what it starts.
 * (Their SingletonLock and SingletonCookie lead to a word, so to nothing in the same folder.) */
static int socket_link(const char *name, const char *to) {
    static const char own[] = "SingletonSocket";
    struct stat st;
    const char *b = strrchr(to, '/');
    if (strcmp(name, own) || !b || strcmp(b + 1, own)) return 0;
    return lstat(to, &st) ? errno == ENOENT : S_ISSOCK(st.st_mode);
}
/* the link dir/name, level folders below ~/.config: does it lead to a browser's folder that has one? One that is made there later is
 * refused by fsops_protected, which follows the same links */
static int link_holds(const char *dir, const char *name, int level, Look *k) {
    char to[PATH_MAX];
    struct stat st;
    if (lead(dir, name, to, sizeof to)) return HOLDS_MAYBE;
    if (server_path(to)) return HOLDS_MAYBE;
    if (!fsops_allowed(to)) {
        /* out of where lord.fs writes: the system's is as the system left it; the person's (another disk) is looked at as one in the home,
         * but what isn't there yet would be made unseen; and where somebody else writes, what is there now says nothing */
        int missing, by = writers(to, &missing);
        if (by == BY_SYSTEM) return HOLDS_NO;
        if ((by == BY_OTHERS || missing) && socket_link(name, to)) return HOLDS_NO;
        if (by == BY_OTHERS || missing) return HOLDS_MAYBE;
    }
    if (lstat(to, &st) || !S_ISDIR(st.st_mode)) return HOLDS_NO;        /* a file, or nothing yet, and fsops_protected follows this link */
    if (filling(to)) return HOLDS_MAYBE;
    int r = holds_hosts(AT_FDCWD, to, ZONE_LEVELS - level, 0, k);
    DIR *d = !r && level < ZONE_LEVELS ? opendir(to) : NULL;
    for (struct dirent *e; d && !r && (e = readdir(d));) if (e->d_type == DT_LNK) r = link_holds(to, e->d_name, level + 1, k);
    if (d) closedir(d);
    return r;
}
/* what has just arrived at real, level folders below ~/.config, looked at where it is */
static int arrived(int at, const char *name, const char *real, int level, Look *k) {
    int r = holds_hosts(at, name, LOOK_DEEP, 1, k);
    struct stat st;
    if (r || fstatat(at, name, &st, AT_SYMLINK_NOFOLLOW)) return r ? r : HOLDS_MAYBE;
    if (level > ZONE_LEVELS) return HOLDS_NO;
    char dir[PATH_MAX];
    pathf(dir, sizeof dir, "%s", real);
    if (S_ISLNK(st.st_mode)) {
        char *s = strrchr(dir, '/');
        *s = 0;
        return link_holds(dir, s + 1, level, k);
    }
    if (level == ZONE_LEVELS || !S_ISDIR(st.st_mode)) return HOLDS_NO;
    DIR *d = opendir(dir);
    if (!d) return HOLDS_MAYBE;
    for (struct dirent *e; !r && (e = readdir(d));) if (e->d_type == DT_LNK) r = link_holds(dir, e->d_name, level + 1, k);
    closedir(d);
    return r;
}
int fsops_link_browser(const char *real) {
    struct stat st;
    Look k;
    int z = !lstat(real, &st) && S_ISLNK(st.st_mode) ? zone(real) : 0;
    look_start(&k);
    return z && arrived(AT_FDCWD, real, real, z - 1, &k) != HOLDS_NO;
}
static const char *holds_said(int r) { return r == HOLDS_HOSTS ? "fs.protectedBrowser" : "fs.protected"; }


/* The same two questions with every protected path resolved first (a link anywhere on its way followed), for a
 * folder handed outside lord.fs, such as a machine's writable share: with ~/.config a link to another disk, the real
 * folder holding settings.json is not under home/.config, and a lexical check would miss it. A protected path that
 * doesn't exist yet is taken as written. */
int fsops_protected_resolved(const char *real) {
    if (fsops_protected(real) || fsops_protected_below(real)) return 1;
    if (hands_real[0] && (fsprotect_under(real, hands_real) || fsprotect_under(hands_real, real))) return 1;
    for (int i = 0; fsprotect_paths[i]; i++) {
        char p[PATH_MAX + 64];
        pathf(p, sizeof p, "%s%s", home, fsprotect_paths[i]);
        if (p[0] && fsprotect_hit(real, p)) return 1;
    }
    for (int i = 0; i < FSOPS_PF_COUNT; i++) if (PFILE(i)[0] && fsprotect_hit(real, PFILE(i))) return 1;
    return 0;
}

/* Is a protected path strictly below real? (Cleaner's rule table: a rule's root must not hold one.) */
static int below(const char *real, int browsers) {
    if (hands_real[0] && strcmp(hands_real, real) && fsprotect_under(hands_real, real)) return 1;   /* Hands' action log, by its real path */
    if (fsops_vault_holds(real)) return 1;
    for (int i = 0; i < FSOPS_PF_COUNT; i++)
        if (PFILE(i)[0] && strcmp(PFILE(i), real) && fsprotect_under(PFILE(i), real)) return 1;
    for (int i = 0; fsprotect_paths[i]; i++) {
        char p[PATH_MAX + 64];
        pathf(p, sizeof p, "%s%s", home, fsprotect_paths[i]);
        if (strcmp(p, real) && fsprotect_under(p, real) && (browsers || !fsprotect_browser(fsprotect_paths[i]))) return 1;
    }
    return 0;
}
int fsops_protected_below(const char *real) { return below(real, 1); }
/* for what isn't moved because of what it holds (from or to, as they are refused): when that is only what a browser starts, it is said */
static const char *holds_code(const char *from, const char *to) {
    const char *r[2] = { from, to };
    int browser = 0;
    for (int i = 0; i < 2; i++) {
        if (r[i] && (fsops_protected(r[i]) || fsops_vault(r[i]) || below(r[i], 0))) return "fs.protected";
        if (r[i] && below(r[i], 1)) browser = 1;
    }
    return browser ? "fs.protectedBrowser" : "fs.protected";
}

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

/* err buffers carry code lines (errcode.h): lord.fs throws them translated */
static void seterr(char *e, size_t n, const char *code) { if (e && n) lerr_set(e, n, code, NULL); }
static void seterrno(char *e, size_t n, int no) { if (e && n) lerr_set(e, n, "sys.errno", "errno", lerr_errno(no), NULL); }

/* Moving a parent of a protected path takes the protected path with it, and a folder arriving under such a
 * name brings its own: neither may happen through rename, move, Trash or restore. RENAME_NOREPLACE: the
 * kernel refuses an existing target, with no gap between a check and the rename. */
static int (*in_use)(const char *real);
void fsops_set_in_use(int (*fn)(const char *real)) { in_use = fn; }
static int (*waits)(const char *real);
void fsops_set_waiting(int (*fn)(const char *real)) { waits = fn; }
static double (*grows)(const char *real);
static void (*make_room)(const char *real, uint64_t bytes, int (*stop)(const void *), const void *ud);
void fsops_set_growing(double (*more)(const char *real), void (*room)(const char *real, uint64_t bytes, int (*stop)(const void *), const void *ud)) { grows = more; make_room = room; }
static int (*broken)(const char *real);
void fsops_set_broken(int (*fn)(const char *real)) { broken = fn; }
double fsops_more(const char *real) { return grows ? grows(real) : 0; }
void fsops_room(const char *real, uint64_t bytes) { if (make_room && bytes) make_room(real, bytes, NULL, NULL); }
/* while a safe grows only lord-server's own thread is refused: the desktop would stand still with it. A worker waits like any other program, and then goes on */
int fsops_waiting(const char *real) { int w = waits ? waits(real) : 0; return w == 2 && gettid() != getpid() ? 0 : w; }
static const char *waiting_code(const char *real) { int w = fsops_waiting(real); return w == 2 ? "fs.growing" : w ? "fs.waiting" : NULL; }
int fsops_in_use(const char *real) { return in_use && in_use(real); }
static int held(const char *real, char *err, size_t errlen) { if (!in_use || !in_use(real)) return 0; seterrno(err, errlen, errno = EBUSY); return 1; }

/* a folder that has to stay where it is for now (its content may change and be copied): Android's save folders while it
 * runs, the only ones; the person reads why, and what to do */
static int (*pinned)(const char *real);
void fsops_set_pinned(int (*fn)(const char *real)) { pinned = fn; }
static int stays(const char *real, char *err, size_t errlen) { if (!pinned || !pinned(real)) return 0; seterr(err, errlen, "fs.androidUses"); errno = EBUSY; return 1; }

int fsops_rename(const char *from, const char *to, char *err, size_t errlen) { return fsops_rename_at(AT_FDCWD, from, from, AT_FDCWD, to, to, err, errlen); }

static int enter(int fromfd, const char *from, const char *real_from, int tofd, const char *to, const char *real_to, char *err, size_t errlen);
int fsops_rename_at(int fromfd, const char *from, const char *real_from, int tofd, const char *to, const char *real_to, char *err, size_t errlen) {
    if (held(real_from, err, errlen) || stays(real_from, err, errlen)) return -1;
    if (fsops_protected(real_from) || fsops_protected(real_to) || fsops_protected_below(real_from) || fsops_protected_below(real_to)) {
        seterr(err, errlen, holds_code(real_from, real_to));
        return -1;
    }
    return enter(fromfd, from, real_from, tofd, to, real_to, err, errlen);
}

static int put_name(int fromfd, const char *from, int tofd, const char *to, char *err, size_t errlen) {
    if (!renameat2(fromfd, from, tofd, to, RENAME_NOREPLACE)) return 0;
    if (errno == EINVAL || errno == ENOSYS) {
        /* FUSE filesystems (rclone's cloud and Connect to Server mounts) don't take RENAME_NOREPLACE: check that nothing
         * is at the target, then a plain rename. Between the check and the rename another program could create the
         * target, which would then be replaced: a gap of microseconds, only on those filesystems. */
        struct stat st;
        if (!fstatat(tofd, to, &st, AT_SYMLINK_NOFOLLOW)) { seterr(err, errlen, "fs.exists"); errno = EEXIST; return -1; }
        if (errno != ENOENT) { int e = errno; seterrno(err, errlen, e); errno = e; return -1; }
        if (!renameat(fromfd, from, tofd, to)) return 0;
    }
    int e = errno;
    if (e == EEXIST) seterr(err, errlen, "fs.exists");
    else seterrno(err, errlen, e);
    errno = e;
    return -1;
}
/* A name's own move, once its paths are allowed. A folder or a link that arrives in ~/.config is looked at before it goes and again once
 * it is there, where nothing can be written in it any more by its path; what isn't let in goes back. 0, or -1 (errno, and err) */
static int enter(int fromfd, const char *from, const char *real_from, int tofd, const char *to, const char *real_to, char *err, size_t errlen) {
    struct stat st;
    int z = !fstatat(fromfd, from, &st, AT_SYMLINK_NOFOLLOW) && (S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) ? zone(real_to) : 0, r;
    if (!z) return put_name(fromfd, from, tofd, to, err, errlen);
    Look k;
    look_start(&k);
    if (filling(real_from)) { seterrno(err, errlen, EBUSY); errno = EBUSY; return -1; }
    if ((r = S_ISDIR(st.st_mode) ? holds_hosts(fromfd, from, LOOK_DEEP, 1, &k) : 0)) { seterr(err, errlen, holds_said(r)); errno = EPERM; return -1; }
    ARRIVING(0);
    if (put_name(fromfd, from, tofd, to, err, errlen)) return -1;
    ARRIVING(1);
    look_start(&k);
    if (!(r = filling(real_to) ? HOLDS_MAYBE : arrived(tofd, to, real_to, z - 1, &k))) return 0;
    char back[NAME_MAX * 2 + PATH_MAX];
    int bad = put_name(tofd, to, fromfd, from, NULL, 0);
    for (int i = 2; bad && i < 100; i++) { pathf(back, sizeof back, "%s %d", from, i); bad = put_name(tofd, to, fromfd, back, NULL, 0); }     /* its name was taken meanwhile */
    if (bad) fprintf(stderr, "fsops: a folder that isn't let into ~/.config couldn't be put back\n");
    seterr(err, errlen, holds_said(r));
    errno = EPERM;
    return -1;
}

#ifdef FSOPS_TEST
void (*fsops_test_dropping)(const char *name);     /* tests/trash_race_test.c: right before something of the Trash is deleted for good */
int fsops_test_noswap;                             /* a disk that can't swap two names */
#define SWAP(ff, f, tf, t) (fsops_test_noswap ? (errno = EINVAL, -1) : renameat2(ff, f, tf, t, RENAME_EXCHANGE))
#else
#define SWAP(ff, f, tf, t) renameat2(ff, f, tf, t, RENAME_EXCHANGE)
#endif

/* ---- deleting a tree (only used by cross-disk move and the trash) ---- */

#ifdef FSOPS_TEST
int (*fsops_test_rmdir)(const char *) = rmdir;     /* tests/fsops_test.c: a folder a provider still lists as full */
#define RMDIR(p) fsops_test_rmdir(p)
#else
#define RMDIR(p) rmdir(p)
#endif

/* The wait a cross-disk move's removal may spend on a folder that reads ENOTEMPTY (GitHub #243): a Cloud account
 * (pCloud) can still list a file it has just deleted, for a moment, so the folder's rmdir fails although everything in
 * it is gone. Only that rmdir is tried again, with a short backoff, never a new walk of the folder: nothing that wasn't
 * moved is ever deleted, and a folder that really has something in it still fails, after the budget. Per thread: only
 * a copy job's own thread sets it (rm_tree_patient); the Trash and the interface's thread never wait. */
#define RM_PATIENCE_MS 4500
static _Thread_local int rm_wait_ms;
static int rm_dir(const char *p) {
    int delay = 100;
    for (;;) {
        if (!RMDIR(p)) return 0;
        if (errno != ENOTEMPTY || rm_wait_ms <= 0) return -1;
        int d = delay < rm_wait_ms ? delay : rm_wait_ms;
        struct timespec ts = { d / 1000, (long)(d % 1000) * 1000000L };
        while (nanosleep(&ts, &ts) && errno == EINTR) {}
        rm_wait_ms -= d;
        delay *= 2;
    }
}
static int rm_cb(const char *p, const struct stat *st, int flag, struct FTW *f) {
    (void)st; (void)f;
    return flag == FTW_DP ? rm_dir(p) : unlink(p);
}
static int rm_tree(const char *p) {
    struct stat st;
    if (lstat(p, &st)) return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(st.st_mode)) return unlink(p);
    return nftw(p, rm_cb, 32, FTW_DEPTH | FTW_PHYS);
}
/* rm_tree for a move's source, on the job's thread: a folder may read ENOTEMPTY for up to RM_PATIENCE_MS in all */
static int rm_tree_patient(const char *p) {
    rm_wait_ms = RM_PATIENCE_MS;
    int r = rm_tree(p);
    int e = errno;
    rm_wait_ms = 0;
    errno = e;
    return r;
}

int fsops_drop(const char *real) {
    char r[PATH_MAX];
    struct stat st;
    /* the folder itself, not one a link leads to (a link on the way, ~/.cache on another disk, is the person's own) */
    if (lstat(real, &st)) return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(st.st_mode) || !realpath(real, r) || !fsops_allowed(r) || !strcmp(r, home) || !strcmp(r, media1) || !strcmp(r, media2) || fsops_protected(r) || fsops_protected_below(r)) { errno = EPERM; return -1; }
    if (pinned && pinned(r)) { errno = EBUSY; return -1; }
    return rm_tree(r);
}

/* ---- copy / move ---- */

static FsJob jobs[FSJOB_MAX];
static pthread_mutex_t room_mu = PTHREAD_MUTEX_INITIALIZER;
static int next_job = 1;
/* Cancel is pressed on the interface's thread and read by the job's threads */
static int cancelled(const FsJob *j) { return __atomic_load_n(&j->cancel, __ATOMIC_RELAXED); }

/* Folders that something writes in by a descriptor (an archive being extracted) or by a path a job was given: none of them is ~/.config's
 * while it does, since what is written there isn't asked again by where it is */
static struct { int used, fd; } filled[16];
static pthread_mutex_t fill_mu = PTHREAD_MUTEX_INITIALIZER;
int fsops_fill_begin(int dirfd) {
    int n = -1;
    pthread_mutex_lock(&fill_mu);
    for (int i = 0; i < 16 && n < 0; i++) if (!filled[i].used && (filled[i].fd = fcntl(dirfd, F_DUPFD_CLOEXEC, 3)) >= 0) filled[n = i].used = 1;
    pthread_mutex_unlock(&fill_mu);
    return n;
}
void fsops_fill_end(int n) {
    pthread_mutex_lock(&fill_mu);
    if (n >= 0 && n < 16 && filled[n].used) { close(filled[n].fd); filled[n].used = 0; }
    pthread_mutex_unlock(&fill_mu);
}
static int filling(const char *real) {
    int r = 0;
    pthread_mutex_lock(&fill_mu);
    for (int i = 0; i < 16 && !r; i++) {
        char l[64], at[PATH_MAX];
        if (!filled[i].used) continue;
        snprintf(l, sizeof l, "/proc/self/fd/%d", filled[i].fd);
        ssize_t k = readlink(l, at, sizeof at - 1);
        if (k <= 0) continue;
        at[k] = 0;
        r = fsprotect_under(at, real);
    }
    pthread_mutex_unlock(&fill_mu);
    pthread_mutex_lock(&room_mu);
    for (int i = 0; i < FSJOB_MAX && !r; i++) r = jobs[i].used && !jobs[i].arrives && !__atomic_load_n(&jobs[i].done, __ATOMIC_ACQUIRE) && fsprotect_under(jobs[i].dst, real);
    pthread_mutex_unlock(&room_mu);
    return r;
}

/* What a job needs to know of the disk it writes to (2026-12-24), asked once, on the job's thread. */
#ifdef FSOPS_TEST
int fsops_test_holes = -1, fsops_test_fat32 = -1, fsops_test_slow = -1, fsops_test_cloud = -1;   /* tests/fsops_test.c: -1 = what the disk says */
int64_t fsops_test_free = -1;
void (*fsops_test_begin)(void);                /* right before the first thing is written */
int (*fsops_test_syncfs)(int) = syncfs;        /* a move's flush: a disk that fails there, a cancel meanwhile */
#define SYNCFS(fd) fsops_test_syncfs(fd)
#else
#define SYNCFS(fd) syncfs(fd)
#endif

/* File systems where a part of a file nobody wrote takes no room and reads as zeros. On the others (FAT32, exFAT…) going
 * past the end makes the kernel write the zeros itself, in one call that no cancel stops: there they are written here. */
static int keeps_holes(long type) {
    switch ((unsigned long)type) {
    case 0xEF53UL: case 0x58465342UL: case 0x9123683EUL: case 0x01021994UL:    /* ext2/3/4, XFS, btrfs, tmpfs */
    case 0xF2F52010UL: case 0xCA451A4EUL: case 0x2FC12FC1UL: return 1;         /* F2FS, bcachefs, ZFS */
    default: return 0;
    }
}

/* A disk that is plugged in (USB, a card, a drive that says it is removable), also under an encrypted or a loop device.
 * From sysfs, never from the disk. */
static int pluggable(dev_t dev, int depth) {
    char link[96], dir[PATH_MAX], f[PATH_MAX + 300], line[PATH_MAX];
    snprintf(link, sizeof link, "/sys/dev/block/%u:%u", major(dev), minor(dev));
    if (depth > 4 || !realpath(link, dir)) return 0;
    if (strstr(dir, "/usb") || strstr(dir, "/mmc_host/")) return 1;
    static const char *const at[] = { "removable", "../removable" };
    for (int i = 0; i < 2; i++) {
        snprintf(f, sizeof f, "%s/%s", dir, at[i]);
        FILE *r = fopen(f, "re");
        int c = r ? fgetc(r) : 0;
        if (r) fclose(r);
        if (c == '1') return 1;
    }
    snprintf(f, sizeof f, "%s/loop/backing_file", dir);
    FILE *r = fopen(f, "re");
    struct stat st;
    int found = 0;
    if (r) {
        if (fgets(line, sizeof line, r)) { line[strcspn(line, "\n")] = 0; found = !stat(line, &st) && pluggable(st.st_dev, depth + 1); }
        fclose(r);
        return found;
    }
    snprintf(f, sizeof f, "%s/slaves", dir);
    DIR *d = opendir(f);
    struct dirent *e;
    while (d && !found && (e = readdir(d))) {
        unsigned ma, mi;
        if (e->d_name[0] == '.') continue;
        snprintf(f, sizeof f, "%s/slaves/%s/dev", dir, e->d_name);
        if (!(r = fopen(f, "re"))) continue;
        if (fscanf(r, "%u:%u", &ma, &mi) == 2) found = pluggable(makedev(ma, mi), depth + 1);
        fclose(r);
    }
    if (d) closedir(d);
    return found;
}

/* the folder whose disk a job fills. What goes to a Cloud account or a server rclone mounted is written first, whole, to
 * rclone's cache in the home folder, and stays there until it is uploaded (docs/CLOUD.md 7.2): that disk, never the mount */
static void fills(const FsJob *j, char *dir, size_t n) {
    static const char *const cache[] = { "/.cache/lordos/cloud", "/.cache", "" };
    struct stat st;
    for (size_t i = 0; j->cloud && i < 3; i++) {
        pathf(dir, n, "%s%s", home, cache[i]);
        if (!stat(dir, &st)) return;
    }
    pathf(dir, n, "%s", j->dst);
    char *cut = strrchr(dir, '/');
    if (cut) cut[cut == dir] = 0;
}

static void look_at_dest(FsJob *j) {
    char dir[PATH_MAX];
    struct statfs sf;
    struct stat st, h;
    j->cloud = j->dst_remote && fsops_cloud_path(j->dst);
#ifdef FSOPS_TEST
    if (fsops_test_cloud >= 0) j->cloud = fsops_test_cloud;
#endif
    fills(j, dir, sizeof dir);
    if (j->cloud) { j->room = !stat(dir, &st); if (j->room) j->dev = st.st_dev; }
    if (!j->cloud && !j->dst_remote && !statfs(dir, &sf) && !stat(dir, &st)) {
        j->dev = st.st_dev;
        j->holes = keeps_holes(sf.f_type);
        j->fat32 = sf.f_type == 0x4D44;
        j->fuse = sf.f_type == 0x65735546;
        /* no room is told where a copy may take less than its size: file systems that compress, and a reflink */
        int fuzzy = sf.f_type == 0x9123683E || (unsigned long)sf.f_type == 0xCA451A4EUL || sf.f_type == 0x2FC12FC1;
        if (!lstat(j->src, &h) && h.st_dev == st.st_dev && sf.f_type == 0x58465342) fuzzy = 1;
        j->room = !fuzzy && sf.f_blocks > 0;
        j->slow = (stat(home, &h) || h.st_dev != st.st_dev) && pluggable(st.st_dev, 0);
    }
#ifdef FSOPS_TEST
    if (fsops_test_holes >= 0) j->holes = fsops_test_holes;
    if (fsops_test_fat32 >= 0) j->fat32 = fsops_test_fat32;
    if (fsops_test_slow >= 0) j->slow = fsops_test_slow;
    if (fsops_test_free >= 0) j->room = 1;
#endif
}

/* the bytes of an open file that aren't in a hole */
static uint64_t data_bytes(int fd, off_t size) {
    uint64_t sum = 0;
    for (off_t at = 0; at < size;) {
        off_t d = lseek(fd, at, SEEK_DATA);
        if (d < 0) return errno == ENXIO ? sum : sum + (uint64_t)(size - at);
        off_t h = lseek(fd, d, SEEK_HOLE);
        if (h <= d || h > size) h = size;
        if (d < size) sum += (uint64_t)(h - d);
        at = h;
    }
    return sum;
}
/* fewer blocks than bytes: it may have holes (or be compressed: data_bytes tells). A Cloud account's or a share's file
 * is copied whole, as before */
static int may_be_sparse(const FsJob *j, const struct stat *st) { return !j->src_remote && st->st_size > 0 && (uint64_t)st->st_blocks * 512 < (uint64_t)st->st_size; }

static uint64_t file_data(const char *p, const struct stat *st) {
    int fd = open(p, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return (uint64_t)st->st_size;
    uint64_t n = data_bytes(fd, st->st_size);
    close(fd);
    return n;
}
/* What will be written of a file: total, and what the room is checked against. */
static uint64_t to_write(const char *p, const struct stat *st, const FsJob *j) { return j->holes && may_be_sparse(j, st) ? file_data(p, st) : (uint64_t)st->st_size; }

#define SAFE_WASTE (1ull << 30)
#define FAT32_MAX 0xFFFFFFFFull                /* FAT32's largest file: 4 GiB - 1 byte */
static void walk_total(const char *p, FsJob *j, int depth) {
    struct stat st;
    if (depth > 64 || cancelled(j) || j->error[0] || lstat(p, &st)) return;
    if (S_ISREG(st.st_mode)) {
        if (fsops_secret(p)) return;                 /* not copied (copy_tree) */
        if (j->fat32 && (uint64_t)st.st_size > FAT32_MAX) {
            const char *b = strrchr(p, '/');
            lerr_set(j->error, sizeof j->error, "fs.fat32TooLarge", "name", b ? b + 1 : p, "size", lerr_int((long long)st.st_size), NULL);
            return;
        }
        /* a safe of today's kind is as big as what it can hold, not as what it holds: all of it would go up, through the
         * cache on this disk (2026-12-24: 100 GB for 7). Not until safes grow with what is in them (docs/ENCRYPTED-DISKS.md) */
        size_t l = strlen(p);
        if (j->cloud && l > 5 && !strcasecmp(p + l - 5, ".safe") && may_be_sparse(j, &st)) {
            uint64_t data = file_data(p, &st);
            if (data < (uint64_t)st.st_size / 2 && (uint64_t)st.st_size - data > SAFE_WASTE) {
                const char *b = strrchr(p, '/');
                lerr_set(j->error, sizeof j->error, "fs.safeTooEmptyForCloud", "name", b ? b + 1 : p, "size", lerr_int((long long)st.st_size), "data", lerr_int((long long)data), NULL);
                return;
            }
        }
        j->total += to_write(p, &st, j);
        return;
    }
    if (!S_ISDIR(st.st_mode)) return;
    DIR *d = opendir(p);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char c[PATH_MAX];
        if ((size_t)snprintf(c, sizeof c, "%s/%s", p, e->d_name) < sizeof c) walk_total(c, j, depth + 1);
    }
    if (d) closedir(d);
}

/* Whether what is to be written fits, less what the other copies to the same disk still have to write. 0, or -1 with the
 * job's error set: nothing was written yet. Disk full in the middle can still happen (another program writes too). */
#define CLOUD_KEEP (10ull << 30)
#define CLOUD_SMALL (256ull << 20)
static int room_for(FsJob *j) {
    char dir[PATH_MAX];
    struct statvfs vs;
    if (!j->room || !j->total) return 0;
    fills(j, dir, sizeof dir);
    if (statvfs(dir, &vs)) return 0;
    uint64_t left = (uint64_t)vs.f_bavail * vs.f_frsize, taken = 0, keep = 0;
    /* the computer's own disk is never filled on the way to the cloud: 10 GB of it, or a tenth, stay free.
     * A small copy only has to fit: with little room left Files still saves a document there */
    if (j->cloud && j->total > CLOUD_SMALL) { keep = (uint64_t)vs.f_blocks * vs.f_frsize / 10; if (keep > CLOUD_KEEP) keep = CLOUD_KEEP; }
#ifdef FSOPS_TEST
    if (fsops_test_free >= 0) left = (uint64_t)fsops_test_free;
#endif
    left += (uint64_t)fsops_more(dir);                         /* a safe that grows has little free inside, and gets longer as it is needed */
    pthread_mutex_lock(&room_mu);
    for (int i = 0; i < FSJOB_MAX; i++) {
        const FsJob *o = &jobs[i];
        if (o == j || !o->used || !o->counted || o->dev != j->dev || __atomic_load_n(&o->done, __ATOMIC_ACQUIRE)) continue;
        uint64_t b = o->bytes;
        if (b < o->total) taken += o->total - b;
    }
    left = left > taken ? left - taken : 0;
    int ok = j->total <= left && left - j->total >= keep;
    j->counted = ok;
    pthread_mutex_unlock(&room_mu);
    if (!ok && broken && broken(dir)) { seterr(j->error, sizeof j->error, "fs.safeDiskErrors"); return -1; }
    if (!ok && j->cloud) lerr_set(j->error, sizeof j->error, "fs.noRoomForCloud", "need", lerr_int((long long)j->total), "free", lerr_int((long long)left), "keep", lerr_int((long long)keep), NULL);
    else if (!ok) lerr_set(j->error, sizeof j->error, "fs.noRoom", "need", lerr_int((long long)j->total), "free", lerr_int((long long)left), NULL);
    return ok ? 0 : -1;
}

/* How a file's bytes are moved, fastest first (2026-12-20): a reflink (FICLONE: btrfs, XFS, bcachefs; nothing is
 * copied, the blocks are shared until one side changes), then copy_file_range (the kernel copies without a trip
 * through our buffer; on one file system it may do it on the server or the device: NFS, CIFS), then read/write. Any
 * failure of a faster way falls to the next one from the descriptors' current offsets, so a mid-file EXDEV,
 * EOPNOTSUPP or EINVAL loses nothing; a real error (ENOSPC, EIO) comes back from read/write. No fsync, as before. */
#ifndef FICLONE
#define FICLONE _IOW(0x94, 9, int)
#endif
#define CFR_CHUNK (8u << 20)                 /* per copy_file_range call: progress and cancel stay responsive */
static int sys_clone(int out, int in) { return ioctl(out, FICLONE, in); }
static ssize_t sys_cfr(int in, int out, size_t n) { return copy_file_range(in, NULL, out, NULL, n, 0); }
#ifdef FSOPS_TEST
int (*fsops_test_clone)(int, int) = sys_clone;            /* tests/fsops_test.c: each way's failure, and a cancel */
ssize_t (*fsops_test_cfr)(int, int, size_t) = sys_cfr;
ssize_t (*fsops_test_write)(int, const void *, size_t) = write;                   /* a disk that fills up in the middle */
int fsops_test_ways[3];                                   /* files done by clone, by copy_file_range, by read/write */
#define CLONE(o, i) fsops_test_clone(o, i)
#define CFR(i, o, n) fsops_test_cfr(i, o, n)
#define WRITE(o, b, n) fsops_test_write(o, b, n)
#define WAY(k) __atomic_fetch_add(&fsops_test_ways[k], 1, __ATOMIC_RELAXED)
#else
#define CLONE(o, i) sys_clone(o, i)
#define CFR(i, o, n) sys_cfr(i, o, n)
#define WRITE(o, b, n) write(o, b, n)
#define WAY(k) ((void)(k))
#endif
static void add_bytes(FsJob *j, uint64_t n) { __atomic_fetch_add(&j->bytes, n, __ATOMIC_RELAXED); }

/* the pool's first error, for the threads of the job that set it (the walk and the workers): a large file the walk is
 * copying stops as soon as a small one has failed, as it does for a cancel */
static _Thread_local const int *pool_stop;
static int halted(const FsJob *j) { return cancelled(j) || (pool_stop && __atomic_load_n(pool_stop, __ATOMIC_ACQUIRE)); }

/* A disk that is plugged in may take 6 MB/s, and memory takes gigabytes of a copy at once: the bar jumped ahead, then
 * stood still for minutes, and a cancel waited as long, since the kernel doesn't let go of a file while it is writing it
 * out. So on such a disk (j->slow) a copy is never more than about SLOW_AHEAD ahead of it: the kernel is told to start
 * writing each SLOW_STEP, and the one written SLOW_AHEAD before is waited for. What a file ends with, and small files,
 * are counted together (j->loose) and written out with syncfs each SLOW_AHEAD. The computer's own disks are left alone. */
#define SLOW_AHEAD (8 << 20)
#define SLOW_STEP (2 << 20)
typedef struct {
    int in, out, cfr, moved, any;             /* cfr: copy_file_range is still worth asking; moved, any: bytes by each way */
    FsJob *j;
    char *buf;
    off_t started, waited;                    /* slow: writing out was asked for up to started, and is over up to waited */
} Flow;

static int keep_pace(Flow *f) {
    if (!f->j->slow) return 0;
    off_t at = lseek(f->out, 0, SEEK_CUR);
    if (at - f->started < SLOW_STEP) return 0;
    if (sync_file_range(f->out, f->started, at - f->started, SYNC_FILE_RANGE_WRITE) && (errno == EIO || errno == ENOSPC)) return -1;
    f->started = at;
    while (at - f->waited > SLOW_AHEAD && !halted(f->j)) {
        off_t n = at - SLOW_AHEAD - f->waited;
        if (n > SLOW_STEP) n = SLOW_STEP;
        if (sync_file_range(f->out, f->waited, n, SYNC_FILE_RANGE_WAIT_BEFORE | SYNC_FILE_RANGE_WRITE | SYNC_FILE_RANGE_WAIT_AFTER) &&
            (errno == EIO || errno == ENOSPC)) return -1;
        f->waited += n;
    }
    return 0;
}
static int end_pace(Flow *f) {
    FsJob *j = f->j;
    if (!j->slow) return 0;
    off_t left = lseek(f->out, 0, SEEK_CUR) - f->waited;
    if (left <= 0) return 0;
    if (__atomic_add_fetch(&j->loose, (uint64_t)left, __ATOMIC_RELAXED) < SLOW_AHEAD) return 0;
    __atomic_store_n(&j->loose, 0, __ATOMIC_RELAXED);
    return syncfs(f->out) && (errno == EIO || errno == ENOSPC) ? -1 : 0;
}

static int write_all(Flow *f, const char *b, size_t n) {
    for (size_t o = 0; o < n;) {
        ssize_t w = WRITE(f->out, b + o, n - o);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) { if (!w) errno = EIO; return -1; }
        o += (size_t)w;
    }
    add_bytes(f->j, n);
    return keep_pace(f);
}

/* up to max bytes from in to out, both from their offsets: how many (fewer: in ended, or the job was stopped), or -1 */
static int64_t pump(Flow *f, uint64_t max) {
    uint64_t did = 0;
    size_t chunk = f->j->slow ? 1u << 20 : CFR_CHUNK;
    while (f->cfr && did < max && !halted(f->j)) {
        ssize_t r = CFR(f->in, f->out, max - did < chunk ? (size_t)(max - did) : chunk);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) { if (r < 0) f->cfr = 0; break; }      /* 0: its end, or a file system that can't tell; < 0: the next way */
        add_bytes(f->j, (uint64_t)r);
        did += (uint64_t)r;
        f->moved = 1;
        if (keep_pace(f)) return -1;
    }
    while (did < max && !halted(f->j)) {
        if (!f->buf && !(f->buf = malloc(1 << 20))) return -1;
        ssize_t r = read(f->in, f->buf, max - did < (1 << 20) ? (size_t)(max - did) : 1 << 20);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) return -1;
        if (r == 0) break;
        if (write_all(f, f->buf, (size_t)r)) return -1;
        did += (uint64_t)r;
        f->any = 1;
    }
    return (int64_t)did;
}

/* A file with holes: only its data is copied, and the holes stay holes where the disk keeps them (else zeros are written).
 * Leaves both offsets at the end of what it did, for the caller to go on to the file's end. 0, or -1 */
static int copy_sparse(Flow *f, off_t size) {
    static const char zero[1 << 18];
    off_t at = 0;
    int told = 1;                              /* the file system says where the holes are */
    while (at < size && !halted(f->j)) {
        off_t d = told ? lseek(f->in, at, SEEK_DATA) : at;
        if (d < 0 && errno == ENXIO) {         /* nothing but a hole up to its end, wherever that is now */
            struct stat now;
            if (fstat(f->in, &now)) return -1;
            if (now.st_size < size) size = now.st_size > at ? now.st_size : at;
            d = size;
        } else if (d < 0) { told = 0; d = at; }
        if (d > size) d = size;
        while (!f->j->holes && at < d && !halted(f->j)) {
            size_t n = d - at < (off_t)sizeof zero ? (size_t)(d - at) : sizeof zero;
            if (write_all(f, zero, n)) return -1;
            at += (off_t)n;
        }
        if (halted(f->j)) return 0;
        at = d;
        if (at >= size) break;
        off_t h = told ? lseek(f->in, at, SEEK_HOLE) : size;
        if (h <= at || h > size) h = size;
        if (lseek(f->in, at, SEEK_SET) < 0 || (f->j->holes && lseek(f->out, at, SEEK_SET) < 0)) return -1;
        int64_t n = pump(f, (uint64_t)(h - at));
        if (n < 0) return -1;
        at += (off_t)n;
        if (at < h) { size = at; break; }      /* it got shorter meanwhile, or the job was stopped */
    }
    if (halted(f->j)) return 0;
    if (f->j->holes && (ftruncate(f->out, size) || lseek(f->out, size, SEEK_SET) < 0)) return -1;
    return lseek(f->in, size, SEEK_SET) < 0 ? -1 : 0;
}

/* the bytes of in into out (both at offset 0): 0, or -1 with errno */
static int copy_data(int in, int out, const struct stat *st, FsJob *j) {
    int sparse = may_be_sparse(j, st);
    if (st->st_size > 0 && !CLONE(out, in)) {
        add_bytes(j, sparse && j->holes ? data_bytes(in, st->st_size) : (uint64_t)st->st_size);
        WAY(0);
        return 0;
    }
    /* an empty size may still read something (a file a provider fills) */
    Flow f = { .in = in, .out = out, .cfr = st->st_size > 0, .j = j };
    int ok = (!sparse || !copy_sparse(&f, st->st_size)) && (halted(j) || pump(&f, UINT64_MAX) >= 0) && (halted(j) || !end_pace(&f));
    int e = errno;
    free(f.buf);
    errno = e;
    if (halted(j)) { errno = ECANCELED; return -1; }
    if (ok) WAY(f.moved && !f.any ? 1 : 2);
    return ok ? 0 : -1;
}

static int job_cancelled(const void *j) { return cancelled(j); }
static int copy_file(const char *s, const char *d, const struct stat *st, FsJob *j) {
    int in = open(s, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (in < 0) return -1;
    if (make_room && st->st_size > 0) make_room(d, (uint64_t)st->st_size, job_cancelled, j);
    int out = open(d, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, st->st_mode & 07777);
    if (out < 0) { int e = errno; close(in); errno = e; return -1; }
    __atomic_store_n(&j->made, 1, __ATOMIC_RELAXED);
    int ok = !copy_data(in, out, st, j);
    int e = ok ? 0 : errno;
    if (ok) {
        fchmod(out, st->st_mode & 07777);
        fsops_copy_marks(in, out);             /* a file from a Machines guest stays marked as one (6.21) */
        struct timespec ts[2] = { st->st_atim, st->st_mtim };
        futimens(out, ts);
    }
    if (close(out) && ok) { ok = 0; e = errno; }
    close(in);
    if (!ok) { unlink(d); errno = e ? e : ECANCELED; }
    return ok ? 0 : -1;
}

/* Small files are copied by a few threads at once inside one job (2026-12-20): with thousands of them the time goes
 * to opening, creating and closing, one after another, which several threads overlap. The walk (the job's own thread)
 * makes the folders, the links and the large files itself, in order, and hands each small file to a bounded queue;
 * it waits when the queue is full. The first error (or a cancel) stops everything: the walk stops handing out, the
 * workers drop what is queued, and the job waits for all of them before it removes the half-done copy (or, for a
 * move, before it deletes anything). A folder's mode and dates are set after every file in the whole copy is in:
 * a read-only folder still takes its files, and a late file never bumps its date. A Cloud account or a network share
 * stays one file at a time (its provider's server, and #243). */
#define POOL_THREADS 4
#define POOL_QUEUE 256
#define POOL_SMALL (1u << 20)                /* larger files: copied by the walk, one stream for a spinning disk */
typedef struct { char *s, *d; struct stat st; } PoolItem;
typedef struct DirFix { struct DirFix *next; mode_t mode; struct timespec ts[2]; char path[]; } DirFix;
typedef struct {
    FsJob *j;
    pthread_mutex_t mu;
    pthread_cond_t can_take, can_put;
    PoolItem q[POOL_QUEUE];
    int head, count, closing, err, nthreads;
    pthread_t th[POOL_THREADS];
    DirFix *dirs;                            /* folders to finish (parents first; a child's dates never touch its parent's) */
} Pool;

static int pool_failed(Pool *p) { return __atomic_load_n(&p->err, __ATOMIC_ACQUIRE) != 0; }
static void pool_fail(Pool *p, int e) {
    int z = 0;
    __atomic_compare_exchange_n(&p->err, &z, e ? e : EIO, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

static void *pool_main(void *arg) {
    Pool *p = arg;
    pool_stop = &p->err;
    for (;;) {
        pthread_mutex_lock(&p->mu);
        while (!p->count && !p->closing) pthread_cond_wait(&p->can_take, &p->mu);
        if (!p->count) { pthread_mutex_unlock(&p->mu); return NULL; }
        PoolItem it = p->q[p->head];
        p->head = (p->head + 1) % POOL_QUEUE;
        p->count--;
        pthread_cond_signal(&p->can_put);
        pthread_mutex_unlock(&p->mu);
        if (!pool_failed(p)) {
            if (cancelled(p->j)) pool_fail(p, ECANCELED);
            else if (copy_file(it.s, it.d, &it.st, p->j)) pool_fail(p, errno);
        }
        free(it.s);
        free(it.d);
    }
}

static void pool_init(Pool *p, FsJob *j, int threads) {
    memset(p, 0, sizeof *p);
    p->j = j;
    pthread_mutex_init(&p->mu, NULL);
    pthread_cond_init(&p->can_take, NULL);
    pthread_cond_init(&p->can_put, NULL);
    p->nthreads = -threads;                  /* < 0: not started yet (started at the first small file) */
}

/* hands a small file to the pool: 0, 1 = no pool (the caller copies it), -1 = out of memory */
static int pool_put(Pool *p, const char *s, const char *d, const struct stat *st) {
    if (p->nthreads < 0) {
        int want = -p->nthreads;
        p->nthreads = 0;
        if (want > 1) {
            pthread_attr_t a;
            pthread_attr_init(&a);
            pthread_attr_setstacksize(&a, 256 << 10);   /* a worker holds one file's paths and stat on its stack */
            while (p->nthreads < want && !pthread_create(&p->th[p->nthreads], &a, pool_main, p)) p->nthreads++;
            pthread_attr_destroy(&a);
        }
    }
    if (!p->nthreads) return 1;
    char *cs = strdup(s), *cd = strdup(d);
    if (!cs || !cd) { free(cs); free(cd); errno = ENOMEM; return -1; }
    pthread_mutex_lock(&p->mu);
    while (p->count == POOL_QUEUE) pthread_cond_wait(&p->can_put, &p->mu);
    PoolItem *it = &p->q[(p->head + p->count) % POOL_QUEUE];
    it->s = cs; it->d = cd; it->st = *st;
    p->count++;
    pthread_cond_signal(&p->can_take);
    pthread_mutex_unlock(&p->mu);
    return 0;
}

/* waits for every queued file and every worker; then finishes the folders if all went well. 0, or the first errno */
static int pool_finish(Pool *p, int walk_err) {
    if (walk_err) pool_fail(p, walk_err);
    pthread_mutex_lock(&p->mu);
    p->closing = 1;
    pthread_cond_broadcast(&p->can_take);
    pthread_mutex_unlock(&p->mu);
    for (int i = 0; i < p->nthreads; i++) pthread_join(p->th[i], NULL);
    int e = __atomic_load_n(&p->err, __ATOMIC_ACQUIRE);
    for (DirFix *f = p->dirs, *n; f; f = n) {
        n = f->next;
        if (!e) {
            chmod(f->path, f->mode & 07777);
            utimensat(AT_FDCWD, f->path, f->ts, AT_SYMLINK_NOFOLLOW);
        }
        free(f);
    }
    p->dirs = NULL;
    pthread_cond_destroy(&p->can_take);
    pthread_cond_destroy(&p->can_put);
    pthread_mutex_destroy(&p->mu);
    return e;
}

static int copy_tree(const char *s, const char *d, FsJob *j, Pool *p, int depth) {
    struct stat st;
    if (depth > 64) { errno = ELOOP; return -1; }
    if (cancelled(j)) { errno = ECANCELED; return -1; }
    if (pool_failed(p)) { errno = __atomic_load_n(&p->err, __ATOMIC_ACQUIRE); return -1; }
    if (lstat(s, &st)) return -1;
    if (S_ISLNK(st.st_mode)) {
        char t[PATH_MAX];
        ssize_t n = readlink(s, t, sizeof t - 1);
        if (n < 0) return -1;
        t[n] = 0;
        __atomic_fetch_add(&j->files, 1, __ATOMIC_RELAXED);
        if (j->arrives && fsops_protected(d)) { j->held = HOLDS_HOSTS; errno = EPERM; return -1; }
        if (symlink(t, d)) return -1;
        __atomic_store_n(&j->made, 1, __ATOMIC_RELAXED);
        return 0;
    }
    if (fsops_secret(s)) { __atomic_fetch_add(&j->left_out, 1, __ATOMIC_RELAXED); return 0; }     /* the rest is copied, and it is said at the end */
    if (j->arrives && fsops_protected(d)) { j->held = HOLDS_HOSTS; errno = EPERM; return -1; }
    if (S_ISREG(st.st_mode)) {
        __atomic_fetch_add(&j->files, 1, __ATOMIC_RELAXED);
        if (depth > 0 && (uint64_t)st.st_size <= POOL_SMALL) {
            int r = pool_put(p, s, d, &st);
            if (r <= 0) return r;
        }
        return copy_file(s, d, &st, j);
    }
    if (!S_ISDIR(st.st_mode)) return 0;                 /* fifos, devices: skipped */
    if (mkdir(d, 0700)) return -1;
    __atomic_store_n(&j->made, 1, __ATOMIC_RELAXED);
    size_t dl = strlen(d);
    DirFix *fix = malloc(sizeof *fix + dl + 1);
    if (!fix) { errno = ENOMEM; return -1; }
    fix->mode = st.st_mode;
    fix->ts[0] = st.st_atim;
    fix->ts[1] = st.st_mtim;
    memcpy(fix->path, d, dl + 1);
    DIR *dir = opendir(s);
    if (!dir) { int e = errno; free(fix); errno = e; return -1; }
    struct dirent *e;
    int r = 0;
    while (!r && (e = readdir(dir))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char cs[PATH_MAX], cd[PATH_MAX];
        if ((size_t)snprintf(cs, sizeof cs, "%s/%s", s, e->d_name) >= sizeof cs ||
            (size_t)snprintf(cd, sizeof cd, "%s/%s", d, e->d_name) >= sizeof cd) { errno = ENAMETOOLONG; r = -1; break; }
        r = copy_tree(cs, cd, j, p, depth + 1);
    }
    int keep = errno;
    closedir(dir);
    fix->next = p->dirs;
    p->dirs = fix;
    errno = keep;
    return r;
}

/* ---- a move's flush ----
 * A move to another disk deletes the original, so first everything it copied must be on that disk and not only in memory: a
 * stick pulled out, or a power cut, would lose both. The files' data goes out in steps, so that a cancel is heard between
 * them; then syncfs writes the names, folders and dates, and says what went wrong on that file system since fd was opened
 * (before the copy: nothing that failed meanwhile is missed); and fsync of the folder empties the drive's own cache (FAT's
 * syncfs doesn't). Not to a network share or a Cloud account: their server may not answer for hours, and what they mean by
 * it is their own (docs/FILES.md). */
static int flush_tree(int at, const char *name, FsJob *j, int depth) {
    struct stat st;
    if (halted(j)) { errno = ECANCELED; return -1; }
    if (depth > 64) return 0;                  /* deeper than copy_tree goes */
    int fd = openat(at, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return errno == ELOOP || errno == EACCES ? 0 : -1;      /* a link; a mode with no reading: syncfs has them */
    int r = fstat(fd, &st);
    if (!r && S_ISREG(st.st_mode)) {
        int whole = st.st_size > POOL_SMALL;   /* a small one is only started: syncfs waits for them all */
        for (off_t o = 0; !r && o < st.st_size; o += SLOW_AHEAD) {
            if (halted(j)) { errno = ECANCELED; r = -1; break; }
            if (sync_file_range(fd, o, SLOW_AHEAD, whole ? SYNC_FILE_RANGE_WAIT_BEFORE | SYNC_FILE_RANGE_WRITE | SYNC_FILE_RANGE_WAIT_AFTER : SYNC_FILE_RANGE_WRITE) &&
                (errno == EIO || errno == ENOSPC || errno == EDQUOT)) r = -1;
        }
        if (!r && j->fuse && fsync(fd)) r = -1;        /* a FUSE file system on a disk (NTFS-3G) has no syncfs of its own */
    } else if (!r && S_ISDIR(st.st_mode)) {
        DIR *d = fdopendir(fd);
        if (!d) r = -1;
        else {
            struct dirent *e;
            while (!r && (e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) r = flush_tree(fd, e->d_name, j, depth + 1);
            int keep = errno;
            closedir(d);
            errno = keep;
            return r;
        }
    }
    int keep = errno;
    close(fd);
    errno = keep;
    return r;
}
/* fd: the folder the copy is in. 0, or the errno (ECANCELED: stopped) */
static int flush_move(int fd, FsJob *j) {
    const char *b = strrchr(j->dst, '/');
    __atomic_store_n(&j->flushing, 1, __ATOMIC_RELEASE);
    int e = 0;
    if (flush_tree(fd, b ? b + 1 : j->dst, j, 0)) e = errno ? errno : EIO;
    if (!e && SYNCFS(fd)) e = errno ? errno : EIO;
    if (!e && fsync(fd) && errno != EINVAL && errno != ENOSYS && errno != EOPNOTSUPP) e = errno;      /* (a folder some file systems can't fsync) */
    if (!e && cancelled(j)) e = ECANCELED;
    __atomic_store_n(&j->flushing, 0, __ATOMIC_RELEASE);
    return e;
}

static void *job_main(void *arg) {
    FsJob *j = arg;
    if (j->check) {
        /* fsjob_start's two lstat calls, here for a Cloud account or a network share: a name that isn't there is a
         * question to its server (rclone asks the provider), which the interface's thread never waits for (2026-11-23).
         * The same refusals, as the job's error; nothing was written, so nothing is removed */
        struct stat st;
        const char *code = NULL;
        int e = 0;
        if (lstat(j->src, &st)) e = errno;
        else if (!lstat(j->dst, &st)) code = "fs.exists";
        if (e || code) {
            if (code) seterr(j->error, sizeof j->error, code); else seterrno(j->error, sizeof j->error, e);
            j->failed = 1;
            __atomic_store_n(&j->done, 1, __ATOMIC_RELEASE);
            return NULL;
        }
    }
    struct stat what;
    const int z = lstat(j->src, &what) || !(S_ISDIR(what.st_mode) || S_ISLNK(what.st_mode)) ? 0 : zone(j->dst);
    if (z) __atomic_store_n(&j->arrives, 1, __ATOMIC_RELEASE);
    if (j->try_rename) {
        if (z ? !enter(AT_FDCWD, j->src, j->src, AT_FDCWD, j->dst, j->dst, j->error, sizeof j->error) : !rename(j->src, j->dst)) { __atomic_store_n(&j->done, 1, __ATOMIC_RELEASE); return NULL; }   /* same disk */
        if (errno != EXDEV) {
            if (!z) seterrno(j->error, sizeof j->error, errno);
            j->failed = 1;
            __atomic_store_n(&j->done, 1, __ATOMIC_RELEASE);
            return NULL;
        }
        j->error[0] = 0;
    }
    if (z && !j->src_remote && S_ISDIR(what.st_mode)) {     /* a copy: refused before anything is written, and again as each thing is */
        Look k;
        look_start(&k);
        const int h = holds_hosts(AT_FDCWD, j->src, LOOK_DEEP, 1, &k);
        if (h) {
            seterr(j->error, sizeof j->error, holds_said(h));
            j->failed = 1;
            __atomic_store_n(&j->done, 1, __ATOMIC_RELEASE);
            return NULL;
        }
    }
    look_at_dest(j);
    walk_total(j->src, j, 0);
    /* told before anything is written: a file FAT32 can't hold, or not enough room (a cancel meanwhile is a cancel) */
    if (!cancelled(j) && (j->error[0] || room_for(j))) {
        j->failed = 1;
        __atomic_store_n(&j->done, 1, __ATOMIC_RELEASE);
        return NULL;
    }
    j->error[0] = 0;
#ifdef FSOPS_TEST
    if (fsops_test_begin) fsops_test_begin();
#endif
    Pool pool;
    pool_init(&pool, j, j->check ? 1 : POOL_THREADS);   /* a Cloud account or a network share: one file at a time */
    pool_stop = &pool.err;
    int into = -1, blind = 0;
    if (j->move && !j->dst_remote) {
        char dir[PATH_MAX];
        pathf(dir, sizeof dir, "%s", j->dst);
        char *cut = strrchr(dir, '/');
        if (cut) cut[cut == dir] = 0;
        into = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (into < 0) blind = errno ? errno : EIO;       /* the flush couldn't be asked for: nothing is moved */
    }
    int r = blind ? (errno = blind, -1) : fsops_secret(j->src) ? (errno = EPERM, -1) : copy_tree(j->src, j->dst, j, &pool, 0);
    pool_stop = NULL;
    int e = pool_finish(&pool, r ? (errno ? errno : EIO) : 0);   /* every worker joined before anything is removed */
    int unflushed = 0;
    if (!e && z) {
        Look k;
        look_start(&k);
        if ((j->held = arrived(AT_FDCWD, j->dst, j->dst, z - 1, &k))) e = EPERM;
    }
    if (!e && into >= 0 && !__atomic_load_n(&j->left_out, __ATOMIC_RELAXED)) unflushed = e = flush_move(into, j);
    if (into >= 0) close(into);
    if (e) {
        struct stat st;
        if (unflushed && e != ECANCELED) lerr_set(j->error, sizeof j->error, "fs.moveNotWritten", "errno", lerr_errno(e), NULL);
        else if (j->held) seterr(j->error, sizeof j->error, holds_said(j->held));
        else seterrno(j->error, sizeof j->error, e);
        /* no half-done copies; what this job didn't make (a name taken after it was asked for) isn't touched */
        if (j->made && rm_tree(j->dst) && !lstat(j->dst, &st)) {
            char why[sizeof j->error];
            pathf(why, sizeof why, "%s", j->error);
            lerr_set(j->error, sizeof j->error, "fs.halfCopyLeft", "reason", why, NULL);
        }
        j->failed = 1;
    } else if (__atomic_load_n(&j->left_out, __ATOMIC_RELAXED)) {
        /* everything else is there, and stays. A protected secret (fsops_secret: the X cookie, the vault, Hands' state, the
         * IME's learned words) was left out; a move removes nothing, since the secret is among what it would remove */
        seterr(j->error, sizeof j->error, "fs.protectedLeftOut");
        j->failed = 1;
    } else if (j->move && rm_tree_patient(j->src)) {
        lerr_set(j->error, sizeof j->error, "fs.moveRemoveFailed", "errno", lerr_errno(errno), NULL);
        j->failed = 1;
    }
    __atomic_store_n(&j->done, 1, __ATOMIC_RELEASE);
    return NULL;
}

int fsjob_start(const char *src, const char *dst, int move, char *err, size_t errlen) {
    struct stat st;
    if (held(src, err, errlen) || (move && stays(src, err, errlen))) return -1;         /* a copy too: of a disk in use it may be broken */
    if ((move && fsops_protected_below(src)) || fsops_protected_below(dst) || (move && fsops_vault(src)) || fsops_vault(dst)) { seterr(err, errlen, holds_code(move ? src : NULL, dst)); return -1; }
    /* a Cloud account or a network share (from the mount table, without touching the paths): the lstat calls go to
     * the job's thread (job_main), so a missing name's lookup never waits on the server here */
    int src_remote = fsops_remote_path(src), dst_remote = fsops_remote_path(dst), remote = src_remote || dst_remote;
    if (!remote && lstat(src, &st)) { seterrno(err, errlen, errno); return -1; }
    if (!remote && !lstat(dst, &st)) { seterr(err, errlen, "fs.exists"); return -1; }
    size_t n = strlen(src);
    if (!strncmp(dst, src, n) && dst[n] == '/') { seterr(err, errlen, "fs.copyIntoItself"); return -1; }
    FsJob *j = NULL;
    for (int i = 0; i < FSJOB_MAX; i++) if (!jobs[i].used) { j = &jobs[i]; break; }
    if (!j) { seterr(err, errlen, "fs.tooManyCopies"); return -1; }
    pthread_mutex_lock(&room_mu);
    memset(j, 0, sizeof *j);
    j->used = 1;
    pathf(j->src, sizeof j->src, "%s", src);
    pathf(j->dst, sizeof j->dst, "%s", dst);
    pthread_mutex_unlock(&room_mu);
    j->id = next_job++;
    j->move = move;
    /* a move inside a Cloud account or a network share is a call to its server (rclone moves the file there): the
     * rename goes to the job's thread, so the interface's never waits for it (0.8.8.7) */
    j->try_rename = move && (remote || ((S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) && zone(dst)));       /* …and so does what arrives in ~/.config, that is looked at */
    j->check = remote;
    j->src_remote = src_remote;
    j->dst_remote = dst_remote;
    if (move && !j->try_rename && rename(src, dst) == 0) { j->done = 1; return j->id; }   /* same disk: instant */
    if (move && !j->try_rename && errno != EXDEV) { int e = errno; j->used = 0; seterrno(err, errlen, e); return -1; }
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &a, job_main, j)) { j->used = 0; seterr(err, errlen, "fs.copyStartFailed"); pthread_attr_destroy(&a); return -1; }
    pthread_attr_destroy(&a);
    return j->id;
}

const FsJob *fsjob_get(int i) { return i >= 0 && i < FSJOB_MAX && jobs[i].used ? &jobs[i] : NULL; }
void fsjob_cancel(int id) { for (int i = 0; i < FSJOB_MAX; i++) if (jobs[i].used && jobs[i].id == id) __atomic_store_n(&jobs[i].cancel, 1, __ATOMIC_RELAXED); }
void fsjob_forget(int id) {
    for (int i = 0; i < FSJOB_MAX; i++)
        if (jobs[i].used && jobs[i].id == id && __atomic_load_n(&jobs[i].done, __ATOMIC_ACQUIRE)) jobs[i].used = 0;
}

/* ---- Trash (freedesktop.org Trash 1.0) ---- */

/* Mount point of a path: going up while the device does not change. */
static int mount_top(const char *real, char *out, size_t n) {
    struct stat st, up;
    if (lstat(real, &st)) return -1;
    char cur[PATH_MAX];
    pathf(cur, sizeof cur, "%s", real);
    for (;;) {
        char *sl = strrchr(cur, '/');
        if (!sl || sl == cur) { pathf(out, n, "/"); return 0; }
        char parent[PATH_MAX];
        pathf(parent, sizeof parent, "%.*s", (int)(sl - cur), cur);
        if (lstat(parent, &up) || up.st_dev != st.st_dev) { pathf(out, n, "%s", cur); return 0; }
        pathf(cur, sizeof cur, "%s", parent);
    }
}

/* Trash folder for a path: the home one or $mount/.Trash-$uid. rel = 1 if Path is relative. */
static int trash_dir_for(const char *real, char *dir, size_t n, char *top, size_t tn, int *rel) {
    struct stat a, b;
    if (fsprotect_under(real, home) && !lstat(home, &a) && !lstat(real, &b) && a.st_dev == b.st_dev) {
        pathf(dir, n, "%s/.local/share/Trash", home);
        top[0] = 0;
        *rel = 0;
        return 0;
    }
    if (mount_top(real, top, tn) || !fsops_allowed(top)) return -1;
    pathf(dir, n, "%s/.Trash-%u", top, (unsigned)getuid());
    *rel = 1;
    return 0;
}

static int mkdirs_trash(const char *dir) {
    char p[PATH_MAX];
    pathf(p, sizeof p, "%s", dir);
    for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0700); *s = '/'; }
    mkdir(p, 0700);
    char f[PATH_MAX + 8], i[PATH_MAX + 8];
    pathf(f, sizeof f, "%s/files", dir);
    pathf(i, sizeof i, "%s/info", dir);
    mkdir(f, 0700);
    mkdir(i, 0700);
    struct stat st;
    return lstat(f, &st) || !S_ISDIR(st.st_mode) || lstat(i, &st) || !S_ISDIR(st.st_mode) ? -1 : 0;
}

static void url_encode(const char *s, char *out, size_t n) {
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p && o + 4 < n; p++) {
        if (isalnum(*p) || strchr("/-_.~", *p)) out[o++] = (char)*p;
        else o += (size_t)snprintf(out + o, n - o, "%%%02X", *p);
    }
    out[o] = 0;
}

static void url_decode(const char *s, char *out, size_t n) {
    size_t o = 0;
    for (; *s && o + 1 < n; s++) {
        if (*s == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) {
            char h[3] = { s[1], s[2], 0 };
            out[o++] = (char)strtol(h, NULL, 16);
            s += 2;
        } else out[o++] = *s;
    }
    out[o] = 0;
}

/* The object moved is `from` relative to dirfd (or a path with AT_FDCWD); real names it for the
 * .trashinfo and for choosing the trash. dest (optional) gets the item's path inside the Trash. On
 * failure errno says why. */
static int trash_put(int dirfd, const char *from, const char *real, char *destout, size_t destn, char *err, size_t errlen) {
    if (fsops_protected_below(real) || fsops_vault(real)) { seterr(err, errlen, holds_code(real, NULL)); errno = EPERM; return -1; }
    if (stays(real, err, errlen)) return -1;
    char dir[PATH_MAX], top[PATH_MAX];
    int rel;
    if (trash_dir_for(real, dir, sizeof dir, top, sizeof top, &rel) || mkdirs_trash(dir)) { seterr(err, errlen, "fs.noTrash"); errno = EIO; return -1; }
    if (!strncmp(real, dir, strlen(dir))) { seterr(err, errlen, "fs.alreadyInTrash"); errno = EINVAL; return -1; }
    const char *base = strrchr(real, '/');
    base = base ? base + 1 : real;
    char name[NAME_MAX + 16], info[PATH_MAX + 300], dest[PATH_MAX + 300];
    int fd = -1;
    for (int k = 1; k < 10000 && fd < 0; k++) {
        if (k == 1) pathf(name, sizeof name, "%.240s", base);
        else pathf(name, sizeof name, "%.230s.%d", base, k);
        pathf(info, sizeof info, "%s/info/%s.trashinfo", dir, name);
        pathf(dest, sizeof dest, "%s/files/%s", dir, name);
        struct stat st;
        if (!lstat(dest, &st)) continue;
        fd = open(info, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd < 0 && errno != EEXIST) break;
    }
    if (fd < 0) { seterr(err, errlen, "fs.trashEntryFailed"); errno = EIO; return -1; }
    char path[PATH_MAX * 3], enc[PATH_MAX * 3], when[32];
    pathf(path, sizeof path, "%s", rel ? real + strlen(top) + 1 : real);
    url_encode(path, enc, sizeof enc);
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%S", &tm);
    dprintf(fd, "[Trash Info]\nPath=%s\nDeletionDate=%s\n", enc, when);
    close(fd);
    if (renameat(dirfd, from, AT_FDCWD, dest)) {
        int e = errno;
        unlink(info);
        seterr(err, errlen, e == EXDEV ? "fs.trashOtherDisk" : "sys.errno");
        if (e != EXDEV) seterrno(err, errlen, e);
        errno = e;
        return -1;
    }
    if (destout) pathf(destout, destn, "%s", dest);
    return 0;
}

int fstrash_put(const char *real, char *err, size_t errlen) { return held(real, err, errlen) ? -1 : trash_put(AT_FDCWD, real, real, NULL, 0, err, errlen); }

/* (Cleaner) The same Trash, for a name in an already open folder: a folder swapped for a link after
 * the caller checked it can't redirect the move. */
int fstrash_put_at(int dirfd, const char *name, const char *real, char *dest, size_t destn, char *err, size_t errlen) {
    if (strchr(name, '/')) { seterr(err, errlen, "sys.badArgument"); errno = EINVAL; return -1; }
    if (held(real, err, errlen)) return -1;
    return trash_put(dirfd, name, real, dest, destn, err, errlen);
}

static int move_free(int fromfd, const char *from, int tofd, const char *to);

/* A file takes the name of another one, which goes to the Trash (a picture edited or turned, saved over itself): one operation, with no
 * moment without a file under that name where the disk can swap two. Whatever fails, the one that was there is there. Files only. */
int fsops_replace_at(int fromfd, const char *from, const char *real_from, int tofd, const char *to, const char *real_to, char *err, size_t errlen) {
    if (held(real_from, err, errlen) || held(real_to, err, errlen)) return -1;
    if (fsops_protected(real_from) || fsops_protected(real_to) || fsops_protected_below(real_from) || fsops_protected_below(real_to)) {
        seterr(err, errlen, holds_code(real_from, real_to));
        return -1;
    }
    struct stat a, b;
    if (fstatat(fromfd, from, &a, AT_SYMLINK_NOFOLLOW)) { seterrno(err, errlen, errno); return -1; }
    if (fstatat(tofd, to, &b, AT_SYMLINK_NOFOLLOW)) {
        if (errno != ENOENT) { seterrno(err, errlen, errno); return -1; }
        return fsops_rename_at(fromfd, from, real_from, tofd, to, real_to, err, errlen);
    }
    if (!S_ISREG(a.st_mode) || S_ISDIR(b.st_mode) || !strcmp(real_from, real_to)) { seterr(err, errlen, "sys.badArgument"); return -1; }
    if (!SWAP(fromfd, from, tofd, to)) {
        if (!trash_put(fromfd, from, real_to, NULL, 0, err, errlen)) return 0;
        (void)!SWAP(fromfd, from, tofd, to);
        return -1;
    }
    if (errno != EINVAL && errno != ENOSYS) { seterrno(err, errlen, errno); return -1; }
    char dest[PATH_MAX + 300], info[PATH_MAX + 320];
    if (trash_put(tofd, to, real_to, dest, sizeof dest, err, errlen)) return -1;
    if (!fsops_rename_at(fromfd, from, real_from, tofd, to, real_to, err, errlen)) return 0;
    if (!move_free(AT_FDCWD, dest, tofd, to)) {             /* back from the Trash: <trash>/files/<name> */
        char *name = strrchr(dest, '/');
        pathf(info, sizeof info, "%.*sinfo%s.trashinfo", (int)(name - dest) - 5, dest, name);
        unlink(info);
    }
    return -1;
}

/* Known trash folders: the home one and those of the user's mounts. */
typedef struct { char dirs[17][PATH_MAX]; int n; } TrashDirs;
static void vol_dir_cb(void *ud, const char *path, const char *fs, double total, double avail) {
    (void)total; (void)avail;
    TrashDirs *t = ud;
    /* the Dock asks for the Trash on the interface's thread: a share that doesn't answer is left out */
    if (fsops_share_fs(fs) && fsops_share_down(path)) return;
    if (t->n < 17) pathf(t->dirs[t->n++], PATH_MAX, "%s/.Trash-%u", path, (unsigned)getuid());
}
/* the caller's, to free: the Trash is asked for on the interface's thread, fsasync.c's workers and the Cleaner's at once. NULL: no memory */
static TrashDirs *trash_dirs(void) {
    TrashDirs *t = malloc(sizeof *t);
    if (!t) return NULL;
    t->n = 0;
    pathf(t->dirs[t->n++], PATH_MAX, "%s/.local/share/Trash", home);
    fs_volumes(vol_dir_cb, t);
    return t;
}

static double tree_size(const char *p, int depth) {
    static __thread dev_t top;
    struct stat st;
    if (depth > 32 || lstat(p, &st)) return 0;
    if (!depth) top = st.st_dev;
    else if (st.st_dev != top) return 0;            /* a mount inside the trash is not the trash's size */
    if (!S_ISDIR(st.st_mode)) return (double)st.st_size;
    double sum = 0;
    DIR *d = opendir(p);
    struct dirent *e;
    int count = 0;
    while (d && (e = readdir(d)) && count++ < 20000) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char c[PATH_MAX];
        if ((size_t)snprintf(c, sizeof c, "%s/%s", p, e->d_name) < sizeof c) sum += tree_size(c, depth + 1);
    }
    if (d) closedir(d);
    return sum;
}

static int read_info(const char *dir, const char *name, char *orig, size_t on, char *date, size_t dn) {
    char path[PATH_MAX * 2];
    pathf(path, sizeof path, "%s/info/%s.trashinfo", dir, name);
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[PATH_MAX * 3], raw[PATH_MAX * 3] = "";
    orig[0] = date[0] = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "Path=", 5)) pathf(raw, sizeof raw, "%s", line + 5);
        else if (!strncmp(line, "DeletionDate=", 13)) pathf(date, dn, "%s", line + 13);
    }
    fclose(f);
    char dec[PATH_MAX * 3];
    url_decode(raw, dec, sizeof dec);
    if (dec[0] == '/') pathf(orig, on, "%s", dec);
    else {
        /* relative to the mount: dir is $mount/.Trash-uid */
        char top[PATH_MAX];
        pathf(top, sizeof top, "%s", dir);
        char *sl = strrchr(top, '/');
        if (sl) *sl = 0;
        pathf(orig, on, "%s/%s", top, dec);
    }
    return 0;
}

int fstrash_list(FsTrashFn fn, void *ud) {
    TrashDirs *t = trash_dirs();
    int truncated = 0;
    for (int i = 0; t && i < t->n; i++) {
        char files[PATH_MAX + 8];
        pathf(files, sizeof files, "%s/files", t->dirs[i]);
        DIR *d = opendir(files);
        struct dirent *e;
        int count = 0;
        while (d && (e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            /* one more item than listed: the caller says the list is cut (it used to stop without a word) */
            if (count++ >= FSTRASH_LIST_MAX) { truncated = 1; break; }
            char id[PATH_MAX * 2], orig[PATH_MAX * 2], date[64];
            pathf(id, sizeof id, "%s/%s", files, e->d_name);
            if (read_info(t->dirs[i], e->d_name, orig, sizeof orig, date, sizeof date)) { orig[0] = 0; date[0] = 0; }
            struct stat st;
            int dir = !lstat(id, &st) && S_ISDIR(st.st_mode);
            fn(ud, id, e->d_name, orig, date, dir, dir ? tree_size(id, 0) : (double)st.st_size);
        }
        if (d) closedir(d);
    }
    free(t);
    return truncated;
}

/* Whether any trash holds something: the first name of each one's files/ folder, no sizes and no walk (the Dock's full
 * or empty icon, issue #291: fstrash_list's sizes walked every trashed folder whole, 13.7 s on the interface's thread on
 * one computer). Thread-safe (its own list of trashes), so it runs on an fsasync.c worker. */
int fstrash_any(void) {
    TrashDirs *t = trash_dirs();
    if (!t) return 0;
    int any = 0;
    for (int i = 0; i < t->n && !any; i++) {
        char files[PATH_MAX + 8];
        pathf(files, sizeof files, "%s/files", t->dirs[i]);
        DIR *d = opendir(files);
        struct dirent *e;
        while (d && !any && (e = readdir(d))) any = strcmp(e->d_name, ".") && strcmp(e->d_name, "..");
        if (d) closedir(d);
    }
    free(t);
    return any;
}

/* valid id: a direct child of <trash>/files. Returns the trash and the name. */
static int trash_id(const char *id, char *dir, size_t dn, char *name, size_t nn) {
    TrashDirs *t = trash_dirs();
    int r = -1;
    for (int i = 0; t && r && i < t->n; i++) {
        char files[PATH_MAX + 8];
        pathf(files, sizeof files, "%s/files/", t->dirs[i]);
        size_t fl = strlen(files);
        if (!strncmp(id, files, fl) && id[fl] && !strchr(id + fl, '/') && strcmp(id + fl, ".") && strcmp(id + fl, "..")) {
            pathf(dir, dn, "%s", t->dirs[i]);
            pathf(name, nn, "%s", id + fl);
            r = 0;
        }
    }
    free(t);
    return r;
}

int fstrash_restore(const char *id, char *err, size_t errlen) {
    char dir[PATH_MAX], name[NAME_MAX + 16], orig[PATH_MAX * 2], date[64];
    if (trash_id(id, dir, sizeof dir, name, sizeof name) || read_info(dir, name, orig, sizeof orig, date, sizeof date) || !orig[0]) {
        seterr(err, errlen, "fs.notInTrash");
        return -1;
    }
    /* the original folder must still exist, inside the roots and unprotected */
    char parent[PATH_MAX * 2], rparent[PATH_MAX];
    pathf(parent, sizeof parent, "%s", orig);
    char *sl = strrchr(parent, '/');
    if (!sl) { seterr(err, errlen, "fs.trashBadOrigin"); return -1; }
    *sl = 0;
    if (!realpath(parent[0] ? parent : "/", rparent) || !fsops_allowed(rparent)) { seterr(err, errlen, "fs.trashOriginGone"); return -1; }
    char dest[PATH_MAX * 2];
    pathf(dest, sizeof dest, "%s/%s", rparent, sl + 1);
    if (fsops_protected(dest) || fsops_protected_below(dest)) { seterr(err, errlen, holds_code(dest, NULL)); return -1; }
    struct stat st;
    if (!lstat(dest, &st)) { seterr(err, errlen, "fs.trashRestoreExists"); return -1; }
    const char *wait = waiting_code(dest);
    if (wait || (wait = waiting_code(id))) { seterr(err, errlen, wait); return -1; }
    if (enter(AT_FDCWD, id, id, AT_FDCWD, dest, dest, err, errlen)) return -1;
    char info[PATH_MAX * 2];
    pathf(info, sizeof info, "%s/info/%s.trashinfo", dir, name);
    unlink(info);
    return 0;
}

/* ---- deleting from the Trash for good ----
 * The Trash changes while it is emptied: this session sends things to it and takes them back, and so do the Cleaner, the person's
 * other sessions and other desktops, on a USB disk too. No lock reaches all of them, so none is needed: what goes is what was there
 * when it was asked, each thing is known again right before it goes, and it is moved out of files/ first, in one step. Whoever
 * restores it at that moment gets it whole or not at all, and what comes later under its name is another thing. Its .trashinfo goes
 * last: while it is there nobody can take that name (trash_put, and the Trash specification, make it with O_EXCL). */
#define TRASH_ASIDE ".lordos-gone-"          /* <trash>/.lordos-gone-<pid>-<n>: being deleted by that process */

/* what tells a thing in the Trash from another that had its name: when its .trashinfo was written, or, with none, its own date.
 * No inode number: a FAT disk gives another one each time */
typedef struct { mode_t type; int has_info; struct timespec at; off_t size; } TrashMark;
static int trash_mark(const char *item, const char *info, TrashMark *m) {
    struct stat st, is;
    if (lstat(item, &st)) return -1;
    m->type = st.st_mode & S_IFMT;
    m->has_info = !lstat(info, &is);
    m->at = m->has_info ? is.st_mtim : st.st_mtim;
    m->size = m->has_info ? is.st_size : st.st_size;
    return 0;
}
static int same_mark(const TrashMark *a, const TrashMark *b) {
    return a->type == b->type && a->has_info == b->has_info && a->at.tv_sec == b->at.tv_sec && a->at.tv_nsec == b->at.tv_nsec && a->size == b->size;
}
/* a rename that never replaces, also where the file system can't promise it (a FUSE mount) */
static int move_free(int fromfd, const char *from, int tofd, const char *to) {
    if (!renameat2(fromfd, from, tofd, to, RENAME_NOREPLACE)) return 0;
    if (errno != EINVAL && errno != ENOSYS) return -1;
    struct stat st;
    if (!fstatat(tofd, to, &st, AT_SYMLINK_NOFOLLOW)) { errno = EEXIST; return -1; }
    return errno == ENOENT ? renameat(fromfd, from, tofd, to) : -1;
}

/* 0: gone for good. 1: it isn't there any more, or it is another thing (want). -1: it couldn't be deleted, and it is still in the Trash */
static int trash_drop(const char *trash, const char *name, const TrashMark *want) {
    static _Atomic unsigned seq;
    char item[PATH_MAX * 2], info[PATH_MAX * 2], aside[PATH_MAX + 64];
    TrashMark now;
    pathf(item, sizeof item, "%s/files/%s", trash, name);
    pathf(info, sizeof info, "%s/info/%s.trashinfo", trash, name);
    pathf(aside, sizeof aside, "%s/" TRASH_ASIDE "%d-%u", trash, (int)getpid(), ++seq);
    if (want && (trash_mark(item, info, &now) || !same_mark(&now, want))) return 1;
#ifdef FSOPS_TEST
    if (fsops_test_dropping) fsops_test_dropping(name);
#endif
    /* a cloud's folder may be moved file by file by its provider: there, and where it can't be moved, it is deleted where it is */
    errno = 0;
    int moved = !fsops_remote_path(trash) && !move_free(AT_FDCWD, item, AT_FDCWD, aside);
    if (!moved && (errno == ENOENT || (want && (trash_mark(item, info, &now) || !same_mark(&now, want))))) return 1;
    if (moved && want && (trash_mark(aside, info, &now) || !same_mark(&now, want))) {      /* changed for another at the last moment */
        (void)!move_free(AT_FDCWD, aside, AT_FDCWD, item);
        return 1;
    }
    if (rm_tree(moved ? aside : item)) {
        int e = errno;
        if (moved) (void)!move_free(AT_FDCWD, aside, AT_FDCWD, item);
        errno = e;
        return -1;
    }
    unlink(info);
    return 0;
}

/* what a process that ended in the middle left half deleted in this trash */
static void trash_sweep(const char *trash) {
    DIR *d = opendir(trash);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        int pid = 0, n = 0;
        if (sscanf(e->d_name, TRASH_ASIDE "%d-%*u%n", &pid, &n) != 1 || !n || e->d_name[n] || pid <= 0 || !kill(pid, 0) || errno != ESRCH) continue;
        char p[PATH_MAX * 2];
        pathf(p, sizeof p, "%s/%s", trash, e->d_name);
        rm_tree(p);
    }
    if (d) closedir(d);
}
void fstrash_sweep(void) {
    TrashDirs *t = trash_dirs();
    for (int i = 0; t && i < t->n; i++) if (!fsops_waiting(t->dirs[i]) && !fsops_remote_path(t->dirs[i])) trash_sweep(t->dirs[i]);
    free(t);
}

int fstrash_remove(const char *id, char *err, size_t errlen) {
    char dir[PATH_MAX], name[NAME_MAX + 16];
    if (trash_id(id, dir, sizeof dir, name, sizeof name)) { seterr(err, errlen, "fs.notInTrash"); return -1; }
    const char *wait = waiting_code(id);
    if (wait) { seterr(err, errlen, wait); return -1; }
    if (trash_drop(dir, name, NULL) < 0) { seterrno(err, errlen, errno); return -1; }
    return 0;
}

double fstrash_now(void) { struct timespec t; clock_gettime(CLOCK_REALTIME_COARSE, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

/* one trash: what was in it when it was asked, listed before anything goes */
static int empty_one(const char *trash, double asked) {
    typedef struct { char *name; TrashMark m; } Item;
    Item *v = NULL;
    size_t n = 0, cap = 0;
    int gone = 0;
    char files[PATH_MAX + 8], item[PATH_MAX * 2], info[PATH_MAX * 2];
    pathf(files, sizeof files, "%s/files", trash);
    DIR *d = opendir(files);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        TrashMark m;
        pathf(item, sizeof item, "%s/%s", files, e->d_name);
        pathf(info, sizeof info, "%s/info/%s.trashinfo", trash, e->d_name);
        if (trash_mark(item, info, &m)) continue;
        /* it came while this waited for its turn. A date after now is a clock that was wrong: it goes */
        double at = (double)m.at.tv_sec + (double)m.at.tv_nsec / 1e9;
        if (m.has_info && at > asked && at <= fstrash_now()) continue;
        if (n == cap) {
            Item *q = realloc(v, (cap = cap ? cap * 2 : 256) * sizeof *q);
            if (!q) break;                      /* no memory: what is listed goes, the rest stays */
            v = q;
        }
        if (!(v[n].name = strdup(e->d_name))) break;
        v[n++].m = m;
    }
    if (d) closedir(d);
    for (size_t i = 0; i < n; i++) {
        gone += !trash_drop(trash, v[i].name, &v[i].m);
        free(v[i].name);
    }
    free(v);
    return gone;
}

int fstrash_empty_asked(double asked) {
    TrashDirs *t = trash_dirs();
    int n = 0;
    for (int i = 0; t && i < t->n; i++) {
        if (fsops_waiting(t->dirs[i])) continue;
        n += empty_one(t->dirs[i], asked);
        if (!fsops_remote_path(t->dirs[i])) trash_sweep(t->dirs[i]);
    }
    free(t);
    return n;
}
int fstrash_empty(void) { return fstrash_empty_asked(fstrash_now()); }

/* ---- bounded walks ---- */

/* per thread: lord.fs.du walks on the interface's thread, lord.fs.duAsync on fsasync.c's workers (nftw has no user data) */
static _Thread_local FsDu *du_out;
static _Thread_local double du_deadline;
static int du_cb(const char *p, const struct stat *st, int flag, struct FTW *f) {
    (void)p; (void)f;
    if (flag == FTW_D) du_out->dirs++;
    else if (flag == FTW_F) { du_out->files++; du_out->size += (double)st->st_size; }
    if (((du_out->files + du_out->dirs) & 1023) == 0 && now_ms() > du_deadline) return 1;   /* time is up */
    return 0;
}

void fs_du(const char *real, double max_ms, FsDu *out) {
    memset(out, 0, sizeof *out);
    du_out = out;
    du_deadline = now_ms() + max_ms;
    out->complete = nftw(real, du_cb, 32, FTW_PHYS | FTW_MOUNT) == 0;   /* never into another filesystem (a cloud mount) */
}

static int has_ci(const char *hay, const char *needle) {
    size_t n = strlen(needle);
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < n && hay[i] && tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == n) return 1;
    }
    return 0;
}

/* The walks for Recents and search stay on the filesystem they start on (docs/CLOUD.md 17.2, the Pi): a mount inside the
 * home folder, above all a cloud or network one (~/Cloud/<account>, fuse.rclone, cifs, nfs, sshfs), is never entered.
 * Its folder is skipped by its path, from /proc/self/mounts, before any lstat or readdir, so a server that doesn't answer
 * can't block the interface's thread; st_dev catches the rest (a bind mount, one made during the walk). */
#define WALK_SKIP_MAX 64
typedef struct { char m[WALK_SKIP_MAX][PATH_MAX]; int n; dev_t dev; } WalkSkip;
static void walk_skip_init(WalkSkip *w, const char *root) {
    w->n = 0;
    struct stat st;
    w->dev = !stat(root, &st) ? st.st_dev : 0;
    FILE *f = fopen("/proc/self/mounts", "re");
    if (!f) return;
    char line[4096], dev[1024], mnt[2048];
    size_t rl = strlen(root);
    while (w->n < WALK_SKIP_MAX && fgets(line, sizeof line, f)) {
        if (sscanf(line, "%1023s %2047s", dev, mnt) != 2) continue;
        unescape_mount(mnt);
        if (!strncmp(mnt, root, rl) && mnt[rl] == '/') pathf(w->m[w->n++], PATH_MAX, "%s", mnt);
    }
    fclose(f);
}
static int walk_skip(const WalkSkip *w, const char *path) {
    for (int i = 0; i < w->n; i++) if (!strcmp(w->m[i], path)) return 1;
    return 0;
}

/* The search walk, one step at a time (fs_search_step): lord.fs.search runs it whole, lord.fs.searchAsync (fssearch.c) in
 * short slices on fsasync.c's workers, so the interface gets the hits as they come and a slice can stop between two
 * entries. Depth first, as the recursive walk it replaced: an entry is tested, then a folder is entered at once. The
 * limits are lord.fs.search's: limit hits, depth folders down, 100 000 entries looked at; no hidden names, no links
 * followed, no other filesystem (WalkSkip). The walk is on the heap (WalkSkip is 256 KB; a worker's stack too). */
struct FsSearchWalk {
    char path[PATH_MAX];
    size_t len[FS_SEARCH_DEPTH_MAX + 2];        /* path's length at each open folder */
    DIR *dir[FS_SEARCH_DEPTH_MAX + 2];
    int top;                                     /* the open folder deepest down; -1: the walk ended */
    char needle[FS_SEARCH_NEEDLE_MAX + 1];
    int limit, depth, hits, visited, end;
    WalkSkip skip;
};

FsSearchWalk *fs_search_open(const char *real, const char *needle, int limit, int depth) {
    FsSearchWalk *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->limit = limit < 1 ? 1 : limit;
    w->depth = depth < 0 ? 0 : depth > FS_SEARCH_DEPTH_MAX ? FS_SEARCH_DEPTH_MAX : depth;
    w->top = -1;
    w->end = FS_SEARCH_DONE;
    size_t nl = needle ? strlen(needle) : 0;
    /* a text longer than any name can't match one; an empty one matches nothing (lord.fs.search's answer: none) */
    if (!nl || nl > FS_SEARCH_NEEDLE_MAX || strlen(real) >= sizeof w->path) return w;
    memcpy(w->needle, needle, nl + 1);
    walk_skip_init(&w->skip, real);
    DIR *d = opendir(real);
    if (!d) return w;
    pathf(w->path, sizeof w->path, "%s", real);
    w->top = 0;
    w->dir[0] = d;
    w->len[0] = strlen(w->path);
    return w;
}

static void search_pop(FsSearchWalk *w) {
    closedir(w->dir[w->top]);
    w->dir[w->top] = NULL;
    w->top--;
}
static int search_end(FsSearchWalk *w, int why) {
    while (w->top >= 0) search_pop(w);
    w->end = why;
    return why;
}

int fs_search_step(FsSearchWalk *w, int max_entries, int max_hits, FsHitFn fn, void *ud) {
    if (!w) return FS_SEARCH_DONE;
    if (w->top < 0) return w->end;
    int seen = 0, found = 0;
    while (w->top >= 0) {
        if (w->hits >= w->limit) return search_end(w, FS_SEARCH_LIMIT);
        if (w->visited > FS_SEARCH_VISIT_MAX) return search_end(w, FS_SEARCH_ENTRIES);
        if (seen >= max_entries || found >= max_hits) return FS_SEARCH_MORE;
        struct dirent *e = readdir(w->dir[w->top]);
        if (!e) { search_pop(w); continue; }
        if (e->d_name[0] == '.') continue;                  /* hidden ones and . .. */
        w->visited++;
        seen++;
        size_t base = w->len[w->top], nl = strlen(e->d_name);
        if (base + 1 + nl >= sizeof w->path) continue;
        w->path[base] = '/';
        memcpy(w->path + base + 1, e->d_name, nl + 1);
        struct stat st;
        if (walk_skip(&w->skip, w->path) || lstat(w->path, &st) || (w->skip.dev && st.st_dev != w->skip.dev)) { w->path[base] = 0; continue; }
        if (has_ci(e->d_name, w->needle)) {
            w->hits++;
            found++;
            fn(ud, w->path, S_ISDIR(st.st_mode), (double)st.st_size, (double)st.st_mtime * 1000);
        }
        DIR *d;
        if (S_ISDIR(st.st_mode) && w->top < w->depth && (d = opendir(w->path))) {
            w->top++;
            w->dir[w->top] = d;
            w->len[w->top] = base + 1 + nl;
        } else w->path[base] = 0;
    }
    w->end = FS_SEARCH_DONE;
    return FS_SEARCH_DONE;
}

int fs_search_hits(const FsSearchWalk *w) { return w ? w->hits : 0; }
int fs_search_visited(const FsSearchWalk *w) { return w ? w->visited : 0; }

void fs_search_close(FsSearchWalk *w) {
    if (!w) return;
    while (w->top >= 0) search_pop(w);
    free(w);
}

static int remote_type(const char *ty) {
    return !strncmp(ty, "fuse.", 5) || !strcmp(ty, "cifs") || !strcmp(ty, "smb3") || !strncmp(ty, "nfs", 3) ||
           !strcmp(ty, "9p") || !strcmp(ty, "ceph") || !strcmp(ty, "glusterfs") || !strcmp(ty, "davfs");
}

int fsops_mount_type_in(const char *mounts, const char *real, char *ty_out, size_t n) {
    if (n) ty_out[0] = 0;
    FILE *f = fopen(mounts, "re");
    if (!f) return -1;
    char line[4096], dev[1024], mnt[2048], ty[64];
    size_t best = 0;
    int found = 0;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "%1023s %2047s %63s", dev, mnt, ty) != 3) continue;
        unescape_mount(mnt);
        size_t l = strlen(mnt);
        int in = !strcmp(mnt, "/") || (!strncmp(real, mnt, l) && (real[l] == 0 || real[l] == '/'));
        if (!in || l < best) continue;
        best = l;
        found = 1;
        pathf(ty_out, n, "%s", ty);
    }
    fclose(f);
    return found ? 0 : -1;
}

int fsops_remote_type(const char *ty) { return ty && remote_type(ty); }

/* lord.fs.stat's and statAsync's `protected` (r: fsops_resolve_stat's answer for target): it is, or lies in, a folder
 * lord.fs never writes, the links on its way followed (a Desktop folder that is a link to ~/.config/autostart) */
int fsops_stat_protected(int r, const char *target) {
    char real[PATH_MAX];
    return r == -2 || fsops_protected(target) || (realpath(target, real) && fsops_protected(real));
}

int fsops_remote_path(const char *real) {
    char ty[64];
    return !fsops_mount_type_in("/proc/self/mounts", real, ty, sizeof ty) && remote_type(ty);
}

int fsops_cloud_type(const char *ty) { return ty && !strcmp(ty, "fuse.rclone"); }
int fsops_cloud_path(const char *real) {
    char ty[64];
    return !fsops_mount_type_in("/proc/self/mounts", real, ty, sizeof ty) && fsops_cloud_type(ty);
}

void fs_mounts(FsMountFn fn, void *ud) {
    FILE *f = fopen("/proc/self/mounts", "re");
    if (!f) return;
    char line[4096], dev[1024], mnt[2048], ty[64];
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "%1023s %2047s %63s", dev, mnt, ty) != 3) continue;
        unescape_mount(mnt);
        fn(ud, mnt, remote_type(ty));
    }
    fclose(f);
}

int fs_search(const char *real, const char *needle, int limit, int depth, FsHitFn fn, void *ud) {
    FsSearchWalk *w = fs_search_open(real, needle, limit, depth);
    if (!w) return 0;
    while (fs_search_step(w, 4096, limit, fn, ud) == FS_SEARCH_MORE) {}
    int n = w->hits;
    fs_search_close(w);
    return n;
}

typedef struct { char path[PATH_MAX]; double mtime, size; } Recent;
typedef struct { Recent *r; int n, cap, visited; time_t since; WalkSkip *skip; } RecentAcc;
static void recent_dir(const char *p, RecentAcc *a, int depth) {
    if (depth > 5 || a->visited > 60000) return;
    DIR *d = opendir(p);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (e->d_name[0] == '.' || !strcmp(e->d_name, "node_modules")) continue;
        a->visited++;
        char c[PATH_MAX];
        if ((size_t)snprintf(c, sizeof c, "%s/%s", p, e->d_name) >= sizeof c) continue;
        if (walk_skip(a->skip, c)) continue;
        struct stat st;
        if (lstat(c, &st) || (a->skip->dev && st.st_dev != a->skip->dev)) continue;
        if (S_ISDIR(st.st_mode)) { recent_dir(c, a, depth + 1); continue; }
        if (!S_ISREG(st.st_mode) || st.st_mtime < a->since) continue;
        double m = (double)st.st_mtime * 1000;
        if (a->n == a->cap && m <= a->r[a->n - 1].mtime) continue;
        int i = a->n < a->cap ? a->n++ : a->n - 1;
        while (i > 0 && a->r[i - 1].mtime < m) { a->r[i] = a->r[i - 1]; i--; }
        pathf(a->r[i].path, PATH_MAX, "%s", c);
        a->r[i].mtime = m;
        a->r[i].size = (double)st.st_size;
    }
    if (d) closedir(d);
}

int fs_recent(int limit, int days, FsHitFn fn, void *ud) {
    if (limit < 1) limit = 1;
    if (limit > 500) limit = 500;
    WalkSkip *w = malloc(sizeof *w);
    RecentAcc a = { calloc((size_t)limit, sizeof(Recent)), 0, limit, 0, time(NULL) - (time_t)days * 86400, w };
    if (!a.r || !w) { free(a.r); free(w); return 0; }
    walk_skip_init(w, home);
    recent_dir(home, &a, 0);
    free(w);
    for (int i = 0; i < a.n; i++) fn(ud, a.r[i].path, 0, a.r[i].size, a.r[i].mtime);
    free(a.r);
    return a.n;
}

/* /proc/mounts escapes spaces and others as \040. */
static void unescape_mount(char *s) {
    char *o = s;
    for (; *s; s++) {
        if (s[0] == '\\' && s[1] >= '0' && s[1] <= '7' && s[2] >= '0' && s[2] <= '7' && s[3] >= '0' && s[3] <= '7') {
            *o++ = (char)((s[1] - '0') * 64 + (s[2] - '0') * 8 + (s[3] - '0'));
            s += 3;
        } else *o++ = *s;
    }
    *o = 0;
}

int fsops_share_fs(const char *t) { return !strcmp(t, "fuse.rclone") || !strcmp(t, "cifs") || !strcmp(t, "smb3") || !strcmp(t, "nfs") || !strcmp(t, "nfs4"); }

/* ---- shares that stopped answering ----
 * lord.fs runs on the interface's thread, and a call on a network mount whose server went away
 * blocks in the kernel: tens of seconds on SMB, minutes on NFSv4 even when soft (measured, docs/FILES.md).
 * So before lord.fs touches a path under a share, a thread of its own asks the server (statvfs) and
 * the caller waits at most SHARE_WAIT_MS. While that question hangs the share counts as down, without
 * waiting. What it can't cover: a server that dies inside the SHARE_OK_MS an answer is trusted. */
#define SHARE_WAIT_MS 800
#define SHARE_OK_MS 3000
#define SHARE_MAX 8

typedef struct { char mnt[PATH_MAX]; int asking, ok; long long when; } ShareMount;
static ShareMount sh[SHARE_MAX];
static int nsh;
static long long sh_read;
static pthread_mutex_t sh_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t sh_cv;
static pthread_once_t sh_once = PTHREAD_ONCE_INIT;

static long long mono_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static void sh_init(void) {
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&sh_cv, &a);
    pthread_condattr_destroy(&a);
}

static void *sh_ask(void *arg) {
    char mnt[PATH_MAX];
    pthread_mutex_lock(&sh_mu);
    snprintf(mnt, sizeof mnt, "%s", (char *)arg);
    pthread_mutex_unlock(&sh_mu);
    free(arg);
    struct statvfs vs;
    int ok = !statvfs(mnt, &vs);
    pthread_mutex_lock(&sh_mu);
    for (int i = 0; i < nsh; i++) {
        if (strcmp(sh[i].mnt, mnt)) continue;
        sh[i].asking = 0;
        sh[i].ok = ok;
        sh[i].when = mono_ms();
    }
    pthread_cond_broadcast(&sh_cv);
    pthread_mutex_unlock(&sh_mu);
    return NULL;
}

static void sh_reread(void) {
    FILE *f = fopen("/proc/mounts", "r");
    if (!f) return;
    ShareMount fresh[SHARE_MAX];
    int n = 0;
    char line[4096];
    size_t l1 = strlen(media1), l2 = strlen(media2);
    while (n < SHARE_MAX && fgets(line, sizeof line, f)) {
        char dev[1024], mnt[2048], fstype[64];
        if (sscanf(line, "%1023s %2047s %63s", dev, mnt, fstype) != 3 || !fsops_share_fs(fstype)) continue;
        unescape_mount(mnt);
        size_t l3 = strlen(remote_root);
        if (!((!strncmp(mnt, media1, l1) && mnt[l1] == '/') || (!strncmp(mnt, media2, l2) && mnt[l2] == '/') || (!strncmp(mnt, remote_root, l3) && mnt[l3] == '/'))) continue;
        memset(&fresh[n], 0, sizeof fresh[n]);
        snprintf(fresh[n].mnt, sizeof fresh[n].mnt, "%s", mnt);
        for (int i = 0; i < nsh; i++) if (!strcmp(sh[i].mnt, mnt)) fresh[n] = sh[i];    /* an answer on its way stays */
        n++;
    }
    fclose(f);
    memcpy(sh, fresh, (size_t)n * sizeof sh[0]);
    nsh = n;
}

int fsops_share_down(const char *path) {
    if (!fsprotect_under(path, media1) && !fsprotect_under(path, media2) && !fsprotect_under(path, remote_root)) return 0;
    pthread_once(&sh_once, sh_init);
    pthread_mutex_lock(&sh_mu);
    long long now = mono_ms();
    if (now - sh_read > 2000 || !sh_read) { sh_reread(); sh_read = now; }
    int k = -1;
    for (int i = 0; i < nsh; i++) if (fsprotect_under(path, sh[i].mnt)) k = i;
    if (k < 0) { pthread_mutex_unlock(&sh_mu); return 0; }
    ShareMount *m = &sh[k];
    int down = 0;
    if (m->asking) down = 1;
    else if (!m->when || now - m->when > SHARE_OK_MS) {
        char *arg = strdup(m->mnt);
        pthread_t th;
        pthread_attr_t at;
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&at, 128 * 1024);
        sigset_t all, old;
        sigfillset(&all);
        pthread_sigmask(SIG_BLOCK, &all, &old);
        int e = arg ? pthread_create(&th, &at, sh_ask, arg) : -1;
        pthread_sigmask(SIG_SETMASK, &old, NULL);
        pthread_attr_destroy(&at);
        if (e) { free(arg); down = 1; }
        else {
            m->asking = 1;
            char want[PATH_MAX];
            snprintf(want, sizeof want, "%s", m->mnt);
            struct timespec until;
            clock_gettime(CLOCK_MONOTONIC, &until);
            until.tv_nsec += SHARE_WAIT_MS * 1000000L;
            if (until.tv_nsec >= 1000000000L) { until.tv_sec++; until.tv_nsec -= 1000000000L; }
            for (;;) {
                int r = pthread_cond_timedwait(&sh_cv, &sh_mu, &until);
                int still = 0;
                for (int i = 0; i < nsh; i++) if (!strcmp(sh[i].mnt, want)) { still = sh[i].asking; down = !still && !sh[i].ok; }
                if (!still) break;
                if (r == ETIMEDOUT) { down = 1; break; }
            }
        }
    } else down = !m->ok;
    pthread_mutex_unlock(&sh_mu);
    return down;
}

void fs_volumes(FsVolFn fn, void *ud) {
    FILE *f = fopen("/proc/mounts", "r");
    if (!f) return;
    char line[4096];
    while (fgets(line, sizeof line, f)) {
        char dev[1024], mnt[2048], fstype[64];
        if (sscanf(line, "%1023s %2047s %63s", dev, mnt, fstype) != 3) continue;
        unescape_mount(mnt);
        size_t l1 = strlen(media1), l2 = strlen(media2);
        size_t l3 = strlen(remote_root);
        int ok = (!strncmp(mnt, media1, l1) && mnt[l1] == '/') || (!strncmp(mnt, media2, l2) && mnt[l2] == '/') || (!strncmp(mnt, remote_root, l3) && mnt[l3] == '/');
        if (!ok) continue;
        struct statvfs vs;
        double total = 0, avail = 0;
        /* never on a network mount: this runs on the interface's thread and a server that went away
         * would hold it for as long as the file system's timeout */
        if (!fsops_share_fs(fstype) && !statvfs(mnt, &vs)) { total = (double)vs.f_blocks * vs.f_frsize; avail = (double)vs.f_bavail * vs.f_frsize; }
        fn(ud, mnt, fstype, total, avail);
    }
    fclose(f);
}

/* ---- resolving lord.fs paths, listing and stat (shared by the interface's thread and fsasync.c) ----
 * The same functions answer lord.fs.list / stat / trash on the interface's thread and their Async variants on fsasync.c's
 * workers, so a path is checked by exactly the same rules wherever it runs. Thread-safe: no static buffers, getpwuid_r. */

static void full_of(const char *path, char *full, size_t n) {
    if (path[0] == '/') pathf(full, n, "%s", path);
    else pathf(full, n, "%s/%s", home, path);
}

int fsops_resolve_readable(const char *path, char *out, int *down) {
    char full[PATH_MAX * 2];
    if (down) *down = 0;
    full_of(path, full, sizeof full);
    if (!full[0]) return -1;
    int d = fsops_share_down(full);
    if (down) *down = d;
    if (d || !realpath(full, out)) return -1;
    return fsops_readable(out) ? 0 : -2;      /* -2: exists, but one of the folders not read */
}

/* what may be written: base in the resolved folder rdir. out is filled, but with -1 */
static int judge_target(const char *rdir, const char *base, char *out, size_t n) {
    if (n) out[0] = 0;
    int vault = fsops_vault(rdir);                           /* a folder inside a root that isn't one for anybody: protected, not outside */
    if (!vault && !fsops_allowed(rdir)) return -1;
    if ((size_t)snprintf(out, n, "%s/%s", rdir, base) >= n) { if (n) out[0] = 0; return -1; }
    if (vault || fsops_protected(out)) return -2;
    const int w = fsops_waiting(out);
    return w == 2 ? -4 : w ? -3 : 0;
}

int fsops_resolve_target(const char *path, char *out, size_t n, char *dir, size_t dn, int *down) {
    char full[PATH_MAX * 2];
    if (down) *down = 0;
    if (n) out[0] = 0;
    if (dir && dn) dir[0] = 0;
    full_of(path, full, sizeof full);
    size_t len = strlen(full);
    while (len > 1 && full[len - 1] == '/') full[--len] = 0;
    char *slash = strrchr(full, '/');
    if (!slash) return -1;
    const char *base = slash + 1;
    if (!base[0] || !strcmp(base, ".") || !strcmp(base, "..") || strlen(base) > 255) return -1;
    *slash = 0;
    char rdir[PATH_MAX];
    int d = fsops_share_down(full);
    if (down) *down = d;
    if (d || !realpath(full[0] ? full : "/", rdir)) return -1;
    int r = judge_target(rdir, base, out, n);
    if (r != -1 && dir && (size_t)snprintf(dir, dn, "%s", rdir) >= dn) {
        if (n) out[0] = 0;
        r = -1;
    }
    if (r == -1 && dir && dn) dir[0] = 0;
    return r;
}

int fsops_open_dir(const char *dir) { return open(dir, O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC); }

int fsops_target_at(int dirfd, const char *name, char *out, size_t n) {
    char l[64], real[PATH_MAX];
    struct stat st, there;
    if (n) out[0] = 0;
    if (!name[0] || strchr(name, '/') || !strcmp(name, ".") || !strcmp(name, "..") || strlen(name) > 255) return -1;
    snprintf(l, sizeof l, "/proc/self/fd/%d", dirfd);
    ssize_t k = readlink(l, real, sizeof real - 1);
    if (k <= 0 || fstat(dirfd, &st)) return -5;
    real[k] = 0;
    /* a folder that was deleted, or whose disk was taken away, has no path, or one that is something else's */
    if (lstat(real, &there) || there.st_dev != st.st_dev || there.st_ino != st.st_ino) return -5;
    return judge_target(real, name, out, n);
}

#ifdef FSOPS_TEST_WRITE
void (*fsops_test_write)(const char *step);
#define WRITE_STEP(s) do { if (fsops_test_write) fsops_test_write(s); } while (0)
#else
#define WRITE_STEP(s) ((void)0)
#endif

int fsops_write_at(int dirfd, const char *name, const void *data, size_t len, int sync, char *err, size_t errlen) {
    struct stat st;
    mode_t mode = 0644;
    if (!fstatat(dirfd, name, &st, AT_SYMLINK_NOFOLLOW)) {
        if (!S_ISREG(st.st_mode)) { seterr(err, errlen, "fs.notRegular"); return -1; }
        mode = st.st_mode & 0777;      /* never carry set-id or sticky bits over */
    } else if (errno != ENOENT) { seterrno(err, errlen, errno); return -1; }
    static const char set[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    char tmp[] = ".lordos-write-XXXXXX";
    int fd = -1;
    WRITE_STEP("open");
    for (int i = 0; i < 100 && fd < 0; i++) {
        unsigned char r[6];
        if (getrandom(r, sizeof r, 0) != (ssize_t)sizeof r) break;
        for (int k = 0; k < 6; k++) tmp[14 + k] = set[r[k] % (sizeof set - 1)];
        fd = openat(dirfd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd < 0 && errno != EEXIST) break;
    }
    if (fd < 0) { seterrno(err, errlen, errno ? errno : EIO); return -1; }
    fchmod(fd, mode);                  /* a disk without permissions keeps its own */
    int e = 0;
    WRITE_STEP("write");
    for (size_t off = 0; !e && off < len;) {
        ssize_t w = write(fd, (const char *)data + off, len - off);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) e = w ? errno : EIO; else off += (size_t)w;
    }
    if (sync) WRITE_STEP("sync");
    if (!e && sync && fsync(fd)) e = errno;
    if (close(fd) && !e) e = errno;
    WRITE_STEP("rename");
    if (!e && renameat(dirfd, tmp, dirfd, name)) e = errno;
    if (e) { unlinkat(dirfd, tmp, 0); seterrno(err, errlen, e); return -1; }
    /* the name too: a rename that isn't on the disk yet is the old file after a power cut. Some file systems don't sync a
     * folder (EINVAL); a disk that failed is told */
    int d = sync ? openat(dirfd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC) : -1;
    if (d >= 0) {
        if (fsync(d) && (errno == EIO || errno == ENOSPC || errno == EDQUOT)) e = errno;
        close(d);
    }
    if (e) { seterrno(err, errlen, e); return -1; }
    return 0;
}

uint64_t fsops_mount_id_at(int dirfd) {
    struct statx x;
    return statx(dirfd, "", AT_EMPTY_PATH, STATX_MNT_ID, &x) || !(x.stx_mask & STATX_MNT_ID) ? 0 : x.stx_mnt_id;
}

uint64_t fsops_mount_id(const char *path) {
    char full[PATH_MAX * 2], line[4096 + 1024], mnt[4096];
    full_of(path, full, sizeof full);
    FILE *f = fopen("/proc/self/mountinfo", "re");
    if (!f) return 0;
    uint64_t best = 0;
    size_t len = 0;
    while (fgets(line, sizeof line, f)) {
        unsigned long long id;
        if (sscanf(line, "%llu %*s %*s %*s %4095s", &id, mnt) != 2) continue;
        unescape_mount(mnt);
        size_t l = strlen(mnt);
        if (l >= len && (l == 1 || fsprotect_under(full, mnt))) { best = id; len = l; }      /* the last one there is on top */
    }
    fclose(f);
    return best;
}

int fsops_name_too_long(const char *path) {
    if (!path) return 0;
    size_t len = strlen(path);
    while (len > 1 && path[len - 1] == '/') len--;
    size_t start = len;
    while (start > 0 && path[start - 1] != '/') start--;
    return len - start > 255;
}

int fsops_resolve_stat(const char *path, char *target, size_t n, int *down) {
    int d = 0;
    int r = fsops_resolve_target(path, target, n, NULL, 0, &d);
    if (down) *down = d;
    /* a share that didn't answer in time is down, not read-only: the read-only answer below would realpath() into it
     * (the wait fsops_share_down spares this thread) and tell Files the folder takes no changes (GitHub #491) */
    if (r != -1 || d) return r;
    /* outside the writable roots: the same answer, read-only, where reading is allowed
     * (its folder resolved, the last name kept, so a link is described, not followed) */
    char full[PATH_MAX * 2], rdir[PATH_MAX];
    full_of(path, full, sizeof full);
    size_t len = strlen(full);
    while (len > 1 && full[len - 1] == '/') full[--len] = 0;
    char *slash = strrchr(full, '/');
    const char *base = slash ? slash + 1 : "";
    if (slash && !strcmp(full, "/")) { if (fsops_readable("/")) { pathf(target, n, "/"); return 1; } }
    else if (slash && base[0] && strcmp(base, ".") && strcmp(base, "..")) {
        *slash = 0;
        if (realpath(full[0] ? full : "/", rdir) && fsops_readable(rdir) &&
            (size_t)snprintf(target, n, "%s%s%s", rdir, strcmp(rdir, "/") ? "/" : "", base) < n &&
            fsops_readable(target)) return 1;
    }
    return -1;
}

/* lord.fs.copy's source (never a move's): in the writable roots as fsops_resolve_target says (0, or -2 for a protected
 * one, which a copy may still read; -3 for the Passwords vault, which it may not; a folder that holds it is copied
 * without it, and the job says so), and outside them only a regular file where reading is allowed (1): what a Linux
 * app hands over in a drag or a copy, such as the message Thunderbird writes to /tmp for a drop (GitHub #188). Its
 * folder is resolved and its own name kept, so a link is refused, not followed; a folder outside the roots is refused
 * too, so a copy never walks into a mount below it that reading leaves out (/proc, /run). -1 refused. */
int fsops_resolve_copy_source(const char *path, char *out, size_t n, int *down) {
    int r = fsops_resolve_target(path, out, n, NULL, 0, down);
    if (r != -1 && fsops_secret(out)) { out[0] = 0; return -3; }
    if (r != -1 || (down && *down)) return r;
    struct stat st;
    if (fsops_resolve_stat(path, out, n, down) != 1 || lstat(out, &st) || !S_ISREG(st.st_mode)) return -1;
    return 1;
}

/* A folder Files shows with a lock: the system's permissions don't let this user open it, or it is one of the
 * pseudo-filesystems lord.fs doesn't read (fsops_readable). */
static int dir_locked(const char *path) {
    char real[PATH_MAX];
    if (!realpath(path, real) || !fsops_readable(real)) return 1;
    return access(real, R_OK | X_OK) != 0;
}

void fsops_user_name(uid_t u, char *out, size_t n) {
    struct passwd pw, *res = NULL;
    char buf[1024];
    if (!getpwuid_r(u, &pw, buf, sizeof buf, &res) && res) pathf(out, n, "%s", res->pw_name);
    else pathf(out, n, "?");
}

void fsops_group_name(gid_t g, char *out, size_t n) {
    struct group gr, *res = NULL;
    char buf[4096];
    if (!getgrgid_r(g, &gr, buf, sizeof buf, &res) && res) pathf(out, n, "%s", res->gr_name);
    else pathf(out, n, "?");
}

/* #85: the cloud and network mounts right inside dir (~/Cloud's accounts, a share mounted in the home folder), from
 * /proc/self/mounts: their root is the server's, and rclone holds a folder while it lists it from the provider, so a stat
 * of ~/Cloud/<account> waited for a provider that didn't answer, on the interface's thread when Files showed ~/Cloud.
 * They are listed as folders without touching them. names gets each one's last component; the count is returned. */
#define LIST_MOUNTS_MAX 32
static int remote_children(const char *dir, char names[][256]) {
    FILE *f = fopen("/proc/self/mounts", "re");
    if (!f) return 0;
    char line[4096], dev[1024], mnt[2048], ty[64];
    size_t dl = strlen(dir);
    while (dl > 0 && dir[dl - 1] == '/') dl--;          /* "/" is the empty prefix */
    int n = 0;
    while (n < LIST_MOUNTS_MAX && fgets(line, sizeof line, f)) {
        if (sscanf(line, "%1023s %2047s %63s", dev, mnt, ty) != 3 || !remote_type(ty)) continue;
        unescape_mount(mnt);
        if (strncmp(mnt, dir, dl) || mnt[dl] != '/') continue;
        const char *leaf = mnt + dl + 1;
        if (!leaf[0] || strchr(leaf, '/') || strlen(leaf) >= 256) continue;
        memcpy(names[n++], leaf, strlen(leaf) + 1);
    }
    fclose(f);
    return n;
}

int fsops_list(const char *dir, int max, FsListFn fn, void *ud) {
    DIR *d = opendir(dir);
    if (!d) return -1;
    static __thread char mounts[LIST_MOUNTS_MAX][256];
    int nm = remote_children(dir, mounts);
    int i = 0;
    struct dirent *e;
    while (i < max && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        int mounted = 0;
        for (int k = 0; k < nm && !mounted; k++) mounted = !strcmp(mounts[k], e->d_name);
        if (mounted) {
            FsEntry x;
            memset(&x, 0, sizeof x);
            x.name = e->d_name;
            x.dir = 1;
            x.mode = 0700;
            x.uid = getuid();
            x.gid = getgid();
            fn(ud, &x);
            i++;
            continue;
        }
        char fp[PATH_MAX * 2];
        struct stat st, lst;
        if (pathf(fp, sizeof fp, "%s/%s", dir, e->d_name) < 0) continue;
        int link = !lstat(fp, &lst) && S_ISLNK(lst.st_mode);
        if (stat(fp, &st)) { if (!link) continue; st = lst; }     /* broken link: shown anyway */
        FsEntry x;
        memset(&x, 0, sizeof x);
        x.name = e->d_name;
        x.link = link;
        x.dir = S_ISDIR(st.st_mode);
        x.locked = x.dir && dir_locked(fp);      /* a folder this user can't open (shown with a lock in This computer) */
        x.size = (double)st.st_size;
        x.disk = (double)st.st_blocks * 512;
        x.mtime = (double)st.st_mtime * 1000;
        x.atime = (double)st.st_atime * 1000;
        x.ctime = (double)st.st_ctime * 1000;
        x.mode = st.st_mode & 07777;
        x.uid = st.st_uid;
        x.gid = st.st_gid;
        fn(ud, &x);
        i++;
    }
    closedir(d);
    return i;
}

/* the marks a file from a Machines guest carries (vm/vmrecv.c): kept when Files copies it, so a copy is still one */
static const char *const MARKS[] = { "user.lordos.quarantine", "user.lordos.from", "user.lordos.machine", "user.xdg.origin.url" };
int fsops_copy_marks(int in, int out) {
    char v[256];
    ssize_t n = fgetxattr(in, MARKS[0], v, sizeof v);
    if (n <= 0) return 0;
    for (size_t i = 0; i < sizeof MARKS / sizeof *MARKS; i++) {
        n = fgetxattr(in, MARKS[i], v, sizeof v);
        if (n > 0 && fsetxattr(out, MARKS[i], v, (size_t)n, 0)) return -1;
    }
    return 0;
}

int fsops_marks_read(int fd, FsMarks *m) {
    memset(m, 0, sizeof *m);
    for (int i = 0; i < FS_MARKS; i++) {
        m->n[i] = fgetxattr(fd, MARKS[i], m->v[i], sizeof m->v[i]);
        if (m->n[i] >= 0) continue;
        int none = errno == ENODATA || errno == ENOTSUP || errno == EPERM;      /* EPERM: not a file or a folder */
        m->n[i] = 0;
        if (i || none) continue;                                                /* the others only say where from; one that is too long is left */
        if (errno != ERANGE) return -1;
        m->v[0][0] = '1'; m->n[0] = 1;                                          /* it is there, with something else in it */
    }
    return m->n[0] > 0 ? (m->on = 1) : 0;
}

static int marks_fd(int fd, const FsMarks *m) {
    for (int i = 0; i < FS_MARKS; i++) if (m->n[i] > 0 && fsetxattr(fd, MARKS[i], m->v[i], (size_t)m->n[i], 0)) return -1;
    return 0;
}

static int marks_walk(int dir, dev_t dev, const FsMarks *m, int depth) {
    if (depth > 80) { errno = ELOOP; return -1; }                               /* lord-doc makes 64 at most */
    if (marks_fd(dir, m)) return -1;
    int fd = openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC), r = 0;
    DIR *d = fd < 0 ? NULL : fdopendir(fd);
    if (!d) { if (fd >= 0) close(fd); return -1; }
    struct dirent *e;
    for (errno = 0; !r && (e = readdir(d)); errno = 0) {
        struct stat st;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (fstatat(dir, e->d_name, &st, AT_SYMLINK_NOFOLLOW)) { r = -1; break; }
        if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) continue;             /* a link has no mark, and what it leads to isn't the archive's */
        int f = openat(dir, e->d_name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
        if (f < 0 || fstat(f, &st)) r = -1;
        else if (st.st_dev != dev) { }
        else r = S_ISDIR(st.st_mode) ? marks_walk(f, dev, m, depth + 1) : marks_fd(f, m);
        int er = errno;
        if (f >= 0) close(f);
        errno = er;
        if (r) break;
    }
    int er = errno;
    if (!r && er) r = -1;                                                       /* the folder couldn't be read to its end */
    closedir(d);
    errno = er;
    return r;
}

int fsops_marks_set(int dir, const FsMarks *m) {
    struct stat st;
    if (!m->on) return 0;
    return fstat(dir, &st) ? -1 : marks_walk(dir, st.st_dev, m, 0);
}
int fsops_marks_one(int fd, const FsMarks *m) { return m->on ? marks_fd(fd, m) : 0; }

/* a mark's text shown as it is: printable, no control or bidi characters (anyone who can write the file can set it) */
static int mark_plain(const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7f) return 0;
        if (c == 0xe2 && i + 2 < n && (((unsigned char)s[i + 1] == 0x80 && ((unsigned char)s[i + 2] == 0x8e || (unsigned char)s[i + 2] == 0x8f ||
            ((unsigned char)s[i + 2] >= 0xaa && (unsigned char)s[i + 2] <= 0xae))) || ((unsigned char)s[i + 1] == 0x81 && (unsigned char)s[i + 2] >= 0xa6 && (unsigned char)s[i + 2] <= 0xa9))) return 0;
    }
    return 1;
}

int fsops_stat(const char *target, int writable_root, FsStat *o) {
    struct statx sx;
    memset(o, 0, sizeof *o);
    if (statx(AT_FDCWD, target, AT_SYMLINK_NOFOLLOW, STATX_BASIC_STATS | STATX_BTIME, &sx)) return -1;
    const char *base = strrchr(target, '/');
    pathf(o->name, sizeof o->name, "%s", base ? base + 1 : target);
    pathf(o->path, sizeof o->path, "%s", target);
    o->link = S_ISLNK(sx.stx_mode);
    struct stat st;
    o->dir = S_ISDIR(sx.stx_mode) || (o->link && !stat(target, &st) && S_ISDIR(st.st_mode));
    if (o->link) {
        ssize_t n = readlink(target, o->target, sizeof o->target - 1);
        if (n >= 0) { o->target[n] = 0; o->has_target = 1; }
    }
    o->mode = sx.stx_mode & 07777;
    o->size = (double)sx.stx_size;
    o->disk = (double)sx.stx_blocks * 512;
    if (!o->link && !o->dir) {
        char q[8];
        ssize_t qn = lgetxattr(target, "user.lordos.quarantine", q, sizeof q);
        o->quarantine = qn > 0;
        if (o->quarantine) {
            ssize_t fn = lgetxattr(target, "user.lordos.from", o->from, sizeof o->from - 1);
            o->from[fn > 0 ? fn : 0] = 0;
            if (fn > 0 && !mark_plain(o->from, (size_t)fn)) o->from[0] = 0;
        }
    }
    fsops_user_name(sx.stx_uid, o->user, sizeof o->user);
    fsops_group_name(sx.stx_gid, o->group, sizeof o->group);
#define TS(f) ((double)sx.f.tv_sec * 1000 + sx.f.tv_nsec / 1e6)
    o->mtime = TS(stx_mtime);
    o->atime = TS(stx_atime);
    o->ctime = TS(stx_ctime);
    o->has_btime = !!(sx.stx_mask & STATX_BTIME);
    if (o->has_btime) o->btime = TS(stx_btime);
#undef TS
    o->writable = writable_root && access(target, W_OK) == 0;
    return 0;
}
