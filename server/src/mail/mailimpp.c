/* mailimpp.c — the parsers of lord-mailimport (mailimpp.h). Hostile input: bounds on every read. */
#include "mailimpp.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ================================================================== lines */

int mi_request_line(int fmt, uint64_t cursor, uint64_t max, char *out, size_t cap) {
    const char *f = fmt == MI_MBOX ? "mbox" : fmt == MI_EML ? "eml" : fmt == MI_PST ? "pst" : NULL;
    if (!f) return -1;
    int n = snprintf(out, cap, "%s %llu %llu\n", f, (unsigned long long)cursor, (unsigned long long)max);
    return n > 0 && (size_t)n < cap ? 0 : -1;
}

static int num(const char **p, const char *e, uint64_t *v) {
    const char *s = *p;
    uint64_t x = 0;
    int nd = 0;
    while (s < e && *s >= '0' && *s <= '9') {
        if (++nd > 19) return -1;
        x = x * 10 + (uint64_t)(*s++ - '0');
    }
    if (!nd || (nd > 1 && **p == '0')) return -1;
    *v = x;
    *p = s;
    return 0;
}

int mi_request_parse(const char *s, size_t n, int *fmt, uint64_t *cursor, uint64_t *max) {
    if (!n || n > MI_LINE_MAX || s[n - 1] != '\n' || memchr(s, 0, n)) return -1;
    const char *e = s + n - 1, *p = s;
    if (e - p > 5 && !memcmp(p, "mbox ", 5)) { *fmt = MI_MBOX; p += 5; }
    else if (e - p > 4 && !memcmp(p, "eml ", 4)) { *fmt = MI_EML; p += 4; }
    else if (e - p > 4 && !memcmp(p, "pst ", 4)) { *fmt = MI_PST; p += 4; }
    else return -1;
    if (num(&p, e, cursor) || p >= e || *p++ != ' ' || num(&p, e, max) || p != e) return -1;
    if (*max < 1 || *max > MI_CHUNK_MAX) return -1;
    return 0;
}

int mi_answer_line(const MiResult *r, char *out, size_t cap) {
    int n;
    if (r->error[0]) n = snprintf(out, cap, "error %s\n", r->error);
    else n = snprintf(out, cap, "ok %llu %llu %llu %d\n", (unsigned long long)r->count, (unsigned long long)r->skipped,
                      (unsigned long long)r->next, r->done ? 1 : 0);
    return n > 0 && (size_t)n < cap ? 0 : -1;
}

int mi_answer_parse(const char *s, size_t n, MiResult *r) {
    memset(r, 0, sizeof *r);
    if (!n || n > MI_LINE_MAX || s[n - 1] != '\n' || memchr(s, 0, n)) return -1;
    const char *e = s + n - 1, *p = s;
    if (e - p > 6 && !memcmp(p, "error ", 6)) {
        p += 6;
        size_t l = (size_t)(e - p);
        if (!l || l >= sizeof r->error) return -1;
        for (size_t i = 0; i < l; i++) if (!((p[i] >= 'a' && p[i] <= 'z') || p[i] == '-')) return -1;
        memcpy(r->error, p, l);
        return 0;
    }
    if (e - p < 3 || memcmp(p, "ok ", 3)) return -1;
    p += 3;
    uint64_t d;
    if (num(&p, e, &r->count) || p >= e || *p++ != ' ' || num(&p, e, &r->skipped) || p >= e || *p++ != ' ' ||
        num(&p, e, &r->next) || p >= e || *p++ != ' ' || num(&p, e, &d) || p != e || d > 1) { memset(r, 0, sizeof *r); return -1; }
    r->done = (int)d;
    return 0;
}

int mi_frame_head(size_t len, const char *folder, char *out, size_t cap) {
    size_t fl = folder ? strlen(folder) : 0;
    if (fl > MI_FOLDER_MAX || cap < 32 + 2 * fl) return -1;
    int n = snprintf(out, cap, "M %zu ", len);
    if (n <= 0) return -1;
    size_t o = (size_t)n;
    static const char X[] = "0123456789abcdef";
    if (!fl) out[o++] = '-';
    for (size_t i = 0; i < fl; i++) { out[o++] = X[(uint8_t)folder[i] >> 4]; out[o++] = X[(uint8_t)folder[i] & 15]; }
    out[o++] = '\n';
    out[o] = 0;
    return (int)o;
}

static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

int mi_frame_next(const uint8_t *buf, size_t n, size_t *pos, const uint8_t **msg, size_t *len, char *folder, size_t fcap) {
    size_t p = *pos;
    if (p == n) return 1;
    if (p > n || n - p < 6 || buf[p] != 'M' || buf[p + 1] != ' ') return -1;
    const uint8_t *nl = memchr(buf + p, '\n', n - p < 64 + 2 * MI_FOLDER_MAX ? n - p : 64 + 2 * MI_FOLDER_MAX);
    if (!nl) return -1;
    const char *s = (const char *)buf + p + 2, *e = (const char *)nl;
    uint64_t l;
    if (num(&s, e, &l) || s >= e || *s++ != ' ' || l > MI_MSG_MAX) return -1;
    size_t fo = 0;
    if (e - s == 1 && *s == '-') folder[0] = 0;
    else {
        if ((e - s) % 2 || (size_t)(e - s) / 2 >= fcap || e == s) return -1;
        for (; s < e; s += 2) {
            int a = hexv(s[0]), b = hexv(s[1]);
            if (a < 0 || b < 0) return -1;
            folder[fo++] = (char)(a * 16 + b);
        }
        folder[fo] = 0;
        if (memchr(folder, 0, fo)) return -1;
    }
    size_t body = (size_t)(nl - buf) + 1;
    if (n - body < l + 1 || buf[body + l] != '\n') return -1;
    *msg = buf + body;
    *len = (size_t)l;
    *pos = body + l + 1;
    return 0;
}

