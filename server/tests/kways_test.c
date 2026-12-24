/* kways_test.c — the security key's and the recovery key's ways into a .kdbx (src/vault/kways.c): adding, removing, a file
 * key that changes, every byte of the block changed or cut, several keys, and garbage. ASan/UBSan. */
#include "vault/kdbxw.h"
#include "vault/kways.h"
#include "vault/smem.h"
#include "vault/vcrypto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, total;
static void check_(int ok, const char *what, int line) { total++; if (!ok) { fails++; printf("FAIL line %d: %s\n", line, what); } }
#define ok(c, w) check_(!!(c), w, __LINE__)

/* A key is lost, and whoever has it has a copy of the file from before too: that copy gives them the ring key. What is
 * saved after taking the key off has to be closed to it. The vault's own key changes too when the person changes the
 * password; if not, the old copy still gives it, and nothing here can prevent that (it is said on screen). */
static void take_off(KWays *k, uint8_t ring[32], const uint8_t comp[32], const uint8_t yk2[32], const uint8_t rec2[32]) {
#ifdef KWAYS_ONLY_DEL
    (void)ring; (void)comp; (void)yk2; (void)rec2;
    kways_del(k, 0);
#else
    KWKeep keep[2] = { { .type = KW_FIDO2, .cred = { 2 }, .ncred = 16 }, { .type = KW_RECOVERY } };
    memcpy(keep[0].secret, yk2, 32);
    memcpy(keep[0].salt, k->w[1].salt, 32);
    memcpy(keep[1].secret, rec2, 32);
    vc_random(keep[1].salt, 32);
    ok(!kways_rotate(k, ring, comp, keep, 2), "rotated");
#endif
}
static void test_lost_key(void) {
    static uint8_t comp[32] = { 1 }, newcomp[32] = { 2 }, ring[32], was[32], r[32], c[32], lost[32] = { 5 }, yk2[32] = { 6 }, rec[32] = { 7 }, rec2[32] = { 8 }, cred[16] = { 1 }, cred2[16] = { 2 };
    KWays k, old;
    kways_new(&k, ring, comp);
    kways_add(&k, ring, KW_FIDO2, 0, NULL, cred, 16, lost);
    kways_add(&k, ring, KW_FIDO2, 0, NULL, cred2, 16, yk2);
    kways_add(&k, ring, KW_RECOVERY, 0, NULL, NULL, 0, rec);
    old = k;                                                 /* the copy they have */
    ok(!kways_open(&old, 0, lost, was), "the lost key opens the old copy: nothing can prevent it");
    take_off(&k, ring, comp, yk2, rec2);
    ok(kways_file_key(&k, was, c), "but not what is saved after taking it off");
    for (int i = 0; i < k.n; i++) ok(kways_open(&k, i, lost, r), "nor does the key itself");
    take_off(&k, ring, newcomp, yk2, rec2);                  /* and the password is changed: the old copy's file key is no use either */
    ok(kways_file_key(&k, was, c), "nor after the password is changed");
    int opens = 0;
    for (int i = 0; i < k.n; i++) opens += !kways_open(&k, i, yk2, r) && !kways_file_key(&k, r, c) && !memcmp(c, newcomp, 32);
    ok(opens == 1, "the other key, touched, goes on opening it");
    opens = 0;
    for (int i = 0; i < k.n; i++) opens += !kways_open(&k, i, rec, r) || !kways_open(&k, i, rec2, r);
    int olds = 0;
    for (int i = 0; i < k.n; i++) olds += !kways_open(&k, i, rec, r);
    ok(opens == 1 && !olds, "and the new recovery key, not the one before");
}

