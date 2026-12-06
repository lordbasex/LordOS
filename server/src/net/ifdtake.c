/* ifdtake.c — ifupdown's configuration for one interface: read, commented out and back (ifdtake.h; issue #350). */
#include "ifdtake.h"
#include "netpriv.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define MARK_FMT  "# LordOS (net-manage %s): "
#define WROTE_FMT "# LordOS (net-manage %s) wrote the next line"

/* ---- text ---- */

typedef struct { char *p; size_t len, cap; int oom; } Out;

static void out_add(Out *o, const char *s, size_t n) {
    if (o->oom) return;
    if (o->len + n + 1 > o->cap) {
        size_t c = o->cap ? o->cap : 1024;
        while (c < o->len + n + 1) c *= 2;
        char *q = realloc(o->p, c);
        if (!q) { o->oom = 1; return; }
        o->p = q;
        o->cap = c;
    }
    memcpy(o->p + o->len, s, n);
    o->len += n;
    o->p[o->len] = 0;
}
static void out_str(Out *o, const char *s) { out_add(o, s, strlen(s)); }

#define MAXW 32
typedef struct { const char *s; size_t n; } Word;

/* the words of one line (without its newline); 0 for a blank line or a comment */
static int words(const char *l, size_t len, Word *w, int max) {
    size_t i = 0;
    int k = 0;
    while (i < len && (l[i] == ' ' || l[i] == '\t')) i++;
    if (i == len || l[i] == '#') return 0;
    while (i < len && k < max) {
        size_t a = i;
        while (i < len && l[i] != ' ' && l[i] != '\t' && l[i] != '\r') i++;
        if (i > a) { w[k].s = l + a; w[k].n = i - a; k++; }
        while (i < len && (l[i] == ' ' || l[i] == '\t' || l[i] == '\r')) i++;
    }
    return k;
}

static int weq(Word w, const char *s) { return w.n == strlen(s) && !memcmp(w.s, s, w.n); }

/* the interface or one of its aliases (<if>:<n>) */
static int wours(Word w, const char *ifname) {
    size_t n = strlen(ifname);
    return w.n >= n && !memcmp(w.s, ifname, n) && (w.n == n || w.s[n] == ':');
}

/* a line that starts a stanza of its own (interfaces(5)); any other line is an option of the stanza above it */
static int stanza_word(Word w) {
    return weq(w, "iface") || weq(w, "mapping") || weq(w, "auto") || (w.n > 6 && !memcmp(w.s, "allow-", 6)) ||
           weq(w, "source") || weq(w, "source-directory") || weq(w, "rename") || weq(w, "no-auto-down") ||
           weq(w, "no-scripts") || weq(w, "template");
}

/* a line that lists interfaces after its first word */
static int list_word(Word w) {
    return weq(w, "auto") || (w.n > 6 && !memcmp(w.s, "allow-", 6)) || weq(w, "no-auto-down") || weq(w, "no-scripts");
}

/* "rename a=b": either side */
static int rename_names(const Word *w, int k, const char *ifname) {
    for (int i = 1; i < k; i++) {
        const char *eq = memchr(w[i].s, '=', w[i].n);
        Word a = { w[i].s, eq ? (size_t)(eq - w[i].s) : w[i].n };
        Word b = { eq ? eq + 1 : w[i].s, eq ? w[i].n - (size_t)(eq - w[i].s) - 1 : 0 };
        if (wours(a, ifname) || (eq && wours(b, ifname))) return 1;
    }
    return 0;
}

/* what one line says about ifname: 0 nothing, 1 it names it (iface, a list), 2 a mapping or rename that names it */
static int line_names(const Word *w, int k, const char *ifname) {
    if (k < 2) return 0;
    if (weq(w[0], "iface")) return wours(w[1], ifname);
    if (weq(w[0], "mapping")) { for (int i = 1; i < k; i++) if (wours(w[i], ifname)) return 2; return 0; }
    if (weq(w[0], "rename")) return rename_names(w, k, ifname) ? 2 : 0;
    if (list_word(w[0])) { for (int i = 1; i < k; i++) if (wours(w[i], ifname)) return 1; }
    return 0;
}

