#include "store.h"
#include "age.h"
#include "crypt.h"
#include "../errcode.h"
#include "../pkg/crypto.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <monocypher.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include "bkgate.h"

#ifndef HOLE
#define HOLE     (16u << 20)            /* a hole from here on isn't sealed as zeros */
#endif
#ifndef SEG_LEAST
#define SEG_LEAST 128                   /* lines of a segment */
#define SEG_EACH 1024                   /* about: one path in so many ends it */
#endif
#define SEG_MOST 8192
#define SEG_BYTES (4u << 20)
#define SEG_READ (16u << 20)            /* the longest segment read */
#define FILE_READ (256u << 20)          /* the longest .list, .use or index */
#define HEAD_MAX 2048
#define PARTS_MOST 4096                 /* parts of a file, after which holes are sealed as zeros */
#define FLUSH_AFTER (256u << 20)        /* after a file as large as this, what was done is noted down */
#define SMALL_MOST 64                   /* so many pieces under SMALL_SIZE are put together again */
#define SMALL_SIZE (4u << 20)
#define NAME 33

/* ---- what changes a disk ---- */
#ifdef BST_TEST
int (*bst_step)(const char *what);
#define STEP(what) do { int e_ = bst_step ? bst_step(what) : 0; if (e_) { errno = e_; return -1; } } while (0)
#else
#define STEP(what) do { } while (0)
#endif
static int put_all(int fd, const void *p, size_t n) {
    STEP("write");
    for (const char *b = p; n;) {
        ssize_t k = write(fd, b, n);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) { if (!k) errno = EIO; return -1; }
        b += k; n -= (size_t)k;
    }
    return 0;
}
/* a file system that can't tell isn't a failure (engine.c flushed) */
static int flush(int fd, int all) {
    STEP(all ? "syncfs" : "fsync");
    int r;
    while ((r = all ? syncfs(fd) : fsync(fd)) && errno == EINTR) {}
    return r && (errno == EIO || errno == ENOSPC || errno == EDQUOT) ? -1 : 0;
}
static int ren(int d1, const char *a, int d2, const char *b) { STEP("rename"); return renameat(d1, a, d2, b); }
static int del(int d, const char *a) { STEP("unlink"); return unlinkat(d, a, 0) && errno != ENOENT ? -1 : 0; }
static int no_room(int e) { return e == ENOSPC || e == EDQUOT; }

