/* fonts.c — catalog of installed fonts. See fonts.h. */
#include "fonts.h"

#include <ctype.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <sys/eventfd.h>
#include <errno.h>
#include <stdarg.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

/* Faces, not files: a Debian desktop with fonts-noto-extra, the CJK collections or TeX Live can have more than
 * 1024, and with that old limit the scan stopped wherever readdir() happened to be, possibly before Noto
 * Sans, DejaVu Sans and Noto Color Emoji: every fallback glyph then drew as a missing box (#56). The array is
 * allocated once (callers keep pointers into it) and only the entries used are touched. */
#define MAX_ENTRIES 8192
#define MAX_FILE (64u << 20)

static FontEntry *entries;
static int nentries, scanned;
static char builtin[512];

/* A catalog being built: fonts_list's own, or fonts_warm's throwaway one on startwarm.c's thread (nothing shared) */
typedef struct { FontEntry *e; int n; } Cat;

void fonts_set_builtin_dir(const char *dir) { snprintf(builtin, sizeof builtin, "%s", dir); }

typedef struct { const uint8_t *d; size_t n; } Buf;

static unsigned u16(Buf b, size_t off) { return off + 2 <= b.n ? (unsigned)(b.d[off] << 8 | b.d[off + 1]) : 0; }
static uint32_t u32(Buf b, size_t off) {
    return off + 4 <= b.n ? (uint32_t)b.d[off] << 24 | (uint32_t)b.d[off + 1] << 16 | (uint32_t)b.d[off + 2] << 8 | b.d[off + 3] : 0;
}

static size_t table(Buf b, size_t font, const char *tag, size_t *len) {
    unsigned n = u16(b, font + 4);
    for (unsigned i = 0; i < n && i < 512; i++) {
        size_t r = font + 12 + 16 * i;
        if (r + 16 > b.n) break;
        if (!memcmp(b.d + r, tag, 4)) {
            size_t off = u32(b, r + 8), l = u32(b, r + 12);
            if (off >= b.n || l > b.n - off) return 0;
            *len = l;
            return off;
        }
    }
    return 0;
}

/* Name `id` from the name table, in UTF-8 (platform 3, UTF-16BE, preferred; otherwise platform 1, Mac Roman). */
static int name_of(Buf b, size_t name, size_t nlen, unsigned id, char *out, size_t size) {
    unsigned count = u16(b, name + 2), strs = u16(b, name + 4);
    int best = -1, best_score = -1;
    for (unsigned i = 0; i < count && i < 1024; i++) {
        size_t r = name + 6 + 12 * i;
        if (r + 12 > name + nlen) break;
        if (u16(b, r + 6) != id) continue;
        unsigned plat = u16(b, r), lang = u16(b, r + 4);
        int score = plat == 3 ? (lang == 0x409 ? 3 : 2) : plat == 1 && lang == 0 ? 1 : plat == 0 ? 2 : -1;
        if (score > best_score) { best_score = score; best = (int)i; }
    }
    if (best < 0) return 0;
    size_t r = name + 6 + 12 * (size_t)best;
    unsigned plat = u16(b, r), len = u16(b, r + 8);
    size_t off = name + strs + u16(b, r + 10);
    if (off + len > b.n) return 0;
    size_t o = 0;
    if (plat == 3 || plat == 0) {
        for (unsigned k = 0; k + 1 < len && o + 4 < size; k += 2) {
            unsigned c = u16(b, off + k);
            if (c < 0x80) out[o++] = (char)c;
            else if (c < 0x800) { out[o++] = (char)(0xc0 | c >> 6); out[o++] = (char)(0x80 | (c & 0x3f)); }
            else { out[o++] = (char)(0xe0 | c >> 12); out[o++] = (char)(0x80 | (c >> 6 & 0x3f)); out[o++] = (char)(0x80 | (c & 0x3f)); }
        }
    } else {
        for (unsigned k = 0; k < len && o + 1 < size; k++) { unsigned char c = b.d[off + k]; out[o++] = c < 0x80 ? (char)c : '?'; }
    }
    out[o] = 0;
    return o > 0;
}

