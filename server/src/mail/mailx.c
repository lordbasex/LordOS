/* mailx.c — the pure core of Mail stage 7's cloud attachment and local search verbs (mailx.h). No global state. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "mailx.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/openat2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

/* length of the valid UTF-8 character at p (≤ n bytes), 0 if invalid */
static size_t u8len(const unsigned char *p, size_t n) {
    if (!n) return 0;
    unsigned c = p[0];
    if (c < 0x80) return 1;
    size_t l = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
    if (!l || l > n || (l == 2 && c < 0xC2) || (l == 4 && c > 0xF4)) return 0;
    for (size_t i = 1; i < l; i++) if ((p[i] & 0xC0) != 0x80) return 0;
    if (l == 3 && c == 0xE0 && p[1] < 0xA0) return 0;          /* overlong */
    if (l == 3 && c == 0xED && p[1] >= 0xA0) return 0;         /* surrogates */
    if (l == 4 && c == 0xF0 && p[1] < 0x90) return 0;
    if (l == 4 && c == 0xF4 && p[1] >= 0x90) return 0;
    return l;
}

static int text_ok(const char *s, size_t len) {
    const unsigned char *p = (const unsigned char *)s;
    for (size_t i = 0; i < len;) {
        if (p[i] < 0x20 || p[i] == 0x7f) return 0;
        size_t l = u8len(p + i, len - i);
        if (!l) return 0;
        i += l;
    }
    return 1;
}

static int comp_ok(const char *c, size_t l) {
    if (!l || l > MX_COMP_MAX || c[0] == '.' || c[0] == ' ' || c[l - 1] == ' ') return 0;
    if (memchr(c, '/', l) || memchr(c, '\\', l)) return 0;
    return text_ok(c, l);
}

int mx_folder_ok(const char *folder) {
    if (!folder) return 0;
    size_t n = strlen(folder);
    if (!n) return 1;
    if (n > MX_FOLDER_MAX) return 0;
    int depth = 0;
    for (const char *p = folder;;) {
        const char *e = strchr(p, '/');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        if (!comp_ok(p, l) || ++depth > MX_DEPTH_MAX) return 0;
        if (!e) break;
        p = e + 1;
    }
    return 1;
}

void mx_name_clean(const char *in, char *out, size_t n) {
    if (!n) return;
    const char *s = in ? in : "";
    const char *slash = strrchr(s, '/'), *bs = strrchr(s, '\\');
    if (slash) s = slash + 1;
    if (bs && bs + 1 > s) s = bs + 1;
    size_t cap = n - 1 < MX_NAME_MAX ? n - 1 : MX_NAME_MAX, o = 0;
    const unsigned char *p = (const unsigned char *)s;
    size_t len = strlen(s);
    for (size_t i = 0; i < len && o < cap;) {
        size_t l = p[i] < 0x20 || p[i] == 0x7f ? 0 : u8len(p + i, len - i);
        if (!l) { out[o++] = '_'; i++; continue; }
        if (o + l > cap) break;                                  /* cut on a character boundary */
        memcpy(out + o, p + i, l);
        o += l;
        i += l;
    }
    out[o] = 0;
    size_t lead = 0;
    while (out[lead] == '.' || out[lead] == ' ') lead++;
    if (lead) memmove(out, out + lead, strlen(out + lead) + 1);
    for (size_t e = strlen(out); e && (out[e - 1] == ' ' || out[e - 1] == '.'); e--) out[e - 1] = 0;
    if (!out[0]) snprintf(out, n, "attachment");
}

int mx_path_plain(const char *real) {
    if (!real || real[0] != '/') return 0;
    for (const char *p = real; *p; p++) if (p[0] == '/' && p[1] == '.') return 0;   /* a dot-file or a dot-folder on the way */
    return !strstr(real, "//");
}