/* a folder in d, never through a link */
static int sub(int d, const char *name, int make) {
    int fd = openat(d, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd >= 0 || errno != ENOENT || !make) return fd;
    STEP("mkdir");
    if (mkdirat(d, name, 0700) && errno != EEXIST) return -1;
    return openat(d, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}
static int fresh(int d, const char *name) {
    STEP("create");
    return openat(d, name, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
}
/* a plain file, and nothing else, to read */
static int plain(int d, const char *name, struct stat *st) {
    int fd = d < 0 ? -1 : openat(d, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (fd >= 0 && (fstat(fd, st) || !S_ISREG(st->st_mode))) { close(fd); errno = EINVAL; fd = -1; }
    return fd;
}
static int read_at(int fd, void *p, size_t n, off_t at) {
    for (char *b = p; n;) {
        ssize_t k = pread(fd, b, n, at);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) { if (!k) errno = EIO; return -1; }
        b += k; at += k; n -= (size_t)k;
    }
    return 0;
}
/* the whole of it, with a 0 after. NULL: errno, ENOENT when it isn't there */
static char *whole(int d, const char *name, size_t max, size_t *n) {
    struct stat st;
    int fd = plain(d, name, &st), e = EFBIG;
    if (fd < 0) return NULL;
    char *b = (uint64_t)st.st_size <= max ? malloc((size_t)st.st_size + 1) : NULL;
    if (b && read_at(fd, b, (size_t)st.st_size, 0)) { e = errno == ENOENT ? EIO : errno; free(b); b = NULL; }
    close(fd);
    if (b) b[*n = (size_t)st.st_size] = 0; else errno = e;
    return b;
}
/* all or nothing, and on the disk: through a name of its own */
static int file_put(int d, const char *name, const void *p, size_t n) {
    char tmp[80];
    snprintf(tmp, sizeof tmp, ".part-%s", name);
    if (del(d, tmp)) return -1;
    int fd = fresh(d, tmp), r, e;
    if (fd < 0) return -1;
    r = put_all(fd, p, n) || flush(fd, 0) ? -1 : 0;
    e = errno;
    if (close(fd) && !r) { r = -1; e = errno; }
    if (!r && ren(d, tmp, d, name)) { r = -1; e = errno; }
    if (r) { del(d, tmp); errno = e; return -1; }
    return flush(d, 0);
}

/* ---- text ---- */
typedef struct { char *p; size_t n, cap; int bad; } Buf;
static void add(Buf *b, const void *p, size_t n) {
    if (b->bad) return;
    if (b->n + n + 1 > b->cap) {
        size_t c = b->cap ? b->cap : 4096;
        while (c < b->n + n + 1) c *= 2;
        char *q = realloc(b->p, c);
        if (!q) { b->bad = 1; return; }
        b->p = q; b->cap = c;
    }
    if (n) memcpy(b->p + b->n, p, n);
    b->p[b->n += n] = 0;
}
static void adds(Buf *b, const char *s) { add(b, s, strlen(s)); }
__attribute__((format(printf, 2, 3)))
static void addf(Buf *b, const char *fmt, ...) {
    char t[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof t) b->bad = 1; else add(b, t, (size_t)n);
}
static void addhex(Buf *b, const uint8_t *p, size_t n) { char t[129]; hex_encode(p, n, t); add(b, t, 2 * n); }
static int odd(unsigned char c) { return c < 0x20 || c == 0x7f || c == '\\'; }
static void addpath(Buf *b, const char *p) {
    for (; *p; p++) if (odd((unsigned char)*p)) addf(b, "\\%03o", (unsigned)(unsigned char)*p); else add(b, p, 1);
}

/* readers: each takes exactly what is written above and nothing else. p goes past the letter `end` */
typedef struct { const char *p, *e; } In;
static int lit(In *i, const char *s) { size_t n = strlen(s); if ((size_t)(i->e - i->p) < n || memcmp(i->p, s, n)) return -1; i->p += n; return 0; }
static int num(In *i, char end, uint64_t *v) {
    const char *s = i->p;
    *v = 0;
    for (; i->p < i->e && *i->p >= '0' && *i->p <= '9'; i->p++) if (__builtin_mul_overflow(*v, 10, v) || __builtin_add_overflow(*v, (uint64_t)(*i->p - '0'), v)) return -1;
    if (i->p == s || (*s == '0' && i->p > s + 1) || *v > INT64_MAX || i->p == i->e || *i->p != end) return -1;
    i->p++;
    return 0;
}
static int hexs(In *i, char end, uint8_t *out, size_t n) {
    if ((size_t)(i->e - i->p) < 2 * n + 1 || i->p[2 * n] != end) return -1;
    for (size_t k = 0; k < 2 * n; k++) {
        char c = i->p[k];
        int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0) return -1;
        out[k / 2] = (uint8_t)(k & 1 ? out[k / 2] | v : v << 4);
    }
    i->p += 2 * n + 1;
    return 0;
}
static int text(In *i, char end, char *out, size_t n) {
    size_t k = 0;
    for (; i->p < i->e && *i->p != end; i->p++) {
        unsigned char c = (unsigned char)*i->p;
        if (c == '\\') {
            if (i->e - i->p < 4) return -1;
            unsigned v = 0;
            for (int j = 1; j < 4; j++) { if (i->p[j] < '0' || i->p[j] > '7') return -1; v = v * 8 + (unsigned)(i->p[j] - '0'); }
            if (!v || v > 255 || !odd((unsigned char)v)) return -1;
            c = (unsigned char)v;
            i->p += 3;
        } else if (odd(c)) return -1;
        if (k + 1 >= n) return -1;
        out[k++] = (char)c;
    }
    if (i->p == i->e) return -1;
    i->p++;
    out[k] = 0;
    return 0;
}
/* as bk_rel_valid, but names may have control characters: the home's can */
static int path_ok(const char *s) {
    if (!*s) return 0;
    for (;;) {
        size_t k = strcspn(s, "/");
        if (!k || k > NAME_MAX || (k == 1 && s[0] == '.') || (k == 2 && s[0] == '.' && s[1] == '.')) return 0;
        if (!s[k]) return 1;
        s += k + 1;
    }
}
/* the walk's order: a folder, all that is in it, and then what comes after */
static int path_cmp(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    int x = !*a ? 0 : *a == '/' ? 1 : 1 + (int)(unsigned char)*a, y = !*b ? 0 : *b == '/' ? 1 : 1 + (int)(unsigned char)*b;
    return x - y;
}
static int inside(const char *p, const char *dir) { size_t n = strlen(dir); return !n || (!strncmp(p, dir, n) && p[n] == '/'); }

typedef struct { int hole; uint8_t piece[16]; uint64_t from, len, plain; uint8_t sha[32]; } Part;
static void addpart(Buf *b, const Part *p) {
    if (p->hole) { addf(b, "0:%llu", (unsigned long long)p->plain); return; }
    addhex(b, p->piece, 16);
    addf(b, ":%llu:%llu:", (unsigned long long)p->from, (unsigned long long)p->len);
    addhex(b, p->sha, 32);
}
static int part_in(In *i, char end, Part *p) {
    memset(p, 0, sizeof *p);
    if (!lit(i, "0:")) { p->hole = 1; return num(i, end, &p->plain) || !p->plain ? -1 : 0; }
    return hexs(i, ':', p->piece, 16) || num(i, ':', &p->from) || num(i, ':', &p->len) || hexs(i, end, p->sha, 32) || age_plain_size(p->len, &p->plain) ||
           !p->plain || p->from > BST_PART || p->len > BST_PART - p->from ? -1 : 0;
}

typedef struct {
    char kind;
    unsigned mode;
    int64_t sec; long nsec;
    uint64_t size, made;
    uint8_t sha[32];
    const char *parts, *pend;           /* in the text itself: up to pend, with its last letter. NULL: an empty file */
    char path[PATH_MAX], target[PATH_MAX];
} Line;
/* the next part of a file's line. 1, 0 no more, -1 */
static int part_next(In *i, Part *p) {
    if (i->p == i->e) return 0;
    const char *c = memchr(i->p, ',', (size_t)(i->e - i->p));
    return part_in(i, c ? ',' : ' ', p) || (c && i->p == i->e) ? -1 : 1;
}
/* A line, and where the next one is. -1: it isn't one */
static int line_in(In *i, Line *l) {
    uint64_t v;
    if (i->e - i->p < 7) return -1;
    l->kind = i->p[0];
    if ((l->kind != 'd' && l->kind != 'l' && l->kind != 'f') || i->p[1] != ' ' || i->p[6] != ' ') return -1;
    l->mode = 0;
    for (int k = 2; k < 6; k++) { if (i->p[k] < '0' || i->p[k] > '7') return -1; l->mode = l->mode * 8 + (unsigned)(i->p[k] - '0'); }
    i->p += 7;
    int neg = !lit(i, "-");
    if (num(i, '.', &v) || (neg && !v)) return -1;
    l->sec = neg ? -(int64_t)v : (int64_t)v;
    if (i->e - i->p < 10 || i->p[9] != ' ') return -1;
    l->nsec = 0;
    for (int k = 0; k < 9; k++) { if (i->p[k] < '0' || i->p[k] > '9') return -1; l->nsec = l->nsec * 10 + (i->p[k] - '0'); }
    i->p += 10;
    l->size = l->made = 0;
    l->parts = l->pend = NULL;
    l->target[0] = 0;
    memset(l->sha, 0, 32);
    if (l->kind == 'f') {
        if (num(i, ' ', &l->size) || num(i, ' ', &l->made)) return -1;
        if (!l->size) { if (lit(i, "- - ")) return -1; }
        else {
            if (hexs(i, ' ', l->sha, 32)) return -1;
            const char *sp = memchr(i->p, ' ', (size_t)(i->e - i->p));
            if (!sp) return -1;
            In q = { i->p, sp + 1 };
            Part p;
            uint64_t sum = 0;
            int r, n = 0, was = 0;
            for (l->parts = i->p, l->pend = sp + 1; (r = part_next(&q, &p)) > 0; n++, was = p.hole)
                if ((p.hole && was) || n > 3 * PARTS_MOST || __builtin_add_overflow(sum, p.plain, &sum)) return -1;
            if (r < 0 || !n || sum != l->size) return -1;
            i->p = sp + 1;
        }
    }
    if (text(i, l->kind == 'l' ? '\t' : '\n', l->path, sizeof l->path) || !path_ok(l->path)) return -1;
    return l->kind == 'l' && (text(i, '\n', l->target, sizeof l->target) || !l->target[0]) ? -1 : 0;
}

/* ---- the segments of a list ---- */
typedef struct { Part part; uint32_t lines; uint8_t sha[32]; char *first; } Seg;       /* sha: of its text */
typedef struct { Seg *v; int n, cap; } Segs;
static void segs_free(Segs *s) { for (int i = 0; i < s->n; i++) free(s->v[i].first); free(s->v); memset(s, 0, sizeof *s); }
static int segs_add(Segs *s, const Seg *g) {
    if (s->n == s->cap) {
        int c = s->cap ? s->cap * 2 : 64;
        Seg *q = realloc(s->v, (size_t)c * sizeof *q);
        if (!q) return -1;
        s->v = q; s->cap = c;
    }
    s->v[s->n] = *g;
    if (!(s->v[s->n].first = strdup(g->first))) return -1;
    s->n++;
    return 0;
}
static int segs_all(Segs *to, const Segs *from) { for (int i = 0; i < from->n; i++) if (segs_add(to, &from->v[i])) return -1; return 0; }
static void addseg(Buf *b, const Seg *g) {
    adds(b, "s ");
    addpart(b, &g->part);
    addf(b, " %u ", g->lines);
    addhex(b, g->sha, 32);
    adds(b, " ");
    addpath(b, g->first);
    adds(b, "\n");
}
static int seg_in(In *i, Seg *g, char first[PATH_MAX]) {
    uint64_t v;
    if (lit(i, "s ") || part_in(i, ' ', &g->part) || g->part.hole || g->part.plain > SEG_READ || num(i, ' ', &v) || !v || v > SEG_MOST || hexs(i, ' ', g->sha, 32) ||
        text(i, '\n', first, PATH_MAX) || !path_ok(first)) return -1;
    g->lines = (uint32_t)v;
    g->first = first;
    return 0;
}
/* The text of a segment: as many lines as it says, in order, from its first path to before `next` (NULL: none). at: where each line begins, or NULL. -1 */
static int seg_ok(const char *p, size_t n, const Seg *g, const char *next, uint32_t *at) {
    Line *l = malloc(2 * sizeof *l);
    if (!l) return -1;
    In i = { p, p + n };
    uint32_t k = 0;
    int r = 0;
    for (; !r && i.p < i.e; k++) {
        if (at && k < g->lines) at[k] = (uint32_t)(i.p - p);
        r = k >= g->lines || line_in(&i, &l[k & 1]) || (k ? path_cmp(l[(k + 1) & 1].path, l[k & 1].path) >= 0 : strcmp(l[0].path, g->first) != 0) ? -1 : 0;
    }
    if (!r && (k != g->lines || (next && path_cmp(l[(k + 1) & 1].path, next) >= 0))) r = -1;
    free(l);
    return r;
}

/* ---- pieces ---- */
typedef struct {
    uint8_t name[16], sha[32];
    uint64_t size, live;
    uint32_t refs;                      /* .use files that name it (thinning) */
    uint8_t have, used, redo, bad;      /* have: it is there, whole; redo: what is in it is copied again */
} Piece;
typedef struct { Piece *v; uint32_t n, cap, *slot, nslot; } Table;
static void table_free(Table *t) { free(t->v); free(t->slot); memset(t, 0, sizeof *t); }
/* (their names are random; whoever makes them alike only makes it slow) */
static uint32_t spot(const uint8_t name[16]) { uint64_t a, b; memcpy(&a, name, 8); memcpy(&b, name + 8, 8); a = (a ^ (b * 0x9e3779b97f4a7c15ull)) * 0xff51afd7ed558ccdull; return (uint32_t)(a >> 32); }
static Piece *find(const Table *t, const uint8_t name[16]) {
    for (uint32_t i = t->nslot ? spot(name) & (t->nslot - 1) : 0; t->nslot && t->slot[i]; i = (i + 1) & (t->nslot - 1))
        if (!memcmp(t->v[t->slot[i] - 1].name, name, 16)) return &t->v[t->slot[i] - 1];
    return NULL;
}
static Piece *enter(Table *t, const uint8_t name[16]) {
    Piece *p = find(t, name);
    if (p) return p;
    if (t->n == t->cap) {
        uint32_t c = t->cap ? t->cap * 2 : 256;
        Piece *v = realloc(t->v, c * sizeof *v);
        if (!v) return NULL;
        t->v = v;
        uint32_t *s = calloc((size_t)c * 2, sizeof *s);
        if (!s) return NULL;
        free(t->slot);
        t->slot = s; t->nslot = c * 2; t->cap = c;
        for (uint32_t k = 0; k < t->n; k++) { uint32_t i = spot(v[k].name) & (t->nslot - 1); while (s[i]) i = (i + 1) & (t->nslot - 1); s[i] = k + 1; }
    }
    p = &t->v[t->n++];
    memset(p, 0, sizeof *p);
    memcpy(p->name, name, 16);
    uint32_t i = spot(name) & (t->nslot - 1);
    while (t->slot[i]) i = (i + 1) & (t->nslot - 1);
    t->slot[i] = t->n;
    return p;
}
static void addpiece(Buf *b, const Piece *p) {
    addhex(b, p->name, 16);
    addf(b, " %llu ", (unsigned long long)p->size);
    addhex(b, p->sha, 32);
    adds(b, "\n");
}
static int piece_in(In *i, Piece *p) { memset(p, 0, sizeof *p); return hexs(i, ' ', p->name, 16) || num(i, ' ', &p->size) || !p->size || hexs(i, '\n', p->sha, 32) ? -1 : 0; }
/* its folder, open. out: its own name */
static int piece_dir(int data, const uint8_t name[16], int make, char out[NAME]) {
    char two[3];
    hex_encode(name, 16, out);
    memcpy(two, out, 2);
    two[2] = 0;
    return sub(data, two, make);
}
static int piece_open(int data, const uint8_t name[16], struct stat *st) {
    char t[NAME] = "";
    int d = data < 0 ? -1 : piece_dir(data, name, 0, t), fd = plain(d, t, st);
    if (d >= 0) close(d);
    return fd;
}
static int piece_del(int data, const uint8_t name[16]) {
    char t[NAME];
    int d = piece_dir(data, name, 0, t), r = d < 0 ? -1 : del(d, t);
    if (d >= 0) close(d);
    return r;
}

/* ---- .use ---- */
static const char SIGN[] = "LordOS backup 2 signature";         /* with its 0 */
#define MSG (sizeof SIGN + 32)
typedef struct {
    uint8_t set[16], signer[32], before_sha[32], list_sha[32], pieces_sha[32], sig[64];
    uint32_t n;
    char job[NAME_MAX + 1], id[BK_ID_LEN], before[BK_ID_LEN];
    uint64_t files, bytes, fresh, made, list_size, pieces, total;
    size_t head;                        /* bytes up to the pieces */
    int trusted;                        /* signed by a computer of the set, of this job */
} Use;
static void use_head(Buf *b, const Use *u) {
    adds(b, "LordOS backup 2\nset ");
    addhex(b, u->set, 16);
    addf(b, " %u\njob ", u->n);
    addpath(b, u->job);
    addf(b, "\nid %s\nmade %llu\nbefore ", u->id, (unsigned long long)u->made);
    if (u->before[0]) { addf(b, "%s ", u->before); addhex(b, u->before_sha, 32); } else adds(b, "-");
    addf(b, "\nfiles %llu\nbytes %llu\nfresh %llu\nlist %llu ", (unsigned long long)u->files, (unsigned long long)u->bytes, (unsigned long long)u->fresh, (unsigned long long)u->list_size);
    addhex(b, u->list_sha, 32);
    addf(b, "\npieces %llu %llu ", (unsigned long long)u->pieces, (unsigned long long)u->total);
    addhex(b, u->pieces_sha, 32);
    adds(b, "\nsigner ");
    addhex(b, u->signer, 32);
    adds(b, "\n");
}
/* what is signed: the head up to there, by its hash */
static void to_sign(const char *p, size_t n, uint8_t m[MSG]) { memcpy(m, SIGN, sizeof SIGN); sha256(p, n, m + sizeof SIGN); }
static int use_in(const char *p, size_t n, const BkSealed *k, Use *u) {
    memset(u, 0, sizeof *u);
    static const char S[] = "\nsignature ";
    const char *s = memmem(p, n < HEAD_MAX ? n : HEAD_MAX, S, sizeof S - 1);
    if (!s) return -1;
    size_t body = (size_t)(s + 1 - p);
    In i = { s + sizeof S - 1, p + n };
    if (hexs(&i, '\n', u->sig, 64)) return -1;
    u->head = (size_t)(i.p - p);
    /* before anything else is made of what somebody wrote: who did? */
    int by = 0;
    if (k) {
        uint8_t m[MSG];
        to_sign(p, body, m);
        for (int j = 0; j < k->nsigners && !by; j++) if (!crypto_eddsa_check(u->sig, k->signers[j], m, sizeof m)) by = j + 1;
    }
    uint64_t v;
    i = (In){ p, p + body };
    if (lit(&i, "LordOS backup 2\nset ") || hexs(&i, ' ', u->set, 16) || num(&i, '\n', &v) || !v || v > UINT32_MAX) return -1;
    u->n = (uint32_t)v;
    if (lit(&i, "job ") || text(&i, '\n', u->job, sizeof u->job) || !path_ok(u->job) || strchr(u->job, '/') || lit(&i, "id ") || text(&i, '\n', u->id, sizeof u->id) || !bk_id_valid(u->id) ||
        lit(&i, "made ") || num(&i, '\n', &u->made) || lit(&i, "before ")) return -1;
    if (lit(&i, "-\n") && (text(&i, ' ', u->before, sizeof u->before) || !bk_id_valid(u->before) || hexs(&i, '\n', u->before_sha, 32))) return -1;
    if (lit(&i, "files ") || num(&i, '\n', &u->files) || lit(&i, "bytes ") || num(&i, '\n', &u->bytes) || lit(&i, "fresh ") || num(&i, '\n', &u->fresh) ||
        lit(&i, "list ") || num(&i, ' ', &u->list_size) || hexs(&i, '\n', u->list_sha, 32) || lit(&i, "pieces ") || num(&i, ' ', &u->pieces) || num(&i, ' ', &u->total) ||
        hexs(&i, '\n', u->pieces_sha, 32) || lit(&i, "signer ") || hexs(&i, '\n', u->signer, 32) || i.p != i.e) return -1;
    u->trusted = by && !memcmp(k->signers[by - 1], u->signer, 32) && !memcmp(k->set, u->set, 16) && k->job && !strcmp(k->job, u->job);
    return 0;
}
/* the pieces: as many as it says, in order, and the ones that were signed. fn != 0 stops: -1 too */
static int use_pieces(const char *p, size_t n, const Use *u, int (*fn)(void *ud, const Piece *p), void *ud) {
    uint8_t h[32], was[16] = { 0 };
    uint64_t c = 0, sum = 0;
    sha256(p + u->head, n - u->head, h);
    if (memcmp(h, u->pieces_sha, 32)) return -1;
    In i = { p + u->head, p + n };
    for (Piece q; i.p < i.e; c++) {
        if (piece_in(&i, &q) || (c && memcmp(was, q.name, 16) >= 0) || (fn && fn(ud, &q)) || __builtin_add_overflow(sum, q.size, &sum)) return -1;
        memcpy(was, q.name, 16);
    }
    return c == u->pieces && sum == u->total ? 0 : -1;
}
static char *use_file(int bdir, const char *id, const BkSealed *k, Use *u, size_t *n) {
    char name[BK_ID_LEN + 8];
    snprintf(name, sizeof name, "%s.use", id);
    char *b = whole(bdir, name, FILE_READ, n);
    if (b && (use_in(b, *n, k, u) || strcmp(u->id, id))) { free(b); b = NULL; errno = EBADMSG; }
    return b;
}
/* only its head */
static int use_peek(int bdir, const char *id, const BkSealed *k, Use *u) {
    char name[BK_ID_LEN + 8], b[HEAD_MAX + 256];
    struct stat st;
    snprintf(name, sizeof name, "%s.use", id);
    int fd = plain(bdir, name, &st);
    ssize_t n = fd < 0 ? -1 : pread(fd, b, sizeof b, 0);
    if (fd >= 0) close(fd);
    if (n < 0) return -1;
    if (n && !use_in(b, (size_t)n, k, u) && !strcmp(u->id, id)) return 0;
    errno = EBADMSG;
    return -1;
}

static int by_id(const void *a, const void *b) { return strcmp(a, b); }
static DIR *dir_of(int dir) {
    int fd = dir < 0 ? -1 : openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d && fd >= 0) close(fd);
    return d;
}
/* the names <id>.use there are, oldest first. -1: it can't be read */
static int use_ids(int bdir, char (*ids)[BK_ID_LEN], int max) {
    DIR *d = dir_of(bdir);
    if (!d) return -1;
    int n = 0;
    errno = 0;
    for (struct dirent *e; (e = readdir(d));) {
        char id[BK_ID_LEN];
        if (strlen(e->d_name) != BK_ID_LEN - 1 + 4 || strcmp(e->d_name + BK_ID_LEN - 1, ".use")) continue;
        memcpy(id, e->d_name, BK_ID_LEN - 1);
        id[BK_ID_LEN - 1] = 0;
        if (!bk_id_valid(id)) continue;
        if (n == max) { errno = E2BIG; break; }
        memcpy(ids[n++], id, BK_ID_LEN);
    }
    if (errno) n = -1;
    closedir(d);
    if (n > 0) qsort(ids, (size_t)n, BK_ID_LEN, by_id);
    return n;
}

/* ---- what there was before: an index in the home ---- */
/* <state>/index: "LordOS index 2\nid ID\nuse SHA256\n" and the segments, whose text is in <state>/seg/<sha256>. index.next is what a run is writing, and `part`
 * what the interrupted ones did (its segments needn't be in order); `pieces` what those finished; `bad` what a check found wrong; `roots` the sources;
 * `places` what the last backup, and each earlier one that has something to tell, said of its outside sources: "ID JSON\n" */
