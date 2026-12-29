/* bkset_fuzz.c — hostile key sets (src/vault/bkset.c): the file, which anybody who has the disk can write, and what is inside, which somebody who makes a
 * whole set of theirs can. Read without the last check (BKS_LOOSE), so that everything behind it is reached; what is read is written, and read
 * again the same. By hand: build/bkset-fuzz SECONDS [SEED], or build/bkset-fuzz case FILE. */
#define BKS_LOOSE 1
#include "vault/bkset.c"

#include <stdlib.h>
#include <time.h>

#define MAXN (BKS_FILE_MAX + 512)
static unsigned long files, insides;
static const uint8_t SK[32] = { 5 };
static uint8_t PRIV[32] = { 6 };

#define NEED(c) do { if (!(c)) { fprintf(stderr, "bkset_fuzz: line %d: %s\n", __LINE__, #c); abort(); } } while (0)
#include <stdio.h>

static void outer(const uint8_t *p, size_t n) {
    BkSet s, t;
    char *text = malloc(n ? n : 1);             /* exactly as long as it is, so that ASan sees one byte more */
    memcpy(text, p, n);
    int r = bks_parse(&s, text, n);
    free(text);
    if (r) return;
    files++;
    NEED(s.nw >= 1 && s.nw <= BKS_WAYS && (uint64_t)s.kdf.m_kib * s.kdf.t_cost <= BKS_WORK_MAX && s.kdf.m_kib <= BKS_KIB_MAX);
    VjB b, c;
    NEED(!bks_write(&s, &b));
    if (b.n <= BKS_FILE_MAX) {
        NEED(!bks_parse(&t, b.p, b.n) && !bks_write(&t, &c) && c.n == b.n && !memcmp(c.p, b.p, b.n));
        vb_free(&c); bks_free(&t);
    }
    vb_free(&b);
    BksInside *in = bks_inside_new();
    NEED(bks_inside(&s, SK, in) == BKS_EBAD);
    sm_free(in); bks_free(&s);
}

static void inner(const uint8_t *p, size_t n) {
    BkSet s = { .n = 1, .nw = 1, .w = { { .kind = BKW_RECOVERY } } };
    uint8_t ad[sizeof L_SEALED + 52];
    if (!n) return;
    crypto_x25519_public_key(s.pub, PRIV);
    s.sealed = sm_alloc(s.nsealed = n + 40);
    sealed_ad(&s, ad);
    crypto_aead_lock(s.sealed + 40, s.sealed + 24, SK, s.sealed, ad, sizeof ad, p, n);
    BksInside *in = bks_inside_new();
    if (!bks_inside(&s, SK, in)) {
        insides++;
        NEED(in->nw >= 2 && in->nw <= BKS_WAYS && in->np >= 1 && in->np <= BKS_PAIRS && in->mode >= BKW_PASSWORD && in->mode <= BKW_BOTH && bks_ours(in, s.pub));
        for (int i = 0; i < in->nw; i++) NEED(name_ok(in->w[i].name));
    }
    sm_free(in); bks_free(&s);
}

static void one(const uint8_t *p, size_t n) { if (n) { if (p[0] == 'I') inner(p + 1, n - 1); else outer(p + 1, n - 1); } }

#define COVFUZZ_CASE "build/bkset-fuzz.case"
#include "covfuzz.h"

#define MAXSEEDS 20000
static struct { uint8_t *p; size_t n; } seeds[MAXSEEDS];
static int nseeds;
static uint64_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
static void add_seed(const uint8_t *p, size_t n) { if (nseeds < MAXSEEDS && (seeds[nseeds].p = malloc(n + 1))) { memcpy(seeds[nseeds].p, p, n); seeds[nseeds++].n = n; } }
static void add_text(char k, const char *t, size_t n) { static uint8_t b[MAXN]; b[0] = (uint8_t)k; memcpy(b + 1, t, n); add_seed(b, n + 1); }

