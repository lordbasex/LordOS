/* mailimport_test.c — lord-mailimport's parsers (mailimpp.c) and the helper itself (mailimpc.c). Run under ASan/UBSan
 * by `make test`: lines, frames, mbox (mboxrd quoting, chunks and resuming), .eml, a synthetic Unicode .pst encrypted with
 * NDB_CRYPT_PERMUTE (a folder and a message with a heap string, a time and an attachment), a fuzz pass over each, and
 * the helper on real files. Usage: mailimport-test [path of lord-mailimport] */
#include "../src/mail/mailimpp.h"
#include "../src/mail/mailimpc.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { int n, stop_after; char folder[300]; char *last; size_t last_len; size_t total; } Col;

static int col_emit(void *ctx, const char *folder, const uint8_t *msg, size_t len) {
    Col *c = ctx;
    if (c->stop_after && c->n >= c->stop_after) return 1;
    c->n++;
    snprintf(c->folder, sizeof c->folder, "%s", folder);
    free(c->last);
    c->last = malloc(len + 1);
    memcpy(c->last, msg, len);
    c->last[len] = 0;
    c->last_len = len;
    c->total += len;
    return 0;
}

static int null_emit(void *ctx, const char *folder, const uint8_t *msg, size_t len) {
    (void)ctx; (void)folder;
    volatile uint8_t x = 0;
    for (size_t i = 0; i < len; i++) x ^= msg[i];
    (void)x;
    return 0;
}

static void lines(void) {
    char b[200];
    int f;
    uint64_t c, m;
    CHECK(!mi_request_line(MI_PST, 42, 1000, b, sizeof b) && !strcmp(b, "pst 42 1000\n"), "request line");
    CHECK(!mi_request_parse(b, strlen(b), &f, &c, &m) && f == MI_PST && c == 42 && m == 1000, "request parse");
    const char *bad[] = { "pst 042 10\n", "pst 1 0\n", "zip 1 10\n", "mbox 1 10", "mbox -1 10\n", "mbox 1 99999999999\n", "mbox 1  10\n", "eml 1 10 \n", NULL };
    for (int i = 0; bad[i]; i++) CHECK(mi_request_parse(bad[i], strlen(bad[i]), &f, &c, &m), "bad request %d", i);
    MiResult r = { .count = 3, .skipped = 1, .next = 77, .done = 1 }, q;
    CHECK(!mi_answer_line(&r, b, sizeof b) && !strcmp(b, "ok 3 1 77 1\n"), "answer line");
    CHECK(!mi_answer_parse(b, strlen(b), &q) && q.count == 3 && q.skipped == 1 && q.next == 77 && q.done == 1, "answer parse");
    CHECK(!mi_answer_parse("error pst-version\n", 18, &q) && !strcmp(q.error, "pst-version"), "error parse");
    const char *badA[] = { "ok 1 2 3 2\n", "ok 1 2 3\n", "error PST\n", "error \n", "error a\"b\n", "ok 1 2 3 1 \n", "okay\n", NULL };
    for (int i = 0; badA[i]; i++) CHECK(mi_answer_parse(badA[i], strlen(badA[i]), &q), "bad answer %d", i);
}

static void frames(void) {
    char h[700];
    int hl = mi_frame_head(5, "Bandeja", h, sizeof h);
    char buf[800];
    size_t n = 0;
    memcpy(buf, h, (size_t)hl); n += (size_t)hl;
    memcpy(buf + n, "hello\n", 6); n += 6;
    hl = mi_frame_head(2, "", h, sizeof h);
    memcpy(buf + n, h, (size_t)hl); n += (size_t)hl;
    memcpy(buf + n, "hi\n", 3); n += 3;
    size_t pos = 0, l;
    const uint8_t *m;
    char f[300];
    CHECK(!mi_frame_next((uint8_t *)buf, n, &pos, &m, &l, f, sizeof f) && l == 5 && !memcmp(m, "hello", 5) && !strcmp(f, "Bandeja"), "frame 1");
    CHECK(!mi_frame_next((uint8_t *)buf, n, &pos, &m, &l, f, sizeof f) && l == 2 && !f[0], "frame 2");
    CHECK(mi_frame_next((uint8_t *)buf, n, &pos, &m, &l, f, sizeof f) == 1, "frames end");
    const char *bad[] = { "M 5 -\nhell", "M 5 -\nhelloX", "M 99999999999 -\n", "M 2 4\nhi\n", "M 2 zz\nhi\n", "X 2 -\nhi\n", "M 2 0000\nhi\n", NULL };
    for (int i = 0; bad[i]; i++) { pos = 0; CHECK(mi_frame_next((const uint8_t *)bad[i], strlen(bad[i]), &pos, &m, &l, f, sizeof f) < 0, "bad frame %d", i); }
}