static const char IDX[] = "LordOS index 2\nid ";
static int index_read(int st, const char *name, char id[BK_ID_LEN], uint8_t use[32], Segs *out) {
    size_t n;
    char *b = whole(st, name, FILE_READ, &n), *first = malloc(PATH_MAX);
    int r = -1;
    if (b && first) {
        In i = { b, b + n };
        r = lit(&i, IDX) || text(&i, '\n', id, BK_ID_LEN) || lit(&i, "use ") || hexs(&i, '\n', use, 32) ? -1 : 0;
        for (Seg g; !r && i.p < i.e;) {
            if (seg_in(&i, &g, first)) { if (id[0] != '-') r = -1; break; }         /* what was being written may be cut */
            if (segs_add(out, &g)) r = -1;
        }
    }
    free(b);
    free(first);
    return r;
}
static void index_head(Buf *b, const char *id, const uint8_t use[32]) { adds(b, IDX); adds(b, id); adds(b, "\nuse "); addhex(b, use, 32); adds(b, "\n"); }
/* the lines of an index one after the other */
typedef struct { int dir; Segs segs; int i; char *text; In in; Line line; char was[PATH_MAX]; int on, holes; } Old;   /* on: line is the next one; holes: some of it can't be read */
static char *seg_text(int dir, const Seg *g) {
    char t[65];
    uint8_t h[32];
    size_t n = 0;
    hex_encode(g->sha, 32, t);
    char *b = whole(dir, t, SEG_READ, &n);
    if (b) { sha256(b, n, h); if (memcmp(h, g->sha, 32) || seg_ok(b, n, g, NULL, NULL)) { free(b); b = NULL; } }
    return b;
}
static void old_next(Old *o) {
    if (o->on) snprintf(o->was, sizeof o->was, "%s", o->line.path);
    o->on = 0;
    for (;;) {
        while (o->in.p == o->in.e) {
            free(o->text);
            o->text = NULL;
            o->in.p = o->in.e = NULL;
            if (o->i >= o->segs.n) return;
            if ((o->text = seg_text(o->dir, &o->segs.v[o->i++]))) o->in = (In){ o->text, o->text + strlen(o->text) }; else o->holes = 1;
        }
        if (line_in(&o->in, &o->line)) { o->in.p = o->in.e; continue; }
        if (o->was[0] && path_cmp(o->line.path, o->was) <= 0) continue;            /* of an earlier interrupted run */
        o->on = 1;
        return;
    }
}
static void old_open(Old *o, int dir) { free(o->text); o->text = NULL; o->in = (In){ 0 }; o->dir = dir; o->i = o->on = 0; o->was[0] = 0; old_next(o); }
static void old_free(Old *o) { free(o->text); segs_free(&o->segs); o->text = NULL; }
/* up to rel. 1: it is there */
static int old_at(Old *o, const char *rel) {
    while (o->on && path_cmp(o->line.path, rel) < 0) old_next(o);
    return o->on && !strcmp(o->line.path, rel);
}

/* the sources that this computer copied: "FIRST LAST KIND PATH\n", the backups from which to which each was that kind (1 a file or a folder, 2 a link) */
typedef struct { char first[BK_ID_LEN], last[BK_ID_LEN]; int kind; char *path; } Root;
typedef struct { Root *v; int n; } Roots;
static void roots_free(Roots *r) { for (int i = 0; i < r->n; i++) free(r->v[i].path); free(r->v); memset(r, 0, sizeof *r); }
static int root_add(Roots *r, const char *a, const char *b, int kind, const char *path) {
    Root *v = realloc(r->v, (size_t)(r->n + 1) * sizeof *v);
    if (!v) return -1;
    r->v = v;
    snprintf(v[r->n].first, BK_ID_LEN, "%s", a);
    snprintf(v[r->n].last, BK_ID_LEN, "%s", b);
    v[r->n].kind = kind;
    return (v[r->n].path = strdup(path)) ? (r->n++, 0) : -1;
}
static int roots_read(int st, Roots *r) {
    size_t n;
    char *b = whole(st, "roots", 1u << 20, &n), *path = malloc(PATH_MAX), f[BK_ID_LEN], l[BK_ID_LEN];
    int e = b || errno == ENOENT ? 0 : -1;
    uint64_t k;
    memset(r, 0, sizeof *r);
    if (b && path) for (In i = { b, b + n }; i.p < i.e;)
        if (text(&i, ' ', f, sizeof f) || text(&i, ' ', l, sizeof l) || !bk_id_valid(f) || !bk_id_valid(l) || num(&i, ' ', &k) || k < 1 || k > 2 || text(&i, '\n', path, PATH_MAX) || root_add(r, f, l, (int)k, path)) { e = -1; break; }
    free(b);
    free(path);
    return e;
}

/* ---- writing ---- */
typedef struct { int fd; uint8_t name[16]; char tmp[NAME + 8]; uint64_t at; Sha256 sha; } Open;
struct BkStore {
    const BkSealed *k;
    int mfd, data, bdir, st, segd;      /* the folder of the job, data/, backups/, and in the home the state and its segments */
    char id[BK_ID_LEN], before[BK_ID_LEN];
    uint8_t before_sha[32];
    time_t now;
    Table t;
    Old old, part;
    Segs was, segs;                     /* the segments of the last backup, sorted by hash, and this one's */
    Open pack, big, meta;
    int idx, pie;                       /* index.next, pieces: -1, no index is kept */
    Buf seg, line;                      /* the segment being made; the last line, not in it yet */
    uint32_t lines;
    char *first;                        /* PATH_MAX: the path a segment begins with */
    Line *l;                            /* for settle and bst_undo */
    int held;                           /* `line` has one */
    struct { Open *o; uint64_t at; Sha256 sha; } undo;
    uint64_t wrote;
    int why;                            /* what stopped a seal: 1, -1, -2, -3 */
    int broken, resumed, clean;         /* clean: nothing of an interrupted run was there when this one began */
    const char *const *rels; int nrels; uint8_t *kinds;
    BkSaid *said; int nsaid, *ns, nns;  /* bst_say */
};

static int fail(BkStore *s) { int r = no_room(errno) ? -2 : -3; if (r == -3) s->broken = 1; return r; }
/* the home is full, or its state can't be written: the backup goes on, and the next one won't know of it */
static void no_index(BkStore *s) {
    if (s->idx >= 0) close(s->idx);
    if (s->pie >= 0) close(s->pie);
    s->idx = s->pie = -1;
}

static int open_new(BkStore *s, Open *o) {
    if (bkc_random(o->name, 16)) { s->broken = 1; return -3; }
    memcpy(o->tmp, ".part-", 6);
    hex_encode(o->name, 16, o->tmp + 6);
    if ((o->fd = fresh(s->data, o->tmp)) < 0) return fail(s);
    if (!enter(&s->t, o->name)) { s->broken = 1; return -3; }
    o->at = 0;
    sha256_init(&o->sha);
    return 0;
}
static void open_drop(BkStore *s, Open *o) {
    if (o->fd < 0) return;
    close(o->fd);
    o->fd = -1;
    del(s->data, o->tmp);
}
/* it gets its name: whole and on the disk */
static int open_close(BkStore *s, Open *o) {
    if (o->fd < 0) return 0;
    if (!o->at) { open_drop(s, o); return 0; }
    char t[NAME];
    int d = -1, r = flush(o->fd, 0);
    if (!r) {
        posix_fadvise(o->fd, 0, 0, POSIX_FADV_DONTNEED);
        d = piece_dir(s->data, o->name, 1, t);
        r = d < 0 || ren(s->data, o->tmp, d, t) ? -1 : 0;
    }
    if (r) r = fail(s);
    if (d >= 0) close(d);
    if (r) { open_drop(s, o); return r; }
    close(o->fd);
    o->fd = -1;
    Piece *p = find(&s->t, o->name);
    p->size = o->at;
    sha256_final(&o->sha, p->sha);
    p->have = 1;
    s->wrote += o->at;
    if (s->pie >= 0) {
        Buf b = { 0 };
        addpiece(&b, p);
        if (b.bad || put_all(s->pie, b.p, b.n)) no_index(s);
        free(b.p);
    }
    return 0;
}

typedef struct { BkStore *s; Open *o; Sha256 sha; uint64_t n; } Sink;
static int seal_out(void *ud, const uint8_t *p, size_t n) {
    Sink *x = ud;
    if (put_all(x->o->fd, p, n)) { x->s->why = fail(x->s); return -1; }
    sha256_update(&x->sha, p, n);
    sha256_update(&x->o->sha, p, n);
    x->n += n;
    return 0;
}
/* an age file at the end of that piece, or the piece as it was */
static int seal(BkStore *s, Open *o, AgeSource from, void *ud, Part *p) {
    int r = o->fd < 0 ? open_new(s, o) : 0;
    if (r) return r;
    Sink x;
    memset(&x, 0, sizeof x);
    x.s = s;
    x.o = o;
    Sha256 was = o->sha;
    sha256_init(&x.sha);
    s->why = 0;
    if (age_seal(s->k->pub, from, ud, seal_out, &x)) {
        r = s->why ? s->why : -3;
        if (r == -3) s->broken = 1;
        if (ftruncate(o->fd, (off_t)o->at) || lseek(o->fd, (off_t)o->at, SEEK_SET) < 0) { s->broken = 1; return -3; }
        o->sha = was;
        return r;
    }
    memset(p, 0, sizeof *p);
    memcpy(p->piece, o->name, 16);
    p->from = o->at;
    p->len = x.n;
    sha256_final(&x.sha, p->sha);
    o->at += x.n;
    return age_plain_size(p->len, &p->plain) ? (s->broken = 1, -3) : 0;
}

typedef struct { const char *p; size_t n; } Mem;
static long mem_from(void *ud, uint8_t *p, size_t n) { Mem *m = ud; size_t k = m->n < n ? m->n : n; memcpy(p, m->p, k); m->p += k; m->n -= k; return (long)k; }
static int mem_to(void *ud, const uint8_t *p, size_t n) { Buf *b = ud; add(b, p, n); return b->bad; }