/* ================================================================== mbox */

/* a separator line: "From " at the start of the file or after an empty line (mboxo/mboxrd as Thunderbird writes it).
 * Apple Mail and Thunderbird both escape "From " in bodies, so the empty-line rule only guards old files. */
static int from_line(const uint8_t *f, size_t n, size_t at) {
    if (n - at < 5 || memcmp(f + at, "From ", 5)) return 0;
    if (at == 0) return 1;
    if (at >= 2 && f[at - 1] == '\n' && f[at - 2] == '\n') return 1;
    if (at >= 3 && f[at - 1] == '\n' && f[at - 2] == '\r' && f[at - 3] == '\n') return 1;
    return 0;
}

static size_t next_sep(const uint8_t *f, size_t n, size_t from) {
    size_t p = from;
    while (p < n) {
        const uint8_t *nl = memchr(f + p, '\n', n - p);
        if (!nl) return n;
        p = (size_t)(nl - f) + 1;
        if (p < n && f[p] == 'F' && from_line(f, n, p)) return p;
    }
    return n;
}

/* un-quotes ^>+From  once (mboxrd) and drops the separator's trailing empty line */
static uint8_t *mbox_body(const uint8_t *s, size_t l, size_t *out) {
    while (l && (s[l - 1] == '\n' || s[l - 1] == '\r')) l--;
    uint8_t *o = malloc(l + 3);
    if (!o) return NULL;
    size_t k = 0, i = 0;
    while (i < l) {
        size_t j = i;
        while (j < l && s[j] == '>') j++;
        if (j > i && l - j >= 5 && !memcmp(s + j, "From ", 5)) i++;
        const uint8_t *nl = memchr(s + i, '\n', l - i);
        size_t e = nl ? (size_t)(nl - s) + 1 : l;
        memcpy(o + k, s + i, e - i);
        k += e - i;
        i = e;
    }
    o[k++] = '\r';
    o[k++] = '\n';
    *out = k;
    return o;
}

int mi_mbox(const uint8_t *f, size_t n, uint64_t from, MiEmit emit, void *ctx, MiResult *r) {
    memset(r, 0, sizeof *r);
    if (from > n) { snprintf(r->error, sizeof r->error, "format"); return -1; }
    size_t p = (size_t)from;
    if (p == 0) {
        /* skip leading blank lines; the file must start with a separator */
        while (p < n && (f[p] == '\n' || f[p] == '\r')) p++;
        if (p == n) { r->done = 1; r->next = n; return 0; }
        if (n - p < 5 || memcmp(f + p, "From ", 5)) { snprintf(r->error, sizeof r->error, "format"); return -1; }
    } else if (p < n && (n - p < 5 || memcmp(f + p, "From ", 5))) { snprintf(r->error, sizeof r->error, "format"); return -1; }
    while (p < n) {
        const uint8_t *nl = memchr(f + p, '\n', n - p);
        size_t body = nl ? (size_t)(nl - f) + 1 : n;
        size_t end = next_sep(f, n, body);
        size_t ml = end - body;
        if (ml > MI_MSG_MAX || ml == 0) { r->skipped++; p = end; continue; }
        size_t ol;
        uint8_t *m = mbox_body(f + body, ml, &ol);
        if (!m) { snprintf(r->error, sizeof r->error, "memory"); r->next = p; return -1; }
        int e = emit(ctx, "", m, ol);
        free(m);
        if (e < 0) { snprintf(r->error, sizeof r->error, "write"); r->next = p; return -1; }
        if (e > 0) { r->next = p; return 0; }
        r->count++;
        p = end;
    }
    r->next = n;
    r->done = 1;
    return 0;
}

int mi_eml(const uint8_t *f, size_t n, uint64_t from, MiEmit emit, void *ctx, MiResult *r) {
    memset(r, 0, sizeof *r);
    r->done = 1;
    r->next = 1;
    if (from) return 0;
    if (!n || n > MI_MSG_MAX) { r->skipped = 1; return 0; }
    /* a message: some header line "Name: value" before the first empty line */
    const uint8_t *colon = memchr(f, ':', n < 1000 ? n : 1000);
    if (!colon || colon == f) { snprintf(r->error, sizeof r->error, "format"); r->next = 0; r->done = 0; return -1; }
    for (const uint8_t *c = f; c < colon; c++) if (*c <= ' ' || *c >= 127) { snprintf(r->error, sizeof r->error, "format"); r->next = 0; r->done = 0; return -1; }
    int e = emit(ctx, "", f, n);
    if (e < 0) { snprintf(r->error, sizeof r->error, "write"); r->next = 0; r->done = 0; return -1; }
    if (e > 0) { r->next = 0; r->done = 0; return 0; }
    r->count = 1;
    return 0;
}