static const char MBOX[] =
    "From a@example.org Mon Jan  1 00:00:00 2024\n"
    "From: a@example.org\nSubject: one\n\nbody one\n>From the start\n>>From quoted twice\nFrom here (not a separator)\n\n"
    "From b@example.org Mon Jan  1 00:00:00 2024\n"
    "From: b@example.org\nSubject: two\n\nbody two\n\n"
    "From c@example.org Mon Jan  1 00:00:00 2024\n"
    "From: c@example.org\nSubject: three\n\nbody three\n";

static void mbox(void) {
    Col c = { 0 };
    MiResult r;
    CHECK(!mi_mbox((const uint8_t *)MBOX, sizeof MBOX - 1, 0, col_emit, &c, &r) && r.count == 3 && r.done && c.n == 3, "mbox 3 messages (%d)", c.n);
    CHECK(c.last && strstr(c.last, "Subject: three"), "mbox last");
    Col c1 = { .stop_after = 1 };
    CHECK(!mi_mbox((const uint8_t *)MBOX, sizeof MBOX - 1, 0, col_emit, &c1, &r) && r.count == 1 && !r.done && r.next > 0, "mbox chunk");
    CHECK(c1.last && strstr(c1.last, "\nFrom the start") && strstr(c1.last, "\n>From quoted twice") && strstr(c1.last, "From here (not"), "mboxrd unquote");
    Col c2 = { 0 };
    MiResult r2;
    CHECK(!mi_mbox((const uint8_t *)MBOX, sizeof MBOX - 1, r.next, col_emit, &c2, &r2) && r2.count == 2 && r2.done, "mbox resume");
    CHECK(mi_mbox((const uint8_t *)MBOX, sizeof MBOX - 1, 5, col_emit, &c2, &r2) && !strcmp(r2.error, "format"), "mbox cursor mid-line");
    CHECK(mi_mbox((const uint8_t *)"Subject: x\n\nhi\n", 15, 0, col_emit, &c2, &r2), "not an mbox");
    /* export and back */
    size_t el;
    const char *raw = "From: x@y\r\nSubject: s\r\n\r\nFrom the top\r\n>From quoted\r\n";
    char *e = mi_mbox_entry(raw, strlen(raw), "x@y", 0, &el);
    CHECK(e && !strncmp(e, "From x@y ", 9) && strstr(e, "\n>From the top\n") && strstr(e, "\n>>From quoted\n"), "mbox export quoting");
    Col c3 = { 0 };
    CHECK(e && !mi_mbox((const uint8_t *)e, el, 0, col_emit, &c3, &r2) && c3.n == 1 && strstr(c3.last, "\nFrom the top\n") && strstr(c3.last, "\n>From quoted"), "mbox round trip");
    free(e);
    free(c.last); free(c1.last); free(c2.last); free(c3.last);
}

static void eml(void) {
    Col c = { 0 };
    MiResult r;
    const char *m = "Subject: hi\r\nFrom: a@b\r\n\r\nbody\r\n";
    CHECK(!mi_eml((const uint8_t *)m, strlen(m), 0, col_emit, &c, &r) && c.n == 1 && r.done, "eml");
    CHECK(mi_eml((const uint8_t *)"\x01\x02 binary", 9, 0, col_emit, &c, &r), "eml not a message");
    free(c.last);
}

/* ---- a synthetic Unicode PST ---- */

static uint8_t R[256];

static void p16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void p32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static void p64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i)); }

typedef struct { uint8_t b[1024]; size_t n; int nalloc; uint16_t off[32]; } Heap;

static uint32_t hp_add(Heap *h, const void *d, size_t n) {
    if (!h->nalloc) { h->n = 12; h->off[0] = 12; }
    memcpy(h->b + h->n, d, n);
    h->n += n;
    h->off[++h->nalloc] = (uint16_t)h->n;
    return (uint32_t)h->nalloc << 5;
}