static int seg_cmp(const void *a, const void *b) { return memcmp(((const Seg *)a)->sha, ((const Seg *)b)->sha, 32); }
static int seg_end(BkStore *s) {
    if (!s->lines) return 0;
    Seg g = { .lines = s->lines, .first = s->first };
    sha256(s->seg.p, s->seg.n, g.sha);
    Seg *w = s->was.n ? bsearch(&g, s->was.v, (size_t)s->was.n, sizeof *w, seg_cmp) : NULL;
    Piece *p = w ? find(&s->t, w->part.piece) : NULL;
    if (p && p->have && !p->redo && !p->bad && w->part.from + w->part.len <= p->size) g.part = w->part;
    else {
        int r = s->meta.fd >= 0 && s->meta.at >= BST_PACK ? open_close(s, &s->meta) : 0;
        Mem m = { s->seg.p, s->seg.n };
        if (r || (r = seal(s, &s->meta, mem_from, &m, &g.part))) return r;
        p = find(&s->t, g.part.piece);
    }
    p->used = 1;
    if (segs_add(&s->segs, &g)) { s->broken = 1; return -3; }
    if (s->idx >= 0) {
        char t[65];
        struct stat st;
        Buf b = { 0 };
        hex_encode(g.sha, 32, t);
        addseg(&b, &g);
        if (b.bad || ((fstatat(s->segd, t, &st, AT_SYMLINK_NOFOLLOW) || (size_t)st.st_size != s->seg.n) && file_put(s->segd, t, s->seg.p, s->seg.n)) || put_all(s->idx, b.p, b.n)) no_index(s);
        free(b.p);
    }
    s->seg.n = s->lines = 0;
    return 0;
}
/* the line that was waiting goes into the segment */
static int settle(BkStore *s) {
    if (!s->held) return s->broken ? -3 : 0;
    In i = { s->line.p, s->line.p + s->line.n };
    Line *l = s->l;
    int bad = s->line.bad || line_in(&i, l) || i.p != i.e, r = s->lines >= SEG_MOST || s->seg.n >= SEG_BYTES ? seg_end(s) : 0;
    if (r) return r;                    /* no room, perhaps: the line is still there */
    s->held = 0;
    s->undo.o = NULL;
    if (!bad && l->parts) {
        In q = { l->parts, l->pend };
        for (Part p; part_next(&q, &p) > 0;) if (!p.hole) { Piece *x = find(&s->t, p.piece); if (x) x->used = 1; else bad = 1; }
    }
    if (!bad && !s->lines) snprintf(s->first, PATH_MAX, "%s", l->path);
    for (int k = 0; !bad && k < s->nrels; k++) if (!strcmp(s->rels[k], l->path)) s->kinds[k] = l->kind == 'l' ? 2 : 1;
    uint64_t h = 1469598103934665603ull;
    for (const char *c = bad ? "" : l->path; *c; c++) h = (h ^ (unsigned char)*c) * 1099511628211ull;
    h ^= h >> 32;
    if (!bad) add(&s->seg, s->line.p, s->line.n);
    if (bad || s->seg.bad) { s->broken = 1; return -3; }
    s->lines++;
    if ((s->lines >= SEG_LEAST && h % SEG_EACH == 0) || l->size >= FLUSH_AFTER) { r = seg_end(s); if (r == -2) r = 0; }     /* no room: the next one tries */
    return r;
}
static void line_new(BkStore *s, char kind, unsigned mode, long long sec, long nsec) {
    s->line.n = 0;
    s->line.bad = 0;
    addf(&s->line, "%c %04o %lld.%09ld ", kind, mode & 07777, sec, nsec);
}
static int line_done(BkStore *s, const char *rel, const char *target) {
    addpath(&s->line, rel);
    if (target) { adds(&s->line, "\t"); addpath(&s->line, target); }
    adds(&s->line, "\n");
    s->held = 1;
    return 0;
}
int bst_dir(BkStore *s, const char *rel, const struct stat *st) {
    int r = settle(s);
    if (r) return r;
    line_new(s, 'd', st->st_mode, st->st_mtim.tv_sec, st->st_mtim.tv_nsec);
    return line_done(s, rel, NULL);
}
int bst_link(BkStore *s, const char *rel, const struct stat *st, const char *target) {
    int r = settle(s);
    if (r) return r;
    if (!target[0]) return -1;
    line_new(s, 'l', st->st_mode, st->st_mtim.tv_sec, st->st_mtim.tv_nsec);
    return line_done(s, rel, target);
}
static void line_file(BkStore *s, const Line *l, uint64_t made) {
    addf(&s->line, "%llu %llu ", (unsigned long long)l->size, (unsigned long long)made);
    if (l->parts) { addhex(&s->line, l->sha, 32); adds(&s->line, " "); add(&s->line, l->parts, (size_t)(l->pend - l->parts)); } else adds(&s->line, "- - ");
}
static void line_again(BkStore *s, const Line *l) {
    line_new(s, l->kind, l->mode, (long long)l->sec, l->nsec);
    if (l->kind == 'f') line_file(s, l, l->made);
    line_done(s, l->path, l->kind == 'l' ? l->target : NULL);
}
/* are its pieces there? again: and as they should be */
static int pieces_ok(const BkStore *s, const Line *l, int again) {
    if (!l->parts) return 1;
    In q = { l->parts, l->pend };
    int r;
    for (Part p; (r = part_next(&q, &p)) > 0;) {
        const Piece *x = p.hole ? NULL : find(&s->t, p.piece);
        if (!p.hole && (!x || !x->have || p.from + p.len > x->size || (again && (x->redo || x->bad)))) return 0;
    }
    return !r;
}
int bst_same(BkStore *s, const char *rel, const struct stat *st) {
    int r = settle(s);
    if (r) return r;
    Old *o[2] = { &s->part, &s->old };
    for (int i = 0; i < 2; i++) {
        const Line *l = &o[i]->line;
        if (!old_at(o[i], rel) || l->kind != 'f' || l->size != (uint64_t)st->st_size || l->sec != st->st_mtim.tv_sec || l->nsec != st->st_mtim.tv_nsec ||
            l->mode != (st->st_mode & 07777) || !pieces_ok(s, l, 1)) continue;
        line_again(s, l);
        return 1;
    }
    return 0;
}
time_t bst_keep(BkStore *s, const char *rel, uint64_t *size) {
    if (settle(s)) return 0;
    Old *o[2] = { &s->part, &s->old };
    for (int i = 0; i < 2; i++) {
        const Line *l = &o[i]->line;
        if (!old_at(o[i], rel) || l->kind != 'f' || !pieces_ok(s, l, 0)) continue;
        line_again(s, l);
        *size = l->size;
        return l->made ? (time_t)l->made : 1;
    }
    return 0;
}
int bst_keep_top(BkStore *s, const char *rel, int part) {
    int r = settle(s);
    Old *o = part ? &s->part : &s->old;
    if (r) return r;
    if (!old_at(o, rel) || o->line.kind != 'd') return 0;
    line_again(s, &o->line);
    return 1;
}
int bst_keep_part(BkStore *s, const char *rel, int (*want)(void *ud, const char *rel, int dir), void (*did)(void *ud, const char *rel, int64_t size), void *ud) {
    char *dir = malloc(PATH_MAX);       /* the last folder that went in: those above it are in too */
    int r = dir ? settle(s) : -3;
    Old *o = &s->part;
    if (dir) snprintf(dir, PATH_MAX, "%s", rel);
    while (!r && o->on && path_cmp(o->line.path, rel) <= 0) old_next(o);
    for (; !r && o->on && inside(o->line.path, rel); old_next(o)) {
        const Line *l = &o->line;
        size_t up = (size_t)(strrchr(l->path, '/') - l->path);
        if (strncmp(dir, l->path, up) || (dir[up] && dir[up] != '/')) continue;         /* its folder isn't: the run was cut there, or it was left out */
        if ((want && !want(ud, l->path, l->kind == 'd')) || !pieces_ok(s, l, 0)) continue;
        if (l->kind == 'd') snprintf(dir, PATH_MAX, "%s", l->path); else dir[up] = 0;
        line_again(s, l);
        if (did) did(ud, l->path, l->kind == 'd' ? -1 : (int64_t)l->size);
        r = settle(s);
    }
    free(dir);
    return r;
}
int bst_keep_under(BkStore *s, const char *rel, int (*want)(void *ud, const char *rel, int dir), void (*did)(void *ud, const char *rel, int64_t size), void *ud) {
    char *out = calloc(1, PATH_MAX);
    int r = out ? settle(s) : -3;
    Old *o = &s->old;                   /* the last backup; what an interrupted run kept, it kept from there */
    while (!r && o->on && path_cmp(o->line.path, rel) <= 0) old_next(o);
    for (; !r && o->on && inside(o->line.path, rel); old_next(o)) {
        const Line *l = &o->line;
        if (out[0] && inside(l->path, out)) continue;
        if (want && !want(ud, l->path, l->kind == 'd')) { snprintf(out, PATH_MAX, "%s", l->path); continue; }
        if (!pieces_ok(s, l, 0)) { if (did) did(ud, l->path, -2); continue; }
        line_again(s, l);
        if (did) did(ud, l->path, l->kind == 'd' ? -1 : (int64_t)l->size);
        r = settle(s);
    }
    free(out);
    return r;
}
uint64_t bst_wrote(const BkStore *s) { return s->wrote + (s->pack.fd < 0 ? 0 : s->pack.at) + (s->big.fd < 0 ? 0 : s->big.at) + (s->meta.fd < 0 ? 0 : s->meta.at); }

typedef struct { BkStore *s; int fd; off_t at; uint64_t left; Sha256 sha; BstTick tick; void *ud; } From;
static long file_from(void *ud, uint8_t *p, size_t n) {
    From *f = ud;
    size_t got = 0;
    if (n > f->left) n = (size_t)f->left;
    while (got < n) {                   /* fewer only at its end */
        ssize_t k = pread(f->fd, p + got, n - got, f->at);
        if (k < 0 && errno == EINTR) continue;
        if (k < 0) { f->s->why = -1; return -1; }
        if (!k) break;
        f->at += k;
        got += (size_t)k;
    }
    f->left -= got;
    sha256_update(&f->sha, p, got);
    if (got && f->tick && f->tick(f->ud, got)) { f->s->why = 1; return -1; }
    return (long)got;
}
/* from `at`: how far the data goes until a hole that is worth telling. *hole: how long the one right there is */
static off_t data_end(int fd, off_t at, off_t end, off_t *hole) {
    *hole = 0;
    for (off_t from = at; from < end;) {
        off_t h = lseek(fd, from, SEEK_HOLE), d;
        if (h < 0 || h >= end) break;
        if ((d = lseek(fd, h, SEEK_DATA)) < 0) d = errno == ENXIO ? end : h;
        if (d <= h) break;
        if (d > end) d = end;
        if (d - h >= (off_t)HOLE) { if (h == at) *hole = d - h; return h; }
        from = d;
    }
    return end;
}
static void hash_hole(Sha256 *s, uint64_t n) { char t[40]; sha256_update(s, t, (size_t)snprintf(t, sizeof t, "hole %llu\n", (unsigned long long)n)); }
/* the pieces of its own that a file had */
static void drop_parts(BkStore *s, const char *p, const char *e) {
    In q = { p, e };
    for (Part a; part_next(&q, &a) > 0;) {
        Piece *x = a.hole || a.from ? NULL : find(&s->t, a.piece);
        if (x && x->have && !x->used && x->size >= a.len && s->undo.o == &s->big) { piece_del(s->data, x->name); x->have = 0; s->wrote -= x->size; }
    }
}
int bst_file(BkStore *s, const char *rel, const struct stat *st, int fd, BstTick tick, void *ud) {
    int r = settle(s), n = 0, big = st->st_size >= (off_t)BST_OWN;
    Open *o = big ? &s->big : &s->pack;
    if (!r && !big && o->fd >= 0 && o->at >= BST_PACK) r = open_close(s, o);
    if (r) return r;
    s->undo.o = o;
    s->undo.at = o->fd < 0 ? 0 : o->at;
    s->undo.sha = o->sha;
    From f = { .s = s, .fd = fd, .tick = tick, .ud = ud };
    sha256_init(&f.sha);
    Buf parts = { 0 };
    off_t to = 0;                       /* the data goes on up to here */
    for (char c; !r;) {
        off_t hole = 0;
        if (f.at >= to) {
            to = big && n < PARTS_MOST ? data_end(fd, f.at, st->st_size, &hole) : INT64_MAX;
            if (to >= st->st_size && !hole) to = INT64_MAX;         /* to its end, wherever that is by now */
        }
        if (hole) {
            Part p = { .hole = 1, .plain = (uint64_t)hole };
            if (n++) adds(&parts, ",");
            addpart(&parts, &p);
            hash_hole(&f.sha, (uint64_t)hole);
            for (off_t k = hole; k && !r;) { size_t step = k < (off_t)BST_PART ? (size_t)k : BST_PART; if (tick && tick(ud, step)) r = 1; k -= (off_t)step; }
            f.at += hole;
            to = f.at;
            continue;
        }
        ssize_t k = pread(fd, &c, 1, f.at);
        if (k < 0 && errno == EINTR) continue;
        if (k < 0) r = -1;
        if (k <= 0) break;
        if (o->fd >= 0 && o->at > BST_PART - BST_PACK && (r = open_close(s, o))) break;
        /* (what goes around it: the header and its nonce, and 16 bytes of each 64 KB) */
        uint64_t room = BST_PART - (o->fd < 0 ? 0 : o->at), most = (room - AGE_HEAD - 64) / (AGE_CHUNK + 16) * AGE_CHUNK;
        f.left = (uint64_t)(to - f.at) < most ? (uint64_t)(to - f.at) : most;
        Part p;
        if ((r = seal(s, o, file_from, &f, &p))) break;
        if (n++) adds(&parts, ",");
        addpart(&parts, &p);
    }
    if (!r && big) r = open_close(s, o);
    adds(&parts, " ");
    if (!r && parts.bad) { s->broken = 1; r = -3; }
    if (r) { if (!parts.bad) drop_parts(s, parts.p, parts.p + parts.n); bst_undo(s); free(parts.p); return r; }

    Line *l = s->l;
    memset(l, 0, offsetof(Line, path));
    l->size = (uint64_t)f.at;
    if (n) { l->parts = parts.p; l->pend = parts.p + parts.n; sha256_final(&f.sha, l->sha); }
    /* Is it what there was, by what was read now, whatever its date says? Then it is that one: its piece, if it is a good one, and in any case its date */
    uint64_t made = s->now > 0 ? (uint64_t)s->now : 0;
    Old *w[2] = { &s->part, &s->old };
    for (int i = 0; i < 2; i++) {
        const Line *q = &w[i]->line;
        if (!old_at(w[i], rel) || q->kind != 'f' || q->size != l->size || memcmp(q->sha, l->sha, 32)) continue;
        made = q->made;
        if (!n || !pieces_ok(s, q, 1)) break;
        line_new(s, 'f', 0, 0, 0);
        line_file(s, l, made);
        line_done(s, rel, NULL);        /* (for bst_undo: what was just written) */
        s->held = !s->line.bad;
        bst_undo(s);
        l->parts = q->parts;
        l->pend = q->pend;
        break;
    }
    line_new(s, 'f', st->st_mode, st->st_mtim.tv_sec, st->st_mtim.tv_nsec);
    line_file(s, l, made);
    line_done(s, rel, NULL);
    free(parts.p);
    return s->broken ? -3 : 0;
}
void bst_undo(BkStore *s) {
    Open *o = s->undo.o;
    if (s->held && o == &s->big) {      /* what it put in pieces of its own that have their name */
        In i = { s->line.p, s->line.p + s->line.n };
        Line *l = malloc(sizeof *l);
        if (l && !line_in(&i, l) && l->parts) drop_parts(s, l->parts, l->pend);
        free(l);
    }
    s->held = 0;
    s->undo.o = NULL;
    if (!o || o->fd < 0) return;
    if (o == &s->big || !s->undo.at) { open_drop(s, o); return; }
    if (o->at == s->undo.at) return;
    o->sha = s->undo.sha;
    o->at = s->undo.at;
    if (ftruncate(o->fd, (off_t)o->at) || lseek(o->fd, (off_t)o->at, SEEK_SET) < 0) s->broken = 1;
}

/* ---- the one before ---- */
static int took(void *ud, const Piece *p) {
    Piece *q = enter(ud, p->name);
    if (!q) return -1;
    q->size = p->size;
    memcpy(q->sha, p->sha, 32);
    return 0;
}
static void is_there(BkStore *s) {
    char t[NAME], two[3] = "";
    int d = -1;
    for (uint32_t i = 0; i < s->t.n; i++) {
        Piece *p = &s->t.v[i];
        struct stat st;
        hex_encode(p->name, 16, t);
        if (!i || memcmp(two, t, 2)) { if (d >= 0) close(d); memcpy(two, t, 2); d = sub(s->data, two, 0); }
        p->have = d >= 0 && !fstatat(d, t, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode) && (uint64_t)st.st_size == p->size;
    }
    if (d >= 0) close(d);
}
static int segs_there(int dir, const Segs *g) {
    for (int i = 0; i < g->n; i++) { char t[65]; struct stat st; hex_encode(g->v[i].sha, 32, t); if (fstatat(dir, t, &st, AT_SYMLINK_NOFOLLOW) || (uint64_t)st.st_size != g->v[i].part.plain) return 0; }
    return 1;
}
static void sweep(int dir, const char *prefix) {
    DIR *d = dir_of(dir);
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) if (!strncmp(e->d_name, prefix, strlen(prefix))) del(dir, e->d_name);
    closedir(d);
}
static uint64_t room(int fd) { struct statvfs v; return fstatvfs(fd, &v) ? UINT64_MAX : (uint64_t)v.f_bavail * v.f_frsize; }
/* Which pieces are put together again: those of which little is used any more, and the many small ones that a year of hours leaves. What is in them can't be
 * opened here, so it is read again from the home, as any file is (bst_file); they go when the last backup that uses them does. Never much at once, and
 * not without room to spare */
