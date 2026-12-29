/* fpfolders.c — folders a Flatpak app may change (fpfolders.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "fpfolders.h"
#include "fsops.h"
#include "fpak.h"
#include "fsops.h"
#include "sec/json.h"
#include "sec/pathcanon.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char cfg[PATH_MAX];

const char *fpf_reason(int e) {
    switch (e) {
        case FPF_OK: return "";
        case FPF_E_PATH: return "path";
        case FPF_E_NOTDIR: return "notdir";
        case FPF_E_OUTSIDE: return "outside";
        case FPF_E_ROOT: return "root";
        case FPF_E_HIDDEN: return "hidden";
        default: return "protected";
    }
}

/* the shape a listed folder must have whatever the disk says: canonical, absolute, not "/", no ':' nor control
 * character, shorter than PATH_MAX */
static int shape_ok(const char *p) {
    if (!p || p[0] != '/' || !p[1] || strlen(p) >= PATH_MAX || !path_canonical(p)) return 0;
    for (const unsigned char *q = (const unsigned char *)p; *q; q++) if (*q < 0x20 || *q == 0x7f || *q == ':') return 0;
    return 1;
}

static int is_mounts_root(const char *p) {
    static const char *const roots[] = { "/media/", "/run/media/", NULL };
    for (int i = 0; roots[i]; i++) {
        size_t n = strlen(roots[i]);
        if (!strncmp(p, roots[i], n) && p[n] && !strchr(p + n, '/')) return 1;
    }
    return 0;
}

int fpf_folder_ok(const char *path) {
    if (!shape_ok(path)) return FPF_E_PATH;
    char real[PATH_MAX];
    struct stat st;
    if (!fsfar_realpath(path, real)) return errno == ENOENT || errno == ENOTDIR ? FPF_E_NOTDIR : FPF_E_PATH;
    if (strcmp(real, path)) return FPF_E_PATH;                      /* a link on its way */
    if (fsfar_lstat(path, &st) || !S_ISDIR(st.st_mode)) return FPF_E_NOTDIR;
    if (!fsops_allowed(path)) return FPF_E_OUTSIDE;
    const char *home = fsops_home();
    if ((home && !strcmp(path, home)) || is_mounts_root(path)) return FPF_E_ROOT;
    for (const char *q = path; (q = strchr(q, '/')); q++) if (q[1] == '.') return FPF_E_HIDDEN;
    if (fsops_protected_resolved(path) || !apps_grant_ok(path)) return FPF_E_PROTECTED;
    return FPF_OK;
}

int fpf_init(const char *cfgdir) {
    if (!cfgdir || cfgdir[0] != '/' || snprintf(cfg, sizeof cfg, "%s", cfgdir) >= (int)sizeof cfg) { cfg[0] = 0; return -1; }
    return 0;
}

int fpf_start(void) {
    const char *h = fsops_home();
    char p[PATH_MAX], real[PATH_MAX];
    if (!h || !h[0]) h = getenv("HOME") && realpath(getenv("HOME"), real) ? real : NULL;
    if (!h || !h[0] || snprintf(p, sizeof p, "%s/.config/lordos", h) >= (int)sizeof p) return -1;
    return fpf_init(p);
}

/* ---- the list in memory ---- */

typedef struct {
    char id[FPAK_ID_MAX + 1];
    int nallow, nonly;
    char *allow[FPF_ALLOW_MAX];
    char *only[FPF_ONLY_MAX];
} FpfApp;
typedef struct {
    int n;
    FpfApp app[FPF_APPS_MAX];
} FpfList;

static void unload(FpfList *L) {
    for (int i = 0; L && i < L->n; i++) {
        for (int k = 0; k < L->app[i].nallow; k++) free(L->app[i].allow[k]);
        for (int k = 0; k < L->app[i].nonly; k++) free(L->app[i].only[k]);
    }
    free(L);
}