/* the vectors' files, and what is inside of one with our key in it */
static void read_seeds(void) {
    FILE *f = fopen("tests/bkset_vectors.json", "r");
    static char text[1 << 20];
    size_t n = f ? fread(text, 1, sizeof text, f) : 0;
    if (f) fclose(f);
    Vj j;
    NEED(!vj_parse(&j, text, n));
    int sets = vj_get(&j, 0, "sets");
    for (int i = 0; i < 3; i++) { char *t = vj_gets(&j, vj_at(&j, sets, i), "file"); add_text('F', t, strlen(t)); sm_free(t); }
    vj_free(&j);
    BksInside *in = bks_inside_new();
    in->mode = BKW_BOTH; in->nw = 3; in->np = 2; in->made = 9;
    strcpy(in->w[0].name, "Llave \"azul\" \\ñ"); strcpy(in->w[1].name, "b");
    in->ns = 1; strcpy(in->s[0].name, "Computadora");
    in->p[0].kind = BKP_LBK1; in->p[1].kind = BKP_X25519; memcpy(in->p[1].key, PRIV, 32);
    VjB b;
    inside_write(in, &b);
    add_text('I', b.p, b.n);
    vb_free(&b); sm_free(in);
}

int main(int argc, char **argv) {
    static const char *const words[] = { "\"kind\":\"password\"", "\"kind\":\"both\"", "\"recovery\"", "\"key\"", "\"x25519\"", "\"lbk1\"", "2147483647", "-1", "1e9", "0.5", "null", "[]", "{}", "\\u0000", "\\ud83d", "\"\"",
        "\"argon2id\":{\"kib\":524288,\"passes\":8,\"salt\":\"AAAAAAAAAAAAAAAAAAAAAA==\"},", "true", "false", "9007199254740993", "," , "}", "]" };
    if (argc > 2 && !strcmp(argv[1], "case")) {
        FILE *f = fopen(argv[2], "rb");
        if (!f) return 2;
        curn = fread(cur, 1, sizeof cur, f);
        fclose(f);
        one(cur, curn);
        puts("no failure");
        return 0;
    }
    int secs = argc > 1 ? atoi(argv[1]) : 5;
    rs = argc > 2 ? strtoull(argv[2], NULL, 0) * 0x9e3779b97f4a7c15ull | 1 : 88172645463325252ull;
    signal(SIGABRT, on_abort);
    __sanitizer_set_death_callback(on_death);
    read_seeds();
    unsigned long runs = 0, places = 0;
    const int own = nseeds;
    for (int i = 0; i < nseeds; i++) { memcpy(cur, seeds[i].p, curn = seeds[i].n); runs_new(cur, curn); }
    NEED(files == 3 && insides == 1);
    for (time_t end = time(NULL) + secs; time(NULL) < end;) for (int q = 0; q < 16; q++, runs++) {
        int s = (int)(rnd() % (uint32_t)nseeds);
        memcpy(cur, seeds[s].p, curn = seeds[s].n);
        for (int k = 1 + (int)(rnd() % 4); k--;) {
            size_t at = 1 + rnd() % (uint32_t)(curn > 1 ? curn - 1 : 1), l = 1 + rnd() % 60;
            switch (rnd() % 6) {
            case 0: if (at < curn) cur[at] = (uint8_t)rnd(); break;
            case 1: if (at < curn) cur[at] = (uint8_t)("0123456789\"{}[],:-.eE\\"[rnd() % 22]); break;
            case 2: if (at + l < curn) { memmove(cur + at, cur + at + l, curn - at - l); curn -= l; } break;
            case 3: if (at + l < curn && curn + l < MAXN) { memmove(cur + at + l, cur + at, curn - at); curn += l; } break;       /* a piece twice */
            case 4: { const char *w = words[rnd() % (sizeof words / sizeof *words)]; l = strlen(w); if (at < curn && curn + l < MAXN) { memmove(cur + at + l, cur + at, curn - at); memcpy(cur + at, w, l); curn += l; } break; }
            case 5: { int o = (int)(rnd() % (uint32_t)nseeds); size_t from = rnd() % (uint32_t)seeds[o].n, m = seeds[o].n - from; if (at + m < MAXN) { memcpy(cur + at, seeds[o].p + from, m); curn = at + m; } break; }
            }
        }
        if (runs_new(cur, curn)) add_seed(cur, curn);
    }
    for (size_t i = 0; i < sizeof seen; i++) places += seen[i] != 0;
    printf("bkset-fuzz: %lu cases in %d s, %d kept for reaching new code (%lu places); %lu files and %lu insides read\n", runs, secs, nseeds - own, places, files, insides);
    for (int i = 0; i < nseeds; i++) free(seeds[i].p);
    return 0;
}
