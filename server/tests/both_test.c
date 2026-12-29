/* both_test.c — a password and a security key together (src/vault/both.c): the vectors of tests/both_vectors.py, each half taken away, every
 * byte of the token changed, and the token's reader with any bytes. */
#include "vault/both.h"
#include "vault/smem.h"
#include "vault/vcrypto.h"
#include "vault/vjson.h"
#include "monocypher.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, total;
#define check(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static size_t unhex(const char *s, uint8_t *out, size_t cap) {
    size_t n = 0;
    for (; s[0] && s[1] && n < cap; s += 2) { unsigned v; if (sscanf(s, "%2x", &v) != 1) return 0; out[n++] = (uint8_t)v; }
    return n;
}
static size_t bytes(const Vj *j, int o, const char *k, uint8_t *out, size_t cap) {
    char *s = vj_str(j, vj_get(j, o, k));
    size_t n = s ? unhex(s, out, cap) : 0;
    sm_free(s);
    return n;
}
static int number(const Vj *j, int o, const char *k) { int t = vj_get(j, o, k); return t < 0 ? -1 : atoi(j->s + j->t[t].start); }

static void vectors(void) {
    static char text[65536];
    FILE *f = fopen("tests/both_vectors.json", "r");
    size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
    if (f) fclose(f);
    Vj j = { 0 };
    int ways = n && !vj_parse(&j, text, n) ? vj_get(&j, 0, "ways") : -1, count = 0;
    check(ways > 0, "tests/both_vectors.json is there");
    if (ways < 0) return;
    for (int o = ways + 1; o < j.t[ways].next; o = j.t[o].next, count++) {
        static Both t, r;
        uint8_t hs[32], e[32], vk[64], salt[32], want[1100], pw[1024], pk[32], a[32], had[32], got[1024], blob[BOTH_BLOB_MAX], back[BOTH_BLOB_MAX], as[32], key[64];
        char id[64];
        memset(&t, 0, sizeof t);
        bytes(&j, o, "hs", hs, 32); bytes(&j, o, "e", e, 32); bytes(&j, o, "vk", vk, 64); bytes(&j, o, "salt", salt, 32); 
        uint8_t num[8];
        check(bytes(&j, o, "change", num, 8) == 8 && bytes(&j, vj_get(&j, o, "argon2id"), "salt", as, 32) == 32, "way %d: whole", count);
        for (int i = 0; i < 8; i++) t.change = t.change << 8 | num[i];
        size_t pn = bytes(&j, o, "password", pw, sizeof pw);
        t.cred_len = bytes(&j, o, "cred", t.cred, sizeof t.cred);
        memcpy(t.salt, salt, 32);
        t.pin = number(&j, o, "pin");
        vj_getsbuf(&j, o, "id", id, sizeof id);
        int slot = number(&j, o, "slot");
        check(!both_halves(hs, pk, a) && bytes(&j, o, "pk", want, 32) == 32 && !memcmp(pk, want, 32), "way %d: the public half", count);
        check(bytes(&j, o, "a", want, 32) == 32 && !memcmp(a, want, 32), "way %d: the secret half", count);
        memcpy(t.pk, pk, 32);
        check(!both_lock_with(&t, e, a, pw, pn, got) && bytes(&j, o, "eph", want, 32) == 32 && !memcmp(t.eph, want, 32), "way %d: E", count);
        check(bytes(&j, o, "locked", want, sizeof want) == BOTH_PRE + pn && !memcmp(got, want, BOTH_PRE + pn), "way %d: what the slot is locked with", count);
        check(!both_sign(&t, vk, id, slot, as, a) && bytes(&j, o, "keep", want, 32) == 32 && !memcmp(t.keep, want, 32), "way %d: the secret half as it is kept", count);
        check(bytes(&j, o, "check", want, 32) == 32 && !memcmp(t.check, want, 32), "way %d: the check", count);
        size_t bn = both_write(&t, blob), len = 0;
        char *b = vj_str(&j, vj_get(&j, o, "token")), *mine = b64_encode(blob, bn);
        check(bn == BOTH_HEAD + t.cred_len && b && mine && !strcmp(b, mine), "way %d: the token", count);
        uint8_t *raw = b ? b64_decode(b, strlen(b), &len) : NULL;
        check(raw && !both_read(&r, raw, len) && both_write(&r, back) == bn && !memcmp(back, blob, bn) && both_signed(&r, vk, id, slot, as, had) && !memcmp(had, a, 32), "way %d: read back", count);
        sm_free(raw); sm_free(b); sm_free(mine);
        /* from the token that was read, with the key's answer */
        memset(got, 0, sizeof got);
        bytes(&j, o, "locked", want, sizeof want);
        check(!both_unlock(&r, hs, pw, pn, got) && !memcmp(got, want, BOTH_PRE + pn), "way %d: the key and the password give the same", count);
        int ar = vj_get(&j, o, "argon2id"), kib = number(&j, ar, "kib");
        void *work = malloc((size_t)kib * 1024);
        crypto_argon2_config cfg = { CRYPTO_ARGON2_ID, (uint32_t)kib, (uint32_t)number(&j, ar, "passes"), (uint32_t)number(&j, ar, "lanes") };
        crypto_argon2_inputs in = { .pass = got, .salt = as, .pass_size = (uint32_t)(BOTH_PRE + pn), .salt_size = 32 };
        crypto_argon2(key, 64, work, cfg, in, crypto_argon2_no_extras);
        free(work);
        check(bytes(&j, ar, "key", want, 64) == 64 && !memcmp(key, want, 64), "way %d: the slot's Argon2id", count);
    }
    check(count >= 5, "%d ways", count);
    vj_free(&j);
}