static void choose(BkStore *s) {
    uint64_t sum = 0;
    uint32_t small = 0;
    if (room(s->mfd) < 2 * (uint64_t)BST_REDO + (1u << 30)) return;
    for (uint32_t i = 0; i < s->t.n; i++) small += s->t.v[i].live && s->t.v[i].size < SMALL_SIZE;
    for (uint32_t i = 0; i < s->t.n; i++) {
        Piece *p = &s->t.v[i];
        if (!p->live || p->size > BST_PACK + BST_OWN + AGE_CHUNK || sum + p->live > BST_REDO) continue;
        if (p->live * 2 < p->size || (small >= SMALL_MOST && p->size < SMALL_SIZE)) { p->redo = 1; sum += p->live; }
    }
}
/* 1: what the last backup of this computer had is known */
static int before(BkStore *s) {
    static const char *const names[2] = { "index.next", "index" };
    static const uint8_t none[32];
    uint8_t want[32], h[32];
    char id[BK_ID_LEN], *b;
    size_t len;
    Segs part = { 0 };
    Use *u = malloc(sizeof *u);
    int known = 0;
    for (int i = 0; u && i < 2 && !known; i++) {
        Segs g = { 0 };
        b = NULL;
        if (!index_read(s->st, names[i], id, want, &g) && bk_id_valid(id) && (b = use_file(s->bdir, id, s->k, u, &len))) {
            sha256(b, len, h);
            if (!memcmp(h, want, 32) && u->trusted && segs_there(s->segd, &g) && !use_pieces(b, len, u, took, &s->t) && (i || !ren(s->st, names[0], s->st, names[1]))) {
                known = 1;
                s->old.segs = g;
                memset(&g, 0, sizeof g);
            } else table_free(&s->t);
        }
        free(b);
        if (!i && !known) { part = g; memset(&g, 0, sizeof g); }
        segs_free(&g);
    }
    free(u);
    /* what interrupted runs did: the last one's first, and then the ones before it. Of what they finished, what is still there */
    index_read(s->st, "part", id, want, &part);
    b = part.n ? whole(s->st, "pieces", FILE_READ, &len) : NULL;
    if (b) { In i = { b, b + len }; for (Piece p; i.p < i.e && !piece_in(&i, &p);) if (took(&s->t, &p)) break; }
    is_there(s);
    Buf keep = { 0 }, list = { 0 };
    adds(&keep, "");
    if (b) for (In i = { b, b + len }; i.p < i.e;) { Piece p, *q; if (piece_in(&i, &p)) break; if ((q = find(&s->t, p.name)) && q->have) addpiece(&keep, q); }
    free(b);
    index_head(&list, "-", none);
    for (int i = 0; i < part.n; i++) addseg(&list, &part.v[i]);
    if (part.n && (keep.bad || list.bad || file_put(s->st, "part", list.p, list.n) || file_put(s->st, "pieces", keep.p, keep.n))) segs_free(&part);
    if (!part.n) { del(s->st, "part"); del(s->st, "pieces"); }
    free(keep.p);
    free(list.p);
    s->part.segs = part;
    s->resumed = part.n > 0;
    del(s->st, "index.next");
    if ((b = whole(s->st, "bad", FILE_READ, &len))) {
        In i = { b, b + len };
        for (uint8_t name[16]; i.p < i.e && !hexs(&i, '\n', name, 16);) { Piece *p = find(&s->t, name); if (p) p->bad = 1; }
        free(b);
    }
    old_open(&s->part, s->segd);
    if (!known) return 0;
    /* how much of each piece is used */
    for (old_open(&s->old, s->segd); s->old.on; old_next(&s->old)) {
        if (!s->old.line.parts) continue;
        In q = { s->old.line.parts, s->old.line.pend };
        for (Part p; part_next(&q, &p) > 0;) { Piece *x = p.hole ? NULL : find(&s->t, p.piece); if (x) x->live += p.len; }
    }
    for (int i = 0; i < s->old.segs.n; i++) { Piece *x = find(&s->t, s->old.segs.v[i].part.piece); if (x) x->live += s->old.segs.v[i].part.len; }
    if (segs_all(&s->was, &s->old.segs)) s->broken = 1;
    if (s->was.n) qsort(s->was.v, (size_t)s->was.n, sizeof(Seg), seg_cmp);
    choose(s);
    known = !s->old.holes;
    old_open(&s->old, s->segd);
    return known;
}