int main(void) {
    test_lost_key();
    static uint8_t comp[32] = { 1, 2, 3 }, other[32] = { 9 }, ring[32], r2[32], c2[32], b[KWAYS_BYTES];
    static uint8_t yk[32] = { 5 }, yk2[32] = { 6 }, rec[32] = { 7 }, cred[64] = { 8 };
    static KWays k, p;
    ok(!kways_new(&k, ring, comp) && k.n == 0, "new");
    ok(kways_add(&k, ring, KW_FIDO2, 1, NULL, cred, sizeof cred, yk) == 0 && kways_add(&k, ring, KW_RECOVERY, 0, NULL, NULL, 0, rec) == 1 && kways_add(&k, ring, KW_FIDO2, 0, NULL, cred, 16, yk2) == 2, "three ways");
    ok(kways_add(&k, ring, KW_FIDO2, 0, NULL, NULL, 0, yk) == -1 && kways_add(&k, ring, KW_RECOVERY, 0, NULL, cred, 4, rec) == -1 && kways_add(&k, ring, 9, 0, NULL, NULL, 0, rec) == -1, "only what makes sense");
    size_t n = kways_write(&k, b);
    ok(!kways_parse(&p, b, n) && !memcmp(&p, &k, sizeof k), "written and read");
    ok(!memmem(b, n, ring, 32) && !memmem(b, n, comp, 32) && !memmem(b, n, yk, 32) && !memmem(b, n, rec, 32), "no key in the clear");
    ok(!kways_open(&p, 0, yk, r2) && !memcmp(r2, ring, 32) && !kways_file_key(&p, r2, c2) && !memcmp(c2, comp, 32), "the security key opens it");
    ok(!kways_open(&p, 1, rec, r2) && !memcmp(r2, ring, 32), "and the recovery key");
    ok(kways_open(&p, 0, yk2, r2) && kways_open(&p, 1, yk, r2) && kways_open(&p, 3, yk, r2) && kways_open(&p, -1, yk, r2), "not another's");
    /* every byte of the block changed, and every length: refused, or a way that opens nothing wrong */
    int wrong = 0, cut = 0;
    for (size_t i = 0; i < n; i++) {
        b[i] ^= 1u << (i % 8);
        if (!kways_parse(&p, b, n)) {
            int opened = 0, secrets = 0;
            const uint8_t *s[3] = { yk, rec, yk2 };
            for (int w = 0; w < p.n && w < 3; w++) if (!kways_open(&p, w, s[w], r2)) { opened++; if (memcmp(r2, ring, 32)) wrong++; if (!kways_file_key(&p, r2, c2)) { secrets++; if (memcmp(c2, comp, 32)) wrong++; } }
            /* a change is noticed by the way it is in, or by the file key's wrap: never all of them as if nothing */
            if (opened == 3 && secrets == 3) wrong++;
        }
        b[i] ^= 1u << (i % 8);
        if (!kways_parse(&p, b, i)) cut++;
    }
    ok(!wrong && !cut && kways_parse(&p, b, n + 1 <= sizeof b ? n + 1 : n), "changed or cut");
    /* one block's way put in another */
    static KWays q;
    static uint8_t ring2[32];
    ok(!kways_new(&q, ring2, other) && kways_add(&q, ring2, KW_RECOVERY, 0, NULL, NULL, 0, rec) == 0, "another file's");
    q.w[0] = k.w[1];
    ok(kways_open(&q, 0, rec, r2), "a way taken from another block opens nothing");
    memcpy(q.nonce, k.nonce, 24); memcpy(q.ct, k.ct, 32); memcpy(q.mac, k.mac, 16);
    ok(kways_file_key(&q, ring, c2), "nor does its file key");
    /* the password changed: another ring key, and the ways touched again */
    KWays was = k;
    KWKeep keep[3] = { { .type = KW_FIDO2, .flags = 1, .ncred = 64 }, { .type = KW_RECOVERY }, { .type = KW_FIDO2, .ncred = 16 } };
    memcpy(keep[0].secret, yk, 32); memcpy(keep[1].secret, rec, 32); memcpy(keep[2].secret, yk2, 32);
    for (int i = 0; i < 3; i++) { memcpy(keep[i].salt, was.w[i].salt, 32); memcpy(keep[i].cred, cred, keep[i].ncred); }
    uint8_t ring0[32];
    memcpy(ring0, ring, 32);
    ok(!kways_rotate(&k, ring, other, keep, 3) && !kways_open(&k, 0, yk, r2) && !kways_file_key(&k, r2, c2) && !memcmp(c2, other, 32) && kways_file_key(&k, ring0, c2), "the file's key changed: the ring key of before doesn't lead to it");
    kways_del(&k, 0);
    ok(k.n == 2 && !kways_open(&k, 0, rec, r2) && !kways_open(&k, 1, yk2, r2) && kways_open(&k, 0, yk, r2), "one taken away");
    /* sixteen, with the longest credentials, in a real file */
    static uint8_t longc[255];
    vc_random(longc, sizeof longc);
    while (kways_add(&k, ring, KW_FIDO2, 0, NULL, longc, 255, yk) >= 0) {}
    ok(k.n == KWAYS_MAX && kways_write(&k, b) <= KWAYS_BYTES, "sixteen and no more");
    n = kways_write(&k, b);
    KdbxDoc d, e;
    uint8_t *f;
    size_t fn, vn = 0;
    char err[64] = "";
    kdbxw_new(&d, "T", 1);
    d.kdf = (KdbxKdf){ KDBX_KDF_AES, 1, 0, 1 };
    ok(!kdbxw_public_set(&d, KWAYS_ITEM, b, n) && !kdbxw_write(&d, comp, &f, &fn, err, sizeof err) && !kdbxw_open(&e, f, fn, comp, err, sizeof err), "in a file");
    const uint8_t *v = kdbxw_public(&e, KWAYS_ITEM, &vn);
    ok(v && vn == n && !memcmp(v, b, n) && !kways_parse(&p, v, vn) && p.n == 16, "and out of it");
    printf("  the block: 3 ways %zu bytes, 16 with the longest credentials %zu\n", kways_write(&was, b), n);
    sm_free(f);
    kdbxw_free(&d);
    kdbxw_free(&e);
    /* garbage */
    srand(3);
    int taken = 0;
    for (int i = 0; i < 300000; i++) {
        size_t l = (size_t)rand() % sizeof b;
        for (size_t j = 0; j < l && j < 400; j++) b[j] = (uint8_t)rand();
        if (i % 2) { size_t w = kways_write(&was, b); l = (size_t)rand() % (w + 4); for (int j = 0; j < 3; j++) b[(size_t)rand() % w] = (uint8_t)rand(); if (i % 4 == 1) l = w; }
        if (!kways_parse(&p, b, l)) { taken++; for (int j = 0; j < p.n; j++) if (!kways_open(&p, j, yk, r2) && memcmp(r2, ring0, 32)) wrong++; }
    }
    ok(!wrong, "garbage");
    printf("  300,000 changed blocks: %d still blocks, none opened wrong\n", taken);
    printf("kways-test: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