/* Monospaced: post.isFixedPitch or almost all advances equal (ligature fonts
 * like Fira Code have zero-width glyphs, so we look at the majority). */
static int is_mono(Buf b, size_t font) {
    size_t len, post = table(b, font, "post", &len);
    if (post && u32(b, post + 12)) return 1;
    size_t hhea = table(b, font, "hhea", &len), hmtx = table(b, font, "hmtx", &len);
    if (!hhea || !hmtx) return 0;
    unsigned n = u16(b, hhea + 34);
    unsigned common = 0, hits = 0, total = 0;
    for (unsigned i = 0; i < n && i < 4096; i++) {
        unsigned adv = u16(b, hmtx + 4 * i);
        if (!adv) continue;
        total++;
        if (!common) common = adv;
        if (adv == common) hits++;
    }
    return total > 20 && hits * 10 > total * 9;
}

/* One face of a font file into e (path left empty); 0 when it isn't one fonts_list lists. */
static int read_face(Buf b, size_t font, int index, FontEntry *e) {
    size_t nlen, name = table(b, font, "name", &nlen);
    if (!name) return 0;
    memset(e, 0, sizeof *e);
    if (!name_of(b, name, nlen, 16, e->family, sizeof e->family) && !name_of(b, name, nlen, 1, e->family, sizeof e->family)) return 0;
    if (!name_of(b, name, nlen, 17, e->style, sizeof e->style) && !name_of(b, name, nlen, 2, e->style, sizeof e->style))
        snprintf(e->style, sizeof e->style, "Regular");
    name_of(b, name, nlen, 6, e->ps, sizeof e->ps);
    size_t len, os2 = table(b, font, "OS/2", &len);
    e->weight = os2 ? (int)u16(b, os2 + 4) : 400;
    unsigned sel = os2 ? u16(b, os2 + 62) : 0;
    e->italic = (sel & 1) || (sel & 0x200) || strcasestr(e->style, "italic") || strcasestr(e->style, "oblique");
    if (!os2 && strcasestr(e->style, "bold")) e->weight = 700;
    e->color = table(b, font, "CBDT", &len) != 0;
    e->mono = !e->color && is_mono(b, font);
    if (!table(b, font, "glyf", &len) && !table(b, font, "CFF ", &len) && !e->color) return 0;
    e->index = index;
    return 1;
}

static void cat_add(Cat *c, const FontEntry *e, const char *path) {
    if (c->n >= MAX_ENTRIES) return;
    for (int i = 0; i < c->n; i++)         /* the same font installed twice */
        if (!strcmp(c->e[i].family, e->family) && !strcmp(c->e[i].style, e->style)) return;
    c->e[c->n] = *e;
    snprintf(c->e[c->n].path, sizeof c->e[c->n].path, "%s", path);
    c->n++;
}

/* ---- the catalog's cache (~/.cache/lordos/fonts.cache, fonts_set_cache) ----
 *
 * Scanning reads a few scattered pages of every font file (the name, OS/2, post and hmtx tables): on a cold, busy
 * disk the first catalog took 9.7 s of the main thread (QA ws229, "layout tree"). The cache keeps, per folder, its
 * mtime, its subfolders and each font file's identity (inode, size, mtime, ctime) with the faces read from it, in
 * readdir order. A folder whose mtime is the same is walked from the cache: each file is only stat()ed, and read
 * again when any of the four changed; a folder that changed is read as before. The result is the catalog a full scan
 * makes, in the same order (so the same duplicate is kept). The cache holds file names, never paths: each path is
 * the folder's own plus the name; a cache someone else wrote can only name files in the folders scanned anyway. */

typedef struct { char *p; size_t n, cap; int bad; } Out;

static void out_add(Out *o, const char *s, size_t n) {
    if (o->bad) return;
    if (o->n + n + 1 > o->cap) {
        size_t cap = o->cap ? o->cap * 2 : 16384;
        while (cap < o->n + n + 1) cap *= 2;
        char *q = realloc(o->p, cap);
        if (!q) { o->bad = 1; return; }
        o->p = q;
        o->cap = cap;
    }
    memcpy(o->p + o->n, s, n);
    o->n += n;
    o->p[o->n] = 0;
}