static size_t hp_finish(Heap *h, uint8_t *out) {
    size_t pm = (h->n + 1) & ~(size_t)1;
    memcpy(out, h->b, h->n);
    p16(out, (uint32_t)pm);
    out[2] = 0xEC; out[3] = 0xBC;
    p32(out + 4, 1 << 5);
    p16(out + pm, (uint32_t)h->nalloc);
    p16(out + pm + 2, 0);
    for (int i = 0; i <= h->nalloc; i++) p16(out + pm + 4 + 2 * i, h->off[i]);
    return pm + 4 + 2 * ((size_t)h->nalloc + 1);
}

static void utf16(const char *s, uint8_t *o, size_t *n) {
    size_t k = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p;) {
        uint32_t c = *p++;
        if (c >= 0xC0) { c = ((c & 0x1F) << 6) | (*p++ & 0x3F); }
        o[k++] = (uint8_t)c; o[k++] = (uint8_t)(c >> 8);
    }
    *n = k;
}

/* a PC: props (id, type, value bytes for heap types or the inline value) */
typedef struct { uint16_t id, type; const char *s; uint32_t inl; uint64_t t; uint32_t nid; } PDef;

static size_t make_pc(const PDef *d, int nd, uint8_t *out) {
    Heap h = { 0 };
    uint8_t bth[8] = { 0xB5, 2, 6, 0 };
    hp_add(&h, bth, 8);                 /* hid 0x20: the BTH header */
    uint8_t recs[8 * 16];
    uint32_t rh = hp_add(&h, recs, 8 * (size_t)nd);     /* hid 0x40: the records, filled below */
    p32(h.b + 12 + 4, rh);
    for (int i = 0; i < nd; i++) {
        uint32_t v = d[i].inl;
        if (d[i].type == 0x001F) { uint8_t u[400]; size_t un; utf16(d[i].s, u, &un); v = hp_add(&h, u, un); }
        else if (d[i].type == 0x0040) { uint8_t t[8]; p64(t, d[i].t); v = hp_add(&h, t, 8); }
        else if (d[i].type == 0x0102) v = d[i].nid;
        uint8_t *r = h.b + 12 + 8 + 8 * (size_t)i;
        p16(r, d[i].id); p16(r + 2, d[i].type); p32(r + 4, v);
    }
    return hp_finish(&h, out);
}

static void crypt_block(uint8_t *p, size_t n) { for (size_t i = 0; i < n; i++) p[i] = R[p[i]]; }

static uint8_t *make_pst(size_t *len) {
    const uint8_t Iv[256] = {
#include "../src/mail/pst_permute.h"
    };
    for (int i = 0; i < 256; i++) R[Iv[i]] = (uint8_t)i;
    size_t n = 8192;
    uint8_t *f = calloc(1, n);
    memcpy(f, "!BDN", 4); f[8] = 'S'; f[9] = 'M'; p16(f + 10, 23);
    p64(f + 216, 0x100); p64(f + 224, 1024);    /* NBT root */
    p64(f + 232, 0x104); p64(f + 240, 1536);    /* BBT root */
    f[513] = 1;                                  /* NDB_CRYPT_PERMUTE */
    /* blocks */
    uint8_t blk[1024];
    PDef folder[] = { { 0x3001, 0x001F, "Bandeja", 0, 0, 0 } };
    size_t fl = make_pc(folder, 1, blk);
    crypt_block(blk, fl);
    memcpy(f + 2048, blk, fl);
    PDef msg[] = {
        { 0x001A, 0x001F, "IPM.Note", 0, 0, 0 }, { 0x0037, 0x001F, "Hola caf\xc3\xa9", 0, 0, 0 },
        { 0x0C1A, 0x001F, "Ana", 0, 0, 0 }, { 0x0C1F, 0x001F, "ana@example.org", 0, 0, 0 },
        { 0x1000, 0x001F, "Cuerpo del mensaje", 0, 0, 0 }, { 0x0E06, 0x0040, NULL, 0, 132500000000000000ULL, 0 },
    };
    size_t ml = make_pc(msg, 6, blk);
    crypt_block(blk, ml);
    memcpy(f + 3072, blk, ml);
    /* a contact (not mail): skipped */
    PDef con[] = { { 0x001A, 0x001F, "IPM.Contact", 0, 0, 0 } };
    size_t cl = make_pc(con, 1, blk);
    crypt_block(blk, cl);
    memcpy(f + 4096, blk, cl);
    /* NBT leaf at 1024: folder 0x122, message 0x200024, contact 0x200044 */
    uint8_t *g = f + 1024;
    p64(g + 0, 0x122); p64(g + 8, 0x4); p64(g + 16, 0); p32(g + 24, 0x122);
    p64(g + 32, 0x200024); p64(g + 40, 0x8); p64(g + 48, 0); p32(g + 56, 0x122);
    p64(g + 64, 0x200044); p64(g + 72, 0xC); p64(g + 80, 0); p32(g + 88, 0x122);
    g[488] = 3; g[489] = 15; g[490] = 32; g[491] = 0; g[496] = 0x81; g[497] = 0x81;
    /* BBT leaf at 1536 */
    g = f + 1536;
    p64(g + 0, 0x4); p64(g + 8, 2048); p16(g + 16, (uint32_t)fl);
    p64(g + 24, 0x8); p64(g + 32, 3072); p16(g + 40, (uint32_t)ml);
    p64(g + 48, 0xC); p64(g + 56, 4096); p16(g + 64, (uint32_t)cl);
    g[488] = 3; g[489] = 20; g[490] = 24; g[491] = 0; g[496] = 0x80; g[497] = 0x80;
    *len = n;
    return f;
}