int mx_open_beneath(int dir, const char *rel) {
    if (dir < 0 || !rel || !*rel || rel[0] == '/' || strlen(rel) >= PATH_MAX) return -1;
    for (const char *p = rel; *p;) {            /* no empty, "." or ".." part */
        const char *e = strchr(p, '/');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        if (!l || (l == 1 && p[0] == '.') || (l == 2 && p[0] == '.' && p[1] == '.')) return -1;
        p += l + (e ? 1 : 0);
        if (e && !*p) return -1;
    }
    struct open_how how;
    memset(&how, 0, sizeof how);
    how.flags = O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK;
    how.resolve = RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS;
    int f = (int)syscall(SYS_openat2, dir, rel, &how, sizeof how);
    if (f < 0 && errno == ENOSYS) {             /* an older kernel: part by part, no link followed */
        char buf[PATH_MAX];
        snprintf(buf, sizeof buf, "%s", rel);
        int cur = dup(dir);
        char *save = NULL;
        for (char *part = strtok_r(buf, "/", &save); part && cur >= 0;) {
            char *next = strtok_r(NULL, "/", &save);
            int nf = openat(cur, part, (next ? O_DIRECTORY | O_PATH : O_RDONLY | O_NONBLOCK) | O_CLOEXEC | O_NOFOLLOW);
            close(cur);
            cur = nf;
            part = next;
        }
        f = cur;
    }
    struct stat st;
    if (f >= 0 && (fstat(f, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1)) { close(f); f = -1; }
    if (f >= 0) { int fl = fcntl(f, F_GETFL); if (fl >= 0) fcntl(f, F_SETFL, fl & ~O_NONBLOCK); }
    return f;
}

int mx_fd_path(int fd, char *out, size_t n) {
    char proc[64];
    snprintf(proc, sizeof proc, "/proc/self/fd/%d", fd);
    ssize_t l = n ? readlink(proc, out, n - 1) : -1;
    if (l <= 0 || (size_t)l >= n - 1) return -1;
    out[l] = 0;
    return out[0] == '/' && !strstr(out, " (deleted)") ? 0 : -1;
}

static void set_code(char *code, size_t cn, const char *c) { if (code && cn) snprintf(code, cn, "%s", c); }

/* "base (k).ext" */
static void numbered(const char *name, int k, char *out, size_t n) {
    const char *dot = strrchr(name, '.');
    if (!dot || dot == name) { snprintf(out, n, "%.*s (%d)", MX_NAME_MAX - 8, name, k); return; }
    int bl = (int)(dot - name);
    if (bl > MX_NAME_MAX - 24) bl = MX_NAME_MAX - 24;
    snprintf(out, n, "%.*s (%d)%.16s", bl, name, k, dot);
}

int mx_copy_into(int root, const char *folder, const char *name, int src, uint64_t max, char *rel, size_t rn, char *code, size_t cn) {
    if (!mx_folder_ok(folder)) { set_code(code, cn, "badFolder"); return -1; }
    struct stat st;
    int fl = fcntl(src, F_GETFL);
    if (fl < 0 || (fl & O_PATH) || (fl & O_ACCMODE) != O_RDONLY || fstat(src, &st) || !S_ISREG(st.st_mode)) { set_code(code, cn, "badFile"); return -1; }
    if ((uint64_t)st.st_size > max) { set_code(code, cn, "tooLarge"); return -1; }
    char clean[MX_NAME_MAX + 1];
    mx_name_clean(name, clean, sizeof clean);
    int d = openat(root, ".", O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    if (d < 0) { set_code(code, cn, "notFolder"); return -1; }
    char fcopy[MX_FOLDER_MAX + 1];
    snprintf(fcopy, sizeof fcopy, "%s", folder);
    for (char *p = fcopy, *e; *p; p = e ? e + 1 : p + strlen(p)) {
        e = strchr(p, '/');
        if (e) *e = 0;
        if (mkdirat(d, p, 0700) && errno != EEXIST) { close(d); set_code(code, cn, "writeFailed"); return -1; }
        int nd = openat(d, p, O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
        close(d);
        if (nd < 0) { set_code(code, cn, "notFolder"); return -1; }       /* a symlink or a file where a folder goes */
        d = nd;
        if (!e) break;
    }
    char final[MX_NAME_MAX + 32];
    int out = -1;
    for (int k = 1; k <= 99 && out < 0; k++) {
        if (k == 1) snprintf(final, sizeof final, "%s", clean); else numbered(clean, k, final, sizeof final);
        out = openat(d, final, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (out < 0 && errno != EEXIST) break;
    }
    if (out < 0) { close(d); set_code(code, cn, errno == EEXIST ? "exists" : "writeFailed"); return -1; }
    char *buf = malloc(1 << 20);
    uint64_t done = 0;
    int ok = buf != NULL;
    while (ok) {
        ssize_t r = pread(src, buf, 1 << 20, (off_t)done);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) { ok = 0; break; }
        if (!r) break;
        if (done + (uint64_t)r > max) { ok = 0; break; }        /* grew while being read */
        for (ssize_t w = 0; w < r;) {
            ssize_t k = write(out, buf + w, (size_t)(r - w));
            if (k < 0 && errno == EINTR) continue;
            if (k <= 0) { ok = 0; break; }
            w += k;
        }
        done += (uint64_t)r;
    }
    free(buf);
    if (close(out)) ok = 0;
    if (!ok) { unlinkat(d, final, 0); close(d); set_code(code, cn, "writeFailed"); return -1; }
    close(d);
    int w = folder[0] ? snprintf(rel, rn, "%s/%s", folder, final) : snprintf(rel, rn, "%s", final);
    if (w < 0 || (size_t)w >= rn) { set_code(code, cn, "badFolder"); return -1; }
    return 0;
}

/* ---- meeting prep's local search ---- */

int lf_query_ok(const char *q, char *out, size_t n) {
    if (!q || !n) return 0;
    while (*q == ' ') q++;
    size_t l = strlen(q);
    while (l && q[l - 1] == ' ') l--;
    if (l < 2 || l > LF_QUERY_MAX || l >= n || !text_ok(q, l)) return 0;
    memcpy(out, q, l);
    out[l] = 0;
    return 1;
}

void lf_excerpt(const char *text, size_t len, size_t off, char *out, size_t n) {
    if (!n) return;
    out[0] = 0;
    if (off > len) return;
    size_t start = off > 120 ? off - 120 : 0;
    while (start > 0 && start < len && ((unsigned char)text[start] & 0xC0) == 0x80) start--;   /* a whole character */
    const unsigned char *p = (const unsigned char *)text;
    size_t o = 0;
    int chars = 0;
    for (size_t i = start; i < len && chars < LF_EXCERPT_CHARS;) {
        size_t l = u8len(p + i, len - i);
        if (!l || p[i] < 0x20 || p[i] == 0x7f) {               /* invalid or control: one space */
            if (o + 1 >= n) break;
            if (o && out[o - 1] != ' ') { out[o++] = ' '; chars++; }
            i += l ? l : 1;
            continue;
        }
        if (o + l >= n) break;
        memcpy(out + o, p + i, l);
        o += l;
        i += l;
        chars++;
    }
    while (o && out[o - 1] == ' ') o--;
    out[o] = 0;
}

static int text_name(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return 0;
    return !strcasecmp(dot, ".md") || !strcasecmp(dot, ".txt") || !strcasecmp(dot, ".markdown") || !strcasecmp(dot, ".org") ||
           !strcasecmp(dot, ".csv");
}

/* the first case-insensitive (ASCII letters) match of q in text, or -1 */
static long find_ci(const char *text, size_t len, const char *q) {
    size_t ql = strlen(q);
    if (!ql || ql > len) return -1;
    for (size_t i = 0; i + ql <= len; i++) if (!strncasecmp(text + i, q, ql)) return (long)i;
    return -1;
}

typedef struct {
    const char *q;
    LfHit *hits;
    int max_hits, max_files, nhits, visited;
    int (*blocked)(const char *real);
    dev_t dev;
    char path[PATH_MAX];            /* the real path being walked */
    size_t home_len;
} Walk;

static int add_hit(Walk *w, const char *name, const char *excerpt) {
    if (w->nhits >= w->max_hits) return 0;
    LfHit *h = &w->hits[w->nhits];
    snprintf(h->name, sizeof h->name, "%s", name);
    snprintf(h->rel, sizeof h->rel, "%s", w->path + w->home_len + 1);
    snprintf(h->excerpt, sizeof h->excerpt, "%s", excerpt ? excerpt : "");
    w->nhits++;
    return 1;
}

static void look_file(Walk *w, int dir, const char *name, const struct stat *st) {
    if (find_ci(name, strlen(name), w->q) >= 0) { add_hit(w, name, ""); return; }
    if (!text_name(name) || st->st_size <= 0 || (uint64_t)st->st_size > LF_TEXT_MAX) return;
    int f = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (f < 0) return;
    struct stat s2;
    if (fstat(f, &s2) || !S_ISREG(s2.st_mode) || s2.st_dev != st->st_dev || s2.st_ino != st->st_ino || (uint64_t)s2.st_size > LF_TEXT_MAX) { close(f); return; }
    size_t sz = (size_t)s2.st_size;
    char *buf = malloc(sz + 1);
    size_t got = 0;
    while (buf && got < sz) {
        ssize_t r = pread(f, buf + got, sz - got, (off_t)got);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        got += (size_t)r;
    }
    close(f);
    if (!buf) return;
    long at = find_ci(buf, got, w->q);
    if (at >= 0) {
        char ex[sizeof ((LfHit *)0)->excerpt];
        lf_excerpt(buf, got, (size_t)at, ex, sizeof ex);
        add_hit(w, name, ex);
    }
    free(buf);
}

static void walk_dir(Walk *w, int dir, int depth) {
    if (depth > 16) return;
    int dd = dup(dir);
    if (dd < 0) return;
    DIR *dp = fdopendir(dd);
    if (!dp) { close(dd); return; }
    struct dirent *e;
    while ((e = readdir(dp)) && w->nhits < w->max_hits && w->visited < w->max_files) {
        const char *nm = e->d_name;
        if (nm[0] == '.' || !strcmp(nm, "Machines")) continue;               /* dot-files and folders, VM disks */
        struct stat st;
        if (fstatat(dir, nm, &st, AT_SYMLINK_NOFOLLOW)) continue;
        if (S_ISLNK(st.st_mode) || st.st_dev != w->dev) continue;            /* no symlink, no other filesystem */
        size_t pl = strlen(w->path), nl = strlen(nm);
        if (pl + 1 + nl >= sizeof w->path) continue;
        w->path[pl] = '/';
        memcpy(w->path + pl + 1, nm, nl + 1);
        if (!w->blocked || !w->blocked(w->path)) {
            if (S_ISDIR(st.st_mode)) {
                int sub = openat(dir, nm, O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
                struct stat s2;
                if (sub >= 0 && !fstat(sub, &s2) && s2.st_dev == w->dev && s2.st_ino == st.st_ino) walk_dir(w, sub, depth + 1);
                if (sub >= 0) close(sub);
            } else if (S_ISREG(st.st_mode)) {
                w->visited++;
                look_file(w, dir, nm, &st);
            }
        }
        w->path[pl] = 0;
    }
    closedir(dp);
}

int lf_search(const char *home, const char *q, LfHit *hits, int max_hits, int max_files, int (*blocked)(const char *real), int *visited) {
    char qq[LF_QUERY_MAX + 1];
    if (visited) *visited = 0;
    if (!lf_query_ok(q, qq, sizeof qq) || !hits || max_hits < 1) return 0;
    if (max_hits > LF_HITS_MAX) max_hits = LF_HITS_MAX;
    if (max_files < 1 || max_files > LF_FILES_MAX) max_files = LF_FILES_MAX;
    Walk *w = calloc(1, sizeof *w);
    if (!w) return -1;
    if (!home || !realpath(home, w->path)) { free(w); return -1; }
    int d = open(w->path, O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (d < 0 || fstat(d, &st)) { if (d >= 0) close(d); free(w); return -1; }
    w->q = qq; w->hits = hits; w->max_hits = max_hits; w->max_files = max_files; w->blocked = blocked;
    w->dev = st.st_dev;
    w->home_len = strlen(w->path);
    walk_dir(w, d, 0);
    close(d);
    int n = w->nhits;
    if (visited) *visited = w->visited;
    free(w);
    return n;
}
