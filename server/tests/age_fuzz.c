/* age_fuzz.c — hostile age files (src/backup/age.c): what anybody who has a disk with backups can write. Two mutators: on the bytes, and on a header
 * whose mac is made again, so that what is behind it is reached. By hand: build/age-fuzz SECONDS [SEED], or build/age-fuzz case FILE. */
#include "backup/age.c"

#include <stdio.h>
#include <time.h>

#define MAXN (AGE_HEAD_MAX + 2 * (AGE_CHUNK + TAG) + 1024)
static const uint8_t KEYS[2][32] = { { 7 }, { 8 } };
static unsigned long opened, refused;
typedef struct { const uint8_t *p; size_t n, at, step; } Src;
static long from(void *ud, uint8_t *p, size_t n) { Src *s = ud; size_t k = s->n - s->at < n ? s->n - s->at : n; memcpy(p, s->p + s->at, k); s->at += k; return (long)k; }
static int count(void *ud, const uint8_t *p, size_t n) { (void)p; *(size_t *)ud += n; return 0; }
#define NEED(c) do { if (!(c)) { fprintf(stderr, "age_fuzz: line %d: %s\n", __LINE__, #c); abort(); } } while (0)

static void one(const uint8_t *p, size_t n) {
    uint8_t *q = malloc(n ? n : 1);
    size_t got = 0;
    memcpy(q, p, n);
    Src s = { q, n, 0, 0 };
    int r = age_open(KEYS, 2, from, &s, count, &got);
    NEED(r == AGE_OK || r == AGE_EBAD || r == AGE_ENOKEY);
    NEED(got <= n && (r || s.at == n));
    r ? refused++ : opened++;
    free(q);
}

#define COVFUZZ_CASE "build/age-fuzz.case"
#include "covfuzz.h"

#define MAXSEEDS 4000
static struct { uint8_t *p; size_t n; } seeds[MAXSEEDS];
static int nseeds;
static uint64_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
static int fixed(void *p, size_t n) { memset(p, 3, n); return 0; }
static void add_seed(const uint8_t *p, size_t n) { if (nseeds < MAXSEEDS && (seeds[nseeds].p = malloc(n + 1))) { memcpy(seeds[nseeds].p, p, n); seeds[nseeds++].n = n; } }
typedef struct { uint8_t b[MAXN]; size_t n; } Buf;
static int into(void *ud, const uint8_t *p, size_t n) { Buf *b = ud; NEED(b->n + n <= MAXN); memcpy(b->b + b->n, p, n); b->n += n; return 0; }

/* the mac of whatever header there is, with the file key that `fixed` gives: 16 times 3 */
static void sign_again(void) {
    uint8_t fk[16], mac[32], *m = NULL;
    memset(fk, 3, 16);
    for (size_t i = 0; i + 51 <= curn && !m; i++) if (cur[i] == '\n' && !memcmp(cur + i + 1, "--- ", 4)) m = cur + i + 1;
    if (!m) return;
    head_mac(fk, cur, (size_t)(m + 3 - cur), mac);
    b64(mac, 32, (char *)m + 4);
}

int main(int argc, char **argv) {
    static const char *const words[] = { "-> X25519 ", "-> grease a b\n", "---", "\n", " ", "-> scrypt ", "AAAA", "\n\n", "-> X25519 AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\nAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n", "=" };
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
    age_random = fixed;
    static const size_t sizes[] = { 0, 5, 300, AGE_CHUNK, AGE_CHUNK + 9 };
    static uint8_t text[AGE_CHUNK * 2];
    for (int i = 0; i < 5; i++) {
        static Buf b;
        uint8_t pub[32];
        Src s = { text, sizes[i], 0, 0 };
        b.n = 0;
        age_public(KEYS[i & 1], pub);
        NEED(!age_seal(pub, from, &s, into, &b) && b.n == age_size(sizes[i]));
        add_seed(b.b, b.n);
    }
    for (int i = 0; i < nseeds; i++) { memcpy(cur, seeds[i].p, curn = seeds[i].n); runs_new(cur, curn); }
    NEED(opened == 5);
    unsigned long runs = 0, places = 0;
    for (time_t end = time(NULL) + secs; time(NULL) < end;) for (int q = 0; q < 8; q++, runs++) {
        int s = (int)(rnd() % (uint32_t)nseeds), z = 1 + (int)(rnd() % 3);
        memcpy(cur, seeds[s].p, curn = seeds[s].n);
        for (int k = 0; k < z; k++) {
            size_t span = rnd() % 8 && curn > 200 ? 200 : curn, at = rnd() % (uint32_t)(span ? span : 1), l = 1 + rnd() % 50;
            switch (rnd() % 5) {
            case 0: if (at < curn) cur[at] = (uint8_t)rnd(); break;
            case 1: if (at + l < curn) { memmove(cur + at, cur + at + l, curn - at - l); curn -= l; } break;
            case 2: { const char *w = words[rnd() % (sizeof words / sizeof *words)]; l = strlen(w); if (at < curn && curn + l < MAXN) { memmove(cur + at + l, cur + at, curn - at); memcpy(cur + at, w, l); curn += l; } break; }
            case 3: if (at + l < curn && curn + l < MAXN) { memmove(cur + at + l, cur + at, curn - at); curn += l; } break;
            case 4: curn = rnd() % (uint32_t)(curn + 1); break;
            }
        }
        if (rnd() & 1) sign_again();
        if (runs_new(cur, curn)) add_seed(cur, curn);
    }
    for (size_t i = 0; i < sizeof seen; i++) places += seen[i] != 0;
    printf("age-fuzz: %lu cases in %d s, %d kept for reaching new code (%lu places); %lu opened, %lu refused\n", runs, secs, nseeds - 5, places, opened, refused);
    for (int i = 0; i < nseeds; i++) free(seeds[i].p);
    return 0;
}