static void pst(void) {
    size_t n;
    uint8_t *f = make_pst(&n);
    Col c = { 0 };
    MiResult r;
    int rc = mi_pst(f, n, 0, col_emit, &c, &r);
    CHECK(!rc && c.n == 1 && r.skipped == 1 && r.done, "pst one message, one contact skipped (rc %d n %d skipped %llu err %s)", rc, c.n,
          (unsigned long long)r.skipped, r.error);
    CHECK(!strcmp(c.folder, "Bandeja"), "pst folder name '%s'", c.folder);
    CHECK(c.last && strstr(c.last, "From: Ana <ana@example.org>") && strstr(c.last, "Subject: =?UTF-8?B?") && strstr(c.last, "Date: ") &&
          strstr(c.last, "Content-Type: text/plain; charset=utf-8") && strstr(c.last, "Q3VlcnBvIGRlbCBtZW5zYWpl"), "pst message text");
    /* resume past the end */
    Col c2 = { 0 };
    CHECK(!mi_pst(f, n, 5, col_emit, &c2, &r) && !c2.n && r.done, "pst cursor past the end");
    /* not encrypted with a known method */
    f[513] = 2;
    CHECK(mi_pst(f, n, 0, col_emit, &c2, &r) && !strcmp(r.error, "pst-encryption"), "pst cyclic refused");
    f[513] = 1;
    p16(f + 10, 14);
    CHECK(mi_pst(f, n, 0, col_emit, &c2, &r) && !strcmp(r.error, "pst-version"), "ansi pst refused");
    p16(f + 10, 23);
    /* fuzz: flips anywhere must never crash */
    uint32_t s = 12345;
    uint8_t *g = malloc(n);
    for (int it = 0; it < 20000; it++) {
        memcpy(g, f, n);
        int flips = 1 + it % 8;
        for (int k = 0; k < flips; k++) { s = s * 1103515245 + 12345; size_t at = (s >> 8) % n; s = s * 1103515245 + 12345; g[at] = (uint8_t)(s >> 16); }
        mi_pst(g, n, it % 3, null_emit, NULL, &r);
    }
    /* truncated files */
    for (size_t l = 0; l < n; l += 97) mi_pst(f, l, 0, null_emit, NULL, &r);
    checks++;
    free(g);
    free(f);
    free(c.last);
}

static void fuzz_mbox(void) {
    uint32_t s = 777;
    size_t n = sizeof MBOX - 1;
    uint8_t *g = malloc(n);
    MiResult r;
    for (int it = 0; it < 20000; it++) {
        memcpy(g, MBOX, n);
        for (int k = 0; k < 6; k++) { s = s * 1103515245 + 12345; g[(s >> 8) % n] = (uint8_t)(s >> 16); }
        size_t l = (s >> 4) % (n + 1);
        mi_mbox(g, l, 0, null_emit, NULL, &r);
        mi_eml(g, l, 0, null_emit, NULL, &r);
        size_t pos = 0, ml;
        const uint8_t *m;
        char fo[300];
        while (mi_frame_next(g, l, &pos, &m, &ml, fo, sizeof fo) == 0) { }
        char line[200];
        memcpy(line, g, l < 150 ? l : 150);
        int fmt;
        uint64_t a, b;
        mi_request_parse(line, l < 150 ? l : 150, &fmt, &a, &b);
        mi_answer_parse(line, l < 150 ? l : 150, &r);
    }
    checks++;
    free(g);
}