/* mboxrd export */
char *mi_mbox_entry(const char *raw, size_t len, const char *from_addr, int64_t date, size_t *out_len) {
    if (len > MI_MSG_MAX) return NULL;
    char addr[256];
    size_t al = 0;
    for (const char *s = from_addr ? from_addr : ""; *s && al < sizeof addr - 1; s++) if ((unsigned char)*s > ' ' && *s != 127) addr[al++] = *s;
    addr[al] = 0;
    time_t t = (time_t)date;
    struct tm tm;
    char ds[64];
    if (!gmtime_r(&t, &tm) || !strftime(ds, sizeof ds, "%a %b %e %H:%M:%S %Y", &tm)) snprintf(ds, sizeof ds, "Thu Jan  1 00:00:00 1970");
    size_t cap = len + len / 8 + 512;
    char *o = malloc(cap);
    if (!o) return NULL;
    size_t k = (size_t)snprintf(o, cap, "From %s %s\n", al ? addr : "MAILER-DAEMON", ds);
    size_t i = 0;
    while (i < len) {
        const char *nl = memchr(raw + i, '\n', len - i);
        size_t e = nl ? (size_t)(nl - raw) + 1 : len;
        size_t j = i;
        while (j < e && raw[j] == '>') j++;
        int quote = e - j >= 5 && !memcmp(raw + j, "From ", 5);
        size_t need = k + (e - i) + 4;
        if (need > cap) {
            cap = need + len / 4 + 64;
            char *g = realloc(o, cap);
            if (!g) { free(o); return NULL; }
            o = g;
        }
        if (quote) o[k++] = '>';
        /* CRLF → LF inside the mbox */
        size_t ln = e - i;
        memcpy(o + k, raw + i, ln);
        k += ln;
        if (ln >= 2 && o[k - 1] == '\n' && o[k - 2] == '\r') { o[k - 2] = '\n'; k--; }
        i = e;
    }
    if (k && o[k - 1] != '\n') o[k++] = '\n';
    o[k++] = '\n';
    *out_len = k;
    return o;
}

/* ================================================================== pst ([MS-PST], Unicode only) */

static const uint8_t PST_I[256] = {
    /* mpbbI of [MS-PST] 5.1 (the inverse of mpbbR): decodes NDB_CRYPT_PERMUTE */
#include "pst_permute.h"
};

#define PG 512
#define DEPTH_MAX 10
#define BLOCKS_MAX 65536u
#define NODE_MAX (256u << 20)
#define PROPS_MAX 4096
#define SUB_MAX 8192
#define MSGS_MAX 2000000u

typedef struct { const uint8_t *f; size_t n; int crypt; uint64_t nbt, bbt; int bad; uint32_t visits; } Pst;

static uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t u32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t u64(const uint8_t *p) { return (uint64_t)u32(p) | (uint64_t)u32(p + 4) << 32; }

static const uint8_t *page(Pst *P, uint64_t ib, int ptype) {
    if (ib > P->n || P->n - ib < PG) { P->bad = 1; return NULL; }
    const uint8_t *g = P->f + ib;
    if (g[PG - 16] != ptype || g[PG - 15] != ptype) { P->bad = 1; return NULL; }
    return g;
}

/* BBT: bid → (ib, cb) */
static int bbt_find(Pst *P, uint64_t bid, uint64_t *ib, uint32_t *cb) {
    bid &= ~1ULL;
    uint64_t at = P->bbt;
    for (int d = 0; d < DEPTH_MAX; d++) {
        const uint8_t *g = page(P, at, 0x80);
        if (!g) return -1;
        int c = g[488], lvl = g[491], esz = g[490];
        if (lvl > 0) {
            if (esz != 24 || c > 488 / 24 || c < 1) { P->bad = 1; return -1; }
            int k = -1;
            for (int i = 0; i < c; i++) if ((u64(g + i * 24) & ~1ULL) <= bid) k = i;
            if (k < 0) return -1;
            at = u64(g + k * 24 + 16);
            continue;
        }
        if (esz != 24 || c > 488 / 24) { P->bad = 1; return -1; }
        for (int i = 0; i < c; i++) {
            const uint8_t *e = g + i * 24;
            if ((u64(e) & ~1ULL) == bid) { *ib = u64(e + 8); *cb = u16(e + 16); return 0; }
        }
        return -1;
    }
    P->bad = 1;
    return -1;
}

typedef struct { uint32_t nid, parent; uint64_t data, sub; } NEnt;

static int nbt_find(Pst *P, uint32_t nid, NEnt *out) {
    uint64_t at = P->nbt;
    for (int d = 0; d < DEPTH_MAX; d++) {
        const uint8_t *g = page(P, at, 0x81);
        if (!g) return -1;
        int c = g[488], lvl = g[491], esz = g[490];
        if (lvl > 0) {
            if (esz != 24 || c > 488 / 24 || c < 1) { P->bad = 1; return -1; }
            int k = -1;
            for (int i = 0; i < c; i++) if ((uint32_t)u64(g + i * 24) <= nid) k = i;
            if (k < 0) return -1;
            at = u64(g + k * 24 + 16);
            continue;
        }
        if (esz != 32 || c > 488 / 32) { P->bad = 1; return -1; }
        for (int i = 0; i < c; i++) {
            const uint8_t *e = g + i * 32;
            if ((uint32_t)u64(e) == nid) { out->nid = nid; out->data = u64(e + 8); out->sub = u64(e + 16); out->parent = u32(e + 24); return 0; }
        }
        return -1;
    }
    P->bad = 1;
    return -1;
}