static void store_free(BkStore *s) {
    open_drop(s, &s->pack);
    open_drop(s, &s->big);
    open_drop(s, &s->meta);
    no_index(s);
    old_free(&s->old);
    old_free(&s->part);
    segs_free(&s->was);
    segs_free(&s->segs);
    table_free(&s->t);
    free(s->seg.p);
    free(s->line.p);
    free(s->first);
    free(s->l);
    free(s->kinds);
    free(s->said);
    free(s->ns);
    int f[] = { s->mfd, s->data, s->bdir, s->st, s->segd };
    for (size_t i = 0; i < sizeof f / sizeof *f; i++) if (f[i] >= 0) close(f[i]);
    free(s);
}
static const char MARK[] = "{\"v\":2}\n";
/* is it one of these folders? 1, 0 it has no encryption.json, -1 it is something else */
static int marked(int mfd) {
    size_t n;
    char *m = whole(mfd, "encryption.json", 256, &n);
    int r = m ? (n == sizeof MARK - 1 && !memcmp(m, MARK, n) ? 1 : -1) : errno == ENOENT ? 0 : -1;
    free(m);
    return r;
}
static BkStore *store_new(int mfd, const BkSealed *k) {
    BkStore *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->k = k;
    s->pack.fd = s->big.fd = s->meta.fd = s->idx = s->pie = s->data = s->bdir = s->st = s->segd = -1;
    s->first = malloc(PATH_MAX);
    s->l = malloc(sizeof *s->l);
    if ((s->mfd = fcntl(mfd, F_DUPFD_CLOEXEC, 3)) < 0 || !s->first || !s->l) { store_free(s); return NULL; }
    return s;
}
static void state_open(BkStore *s) {
    if (s->k->state && (s->st = open(s->k->state, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)) >= 0) s->segd = sub(s->st, "seg", 1);
}
BkStore *bst_begin(int mfd, const BkSealed *k, const char *id, time_t now, const char *const *rels, int nrels, int *known, char *err, size_t en) {
    BkStore *s = store_new(mfd, k);
    char (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids);
    *known = 0;
    if (!s || !ids || (nrels && !(s->kinds = calloc((size_t)nrels, 1)))) { if (s) store_free(s); free(ids); lerr_set(err, en, "sys.outOfMemory", NULL); return NULL; }
    s->now = now;
    s->rels = rels;
    s->nrels = nrels;
    snprintf(s->id, sizeof s->id, "%s", id);
    int m = marked(s->mfd), c;
    if (m < 0) { lerr_set(err, en, "backup.encUnreadable", NULL); goto no; }
    if ((s->data = sub(s->mfd, "data", 1)) < 0 || (s->bdir = sub(s->mfd, "backups", 1)) < 0 || (!m && file_put(s->mfd, "encryption.json", MARK, sizeof MARK - 1))) {
        if (no_room(errno)) lerr_set(err, en, "backup.noSpace", NULL);
        else if (errno == ELOOP || errno == ENOTDIR) lerr_set(err, en, "backup.folderIsLink", NULL);
        else lerr_set(err, en, "backup.destUnwritable", "errno", lerr_errno(errno), NULL);
        goto no;
    }
    sweep(s->data, ".part-");
    sweep(s->bdir, ".part-");
    if ((c = use_ids(s->bdir, ids, BK_MAX_SNAPS)) < 0) { lerr_set(err, en, "backup.readFailed", NULL); goto no; }
    for (Use *u = malloc(sizeof *u); u; free(u), u = NULL)
        for (size_t n; c-- > 0 && !s->before[0];) {
            char *b = use_peek(s->bdir, ids[c], k, u) || !u->trusted ? NULL : use_file(s->bdir, ids[c], k, u, &n);
            if (b && u->trusted) { memcpy(s->before, ids[c], BK_ID_LEN); sha256(b, n, s->before_sha); }
            free(b);
        }
    state_open(s);
    if (s->segd >= 0) {
        /* on this computer's disk before the first piece is on the other: the power may go, and with it what this run notes down, which isn't confirmed */
        int first = faccessat(s->st, "sweep", F_OK, AT_SYMLINK_NOFOLLOW);
        if (first && file_put(s->st, "sweep", "", 0)) first = 0;
        *known = before(s);
        s->clean = first && *known && !s->resumed;
        Buf h = { 0 };
        index_head(&h, "-", (const uint8_t[32]){ 0 });
        s->pie = openat(s->st, "pieces", O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
        s->idx = fresh(s->st, "index.next");
        if (s->pie < 0 || s->idx < 0 || h.bad || put_all(s->idx, h.p, h.n)) no_index(s);
        free(h.p);
    }
    free(ids);
    if (!s->broken) return s;
    store_free(s);
    lerr_set(err, en, "sys.outOfMemory", NULL);
    return NULL;
no:
    free(ids);
    store_free(s);
    return NULL;
}
void bst_stop(BkStore *s) {
    /* what is whole gets its name, and is noted down */
    if (!settle(s) && !open_close(s, &s->pack) && !seg_end(s)) open_close(s, &s->meta);
    store_free(s);
}

static int by_name(const void *a, const void *b) { return memcmp(((const Piece *)a)->name, ((const Piece *)b)->name, 16); }
/* the sources as this backup has them */
static void roots_put(BkStore *s) {
    Roots r, w = { 0 };
    Buf b = { 0 };
    int bad = roots_read(s->st, &r) != 0;       /* one that can't be read: from now on */
    for (int i = 0; i < r.n; i++) if (root_add(&w, r.v[i].first, r.v[i].last, r.v[i].kind, r.v[i].path)) bad = -1;
    for (int k = 0; k < s->nrels; k++) {
        int at = -1;
        if (!s->kinds[k]) continue;
        for (int i = 0; i < w.n; i++) if (w.v[i].kind == s->kinds[k] && !strcmp(w.v[i].path, s->rels[k])) at = i;
        if (at >= 0) snprintf(w.v[at].last, BK_ID_LEN, "%s", s->id);
        else if (root_add(&w, s->id, s->id, s->kinds[k], s->rels[k])) bad = -1;
    }
    for (int i = 0; i < w.n; i++) { addf(&b, "%s %s %d ", w.v[i].first, w.v[i].last, w.v[i].kind); addpath(&b, w.v[i].path); adds(&b, "\n"); }
    if (bad >= 0 && w.n && !b.bad) file_put(s->st, "roots", b.p, b.n);
    free(b.p);
    roots_free(&r);
    roots_free(&w);
}
void bst_say(BkStore *s, const BkSaid *said, int n, const int *ns, int nns) {
    free(s->said);
    free(s->ns);
    s->said = malloc((size_t)(n + 1) * sizeof *said);
    s->ns = malloc((size_t)(nns + 1) * sizeof *ns);
    s->nsaid = s->said ? n : 0;
    s->nns = s->ns ? nns : 0;
    if (s->nsaid) memcpy(s->said, said, (size_t)n * sizeof *said);
    if (s->nns) memcpy(s->ns, ns, (size_t)nns * sizeof *ns);
}
/* one line of `places`: its id and its text up to the end. 0 */
static int say_in(In *i, char id[BK_ID_LEN], const char **p, size_t *n) {
    const char *e = i->p < i->e ? memchr(i->p, '\n', (size_t)(i->e - i->p)) : NULL;
    if (!e || text(i, ' ', id, BK_ID_LEN) || !bk_id_valid(id)) return -1;
    *p = i->p;
    *n = (size_t)(e - *p);
    i->p = e + 1;
    return 0;
}
static void say_line(Buf *w, const char *id, const BkSaid *v, int n) {
    char *t = bk_places_text(v, n);
    if (t) { adds(w, id); adds(w, " "); add(w, t, strcspn(t, "\n")); adds(w, "\n"); }
    free(t);
}
/* The lines there are, but for the places that aren't of ns; the backups that aren't there any more (bdir; -1: not looked at), id's and, once there is a later one, those that
 * have nothing to tell; then id's new one */
static int say_put(int st, int bdir, const int *ns, int nns, const char *id, const BkSaid *said, int nsaid) {
    size_t n, k;
    char *b = whole(st, "places", FILE_READ, &n), of[BK_ID_LEN], name[BK_ID_LEN + 8];
    const char *p;
    BkSaid *v = b ? malloc(BK_PLACES * sizeof *v) : NULL;
    int r = 0;
    Buf w = { 0 };
    adds(&w, "");
    if (v) for (In i = { b, b + n }; i.p < i.e && !say_in(&i, of, &p, &k);) {
        snprintf(name, sizeof name, "%s.use", of);
        if ((id && !strcmp(of, id)) || (bdir >= 0 && faccessat(bdir, name, F_OK, AT_SYMLINK_NOFOLLOW))) continue;
        int c = bk_places_parse(p, k, bk_id_time(of), v, BK_PLACES), m = 0, tell = !id;
        for (int q = 0; q < c; q++) {
            int in = 0;
            for (int j = 0; j < nns; j++) in |= ns[j] == v[q].n;
            if (!in) continue;
            tell |= v[q].state != BKS_COPIED;
            v[m++] = v[q];
        }
        if (m && tell) say_line(&w, of, v, m);
    }
    if (nsaid) say_line(&w, id, said, nsaid);
    if (w.bad) r = -1;
    else if (w.n) r = file_put(st, "places", w.p, w.n);
    if (b && (r || !w.n)) r = del(st, "places");       /* rather nothing than what isn't so any more */
    free(b);
    free(v);
    free(w.p);
    return r;
}
int bst_places_forget(const BkSealed *k, const int *ns, int nns) {
    int st = k->state ? open(k->state, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1, r = st < 0 ? 0 : say_put(st, -1, ns, nns, NULL, NULL, 0);
    if (st >= 0) close(st);
    return r;
}
int bst_places_hint(const BkSealed *k, const char *id, BkSaid *out, int max) {
    int st = k->state ? open(k->state, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1, r = -1;
    size_t n = 0, c;
    char *b = st < 0 ? NULL : whole(st, "places", FILE_READ, &n), of[BK_ID_LEN];
    const char *p;
    if (b) for (In i = { b, b + n }; i.p < i.e && !say_in(&i, of, &p, &c);) if (!strcmp(of, id)) r = bk_places_parse(p, c, bk_id_time(id), out, max);
    free(b);
    if (st >= 0) close(st);
    return r;
}
static void sweep_segs(int dir, Segs *keep) {
    DIR *d = dir_of(dir);
    if (!d) return;
    if (keep->n) qsort(keep->v, (size_t)keep->n, sizeof(Seg), seg_cmp);
    for (struct dirent *e; (e = readdir(d));) {
        Seg k;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (strlen(e->d_name) == 64 && !hex_decode(e->d_name, k.sha, 32) && keep->n && bsearch(&k, keep->v, (size_t)keep->n, sizeof k, seg_cmp)) continue;
        del(dir, e->d_name);
    }
    closedir(d);
}
static int finish(BkStore *s, uint64_t files, uint64_t bytes, Use *u) {
    int r = settle(s);
    if (r || (r = open_close(s, &s->pack)) || (r = seg_end(s)) || (r = open_close(s, &s->meta))) return r;
    /* all that it is made of is on the disk before anything names it */
    if (flush(s->mfd, 1)) return fail(s);
    char name[BK_ID_LEN + 8];
    Buf text = { 0 }, list = { 0 }, use = { 0 }, idx = { 0 }, pieces = { 0 };
    addf(&text, "LordOS list 2\nid %s\n", s->id);
    for (int i = 0; i < s->segs.n; i++) addseg(&text, &s->segs.v[i]);
    Mem m = { text.p, text.n };
    snprintf(u->id, sizeof u->id, "%s", s->id);
    snprintf(u->job, sizeof u->job, "%s", s->k->job);
    memcpy(u->before, s->before, BK_ID_LEN);
    memcpy(u->before_sha, s->before_sha, 32);
    memcpy(u->set, s->k->set, 16);
    u->n = s->k->n;
    u->files = files;
    u->bytes = bytes;
    u->made = s->now > 0 ? (uint64_t)s->now : 0;
    r = -3;
    if (text.bad || age_seal(s->k->pub, mem_from, &m, mem_to, &list) || list.bad) goto out;
    u->fresh = s->wrote + list.n;
    u->list_size = list.n;
    sha256(list.p, list.n, u->list_sha);
    qsort(s->t.v, s->t.n, sizeof(Piece), by_name);          /* (the table isn't searched any more) */
    adds(&pieces, "");
    for (uint32_t i = 0; i < s->t.n; i++) if (s->t.v[i].used) { addpiece(&pieces, &s->t.v[i]); u->pieces++; u->total += s->t.v[i].size; }
    if (pieces.bad) goto out;
    sha256(pieces.p, pieces.n, u->pieces_sha);
    uint8_t sk[64], seed[32], msg[MSG], h[32];
    memcpy(seed, s->k->seed, 32);
    crypto_eddsa_key_pair(sk, u->signer, seed);
    use_head(&use, u);
    if (!use.bad) { to_sign(use.p, use.n, msg); crypto_eddsa_sign(u->sig, sk, msg, sizeof msg); }
    crypto_wipe(sk, sizeof sk);
    crypto_wipe(seed, sizeof seed);
    adds(&use, "signature ");
    addhex(&use, u->sig, 64);
    adds(&use, "\n");
    add(&use, pieces.p, pieces.n);
    if (use.bad) goto out;
    /* what this computer will know of it, first: it is only believed when the backup is there and is that one */
    if (s->idx >= 0) {
        sha256(use.p, use.n, h);
        index_head(&idx, s->id, h);
        for (int i = 0; i < s->segs.n; i++) addseg(&idx, &s->segs.v[i]);
        if (idx.bad || file_put(s->st, "index.next", idx.p, idx.n)) no_index(s);
    }
    snprintf(name, sizeof name, "%s.list", s->id);
    r = file_put(s->bdir, name, list.p, list.n) ? fail(s) : 0;
    if (r) goto out;
    snprintf(name, sizeof name, "%s.use", s->id);
    r = file_put(s->bdir, name, use.p, use.n) ? fail(s) : 0;
    if (r) {
        if (!faccessat(s->bdir, name, F_OK, AT_SYMLINK_NOFOLLOW)) goto out;       /* its name is there, and the disk didn't say that it stays */
        snprintf(name, sizeof name, "%s.list", s->id);
        del(s->bdir, name);
        goto out;
    }
    if (s->idx >= 0 && !ren(s->st, "index.next", s->st, "index") && !flush(s->st, 0)) {
        if (s->clean) del(s->st, "sweep");                  /* (else it stays: what interrupted runs left and this one didn't use) */
        del(s->st, "part");
        del(s->st, "pieces");
        del(s->st, "bad");
        sweep_segs(s->segd, &s->segs);
    }
    if (s->st >= 0) { roots_put(s); say_put(s->st, s->bdir, s->ns, s->nns, s->id, s->said, s->nsaid); }
out:
    free(text.p); free(list.p); free(use.p); free(idx.p); free(pieces.p);
    return r;
}
int bst_finish(BkStore *s, uint64_t files, uint64_t bytes, char *err, size_t en) {
    Use *u = calloc(1, sizeof *u);
    int r = u ? finish(s, files, bytes, u) : -3, e = errno;
    if (r == -2) lerr_set(err, en, "backup.noSpace", NULL);
    else if (r) lerr_set(err, en, "backup.snapshotFailed", "errno", lerr_errno(e), NULL);
    free(u);
    store_free(s);
    return r ? -1 : 0;
}

/* ---- what there is ---- */
int bst_list(int mfd, const BkSealed *k, BstOne *out, int max, int *others) {
    int bdir = sub(mfd, "backups", 0), none = bdir < 0 && errno == ENOENT, n = 0, o = 0;
    char (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids);
    Use *u = malloc(sizeof *u);
    int c = ids && u && bdir >= 0 ? use_ids(bdir, ids, BK_MAX_SNAPS) : none ? 0 : -1;
    for (int i = 0; i < c; i++) {
        if (use_peek(bdir, ids[i], k, u) || !u->trusted) { o++; continue; }
        if (n == max) break;
        memcpy(out[n].id, ids[i], BK_ID_LEN);
        out[n].files = u->files;
        out[n].bytes = u->bytes;
        out[n++].fresh = u->fresh;
    }
    if (bdir >= 0) close(bdir);
    free(ids);
    free(u);
    if (others) *others = o;
    return c < 0 ? -1 : n;
}
int bst_names(int mfd, char (*ids)[BK_ID_LEN], int max) {
    int bdir = sub(mfd, "backups", 0), none = bdir < 0 && errno == ENOENT, n = bdir >= 0 ? use_ids(bdir, ids, max) : none ? 0 : -1;
    if (bdir >= 0) close(bdir);
    return n;
}
int bst_last_id(int mfd, char id[BK_ID_LEN]) {
    int bdir = sub(mfd, "backups", 0);
    char (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids), next[BK_ID_LEN];
    int n = ids && bdir >= 0 ? use_ids(bdir, ids, BK_MAX_SNAPS) : 0;
    while (n > 0 && bk_id_after(ids[n - 1], next)) n--;
    if (n > 0) memcpy(id, ids[n - 1], BK_ID_LEN);
    free(ids);
    if (bdir >= 0) close(bdir);
    return n > 0;
}
static int delete_in(int bdir, const char *id) {
    char name[BK_ID_LEN + 8];
    snprintf(name, sizeof name, "%s.use", id);
    if (del(bdir, name) || flush(bdir, 0)) return -1;       /* first: without it, it isn't a backup */
    snprintf(name, sizeof name, "%s.list", id);
    return del(bdir, name);
}
int bst_delete(int mfd, const BkSealed *k, const char *id) {
    int st = k->state ? open(k->state, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1;
    if (st >= 0) { file_put(st, "sweep", "", 0); close(st); }       /* its pieces stay until bst_thin: this is what tells it to look */
    int bdir = bk_id_valid(id) ? sub(mfd, "backups", 0) : -1, r = bdir < 0 ? -1 : delete_in(bdir, id);
    if (bdir >= 0) close(bdir);
    return r;
}

typedef struct { char ids[BK_MAX_SNAPS][BK_ID_LEN]; time_t t[BK_MAX_SNAPS]; int at[BK_MAX_SNAPS], keep[BK_MAX_SNAPS], sweep; Use u; Table t2; } Thin;       /* sweep: only the pieces, no backup goes */
static int refs_more(void *ud, const Piece *p) { Piece *q = enter(ud, p->name); return q ? (q->refs++, 0) : -1; }
static int refs_less(void *ud, const Piece *p) { Piece *q = find(ud, p->name); if (q && q->refs) q->refs--; return 0; }
/* pieces that nobody names, and that this run doesn't use */
static void pieces_sweep(int data, const Table *t, const Table *hold) {
    DIR *d = dir_of(data);
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        uint8_t name[16];
        if (strlen(e->d_name) != 2 || hex_decode(e->d_name, name, 1)) continue;
        int fd = sub(data, e->d_name, 0);
        DIR *q = dir_of(fd);
        for (struct dirent *f; q && !bk_stop() && (f = readdir(q));) {
            if (strlen(f->d_name) != 32 || hex_decode(f->d_name, name, 16)) continue;
            const Piece *p = find(t, name), *h = hold ? find(hold, name) : NULL;
            if (!(p && p->refs) && !(h && h->have)) del(fd, f->d_name);
        }
        if (q) closedir(q);
        if (fd >= 0) close(fd);
    }
    closedir(d);
}
/* the lists of backups that aren't there: a deletion that was cut after the first of its two files, or a backup before the second */
static void lists_sweep(int bdir) {
    DIR *d = dir_of(bdir);
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        char id[BK_ID_LEN], name[BK_ID_LEN + 8];
        if (strlen(e->d_name) != BK_ID_LEN + 4 || strcmp(e->d_name + BK_ID_LEN - 1, ".list")) continue;
        snprintf(id, sizeof id, "%.*s", BK_ID_LEN - 1, e->d_name);
        snprintf(name, sizeof name, "%s.use", id);
        if (bk_id_valid(id) && faccessat(bdir, name, F_OK, AT_SYMLINK_NOFOLLOW) && errno == ENOENT) del(bdir, e->d_name);
    }
    closedir(d);
}
#define DAMAGED "damaged"               /* in the state: the ids of the .use that stopped the last bst_thin because they aren't whole */
/* its first line says that it is of a version that this LordOS doesn't know: it isn't damaged, whatever is made of the rest, and nobody is told to delete it */
static int other_version(int bdir, const char *id) {
    static const char L[] = "LordOS backup ";
    char name[BK_ID_LEN + 8], b[sizeof L + 10];
    struct stat st;
    snprintf(name, sizeof name, "%s.use", id);
    int fd = plain(bdir, name, &st);
    ssize_t n = fd < 0 ? -1 : pread(fd, b, sizeof b - 1, 0);
    if (fd >= 0) close(fd);
    if (n < (ssize_t)sizeof L || memcmp(b, L, sizeof L - 1)) return 0;
    b[n] = 0;
    const char *v = b + sizeof L - 1;
    size_t d = strspn(v, "0123456789");
    return d && v[d] == '\n' && !(d == 1 && *v == '2');
}
enum { HEAD_BAD = 1, HEAD_OTHER };
/* its head can't be read, whoever made it: damaged, or of another version. 0: it can, or not now */
static int head_bad(int bdir, const char *id, Use *u) {
    errno = 0;
    if (!use_peek(bdir, id, NULL, u) || (errno && errno != EBADMSG)) return 0;
    return other_version(bdir, id) ? HEAD_OTHER : HEAD_BAD;
}
int bst_damaged(int mfd, const BkSealed *k, char (*out)[BK_ID_LEN], int max, int *newer, int *unsigned_) {
    int bdir = sub(mfd, "backups", 0), n = 0;
    int st = k->state ? open(k->state, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1;
    char (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids);
    Use *u = malloc(sizeof *u);
    size_t len = 0;
    char *t = st >= 0 ? whole(st, DAMAGED, FILE_READ, &len) : NULL;
    int c = ids && u && bdir >= 0 ? use_ids(bdir, ids, BK_MAX_SNAPS) : 0;
    *unsigned_ = *newer = 0;
    for (int i = 0; i < c; i++) {
        int head = head_bad(bdir, ids[i], u);
        *unsigned_ += head != 0;
        *newer += head == HEAD_OTHER;
        char line[BK_ID_LEN + 1];
        snprintf(line, sizeof line, "%s\n", ids[i]);
        if (head != HEAD_OTHER && (head || (t && strstr(t, line))) && n < max) memcpy(out[n++], ids[i], BK_ID_LEN);
    }
    free(t); free(u); free(ids);
    if (st >= 0) close(st);
    if (bdir >= 0) close(bdir);
    return n;
}
int bst_opens(int mfd, const BkSealed *k, const char *id) {
    int bdir = sub(mfd, "backups", 0), r = 0;
    Use *u = malloc(sizeof *u);
    char name[BK_ID_LEN + 8];
    size_t n;
    uint8_t h[32];
    if (u && bdir >= 0 && bk_id_valid(id) && !use_peek(bdir, id, k, u) && (!k || u->trusted)) {
        snprintf(name, sizeof name, "%s.list", id);
        char *b = whole(bdir, name, FILE_READ, &n);
        if (b) { sha256(b, n, h); r = n == u->list_size && !memcmp(h, u->list_sha, 32); }
        free(b);
    }
    free(u);
    if (bdir >= 0) close(bdir);
    return r;
}
static int thin_one(int bdir, int data, const char *id, const Table *hold, Thin *v) {
    size_t n;
    char *b = use_file(bdir, id, NULL, &v->u, &n);
    int r = b ? delete_in(bdir, id) : -1;
    if (!r) {
        use_pieces(b, n, &v->u, refs_less, &v->t2);
        In i = { b + v->u.head, b + n };
        for (Piece p; i.p < i.e && !bk_stop() && !piece_in(&i, &p);) {
            const Piece *q = find(&v->t2, p.name), *h = hold ? find(hold, p.name) : NULL;
            if (!(q && q->refs) && !(h && h->have)) piece_del(data, p.name);
        }
    }
    free(b);
    return r;
}
static int thin(int mfd, int bdir, int data, const BkSealed *k, time_t now, uint64_t need, const char *const *stay, int nstay, const char *keep_id, const Table *hold, int st, Thin *v) {
    int all = use_ids(bdir, v->ids, BK_MAX_SNAPS), n = 0, gone = 0, more = 0;
    if (all < 0) return -1;
    char next[BK_ID_LEN], last[BK_ID_LEN] = "";
    for (int i = 0; i < all; i++) if (!use_peek(bdir, v->ids[i], k, &v->u) && v->u.trusted) v->at[n++] = i;
    /* (as engine.c with_next: one with a date after which there is none isn't the newest) */
    for (; n > 0 && (bk_id_after(v->ids[v->at[n - 1]], next) || (last[0] && !strcmp(next, last))); n--) snprintf(last, sizeof last, "%s", v->ids[v->at[n - 1]]);
    for (int i = 0; i < n; i++) v->t[i] = bk_id_time(v->ids[v->at[i]]);
    struct tm tm;
    localtime_r(&now, &tm);
    bk_retention(v->t, n, now, tm.tm_gmtoff, v->keep);
    for (int i = 0; keep_id && i < n; i++) if (!strcmp(v->ids[v->at[i]], keep_id)) v->keep[i] = 2;
    if (nstay > 0) {
        Roots r = { 0 };
        int bad = st < 0 || roots_read(st, &r);
        for (int j = 0; j < nstay && !bad; j++) {
            int seen = 0;
            for (int q = 0; q < r.n; q++) {
                if (r.v[q].kind != 1 || strcmp(r.v[q].path, stay[j])) continue;
                seen = 1;
                for (int i = n - 1; i >= 0; i--) if (strcmp(v->ids[v->at[i]], r.v[q].last) <= 0 && strcmp(v->ids[v->at[i]], r.v[q].first) >= 0) { v->keep[i] = 2; break; }
            }
            bad = !seen;
        }
        roots_free(&r);
        if (bad) return 0;              /* which one has it isn't known: none goes */
    }
    for (int i = 0; i < n && v->sweep; i++) v->keep[i] = 2;
    for (int i = 0; i < n; i++) more += !v->keep[i];
    if (!more && !hold && !v->sweep && (!need || room(mfd) >= need) && st >= 0 && faccessat(st, "sweep", F_OK, AT_SYMLINK_NOFOLLOW)) return 0;
    /* who uses each piece: everybody, whoever they are. One that can't be read may use any. The damaged ones are written down, all of them, for the person to be told:
     * until they are deleted or whole again no room is freed here */
    Buf dam = { 0 };
    int bad = 0;
    for (int i = 0; i < all; i++) {
        size_t len;
        if (bk_stop()) { free(dam.p); return -1; }      /* not all of them were looked at: what was known of the damaged ones stays */
        errno = 0;
        char *b = use_file(bdir, v->ids[i], NULL, &v->u, &len);
        if (b && !use_pieces(b, len, &v->u, refs_more, &v->t2)) { free(b); continue; }
        if (b ? errno != ENOMEM : errno == EBADMSG && !other_version(bdir, v->ids[i])) addf(&dam, "%s\n", v->ids[i]);
        free(b);
        bad = 1;
    }
    if (st >= 0) { if (dam.n && !dam.bad) file_put(st, DAMAGED, dam.p, dam.n); else if (!bad) del(st, DAMAGED); }
    free(dam.p);
    if (bad) return -1;
    if (st >= 0) file_put(st, "sweep", "", 0);      /* if this is cut, there is something to look for */
    for (int i = 0; i < n; i++) if (!v->keep[i] && !bk_stop() && !thin_one(bdir, data, v->ids[v->at[i]], hold, v)) { gone++; v->keep[i] = -1; }
    pieces_sweep(data, &v->t2, hold);
    lists_sweep(bdir);
    for (int i = 0; need && i < n - 1 && !bk_stop() && room(mfd) < need; i++)
        if (v->keep[i] >= 0 && v->keep[i] != 2 && !thin_one(bdir, data, v->ids[v->at[i]], hold, v)) gone++;
    return bk_stop() ? -1 : gone;           /* (the "sweep" note stays: what is left of them goes with the next) */
}
static int thin_with(int mfd, const BkSealed *k, time_t now, uint64_t need, const char *const *stay, int nstay, const char *keep_id, const Table *hold, int sweep) {
    int bdir = sub(mfd, "backups", 0), data = sub(mfd, "data", 0), r = -1;
    int st = k->state ? open(k->state, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1;
    Thin *v = bdir >= 0 && data >= 0 ? calloc(1, sizeof *v) : NULL;
    if (v) { v->sweep = sweep; r = thin(mfd, bdir, data, k, now, need, stay, nstay, keep_id, hold, st, v); table_free(&v->t2); }
    if (r >= 0 && st >= 0 && !hold) del(st, "sweep");
    if (st >= 0) close(st);
    free(v);
    if (bdir >= 0) close(bdir);
    if (data >= 0) close(data);
    return r;
}
int bst_room(BkStore *s, time_t now, uint64_t need, const char *const *stay, int nstay, const char *keep_id) { return thin_with(s->mfd, s->k, now, need, stay, nstay, keep_id, &s->t, 0); }
static int thin_all(int mfd, const BkSealed *k, time_t now, uint64_t need, const char *const *stay, int nstay, const char *keep_id, int sweep) {
    /* what an interrupted run finished stays for the next one */
    int st = k->state ? open(k->state, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1;
    size_t n;
    char *b = st < 0 ? NULL : whole(st, "pieces", FILE_READ, &n);
    Table t = { 0 };
    if (b) { In i = { b, b + n }; for (Piece p, *q; i.p < i.e && !piece_in(&i, &p);) if ((q = enter(&t, p.name))) q->have = 1; }
    free(b);
    if (st >= 0) close(st);
    int r = thin_with(mfd, k, now, need, stay, nstay, keep_id, t.n ? &t : NULL, sweep);
    table_free(&t);
    return r;
}
int bst_thin(int mfd, const BkSealed *k, time_t now, uint64_t need, const char *const *stay, int nstay, const char *keep_id) { return thin_all(mfd, k, now, need, stay, nstay, keep_id, 0); }
int bst_sweep(int mfd, const BkSealed *k) { return thin_all(mfd, k, time(NULL), 0, NULL, 0, NULL, 1) < 0 ? -1 : 0; }
static uint64_t sizes(int dir) {
    DIR *d = dir_of(dir);
    uint64_t sum = 0;
    struct stat st;
    for (struct dirent *e; d && (e = readdir(d));) if (!fstatat(dir, e->d_name, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode)) sum += (uint64_t)st.st_size;
    if (d) closedir(d);
    return sum;
}
uint64_t bst_used(int mfd) {
    int data = sub(mfd, "data", 0), b = sub(mfd, "backups", 0);
    uint64_t sum = sizes(mfd) + (data < 0 ? 0 : sizes(data)) + (b < 0 ? 0 : sizes(b));
    DIR *d = dir_of(data);
    for (struct dirent *e; d && (e = readdir(d));) {
        if (strlen(e->d_name) != 2 || e->d_name[0] == '.') continue;
        int fd = sub(data, e->d_name, 0);
        if (fd >= 0) { sum += sizes(fd); close(fd); }
    }
    if (d) closedir(d);
    if (data >= 0) close(data);
    if (b >= 0) close(b);
    return sum;
}
int bst_last_as(const BkSealed *k, const char *rel) {
    int st = k->state ? open(k->state, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1, kind = 0;
    Roots r = { 0 };
    const char *last = "";
    if (st >= 0 && !roots_read(st, &r)) for (int i = 0; i < r.n; i++) if (!strcmp(r.v[i].path, rel) && strcmp(r.v[i].last, last) > 0) { last = r.v[i].last; kind = r.v[i].kind; }
    roots_free(&r);
    if (st >= 0) close(st);
    return kind;
}

/* 0 it is that file, 1 it isn't, -1 stopped */
/* did this computer make any of the backups there? 1, 0, -1 it can't be told */
static int made_any(int bdir, const BkSealed *k) {
    char (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids);
    uint8_t sk[64], seed[32], mine[32];
    Use *u = malloc(sizeof *u);
    int n = ids && u ? use_ids(bdir, ids, BK_MAX_SNAPS) : -1, r = n < 0 ? -1 : 0;
    memcpy(seed, k->seed, 32);
    crypto_eddsa_key_pair(sk, mine, seed);
    crypto_wipe(sk, sizeof sk);
    crypto_wipe(seed, sizeof seed);
    for (int i = n - 1; i >= 0 && !r; i--) r = use_peek(bdir, ids[i], k, u) ? 0 : u->trusted && !memcmp(u->signer, mine, 32);
    free(u);
    free(ids);
    return r;
}
int bst_had(int mfd, const BkSealed *k, const char *const *rels, int n, int *had, char last[BK_ID_LEN]) {
    static const char *const names[2] = { "index.next", "index" };          /* as before() */
    int st = k->state ? open(k->state, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1, bdir = sub(mfd, "backups", 0), segd = st < 0 ? -1 : sub(st, "seg", 0), r = 0;
    uint8_t want[32], h[32];
    size_t len;
    Use *u = malloc(sizeof *u);
    Old *o = calloc(1, sizeof *o);
    if (bdir < 0) r = errno == ENOENT ? -2 : 0;         /* no backup at all: known, and nothing */
    for (int j = 0; !r && u && o && segd >= 0 && j < 2; j++) {
        Segs g = { 0 };
        char *b = NULL;
        if (!index_read(st, names[j], last, want, &g) && bk_id_valid(last) && (b = use_file(bdir, last, k, u, &len))) {
            sha256(b, len, h);
            if (!memcmp(h, want, 32) && u->trusted && segs_there(segd, &g)) { r = 1; o->segs = g; memset(&g, 0, sizeof g); }
        }
        free(b);
        segs_free(&g);
    }
    if (r == 1) {
        for (old_open(o, segd); o->on; old_next(o)) for (int i = 0; i < n; i++) {
            const char *p = o->line.path;
            if (had[i] == 1) continue;
            if (!strcmp(p, rels[i])) had[i] = 2;
            else if (inside(p, rels[i])) { const char *in = p + strlen(rels[i]) + 1; if (strncmp(in, "lost+found", 10) || (in[10] && in[10] != '/')) had[i] = 1; }
        }
        if (o->holes) r = -1;
    } else if (r == -2) r = 1;
    else r = bdir >= 0 && !made_any(bdir, k) ? 1 : -1;
    if (o) { old_free(o); free(o); }
    free(u);
    if (segd >= 0) close(segd);
    if (st >= 0) close(st);
    if (bdir >= 0) close(bdir);
    return r;
}

static int same_hash(int fd, uint64_t size, const uint8_t sha[32], int (*between)(void *ud, uint64_t bytes), void *ud) {
    struct stat st;
    Sha256 s;
    uint8_t h[32], *b = malloc(1u << 20);
    int r = !b || fd < 0 || fstat(fd, &st) || (uint64_t)st.st_size != size;
    sha256_init(&s);
    for (uint64_t at = 0; !r && at < size;) {
        size_t n = size - at < (1u << 20) ? (size_t)(size - at) : 1u << 20;
        if (read_at(fd, b, n, (off_t)at)) { r = 1; break; }
        sha256_update(&s, b, n);
        at += n;
        if (between && between(ud, n)) r = -1;
    }
    sha256_final(&s, h);
    free(b);
    if (fd >= 0) posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
    return r ? r : memcmp(h, sha, 32) != 0;
}
long bst_check(int mfd, const BkSealed *k, int (*between)(void *ud, uint64_t bytes), void *ud, uint64_t *pieces) {
    int bdir = sub(mfd, "backups", 0), data = sub(mfd, "data", 0);
    char (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids);
    Use *u = malloc(sizeof *u);
    Table t = { 0 };
    Buf bad = { 0 };
    long wrong = 0;
    size_t n;
    int c = bdir >= 0 && ids && u ? use_ids(bdir, ids, BK_MAX_SNAPS) : -1;
    if (c < 0) wrong = -1;
    for (int i = 0; i < c && wrong >= 0; i++) {
        char *b = use_file(bdir, ids[i], k, u, &n), name[BK_ID_LEN + 8];
        if (b && !u->trusted) { free(b); continue; }
        if (!b || use_pieces(b, n, u, took, &t)) wrong++;
        else {
            struct stat st;
            snprintf(name, sizeof name, "%s.list", ids[i]);
            int fd = plain(bdir, name, &st), r = same_hash(fd, u->list_size, u->list_sha, between, ud);
            if (fd >= 0) close(fd);
            wrong = r < 0 ? -1 : wrong + r;
        }
        free(b);
    }
    for (uint32_t i = 0; i < t.n && wrong >= 0; i++) {
        struct stat st;
        int fd = piece_open(data, t.v[i].name, &st), r = same_hash(fd, t.v[i].size, t.v[i].sha, between, ud);
        if (fd >= 0) close(fd);
        if (r > 0) { wrong++; addhex(&bad, t.v[i].name, 16); adds(&bad, "\n"); }
        if (r < 0) wrong = -1;
    }
    if (wrong > 0 && bad.n && !bad.bad && k->state) {
        int st = open(k->state, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (st >= 0) { file_put(st, "bad", bad.p, bad.n); close(st); }
    }
    if (pieces) *pieces = t.n;
    table_free(&t);
    free(bad.p);
    free(ids);
    free(u);
    if (bdir >= 0) close(bdir);
    if (data >= 0) close(data);
    return wrong;
}

/* ---- one of them, open ---- */
#define KEPT 6
struct BkView {
    const BkSealed *k;
    int data;
    Segs segs;
    struct { int seg; char *text; uint32_t *at, n; uint64_t used; } kept[KEPT];
    uint64_t turn;
    Line *l;
    int failed;
};
typedef struct { int fd; uint64_t at, left; Sha256 sha; } Range;
static long range_from(void *ud, uint8_t *p, size_t n) {
    Range *r = ud;
    if (n > r->left) n = (size_t)r->left;
    if (read_at(r->fd, p, n, (off_t)r->at)) return -1;
    sha256_update(&r->sha, p, n);
    r->at += n;
    r->left -= n;
    return (long)n;
}
/* That part, opened: only what it says it is. 0, AGE_EIO, AGE_EBAD */
static int part_open(BkView *v, const Part *p, AgeSink to, void *ud) {
    struct stat st;
    uint8_t h[32];
    int fd = piece_open(v->data, p->piece, &st), r;
    if (fd < 0) return AGE_EIO;
    Range g = { .fd = fd, .at = p->from, .left = p->len };
    sha256_init(&g.sha);
    if ((uint64_t)st.st_size < p->from + p->len) r = AGE_EBAD;
    else if (!(r = age_open(v->k->keys, v->k->nkeys, range_from, &g, to, ud))) {
        sha256_final(&g.sha, h);
        r = g.left || memcmp(h, p->sha, 32) ? AGE_EBAD : 0;
    }
    close(fd);
    return r;
}
static int seg_load(BkView *v, int i) {
    int put = 0;
    for (int k = 0; k < KEPT; k++) {
        if (v->kept[k].text && v->kept[k].seg == i) { v->kept[k].used = ++v->turn; return k; }
        if (!v->kept[k].text || (v->kept[put].text && v->kept[k].used < v->kept[put].used)) put = k;
    }
    const Seg *g = &v->segs.v[i];
    Buf b = { 0 };
    uint8_t h[32];
    uint32_t *at = malloc(g->lines * sizeof *at);
    int r = at ? part_open(v, &g->part, mem_to, &b) : -1;
    if (!r && !b.bad) { sha256(b.p, b.n, h); r = memcmp(h, g->sha, 32) || seg_ok(b.p, b.n, g, i + 1 < v->segs.n ? v->segs.v[i + 1].first : NULL, at); }
    if (r || b.bad) { free(b.p); free(at); v->failed = 1; errno = EIO; return -1; }
    free(v->kept[put].text);
    free(v->kept[put].at);
    v->kept[put].text = b.p;
    v->kept[put].at = at;
    v->kept[put].n = g->lines;
    v->kept[put].seg = i;
    v->kept[put].used = ++v->turn;
    return put;
}
/* the first line that is not before `rel` (past: nor in it), into v->l. 1, 0 none, -1 */
static int view_at(BkView *v, const char *rel, int past) {
#define BEFORE(p) (path_cmp(p, rel) < 0 || (past && (!strcmp(p, rel) || inside(p, rel))))
    int lo = 0, hi = v->segs.n;
    while (lo < hi) { int m = lo + (hi - lo) / 2; if (BEFORE(v->segs.v[m].first)) lo = m + 1; else hi = m; }
    /* it is in the one before, or it is the first of this one */
    for (int s = lo ? lo - 1 : 0; s < v->segs.n; s++) {
        int k = seg_load(v, s);
        if (k < 0) return -1;
        const char *t = v->kept[k].text, *e = t + strlen(t);
        uint32_t a = 0, b = v->kept[k].n;
        while (a < b) { uint32_t m = a + (b - a) / 2; In i = { t + v->kept[k].at[m], e }; if (line_in(&i, v->l)) return -1; if (BEFORE(v->l->path)) a = m + 1; else b = m; }
        if (a < v->kept[k].n) { In i = { t + v->kept[k].at[a], e }; return line_in(&i, v->l) ? -1 : 1; }
    }
    return 0;
#undef BEFORE
}
static void line_stat(const Line *l, struct stat *st) {
    memset(st, 0, sizeof *st);
    st->st_mode = (l->kind == 'd' ? S_IFDIR : l->kind == 'l' ? S_IFLNK : S_IFREG) | l->mode;
    st->st_size = (off_t)(l->kind == 'l' ? strlen(l->target) : l->size);
    st->st_mtim = (struct timespec){ l->sec, l->nsec };
    st->st_nlink = 1;
}
/* rel, and that all that leads to it are folders */
static int view_get(BkView *v, const char *rel) {
    char *p = strdup(rel);
    int r = p ? 0 : -1;
    for (char *s = p; !r && (s = strchr(s, '/')); s++) {
        *s = 0;
        r = view_at(v, p, 0);
        r = r > 0 && !strcmp(v->l->path, p) && v->l->kind == 'd' ? 0 : (errno = r < 0 ? EIO : ENOENT, -1);
        *s = '/';
    }
    if (!r) { r = view_at(v, rel, 0); r = r > 0 && !strcmp(v->l->path, rel) ? 0 : (errno = r < 0 ? EIO : ENOENT, -1); }
    free(p);
    return r;
}
int bst_stat(BkView *v, const char *rel, struct stat *st) {
    if (!rel[0]) { memset(st, 0, sizeof *st); st->st_mode = S_IFDIR | 0700; st->st_nlink = 1; return 0; }
    if (view_get(v, rel)) return -1;
    line_stat(v->l, st);
    return 0;
}
long bst_readlink(BkView *v, const char *rel, char *out, size_t n) {
    if (view_get(v, rel) || v->l->kind != 'l') return -1;
    size_t k = strlen(v->l->target);
    memcpy(out, v->l->target, k < n ? k : n);
    return (long)(k < n ? k : n);
}
int bst_under(BkView *v, const char *rel, int (*fn)(void *ud, const char *name, const struct stat *st), void *ud) {
    struct stat st;
    if (rel[0] && (view_get(v, rel) || v->l->kind != 'd')) return -1;
    size_t n = strlen(rel);
    char *at = malloc(2 * PATH_MAX), *name = at + PATH_MAX;
    int r = at ? 0 : -1, k;
    if (at) snprintf(at, PATH_MAX, "%s%s", rel, n ? "/" : "");      /* before all that is in it */
    for (int past = 0; !r; past = 1) {
        if ((k = view_at(v, at, past)) <= 0) { r = k; break; }
        const char *p = v->l->path;
        if (!inside(p, rel)) break;
        p += n ? n + 1 : 0;
        size_t c = strcspn(p, "/");
        snprintf(name, PATH_MAX, "%.*s", (int)c, p);
        snprintf(at, PATH_MAX, "%.*s", (int)((size_t)(p - v->l->path) + c), v->l->path);
        if (p[c]) continue;                                         /* in something that isn't there */
        line_stat(v->l, &st);
        if (fn(ud, name, &st)) break;
    }
    free(at);
    return r;
}
typedef struct { int fd; off_t at; Sha256 *sha; BstTick tick; void *ud; int why; } Out;
static int file_to(void *ud, const uint8_t *p, size_t n) {
    Out *o = ud;
    sha256_update(o->sha, p, n);
    size_t z = 0;
    while (z < n && !p[z]) z++;
    for (size_t k = z == n ? n : 0; k < n;) {
        ssize_t w = pwrite(o->fd, p + k, n - k, o->at + (off_t)k);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) { o->why = w < 0 && no_room(errno) ? -2 : -1; return -1; }
        k += (size_t)w;
    }
    o->at += (off_t)n;
    if (o->tick && o->tick(o->ud, n)) { o->why = 1; return -1; }
    return 0;
}
int bst_read(BkView *v, const char *rel, int out, BstTick tick, void *ud) {
    if (view_get(v, rel)) return errno == ENOENT ? -1 : -3;
    if (v->l->kind != 'f') return -1;
    uint8_t want[32], h[32];
    uint64_t size = v->l->size;
    memcpy(want, v->l->sha, 32);
    if (!v->l->parts) return 0;
    size_t n = (size_t)(v->l->pend - v->l->parts);
    char *parts = malloc(n);
    if (!parts) return -1;
    memcpy(parts, v->l->parts, n);
    In q = { parts, parts + n };
    Sha256 s;
    sha256_init(&s);
    Out o = { .fd = out, .sha = &s, .tick = tick, .ud = ud };
    int r = 0;
    for (Part p; !r && part_next(&q, &p) > 0;) {
        if (p.hole) {
            hash_hole(&s, p.plain);
            o.at += (off_t)p.plain;
            for (uint64_t k = p.plain; k && !r;) { size_t step = k < BST_PART ? (size_t)k : BST_PART; if (tick && tick(ud, step)) r = 1; k -= step; }
            continue;
        }
        int e = part_open(v, &p, file_to, &o);
        if (e) r = o.why ? o.why : e == AGE_EIO ? -1 : -3;
    }
    free(parts);
    sha256_final(&s, h);
    if (!r && ((uint64_t)o.at != size || memcmp(h, want, 32))) r = -3;
    if (!r && ftruncate(out, (off_t)size)) r = no_room(errno) ? -2 : -1;
    return r;
}
void bst_view_free(BkView *v) {
    if (!v) return;
    for (int i = 0; i < KEPT; i++) { free(v->kept[i].text); free(v->kept[i].at); }
    segs_free(&v->segs);
    if (v->data >= 0) close(v->data);
    free(v->l);
    free(v);
}
BkView *bst_view(int mfd, const BkSealed *k, const char *id, char *err, size_t en) {
    BkView *v = calloc(1, sizeof *v);
    Use *u = calloc(1, sizeof *u);
    char *first = malloc(PATH_MAX), *b = NULL, name[BK_ID_LEN + 8], head[64];
    const char *why = "backup.noSuchBackup";
    size_t n;
    uint8_t h[32];
    Buf t = { 0 };
    int bdir = sub(mfd, "backups", 0), ok = 0;
    if (!v || !u || !first || !(v->l = malloc(sizeof *v->l))) why = "sys.outOfMemory";
    else if (bk_id_valid(id) && bdir >= 0 && (b = use_file(bdir, id, k, u, &n)) && u->trusted) {
        free(b);
        v->k = k;
        v->data = sub(mfd, "data", 0);
        why = "backup.verifyFailed";
        snprintf(name, sizeof name, "%s.list", id);
        if ((b = whole(bdir, name, FILE_READ, &n)) && n == u->list_size && (sha256(b, n, h), !memcmp(h, u->list_sha, 32))) {
            Mem m = { b, n };
            int r = age_open(k->keys, k->nkeys, mem_from, &m, mem_to, &t);
            if (r == AGE_ENOKEY) why = "backup.locked";
            snprintf(head, sizeof head, "LordOS list 2\nid %s\n", id);
            In i = { t.p, t.p + t.n };
            ok = !r && !t.bad && t.p && !lit(&i, head);
            for (Seg g; ok && i.p < i.e;) ok = !seg_in(&i, &g, first) && (!v->segs.n || path_cmp(v->segs.v[v->segs.n - 1].first, first) < 0) && !segs_add(&v->segs, &g);
        }
    }
    if (v && !v->k) v->data = -1;
    free(b);
    free(t.p);
    free(first);
    free(u);
    if (bdir >= 0) close(bdir);
    if (ok) return v;
    bst_view_free(v);
    lerr_set(err, en, why, "id", id, NULL);
    return NULL;
}

int bst_reindex(int mfd, const BkSealed *k, char *err, size_t en) {
    BstOne *all = malloc(BK_MAX_SNAPS * sizeof *all);
    BkStore *s = store_new(mfd, k);
    Use *u = malloc(sizeof *u);
    uint8_t mine[32], sk[64], seed[32], h[32];
    int n = all && s && u ? bst_list(mfd, k, all, BK_MAX_SNAPS, NULL) : -1, r = -1;
    lerr_set(err, en, "backup.saveFailed", NULL);
    if (n >= 0) {
        memcpy(seed, k->seed, 32);
        crypto_eddsa_key_pair(sk, mine, seed);
        crypto_wipe(sk, sizeof sk);
        crypto_wipe(seed, sizeof seed);
        state_open(s);
        s->bdir = sub(mfd, "backups", 0);
    }
    /* the newest of this computer; without one, another's of the set: after a computer is lost, what was restored from it is in it already */
    for (int j = 2 * n - 1; j >= 0 && s->segd >= 0; j--) {
        int i = j % n, any = j < n;
        size_t len;
        char *b = use_file(s->bdir, all[i].id, k, u, &len);
        if (b) sha256(b, len, h);
        free(b);
        if (!b || !u->trusted || (!any && memcmp(u->signer, mine, 32))) continue;
        BkView *v = bst_view(mfd, k, all[i].id, err, en);
        Buf t = { 0 };
        if (!v) break;
        index_head(&t, all[i].id, h);
        r = 0;
        for (int g = 0; g < v->segs.n && !r; g++) {
            if (bk_stop()) { r = -1; break; }
            char name[65];
            int q = seg_load(v, g);
            hex_encode(v->segs.v[g].sha, 32, name);
            if (q < 0 || file_put(s->segd, name, v->kept[q].text, strlen(v->kept[q].text))) r = -1;
            addseg(&t, &v->segs.v[g]);
        }
        if (!r && (t.bad || file_put(s->st, "index", t.p, t.n))) r = -1;
        free(t.p);
        if (r) lerr_set(err, en, "backup.saveFailed", NULL);
        bst_view_free(v);
        break;
    }
    if (s) store_free(s);
    free(all);
    free(u);
    if (!r) err[0] = 0;
    return r;
}
