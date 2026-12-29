/* backup_store_fuzz.c — what somebody can write in the folder of an encrypted backup (src/backup/store.c). First byte of a case, what it is: a .use; the
 * lines of a segment; a list; the index of the home; and a list that a computer of the set signed, with its segments, which is opened and read whole.
 * By hand: build/backup-store-fuzz SECONDS [SEED], or build/backup-store-fuzz case FILE. */
#include "backup/store.c"

#include <time.h>

#define MAXN (24u << 10)
#define NEED(c) do { if (!(c)) { fprintf(stderr, "backup_store_fuzz: line %d: %s\n", __LINE__, #c); abort(); } } while (0)
static unsigned long took_[5], refused[5];
static char T[300];
static int mfd, bdir, data;
static const uint8_t KEY[1][32] = { { 7 } };
static uint8_t signer[1][32], seed_[32] = { 9 };
static BkSealed K = { .job = "a~b.v2", .n = 1, .keys = KEY, .nkeys = 1, .signers = (const uint8_t (*)[32])signer, .nsigners = 1, .seed = seed_ };
#define ID "2027-01-10-120000"
static const uint8_t PIECE[16] = { 0xab, 1 };

static void put(int d, const char *name, const void *p, size_t n) {
    int fd = openat(d, name, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    NEED(fd >= 0 && write(fd, p, n) == (ssize_t)n);
    close(fd);
}
static int seen_n;
static int each(void *ud, const char *name, const struct stat *st) {
    BkView *v = ((void **)ud)[0];
    const char *in = ((void **)ud)[1];
    char *p = malloc(2 * PATH_MAX);
    NEED(name[0] && !strchr(name, '/') && strcmp(name, ".") && strcmp(name, ".."));
    snprintf(p, 2 * PATH_MAX, "%s%s%s", in, in[0] ? "/" : "", name);
    struct stat s2;
    if (++seen_n < 3000 && strlen(p) < PATH_MAX && !bst_stat(v, p, &s2)) {
        NEED(s2.st_mode == st->st_mode && s2.st_size == st->st_size);
        void *u[2] = { v, p };
        if (S_ISDIR(st->st_mode)) bst_under(v, p, each, u);
        else if (S_ISLNK(st->st_mode)) { char l[64]; NEED(bst_readlink(v, p, l, sizeof l) > 0); }
        else if (st->st_size < (64 << 20)) { int fd = openat(mfd, "out", O_RDWR | O_CREAT | O_TRUNC, 0600); if (!bst_read(v, p, fd, NULL, NULL)) { NEED(!fstat(fd, &s2) && s2.st_size == st->st_size); took_[4]++; } close(fd); }
    }
    free(p);
    return 0;
}
/* a backup whose only segment has that text, as a computer of the set would sign it */
static void whole_one(const char *p, size_t n) {
    Buf piece = { 0 }, list = { 0 }, sealed = { 0 }, use = { 0 }, pieces = { 0 };
    char first[PATH_MAX], err[128];
    Seg g = { .lines = 0, .first = first };
    Use *u = calloc(1, sizeof *u);
    Mem m = { p, n };
    Line *l = malloc(sizeof *l);
    In i = { p, p + n };
    for (size_t k = 0; k < n; k++) g.lines += p[k] == '\n';
    if (line_in(&i, l) || !g.lines || !n) { free(u); free(l); return; }
    snprintf(first, sizeof first, "%s", l->path);
    free(l);
    adds(&piece, "");
    /* the first 61 bytes of it are a file of 5 (its parts are in the seeds) */
    Mem five = { "12345", 5 };
    NEED(!age_seal(K.pub, mem_from, &five, mem_to, &piece));
    g.part.from = piece.n;
    NEED(!age_seal(K.pub, mem_from, &m, mem_to, &piece) && !piece.bad);
    memcpy(g.part.piece, PIECE, 16);
    g.part.len = piece.n - g.part.from;
    sha256(piece.p + g.part.from, g.part.len, g.part.sha);
    sha256(p, n, g.sha);
    adds(&list, "LordOS list 2\nid " ID "\n");
    addseg(&list, &g);
    m = (Mem){ list.p, list.n };
    NEED(!age_seal(K.pub, mem_from, &m, mem_to, &sealed));
    memcpy(u->set, K.set, 16);
    u->n = 1;
    strcpy(u->job, K.job);
    strcpy(u->id, ID);
    u->list_size = sealed.n;
    sha256(sealed.p, sealed.n, u->list_sha);
    adds(&pieces, "");
    sha256(pieces.p, 0, u->pieces_sha);
    uint8_t sk[64], s[32], msg[MSG];
    memcpy(s, seed_, 32);
    crypto_eddsa_key_pair(sk, u->signer, s);
    use_head(&use, u);
    to_sign(use.p, use.n, msg);
    crypto_eddsa_sign(u->sig, sk, msg, sizeof msg);
    adds(&use, "signature ");
    addhex(&use, u->sig, 64);
    adds(&use, "\n");
    put(bdir, ID ".use", use.p, use.n);
    put(bdir, ID ".list", sealed.p, sealed.n);
    char t[NAME];
    int d = piece_dir(data, PIECE, 1, t);
    put(d, t, piece.p, piece.n);
    close(d);
    BkView *v = bst_view(mfd, &K, ID, err, sizeof err);
    NEED(v);
    void *ud[2] = { v, "" };
    seen_n = 0;
    bst_under(v, "", each, ud);
    bst_view_free(v);
    free(piece.p); free(list.p); free(sealed.p); free(use.p); free(pieces.p); free(u);
}
static int nothing(void *ud, const Piece *p) { (void)ud; NEED(p->size); return 0; }
static void one(const uint8_t *b, size_t n) {
    if (!n) return;
    int kind = b[0] % 5, ok = 0;
    char *p = malloc(n);
    memcpy(p, b + 1, n - 1);
    p[--n] = 0;
    if (kind == 0) {
        Use *u = malloc(sizeof *u);
        if (!use_in(p, n, &K, u)) {
            NEED(u->head <= n);
            /* written again it is the same, letter by letter */
            Buf w = { 0 };
            use_head(&w, u);
            adds(&w, "signature ");
            addhex(&w, u->sig, 64);
            adds(&w, "\n");
            NEED(w.n == u->head && !memcmp(w.p, p, w.n));
            free(w.p);
            ok = 1 + !use_pieces(p, n, u, nothing, NULL);
        }
        free(u);
    } else if (kind == 1 || kind == 4) {
        Line *l = malloc(sizeof *l);
        Buf w = { 0 };
        BkStore *s = calloc(1, sizeof *s);
        In i = { p, p + n };
        size_t at = 0;
        while (i.p < i.e && !line_in(&i, l)) {
            line_again(s, l);
            NEED(!s->line.bad && s->line.n == (size_t)(i.p - p) - at && !memcmp(s->line.p, p + at, s->line.n));
            at = (size_t)(i.p - p);
            ok = i.p == i.e;
        }
        free(s->line.p);
        free(s);
        free(w.p);
        free(l);
        if (kind == 4) { whole_one(p, n); ok = 0; }
    } else {
        char *first = malloc(PATH_MAX);
        In i = { p, p + n };
        if (kind == 3) {
            char id[BK_ID_LEN];
            uint8_t h[32];
            Segs g = { 0 };
            uint64_t began;
            put(mfd, "index", p, n);
            ok = !index_read(mfd, "index", id, h, &began, &g);
            segs_free(&g);
        } else for (Seg g; i.p < i.e && !seg_in(&i, &g, first);) ok = i.p == i.e;
        free(first);
    }
    if (ok) took_[kind]++; else if (kind != 4) refused[kind]++;
    free(p);
}

#define COVFUZZ_CASE "build/backup-store-fuzz.case"
#include "covfuzz.h"

#define MAXSEEDS 6000
static struct { uint8_t *p; size_t n; } seeds[MAXSEEDS];
static int nseeds;
static uint64_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
static void add_seed(const uint8_t *p, size_t n) { if (nseeds < MAXSEEDS && (seeds[nseeds].p = malloc(n + 1))) { memcpy(seeds[nseeds].p, p, n); seeds[nseeds++].n = n; } }
static void seed(int kind, const char *t) { uint8_t b[MAXN]; b[0] = (uint8_t)kind; memcpy(b + 1, t, strlen(t)); add_seed(b, strlen(t) + 1); }
static int fixed(void *p, size_t n) { memset(p, 3, n); return 0; }
static void clean(void) { char c[400]; snprintf(c, sizeof c, "find '%s' -delete", T); if (system(c)) {} }

int main(int argc, char **argv) {
    snprintf(T, sizeof T, "%s/lordos-bstoref-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    NEED(mkdtemp(T) && (mfd = open(T, O_RDONLY | O_DIRECTORY)) >= 0 && (bdir = sub(mfd, "backups", 1)) >= 0 && (data = sub(mfd, "data", 1)) >= 0);
    uint8_t sk[64], s[32];
    memcpy(s, seed_, 32);
    crypto_eddsa_key_pair(sk, signer[0], s);
    age_public(KEY[0], K.pub);
    age_random = fixed;
    if (argc > 2 && !strcmp(argv[1], "case")) {
        FILE *f = fopen(argv[2], "rb");
        if (!f) return 2;
        curn = fread(cur, 1, sizeof cur, f);
        fclose(f);
        one(cur, curn);
        puts("no failure");
        clean();
        return 0;
    }
    int secs = argc > 1 ? atoi(argv[1]) : 5;
    rs = argc > 2 ? strtoull(argv[2], NULL, 0) * 0x9e3779b97f4a7c15ull | 1 : 88172645463325252ull;
    signal(SIGABRT, on_abort);
    __sanitizer_set_death_callback(on_death);
#define H32 "00112233445566778899aabbccddeeff"
#define H64 H32 H32
    seed(0, "LordOS backup 2\nset " H32 " 1\njob a~b.v2\nid " ID "\nmade 1798000000\nbefore 2027-01-09-120000 " H64 "\nfiles 3\nbytes 400\nfresh 20\nlist 300 " H64
            "\npieces 1 700 5d8c0a1d5bd6a0b1b0d9f3a5c25f4b0b3b2b5a1b9f0c1d2e3f405162738495a6\nsigner " H64 "\nsignature " H64 H64 "\n" H32 " 700 " H64 "\n");
    seed(0, "LordOS backup 2\nset " H32 " 1\njob a~b.v2\nid " ID "\nmade 0\nbefore -\nfiles 0\nbytes 0\nfresh 0\nlist 0 " H64 "\npieces 0 0 e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\nsigner " H64 "\nsignature " H64 H64 "\n");
    /* (221 bytes: 5 inside; its own hash, made below) */
    char five[65], text[4096];
    uint8_t h[32];
    Buf f = { 0 };
    Mem m = { "12345", 5 };
    NEED(!age_seal(K.pub, mem_from, &m, mem_to, &f));
    sha256(f.p, f.n, h);
    hex_encode(h, 32, five);
    char in[65], big[65];
    sha256("12345", 5, h);
    hex_encode(h, 32, in);
    Sha256 hb;
    sha256_init(&hb);
    hash_hole(&hb, 20000000);
    sha256_update(&hb, "12345", 5);
    sha256_final(&hb, h);
    hex_encode(h, 32, big);
    snprintf(text, sizeof text, "d 0755 1798000000.000000000 Docs\nf 0644 1798000000.123456789 5 1798000000 %s ab010000000000000000000000000000:0:%zu:%s Docs/a\nf 0644 -5.000000001 0 0 - - Docs/zero\nl 0777 1.000000000 Docs/zz\t../a\\134b\n"
             "f 0644 1.000000000 5 1 %s 0:20000000,ab010000000000000000000000000000:0:%zu:%s big\n", in, f.n, five, big, f.n, five);
    char *z = strstr(text, " 5 1 ");
    memmove(z + 9, z + 2, strlen(z + 2) + 1);
    memcpy(z, " 20000005", 9);
    seed(1, text);
    seed(4, text);
    seed(4, "d 0755 1.000000000 a\nd 0755 1.000000000 a/b\nf 0644 1.000000000 0 0 - - a/b/c\nd 0700 1.000000000 a b\nf 0600 1.000000000 0 0 - - a b/x\nf 0600 1.000000000 0 0 - - gone/x\n");
    seed(2, "s ab010000000000000000000000000000:0:300:" H64 " 7 " H64 " Docs/a\ns ab010000000000000000000000000000:300:300:" H64 " 9 " H64 " Docs/b\\011c\n");
    seed(3, "LordOS index 2\nid " ID "\nuse " H64 "\ns ab010000000000000000000000000000:0:300:" H64 " 7 " H64 " Docs/a\n");
    seed(3, "LordOS index 2\nid " ID "\nuse " H64 "\nbegan 1793000000\ns ab010000000000000000000000000000:0:300:" H64 " 7 " H64 " Docs/a\n");
    for (int i = 0; i < nseeds; i++) { memcpy(cur, seeds[i].p, curn = seeds[i].n); runs_new(cur, curn); }
    NEED(took_[0] == 2 && took_[1] == 1 && took_[2] == 1 && took_[3] == 2 && took_[4] >= 5);
    static const char *const words[] = { "\n", " ", ":", ",", "0", "-", "/", "\\134", "\\000", "0:16777216,", "9223372036854775807", "18446744073709551616", "d 0755 1.000000000 ", "f 0644 1.000000000 0 0 - - ", "..", "Docs/", "\t", "a/b", "s " };
    unsigned long runs = 0, places = 0;
    for (time_t end = time(NULL) + secs; time(NULL) < end;) for (int q = 0; q < 16; q++, runs++) {
        int s2 = (int)(rnd() % (uint32_t)nseeds), z2 = 1 + (int)(rnd() % 4);
        memcpy(cur, seeds[s2].p, curn = seeds[s2].n);
        for (int k = 0; k < z2; k++) {
            size_t at = 1 + rnd() % (uint32_t)(curn > 1 ? curn - 1 : 1), l = 1 + rnd() % 60;
            switch (rnd() % 6) {
            case 0: if (at < curn) cur[at] = (uint8_t)rnd(); break;
            case 1: if (at + l < curn) { memmove(cur + at, cur + at + l, curn - at - l); curn -= l; } break;
            case 2: { const char *w = words[rnd() % (sizeof words / sizeof *words)]; l = strlen(w); if (at < curn && curn + l < MAXN) { memmove(cur + at + l, cur + at, curn - at); memcpy(cur + at, w, l); curn += l; } break; }
            case 3: if (at + l < curn && curn + l < MAXN) { memmove(cur + at + l, cur + at, curn - at); curn += l; } break;
            case 4: if (at < curn && cur[at] >= '0' && cur[at] <= '9') cur[at] = (uint8_t)('0' + rnd() % 10); break;
            case 5: { size_t o = rnd() % (uint32_t)nseeds, from = seeds[o].n > 1 ? 1 + rnd() % (uint32_t)(seeds[o].n - 1) : 0; l = seeds[o].n - from; if (l > 600) l = 600; if (at < curn && curn + l < MAXN) { memmove(cur + at + l, cur + at, curn - at); memcpy(cur + at, seeds[o].p + from, l); curn += l; } break; }
            }
        }
        if (runs_new(cur, curn)) add_seed(cur, curn);
    }
    for (size_t i = 0; i < sizeof seen; i++) places += seen[i] != 0;
    printf("backup-store-fuzz: %lu cases in %d s, %d kept (%lu places); taken/refused: .use %lu/%lu, lines %lu/%lu, lists %lu/%lu, index %lu/%lu; files read %lu\n", runs, secs, nseeds, places,
           took_[0], refused[0], took_[1], refused[1], took_[2], refused[2], took_[3], refused[3], took_[4]);
    free(f.p);
    for (int i = 0; i < nseeds; i++) free(seeds[i].p);
    clean();
    return 0;
}
