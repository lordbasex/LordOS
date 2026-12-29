/* twofish.c — see twofish.h.
 *
 * The usual ways to write Twofish look secret bytes up in tables of 256 or of 1,024 bytes, and the time a look-up takes tells another
 * program on the computer something about them. Here nothing is looked up in memory: the cipher's two byte permutations are made,
 * as the specification defines them (4.3.5), from tables of 16 numbers of 4 bits, and one of those fits in a register, where
 * it is read by shifting (the plain way) or by shuffling bytes (x86-64 with SSSE3, and every 64-bit ARM; 16 bytes at a time). */
#include "twofish.h"

#include <string.h>

#include "smem.h"

int twofish_plain;

typedef struct { uint32_t k[40], s[4]; } Tf;     /* the round keys, and S as L3..L0 */

static uint32_t rol(uint32_t x, int n) { return x << n | x >> (32 - n); }
static uint32_t ror(uint32_t x, int n) { return x >> n | x << (32 - n); }
static uint32_t rd(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

/* t0..t3 of q0 and of q1 (4.3.5), 4 bits each number, the first in the lowest place: 817D... is read from the right */
static const uint64_t T[2][4] = {
    { 0x4ACE95B023F6D718u, 0xD9076A4F53218BCEu, 0x17423F8C09D6E5ABu, 0xAC5803B9E6214F7Du },
    { 0x5CA04913E67FDB82u, 0x809F5AD673C4B2E1u, 0xF3B28DE0A96157C4u, 0xA802F746ED3C159Bu },
};
/* which permutation each byte of a word goes through, from L3's to the last one (figure 2 of the specification) */
static const uint8_t WHICH[5][4] = { { 1, 0, 0, 1 }, { 1, 1, 0, 0 }, { 0, 1, 0, 1 }, { 0, 0, 1, 1 }, { 1, 0, 1, 0 } };

/* ---- the plain way: the keys, always; the blocks, where there are no vectors ---- */

static inline uint32_t nib(uint64_t t, uint32_t x) { return (uint32_t)(t >> (4 * x)) & 15; }
static inline uint32_t perm(int q, uint32_t x) {
    uint32_t a = x >> 4 & 15, b = x & 15, c;
    for (int r = 0; r < 4; r += 2) {
        c = a ^ b;
        b = (a ^ (b >> 1 | b << 3) ^ a << 3) & 15;
        a = nib(T[q][r], c);
        b = nib(T[q][r + 1], b);
    }
    return b << 4 | a;
}
/* times 2^-1 in GF(2^8) with the polynomial of the MDS matrix (x^8 + x^6 + x^5 + x^3 + 1): 5B is 1 + 2^-2, EF is 1 + 2^-1 + 2^-2 */
static uint32_t half(uint32_t x) { return x >> 1 ^ (0xB4 & (0u - (x & 1))); }

static uint32_t h(uint32_t x, const uint32_t l[4]) {                 /* l[0] is L3 */
    uint32_t y[4], a[4], b[4];
    for (int i = 0; i < 4; i++) {
        y[i] = x >> (8 * i) & 255;
        for (int k = 0; k < 4; k++) y[i] = perm(WHICH[k][i], y[i]) ^ (l[k] >> (8 * i) & 255);
        y[i] = perm(WHICH[4][i], y[i]);
        uint32_t p = half(y[i]), q = half(p);
        a[i] = y[i] ^ q;                                             /* 5B */
        b[i] = a[i] ^ p;                                             /* EF */
    }
    return (y[0] ^ b[1] ^ a[2] ^ a[3]) | (a[0] ^ b[1] ^ b[2] ^ y[3]) << 8 | (b[0] ^ a[1] ^ y[2] ^ b[3]) << 16 | (b[0] ^ y[1] ^ b[2] ^ a[3]) << 24;
}

static uint32_t rs_mul(uint32_t a, uint32_t b) {                     /* x^8 + x^6 + x^3 + x^2 + 1 */
    uint32_t r = 0;
    for (int i = 0; i < 8; i++) { r ^= a & (0u - (b >> i & 1)); a = a << 1 ^ (0x14D & (0u - (a >> 7 & 1))); }
    return r;
}
static void keys(Tf *t, const uint8_t key[32]) {
    static const uint8_t RS[4][8] = { { 0x01, 0xA4, 0x55, 0x87, 0x5A, 0x58, 0xDB, 0x9E }, { 0xA4, 0x56, 0x82, 0xF3, 0x1E, 0xC6, 0x68, 0xE5 },
                                      { 0x02, 0xA1, 0xFC, 0xC1, 0x47, 0xAE, 0x3D, 0x19 }, { 0xA4, 0x55, 0x87, 0x5A, 0x58, 0xDB, 0x9E, 0x03 } };
    uint32_t e[4], o[4];
    for (int i = 0; i < 4; i++) {
        e[3 - i] = rd(key + 8 * i);
        o[3 - i] = rd(key + 8 * i + 4);
        uint32_t s = 0;
        for (int r = 0; r < 4; r++) for (int c = 0; c < 8; c++) s ^= rs_mul(key[8 * i + c], RS[r][c]) << (8 * r);
        t->s[i] = s;                                                 /* S goes the other way round: L3 is the first 8 bytes' */
    }
    for (uint32_t i = 0; i < 20; i++) {
        uint32_t a = h(2 * i * 0x01010101u, e), b = rol(h((2 * i + 1) * 0x01010101u, o), 8);
        t->k[2 * i] = a + b;
        t->k[2 * i + 1] = rol(a + 2 * b, 9);
    }
    sm_wipe(e, sizeof e);
    sm_wipe(o, sizeof o);
}

/* what the two ways share. G(a, b): g of the two halves, in place */
#define ENC_ROUNDS(G) \
    for (int r = 0; r < 16; r++) { \
        uint32_t a = x[0], b = rol(x[1], 8); \
        G; \
        uint32_t c = ror(x[2] ^ (a + b + t->k[2 * r + 8]), 1), d = rol(x[3], 1) ^ (a + 2 * b + t->k[2 * r + 9]); \
        x[2] = x[0]; x[3] = x[1]; x[0] = c; x[1] = d; \
    }

static void enc_plain(const Tf *t, const uint8_t iv[16], const uint8_t *in, uint8_t *out, size_t len) {
    uint32_t v[4], x[4];
    for (int i = 0; i < 4; i++) v[i] = rd(iv + 4 * i);
    for (size_t p = 0; p < len; p += 16) {
        for (int i = 0; i < 4; i++) x[i] = rd(in + p + 4 * i) ^ v[i] ^ t->k[i];
        ENC_ROUNDS((a = h(a, t->s), b = h(b, t->s)))
        for (int i = 0; i < 4; i++) wr(out + p + 4 * i, v[i] = x[(i + 2) % 4] ^ t->k[4 + i]);
    }
    sm_wipe(x, sizeof x);
}
static void dec_plain(const Tf *t, const uint8_t iv[16], const uint8_t *in, uint8_t *out, size_t len) {
    uint32_t v[4], n[4], x[4];
    for (int i = 0; i < 4; i++) v[i] = rd(iv + 4 * i);
    for (size_t p = 0; p < len; p += 16) {
        for (int i = 0; i < 4; i++) { n[i] = rd(in + p + 4 * i); x[(i + 2) % 4] = n[i] ^ t->k[4 + i]; }
        for (int r = 15; r >= 0; r--) {
            uint32_t a = h(x[2], t->s), b = h(rol(x[3], 8), t->s);
            uint32_t c = rol(x[0], 1) ^ (a + b + t->k[2 * r + 8]), d = ror(x[1] ^ (a + 2 * b + t->k[2 * r + 9]), 1);
            x[0] = x[2]; x[1] = x[3]; x[2] = c; x[3] = d;
        }
        for (int i = 0; i < 4; i++) { wr(out + p + 4 * i, x[i] ^ t->k[i] ^ v[i]); v[i] = n[i]; }
    }
    sm_wipe(x, sizeof x);
}

/* ---- with vectors ---- */

#if defined(__GNUC__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ && (defined(__x86_64__) || defined(__aarch64__))
#define VECTORS 1
typedef uint8_t V __attribute__((vector_size(16)));
typedef uint32_t W __attribute__((vector_size(16)));
#ifdef __x86_64__
#include <tmmintrin.h>
#define FAST __attribute__((target("ssse3")))
FAST static inline V pick(V t, V i) { return (V)_mm_shuffle_epi8((__m128i)t, (__m128i)i); }
int twofish_vectors(void) { return !twofish_plain && __builtin_cpu_supports("ssse3"); }
#else
#include <arm_neon.h>
#define FAST
static inline V pick(V t, V i) { return (V)vqtbl1q_u8((uint8x16_t)t, (uint8x16_t)i); }
int twofish_vectors(void) { return !twofish_plain; }
#endif

/* Four words at once, sorted by byte: the four bytes 0, then the four bytes 1... Those that go through q0 and those that go through q1
 * don't share tables: both are worked out for all, and a mask says which is whose. The MDS matrix is taken by its four diagonals:
 * every coefficient is 1 and, by the masks, 2^-2 and 2^-1 */
typedef struct { V t[2][4], which[5], l[4], in, out[4], q[4], p[4]; } Fast;

FAST static void fast_keys(Fast *f, const Tf *t) {
    static const uint8_t MDS[4][4] = { { 0x01, 0xEF, 0x5B, 0x5B }, { 0x5B, 0xEF, 0xEF, 0x01 }, { 0xEF, 0x5B, 0x01, 0xEF }, { 0xEF, 0x01, 0xEF, 0x5B } };
    for (int q = 0; q < 2; q++) for (int i = 0; i < 4; i++) for (int n = 0; n < 16; n++) f->t[q][i][n] = nib(T[q][i], (uint32_t)n);
    for (int i = 0; i < 16; i++) {
        int from = i / 4, w = i % 4;
        for (int k = 0; k < 5; k++) f->which[k][i] = WHICH[k][from] ? 0xFF : 0;
        for (int k = 0; k < 4; k++) f->l[k][i] = (uint8_t)(t->s[k] >> (8 * from));
        f->in[i] = (uint8_t)(4 * w + from);
        for (int d = 0; d < 4; d++) {
            int to = (from + 4 - d) % 4;
            f->out[d][4 * w + to] = (uint8_t)i;
            f->q[d][i] = MDS[to][from] == 0x01 ? 0 : 0xFF;
            f->p[d][i] = MDS[to][from] == 0xEF ? 0xFF : 0;
        }
    }
}
FAST static inline V v_perm(const V t[4], V a, V b) {
    for (int r = 0; r < 4; r += 2) {
        V c = a ^ b;
        b = (a ^ (b >> 1) ^ (b << 3) ^ (a << 3)) & 15;
        a = pick(t[r], c);
        b = pick(t[r + 1], b);
    }
    return (b << 4) | a;
}
FAST static inline V v_half(V x) { return (x >> 1) ^ (-(x & 1) & 0xB4); }
FAST static inline void v_g(const Fast *f, uint32_t w[4]) {
    V y, z = { 0 };
    memcpy(&y, w, 16);
    y = pick(y, f->in);
    for (int k = 0; k < 5; k++) {
        V a = y >> 4, b = y & 15, zero = v_perm(f->t[0], a, b), one = v_perm(f->t[1], a, b);
        y = (zero & ~f->which[k]) | (one & f->which[k]);
        if (k < 4) y ^= f->l[k];
    }
    V p = v_half(y), q = v_half(p);
    for (int d = 0; d < 4; d++) z ^= pick(y ^ (q & f->q[d]) ^ (p & f->p[d]), f->out[d]);
    memcpy(w, &z, 16);
}

FAST static void enc_fast(const Tf *t, const uint8_t iv[16], const uint8_t *in, uint8_t *out, size_t len) {
    Fast f;
    uint32_t v[4], x[4], g[4] = { 0 };
    fast_keys(&f, t);
    for (int i = 0; i < 4; i++) v[i] = rd(iv + 4 * i);
    for (size_t p = 0; p < len; p += 16) {
        for (int i = 0; i < 4; i++) x[i] = rd(in + p + 4 * i) ^ v[i] ^ t->k[i];
        ENC_ROUNDS((g[0] = a, g[1] = b, v_g(&f, g), a = g[0], b = g[1]))
        for (int i = 0; i < 4; i++) wr(out + p + 4 * i, v[i] = x[(i + 2) % 4] ^ t->k[4 + i]);
    }
    sm_wipe(&f, sizeof f);
    sm_wipe(x, sizeof x);
    sm_wipe(g, sizeof g);
}
/* two blocks at a time: each needs only what is encrypted of the one before */
FAST static void dec_fast(const Tf *t, const uint8_t iv[16], const uint8_t *in, uint8_t *out, size_t len) {
    Fast f;
    uint32_t v[4], n[8], x[2][4] = { { 0 } }, g[4];
    fast_keys(&f, t);
    for (int i = 0; i < 4; i++) v[i] = rd(iv + 4 * i);
    for (size_t p = 0; p < len; p += 32) {
        int two = len - p > 16 ? 2 : 1;
        for (int i = 0; i < 4 * two; i++) { n[i] = rd(in + p + 4 * i); x[i / 4][(i + 2) % 4] = n[i] ^ t->k[4 + i % 4]; }
        for (int r = 15; r >= 0; r--) {
            for (int b = 0; b < 2; b++) { g[2 * b] = x[b][2]; g[2 * b + 1] = rol(x[b][3], 8); }
            v_g(&f, g);
            for (int b = 0; b < 2; b++) {
                uint32_t *y = x[b], a = g[2 * b], c = g[2 * b + 1];
                uint32_t e = rol(y[0], 1) ^ (a + c + t->k[2 * r + 8]), d = ror(y[1] ^ (a + 2 * c + t->k[2 * r + 9]), 1);
                y[0] = y[2]; y[1] = y[3]; y[2] = e; y[3] = d;
            }
        }
        for (int i = 0; i < 4 * two; i++) wr(out + p + 4 * i, x[i / 4][i % 4] ^ t->k[i % 4] ^ (i < 4 ? v[i] : n[i - 4]));
        memcpy(v, n + 4 * (two - 1), 16);
    }
    sm_wipe(&f, sizeof f);
    sm_wipe(x, sizeof x);
    sm_wipe(g, sizeof g);
}
#else
int twofish_vectors(void) { return 0; }
#endif

int twofish256_cbc(int enc, const uint8_t key[32], const uint8_t iv[16], const uint8_t *in, uint8_t *out, size_t len) {
    if (len % 16) return -1;
    Tf t;
    keys(&t, key);
#ifdef VECTORS
    if (twofish_vectors()) (enc ? enc_fast : dec_fast)(&t, iv, in, out, len);
    else
#endif
    (enc ? enc_plain : dec_plain)(&t, iv, in, out, len);
    sm_wipe(&t, sizeof t);
    return 0;
}
