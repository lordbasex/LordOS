/* xferwrite.c — whether a machine may write into its own transfer folder (xferwrite.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "xferwrite.h"
#include "../sec/json.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/random.h>
#include <unistd.h>

static char cfg[PATH_MAX];

int xw_init(const char *cfgdir) {
    if (!cfgdir || cfgdir[0] != '/' || snprintf(cfg, sizeof cfg, "%s", cfgdir) >= (int)sizeof cfg) { cfg[0] = 0; return -1; }
    return 0;
}

/* ~/.config/lordos of this account: $HOME as lord-server and lord-vm have it (the person's own environment), else the
 * password database's home */
static int cfg_default(void) {
    const char *h = getenv("HOME");
    if (!h || h[0] != '/') { struct passwd *pw = getpwuid(geteuid()); h = pw ? pw->pw_dir : NULL; }
    char p[PATH_MAX];
    if (!h || h[0] != '/' || snprintf(p, sizeof p, "%s/.config/lordos", h) >= (int)sizeof p) return -1;
    return xw_init(p);
}

const char *xw_name(int s) { return s == XW_WRITE ? "write" : s == XW_READ ? "read" : "ask"; }
int xw_parse(const char *s) {
    if (!s) return -1;
    if (!strcmp(s, "write")) return XW_WRITE;
    if (!strcmp(s, "read")) return XW_READ;
    if (!strcmp(s, "ask")) return XW_ASK;
    return -1;
}

/* a machine's id as machine.json has it (vm_uuid_valid's rules: lower-case hex, dashes at 8, 13, 18, 23) */
static int id_ok(const char *s) {
    if (!s || strlen(s) != 36) return 0;
    for (int i = 0; i < 36; i++) {
        char c = s[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (c != '-') return 0; }
        else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0;
    }
    return 1;
}

/* a machine folder on this computer: what no import can bring along (xferwrite.h). nonce: XW_NONCE_FILE's 64 hex
 * digits, "" when it isn't there (or isn't one) */
typedef struct { char dir[PATH_MAX]; char dev[24], ino[24], nonce[65]; } XwFolder;
typedef struct { char id[37]; XwFolder f; int state; } XwEntry;
typedef struct { int n; XwEntry e[XW_MAX]; } XwList;

