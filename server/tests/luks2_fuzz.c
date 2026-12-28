/* luks2_fuzz.c — hostile LUKS2 headers against src/vault/luks2.c. The first byte of the input says what
 * the rest is:
 *   'j'  the JSON of both copies, with good checksums
 *   'k'  two JSON texts separated by a byte 1: one per copy, the second one newer
 *   'b'  the start of the disk as it is (binary part and all)
 *   'c'  the same with the checksums made good, so that what comes after them is reached
 *   'p'  edits of the good header's JSON: position (2 bytes), bytes to remove, bytes to insert, those bytes. Its
 *        keys are made anew in each process, so only this way can a stored input reach what needs them
 *   'q'  the same edits, only in the second copy, which is newer
 * The slot areas are those of a real header with three slots, so an input that keeps their description
 * opens, and then it is also changed (add, remove) and read again. Anything inconsistent aborts.
 *
 * The build lowers the costs (mk/vault-luks2.mk): 8 stripes, 64 KiB of Argon2 and few iterations; the
 * code is the same. With libFuzzer (-DLIBFUZZER, build/luks2-fuzz-cov) it is guided by coverage. Alone:
 *   luks2-fuzz [-s SECONDS | -n CASES] [-S SEED] [FILE...]      mutates the corpus; FILE: runs those */
#include "vault/luks2.h"
#include "vault/smem.h"
#include "pkg/crypto.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define HS     16384u
#define AREA   4096u                           /* 8 stripes of 64 bytes, rounded up */
#define KSIZE  (8 * AREA)
#define DATA   (2 * HS + KSIZE)
#define DISK   (DATA + 8192u)
#define MAXIN  (3 * HS)

static uint8_t base[L2_DATA_OFF + 8192], disk[DISK], vk[L2_VK_LEN];
static uint64_t claimed = DISK;
static char *seed_json;
static const uint8_t S1[32] = { 1 }, S2[32] = { 2 }, S3[32] = { 3 };
static const char REC[] = "ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH";

static int r_base(void *c, uint64_t o, void *b, size_t n) { (void)c; if (o > sizeof base || n > sizeof base - o) return -1; memcpy(b, base + o, n); return 0; }
static int w_base(void *c, uint64_t o, const void *b, size_t n) { (void)c; if (o > sizeof base || n > sizeof base - o) return -1; memcpy(base + o, b, n); return 0; }
static int r_disk(void *c, uint64_t o, void *b, size_t n) {
    (void)c;
    if (o > claimed || n > claimed - o) abort();               /* the library checks it before asking */
    if (o > DISK || n > DISK - o) return -1;
    memcpy(b, disk + o, n);
    return 0;
}
static int w_disk(void *c, uint64_t o, const void *b, size_t n) {
    (void)c;
    if (o > claimed || n > claimed - o || o + n > DATA) abort();   /* never into the data */
    memcpy(disk + o, b, n);
    return 0;
}
static int s_disk(void *c) { (void)c; return 0; }

#define MUST(c) do { if (!(c)) { fprintf(stderr, "luks2-fuzz: broken: %s (line %d)\n", #c, __LINE__); abort(); } } while (0)

static void sums(uint8_t *d) {
    for (int i = 0; i < 2; i++) { uint8_t *b = d + i * HS, s[32]; memset(b + 448, 0, 64); sha256(b, HS, s); memcpy(b + 448, s, 32); }
}
static void put(uint8_t *b, const uint8_t *js, size_t n) { memset(b + 4096, 0, HS - 4096); memcpy(b + 4096, js, n < HS - 4096 ? n : HS - 4096); }

static char *sub(char *s, const char *a, const char *b) {
    char *p = strstr(s, a), *o = malloc(strlen(s) + strlen(b) + 1);
    MUST(p && o);
    sprintf(o, "%.*s%s%s", (int)(p - s), s, b, p + strlen(a));
    free(s);
    return o;
}

