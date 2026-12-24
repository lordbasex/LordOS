/* aescbc_test.c — AES-256-CBC for a vault's file (src/vault/vcrypto.c aes256_cbc): the vectors of NIST SP 800-38A (F.2.5 and
 * F.2.6) with the processor's instructions and with the tables, and one against the other over random lengths, apart and in the
 * same buffer. For ARM, by hand: aarch64-linux-gnu-gcc -static, and qemu-aarch64 (with -cpu cortex-a72,aes=off it hasn't got them). */
#include "vault/vcrypto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int total, fails;
static void ok(int good, const char *what) { total++; if (!good) { fails++; printf("FAIL %s\n", what); } }
static void hex(const char *h, uint8_t *o) { for (; *h; h += 2) { unsigned v; sscanf(h, "%2x", &v); *o++ = (uint8_t)v; } }

int main(int argc, char **argv) {
    uint8_t key[32], iv[16], p[64], c[64], o[64];
    hex("603deb1015ca71be2b73aef0857d77811f352c073b6108d72d9810a30914dff4", key);
    hex("000102030405060708090a0b0c0d0e0f", iv);
    hex("6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e5130c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710", p);
    hex("f58c4c04d6e5f1ba779eabfb5f7bfbd69cfc4e967edb808d679f777bc6702c7d39f23369a9d9bacfa530e26304231461b2eb05e2c39be9fcda6c19078c6a9d1b", c);
    aes_hw_off = 0;
    int have = aes_hw();
    printf("aescbc-test: the processor's instructions: %s\n", have ? "yes" : "no, only the tables are tried");
    for (int off = 0; off < 2; off++) {
        aes_hw_off = off;
        ok(!aes256_cbc(1, key, iv, p, o, 64) && !memcmp(o, c, 64), off ? "F.2.5, tables" : "F.2.5, instructions");
        ok(!aes256_cbc(0, key, iv, c, o, 64) && !memcmp(o, p, 64), off ? "F.2.6, tables" : "F.2.6, instructions");
        ok(aes256_cbc(1, key, iv, p, o, 15) == -1 && !aes256_cbc(0, key, iv, c, o, 0), "lengths");
    }
    static uint8_t in[8192], a[8192], b[8192];
    srand(20261223);
    int bad = 0;
    for (int i = 0; i < 400; i++) {
        size_t n = (size_t)(i < 40 ? i : rand() % 512) * 16;
        for (int k = 0; k < 32; k++) key[k] = (uint8_t)rand();
        for (int k = 0; k < 16; k++) iv[k] = (uint8_t)rand();
        for (size_t k = 0; k < n; k++) in[k] = (uint8_t)rand();
        aes_hw_off = 0; aes256_cbc(1, key, iv, in, a, n);
        aes_hw_off = 1; memcpy(b, in, n); aes256_cbc(1, key, iv, b, b, n);
        bad |= memcmp(a, b, n) != 0;
        aes_hw_off = 0; aes256_cbc(0, key, iv, a, a, n);     /* in its own place, with one; the other, apart */
        aes_hw_off = 1; { static uint8_t d[8192]; aes256_cbc(0, key, iv, b, d, n); bad |= memcmp(d, in, n) != 0; }
        bad |= memcmp(a, in, n) != 0;
    }
    ok(!bad, "one way against the other");
    if (argc > 1 && !strcmp(argv[1], "speed")) {
        size_t n = 32u << 20;
        uint8_t *m = calloc(1, n);
        for (int off = 0; m && off < 2; off++) for (int enc = 1; enc >= 0; enc--) {
            struct timespec t0, t1;
            aes_hw_off = off;
            clock_gettime(CLOCK_MONOTONIC, &t0);
            aes256_cbc(enc, key, iv, m, m, n);
            clock_gettime(CLOCK_MONOTONIC, &t1);
            printf("  %s, %s: %.0f MB/s\n", off ? "tables" : "instructions", enc ? "encrypt" : "decrypt", 32 / ((double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9));
        }
        free(m);
    }
    printf("aescbc-test: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