static int hex64(const char *s) {
    if (!s || strlen(s) != 64) return 0;
    for (int i = 0; i < 64; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return 1;
}

/* the folder's nonce file, read through the folder's descriptor without following a link: a regular file of this
 * account, nobody else may write it, exactly 64 hex digits */
static void nonce_read(int dfd, char out[65]) {
    out[0] = 0;
    int fd = openat(dfd, XW_NONCE_FILE, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return;
    struct stat st;
    char b[65];
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() && !(st.st_mode & 022) && st.st_size == 64 &&
        read(fd, b, 64) == 64) {
        b[64] = 0;
        if (hex64(b)) memcpy(out, b, 65);
    }
    close(fd);
}

/* a new random nonce in the folder (a new 0600 file, O_EXCL|O_NOFOLLOW, fsync, rename over the old one) */
static int nonce_make(int dfd, char out[65]) {
    unsigned char r[32];
    if (getrandom(r, sizeof r, 0) != (ssize_t)sizeof r) return -1;
    for (int i = 0; i < 32; i++) snprintf(out + 2 * i, 3, "%02x", r[i]);
    static const char tmp[] = XW_NONCE_FILE ".tmp";
    unlinkat(dfd, tmp, 0);
    int fd = openat(dfd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    int bad = write(fd, out, 64) != 64;
    bad |= fsync(fd) != 0;
    bad |= close(fd) != 0;
    if (!bad) bad = renameat(dfd, tmp, dfd, XW_NONCE_FILE) != 0;
    if (bad) { unlinkat(dfd, tmp, 0); out[0] = 0; return -1; }
    return 0;
}

/* dir: absolute, canonical (realpath gives it back unchanged: no link on its way), a real folder of this account.
 * make: give it a nonce when it has none (the person's answer) */
static int folder_of(const char *dir, XwFolder *f, int make) {
    memset(f, 0, sizeof *f);
    char real[PATH_MAX];
    if (!dir || dir[0] != '/' || strlen(dir) >= PATH_MAX || !realpath(dir, real) || strcmp(real, dir)) return -1;
    int dfd = open(dir, O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (dfd < 0) return -1;
    if (fstat(dfd, &st) || !S_ISDIR(st.st_mode) || st.st_uid != geteuid()) { close(dfd); return -1; }
    snprintf(f->dir, sizeof f->dir, "%s", dir);
    snprintf(f->dev, sizeof f->dev, "%llu", (unsigned long long)st.st_dev);
    snprintf(f->ino, sizeof f->ino, "%llu", (unsigned long long)st.st_ino);
    nonce_read(dfd, f->nonce);
    int r = 0;
    if (!f->nonce[0] && make) r = nonce_make(dfd, f->nonce);
    close(dfd);
    return r;
}

/* the same folder: device, inode and the nonce it holds (a folder without one is never anyone's) */
static int same_folder(const XwFolder *a, const XwFolder *b) {
    return a->nonce[0] && b->nonce[0] && !strcmp(a->dev, b->dev) && !strcmp(a->ino, b->ino) && !strcmp(a->nonce, b->nonce);
}

static int digits(const char *s, size_t max, int dot) {
    size_t n = s ? strlen(s) : 0;
    if (!n || n >= max) return 0;
    int dots = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '.' && dot && !dots && i && i + 1 < n) { dots++; continue; }
        if (s[i] < '0' || s[i] > '9') return 0;
    }
    return 1;
}

/* the folder of the list, opened with no link: a real folder of this user's, nobody else may write it */
static int cfg_fd(void) {
    if (!cfg[0] && cfg_default()) { errno = ENOENT; return -1; }
    int fd = open(cfg, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (fd >= 0 && (fstat(fd, &st) || st.st_uid != geteuid() || (st.st_mode & 022))) { close(fd); errno = EPERM; fd = -1; }
    return fd;
}

/* 0 read, or missing (an empty list); -1 can't be read (a link, not this user's, writable by others, too large, not
 * JSON): nothing is written over it then. A wrong entry is left out (fewer machines may write, never more) */
static int load(XwList *L) {
    memset(L, 0, sizeof *L);
    int dfd = cfg_fd();
    if (dfd < 0) return errno == ENOENT ? 0 : -1;
    int fd = openat(dfd, XW_FILE, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    close(dfd);
    if (fd < 0) return errno == ENOENT ? 0 : -1;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 022) || st.st_size > (off_t)XW_TEXT_MAX) {
        close(fd);
        return -1;
    }
    char *text = malloc((size_t)st.st_size + 1);
    size_t got = 0;
    while (text && got < (size_t)st.st_size) {
        ssize_t r = read(fd, text + got, (size_t)st.st_size - got);
        if (r <= 0) break;
        got += (size_t)r;
    }
    close(fd);
    if (!text) return -1;
    JDoc d;
    int bad = json_parse(text, got, &d, NULL, 0);
    free(text);
    if (bad) return -1;
    const JVal *v = json_get(d.root, "version"), *ms = json_get(d.root, "machines");
    if (!v || v->type != J_NUM || v->num != 3 || !ms || ms->type != J_ARR) { json_free(&d); return -1; }
    for (const JVal *m = ms->kid; m && L->n < XW_MAX; m = m->next) {
        if (m->type != J_OBJ) continue;
        const char *id = json_str(m, "id"), *dir = json_str(m, "dir"), *dev = json_str(m, "dev"), *ino = json_str(m, "ino"),
                   *nonce = json_str(m, "nonce"), *st = json_str(m, "state");
        int s = xw_parse(st);
        if (!id_ok(id) || !dir || dir[0] != '/' || strlen(dir) >= PATH_MAX || !digits(dev, 24, 0) || !digits(ino, 24, 0) ||
            !hex64(nonce) || (s != XW_READ && s != XW_WRITE)) continue;
        XwEntry *e = &L->e[L->n];
        memset(e, 0, sizeof *e);
        memcpy(e->id, id, 37);
        snprintf(e->f.dir, sizeof e->f.dir, "%s", dir);
        snprintf(e->f.dev, sizeof e->f.dev, "%s", dev);
        snprintf(e->f.ino, sizeof e->f.ino, "%s", ino);
        memcpy(e->f.nonce, nonce, 65);
        e->state = s;
        /* the same machine and folder twice: the safer answer */
        int dup = 0;
        for (int i = 0; i < L->n; i++) if (!strcmp(L->e[i].id, id) && same_folder(&L->e[i].f, &e->f)) { L->e[i].state = XW_READ; dup = 1; }
        if (!dup) L->n++;
    }
    json_free(&d);
    return 0;
}

/* the whole file again: a new file next to it (O_EXCL: a leftover or a link in its place is removed first, as a name),
 * written, fsync'd, renamed over the old one, the folder fsync'd */
static int save(XwList *L) {
    size_t cap = 64, qcap = PATH_MAX * 6 + 3;
    for (int i = 0; i < L->n; i++) cap += strlen(L->e[i].f.dir) * 6 + 256;
    char *b = malloc(cap), *q = malloc(qcap);
    if (!b || !q) { free(b); free(q); return -1; }
    size_t n;
again:
    n = (size_t)snprintf(b, cap, "{\"version\":3,\"machines\":[");
    for (int i = 0; i < L->n && n < cap; i++) {
        const XwEntry *e = &L->e[i];
        json_quote(q, PATH_MAX * 6 + 3, e->f.dir);
        n += (size_t)snprintf(b + n, cap - n, "%s{\"id\":\"%s\",\"dir\":%s,\"dev\":\"%s\",\"ino\":\"%s\",\"nonce\":\"%s\",\"state\":\"%s\"}",
                              i ? "," : "", e->id, q, e->f.dev, e->f.ino, e->f.nonce, xw_name(e->state));
    }
    if (n < cap) n += (size_t)snprintf(b + n, cap - n, "]}\n");
    if (n >= cap) { free(b); free(q); return -1; }
    /* never a list too large to be read back: the oldest answers are forgotten first */
    if (n > XW_TEXT_MAX && L->n > 0) { memmove(&L->e[0], &L->e[1], (size_t)(L->n - 1) * sizeof L->e[0]); L->n--; goto again; }
    free(q);
    if (!cfg[0]) cfg_default();
    if (cfg[0]) mkdir(cfg, 0700);
    int dfd = cfg_fd();
    if (dfd < 0) { free(b); return -1; }
    static const char tmp[] = XW_FILE ".tmp";
    unlinkat(dfd, tmp, 0);
    int fd = openat(dfd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    int bad = fd < 0;
    size_t off = 0;
    while (!bad && off < n) {
        ssize_t w = write(fd, b + off, n - off);
        if (w <= 0) bad = 1; else off += (size_t)w;
    }
    if (fd >= 0) { bad |= fsync(fd) != 0; bad |= close(fd) != 0; }
    if (!bad) bad = renameat(dfd, tmp, dfd, XW_FILE) != 0;
    if (bad) unlinkat(dfd, tmp, 0); else fsync(dfd);
    close(dfd);
    free(b);
    return bad ? -1 : 0;
}

int xw_state(const char *id, const char *dir) {
    XwFolder f;
    if (!id_ok(id) || folder_of(dir, &f, 0)) return XW_ASK;
    XwList *L = malloc(sizeof *L);
    if (!L || load(L)) { free(L); return XW_ASK; }
    int s = XW_ASK;
    for (int i = 0; i < L->n; i++) if (!strcmp(L->e[i].id, id) && same_folder(&L->e[i].f, &f)) s = L->e[i].state;
    free(L);
    return s;
}

int xw_set(const char *id, const char *dir, int state) {
    XwFolder f;
    if (!id_ok(id) || (state != XW_ASK && state != XW_READ && state != XW_WRITE) || folder_of(dir, &f, state != XW_ASK) || (state != XW_ASK && state != XW_READ && state != XW_WRITE)) return -1;
    XwList *L = malloc(sizeof *L);
    if (!L || load(L)) { free(L); return -1; }
    int at = -1;
    for (int i = 0; i < L->n; i++) if (!strcmp(L->e[i].id, id) && same_folder(&L->e[i].f, &f)) at = i;
    int was = at >= 0 ? L->e[at].state : XW_ASK;
    if (was == state) { free(L); return 0; }
    if (at >= 0) {
        /* taken out; put back at the end (the newest) unless forgotten */
        memmove(&L->e[at], &L->e[at + 1], (size_t)(L->n - at - 1) * sizeof L->e[0]);
        L->n--;
    }
    if (state != XW_ASK) {
        /* full: the oldest answer is forgotten (that machine is asked again), never a write kept by mistake */
        if (L->n >= XW_MAX) { memmove(&L->e[0], &L->e[1], (size_t)(L->n - 1) * sizeof L->e[0]); L->n--; }
        XwEntry *e = &L->e[L->n++];
        memset(e, 0, sizeof *e);
        memcpy(e->id, id, 37);
        e->f = f;
        e->state = state;
    }
    int r = save(L);
    free(L);
    if (!r) fprintf(stderr, "vm: transfer folder of machine %s (%s): %s (was %s; the person's answer)\n", id, f.dir, xw_name(state), xw_name(was));
    return r;
}