static void setup(void) {
    L2Io io = { .read = r_base, .write = w_base, .sync = s_disk, .size = sizeof base };
    L2 *l;
    L2Fido f = { .cred = { 9, 8, 7 }, .cred_len = 20, .salt = { 4 }, .salt_len = 32, .rp = L2_FIDO_RP, .up = 1 };
    L2Key pw = { L2K_PASSWORD, "pw", 2, NULL }, rec = { L2K_RECOVERY, REC, sizeof REC - 1, NULL }, fk = { L2K_FIDO2, S1, 32, &f };
    L2Kdf kdf = { 32, 2, 1 };
    MUST(!luks2_create(&io, 512, &pw, &kdf, vk, &l) && !luks2_add(l, vk, &rec, NULL, NULL) && !luks2_add(l, vk, &fk, NULL, NULL));
    luks2_free(l);
    /* the same header in a small disk */
    char n[2][32];
    snprintf(n[0], 32, "\"%u\"", KSIZE); snprintf(n[1], 32, "\"%u\"", DATA);
    seed_json = strdup((char *)base + 4096);
    seed_json = sub(sub(seed_json, "\"16744448\"", n[0]), "\"16777216\"", n[1]);
    for (int i = 0; i < 2; i++) put(base + i * HS, (uint8_t *)seed_json, strlen(seed_json));
    sums(base);
}

static size_t edit(const uint8_t *in, size_t len, uint8_t *out, size_t cap) {
    size_t n = strlen(seed_json);
    memcpy(out, seed_json, n);
    while (len >= 4) {
        size_t at = (size_t)in[0] << 8 | in[1], del = in[2], ins = in[3];
        in += 4; len -= 4;
        if (ins > len) ins = len;
        at %= n + 1;
        if (del > n - at) del = n - at;
        if (n - del + ins > cap) break;
        memmove(out + at + ins, out + at + del, n - at - del);
        memcpy(out + at, in, ins);
        n = n - del + ins;
        in += ins; len -= ins;
    }
    return n;
}

static L2 *load(int *err) {
    L2Io io = { .read = r_disk, .write = w_disk, .sync = s_disk, .size = claimed };
    L2 *l;
    const char *why = NULL;
    int r = luks2_load(&io, 0, &l, &why);
    MUST(r == LUKS2_OK ? l != NULL : l == NULL && r >= LUKS2_EUNSUP);
    MUST(r != LUKS2_EUNSUP || why);
    if (err) *err = r;
    return l;
}

static int opens(const L2 *l, const L2Key *k, int slot) {
    uint8_t got[L2_VK_LEN];
    L2Opened o;
    int r = luks2_open(l, k, slot, got, &o);
    if (r == LUKS2_OK) MUST(o.slot >= 0 && !memcmp(got, vk, sizeof vk));
    else for (size_t i = 0; i < sizeof got; i++) MUST(!got[i]);
    return r == LUKS2_OK;
}