#define ID "0a1b2c3d-1111-4222-8333-0123456789ab"
static void halves(void) {
    static Both t, u;
    uint8_t hs[32], hs2[32], vk[64], ks[32], sec[32], had[32], a[1024], b[1024], blob[BOTH_BLOB_MAX];
    vc_random(hs, 32); vc_random(vk, 64); vc_random(ks, 32); memcpy(hs2, hs, 32); hs2[31] ^= 1;
    memset(&t, 0, sizeof t);
    t.cred_len = 64; vc_random(t.cred, 64); vc_random(t.salt, 32);
    check(!both_halves(hs, t.pk, sec) && !both_lock(&t, sec, "secret", 6, a), "locked");
    both_sign(&t, vk, ID, 3, ks, sec);
    check(!both_unlock(&t, hs, "secret", 6, b) && !memcmp(a, b, 50), "both halves");
    check(!both_unlock(&t, hs, "secreT", 6, b) && !memcmp(a, b, BOTH_PRE) && memcmp(a, b, 50), "another password: other bytes, and nothing says so but the slot");
    memset(b, 7, sizeof b);
    check(both_unlock(&t, hs2, "secret", 6, b) == BOTH_EANSWER && b[0] == 7, "another answer is told apart, and gives nothing");
    /* a new password, with nothing of the key: its secret half comes from the token */
    u = t;
    check(both_signed(&t, vk, ID, 3, ks, had) && !memcmp(had, sec, 32), "the secret half, for who has the volume key");
    check(!both_lock(&u, had, "another", 7, b) && memcmp(u.eph, t.eph, 32) && memcmp(a, b, BOTH_PRE) && !memcmp(u.pk, t.pk, 32), "locked again: everything is new but the key's public half");
    check(!both_signed(&u, vk, ID, 3, ks, NULL), "and it isn't signed until it is signed");
    both_sign(&u, vk, ID, 3, ks, had);
    check(both_signed(&u, vk, ID, 3, ks, NULL) && !both_unlock(&u, hs, "another", 7, a) && !memcmp(a, b, 51), "the key opens it");
    /* the check says who, where and what */
    check(!both_signed(&t, vk, ID, 4, ks, NULL), "another slot");
    check(!both_signed(&t, vk, "0a1b2c3d-1111-4222-8333-0123456789ac", 3, ks, NULL), "another safe, or the same one with another id");
    vk[63] ^= 1; check(!both_signed(&t, vk, ID, 3, ks, NULL), "another volume key"); vk[63] ^= 1;
    ks[0] ^= 1; check(!both_signed(&t, vk, ID, 3, ks, NULL), "the same number, and another slot: its salt is another one"); ks[0] ^= 1;
    memset(had, 7, 32); check(!both_signed(&t, vk, ID, 4, ks, had) && !memcmp(had, (uint8_t[32]){ 0 }, 32), "what isn't signed gives no secret half");
    size_t n = both_write(&t, blob);
    int good = 0;
    for (size_t i = 0; i < n; i++) for (int bit = 0; bit < 8; bit++) {
        blob[i] ^= (uint8_t)(1 << bit);
        good += !both_read(&u, blob, n) && both_signed(&u, vk, ID, 3, ks, NULL);
        blob[i] ^= (uint8_t)(1 << bit);
    }
    check(!good, "%d of the %zu tokens with a bit changed passed", good, n * 8);
    check(!both_read(&u, blob, n - 1) && !both_signed(&u, vk, ID, 3, ks, NULL), "a credential cut short");
    /* lengths */
    check(both_lock(&t, sec, "", 0, a) == BOTH_EINVAL && both_unlock(&t, hs, "", 0, a) == BOTH_EINVAL, "there is always a password");
    static char pw[BOTH_PASS_MAX + 1];
    memset(pw, 'p', sizeof pw);
    check(!both_lock(&t, sec, pw, BOTH_PASS_MAX, a) && both_lock(&t, sec, pw, BOTH_PASS_MAX + 1, a) == BOTH_EINVAL, "the longest one");
    check(both_read(&u, blob, BOTH_HEAD) && both_read(&u, blob, 0), "a token too short");
    t.cred_len = 0; check(!both_write(&t, blob), "no credential");
    t.cred_len = BOTH_CRED_MAX + 1; check(!both_write(&t, blob), "one too long");
    blob[0] = 3; check(both_read(&u, blob, n), "a version that isn't known");
    blob[0] = 1; check(both_read(&u, blob, n), "version 1, that no release ever wrote");
    blob[0] = 2; blob[1] = 2; check(both_read(&u, blob, n), "a value that isn't known");
}