/* the folder of the list, opened with no link: a real folder of this user's, nobody else may write it */
static int cfg_fd(void) {
    if (!cfg[0] && fpf_start()) return -1;          /* never set (the launcher outside lord-server): the person's own */
    int fd = open(cfg, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (fd >= 0 && (fstat(fd, &st) || st.st_uid != geteuid() || (st.st_mode & 022))) { close(fd); fd = -1; }
    return fd;
}

/* 0 added or already there, -1 no room (or no memory, or a bad shape) */
static int add_path(char **list, int *n, int max, const char *p) {
    if (!shape_ok(p)) return -1;
    for (int i = 0; i < *n; i++) if (!strcmp(list[i], p)) return 0;
    if (*n >= max || !(list[*n] = strdup(p))) return -1;
    (*n)++;
    return 0;
}

/* the file, each field checked again: a wrong one is left out (fewer folders, never more). 0 read or missing (an empty
 * list), -1 can't be read (a link, not this user's, too large, not JSON): the caller writes nothing then */
static int load(FpfList *L) {
    memset(L, 0, sizeof *L);
    int dfd = cfg_fd();
    if (dfd < 0) return errno == ENOENT ? 0 : -1;
    int fd = openat(dfd, FPF_FILE, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    close(dfd);
    if (fd < 0) return errno == ENOENT ? 0 : -1;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 022) ||
        st.st_size > (off_t)FPF_TEXT_MAX) {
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
    const JVal *apps = json_get(d.root, "apps");
    for (const JVal *a = apps && apps->type == J_OBJ ? apps->kid : NULL; a && L->n < FPF_APPS_MAX; a = a->next) {
        if (!a->key || !fpak_id_ok(a->key) || a->type != J_OBJ) continue;
        FpfApp *x = &L->app[L->n];
        memset(x, 0, sizeof *x);
        snprintf(x->id, sizeof x->id, "%s", a->key);
        const JVal *al = json_get(a, "allow"), *on = json_get(a, "only");
        for (const JVal *v = al && al->type == J_ARR ? al->kid : NULL; v; v = v->next)
            if (v->type == J_STR && strlen(v->str) == v->len) (void)add_path(x->allow, &x->nallow, FPF_ALLOW_MAX, v->str);
        for (const JVal *v = on && on->type == J_ARR ? on->kid : NULL; v; v = v->next)
            if (v->type == J_STR && strlen(v->str) == v->len) (void)add_path(x->only, &x->nonly, FPF_ONLY_MAX, v->str);
        if (x->nallow || x->nonly) L->n++;
    }
    json_free(&d);
    return 0;
}

static FpfApp *find(FpfList *L, const char *id, int make) {
    for (int i = 0; i < L->n; i++) if (!strcmp(L->app[i].id, id)) return &L->app[i];
    if (!make || L->n >= FPF_APPS_MAX) return NULL;
    FpfApp *x = &L->app[L->n++];
    memset(x, 0, sizeof *x);
    snprintf(x->id, sizeof x->id, "%s", id);
    return x;
}

static int drop(char **list, int *n, const char *p) {
    for (int i = 0; i < *n; i++)
        if (!strcmp(list[i], p)) {
            free(list[i]);
            memmove(&list[i], &list[i + 1], (size_t)(*n - i - 1) * sizeof list[0]);
            (*n)--;
            return 1;
        }
    return 0;
}

/* grows as needed; a quoted path takes at most 6 bytes per byte (\u00XX) */
typedef struct { char *s; size_t n, cap; int bad; } Buf;
static void put(Buf *b, const char *s, size_t l) {
    if (b->bad) return;
    if (b->n + l + 1 > b->cap) {
        size_t c = b->cap ? b->cap : 4096;
        while (c < b->n + l + 1) c *= 2;
        char *t = realloc(b->s, c);
        if (!t) { b->bad = 1; return; }
        b->s = t;
        b->cap = c;
    }
    memcpy(b->s + b->n, s, l);
    b->n += l;
    b->s[b->n] = 0;
}
static void puts_(Buf *b, const char *s) { put(b, s, strlen(s)); }
static void putq(Buf *b, const char *s) {
    size_t cap = strlen(s) * 6 + 3;
    char *q = malloc(cap);
    if (!q) { b->bad = 1; return; }
    size_t l = json_quote(q, cap, s);
    put(b, q, l);
    free(q);
}

static void emit(Buf *b, const FpfList *L, int with_ok) {
    puts_(b, with_ok ? "{\"apps\":{" : "{\"version\":1,\"apps\":{");
    int first = 1;
    for (int i = 0; i < L->n; i++) {
        const FpfApp *x = &L->app[i];
        if (!x->nallow && !x->nonly) continue;
        if (!first) puts_(b, ",");
        first = 0;
        putq(b, x->id);
        puts_(b, ":{\"allow\":[");
        for (int k = 0; k < x->nallow; k++) {
            if (k) puts_(b, ",");
            if (with_ok) { puts_(b, "{\"path\":"); putq(b, x->allow[k]); puts_(b, fpf_folder_ok(x->allow[k]) ? ",\"ok\":false}" : ",\"ok\":true}"); }
            else putq(b, x->allow[k]);
        }
        puts_(b, "],\"only\":[");
        for (int k = 0; k < x->nonly; k++) { if (k) puts_(b, ","); putq(b, x->only[k]); }
        puts_(b, "]}");
    }
    puts_(b, "}}\n");
}

/* the whole file again: a new file next to it (O_EXCL: a leftover or a link in its place is removed first, as a name),
 * written, fsync'd, renamed over the old one, the folder fsync'd */
static int save(const FpfList *L) {
    Buf b = { 0 };
    emit(&b, L, 0);
    if (b.bad || !b.s) { free(b.s); return -1; }
    if (!cfg[0]) fpf_start();
    if (cfg[0]) mkdir(cfg, 0700);
    int dfd = cfg_fd();
    if (dfd < 0) { free(b.s); return -1; }
    static const char tmp[] = FPF_FILE ".tmp";
    unlinkat(dfd, tmp, 0);
    int fd = openat(dfd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    int bad = fd < 0;
    size_t off = 0;
    while (!bad && off < b.n) {
        ssize_t w = write(fd, b.s + off, b.n - off);
        if (w <= 0) bad = 1; else off += (size_t)w;
    }
    if (fd >= 0) { bad |= fsync(fd) != 0; bad |= close(fd) != 0; }
    if (!bad) bad = renameat(dfd, tmp, dfd, FPF_FILE) != 0;
    if (bad) unlinkat(dfd, tmp, 0); else fsync(dfd);
    close(dfd);
    free(b.s);
    return bad ? -1 : 0;
}

int fpf_list(const char *id, char (*out)[PATH_MAX], int max, int live) {
    if (!id || !fpak_id_ok(id) || !out || max <= 0) return 0;
    FpfList *L = calloc(1, sizeof *L);
    if (!L || load(L)) { unload(L); return 0; }
    FpfApp *x = find(L, id, 0);
    int n = 0;
    for (int i = 0; x && i < x->nallow && n < max; i++) {
        int e = live ? fpf_folder_ok(x->allow[i]) : FPF_OK;
        if (e) {
            fprintf(stderr, "fpfolders: %s: a listed folder is skipped (%s): %s\n", id, fpf_reason(e), x->allow[i]);
            continue;
        }
        snprintf(out[n++], PATH_MAX, "%s", x->allow[i]);
    }
    unload(L);
    return n;
}

int fpf_state(const char *id, const char *folder) {
    if (!id || !fpak_id_ok(id) || !shape_ok(folder)) return FPF_S_ASK;
    FpfList *L = calloc(1, sizeof *L);
    if (!L || load(L)) { unload(L); return FPF_S_ASK; }
    FpfApp *x = find(L, id, 0);
    int s = FPF_S_ASK;
    for (int i = 0; x && i < x->nallow; i++) if (!strcmp(x->allow[i], folder)) s = FPF_S_ALLOWED;
    for (int i = 0; x && s == FPF_S_ASK && i < x->nonly; i++) if (!strcmp(x->only[i], folder)) s = FPF_S_ONLY;
    unload(L);
    return s;
}

/* op 0 allow, 1 revoke, 2 only on, 3 only off */
static int change(const char *id, const char *folder, int op) {
    if (!id || !fpak_id_ok(id) || !shape_ok(folder)) return -1;
    if (op == 0 || op == 2) {
        int e = fpf_folder_ok(folder);
        if (e) return e;
    }
    FpfList *L = calloc(1, sizeof *L);
    if (!L || load(L)) { unload(L); return -1; }
    FpfApp *x = find(L, id, op == 0 || op == 2);
    int r = -1, changed = 0;
    if (x) {
        switch (op) {
            case 0: {
                int had = 0;
                for (int i = 0; i < x->nallow; i++) if (!strcmp(x->allow[i], folder)) had = 1;
                r = had ? 0 : add_path(x->allow, &x->nallow, FPF_ALLOW_MAX, folder);
                if (!r) changed = drop(x->only, &x->nonly, folder) || !had;
                break;
            }
            case 1: changed = drop(x->allow, &x->nallow, folder); r = 0; break;
            case 2:
                changed = drop(x->allow, &x->nallow, folder);
                r = 0;
                int has = 0;
                for (int i = 0; i < x->nonly; i++) if (!strcmp(x->only[i], folder)) has = 1;
                if (!has) {
                    /* full: the oldest answer goes (it is only asked again) */
                    if (x->nonly >= FPF_ONLY_MAX) drop(x->only, &x->nonly, x->only[0]);
                    r = add_path(x->only, &x->nonly, FPF_ONLY_MAX, folder);
                    changed = !r;
                }
                break;
            default: changed = drop(x->only, &x->nonly, folder); r = 0; break;
        }
    } else if (op == 1 || op == 3) r = 0;           /* nothing listed: nothing to take away */
    if (!r && changed && save(L)) r = -1;
    if (!r && changed) {
        static const char *const what[] = { "may now change", "may no longer change", "opens only single files (lent copies) from",
                                            "will be asked again about" };
        fprintf(stderr, "fpfolders: %s %s %s (the person's answer)\n", id, what[op], folder);
    }
    unload(L);
    return r;
}

int fpf_allow(const char *id, const char *folder) { return change(id, folder, 0); }
int fpf_revoke(const char *id, const char *folder) { return change(id, folder, 1); }
int fpf_only(const char *id, const char *folder, int on) { return change(id, folder, on ? 2 : 3); }

int fpf_json(char *out, size_t n) {
    if (!out || !n) return -1;
    FpfList *L = calloc(1, sizeof *L);
    if (!L) return -1;
    if (load(L)) { unload(L); L = calloc(1, sizeof *L); if (!L) return -1; }
    Buf b = { 0 };
    emit(&b, L, 1);
    unload(L);
    int r = -1;
    if (!b.bad && b.s && b.n < n) { memcpy(out, b.s, b.n + 1); r = (int)b.n; }
    free(b.s);
    return r;
}