/* every leaf entry of the NBT whose type is a normal message (0x04), in order */
static int nbt_walk(Pst *P, uint64_t at, int depth, NEnt **v, uint32_t *n, uint32_t *cap) {
    /* a looping tree (a child pointing back up) ends here, not after 20^10 pages */
    if (depth >= DEPTH_MAX || ++P->visits > 200000) { P->bad = 1; return -1; }
    const uint8_t *g = page(P, at, 0x81);
    if (!g) return -1;
    int c = g[488], lvl = g[491], esz = g[490];
    if (lvl > 0) {
        if (esz != 24 || c > 488 / 24) { P->bad = 1; return -1; }
        for (int i = 0; i < c; i++) {
            uint64_t child = u64(g + i * 24 + 16);
            if (child == at) { P->bad = 1; return -1; }
            if (nbt_walk(P, child, depth + 1, v, n, cap)) return -1;
        }
        return 0;
    }
    if (esz != 32 || c > 488 / 32) { P->bad = 1; return -1; }
    for (int i = 0; i < c; i++) {
        const uint8_t *e = g + i * 32;
        uint32_t nid = (uint32_t)u64(e);
        if ((nid & 0x1F) != 0x04) continue;
        if (*n >= MSGS_MAX) return 0;
        if (*n == *cap) {
            uint32_t nc = *cap ? *cap * 2 : 1024;
            NEnt *g2 = realloc(*v, nc * sizeof **v);
            if (!g2) return -1;
            *v = g2;
            *cap = nc;
        }
        (*v)[(*n)++] = (NEnt){ nid, u32(e + 24), u64(e + 8), u64(e + 16) };
    }
    return 0;
}

/* a block's bytes (decoded when it is an external data block of a permute-encrypted file); malloc'd */
static uint8_t *block(Pst *P, uint64_t bid, uint32_t *len) {
    uint64_t ib;
    uint32_t cb;
    if (bbt_find(P, bid, &ib, &cb)) { P->bad = 1; return NULL; }
    if (ib > P->n || P->n - ib < cb || cb > 8192) { P->bad = 1; return NULL; }
    uint8_t *b = malloc(cb ? cb : 1);
    if (!b) return NULL;
    memcpy(b, P->f + ib, cb);
    if (!(bid & 2) && P->crypt == 1) for (uint32_t i = 0; i < cb; i++) b[i] = PST_I[b[i]];
    *len = cb;
    return b;
}

typedef struct { uint8_t *p; uint32_t n; } Blk;
typedef struct { Blk *b; uint32_t n, cap; size_t total; } Blks;

static void blks_free(Blks *s) { for (uint32_t i = 0; i < s->n; i++) free(s->b[i].p); free(s->b); memset(s, 0, sizeof *s); }

static int blks_add(Blks *s, uint8_t *p, uint32_t n) {
    if (s->n >= BLOCKS_MAX || s->total + n > NODE_MAX) { free(p); return -1; }
    if (s->n == s->cap) {
        uint32_t nc = s->cap ? s->cap * 2 : 8;
        Blk *g = realloc(s->b, nc * sizeof *g);
        if (!g) { free(p); return -1; }
        s->b = g;
        s->cap = nc;
    }
    s->b[s->n++] = (Blk){ p, n };
    s->total += n;
    return 0;
}

/* the data blocks of a node: one external block, or an XBLOCK / XXBLOCK tree */
static int node_blocks(Pst *P, uint64_t bid, int depth, Blks *out) {
    if (depth > 2) { P->bad = 1; return -1; }
    uint32_t n;
    uint8_t *b = block(P, bid, &n);
    if (!b) return -1;
    if (!(bid & 2)) return blks_add(out, b, n);
    if (n < 8 || b[0] != 0x01 || (b[1] != 1 && b[1] != 2)) { free(b); P->bad = 1; return -1; }
    uint32_t c = u16(b + 2);
    if (8 + (size_t)c * 8 > n) { free(b); P->bad = 1; return -1; }
    int lvl = b[1];
    for (uint32_t i = 0; i < c; i++) {
        uint64_t child = u64(b + 8 + i * 8);
        if (lvl == 2 ? node_blocks(P, child, depth + 1, out) : (child & 2) ? (P->bad = 1, -1) : node_blocks(P, child, depth + 1, out)) { free(b); return -1; }
    }
    free(b);
    return 0;
}

/* the subnodes of a node (SLBLOCK / SIBLOCK tree) */
typedef struct { uint32_t nid; uint64_t data, sub; } Sub;
typedef struct { Sub *s; uint32_t n, cap; } Subs;

static int subs_collect(Pst *P, uint64_t bid, int depth, Subs *out) {
    if (!bid) return 0;
    if (depth > 3 || !(bid & 2)) { P->bad = 1; return -1; }
    uint32_t n;
    uint8_t *b = block(P, bid, &n);
    if (!b) return -1;
    if (n < 8 || b[0] != 0x02) { free(b); P->bad = 1; return -1; }
    uint32_t c = u16(b + 2);
    int lvl = b[1];
    size_t esz = lvl ? 16 : 24;
    if (8 + (size_t)c * esz > n || lvl > 1) { free(b); P->bad = 1; return -1; }
    for (uint32_t i = 0; i < c; i++) {
        const uint8_t *e = b + 8 + i * esz;
        if (lvl) { if (subs_collect(P, u64(e + 8), depth + 1, out)) { free(b); return -1; } continue; }
        if (out->n >= SUB_MAX) break;
        if (out->n == out->cap) {
            uint32_t nc = out->cap ? out->cap * 2 : 16;
            Sub *g = realloc(out->s, nc * sizeof *g);
            if (!g) { free(b); return -1; }
            out->s = g;
            out->cap = nc;
        }
        out->s[out->n++] = (Sub){ (uint32_t)u64(e), u64(e + 8), u64(e + 16) };
    }
    free(b);
    return 0;
}

/* ---- heap on node, BTH, property context ---- */