/* whoever has the file and the password, and never had the key: nothing that they lock opens with it, whatever they put in place of the secret half */
static void forged(void) {
    static Both t, f, u;
    uint8_t hs[32], vk[64], bad[64], ks[32], sec[32], got[32], a[1024], b[1024];
    vc_random(hs, 32); vc_random(vk, 64); vc_random(bad, 64); vc_random(ks, 32);
    memset(&t, 0, sizeof t);
    t.cred_len = 64; vc_random(t.cred, 64); vc_random(t.salt, 32);
    check(!both_halves(hs, t.pk, sec) && !both_lock(&t, sec, "secret", 6, a) && !both_sign(&t, vk, ID, 3, ks, sec), "the real one");
    const uint8_t zero[32] = { 0 };
    const uint8_t *const guess[] = { zero, t.pk, t.keep, t.check, t.salt };
    for (size_t i = 0; i < sizeof guess / sizeof *guess; i++) {
        f = t;
        check(!both_lock(&f, guess[i], "secret", 6, a) && !both_sign(&f, bad, ID, 3, ks, guess[i]) && both_signed(&f, bad, ID, 3, ks, NULL), "forged %zu", i);
        check(!both_unlock(&f, hs, "secret", 6, b) && memcmp(a, b, BOTH_PRE), "and the key gives something else, %zu", i);
    }
    check(!both_signed(&t, bad, ID, 3, ks, got), "with a volume key of their own the secret half isn't had");
    /* with the volume key it is, and with it they lock for the key; what was locked before and after they still can't open without it */
    f = t;
    check(both_signed(&t, vk, ID, 3, ks, got) && !both_lock(&f, got, "secret", 6, a) && !both_unlock(&f, hs, "secret", 6, b) && !memcmp(a, b, 50), "who opened it once can lock for the key");
    /* the same half in two tokens: nothing in them says so */
    u = t;
    check(!both_lock(&u, sec, "secret", 6, b) && !both_sign(&u, vk, ID, 4, ks, sec) && memcmp(u.keep, t.keep, 32), "kept under another mask each time");
    /* another key's half in this one's token, signed by who can: known by comparing it */
    uint8_t other[32];
    memcpy(other, sec, 32); other[0] ^= 1;
    check(!both_sign(&u, vk, ID, 4, ks, other) && both_signed(&u, vk, ID, 4, ks, got) && memcmp(got, sec, 32), "a half that isn't the key's");
}

/* points that give the same secret to everybody (order 1, 2, 4 and 8, and their other writings): never accepted, at either side */
static void points(void) {
    static const char *const LOW[] = {
        "0000000000000000000000000000000000000000000000000000000000000000", "0100000000000000000000000000000000000000000000000000000000000000",
        "e0eb7a7c3b41b8ae1656e3faf19fc46ada098deb9c32b1fd866205165f49b800", "5f9c95bca3508c24b1d0b1559c83ef5b04445cc4581c8e86d8224eddd09f1157",
        "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f", "edffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
        "eeffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f", "0000000000000000000000000000000000000000000000000000000000000080",
    };
    static Both t;
    uint8_t hs[32], out[1024];
    for (size_t i = 0; i < sizeof LOW / sizeof *LOW; i++) {
        memset(&t, 0, sizeof t);
        vc_random(hs, 32);
        unhex(LOW[i], t.pk, 32);
        check(both_lock(&t, hs, "x", 1, out) == BOTH_EPOINT, "as the key's half: %s", LOW[i]);
        both_halves(hs, t.pk, out);
        unhex(LOW[i], t.eph, 32);
        check(both_unlock(&t, hs, "x", 1, out) == BOTH_EPOINT, "as E: %s", LOW[i]);
    }
}

static void any_bytes(void) {
    static Both t;
    uint8_t blob[BOTH_BLOB_MAX + 40], back[BOTH_BLOB_MAX];
    unsigned seed = 1;
    int taken = 0, bad = 0;
    for (int i = 0; i < 200000; i++) {
        size_t n = (size_t)rand_r(&seed) % sizeof blob;
        uint8_t *p = malloc(n ? n : 1);            /* its own block, so that ASan sees the end */
        for (size_t k = 0; k < n; k += 97) p[k] = (uint8_t)rand_r(&seed);
        for (size_t k = 0; k < n; k++) if (k % 97) p[k] = (uint8_t)(k * 7);
        if (n > 1 && i % 2) { p[0] = 2; p[1] = (uint8_t)(i / 2 % 2); }
        if (!both_read(&t, p, n)) { taken++; bad += both_write(&t, back) != n || memcmp(back, p, n); }
        free(p);
    }
    check(taken > 1000 && !bad, "%d taken, %d of them not written back the same", taken, bad);
}

int main(void) {
    vectors();
    halves();
    forged();
    points();
    any_bytes();
    SmStats st;
    sm_stats(&st);
    check(st.in_use == 0, "every secret block was given back, and so wiped");
    printf("both-test: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