static void out_fmt(Out *o, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void out_fmt(Out *o, const char *fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (n < 0 || n >= (int)sizeof line) { o->bad = 1; return; }
    out_add(o, line, (size_t)n);
}

static int plain(const char *s) { return !strpbrk(s, "\t\n\r"); }

typedef struct { const char *dir; long long mtime; const char *body, *end; } DirRec;
typedef struct {
    char *text;                 /* the cache file read, split in lines (NULL: none) */
    char *orig;                 /* the same, as it is on disk (to save only a cache that changed) */
    DirRec *recs;
    int nrecs;
    Out out;                    /* the new cache, when it is to be written */
    int write;
} Ctx;

static char cache_path[600];
static void (*cache_save)(const char *path, const char *text, size_t len);

void fonts_set_cache(const char *path, void (*save)(const char *path, const char *text, size_t len)) {
    snprintf(cache_path, sizeof cache_path, "%s", path ? path : "");
    cache_save = save;
}

#define CACHE_MAGIC "LORDFONTS 1\n"
#define CACHE_MAX (8u << 20)

static long long ns_of(struct timespec t) { return (long long)t.tv_sec * 1000000000LL + t.tv_nsec; }

/* the cache file into x->recs; anything not well formed: no cache */
static void cache_load(Ctx *x) {
    if (!cache_path[0]) return;
    int fd = open(cache_path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) return;
    struct stat st;
    char *t = NULL;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && (size_t)st.st_size < CACHE_MAX && (t = malloc((size_t)st.st_size + 1))) {
        size_t got = 0;
        while (got < (size_t)st.st_size) {
            ssize_t r = read(fd, t + got, (size_t)st.st_size - got);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) break;
            got += (size_t)r;
        }
        t[got] = 0;
        if (got != (size_t)st.st_size || strlen(t) != got || strncmp(t, CACHE_MAGIC, strlen(CACHE_MAGIC))) { free(t); t = NULL; }
    }
    close(fd);
    if (!t) return;
    x->orig = strdup(t);
    int cap = 0, ok = x->orig != NULL;
    for (char *q = t + strlen(CACHE_MAGIC); ok && *q;) {
        char *nl = strchr(q, '\n');
        if (!nl) { ok = 0; break; }         /* cut short: no cache (the next save writes a whole one) */
        *nl = 0;
        if (q[0] == 'D' && q[1] == '\t') {
            char *end;
            errno = 0;
            long long mt = strtoll(q + 2, &end, 10);
            if (errno || end == q + 2 || *end != '\t' || !end[1]) { ok = 0; break; }
            if (x->nrecs == cap) {
                cap = cap ? cap * 2 : 64;
                DirRec *r = realloc(x->recs, sizeof *r * (size_t)cap);
                if (!r) { ok = 0; break; }
                x->recs = r;
            }
            x->recs[x->nrecs++] = (DirRec){ end + 1, mt, nl + 1, nl + 1 };
        } else if (!x->nrecs || (q[0] != 'S' && q[0] != 'F' && q[0] != 'E') || q[1] != '\t') { ok = 0; break; }
        else x->recs[x->nrecs - 1].end = nl + 1;
        q = nl + 1;
    }
    if (!ok) { free(t); free(x->orig); free(x->recs); x->orig = NULL; x->recs = NULL; x->nrecs = 0; return; }
    x->text = t;
}

static const DirRec *cache_find(const Ctx *x, const char *dir, long long mtime) {
    for (int i = 0; i < x->nrecs; i++) if (x->recs[i].mtime == mtime && !strcmp(x->recs[i].dir, dir)) return &x->recs[i];
    return NULL;
}

/* "<ino> <size> <mtime> <ctime>": what says a file is the one read before */
static void file_id(const struct stat *st, char *out, size_t n) {
    snprintf(out, n, "%llu %lld %lld %lld", (unsigned long long)st->st_ino, (long long)st->st_size, ns_of(st->st_mtim), ns_of(st->st_ctim));
}

static void scan_dir(Cat *c, Ctx *x, const char *dir, int depth);