static int hn_alloc(const Blks *h, uint32_t hid, const uint8_t **p, uint32_t *len) {
    if (hid & 0x1F) return -1;
    uint32_t bi = hid >> 16, idx = (hid >> 5) & 0x7FF;
    if (bi >= h->n || !idx) return -1;
    const Blk *b = &h->b[bi];
    if (b->n < 4) return -1;
    uint32_t pm = u16(b->p);
    if ((size_t)pm + 4 > b->n) return -1;
    uint32_t ca = u16(b->p + pm);
    if (idx > ca || (size_t)pm + 4 + ((size_t)ca + 1) * 2 > b->n) return -1;
    uint32_t s = u16(b->p + pm + 4 + (idx - 1) * 2), e = u16(b->p + pm + 4 + idx * 2);
    if (s > e || e > pm) return -1;
    *p = b->p + s;
    *len = e - s;
    return 0;
}

typedef struct { uint16_t id, type; uint32_t val; } Prop;
typedef struct { Prop p[PROPS_MAX]; int n; } Props;

static int bth_walk(const Blks *h, uint32_t hid, int levels, int ck, int ce, Props *out, int depth) {
    if (depth > 8) return -1;
    if (!hid) return 0;
    const uint8_t *r;
    uint32_t rl;
    if (hn_alloc(h, hid, &r, &rl)) return -1;
    if (levels > 0) {
        uint32_t es = (uint32_t)ck + 4;
        for (uint32_t o = 0; o + es <= rl; o += es) if (bth_walk(h, u32(r + o + ck), levels - 1, ck, ce, out, depth + 1)) return -1;
        return 0;
    }
    uint32_t es = (uint32_t)ck + (uint32_t)ce;
    for (uint32_t o = 0; o + es <= rl && out->n < PROPS_MAX; o += es)
        out->p[out->n++] = (Prop){ u16(r + o), u16(r + o + 2), u32(r + o + 4) };
    return 0;
}

static int pc_read(const Blks *h, Props *out) {
    out->n = 0;
    if (!h->n || h->b[0].n < 12 || h->b[0].p[2] != 0xEC || h->b[0].p[3] != 0xBC) return -1;
    const uint8_t *hd;
    uint32_t hl;
    if (hn_alloc(h, u32(h->b[0].p + 4), &hd, &hl) || hl < 8 || hd[0] != 0xB5 || hd[1] != 2 || hd[2] != 6 || hd[3] > 7) return -1;
    return bth_walk(h, u32(hd + 4), hd[3], 2, 6, out, 0);
}

static const Prop *prop(const Props *ps, uint16_t id) {
    for (int i = 0; i < ps->n; i++) if (ps->p[i].id == id) return &ps->p[i];
    return NULL;
}

/* a property's bytes: inline (≤ 4 bytes), in the heap, or in a subnode. *own set when malloc'd. */
static int prop_bytes(Pst *P, const Blks *h, const Subs *subs, const Prop *pr, const uint8_t **p, size_t *len, uint8_t **own) {
    static uint8_t inl[4];
    *own = NULL;
    switch (pr->type) {
    case 0x0002: case 0x0003: case 0x000B: case 0x0004:
        inl[0] = (uint8_t)pr->val; inl[1] = (uint8_t)(pr->val >> 8); inl[2] = (uint8_t)(pr->val >> 16); inl[3] = (uint8_t)(pr->val >> 24);
        *p = inl; *len = 4;
        return 0;
    default: break;
    }
    uint32_t hnid = pr->val;
    if (!hnid) { *p = inl; *len = 0; return 0; }
    if (!(hnid & 0x1F)) {
        uint32_t l;
        if (hn_alloc(h, hnid, p, &l)) return -1;
        *len = l;
        return 0;
    }
    for (uint32_t i = 0; subs && i < subs->n; i++) {
        if (subs->s[i].nid != hnid) continue;
        Blks b = { 0 };
        if (node_blocks(P, subs->s[i].data, 0, &b)) { blks_free(&b); return -1; }
        uint8_t *o = malloc(b.total ? b.total : 1);
        if (!o) { blks_free(&b); return -1; }
        size_t k = 0;
        for (uint32_t j = 0; j < b.n; j++) { memcpy(o + k, b.b[j].p, b.b[j].n); k += b.b[j].n; }
        blks_free(&b);
        *own = o;
        *p = o;
        *len = k;
        return 0;
    }
    return -1;
}

/* ---- text ---- */

typedef struct { char *p; size_t n, cap; int oom; } Out;

static void put(Out *o, const void *s, size_t n) {
    if (o->oom) return;
    if (o->n + n + 1 > o->cap) {
        size_t nc = (o->cap ? o->cap * 2 : 4096);
        while (nc < o->n + n + 1) nc *= 2;
        if (nc > (size_t)MI_MSG_MAX * 2) { o->oom = 1; return; }
        char *g = realloc(o->p, nc);
        if (!g) { o->oom = 1; return; }
        o->p = g;
        o->cap = nc;
    }
    memcpy(o->p + o->n, s, n);
    o->n += n;
    o->p[o->n] = 0;
}
static void puts_(Out *o, const char *s) { put(o, s, strlen(s)); }

static void utf8(Out *o, uint32_t c) {
    char b[4];
    if (c < 0x80) { b[0] = (char)c; put(o, b, 1); }
    else if (c < 0x800) { b[0] = (char)(0xC0 | c >> 6); b[1] = (char)(0x80 | (c & 63)); put(o, b, 2); }
    else if (c < 0x10000) { b[0] = (char)(0xE0 | c >> 12); b[1] = (char)(0x80 | ((c >> 6) & 63)); b[2] = (char)(0x80 | (c & 63)); put(o, b, 3); }
    else { b[0] = (char)(0xF0 | c >> 18); b[1] = (char)(0x80 | ((c >> 12) & 63)); b[2] = (char)(0x80 | ((c >> 6) & 63)); b[3] = (char)(0x80 | (c & 63)); put(o, b, 4); }
}

