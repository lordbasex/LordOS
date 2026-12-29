/* kways_test.c — the security key's and the recovery key's ways into a .kdbx (src/vault/kways.c): adding, removing, a file
 * key that changes, every byte of the block changed or cut, several keys, and garbage. ASan/UBSan. */
#include "vault/kdbxw.h"
#include "vault/kways.h"
#include "vault/smem.h"
#include "vault/vcrypto.h"
#include "monocypher.h"
#include "kways_vectors.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern long sm_test_fail;                                    /* import_smem_shim.c */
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
/* What a call left on the stack, below whoever called it: nobody's array any more, and it is only read */
const char *__asan_default_options(void);
const char *__asan_default_options(void) { return "detect_stack_use_after_return=0"; }      /* with it, what a function keeps isn't on the stack */
__attribute__((noinline, no_sanitize("address"), no_sanitize("undefined"))) static int on_stack(const uint8_t x[32]) {
    volatile const uint8_t *top = __builtin_frame_address(0);
    int found = 0;
    for (volatile const uint8_t *p = top - 64 * 1024; p < top - 32; p++) {
        int i = 0;
        while (i < 32 && p[i] == x[i]) i++;
        found += i == 32;
    }
    return found;
}
__attribute__((noinline)) static void leave_there(const uint8_t *x) {      /* deep enough that looking for it doesn't write over it */
    volatile uint8_t b[4096];
    for (int i = 0; i < 32; i++) b[64 + i] = x[i];
    __asm__ volatile("" : : "r"(b) : "memory");
}
/* The ring key opens everything: what made one keeps none */
static void left_over(void) {
    KWKeep *g = sm_alloc(sizeof *g);
    KWays *k = sm_alloc(sizeof *k);
    uint8_t *ring = sm_alloc(32), *comp = sm_alloc(32), *pk = sm_alloc(32), hs[32];
    KWPw pw = { .kib = KW_KIB_MIN, .passes = 2, .lanes = 1 };
    vc_random(ring, 32); vc_random(comp, 32); vc_random(pk, 32); vc_random(hs, 32); vc_random(pw.salt, 32);
    leave_there(ring);
    ok(on_stack(ring), "what is left there is seen");
    g->type = KW_BOTH; g->flags = 1; g->ncred = 16;
    vc_random(g->salt, 32);
    ok(!kways_halves(hs, g), "a key");
    ok(!kways_rotate_both(k, ring, comp, g, 1, &pw, pk) && !on_stack(ring), "the ring key isn't left on the stack");
    sm_free(g); sm_free(k); sm_free(ring); sm_free(comp); sm_free(pk);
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

/* ---- a password and a security key (version 2) ---- */
#define KIB 64                                               /* the cost, of the tests: what it is worth isn't tried here */
typedef struct { uint8_t hs[32]; KWKeep g; } Key;
static Key key_new(int n, int pin) {
    Key k;
    memset(&k, 0, sizeof k);
    memset(k.hs, 0x40 + n, 32);
    k.g.type = KW_BOTH;
    k.g.flags = pin;
    memset(k.g.salt, 0x80 + n, 32);
    memset(k.g.cred, 0xa0 + n, 48);
    k.g.ncred = 48;
    ok(!kways_halves(k.hs, &k.g), "its two halves");
    return k;
}
/* password and key → the file's key, as opening does it; NULL: the key's answer alone isn't enough to know anything */
static int opens(const KWays *k, const char *pw, const uint8_t hs[32], uint8_t comp[32], uint8_t ring[32]) {
    uint8_t pk[32];
    int at = kways_answers(k, hs);
    return at >= 0 && !kways_pw_key(&k->pw, pw, pk) && !kways_open_both(k, at, hs, pk, ring) && !kways_file_key(k, ring, comp);
}
/* what a block can never be, and what never goes in one */
static void rules(const KWays *k0, const uint8_t ring[32], const uint8_t comp[32], const KWPw *pw, const uint8_t pwkey[32], const KWKeep *two, const Key *a, const Key *other) {
    static uint8_t b[2 * KWAYS_BYTES], c[2 * KWAYS_BYTES];
    static KWays k, p;
    uint8_t r[32], r0[32];
    KWPw low = *pw;
    k = *k0;
    /* 17 ways, all right but for how many they are */
    KWKeep many[KWAYS_MAX];
    for (int i = 0; i < KWAYS_MAX; i++) many[i] = key_new(40 + i, 0).g;
    memcpy(r, ring, 32);
    ok(!kways_rotate_both(&k, r, comp, many, KWAYS_MAX, pw, pwkey), "sixteen");
    size_t n = kways_write(&k, b), at = 1 + 16 + 72 + 8 + 38, one = (n - at - 1) / KWAYS_MAX;
    ok(b[at] == KWAYS_MAX && at + 1 + KWAYS_MAX * one == n, "each in its place");
    memcpy(b + n, b + n - one, one);
    b[at] = KWAYS_MAX + 1;
    b[n + 12] ^= 1; b[n + 2 + 138 + 32] ^= 1;             /* another public half and another credential: not refused for being the same key */
    ok(kways_parse(&p, b, n + one), "seventeen are no block");
    b[at] = 0;
    ok(kways_parse(&p, b, n) && kways_parse(&p, b, at + 1), "nor none");
    /* a credential of more than 255 bytes: its token is one that both_read takes */
    k = *k0;
    n = kways_write(&k, b);
    at++;
    size_t len = (size_t)b[at] << 8 | b[at + 1], big = 170 + 256;
    memcpy(c, b, n);
    memset(c + at + 2 + len, 7, big - len);
    memcpy(c + at + 2 + big, b + at + 2 + len, n - at - 2 - len);
    c[at] = (uint8_t)(big >> 8); c[at + 1] = (uint8_t)big;
    ok(!kways_parse(&p, b, n) && kways_parse(&p, c, n + big - len), "nor one with a credential longer than what fits");
    /* what doesn't go in */
    KWKeep g = other->g;
    g.type = KW_FIDO2;
    ok(kways_add_both(&k, ring, &g, pwkey) == -1, "a way of another kind: its secret would be told as if it were public");
    g = other->g; g.ncred = 0;
    ok(kways_add_both(&k, ring, &g, pwkey) == -1, "nor a key that couldn't be asked");
    p = k;
    memcpy(r0, r, 32);
    ok(kways_rotate_both(&k, r, comp, two, 0, pw, pwkey) == -1 && !memcmp(&p, &k, sizeof k) && !memcmp(r, r0, 32), "changed to no way at all: as it was");
    low.kib = 4;                                             /* less than what Argon2id takes */
    ok(kways_rotate_both(&k, r, comp, two, 2, &low, pwkey) == -1, "a cost out of bounds locks nothing");
    low.kib = 2 * KW_KIB_MAX;
    ok(kways_rotate_both(&k, r, comp, two, 2, &low, pwkey) == -1, "nor one that is too much");
    low = *pw; low.kib = KW_KIB_MIN; low.passes = 1;
    ok(KW_KIB_MIN >= KW_WORK_MIN || (kways_pw_weak(&low) && kways_rotate_both(&k, r, comp, two, 2, &low, pwkey) == -1), "nor one that is too little");
    ok(!kways_pw_new(&low, 1, 0, 0) && low.kib >= KW_KIB_MIN && !kways_pw_weak(&low), "a new one is never that little");
    ok(!kways_pw_new(&low, 0xffffffffu, 200, 200) && low.kib == KW_KIB_MAX && (uint64_t)low.kib * low.passes <= KW_WORK_MAX && low.lanes == 8, "nor so much that opening it can't end");
    low = *pw; low.kib = KW_KIB_MAX; low.passes = KW_PASSES_MAX;
    k.pw = low;
    ok(kways_parse(&p, b, kways_write(&k, b)) && kways_pw_key(&low, "x", r0), "nor does a file ask for it");
    /* it stays what it is: with no ways it isn't one of the other kind, which one key alone opens */
    k = *k0;
    ok(kways_del(&k, 0) == -1 && k.n == k0->n, "none is only taken out of it");
    k.n = 0;
    ok(kways_is_both(&k) && kways_add(&k, ring, KW_FIDO2, 0, NULL, a->g.cred, 48, a->hs) == -1 && !kways_write(&k, b), "with no ways it is still one, that can't be written");
    /* what is left in memory: none of what was asked for when it failed */
    uint8_t pk[32];
    k = *k0;
    memset(r0, 0x55, 32);
    memcpy(pk, pwkey, 32);
    pk[0] ^= 1;
    ok(kways_open_both(&k, kways_answers(&k, a->hs), a->hs, pk, r0) && memcmp(r0, ring, 32), "the wrong password leaves no key");
}

/* Somebody who knows the password and can write the file, and never had the key. What is in the block of the person's is all they have: the public half, the
 * credential, the salt. They make a whole block of their own, with a file's key they know, every rule followed but the half they can't know */
static void forged(const KWPw *pw, const uint8_t pwkey[32], const Key *a) {
    static KWays k;
    static uint8_t mine[32] = { 0x66 }, ring[32], r[32];
    KWKeep g = a->g;
    int opened = 0;
    for (int m = 0; m < 4; m++) {
        if (m == 0) memset(g.secret, 0, 32);
        if (m == 1) memcpy(g.secret, a->g.pk, 32);
        if (m == 2) vc_random(g.secret, 32);
        if (m == 3) { memcpy(g.secret, a->g.secret, 32); g.secret[31] ^= 0x80; }
        memset(&k, 0, sizeof k);
        ok(!kways_rotate_both(&k, ring, mine, &g, 1, pw, pwkey), "a block of theirs, for the person's key");
        opened += !kways_open_both(&k, 0, a->hs, pwkey, r) || !memcmp(r, ring, 32);
    }
    ok(!opened, "the password and the key don't open it: nothing goes in it, and it doesn't tell whether the password was right");
    g = a->g;
    memset(&k, 0, sizeof k);
    ok(!kways_rotate_both(&k, ring, mine, &g, 1, pw, pwkey) && !kways_open_both(&k, 0, a->hs, pwkey, r), "with that half it does: only who opened the vault once has it (what vkdbx.c looks at: known)");
    /* the token of one block with the wrap of another, for the same key and ring key: a way has to be the one its ring key made */
    KWays q = k;
    q.w[0].keep[0] ^= 1;
    ok(kways_open_both(&q, 0, a->hs, pwkey, r), "and a token that was touched");
}
/* A cipher like this one can be made to open with several passwords (it doesn't commit to its key), each giving another ring key: a file that somebody made
 * would try them all at once. Here the wrap is put over another ring key, which is what each of the others gives: the cipher takes it, the way doesn't, since
 * that ring key didn't make its token */
extern int kways_test_sign(KWays *k, int i, const uint8_t ring[32], const uint8_t a[32]);
extern int kways_test_wrap(KWays *k, int i, const uint8_t hs[32], const uint8_t pwkey[32], const uint8_t ring[32]);
static void two_passwords(const uint8_t comp[32]) {
    static KWays k;
    Key a = key_new(60, 0);
    uint8_t pk[32], ring[32], other[32], r[32];
    KWPw cost;
    ok(!kways_pw_new(&cost, KIB, 2, 1) && !kways_pw_key(&cost, "one", pk), "a password");
    memset(&k, 0, sizeof k);
    ok(!kways_rotate_both(&k, ring, comp, &a.g, 1, &cost, pk) && !vc_random(other, 32), "a block");
    ok(!kways_test_wrap(&k, 0, a.hs, pk, ring) && !kways_open_both(&k, 0, a.hs, pk, r) && !memcmp(r, ring, 32), "its wrap made again: the same");
    memset(r, 0x55, 32);
    ok(!kways_test_wrap(&k, 0, a.hs, pk, other) && kways_open_both(&k, 0, a.hs, pk, r) && memcmp(r, other, 32), "over another ring key: refused, and that one isn't left behind");
}
/* The a that the token says has to be the one of the key that opens it: everything else in this way is good, its wrap and its check included */
static void token_of_another(const uint8_t comp[32]) {
    static KWays k;
    Key a = key_new(61, 0), z = key_new(62, 0);
    uint8_t pk[32], ring[32], r[32];
    KWPw cost;
    KWKeep g;
    ok(!kways_pw_new(&cost, KIB, 2, 1) && !kways_pw_key(&cost, "one", pk), "a password");
    memset(&k, 0, sizeof k);
    ok(!kways_rotate_both(&k, ring, comp, &a.g, 1, &cost, pk), "a block");
    ok(!kways_test_sign(&k, 0, ring, a.g.secret) && !kways_test_wrap(&k, 0, a.hs, pk, ring) && !kways_open_both(&k, 0, a.hs, pk, r) && !memcmp(r, ring, 32), "signed again with its own a: it opens");
    ok(!kways_test_sign(&k, 0, ring, z.g.secret) && !kways_keep(&k, 0, ring, &g) && !memcmp(g.secret, z.g.secret, 32), "with another's: the ring key did make this token");
    memset(r, 0x55, 32);
    ok(!kways_test_wrap(&k, 0, a.hs, pk, ring) && kways_open_both(&k, 0, a.hs, pk, r) && memcmp(r, ring, 32), "but its a isn't this key's: refused, and the ring key isn't left behind");
}
static void test_both(void) {
    static uint8_t b[KWAYS_BYTES], comp[32] = { 1, 2 }, comp2[32] = { 3 }, ring[32], ring0[32], r[32], c[32], pk[32], pk2[32];
    static KWays k, p, was;
    KWPw pw, pw2;
    Key a = key_new(1, 1), z = key_new(2, 0), other = key_new(3, 1);
    KWKeep two[2] = { a.g, z.g }, g;
    ok(!kways_pw_new(&pw, KIB, 2, 1) && !kways_pw_key(&pw, "the password", pk), "the password's key");
    ok(kways_pw_key(&pw, "", c) && kways_pw_key(&pw, NULL, c), "never of an empty password");
    memset(&k, 0, sizeof k);
    ok(!kways_rotate_both(&k, ring, comp, two, 2, &pw, pk) && k.n == 2 && k.change == 1 && kways_is_both(&k), "two keys");
    size_t n = kways_write(&k, b);
    ok(b[0] == 2 && !kways_parse(&p, b, n) && !memcmp(&p, &k, sizeof k), "written and read");
    ok(!memmem(b, n, a.g.secret, 32) && !memmem(b, n, z.g.secret, 32) && !memmem(b, n, ring, 32) && !memmem(b, n, comp, 32) && !memmem(b, n, pk, 32) && !memmem(b, n, a.hs, 32) && !memmem(b, n, "the password", 12), "no secret in the clear");
    ok(opens(&p, "the password", a.hs, c, r) && !memcmp(c, comp, 32) && !memcmp(r, ring, 32) && opens(&p, "the password", z.hs, c, r) && !memcmp(c, comp, 32), "the password with either key");
    ok(!opens(&p, "another", a.hs, c, r) && !opens(&p, "the password ", a.hs, c, r) && !opens(&p, "the password", other.hs, c, r), "and nothing else");
    ok(kways_answers(&p, a.hs) == 0 && kways_answers(&p, z.hs) == 1 && kways_answers(&p, other.hs) == -1, "whose key it is, without the password");
    ok(kways_open_both(&p, 1, a.hs, pk, r) && kways_open_both(&p, 2, a.hs, pk, r) && kways_open_both(&p, -1, a.hs, pk, r), "each in its place");
    ok(kways_open(&p, 0, a.hs, r) && kways_open(&p, 0, pk, r), "nor by the way of a key alone, or of the password alone");
    /* the password's key says nothing by itself: each wrap in the block, tried with it and with what can be made of it without a key */
    int told = 0;
    uint8_t s[64];
    crypto_blake2b(s, 32, pk, 32);
    for (int i = 0; i < p.n; i++) for (int m = 0; m < 2; m++) told += !kways_open(&p, i, m ? s : pk, r) || !kways_file_key(&p, m ? s : pk, c) || !kways_open_both(&p, i, m ? s : pk, pk, r);
    ok(!told, "without a key nothing says whether the password is right");
    /* kinds aren't mixed, a key goes in once */
    ok(kways_add(&k, ring, KW_FIDO2, 0, NULL, other.g.cred, 48, other.hs) == -1 && kways_add(&k, ring, KW_RECOVERY, 0, NULL, NULL, 0, other.hs) == -1, "no way of another kind goes in");
    ok(kways_add_both(&k, ring, &a.g, pk) == -1, "nor the same key twice");
    g = other.g; memcpy(g.cred, a.g.cred, 48);
    ok(kways_add_both(&k, ring, &g, pk) == -1, "nor another with its credential");
    g = other.g; memcpy(g.pk, a.g.pk, 32);
    ok(kways_add_both(&k, ring, &g, pk) == -1 && k.n == 2, "nor with its public half");
    KWays v1;
    kways_new(&v1, r, comp);
    kways_add(&v1, r, KW_RECOVERY, 0, NULL, NULL, 0, a.hs);
    ok(kways_add_both(&v1, r, &a.g, pk) == -1, "nor one of these in a block of the others");
    /* a third key, with the ring key there is */
    ok(kways_add_both(&k, ring, &other.g, pk) == 2 && opens(&k, "the password", other.hs, c, r) && opens(&k, "the password", a.hs, c, r) && k.w[2].change == k.change, "one more");
    /* another password, with one key here and the others not: their public halves are enough */
    was = k;
    memcpy(ring0, ring, 32);
    KWKeep keep[3];
    int bad = 0;
    for (int i = 0; i < 3; i++) bad |= kways_keep(&k, i, ring, &keep[i]);
    ok(!bad && !memcmp(&keep[0], &a.g, sizeof(KWKeep)) && !memcmp(&keep[2], &other.g, sizeof(KWKeep)), "each kept, whose key isn't there");
    ok(!kways_pw_new(&pw2, KIB, 2, 1) && memcmp(pw2.salt, pw.salt, 32) && !kways_pw_key(&pw2, "new one", pk2), "a new salt with the password");
    ok(!kways_rotate_both(&k, ring, comp2, keep, 3, &pw2, pk2) && k.change == 2 && memcmp(ring, ring0, 32) && memcmp(k.id, was.id, 16), "changed");
    ok(opens(&k, "new one", a.hs, c, r) && !memcmp(c, comp2, 32) && opens(&k, "new one", z.hs, c, r) && opens(&k, "new one", other.hs, c, r) && !opens(&k, "the password", a.hs, c, r), "every key, with the new one only");
    ok(kways_file_key(&k, ring0, c), "the ring key of before opens nothing of it");
    /* one is taken away: its key, the ring key it knew and a copy of the old block don't open what comes after */
    for (int i = 0; i < 3; i++) kways_keep(&k, i, ring, &keep[i]);
    KWKeep left[2] = { keep[0], keep[2] };
    memcpy(ring0, ring, 32);
    was = k;
    ok(!kways_rotate_both(&k, ring, comp2, left, 2, &pw2, pk2) && k.n == 2 && !opens(&k, "new one", z.hs, c, r) && kways_file_key(&k, ring0, c) && opens(&k, "new one", other.hs, c, r), "one taken away");
    /* a token of before doesn't go in the block of now: not its way, and its public half is never used */
    static const char *const what[] = { "its token", "the whole way", "the public half", "the check", "the PIN's mark", "the ephemeral half", "the salt", "the credential", "the secret half" };
    for (int m = 0; m < 9; m++) {
        p = k;
        KWay *w = &p.w[0], *o = &was.w[0];
        if (m == 0) { memcpy(w->pk, o->pk, 32); memcpy(w->eph, o->eph, 32); memcpy(w->check, o->check, 32); memcpy(w->keep, o->keep, 32); }
        if (m == 1) { *w = *o; w->change = p.change; }
        if (m == 2) memcpy(w->pk, z.g.pk, 32);
        if (m == 3) w->check[0] ^= 1;
        if (m == 4) w->flags ^= 1;
        if (m == 5) w->eph[5] ^= 1;
        if (m == 6) w->salt[31] ^= 1;
        if (m == 7) w->cred[0] ^= 1;
        if (m == 8) w->keep[9] ^= 1;
        ok(kways_open_both(&p, 0, a.hs, pk2, r) && kways_keep(&p, 0, ring, &g), what[m]);
    }
    p = k; p.pw.salt[0] ^= 1;
    ok(kways_keep(&p, 0, ring, &g) && kways_open_both(&p, 0, a.hs, pk2, r), "the password's salt is under the check");
    p = k; p.pw.kib *= 2;
    ok(kways_open_both(&p, 0, a.hs, pk2, r), "and its cost under the wrap");
    p = k; p.id[3] ^= 1;
    ok(kways_keep(&p, 0, ring, &g) && kways_open_both(&p, 0, a.hs, pk2, r), "and the block's id under both");
    /* every byte, and every length */
    int wrong = 0, cut = 0;
    n = kways_write(&k, b);
    for (size_t i = 0; i < n; i++) {
        b[i] ^= 1u << (i % 8);
        if (!kways_parse(&p, b, n) && p.pw.kib <= 4 * KIB) {
            int both = opens(&p, "new one", a.hs, c, r) + opens(&p, "new one", other.hs, c, r);
            if (both == 2) wrong++;
            if (both == 1 && memcmp(c, comp2, 32) && memcmp(r, ring, 32)) wrong++;
        }
        b[i] ^= 1u << (i % 8);
        if (!kways_parse(&p, b, i)) cut++;
    }
    b[n] = 0;
    ok(!wrong && !cut && kways_parse(&p, b, n + 1), "changed, cut, or longer");
    /* what a stranger's file may ask for */
    static const struct { uint32_t kib; uint8_t passes, lanes; } far[] = { { KW_KIB_MAX + 1, 1, 1 }, { 0xffffffffu, 1, 1 }, { 7, 1, 1 }, { 15, 1, 2 }, { KIB, 0, 1 }, { KIB, KW_PASSES_MAX + 1, 1 }, { KIB, 1, 0 }, { KIB, 1, 9 } };
    for (size_t i = 0; i < sizeof far / sizeof *far; i++) {
        p = k;
        p.pw.kib = far[i].kib; p.pw.passes = far[i].passes; p.pw.lanes = far[i].lanes;
        size_t l = kways_write(&p, b);
        ok(kways_parse(&v1, b, l) && kways_pw_key(&p.pw, "x", c), "a cost out of bounds is no block");
    }
    p = k; p.w[1] = p.w[0];
    ok(kways_parse(&v1, b, kways_write(&p, b)), "two ways of one key are no block");
    p = k; p.w[1].change++;
    ok(kways_parse(&v1, b, kways_write(&p, b)), "nor ways of two changes");
    /* sixteen, with the longest credentials, in a real file */
    KWKeep many[KWAYS_MAX];
    for (int i = 0; i < KWAYS_MAX; i++) { Key y = key_new(8 + i, i & 1); many[i] = y.g; memset(many[i].cred, i + 1, 255); many[i].ncred = 255; }
    ok(!kways_rotate_both(&k, ring, comp, many, KWAYS_MAX, &pw, pk) && k.n == KWAYS_MAX && kways_add_both(&k, ring, &other.g, pk) == -1, "sixteen and no more");
    n = kways_write(&k, b);
    KdbxDoc d, e;
    uint8_t *f;
    size_t fn, vn = 0;
    char err[64] = "";
    kdbxw_new(&d, "T", 1);
    d.kdf = (KdbxKdf){ KDBX_KDF_AES, 1, 0, 1 };
    ok(n <= KWAYS_BYTES && !kdbxw_public_set(&d, KWAYS_ITEM, b, n) && !kdbxw_write(&d, comp, &f, &fn, err, sizeof err) && !kdbxw_open(&e, f, fn, comp, err, sizeof err), "in a file");
    const uint8_t *v = kdbxw_public(&e, KWAYS_ITEM, &vn);
    ok(v && vn == n && !kways_parse(&p, v, vn) && !memcmp(&p, &k, sizeof k), "and out of it");
    printf("  a password and a key: 16 with the longest credentials, %zu bytes\n", n);
    sm_free(f);
    kdbxw_free(&d);
    kdbxw_free(&e);
    /* no memory at any point: nothing half done */
    was = k;
    memcpy(ring0, ring, 32);
    int left_whole = 1, done = 0;
    for (long i = 1; i < 400 && !done; i++) {
        sm_test_fail = i;
        done = !kways_rotate_both(&k, ring, comp2, two, 2, &pw, pk);
        sm_test_fail = 0;
        if (!done && (memcmp(&k, &was, sizeof k) || memcmp(ring, ring0, 32))) left_whole = 0;
    }
    ok(done && left_whole, "no memory: as it was");
    ok(memcmp(k.w[0].nonce, k.w[1].nonce, 24) && memcmp(k.nonce, was.nonce, 24) && memcmp(k.w[0].eph, k.w[1].eph, 32), "nothing random twice");
    rules(&k, ring, comp, &pw, pk, two, &a, &other);
    forged(&pw, pk, &a);
    two_passwords(comp);
    token_of_another(comp);
    /* garbage */
    srand(5);
    int taken = 0;
    n = kways_write(&k, b);
    static uint8_t t[KWAYS_BYTES];
    for (int i = 0; i < 300000; i++) {
        memcpy(t, b, n);
        size_t l = i % 4 ? n : (size_t)rand() % (n + 4);
        for (int j = 0; j < 1 + i % 4; j++) t[(size_t)rand() % n] = (uint8_t)rand();
        if (i % 3 == 0) t[0] = 2;
        if (!kways_parse(&p, t, l)) { taken++; if (kways_is_both(&p) && memcmp(&p, &k, sizeof p) && !kways_open_both(&p, 0, a.hs, pk, r) && memcmp(r, ring, 32)) wrong++; }
    }
    ok(!wrong && taken, "garbage");
}

/* a block another program made from the written rule: opened, and written again the same */
static void test_vectors(void) {
    static uint8_t b[KWAYS_BYTES], c[32], r[32];
    static KWays k;
    KWKeep g;
    ok(!kways_parse(&k, kv_block, sizeof kv_block) && k.n == 2 && k.change == 7 && k.w[0].flags == 1 && k.w[1].flags == 0 && k.w[1].ncred == 200, "made by another program: read");
    ok(opens(&k, KV_PASSWORD, kv_hs0, c, r) && !memcmp(c, kv_comp, 32) && !memcmp(r, kv_ring, 32) && opens(&k, KV_PASSWORD, kv_hs1, c, r) && !memcmp(c, kv_comp, 32), "opened with either key");
    ok(!opens(&k, "another", kv_hs0, c, r) && !kways_keep(&k, 0, kv_ring, &g) && !kways_keep(&k, 1, kv_ring, &g), "its checks are right");
    ok(kways_write(&k, b) == sizeof kv_block && !memcmp(b, kv_block, sizeof kv_block), "and written the same");
}

/* Version 3: the salt that the file's own key goes with is said in the block (kways.h) */
static void test_salt(void) {
    static uint8_t comp[32] = { 1 }, comp2[32] = { 2 }, ring[32], r2[32], c2[32], b[KWAYS_BYTES], b1[KWAYS_BYTES], yk[32] = { 5 }, rec[32] = { 7 }, cred[16] = { 8 };
    static KWays k, p;
    uint8_t s1[32], s2[32];
    memset(s1, 0x51, 32);
    memset(s2, 0x52, 32);
    ok(!kways_new(&k, ring, comp) && !kways_challenge_of(&k) && kways_add(&k, ring, KW_FIDO2, 1, NULL, cred, 16, yk) == 0 && kways_add(&k, ring, KW_RECOVERY, 0, NULL, NULL, 0, rec) == 1, "an ordinary one has none");
    size_t n1 = kways_write(&k, b1);
    ok(b1[0] == 1, "version 1");
    ok(!kways_challenge(&k, s1), "with a salt");
    size_t n = kways_write(&k, b);
    ok(b[0] == 3 && n == n1 + 32 && memmem(b, n, s1, 32), "version 3: 32 bytes more, and one from before doesn't read it");
    ok(!kways_parse(&p, b, n) && !memcmp(&p, &k, sizeof k) && kways_challenge_of(&p) && !memcmp(kways_challenge_of(&p), s1, 32), "written and read");
    ok(!kways_open(&p, 0, yk, r2) && !kways_file_key(&p, r2, c2) && !memcmp(c2, comp, 32) && !kways_open(&p, 1, rec, r2), "its ways open as always");
    /* the phone saved the file: the same password and key, another salt, and so another file key */
    ok(!kways_again(&p, ring, comp2) && !kways_challenge(&p, s2), "wrapped again");
    ok(p.n == 2 && !memcmp(p.w, k.w, sizeof k.w) && !memcmp(p.id, k.id, 16), "the ways are the same ones, not touched");
    ok(!kways_open(&p, 0, yk, r2) && !kways_file_key(&p, r2, c2) && !memcmp(c2, comp2, 32) && !memcmp(kways_challenge_of(&p), s2, 32), "and open what it is now");
    ok(memcmp(p.nonce, k.nonce, 24) != 0, "with a nonce of its own");
    uint8_t bad[32] = { 3 };
    KWays was = p;
    if (!kways_again(&p, bad, comp)) ok(kways_open(&p, 0, yk, r2) || kways_file_key(&p, r2, c2), "with another ring key, nothing of theirs opens it");
    p = was;
    ok(!kways_challenge(&p, NULL) && !kways_challenge_of(&p) && kways_write(&p, b) == n1 && b[0] == 1, "the YubiKey taken off: version 1 again");
    static KWays two;
    two.v = 2;
    ok(kways_challenge(&two, s1) == -1 && kways_again(&two, ring, comp) == -1 && !kways_challenge_of(&two), "never in version 2");
    /* every byte changed and every length */
    n = kways_write(&k, b);
    int wrong = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t *h = malloc(i ? i : 1);
        memcpy(h, b, i);
        if (!kways_parse(&p, h, i)) wrong++;
        free(h);
        for (int bit = 0; bit < 8; bit++) {
            b[i] ^= (uint8_t)(1u << bit);
            if (!kways_parse(&p, b, n) && !kways_open(&p, 0, yk, r2) && !kways_file_key(&p, r2, c2) && memcmp(c2, comp, 32)) wrong++;
            b[i] ^= (uint8_t)(1u << bit);
        }
    }
    ok(!wrong, "cut or changed");
}

int main(void) {
    test_lost_key();
    test_salt();
    test_both();
    test_vectors();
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
    left_over();
    printf("kways-test: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