static int one(const uint8_t *in, size_t len) {
    if (!seed_json) setup();
    if (len < 2 || len > MAXIN) return 0;
    int mode = *in++;
    len--;
    memcpy(disk, base, DISK);
    claimed = DISK;
    if (mode == 'j') { put(disk, in, len); put(disk + HS, in, len); sums(disk); }
    else if (mode == 'k') {
        const uint8_t *z = memchr(in, 1, len);
        size_t a = z ? (size_t)(z - in) : len;
        put(disk, in, a);
        if (z) put(disk + HS, z + 1, len - a - 1);
        disk[HS + 23]++;
        sums(disk);
    } else if (mode == 'b' || mode == 'c') {
        memcpy(disk, in, len < 2 * HS ? len : 2 * HS);
        if (mode == 'c') sums(disk);
        if (len & 1) claimed = 1ull << 40;                       /* a huge file */
    } else if (mode == 'p' || mode == 'q') {
        static uint8_t t[HS];
        size_t n = edit(in, len, t, HS - 4096);
        if (mode == 'p') put(disk, t, n);
        put(disk + HS, t, n);
        disk[HS + 23] += mode == 'q';
        sums(disk);
    } else return 0;

    L2 *l = load(NULL);
    if (!l) return 0;
    L2Info inf;
    L2SlotInfo si[L2_MAX_SLOTS], sj[L2_MAX_SLOTS];
    L2Fido f;
    luks2_info(l, &inf);
    MUST(inf.data_off >= DATA - KSIZE && inf.data_off < claimed && inf.data_len && inf.data_len <= claimed - inf.data_off && inf.data_len % inf.sector_size == 0);
    int n = luks2_slots(l, si), usable = 0;
    MUST(n == inf.nslots && n <= L2_MAX_SLOTS);
    for (int i = 0; i < n; i++) { luks2_slot_fido(l, si[i].slot, &f); usable += si[i].usable; MUST(si[i].usable || si[i].why); }
    L2Key pw = { L2K_PASSWORD, "pw", 2, NULL }, rec = { L2K_RECOVERY, REC, sizeof REC - 1, NULL }, fk = { L2K_FIDO2, S1, 32, NULL }, no = { L2K_FIDO2, S2, 32, NULL };
    int before[3] = { opens(l, &pw, -1), opens(l, &rec, -1), opens(l, &fk, -1) };
    MUST(!opens(l, &no, -1));
    for (int i = 0; i < 2 && i < n; i++) opens(l, &pw, si[i].slot);
    if (luks2_check_vk(l, vk) || inf.data_off < DATA) { luks2_free(l); return 0; }     /* (w_disk refuses the data area) */

    /* a new slot opens, and what opened before still does */
    L2Fido nf = { .cred = { 1 }, .cred_len = 1, .salt_len = 32, .rp = "x", .pin = 1 };
    L2Key add = { L2K_FIDO2, S3, 32, &nf };
    int s = -1, r = luks2_add(l, vk, &add, NULL, &s);
    MUST(r == LUKS2_OK || r == LUKS2_EFULL || r == LUKS2_EINVAL);
    if (r) { luks2_free(l); return 0; }
    luks2_free(l);
    MUST((l = load(NULL)));
    luks2_info(l, &inf);
    MUST(!inf.one_copy && luks2_slots(l, sj) == n + 1 && opens(l, &add, s) && opens(l, &add, -1));
    MUST(opens(l, &pw, -1) >= before[0] && opens(l, &rec, -1) >= before[1] && opens(l, &fk, -1) >= before[2]);
    r = luks2_remove(l, s);
    MUST(r == LUKS2_OK || r == LUKS2_ELAST);
    if (!r) {
        MUST(luks2_slots(l, sj) == n);
        for (int i = 0; i < n; i++) MUST(sj[i].slot == si[i].slot && sj[i].usable == si[i].usable);
        MUST(opens(l, &pw, -1) >= before[0] && opens(l, &rec, -1) >= before[1] && opens(l, &fk, -1) >= before[2]);
        while (n && (r = luks2_remove(l, sj[0].slot)) == LUKS2_OK) MUST(luks2_slots(l, sj) == --n && n);
        MUST(r == LUKS2_ELAST);
    }
    luks2_free(l);
    MUST((l = load(NULL)));
    luks2_free(l);
    (void)usable;
    return 0;
}

int LLVMFuzzerTestOneInput(const uint8_t *in, size_t len);
int LLVMFuzzerTestOneInput(const uint8_t *in, size_t len) { return one(in, len); }

#ifndef LIBFUZZER
typedef struct { uint8_t *b; size_t n; } In;
static In corpus[512];
static int ncorpus;
static uint64_t seed = 88172645463325252ull;
static uint32_t rnd(uint32_t n) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return n ? (uint32_t)(seed >> 11) % n : 0; }

static void add_in(const void *b, size_t n) { if (ncorpus < 512 && n && n <= MAXIN) { corpus[ncorpus].b = malloc(n); memcpy(corpus[ncorpus].b, b, n); corpus[ncorpus++].n = n; } }
static int read_in(const char *path) {
    static uint8_t b[MAXIN + 1];
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    add_in(b, n);
    return 0;
}