/* a string property as UTF-8 (UTF-16LE for 0x001F, Latin-1 for 0x001E), control characters other than tab/CR/LF dropped
 * when oneline (headers) */
static char *prop_text(Pst *P, const Blks *h, const Subs *subs, const Props *ps, uint16_t id, int oneline) {
    const Prop *pr = prop(ps, id);
    if (!pr || (pr->type != 0x001F && pr->type != 0x001E && pr->type != 0x0102)) return NULL;
    const uint8_t *p;
    size_t n;
    uint8_t *own;
    if (prop_bytes(P, h, subs, pr, &p, &n, &own)) return NULL;
    Out o = { 0 };
    if (pr->type == 0x001F) {
        for (size_t i = 0; i + 1 < n; i += 2) {
            uint32_t c = u16(p + i);
            if (c >= 0xD800 && c < 0xDC00 && i + 3 < n) {
                uint32_t d = u16(p + i + 2);
                if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); i += 2; }
                else c = 0xFFFD;
            } else if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
            if (!c) break;
            if (oneline && (c < 32 || c == 127)) c = ' ';
            utf8(&o, c);
        }
    } else if (pr->type == 0x001E) {
        for (size_t i = 0; i < n && p[i]; i++) utf8(&o, oneline && (p[i] < 32 || p[i] == 127) ? ' ' : p[i]);
    } else put(&o, p, n);
    free(own);
    if (o.oom) { free(o.p); return NULL; }
    if (!o.p) o.p = strdup("");
    return o.p;
}

static int64_t prop_time(Pst *P, const Blks *h, const Props *ps, uint16_t id) {
    const Prop *pr = prop(ps, id);
    if (!pr || pr->type != 0x0040) return 0;
    const uint8_t *p;
    size_t n;
    uint8_t *own;
    if (prop_bytes(P, h, NULL, pr, &p, &n, &own) || n < 8) { free(own); return 0; }
    uint64_t ft = u64(p);
    free(own);
    if (ft < 116444736000000000ULL) return 0;
    return (int64_t)((ft - 116444736000000000ULL) / 10000000ULL);
}

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static void b64(Out *o, const uint8_t *p, size_t n) {
    char line[80];
    size_t k = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)p[i] << 16 | (i + 1 < n ? (uint32_t)p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        line[k++] = B64[v >> 18];
        line[k++] = B64[(v >> 12) & 63];
        line[k++] = i + 1 < n ? B64[(v >> 6) & 63] : '=';
        line[k++] = i + 2 < n ? B64[v & 63] : '=';
        if (k == 76) { line[k++] = '\r'; line[k++] = '\n'; put(o, line, k); k = 0; }
    }
    if (k) { line[k++] = '\r'; line[k++] = '\n'; put(o, line, k); }
}

static int ascii_only(const char *s) { for (; *s; s++) if ((unsigned char)*s >= 127 || (unsigned char)*s < 32) return 0; return 1; }

/* a header value: plain ASCII, or one RFC 2047 encoded word per 45 bytes */
static void hval(Out *o, const char *s) {
    if (ascii_only(s)) { puts_(o, s); return; }
    size_t n = strlen(s), i = 0;
    while (i < n) {
        size_t take = n - i > 45 ? 45 : n - i;
        while (take > 1 && i + take < n && ((unsigned char)s[i + take] & 0xC0) == 0x80) take--;
        if (i) puts_(o, "\r\n ");
        puts_(o, "=?UTF-8?B?");
        Out t = { 0 };
        b64(&t, (const uint8_t *)s + i, take);
        if (t.n >= 2) put(o, t.p, t.n - 2);
        free(t.p);
        puts_(o, "?=");
        i += take;
    }
}

static void date_hdr(Out *o, int64_t t) {
    time_t tt = (time_t)t;
    struct tm tm;
    char b[64];
    if (t > 0 && gmtime_r(&tt, &tm) && strftime(b, sizeof b, "%a, %d %b %Y %H:%M:%S +0000", &tm)) { puts_(o, "Date: "); puts_(o, b); puts_(o, "\r\n"); }
}

/* the transport headers as received, without the MIME lines (the body is rebuilt) */
static void headers_from(Out *o, const char *h) {
    const char *s = h;
    int skip = 0;
    while (*s) {
        const char *nl = strchr(s, '\n');
        size_t l = nl ? (size_t)(nl - s) : strlen(s);
        size_t ll = l && s[l - 1] == '\r' ? l - 1 : l;
        if (!ll) break;
        if (*s == ' ' || *s == '\t') { if (!skip) { put(o, s, ll); puts_(o, "\r\n"); } }
        else {
            skip = !strncasecmp(s, "content-type:", 13) || !strncasecmp(s, "content-transfer-encoding:", 26) ||
                   !strncasecmp(s, "mime-version:", 13) || !strncasecmp(s, "content-disposition:", 20);
            if (!skip && memchr(s, ':', ll)) { put(o, s, ll); puts_(o, "\r\n"); }
            else skip = 1;
        }
        if (!nl) break;
        s = nl + 1;
    }
}

static void filename_param(Out *o, const char *name) {
    if (ascii_only(name) && !strpbrk(name, "\"\\")) { puts_(o, "; filename=\""); puts_(o, name); puts_(o, "\""); return; }
    puts_(o, "; filename*=UTF-8''");
    static const char X[] = "0123456789ABCDEF";
    for (const unsigned char *s = (const unsigned char *)name; *s; s++) {
        if (isalnum(*s) || strchr("-._~", *s)) put(o, s, 1);
        else { char e[3] = { '%', X[*s >> 4], X[*s & 15] }; put(o, e, 3); }
    }
}