static int tmpfile_with(const void *d, size_t n) {
    char path[] = "/tmp/lordos-mailimport-test-XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) return -1;
    if (write(fd, d, n) != (ssize_t)n) { close(fd); unlink(path); return -1; }
    /* lord-mailimport takes only a read-only descriptor, as the person's file dialog gives */
    int ro = open(path, O_RDONLY | O_CLOEXEC);
    close(fd);
    unlink(path);
    return ro;
}

static const char *helper_bin;
static const char *path_or(const char *p) { (void)p; return helper_bin; }

static void helper(const char *path) {
    helper_bin = path;
    if (!path || access(path, X_OK)) { printf("skipped: needs lord-mailimport\n"); return; }
    int fd = tmpfile_with(MBOX, sizeof MBOX - 1);
    MiResult a;
    int frames = -1;
    int rc = mailimp_run(path, MI_MBOX, 0, 1000, fd, &a, &frames);
    CHECK(!rc && a.count == 3 && a.done && frames >= 0, "helper mbox (rc %d count %llu err %s)", rc, (unsigned long long)a.count, a.error);
    if (frames >= 0) {
        struct stat st;
        fstat(frames, &st);
        CHECK(fcntl(frames, F_GET_SEALS) & F_SEAL_WRITE, "frames sealed");
        uint8_t *b = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, frames, 0);
        size_t pos = 0, ml;
        const uint8_t *m;
        char fo[300];
        int k = 0;
        while (b != MAP_FAILED && mi_frame_next(b, (size_t)st.st_size, &pos, &m, &ml, fo, sizeof fo) == 0) k++;
        CHECK(k == 3 && pos == (size_t)st.st_size, "helper frames %d", k);
        if (b != MAP_FAILED) munmap(b, (size_t)st.st_size);
        close(frames);
    }
    /* a small chunk: one message per run, resumed from the cursor */
    uint64_t cur = 0;
    int runs = 0, total = 0;
    for (; runs < 10; runs++) {
        rc = mailimp_run(path, MI_MBOX, cur, 1, fd, &a, &frames);
        if (rc) break;
        total += (int)a.count;
        if (frames >= 0) close(frames);
        if (a.done) break;
        cur = a.next;
    }
    CHECK(total == 3 && runs == 2, "helper chunks (total %d runs %d)", total, runs);
    close(fd);
    size_t n;
    uint8_t *p = make_pst(&n);
    fd = tmpfile_with(p, n);
    rc = mailimp_run(path, MI_PST, 0, 1 << 20, fd, &a, &frames);
    CHECK(!rc && a.count == 1 && a.skipped == 1, "helper pst (rc %d err %s)", rc, a.error);
    if (frames >= 0) close(frames);
    close(fd);
    {
        /* an O_PATH or write-only descriptor is never read (no reopening through /proc) */
        char path[] = "/tmp/lordos-mailimport-path-XXXXXX";
        int w = mkstemp(path);
        if (w >= 0 && write(w, MBOX, sizeof MBOX - 1) == (ssize_t)(sizeof MBOX - 1)) {
            int op = open(path, O_PATH | O_CLOEXEC), wo = open(path, O_WRONLY | O_CLOEXEC);
            CHECK(op >= 0 && mailimp_run(path_or(path), MI_MBOX, 0, 1000, op, &a, &frames) && !strcmp(a.error, "request") && frames < 0, "O_PATH fd refused");
            CHECK(wo >= 0 && mailimp_run(path_or(path), MI_MBOX, 0, 1000, wo, &a, &frames) && !strcmp(a.error, "request"), "write-only fd refused");
            int rw = open(path, O_RDWR | O_CLOEXEC);
            CHECK(rw >= 0 && mailimp_run(path_or(path), MI_MBOX, 0, 1000, rw, &a, &frames) && !strcmp(a.error, "request"), "read-write fd refused");
            if (rw >= 0) close(rw);
            if (op >= 0) close(op);
            if (wo >= 0) close(wo);
        }
        if (w >= 0) { close(w); unlink(path); }
    }
    fd = tmpfile_with("garbage", 7);
    rc = mailimp_run(path, MI_PST, 0, 1000, fd, &a, &frames);
    CHECK(rc && !strcmp(a.error, "format") && frames < 0, "helper refuses garbage");
    close(fd);
    free(p);
}

int main(int argc, char **argv) {
    lines();
    frames();
    mbox();
    eml();
    pst();
    fuzz_mbox();
    helper(argc > 1 ? argv[1] : NULL);
    printf("mailimport-test: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