static const char *const WORDS[] = { "{", "}", "[", "]", ",", ":", "\"", "0", "1", "-1", "\"0\"", "\"1\"", "\"31\"", "\"32\"", "4294967296", "\"18446744073709551615\"", "\"dynamic\"", "null",
    "true", "[]", "{}", "\"keyslots\"", "\"tokens\"", "\"segments\"", "\"digests\"", "\"config\"", "\"priority\":0,", "\"luks2\"", "\"reencrypt\"", "\"sha512\"", "\"argon2id\"", "\"pbkdf2\"", "\"16384\"", "\"32768\"",
    "\"4096\"", "\\u0000", "\\", "\"systemd-fido2\"", "\"requirements\":{\"mandatory\":[]},", "\x01", "[[[[[[[[[[[[[[[[[" };

static size_t splice(uint8_t *b, size_t n, size_t at, size_t del, const void *w, size_t l) {
    if (n - del + l > MAXIN) return n;
    memmove(b + at + l, b + at + del, n - at - del);
    memcpy(b + at, w, l);
    return n - del + l;
}
/* a run of digits (or of base64 letters) from somewhere on; its length, 0 if there is none */
static size_t run_of(const uint8_t *b, size_t n, size_t *at, int letters) {
#define IN_RUN(c) (((c) >= '0' && (c) <= '9') || (letters && (((c) | 32) >= 'a' && ((c) | 32) <= 'z')) || (letters && ((c) == '+' || (c) == '/')))
    size_t i = *at, e;
    while (i < n && !IN_RUN(b[i])) i++;
    while (i > 1 && i < n && IN_RUN(b[i - 1])) i--;
    for (e = i; e < n && IN_RUN(b[e]); e++) ;
    *at = i;
    return e - i;
}

/* One value for another that still reads well: this is what reaches the checks behind the syntax. */
static size_t mutate_value(uint8_t *b, size_t n) {
    char w[1500];
    size_t at = 1 + rnd((uint32_t)n - 1), from = 1 + rnd((uint32_t)n - 1), l;
    if (rnd(4) == 0) {                                           /* longer or shorter base64 */
        if ((l = run_of(b, n, &at, 1)) < 12) return n;
        size_t m = 4 * (1 + rnd(rnd(3) ? 12 : 370));
        if (rnd(3) == 0) return splice(b, n, at, 4 * (1 + rnd((uint32_t)l / 4)), "", 0);
        memset(w, 'A' + (int)rnd(26), m);
        return splice(b, n, at, 0, w, m);
    }
    if (!(l = run_of(b, n, &at, 0))) return n;
    static const uint64_t edge[] = { 0, 1, 2, 511, 512, 4096, 65535, 65536, 1u << 24, (1u << 27) + 4096, UINT32_MAX, 1ull << 32, UINT64_MAX - 4095, UINT64_MAX };
    switch (rnd(4)) {
    case 0: { size_t k = run_of(b, n, &from, 0); if (!k || k > sizeof w) return n; memcpy(w, b + from, k); return splice(b, n, at, l, w, k); }     /* the same number as elsewhere */
    case 1: snprintf(w, sizeof w, "%u", 4096 * rnd(20)); break;
    case 2: snprintf(w, sizeof w, "%llu", (unsigned long long)edge[rnd(sizeof edge / sizeof *edge)]); break;
    default: snprintf(w, sizeof w, "%u", rnd(40)); break;
    }
    return splice(b, n, at, l, w, strlen(w));
}