static int mime_tag_ok(const char *t) {
    if (!t || !*t || strlen(t) > 100) return 0;
    const char *sl = strchr(t, '/');
    if (!sl || sl == t || !sl[1]) return 0;
    for (const char *s = t; *s; s++) if (!(isalnum((unsigned char)*s) || strchr("/+-.", *s))) return 0;
    return 1;
}

/* one message node → RFC 5322 text; NULL when it isn't mail or can't be read (*notmail set for the former) */
static char *pst_message(Pst *P, const NEnt *m, size_t *len, int *notmail) {
    *notmail = 0;
    Blks h = { 0 };
    Subs subs = { 0 };
    Props *ps = calloc(1, sizeof *ps);
    Out o = { 0 };
    char *cls = NULL, *th = NULL, *subj = NULL, *sname = NULL, *smail = NULL, *to = NULL, *cc = NULL, *mid = NULL, *body = NULL, *html = NULL;
    if (!ps || node_blocks(P, m->data, 0, &h) || pc_read(&h, ps) || subs_collect(P, m->sub, 0, &subs)) goto fail;
    cls = prop_text(P, &h, &subs, ps, 0x001A, 1);
    if (cls && *cls && strncasecmp(cls, "IPM.Note", 8) && strncasecmp(cls, "IPM.Post", 8) && strncasecmp(cls, "REPORT.", 7) && strcasecmp(cls, "IPM")) {
        *notmail = 1;
        goto fail;
    }
    th = prop_text(P, &h, &subs, ps, 0x007D, 0);
    subj = prop_text(P, &h, &subs, ps, 0x0037, 1);
    sname = prop_text(P, &h, &subs, ps, 0x0C1A, 1);
    smail = prop_text(P, &h, &subs, ps, 0x0C1F, 1);
    to = prop_text(P, &h, &subs, ps, 0x0E04, 1);
    cc = prop_text(P, &h, &subs, ps, 0x0E03, 1);
    mid = prop_text(P, &h, &subs, ps, 0x1035, 1);
    body = prop_text(P, &h, &subs, ps, 0x1000, 0);
    html = prop_text(P, &h, &subs, ps, 0x1013, 0);
    int64_t when = prop_time(P, &h, ps, 0x0E06);
    if (!when) when = prop_time(P, &h, ps, 0x0039);
    if (th && strchr(th, ':')) headers_from(&o, th);
    else {
        date_hdr(&o, when);
        puts_(&o, "From: ");
        if (sname && *sname) { hval(&o, sname); puts_(&o, " "); }
        puts_(&o, "<");
        puts_(&o, smail && *smail && ascii_only(smail) && !strpbrk(smail, "<>\r\n") ? smail : "unknown@invalid");
        puts_(&o, ">\r\n");
        if (to && *to) { puts_(&o, "To: "); hval(&o, to); puts_(&o, "\r\n"); }
        if (cc && *cc) { puts_(&o, "Cc: "); hval(&o, cc); puts_(&o, "\r\n"); }
        if (subj) { puts_(&o, "Subject: "); hval(&o, subj); puts_(&o, "\r\n"); }
        if (mid && *mid && ascii_only(mid) && !strpbrk(mid, "\r\n")) { puts_(&o, "Message-ID: "); puts_(&o, mid); puts_(&o, "\r\n"); }
    }
    puts_(&o, "MIME-Version: 1.0\r\n");
    /* attachments: subnodes of type 0x05 */
    int natt = 0;
    for (uint32_t i = 0; i < subs.n; i++) if ((subs.s[i].nid & 0x1F) == 0x05) natt++;
    char bnd[64], alt[64];
    snprintf(bnd, sizeof bnd, "=_lordos_imp_%08x_mix", m->nid);
    snprintf(alt, sizeof alt, "=_lordos_imp_%08x_alt", m->nid);
    if (natt) { puts_(&o, "Content-Type: multipart/mixed; boundary=\""); puts_(&o, bnd); puts_(&o, "\"\r\n\r\n--"); puts_(&o, bnd); puts_(&o, "\r\n"); }
    int both = body && html && *html;
    if (both) { puts_(&o, "Content-Type: multipart/alternative; boundary=\""); puts_(&o, alt); puts_(&o, "\"\r\n\r\n--"); puts_(&o, alt); puts_(&o, "\r\n"); }
    if (body || !html) {
        puts_(&o, "Content-Type: text/plain; charset=utf-8\r\nContent-Transfer-Encoding: base64\r\n\r\n");
        b64(&o, (const uint8_t *)(body ? body : ""), body ? strlen(body) : 0);
    }
    if (both) { puts_(&o, "--"); puts_(&o, alt); puts_(&o, "\r\n"); }
    if (html && *html) {
        const Prop *cp = prop(ps, 0x3FDE);
        uint32_t cpid = cp && cp->type == 0x0003 ? cp->val : 65001;
        puts_(&o, "Content-Type: text/html; charset=");
        puts_(&o, cpid == 1252 ? "windows-1252" : cpid == 28591 ? "iso-8859-1" : "utf-8");
        puts_(&o, "\r\nContent-Transfer-Encoding: base64\r\n\r\n");
        b64(&o, (const uint8_t *)html, strlen(html));
    }
    if (both) { puts_(&o, "--"); puts_(&o, alt); puts_(&o, "--\r\n"); }
    for (uint32_t i = 0; natt && i < subs.n && !o.oom; i++) {
        if ((subs.s[i].nid & 0x1F) != 0x05) continue;
        Blks ah = { 0 };
        Subs asub = { 0 };
        Props *ap = calloc(1, sizeof *ap);
        char *fn = NULL, *mt = NULL;
        const uint8_t *data;
        size_t dl;
        uint8_t *own = NULL;
        const Prop *dp;
        if (ap && !node_blocks(P, subs.s[i].data, 0, &ah) && !pc_read(&ah, ap) && !subs_collect(P, subs.s[i].sub, 0, &asub) &&
            (dp = prop(ap, 0x3701)) && dp->type == 0x0102 && !prop_bytes(P, &ah, &asub, dp, &data, &dl, &own)) {
            fn = prop_text(P, &ah, &asub, ap, 0x3707, 1);
            if (!fn || !*fn) { free(fn); fn = prop_text(P, &ah, &asub, ap, 0x3704, 1); }
            if (!fn || !*fn) { free(fn); fn = prop_text(P, &ah, &asub, ap, 0x3001, 1); }
            mt = prop_text(P, &ah, &asub, ap, 0x370E, 1);
            puts_(&o, "--"); puts_(&o, bnd); puts_(&o, "\r\nContent-Type: ");
            puts_(&o, mime_tag_ok(mt) ? mt : "application/octet-stream");
            puts_(&o, "\r\nContent-Transfer-Encoding: base64\r\nContent-Disposition: attachment");
            if (fn && *fn) filename_param(&o, fn);
            puts_(&o, "\r\n\r\n");
            b64(&o, data, dl);
        }
        free(own); free(fn); free(mt); free(ap); free(asub.s); blks_free(&ah);
    }
    if (natt) { puts_(&o, "--"); puts_(&o, bnd); puts_(&o, "--\r\n"); }
    free(cls); free(th); free(subj); free(sname); free(smail); free(to); free(cc); free(mid); free(body); free(html);
    free(ps); free(subs.s); blks_free(&h);
    if (o.oom || o.n > MI_MSG_MAX) { free(o.p); return NULL; }
    *len = o.n;
    return o.p;
fail:
    free(cls); free(th); free(subj); free(sname); free(smail); free(to); free(cc); free(mid); free(body); free(html);
    free(ps); free(subs.s); blks_free(&h); free(o.p);
    return NULL;
}