/* A font file: its faces into the catalog and, with an Out, into the folder's record */
static void scan_file(Cat *c, const char *path, const char *name, Out *rec) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 12 || (size_t)st.st_size > MAX_FILE) { close(fd); return; }
    void *m = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (m == MAP_FAILED) return;
    Buf b = { m, (size_t)st.st_size };
    char id[96];
    file_id(&st, id, sizeof id);
    if (rec) out_fmt(rec, "F\t%s\t%s\n", id, name);
    unsigned n = 1;
    int ttc = !memcmp(b.d, "ttcf", 4);
    if (ttc) n = (unsigned)u32(b, 8);
    for (unsigned i = 0; i < n && i < 64 && c->n < MAX_ENTRIES; i++) {
        FontEntry e;
        if (!read_face(b, ttc ? u32(b, 12 + 4 * i) : 0, (int)i, &e)) continue;
        if (rec) {
            if (plain(e.family) && plain(e.style) && plain(e.ps))
                out_fmt(rec, "E\t%d\t%d\t%d\t%d\t%d\t%s\t%s\t%s\n", e.index, e.weight, e.italic, e.mono, e.color, e.family, e.style, e.ps);
            else rec->bad = 1;              /* a name this format can't hold: the folder isn't cached */
        }
        cat_add(c, &e, path);
    }
    munmap(m, (size_t)st.st_size);
}

static int font_ext(const char *name) {
    const char *dot = strrchr(name, '.');
    return dot && (!strcasecmp(dot, ".ttf") || !strcasecmp(dot, ".otf") || !strcasecmp(dot, ".ttc"));
}

/* the next line of a record: its fields split on tabs into f (at most nf); the count, 0 at the end */
static int rec_line(const char **q, const char *end, char *buf, size_t bn, char **f, int nf) {
    if (*q >= end) return 0;
    const char *nl = memchr(*q, 0, (size_t)(end - *q));   /* cache_load made each '\n' a NUL */
    if (!nl) return 0;
    size_t l = (size_t)(nl - *q);
    if (l >= bn) { *q = nl + 1; return -1; }
    memcpy(buf, *q, l);
    buf[l] = 0;
    *q = nl + 1;
    int k = 0;
    for (char *s = buf; k < nf;) {
        f[k++] = s;
        char *t = strchr(s, '\t');
        if (!t) break;
        *t = 0;
        s = t + 1;
    }
    return k;
}

static int num(const char *s, long long lo, long long hi, long long *v) {
    char *e;
    errno = 0;
    long long n = strtoll(s, &e, 10);
    if (errno || e == s || *e || n < lo || n > hi) return 0;
    *v = n;
    return 1;
}

/* A record is used only whole: every line well formed and every name a plain name in this folder */
static int rec_ok(const DirRec *r) {
    const char *q = r->body;
    char buf[1024], *f[9];
    int k;
    long long v;
    while ((k = rec_line(&q, r->end, buf, sizeof buf, f, 9))) {
        if (k < 0) return 0;
        if (k == 2 && !strcmp(f[0], "S")) { if (!f[1][0] || f[1][0] == '.' || strchr(f[1], '/')) return 0; }
        else if (k == 3 && !strcmp(f[0], "F")) {
            if (!f[2][0] || f[2][0] == '.' || strchr(f[2], '/') || !font_ext(f[2])) return 0;
            unsigned long long a; long long b2, c2, d2;
            if (sscanf(f[1], "%llu %lld %lld %lld", &a, &b2, &c2, &d2) != 4) return 0;
        } else if (k == 9 && !strcmp(f[0], "E")) {
            if (!num(f[1], 0, 63, &v) || !num(f[2], 0, 1000, &v) || !num(f[3], 0, 1, &v) || !num(f[4], 0, 1, &v) || !num(f[5], 0, 1, &v)) return 0;
            if (!f[6][0] || strlen(f[6]) >= 64 || strlen(f[7]) >= 48 || strlen(f[8]) >= 64) return 0;
        } else return 0;
    }
    return 1;
}