static size_t mutate(uint8_t *b, size_t n) {
    if (n > 100 && rnd(2)) {
        for (uint32_t k = 1 + rnd(3); k && n > 1; k--) n = mutate_value(b, n);
        if (rnd(3)) return n < 2 ? 2 : n;
    }
    for (uint32_t k = 1 + rnd(4); k; k--) {
        uint32_t at = n > 1 ? 1 + rnd((uint32_t)n - 1) : 1, m = 1 + rnd(rnd(4) ? 8 : 300);
        switch (rnd(8)) {
        case 0: b[at] ^= (uint8_t)(1 << rnd(8)); break;
        case 1: b[at] = (uint8_t)rnd(256); break;
        case 2: if (m > n - at) m = (uint32_t)n - at; memmove(b + at, b + at + m, n - at - m); n -= m; break;
        case 3: { uint32_t from = 1 + rnd((uint32_t)n - 1); if (m > n - from) m = (uint32_t)n - from; if (n + m > MAXIN) break;
                  uint8_t t[300]; memcpy(t, b + from, m); memmove(b + at + m, b + at, n - at); memcpy(b + at, t, m); n += m; break; }
        case 4: { const char *w = WORDS[rnd(sizeof WORDS / sizeof *WORDS)]; size_t l = strlen(w); if (n + l > MAXIN) break;
                  memmove(b + at + l, b + at, n - at); memcpy(b + at, w, l); n += l; break; }
        case 5: { const char *w = WORDS[rnd(sizeof WORDS / sizeof *WORDS)]; size_t l = strlen(w); if (at + l > n) break; memcpy(b + at, w, l); break; }
        case 6: { uint32_t i = at; while (i < n && (b[i] < '0' || b[i] > '9')) i++; if (i < n) b[i] = (uint8_t)('0' + rnd(10)); break; }
        case 7: { const In *o = &corpus[rnd((uint32_t)ncorpus)]; uint32_t c = 1 + rnd((uint32_t)o->n); if (at + (o->n - c) > MAXIN || o->b[0] != b[0]) break; memcpy(b + at, o->b + c, o->n - c); n = at + o->n - c; break; }
        }
        if (n < 2) return 2;
    }
    return n;
}

int main(int argc, char **argv) {
    long secs = 0, cases = 5000, ran = 0;
    int files = 0;
    setup();
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc) { secs = atol(argv[++i]); cases = 0; }
        else if (!strcmp(argv[i], "-n") && i + 1 < argc) cases = atol(argv[++i]);
        else if (!strcmp(argv[i], "-S") && i + 1 < argc) seed ^= strtoull(argv[++i], NULL, 0) * 0x9e3779b97f4a7c15ull;
        else if (!read_in(argv[i])) files++;
        else { fprintf(stderr, "luks2-fuzz: can't read %s\n", argv[i]); return 2; }
    }
    for (int i = 0; i < ncorpus; i++) one(corpus[i].b, corpus[i].n);
    if (files) { printf("luks2-fuzz: %d files\n", files); return 0; }
    static uint8_t b[MAXIN + 1];
    const char *dir = "tests/luks2_corpus";
    DIR *d = opendir(dir);
    for (struct dirent *e; d && (e = readdir(d));) { char p[600]; if (e->d_name[0] == '.') continue; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); read_in(p); }
    if (d) closedir(d);
    int stored = ncorpus;
    for (int i = 0; i < ncorpus; i++) one(corpus[i].b, corpus[i].n);
    size_t n = strlen(seed_json);
    b[0] = 'j'; memcpy(b + 1, seed_json, n); add_in(b, n + 1);
    b[0] = 'k'; b[n + 1] = 1; memcpy(b + n + 2, seed_json, n); add_in(b, 2 * n + 2);
    b[0] = 'b'; memcpy(b + 1, base, 2 * HS); add_in(b, 2 * HS + 1);
    b[0] = 'c'; add_in(b, 2 * HS + 1);
    memcpy(b, "p\0\0\0\0", 5); add_in(b, 5);
    memcpy(b, "q\0\0\0\0", 5); add_in(b, 5);
    for (int i = stored; i < ncorpus; i++) one(corpus[i].b, corpus[i].n);
    for (time_t end = time(NULL) + secs; cases ? ran < cases : time(NULL) < end; ran++) {
        const In *c = &corpus[rnd(4) ? (uint32_t)stored + rnd(3) : rnd((uint32_t)ncorpus)];
        memcpy(b, c->b, c->n);
        one(b, mutate(b, c->n));
    }
    printf("luks2-fuzz: %ld mutated headers and %d stored ones, no fault\n", ran, stored);
    return 0;
}
#endif
