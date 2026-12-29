/* both.c — a password and a security key together (see both.h). Its vectors, tests/both_vectors.json, are made by another program. */
#include "both.h"
#include "smem.h"
#include "vcrypto.h"
#include "vjson.h"
#include "monocypher.h"

#include <string.h>

/* (each with its final zero) */
static const char L_X25519[] = "LordOS safe both 1 x25519", L_KEY[] = "LordOS safe both 1", L_CHECK[] = "LordOS safe both 1 check";

static void private_half(const uint8_t hs[32], uint8_t sk[32]) { crypto_blake2b_keyed(sk, 32, hs, 32, (const uint8_t *)L_X25519, sizeof L_X25519); }

int both_public(const uint8_t hs[32], uint8_t pk[32]) {
    uint8_t *sk = sm_alloc(32);
    if (!sk) return BOTH_ENOMEM;
    private_half(hs, sk);
    crypto_x25519_public_key(pk, sk);
    sm_free(sk);
    return BOTH_OK;
}

/* mine with theirs → what the slot is locked with */
static int mix(const Both *t, const uint8_t mine[32], const uint8_t theirs[32], const void *pw, size_t n, uint8_t *out) {
    static const uint8_t zero[32];
    crypto_blake2b_ctx *c = sm_alloc(sizeof *c);
    uint8_t *s = sm_alloc(64);
    char *text = NULL;
    int r = c && s ? BOTH_OK : BOTH_ENOMEM;
    if (!r) {
        crypto_x25519(s, mine, theirs);
        if (vc_equal(s, zero, 32)) r = BOTH_EPOINT;
    }
    if (!r) {
        crypto_blake2b_keyed_init(c, 32, s, 32);
        crypto_blake2b_update(c, (const uint8_t *)L_KEY, sizeof L_KEY);
        crypto_blake2b_update(c, t->eph, 32);
        crypto_blake2b_update(c, t->pk, 32);
        crypto_blake2b_final(c, s + 32);
        text = b64_encode(s + 32, 32);
        if (!text || strlen(text) != BOTH_PRE) r = BOTH_ENOMEM;
    }
    if (!r) { memcpy(out, text, BOTH_PRE); memcpy(out + BOTH_PRE, pw, n); }
    sm_free(text); sm_free(s); sm_free(c);     /* (wiped) */
    return r;
}

int both_lock_with(Both *t, const uint8_t e[32], const void *pw, size_t n, uint8_t *out) {
    if (!n || n > BOTH_PASS_MAX) return BOTH_EINVAL;
    crypto_x25519_public_key(t->eph, e);
    return mix(t, e, t->pk, pw, n, out);
}

int both_lock(Both *t, const void *pw, size_t n, uint8_t *out) {
    uint8_t *e = sm_alloc(32);
    int r = !e ? BOTH_ENOMEM : vc_random(e, 32) ? BOTH_ERANDOM : both_lock_with(t, e, pw, n, out);
    sm_free(e);
    return r;
}

int both_unlock(const Both *t, const uint8_t hs[32], const void *pw, size_t n, uint8_t *out) {
    if (!n || n > BOTH_PASS_MAX) return BOTH_EINVAL;
    uint8_t *sk = sm_alloc(32), pk[32];
    if (!sk) return BOTH_ENOMEM;
    private_half(hs, sk);
    crypto_x25519_public_key(pk, sk);
    int r = vc_equal(pk, t->pk, 32) ? mix(t, sk, t->eph, pw, n, out) : BOTH_EANSWER;
    sm_free(sk);
    return r;
}

static void head_of(const Both *t, uint8_t h[10]) {
    h[0] = 1; h[1] = t->pin != 0;
    for (int i = 0; i < 8; i++) h[2 + i] = (uint8_t)(t->change >> (56 - 8 * i));
}

static void check_of(const Both *t, const uint8_t vk[64], const char id[BOTH_ID], int slot, const uint8_t kdf_salt[32], uint8_t out[32]) {
    const uint8_t at = (uint8_t)slot;
    uint8_t head[10];
    head_of(t, head);
    uint8_t k[32];
    crypto_blake2b_ctx c;
    crypto_blake2b_keyed(k, 32, vk, 64, (const uint8_t *)L_CHECK, sizeof L_CHECK);
    crypto_blake2b_keyed_init(&c, 32, k, 32);
    /* every piece but the last has a fixed length, so no two tokens give the same bytes */
    crypto_blake2b_update(&c, (const uint8_t *)id, BOTH_ID);
    crypto_blake2b_update(&c, &at, 1);
    crypto_blake2b_update(&c, kdf_salt, 32);
    crypto_blake2b_update(&c, head, sizeof head);
    crypto_blake2b_update(&c, t->pk, 32);
    crypto_blake2b_update(&c, t->eph, 32);
    crypto_blake2b_update(&c, t->salt, 32);
    crypto_blake2b_update(&c, t->cred, t->cred_len);
    crypto_blake2b_final(&c, out);
    sm_wipe(k, sizeof k); sm_wipe(&c, sizeof c);
}

void both_sign(Both *t, const uint8_t vk[64], const char id[BOTH_ID], int slot, const uint8_t kdf_salt[32]) { check_of(t, vk, id, slot, kdf_salt, t->check); }

int both_signed(const Both *t, const uint8_t vk[64], const char id[BOTH_ID], int slot, const uint8_t kdf_salt[32]) {
    uint8_t want[32];
    check_of(t, vk, id, slot, kdf_salt, want);
    int ok = vc_equal(want, t->check, 32);
    sm_wipe(want, sizeof want);                /* what a forger would need */
    return ok;
}

size_t both_write(const Both *t, uint8_t out[BOTH_BLOB_MAX]) {
    if (!t->cred_len || t->cred_len > BOTH_CRED_MAX) return 0;
    head_of(t, out);
    memcpy(out + 10, t->pk, 32); memcpy(out + 42, t->eph, 32); memcpy(out + 74, t->check, 32); memcpy(out + 106, t->salt, 32);
    memcpy(out + BOTH_HEAD, t->cred, t->cred_len);
    return BOTH_HEAD + t->cred_len;
}

int both_read(Both *t, const uint8_t *p, size_t n) {
    memset(t, 0, sizeof *t);
    if (n < BOTH_BLOB_MIN || n > BOTH_BLOB_MAX || p[0] != 1 || p[1] > 1) return BOTH_EINVAL;
    t->pin = p[1];
    for (int i = 0; i < 8; i++) t->change = t->change << 8 | p[2 + i];
    memcpy(t->pk, p + 10, 32); memcpy(t->eph, p + 42, 32); memcpy(t->check, p + 74, 32); memcpy(t->salt, p + 106, 32);
    t->cred_len = n - BOTH_HEAD;
    memcpy(t->cred, p + BOTH_HEAD, t->cred_len);
    return BOTH_OK;
}