int ifd_text_names(const char *text, const char *ifname) {
    if (!text || !ifname || !valid_ifname(ifname)) return 0;
    for (const char *l = text; *l;) {
        const char *e = strchr(l, '\n');
        size_t len = e ? (size_t)(e - l) : strlen(l);
        Word w[MAXW];
        int k = words(l, len, w, MAXW);
        if (line_names(w, k, ifname)) return 1;
        l = e ? e + 1 : l + len;
    }
    return 0;
}

/* a line continuation: the last character before the newline (and a CR) is a backslash, outside a comment */
static int continued(const char *l, size_t len) {
    while (len && (l[len - 1] == '\r' || l[len - 1] == ' ' || l[len - 1] == '\t')) len--;
    size_t i = 0;
    while (i < len && (l[i] == ' ' || l[i] == '\t')) i++;
    return len && i < len && l[i] != '#' && l[len - 1] == '\\';
}

int ifd_disable_text(const char *text, const char *ifname, char **out, int *changed) {
    *out = NULL;
    *changed = 0;
    if (!text || !ifname || !valid_ifname(ifname)) return IFD_E_NAME;
    char mark[64], wrote[80];
    snprintf(mark, sizeof mark, MARK_FMT, ifname);
    snprintf(wrote, sizeof wrote, WROTE_FMT, ifname);
    Out o = {0};
    if (!ifd_text_names(text, ifname)) {
        out_str(&o, "");
        out_str(&o, text);
        if (o.oom) { free(o.p); return IFD_E_NOMEM; }
        *out = o.p;
        return IFD_OK;
    }
    /* what can't be edited safely is left to the person, whole */
    for (const char *l = text; *l;) {
        const char *e = strchr(l, '\n');
        size_t len = e ? (size_t)(e - l) : strlen(l);
        Word w[MAXW];
        int k = words(l, len, w, MAXW);
        if (continued(l, len) || line_names(w, k, ifname) == 2 || k == MAXW) return IFD_E_COMPLEX;
        l = e ? e + 1 : l + len;
    }
    int in_ours = 0, n = 0;
    for (const char *l = text; *l;) {
        const char *e = strchr(l, '\n');
        size_t len = e ? (size_t)(e - l) : strlen(l);
        Word w[MAXW];
        int k = words(l, len, w, MAXW);
        if (k && stanza_word(w[0])) in_ours = 0;
        if (k && weq(w[0], "iface") && k >= 2 && wours(w[1], ifname)) in_ours = 1;
        if (k && (in_ours || (list_word(w[0]) && line_names(w, k, ifname)))) {
            out_str(&o, mark);
            out_add(&o, l, len);
            out_str(&o, "\n");
            n++;
            if (!in_ours) {                         /* a list: written again without the interface, if others remain */
                Out rest = {0};
                int others = 0;
                out_add(&rest, w[0].s, w[0].n);
                for (int i = 1; i < k; i++)
                    if (!wours(w[i], ifname)) { out_str(&rest, " "); out_add(&rest, w[i].s, w[i].n); others++; }
                if (rest.oom) o.oom = 1;
                else if (others) { out_str(&o, wrote); out_str(&o, "\n"); out_str(&o, rest.p); out_str(&o, "\n"); }
                free(rest.p);
            }
        } else {
            out_add(&o, l, len);
            if (e) out_str(&o, "\n");
        }
        l = e ? e + 1 : l + len;
    }
    if (o.oom) { free(o.p); return IFD_E_NOMEM; }
    if (!o.p) out_str(&o, "");
    *out = o.p;
    *changed = n;
    return IFD_OK;
}