typedef struct { uint32_t nid; char name[MI_FOLDER_MAX + 1]; } FName;

static void folder_name(Pst *P, uint32_t nid, FName *cache, int *nc, char *out) {
    out[0] = 0;
    for (int i = 0; i < *nc; i++) if (cache[i].nid == nid) { snprintf(out, MI_FOLDER_MAX + 1, "%s", cache[i].name); return; }
    NEnt f;
    if (!nbt_find(P, nid, &f)) {
        Blks h = { 0 };
        Props *ps = calloc(1, sizeof *ps);
        if (ps && !node_blocks(P, f.data, 0, &h) && !pc_read(&h, ps)) {
            char *t = prop_text(P, &h, NULL, ps, 0x3001, 1);
            if (t) {
                size_t l = strlen(t);
                if (l > MI_FOLDER_MAX) { l = MI_FOLDER_MAX; while (l && ((unsigned char)t[l] & 0xC0) == 0x80) l--; }
                for (size_t i = 0; i < l; i++) if (t[i] == '/') t[i] = '-';
                memcpy(out, t, l);
                out[l] = 0;
                free(t);
            }
        }
        free(ps);
        blks_free(&h);
    }
    P->bad = 0;     /* a broken folder node only loses its name */
    if (*nc < 64) { cache[*nc].nid = nid; snprintf(cache[*nc].name, sizeof cache[*nc].name, "%s", out); (*nc)++; }
}

int mi_pst(const uint8_t *f, size_t n, uint64_t from, MiEmit emit, void *ctx, MiResult *r) {
    memset(r, 0, sizeof *r);
    if (n < 4096 || memcmp(f, "!BDN", 4) || f[8] != 'S' || f[9] != 'M') { snprintf(r->error, sizeof r->error, "format"); return -1; }
    uint16_t ver = u16(f + 10);
    if (ver != 23) { snprintf(r->error, sizeof r->error, "pst-version"); return -1; }
    Pst P = { .f = f, .n = n, .nbt = u64(f + 224), .bbt = u64(f + 240) };
    uint8_t cm = f[513];
    if (cm == 0) P.crypt = 0;
    else if (cm == 1) P.crypt = 1;
    else { snprintf(r->error, sizeof r->error, "pst-encryption"); return -1; }
    NEnt *msgs = NULL;
    uint32_t nm = 0, cap = 0;
    if (nbt_walk(&P, P.nbt, 0, &msgs, &nm, &cap)) { free(msgs); snprintf(r->error, sizeof r->error, "pst-corrupt"); return -1; }
    FName *fc = calloc(64, sizeof *fc);
    int nfc = 0;
    if (!fc) { free(msgs); snprintf(r->error, sizeof r->error, "memory"); return -1; }
    uint64_t i = from;
    for (; i < nm; i++) {
        size_t ml = 0;
        int notmail = 0;
        P.bad = 0;
        char *m = pst_message(&P, &msgs[i], &ml, &notmail);
        if (!m) { r->skipped++; continue; }
        char folder[MI_FOLDER_MAX + 1];
        folder_name(&P, msgs[i].parent, fc, &nfc, folder);
        int e = emit(ctx, folder, (const uint8_t *)m, ml);
        free(m);
        if (e < 0) { snprintf(r->error, sizeof r->error, "write"); break; }
        if (e > 0) break;
        r->count++;
    }
    r->next = i;
    r->done = i >= nm;
    free(fc);
    free(msgs);
    return r->error[0] ? -1 : 0;
}