/* An unchanged folder, from its record: subfolders walked, files only stat()ed (read again if they changed) */
static void replay(Cat *c, Ctx *x, const DirRec *r, const char *dir, int depth, Out *rec) {
    const char *q = r->body;
    char buf[1024], *f[9], path[1024];
    int k, keep = 0;                        /* the faces of the file just above are the ones on disk */
    while ((k = rec_line(&q, r->end, buf, sizeof buf, f, 9)) > 0 && c->n < MAX_ENTRIES) {
        if (!strcmp(f[0], "S")) {
            keep = 0;
            snprintf(path, sizeof path, "%s/%s", dir, f[1]);
            struct stat st;
            if (stat(path, &st)) continue;
            if (rec) out_fmt(rec, "S\t%s\n", f[1]);
            if (S_ISDIR(st.st_mode)) scan_dir(c, x, path, depth + 1);
        } else if (!strcmp(f[0], "F")) {
            snprintf(path, sizeof path, "%s/%s", dir, f[2]);
            struct stat st;
            char id[96];
            keep = !stat(path, &st) && S_ISREG(st.st_mode) && (file_id(&st, id, sizeof id), !strcmp(id, f[1]));
            if (keep) { if (rec) out_fmt(rec, "F\t%s\t%s\n", f[1], f[2]); }
            else if (!stat(path, &st)) scan_file(c, path, f[2], rec);     /* changed (or now something else): read again */
        } else if (keep) {                  /* "E" of a kept file */
            FontEntry e;
            memset(&e, 0, sizeof e);
            e.index = atoi(f[1]); e.weight = atoi(f[2]); e.italic = atoi(f[3]); e.mono = atoi(f[4]); e.color = atoi(f[5]);
            snprintf(e.family, sizeof e.family, "%s", f[6]);
            snprintf(e.style, sizeof e.style, "%s", f[7]);
            snprintf(e.ps, sizeof e.ps, "%s", f[8]);
            if (rec) out_fmt(rec, "E\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n", f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8]);
            cat_add(c, &e, path);
        }
    }
}

static void scan_dir(Cat *c, Ctx *x, const char *dir, int depth) {
    if (depth > 5) return;
    struct stat ds;
    if (stat(dir, &ds) || !S_ISDIR(ds.st_mode)) return;
    long long mt = ns_of(ds.st_mtim);
    Out mine = { 0 }, *rec = x->write && plain(dir) ? &mine : NULL;
    const DirRec *r = x->text ? cache_find(x, dir, mt) : NULL;
    if (r && rec_ok(r)) replay(c, x, r, dir, depth, rec);
    else {
        DIR *d = opendir(dir);
        if (!d) { free(mine.p); return; }
        struct dirent *e;
        while ((e = readdir(d)) && c->n < MAX_ENTRIES) {
            if (e->d_name[0] == '.') continue;
            char path[1024];
            snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
            struct stat st;
            if (stat(path, &st)) continue;
            if (rec && !plain(e->d_name)) rec->bad = 1;
            if (S_ISDIR(st.st_mode)) { if (rec) out_fmt(rec, "S\t%s\n", e->d_name); scan_dir(c, x, path, depth + 1); }
            else if (font_ext(e->d_name)) scan_file(c, path, e->d_name, rec);
        }
        closedir(d);
    }
    /* a folder cut short by MAX_ENTRIES is not cached: its record would miss files */
    if (rec && !mine.bad && c->n < MAX_ENTRIES) {
        out_fmt(&x->out, "D\t%lld\t%s\n", mt, dir);
        if (mine.n) out_add(&x->out, mine.p, mine.n);
    }
    free(mine.p);
}

static int cmp_entry(const void *a, const void *b) {
    const FontEntry *x = a, *y = b;
    int c = strcasecmp(x->family, y->family);
    if (c) return c;
    if (x->italic != y->italic) return x->italic - y->italic;
    return x->weight - y->weight;
}