int ifd_restore_text(const char *text, const char *ifname, char **out, int *changed) {
    *out = NULL;
    *changed = 0;
    if (!text || !ifname || !valid_ifname(ifname)) return IFD_E_NAME;
    char mark[64], wrote[80];
    snprintf(mark, sizeof mark, MARK_FMT, ifname);
    snprintf(wrote, sizeof wrote, WROTE_FMT, ifname);
    size_t ml = strlen(mark), wl = strlen(wrote);
    Out o = {0};
    int n = 0;
    out_str(&o, "");
    for (const char *l = text; *l;) {
        const char *e = strchr(l, '\n');
        size_t len = e ? (size_t)(e - l) : strlen(l);
        size_t tl = len && l[len - 1] == '\r' ? len - 1 : len;
        if (tl == wl && !memcmp(l, wrote, wl)) {
            /* our line and the one we wrote after it */
            n++;
            l = e ? e + 1 : l + len;
            const char *e2 = strchr(l, '\n');
            if (*l && !(strlen(l) >= ml && !memcmp(l, mark, ml))) l = e2 ? e2 + 1 : l + strlen(l);
            continue;
        }
        if (len >= ml && !memcmp(l, mark, ml)) { out_add(&o, l + ml, len - ml); n++; }
        else out_add(&o, l, len);
        if (e) out_str(&o, "\n");
        l = e ? e + 1 : l + len;
    }
    if (o.oom) { free(o.p); return IFD_E_NOMEM; }
    *out = o.p;
    *changed = n;
    return IFD_OK;
}

/* ---- files ---- */

