/* twofish_test.c — Twofish (src/vault/twofish.c) against its authors' own answers for keys of 256 bits, from the files they published
 * with it in 1998 (twofish-kat.zip: ECB_VK, ECB_VT, ECB_TBL, CBC_E_M, CBC_D_M), with the processor's vectors and without; and one
 * way against the other over random lengths, apart and in the same buffer. "all": the 400 turns of the two long tests, not 8.
 * "speed": how fast. For ARM, by hand: aarch64-linux-gnu-gcc -static, and qemu-aarch64. */
#include "vault/twofish.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "pkg/crypto.h"

static int total, fails;
static void ok(int good, const char *what) { total++; if (!good) { fails++; printf("FAIL %s, %s\n", what, twofish_vectors() ? "vectors" : "plain"); } }
static int is(const uint8_t *b, const char *h) { for (; *h; h += 2, b++) { unsigned v; sscanf(h, "%2x", &v); if (*b != v) return 0; } return 1; }

static const uint8_t none[32];
static void ecb(const uint8_t key[32], const uint8_t p[16], uint8_t c[16]) {
    uint8_t back[16];
    twofish256_cbc(1, key, none, p, c, 16);
    twofish256_cbc(0, key, none, c, back, 16);
    if (memcmp(back, p, 16)) ok(0, "back again");
}

/* one key or text for each bit; the files' answers are too many to have here: their SHA-256, one after the other */
static void bits(void) {
    static uint8_t out[256 * 16];
    uint8_t v[32], h[32];
    for (int i = 0; i < 256; i++) { memset(v, 0, 32); v[i / 8] = (uint8_t)(0x80 >> i % 8); ecb(v, none, out + 16 * i); }
    sha256(out, sizeof out, h);
    ok(is(out, "785229B51B515F30A1FCC88B969A4E47") && is(out + 255 * 16, "85F345366155D13F8F257734D2CBD6D9"), "ECB_VK, the first and the last");
    ok(is(h, "24b3aeb0f9b66ae6490ab40f827273a748d299425703f2700056922bae30a649"), "ECB_VK");
    for (int i = 0; i < 128; i++) { memset(v, 0, 32); v[i / 8] = (uint8_t)(0x80 >> i % 8); ecb(none, v, out + 16 * i); }
    sha256(out, 128 * 16, h);
    ok(is(h, "3a680e8f1d76fee64de395ee0fbf1160e35cd4adbd380c56cfcb5f76d820e76c"), "ECB_VT");
}

/* each text is the encrypted one before, and each key takes the text before */
static void table(void) {
    uint8_t key[32] = { 0 }, p[16] = { 0 }, c[16];
    for (int i = 1; ; i++) {
        ecb(key, p, c);
        if (i == 1) ok(is(c, "57FF739D4DC92C1BD7FC01700CC8216F"), "ECB_TBL 1");
        if (i == 49) break;
        memcpy(key + 16, key, 16);
        memcpy(key, p, 16);
        memcpy(p, c, 16);
    }
    ok(is(key, "248A7F3528B168ACFDD1386E3F51E30C2E2158BC3E5FC714C1EEECA0EA696D48") && is(p, "431058F4DBC7F734DA4F02F04CC4F459") && is(c, "37FE26FF1CF66175F5DDF4C33B97A205"), "ECB_TBL 49");
}

/* 10,000 blocks a turn, each fed by the one before; then the key takes the last two */
static void carlo(int enc, int turns) {
    uint8_t key[32] = { 0 }, iv[16] = { 0 }, in[16] = { 0 }, out[16], was[16] = { 0 };
    for (int i = 0; i < turns; i++) {
        for (int j = 0; j < 10000; j++) {
            if (j) memcpy(was, out, 16);
            twofish256_cbc(enc, key, iv, in, out, 16);
            if (enc) { memcpy(in, j ? was : iv, 16); memcpy(iv, out, 16); }
            else { memcpy(iv, in, 16); memcpy(in, out, 16); }
        }
        static const struct { int enc, turn; const char *out; } want[] = {
            { 1, 0, "EA7162E65490B03B1AE4871FB35EF23B" },
            { 1, 1, "549FF6C6274F034211C31FADF3F22571" },
            { 1, 7, "5EC8725C8BD88CF8FE8430A39244E740" },
            { 1, 399, "08E526F57736D82AB41B3B1DF05AF3A3" },
            { 0, 0, "2CBA6271A1044F90C30BA8FE91E1C163" },
            { 0, 1, "05F05148EF495836AB0DA226B2E9D0C2" },
            { 0, 7, "42D5210B5477C85ABCA3CA2C52A4AE55" },
            { 0, 399, "84265D9B4541486B9CE3D53B9C3C253C" },
        };
        for (size_t w = 0; w < sizeof want / sizeof *want; w++) if (want[w].enc == enc && want[w].turn == i) ok(is(out, want[w].out), enc ? "CBC_E_M" : "CBC_D_M");
        for (int k = 0; k < 16; k++) { key[k] ^= was[k]; key[16 + k] ^= out[k]; }
    }
}

static void both(void) {
    static uint8_t in[8192], a[8192], b[8192];
    uint8_t key[32], iv[16];
    int bad = 0;
    srand(20261228);
    for (int i = 0; i < 300; i++) {
        size_t n = (size_t)(i < 40 ? i : rand() % 512) * 16;
        for (int k = 0; k < 32; k++) key[k] = (uint8_t)rand();
        for (int k = 0; k < 16; k++) iv[k] = (uint8_t)rand();
        for (size_t k = 0; k < n; k++) in[k] = (uint8_t)rand();
        twofish_plain = 0; twofish256_cbc(1, key, iv, in, a, n);
        twofish_plain = 1; memcpy(b, in, n); twofish256_cbc(1, key, iv, b, b, n);
        bad |= memcmp(a, b, n) != 0;
        static uint8_t d[8192];
        twofish_plain = 0; twofish256_cbc(0, key, iv, a, d, n); bad |= memcmp(d, in, n) != 0;
        memcpy(d, a, n); twofish256_cbc(0, key, iv, d, d, n); bad |= memcmp(d, in, n) != 0;
        twofish_plain = 1; twofish256_cbc(0, key, iv, b, b, n); bad |= memcmp(b, in, n) != 0;
    }
    ok(!bad, "one way against the other");
    ok(twofish256_cbc(1, key, iv, in, a, 15) == -1 && !twofish256_cbc(0, key, iv, in, a, 0), "lengths");
}

int main(int argc, char **argv) {
    printf("twofish-test: the processor's vectors: %s\n", twofish_vectors() ? "yes" : "no");
    for (twofish_plain = 0; twofish_plain < 2; twofish_plain++) {
        bits();
        table();
        for (int enc = 0; enc < 2; enc++) carlo(enc, argc > 1 && !strcmp(argv[1], "all") ? 400 : 8);
    }
    both();
    if (argc > 1 && !strcmp(argv[1], "speed")) {
        size_t n = 8u << 20;
        uint8_t *m = calloc(1, n);
        for (twofish_plain = 0; m && twofish_plain < 2; twofish_plain++) for (int enc = 1; enc >= 0; enc--) {
            clock_t t = clock();
            twofish256_cbc(enc, none, none, m, m, n);
            printf("  %s, %s: %.1f MB/s\n", twofish_plain ? "plain" : "vectors", enc ? "encrypt" : "decrypt", 8 / ((double)(clock() - t) / CLOCKS_PER_SEC));
        }
        free(m);
    }
    printf("twofish-test: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