static void scan_all(Cat *c, Ctx *x, const char *own, const char *home) {
    if (x->write) out_add(&x->out, CACHE_MAGIC, strlen(CACHE_MAGIC));
    if (own && own[0]) scan_dir(c, x, own, 0);
    scan_dir(c, x, "/usr/share/fonts", 0);
    scan_dir(c, x, "/usr/local/share/fonts", 0);
    if (home) {
        char p[600];
        snprintf(p, sizeof p, "%s/.local/share/fonts", home);
        scan_dir(c, x, p, 0);
        snprintf(p, sizeof p, "%s/.fonts", home);
        scan_dir(c, x, p, 0);
    }
}

static void ctx_free(Ctx *x) {
    free(x->text);
    free(x->orig);
    free(x->recs);
    free(x->out.p);
}

/* ---- the first catalog, built on a thread of its own (fonts_scan_async) ----
 *
 * Without a cache (the first session of this version) the scan reads a few pages of every font file; on a cold, busy
 * disk that was 9.7 s of the main thread inside the first layout (QA ws229). Started at the beginning of the session,
 * the scan runs while the theme loads. Until it is done, text layout doesn't wait for it (fonts_ready): a character
 * Inter lacks is drawn with Inter's missing glyph for that moment; when the catalog is there the main loop adopts it
 * (fonts_bg_dispatch) and every text is laid out and painted again. Every other caller of fonts_list (the Terminal,
 * lord.fonts, the coverage check of Emoji & Symbols) waits for the thread instead, as for a scan of its own. */
enum { BG_NONE, BG_RUNNING, BG_DONE, BG_ADOPTED };
static pthread_mutex_t bg_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t bg_cv = PTHREAD_COND_INITIALIZER;
static atomic_int bg_state = BG_NONE;          /* read without the lock by fonts_ready's first look */
static int bg_fd = -1, bg_missed;
static Cat bg_cat;
static Ctx bg_ctx;
static char bg_own[512], bg_home[600];

static void *bg_run(void *arg) {
    (void)arg;
    Cat c = { calloc(MAX_ENTRIES, sizeof *c.e), 0 };
    Ctx x = { .write = cache_path[0] && cache_save };
    if (c.e) { cache_load(&x); scan_all(&c, &x, bg_own[0] ? bg_own : NULL, bg_home[0] ? bg_home : NULL); }
    pthread_mutex_lock(&bg_mu);
    /* the main loop's wake-up, before BG_DONE: whoever sees BG_DONE (and may then close the fd) knows it was written */
    uint64_t one = 1;
    if (write(bg_fd, &one, sizeof one) < 0) {}
    bg_cat = c;
    bg_ctx = x;
    bg_state = BG_DONE;
    pthread_cond_broadcast(&bg_cv);
    pthread_mutex_unlock(&bg_mu);
    return NULL;
}

int fonts_scan_async(const char *own, const char *home) {
    if (scanned || bg_state != BG_NONE) return -1;
    snprintf(bg_own, sizeof bg_own, "%s", own ? own : "");
    snprintf(bg_home, sizeof bg_home, "%s", home ? home : "");
    bg_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (bg_fd < 0) return -1;
    bg_state = BG_RUNNING;
    pthread_t th;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, &old);             /* signals stay with the main thread */
    int e = pthread_create(&th, &at, bg_run, NULL);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    pthread_attr_destroy(&at);
    if (e) { bg_state = BG_NONE; close(bg_fd); bg_fd = -1; return -1; }
    return 0;
}

static void finish(Cat *c, Ctx *x) {
    FontEntry *old = entries;
    entries = c->e;
    nentries = c->n;
    qsort(entries, (size_t)nentries, sizeof *entries, cmp_entry);
    FontEntry *fit = realloc(entries, (size_t)(nentries ? nentries : 1) * sizeof *entries);
    if (fit) entries = fit;
    free(old);
    if (x->write && !x->out.bad && x->out.p && (!x->orig || strcmp(x->orig, x->out.p))) cache_save(cache_path, x->out.p, x->out.n);
    scanned = 1;
}