/* a folder that is the caller's alone: a real folder (never a link), owned by the caller, writable by nobody else */
static int dir_ok(int fd) {
    struct stat st;
    return fd >= 0 && fstat(fd, &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == geteuid() && !(st.st_mode & (S_IWGRP | S_IWOTH));
}

/* The folder of a system path ("/etc/network/interfaces.d/x" → its folder), opened from root part by part without
 * following a link; every part checked when strict. Puts the file's own name in base. The fd, or -1. */
static int open_parent(const char *root, const char *path, int strict, char *base, size_t bn) {
    const char *slash = strrchr(path, '/');
    if (!slash || path[0] != '/' || !slash[1] || strlen(slash + 1) >= bn) return -1;
    snprintf(base, bn, "%s", slash + 1);
    int d = open(root && *root ? root : "/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (d < 0 || (strict && !dir_ok(d))) { if (d >= 0) close(d); return -1; }
    const char *p = path + 1;
    while (p < slash) {
        const char *q = memchr(p, '/', (size_t)(slash - p));
        size_t n = q ? (size_t)(q - p) : (size_t)(slash - p);
        char part[NAME_MAX + 1];
        if (!n || n > NAME_MAX) { close(d); return -1; }
        memcpy(part, p, n);
        part[n] = 0;
        int nd = openat(d, part, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        close(d);
        if (nd < 0 || (strict && !dir_ok(nd))) { if (nd >= 0) close(nd); return -1; }
        d = nd;
        p += n + 1;
    }
    return d;
}

/* Reads one of the files (never through a link). *st gets what it is. Returns the text (malloc) or NULL with *err
 * set: 0 it isn't there, IFD_E_FILE, IFD_E_IO. */
static char *read_at(int d, const char *base, struct stat *st, int *err) {
    *err = 0;
    int fd = openat(d, base, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) { *err = errno == ENOENT ? 0 : errno == ELOOP ? IFD_E_FILE : IFD_E_IO; return NULL; }
    if (fstat(fd, st) || !S_ISREG(st->st_mode) || st->st_size > IFD_MAX_SIZE) { close(fd); *err = IFD_E_FILE; return NULL; }
    char *t = malloc((size_t)st->st_size + 1);
    size_t n = 0;
    ssize_t r = 0;
    while (t && n < (size_t)st->st_size && (r = read(fd, t + n, (size_t)st->st_size - n)) > 0) n += (size_t)r;
    close(fd);
    if (!t || r < 0) { free(t); *err = t ? IFD_E_IO : IFD_E_NOMEM; return NULL; }
    t[n] = 0;
    if (strlen(t) != n) { free(t); *err = IFD_E_FILE; return NULL; }       /* a NUL byte: not a text file */
    return t;
}

static char *read_path(const char *root, const char *path, struct stat *st, int *err) {
    char base[NAME_MAX + 1];
    int d = open_parent(root, path, 0, base, sizeof base);
    if (d < 0) { *err = 0; return NULL; }
    char *t = read_at(d, base, st, err);
    close(d);
    return t;
}

/* a file ifupdown's run-parts style source-directory reads: letters, digits, - and _ only */
static int partsname(const char *s) {
    if (!*s) return 0;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-' || *s == '_')) return 0;
    return 1;
}

static int cmpstr(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

static int add_file(char out[][IFD_PATH_MAX], int n, int max, const char *path) {
    if (n >= max || strlen(path) >= IFD_PATH_MAX) return n;
    for (int i = 0; i < n; i++) if (!strcmp(out[i], path)) return n;
    snprintf(out[n], IFD_PATH_MAX, "%s", path);
    return n + 1;
}

/* IFD_DIR's files: every name (glob "*" skips dot names) or the run-parts ones */
static int add_dir(const char *root, char out[][IFD_PATH_MAX], int n, int max, int parts) {
    char dir[PATH_MAX];
    if (snprintf(dir, sizeof dir, "%s" IFD_DIR, root) >= (int)sizeof dir) return n;
    DIR *d = opendir(dir);
    if (!d) return n;
    char names[IFD_MAX_FILES][64];
    int k = 0;
    struct dirent *e;
    while ((e = readdir(d)) && k < IFD_MAX_FILES) {
        if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof names[0]) continue;
        if (parts && !partsname(e->d_name)) continue;
        snprintf(names[k++], sizeof names[0], "%s", e->d_name);
    }
    closedir(d);
    qsort(names, (size_t)k, sizeof names[0], cmpstr);
    for (int i = 0; i < k; i++) {
        char p[IFD_PATH_MAX];
        if (snprintf(p, sizeof p, IFD_DIR "/%.63s", names[i]) < (int)sizeof p) n = add_file(out, n, max, p);
    }
    return n;
}

int ifd_files(const char *root, char out[][IFD_PATH_MAX], int max) {
    if (!root || max < 1 || strlen(root) > PATH_MAX - 128) return 0;
    int n = add_file(out, 0, max, IFD_MAIN);
    struct stat st;
    int err;
    char *t = read_path(root, IFD_MAIN, &st, &err);
    for (const char *l = t; l && *l;) {
        const char *e = strchr(l, '\n');
        size_t len = e ? (size_t)(e - l) : strlen(l);
        Word w[4];
        int k = words(l, len, w, 4);
        if (k == 2 && w[1].n < 128) {
            char arg[128];
            memcpy(arg, w[1].s, w[1].n);
            arg[w[1].n] = 0;
            size_t al = strlen(arg);
            while (al > 1 && arg[al - 1] == '/') arg[--al] = 0;
            const char *rel = !strncmp(arg, IFD_DIR, strlen(IFD_DIR)) ? arg + strlen(IFD_DIR)
                            : !strncmp(arg, "interfaces.d", 12) ? arg + 12 : NULL;        /* relative to /etc/network */
            if (rel && weq(w[0], "source-directory") && !*rel) n = add_dir(root, out, n, max, 1);
            else if (rel && weq(w[0], "source") && !strcmp(rel, "/*")) n = add_dir(root, out, n, max, 0);
            else if (rel && weq(w[0], "source") && rel[0] == '/' && rel[1] && !strpbrk(rel + 1, "/*?[\\")) {
                char p[IFD_PATH_MAX];
                size_t dl = strlen(IFD_DIR), rl = strlen(rel);
                if (dl + rl < sizeof p) { memcpy(p, IFD_DIR, dl); memcpy(p + dl, rel, rl + 1); n = add_file(out, n, max, p); }
            }
        }
        l = e ? e + 1 : l + len;
    }
    free(t);
    return n;
}

int ifd_names(const char *root, const char *ifname) {
    if (!root || !ifname || !valid_ifname(ifname)) return 0;
    char files[IFD_MAX_FILES][IFD_PATH_MAX];
    int nf = ifd_files(root, files, IFD_MAX_FILES), found = 0;
    for (int i = 0; i < nf && !found; i++) {
        struct stat st;
        int err;
        char *t = read_path(root, files[i], &st, &err);
        found = t && ifd_text_names(t, ifname);
        free(t);
    }
    return found;
}

int ifd_state_up(const char *root, const char *ifname) {
    if (!root || !ifname || !valid_ifname(ifname) || strlen(root) > PATH_MAX - 64) return 0;
    char p[PATH_MAX], want[24];
    snprintf(want, sizeof want, "%s=", ifname);
    /* ifupdown 0.8 keeps one file per interface, holding the logical interface it brought up ("wlan1\n"; empty once
     * down), and a summary of all of them ("wlan1=wlan1" lines); older ones only the summary */
    snprintf(p, sizeof p, "%s/run/network/ifstate.%s", root, ifname);
    FILE *f = fopen(p, "r");
    if (f) {
        char line[128];
        int up = fgets(line, sizeof line, f) && line[0] != '\n' && line[0] != 0;
        fclose(f);
        return up;
    }
    snprintf(p, sizeof p, "%s/run/network/ifstate", root);
    if (!(f = fopen(p, "r"))) return 0;
    char line[128];
    int up = 0;
    while (!up && fgets(line, sizeof line, f)) up = !strncmp(line, want, strlen(want));
    fclose(f);
    return up;
}

int ifd_state_clear(const char *root, const char *ifname) {
    if (!root || !ifname || !valid_ifname(ifname)) return IFD_E_NAME;
    char path[64], base[NAME_MAX + 1];
    snprintf(path, sizeof path, "/run/network/ifstate.%s", ifname);
    int d = open_parent(root, path, 1, base, sizeof base);
    if (d < 0) return IFD_E_FILE;
    int fd = openat(d, base, O_RDWR | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    close(d);
    if (fd < 0) return errno == ENOENT ? IFD_OK : IFD_E_FILE;
    struct stat st;
    int r = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == geteuid() ? (ftruncate(fd, 0) ? IFD_E_IO : IFD_OK) : IFD_E_FILE;
    close(fd);
    return r;
}

/* Writes text over the file base in d: beside it, same mode (never group- or other-writable), renamed in. */
static int replace_at(int d, const char *base, const struct stat *was, const char *text) {
    char tmp[NAME_MAX + 1];
    if (snprintf(tmp, sizeof tmp, ".%s.lordos-tmp", base) >= (int)sizeof tmp) return IFD_E_IO;
    unlinkat(d, tmp, 0);                                        /* a leftover of ours from a run that died */
    mode_t mode = was->st_mode & 0644;
    int fd = openat(d, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode);
    if (fd < 0) return IFD_E_IO;
    size_t len = strlen(text);
    int ok = fchmod(fd, mode) == 0 && write(fd, text, len) == (ssize_t)len && fsync(fd) == 0;
    if (ok && fchown(fd, was->st_uid, was->st_gid)) { /* same owner already: the caller's */ }
    ok = close(fd) == 0 && ok;
    if (!ok || renameat(d, tmp, d, base)) { unlinkat(d, tmp, 0); return IFD_E_IO; }
    fsync(d);
    return IFD_OK;
}

/* the backup folder under root, made when missing (0700) */
static int open_backup_dir(const char *root) {
    const char *parts[] = { "etc", "lordos", "net", "ifupdown-backup" };
    int d = open(root && *root ? root : "/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (!dir_ok(d)) { if (d >= 0) close(d); return -1; }
    for (int i = 0; i < 4; i++) {
        if (mkdirat(d, parts[i], i == 3 ? 0700 : 0755) && errno != EEXIST) { close(d); return -1; }
        int nd = openat(d, parts[i], O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        close(d);
        if (!dir_ok(nd)) { if (nd >= 0) close(nd); return -1; }
        d = nd;
    }
    return d;
}

static int backup(int bd, const char *path, const char *ifname, const char *text) {
    char name[NAME_MAX + 1], flat[IFD_PATH_MAX];
    snprintf(flat, sizeof flat, "%s", path + 1);
    for (char *c = flat; *c; c++) if (*c == '/') *c = '_';
    long now = (long)time(NULL);
    for (int i = 0; i < 10; i++) {
        if (i) snprintf(name, sizeof name, "%s.%s.%ld-%d", flat, ifname, now, i);
        else snprintf(name, sizeof name, "%s.%s.%ld", flat, ifname, now);
        int fd = openat(bd, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd < 0 && errno == EEXIST) continue;
        if (fd < 0) return IFD_E_IO;
        size_t len = strlen(text);
        int ok = fchmod(fd, 0600) == 0 && write(fd, text, len) == (ssize_t)len && fsync(fd) == 0;
        ok = close(fd) == 0 && ok;
        return ok ? IFD_OK : IFD_E_IO;
    }
    return IFD_E_IO;
}

typedef struct { char path[IFD_PATH_MAX]; char *was, *now; struct stat st; int written; } Edit;

/* dir: 1 disable, 0 restore */
static int edit_files(const char *root, const char *ifname, int disable, int write) {
    if (!root || !ifname || !valid_ifname(ifname)) return IFD_E_NAME;
    char files[IFD_MAX_FILES][IFD_PATH_MAX];
    int nf = ifd_files(root, files, IFD_MAX_FILES), ne = 0, r = IFD_OK;
    Edit *ed = calloc(IFD_MAX_FILES, sizeof *ed);
    if (!ed) return IFD_E_NOMEM;
    for (int i = 0; i < nf && r == IFD_OK; i++) {
        int err;
        struct stat st;
        char *t = read_path(root, files[i], &st, &err);
        if (!t) { if (err) r = err; continue; }
        char *now = NULL;
        int changed = 0;
        r = disable ? ifd_disable_text(t, ifname, &now, &changed) : ifd_restore_text(t, ifname, &now, &changed);
        if (r != IFD_OK || !changed) { free(t); free(now); continue; }
        /* only a file that changes has to be root's alone */
        if (st.st_uid != geteuid() || (st.st_mode & (S_IWGRP | S_IWOTH))) { free(t); free(now); r = IFD_E_FILE; continue; }
        Edit *e = &ed[ne++];
        memcpy(e->path, files[i], sizeof e->path);
        e->was = t;
        e->now = now;
        e->st = st;
    }
    /* every folder on the way must be root's alone too */
    for (int i = 0; i < ne && r == IFD_OK; i++) {
        char base[NAME_MAX + 1];
        int d = open_parent(root, ed[i].path, 1, base, sizeof base);
        if (d < 0) r = IFD_E_FILE; else close(d);
    }
    if (r == IFD_OK && write && ne) {
        if (disable) {
            int bd = open_backup_dir(root);
            if (bd < 0) r = IFD_E_FILE;
            for (int i = 0; i < ne && r == IFD_OK; i++) r = backup(bd, ed[i].path, ifname, ed[i].was);
            if (bd >= 0) close(bd);
        }
        for (int i = 0; i < ne && r == IFD_OK; i++) {
            char base[NAME_MAX + 1];
            int d = open_parent(root, ed[i].path, 1, base, sizeof base);
            /* it must still be the file we read */
            struct stat st;
            int err;
            char *again = d >= 0 ? read_at(d, base, &st, &err) : NULL;
            if (!again || strcmp(again, ed[i].was) || st.st_ino != ed[i].st.st_ino) r = IFD_E_IO;
            else r = replace_at(d, base, &ed[i].st, ed[i].now);
            free(again);
            if (r == IFD_OK) ed[i].written = 1;
            if (d >= 0) close(d);
        }
        if (r != IFD_OK)                                /* put back the ones already written */
            for (int i = 0; i < ne; i++) {
                if (!ed[i].written) continue;
                char base[NAME_MAX + 1];
                int d = open_parent(root, ed[i].path, 1, base, sizeof base);
                if (d >= 0) { replace_at(d, base, &ed[i].st, ed[i].was); close(d); }
            }
    }
    for (int i = 0; i < ne; i++) { free(ed[i].was); free(ed[i].now); }
    free(ed);
    return r == IFD_OK ? ne : r;
}

int ifd_disable(const char *root, const char *ifname, int write) { return edit_files(root, ifname, 1, write); }
int ifd_restore(const char *root, const char *ifname) { return edit_files(root, ifname, 0, 1); }