/* waits for the thread if it still runs, then takes its catalog (main thread) */
static void bg_take(void) {
    if (bg_state == BG_NONE || bg_state == BG_ADOPTED) return;
    pthread_mutex_lock(&bg_mu);
    while (bg_state == BG_RUNNING) pthread_cond_wait(&bg_cv, &bg_mu);
    Cat c = bg_cat;
    Ctx x = bg_ctx;
    bg_state = BG_ADOPTED;
    pthread_mutex_unlock(&bg_mu);
    if (c.e && !scanned) finish(&c, &x);       /* no memory on the thread: fonts_list scans here, as before */
    else free(c.e);
    ctx_free(&x);
}

int fonts_ready(void) {
    if (scanned || bg_state != BG_RUNNING) return 1;
    pthread_mutex_lock(&bg_mu);
    int running = bg_state == BG_RUNNING;
    pthread_mutex_unlock(&bg_mu);
    if (running) bg_missed = 1;
    return !running;
}

int fonts_bg_fd(void) { return bg_fd; }

#ifdef FONTS_TEST
/* tests/fonts_cache_test.c: the next fonts_list scans again (with the cache, if one is set) */
void fonts_test_reset(void) {
    bg_take();
    if (bg_fd >= 0) { close(bg_fd); bg_fd = -1; }
    free(entries);
    entries = NULL;
    nentries = scanned = 0;
    bg_state = BG_NONE;
    bg_missed = 0;
}
#endif

int fonts_bg_dispatch(void) {
    if (bg_fd < 0) return 0;
    uint64_t v;
    if (read(bg_fd, &v, sizeof v) < 0 && errno == EAGAIN) return 0;   /* not done yet */
    bg_take();
    close(bg_fd);
    bg_fd = -1;
    int m = bg_missed;
    bg_missed = 0;
    return m;
}

const FontEntry *fonts_list(int force, int *count) {
    bg_take();
    if (!scanned || force) {
        /* scanned into a full-size table, then cut to what was found (MAX_ENTRIES is 5.8 MB, and the touched
         * part stayed resident as huge pages: 0.8.9.1). A rescan builds a new table and frees the old one. */
        FontEntry *old = entries;
        Cat c = { calloc(MAX_ENTRIES, sizeof *c.e), 0 };
        if (c.e) {                          /* no memory: the old list stays as it was */
            /* a rescan (force: the person installed a font) reads every file again; the first one walks the cache */
            Ctx x = { .write = cache_path[0] && cache_save };
            if (!force) cache_load(&x);
            scan_all(&c, &x, builtin, getenv("HOME"));
            entries = old;
            finish(&c, &x);
            ctx_free(&x);
        }
        scanned = 1;
    }
    *count = nentries;
    return entries;
}

const FontEntry *fonts_pick(const char *family, int bold, int italic) {
    int n;
    const FontEntry *l = fonts_list(0, &n), *best = NULL;
    int best_score = 1 << 30;
    int want = bold ? 700 : 400;
    for (int i = 0; i < n; i++) {
        if (strcasecmp(l[i].family, family)) continue;
        int score = abs(l[i].weight - want) + (l[i].italic != italic) * 2000;
        if (score < best_score) { best_score = score; best = &l[i]; }
    }
    return best;
}

const FontEntry *fonts_by_ps(const char *ps) {
    int n;
    const FontEntry *l = fonts_list(0, &n);
    for (int i = 0; i < n; i++) if (!strcasecmp(l[i].ps, ps)) return &l[i];
    /* some terminal emulators save the name without hyphens: "JetBrainsMonoNL-Regular" vs family */
    char fam[64];
    snprintf(fam, sizeof fam, "%s", ps);
    char *dash = strchr(fam, '-');
    if (dash) *dash = 0;
    for (int i = 0; i < n; i++) {
        char flat[64];
        size_t k = 0;
        for (const char *s = l[i].family; *s && k + 1 < sizeof flat; s++) if (*s != ' ') flat[k++] = *s;
        flat[k] = 0;
        if (!strcasecmp(flat, fam)) return fonts_pick(l[i].family, dash && strcasestr(dash + 1, "bold"), dash && strcasestr(dash + 1, "italic"));
    }
    return NULL;
}

const FontEntry *fonts_color(void) {
    int n;
    const FontEntry *l = fonts_list(0, &n);
    for (int i = 0; i < n; i++) if (l[i].color) return &l[i];
    return NULL;
}
