/* kways.c — see kways.h. */
#include "kways.h"
#include "both.h"
#include "smem.h"
#include "vcrypto.h"
#include "monocypher.h"

#include <string.h>

_Static_assert(KWAYS_BYTES >= 1 + 16 + 72 + 1 + KWAYS_MAX * (1 + 1 + 32 + 1 + 255 + 72) && BOTH_HEAD == 170, "KWAYS_BYTES");

static void kek(const KWay *w, const uint8_t secret[32], uint8_t out[32]) {
    static const char *const label[] = { "", "LordOS way fido2", "LordOS way recovery", "LordOS way keyfile", "LordOS way both" };
    const char *l = label[w->type <= KW_BOTH ? w->type : 0];
    crypto_blake2b_ctx c;
    crypto_blake2b_keyed_init(&c, 32, secret, 32);
    crypto_blake2b_update(&c, (const uint8_t *)l, strlen(l) + 1);
    crypto_blake2b_update(&c, w->salt, 32);
    crypto_blake2b_final(&c, out);
    sm_wipe(&c, sizeof c);
}

/* what a way's wrap is bound to: the block it is in, and everything it says of itself */
static size_t way_ad(const KWays *k, const KWay *w, uint8_t ad[16 + 3 + 32 + 255 + 16]) {
    size_t n = 0;
    memcpy(ad, "LordOS ring key1", 16); n += 16;
    memcpy(ad + n, k->id, 16); n += 16;
    ad[n++] = w->type;
    ad[n++] = w->flags;
    memcpy(ad + n, w->salt, 32); n += 32;
    ad[n++] = w->ncred;
    memcpy(ad + n, w->cred, w->ncred);
    return n + w->ncred;
}

static int kways_wrap(KWays *k, const uint8_t ring[32], const uint8_t comp[32]) {
    uint8_t ad[32];
    memcpy(ad, "LordOS file key1", 16);
    memcpy(ad + 16, k->id, 16);
    if (vc_random(k->nonce, 24)) return -1;
    crypto_aead_lock(k->ct, k->mac, ring, k->nonce, ad, 32, comp, 32);
    return 0;
}

int kways_new(KWays *k, uint8_t ring[32], const uint8_t comp[32]) {
    memset(k, 0, sizeof *k);
    k->v = 1;
    if (vc_random(k->id, 16) || vc_random(ring, 32)) return -1;
    return kways_wrap(k, ring, comp);
}

int kways_again(KWays *k, const uint8_t ring[32], const uint8_t comp[32]) { return kways_is_both(k) ? -1 : kways_wrap(k, ring, comp); }
int kways_challenge(KWays *k, const uint8_t salt[32]) {
    if (kways_is_both(k)) return -1;
    k->v = salt ? 3 : 1;
    if (salt) memcpy(k->salt, salt, 32); else memset(k->salt, 0, 32);
    return 0;
}
const uint8_t *kways_challenge_of(const KWays *k) { return k->v == 3 ? k->salt : NULL; }

int kways_file_key(const KWays *k, const uint8_t ring[32], uint8_t comp[32]) {
    uint8_t ad[32];
    memcpy(ad, "LordOS file key1", 16);
    memcpy(ad + 16, k->id, 16);
    return crypto_aead_unlock(comp, k->mac, ring, k->nonce, ad, 32, k->ct, 32) ? -1 : 0;
}

int kways_add(KWays *k, const uint8_t ring[32], int type, int flags, const uint8_t *salt, const uint8_t *cred, size_t ncred, const uint8_t secret[32]) {
    uint8_t ad[16 + 3 + 32 + 255 + 16], key[32];
    if (kways_is_both(k)) return -1;                         /* a way that needs only one of the two would undo the others */
    if (k->n >= KWAYS_MAX || type < KW_FIDO2 || type > KW_KEYFILE || ncred > 255 || (type == KW_FIDO2) != (ncred > 0)) return -1;
    KWay *w = &k->w[k->n];
    memset(w, 0, sizeof *w);
    w->type = (uint8_t)type;
    w->flags = (uint8_t)(flags & 1);
    if (salt) memcpy(w->salt, salt, 32);
    else if (vc_random(w->salt, 32)) return -1;
    w->ncred = (uint8_t)ncred;
    if (ncred) memcpy(w->cred, cred, ncred);
    if (vc_random(w->nonce, 24)) return -1;
    kek(w, secret, key);
    crypto_aead_lock(w->ct, w->mac, key, w->nonce, ad, way_ad(k, w, ad), ring, 32);
    sm_wipe(key, sizeof key);
    return k->n++;
}

int kways_del(KWays *k, int i) {
    if (i < 0 || i >= k->n || k->v == 2) return -1;
    memmove(&k->w[i], &k->w[i + 1], sizeof k->w[0] * (size_t)(k->n - i - 1));
    memset(&k->w[--k->n], 0, sizeof k->w[0]);
    return 0;
}

int kways_rotate(KWays *k, uint8_t ring[32], const uint8_t comp[32], const KWKeep *keep, int n) {
    KWays w;
    uint8_t r[32];
    int bad = kways_new(&w, r, comp);
    for (int i = 0; i < n && !bad; i++) bad = kways_add(&w, r, keep[i].type, keep[i].flags, keep[i].salt, keep[i].cred, keep[i].ncred, keep[i].secret) < 0;
    if (!bad) { *k = w; memcpy(ring, r, 32); }
    sm_wipe(r, sizeof r);
    return bad ? -1 : 0;
}

int kways_open(const KWays *k, int i, const uint8_t secret[32], uint8_t ring[32]) {
    uint8_t ad[16 + 3 + 32 + 255 + 16], key[32];
    if (i < 0 || i >= k->n) return -1;
    const KWay *w = &k->w[i];
    kek(w, secret, key);
    int r = crypto_aead_unlock(ring, w->mac, key, w->nonce, ad, way_ad(k, w, ad), w->ct, 32);
    sm_wipe(key, sizeof key);
    return r ? -1 : 0;
}

/* ================= a password and a security key (version 2) ================= */

static void both_of(const KWay *w, Both *t) {
    memset(t, 0, sizeof *t);
    t->pin = w->flags & 1;
    t->change = w->change;
    memcpy(t->pk, w->pk, 32); memcpy(t->eph, w->eph, 32); memcpy(t->check, w->check, 32); memcpy(t->salt, w->salt, 32); memcpy(t->keep, w->keep, 32);
    memcpy(t->cred, w->cred, w->ncred);
    t->cred_len = w->ncred;
}

/* what both.c calls the volume key and the safe's id */
static void both_vk(const uint8_t ring[32], uint8_t vk[64]) {
    static const char l[] = "LordOS vault both 2 check";
    crypto_blake2b_keyed(vk, 64, ring, 32, (const uint8_t *)l, sizeof l);
}
_Static_assert(BOTH_ID == 4 + 32, "BOTH_ID");
static void both_id(const KWays *k, char id[BOTH_ID]) {
    static const char h[] = "0123456789abcdef";
    memcpy(id, "kdbx", 4);
    for (int i = 0; i < 16; i++) { id[4 + 2 * i] = h[k->id[i] >> 4]; id[5 + 2 * i] = h[k->id[i] & 15]; }
}

static size_t pw_put(const KWPw *p, uint8_t o[38]) {
    for (int i = 0; i < 4; i++) o[i] = (uint8_t)(p->kib >> (24 - 8 * i));
    o[4] = p->passes; o[5] = p->lanes;
    memcpy(o + 6, p->salt, 32);
    return 38;
}
static int pw_ok(const KWPw *p) {
    return p->lanes >= 1 && p->lanes <= 8 && p->kib >= 8u * p->lanes && p->kib <= KW_KIB_MAX && p->passes >= 1 && p->passes <= KW_PASSES_MAX && (uint64_t)p->kib * p->passes <= KW_WORK_MAX;
}
int kways_pw_weak(const KWPw *p) { return p->kib < KW_KIB_MIN || (uint64_t)p->kib * p->passes < KW_WORK_MIN; }

#define BOTH_AD (16 + 16 + 38 + BOTH_BLOB_MAX)
static size_t both_ad(const KWays *k, const Both *t, uint8_t ad[BOTH_AD]) {
    size_t n = 32;
    memcpy(ad, "LordOS ring key2", 16);
    memcpy(ad + 16, k->id, 16);
    n += pw_put(&k->pw, ad + n);
    return n + both_write(t, ad + n);
}

/* both.c's answer → the key of the way's wrap */
static void both_kek(const KWay *w, const uint8_t mix[BOTH_PRE + 32], uint8_t key[32]) {
    static const char l[] = "LordOS way both 1";
    uint8_t s[32];
    crypto_blake2b_ctx c;
    crypto_blake2b_init(&c, 32);
    crypto_blake2b_update(&c, (const uint8_t *)l, sizeof l);
    crypto_blake2b_update(&c, mix, BOTH_PRE + 32);
    crypto_blake2b_final(&c, s);
    kek(w, s, key);
    sm_wipe(s, sizeof s);
    sm_wipe(&c, sizeof c);
}

int kways_is_both(const KWays *k) { return k->v == 2; }

int kways_pw_new(KWPw *p, uint32_t kib, uint32_t passes, uint32_t lanes) {
    kib = kib < KW_KIB_MIN ? KW_KIB_MIN : kib > KW_KIB_MAX ? KW_KIB_MAX : kib;
    passes = passes < 1 ? 1 : passes > KW_PASSES_MAX ? KW_PASSES_MAX : passes;
    while (passes < KW_PASSES_MAX && (uint64_t)kib * passes < KW_WORK_MIN) passes++;
    while (passes > 1 && (uint64_t)kib * passes > KW_WORK_MAX) passes--;
    *p = (KWPw){ .kib = kib, .passes = (uint8_t)passes, .lanes = (uint8_t)(lanes < 1 ? 1 : lanes > 8 ? 8 : lanes) };
    return !pw_ok(p) || vc_random(p->salt, 32) ? -1 : 0;
}

int kways_pw_key(const KWPw *p, const char *password, uint8_t pwkey[32]) {
    if (!password || !password[0] || !pw_ok(p)) return -1;
    void *work = sm_alloc((size_t)p->kib * 1024);
    if (!work) return -1;
    crypto_argon2_config cfg = { .algorithm = CRYPTO_ARGON2_ID, .nb_blocks = p->kib, .nb_passes = p->passes, .nb_lanes = p->lanes };
    crypto_argon2_inputs in = { .pass = (const uint8_t *)password, .salt = p->salt, .pass_size = (uint32_t)strlen(password), .salt_size = 32 };
    crypto_argon2(pwkey, 32, work, cfg, in, crypto_argon2_no_extras);
    sm_free(work);
    return 0;
}

int kways_halves(const uint8_t hs[32], KWKeep *g) { return both_halves(hs, g->pk, g->secret) == BOTH_OK ? 0 : -1; }

int kways_answers(const KWays *k, const uint8_t hs[32]) {
    int at = -1;
    KWKeep *g = sm_alloc(sizeof *g);
    if (g && kways_is_both(k) && !kways_halves(hs, g)) for (int i = 0; i < k->n && at < 0; i++) if (vc_equal(k->w[i].pk, g->pk, 32)) at = i;
    sm_free(g);
    return at;
}

int kways_open_both(const KWays *k, int i, const uint8_t hs[32], const uint8_t pwkey[32], uint8_t ring[32]) {
    if (i < 0 || i >= k->n || k->w[i].type != KW_BOTH) return -1;
    const KWay *w = &k->w[i];
    uint8_t ad[BOTH_AD], vk[64], *b = sm_alloc(BOTH_PRE + 32 + 32 + 32);
    char id[BOTH_ID];
    Both t;
    KWKeep *g = sm_alloc(sizeof *g);
    if (!b || !g) { sm_free(b); sm_free(g); return -1; }
    both_of(w, &t);
    int bad = both_unlock(&t, hs, pwkey, 32, b) != BOTH_OK;
    if (!bad) {
        both_kek(w, b, b + BOTH_PRE + 32);
        bad = crypto_aead_unlock(ring, w->mac, b + BOTH_PRE + 32, w->nonce, ad, both_ad(k, &t, ad), w->ct, 32) != 0;
    }
    if (!bad) {                                              /* and that ring key made this token, for this key */
        both_vk(ring, vk);
        both_id(k, id);
        bad = !both_signed(&t, vk, id, 0, k->pw.salt, b + BOTH_PRE + 64) || kways_halves(hs, g) || !vc_equal(b + BOTH_PRE + 64, g->secret, 32);
        sm_wipe(vk, sizeof vk);
        if (bad) sm_wipe(ring, 32);
    }
    sm_free(g);
    sm_free(b);
    return bad ? -1 : 0;
}

int kways_keep(const KWays *k, int i, const uint8_t ring[32], KWKeep *g) {
    uint8_t vk[64];
    char id[BOTH_ID];
    Both t;
    memset(g, 0, sizeof *g);
    if (i < 0 || i >= k->n || k->w[i].type != KW_BOTH) return -1;
    const KWay *w = &k->w[i];
    both_of(w, &t);
    both_vk(ring, vk);
    both_id(k, id);
    int ok = both_signed(&t, vk, id, 0, k->pw.salt, g->secret);
    sm_wipe(vk, sizeof vk);
    if (!ok) return -1;
    g->type = KW_BOTH;
    g->flags = w->flags;
    memcpy(g->salt, w->salt, 32);
    memcpy(g->cred, w->cred, w->ncred);
    g->ncred = w->ncred;
    memcpy(g->pk, w->pk, 32);
    return 0;
}

static int same_key(const KWay *w, const uint8_t *cred, size_t n, const uint8_t pk[32]) { return (w->ncred == n && !memcmp(w->cred, cred, n)) || !memcmp(w->pk, pk, 32); }

int kways_add_both(KWays *k, const uint8_t ring[32], const KWKeep *g, const uint8_t pwkey[32]) {
    uint8_t ad[BOTH_AD], vk[64], *b;
    char id[BOTH_ID];
    Both t;
    if (k->n >= KWAYS_MAX || g->type != KW_BOTH || !g->ncred || !kways_is_both(k) || !pw_ok(&k->pw) || kways_pw_weak(&k->pw)) return -1;
    for (int i = 0; i < k->n; i++) if (same_key(&k->w[i], g->cred, g->ncred, g->pk)) return -1;      /* that key is in already */
    KWay *w = &k->w[k->n];
    memset(w, 0, sizeof *w);
    w->type = KW_BOTH;
    w->flags = (uint8_t)(g->flags & 1);
    w->change = k->change;
    memcpy(w->salt, g->salt, 32);
    memcpy(w->cred, g->cred, g->ncred);
    w->ncred = g->ncred;
    memcpy(w->pk, g->pk, 32);
    both_of(w, &t);
    b = sm_alloc(BOTH_PRE + 32 + 32);
    int bad = !b || vc_random(w->nonce, 24) || both_lock(&t, g->secret, pwkey, 32, b) != BOTH_OK;
    if (!bad) {
        both_vk(ring, vk);
        both_id(k, id);
        bad = both_sign(&t, vk, id, 0, k->pw.salt, g->secret) != BOTH_OK;
        sm_wipe(vk, sizeof vk);
    }
    if (!bad) {
        memcpy(w->eph, t.eph, 32);
        memcpy(w->check, t.check, 32);
        memcpy(w->keep, t.keep, 32);
        both_kek(w, b, b + BOTH_PRE + 32);
        crypto_aead_lock(w->ct, w->mac, b + BOTH_PRE + 32, w->nonce, ad, both_ad(k, &t, ad), ring, 32);
    } else memset(w, 0, sizeof *w);
    sm_free(b);
    return bad ? -1 : k->n++;
}

#ifdef KWAYS_TEST                                          /* the wrap over a ring key that didn't make the token (tests/kways_test.c). Never in what is installed */
int kways_test_wrap(KWays *k, int i, const uint8_t hs[32], const uint8_t pwkey[32], const uint8_t ring[32]) {
    uint8_t ad[BOTH_AD], b[BOTH_PRE + 32 + 32];
    Both t;
    KWay *w = &k->w[i];
    both_of(w, &t);
    if (both_unlock(&t, hs, pwkey, 32, b) != BOTH_OK) return -1;
    both_kek(w, b, b + BOTH_PRE + 32);
    crypto_aead_lock(w->ct, w->mac, b + BOTH_PRE + 32, w->nonce, ad, both_ad(k, &t, ad), ring, 32);
    return 0;
}
/* the token of a way signed again by its ring key, with another a: what the key answers no longer matches it (kways_test_wrap makes its wrap again) */
int kways_test_sign(KWays *k, int i, const uint8_t ring[32], const uint8_t a[32]) {
    uint8_t vk[64];
    char id[BOTH_ID];
    Both t;
    KWay *w = &k->w[i];
    both_of(w, &t);
    both_vk(ring, vk);
    both_id(k, id);
    if (both_sign(&t, vk, id, 0, k->pw.salt, a) != BOTH_OK) return -1;
    memcpy(w->check, t.check, 32);
    memcpy(w->keep, t.keep, 32);
    return 0;
}
#endif
int kways_rotate_both(KWays *k, uint8_t ring[32], const uint8_t comp[32], const KWKeep *keep, int n, const KWPw *pw, const uint8_t pwkey[32]) {
    KWays w;
    uint8_t r[32];
    int bad = n < 1 || kways_new(&w, r, comp);
    if (!bad) { w.v = 2; w.pw = *pw; w.change = k->change + 1; }
    for (int i = 0; i < n && !bad; i++) bad = kways_add_both(&w, r, &keep[i], pwkey) < 0;
    if (!bad) { *k = w; memcpy(ring, r, 32); }
    sm_wipe(r, sizeof r);
    return bad ? -1 : 0;
}

#define PUT(p, l) do { memcpy(o + n, p, l); n += l; } while (0)
static size_t write_both(const KWays *k, uint8_t *o) {
    size_t n = 0;
    if (k->n < 1) return 0;                                  /* there is no such block without a way in */
    o[n++] = 2;
    PUT(k->id, 16); PUT(k->nonce, 24); PUT(k->ct, 32); PUT(k->mac, 16);
    for (int i = 0; i < 8; i++) o[n++] = (uint8_t)(k->change >> (56 - 8 * i));
    n += pw_put(&k->pw, o + n);
    o[n++] = (uint8_t)k->n;
    for (int i = 0; i < k->n; i++) {
        const KWay *w = &k->w[i];
        Both t;
        both_of(w, &t);
        size_t b = both_write(&t, o + n + 2);
        o[n] = (uint8_t)(b >> 8);
        o[n + 1] = (uint8_t)b;
        n += 2 + b;
        PUT(w->nonce, 24); PUT(w->ct, 32); PUT(w->mac, 16);
    }
    return n;
}
#undef PUT

static int parse_both(KWays *k, const uint8_t *p, size_t n) {
    size_t q = 1;
    uint8_t b[8];
    Both t;
    k->v = 2;
#define GET(to, l) do { if (n - q < (size_t)(l)) goto bad; memcpy(to, p + q, l); q += (size_t)(l); } while (0)
    GET(k->id, 16); GET(k->nonce, 24); GET(k->ct, 32); GET(k->mac, 16);
    GET(b, 8);
    for (int i = 0; i < 8; i++) k->change = k->change << 8 | b[i];
    GET(b, 6);
    k->pw.kib = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
    k->pw.passes = b[4];
    k->pw.lanes = b[5];
    GET(k->pw.salt, 32);
    GET(b, 1);
    int c = b[0];
    if (!pw_ok(&k->pw) || c < 1 || c > KWAYS_MAX) goto bad;
    for (int i = 0; i < c; i++) {
        KWay *w = &k->w[i];
        GET(b, 2);
        size_t l = (size_t)b[0] << 8 | b[1];
        if (l > BOTH_HEAD + 255 || n - q < l || both_read(&t, p + q, l) != BOTH_OK || t.change != k->change) goto bad;      /* all of one change */
        q += l;
        for (int o = 0; o < i; o++) if (same_key(&k->w[o], t.cred, t.cred_len, t.pk)) goto bad;
        w->type = KW_BOTH;
        w->flags = (uint8_t)t.pin;
        w->change = t.change;
        memcpy(w->pk, t.pk, 32); memcpy(w->eph, t.eph, 32); memcpy(w->check, t.check, 32); memcpy(w->salt, t.salt, 32); memcpy(w->keep, t.keep, 32);
        memcpy(w->cred, t.cred, t.cred_len);
        w->ncred = (uint8_t)t.cred_len;
        GET(w->nonce, 24); GET(w->ct, 32); GET(w->mac, 16);
        k->n++;
    }
    if (q != n) goto bad;
#undef GET
    return 0;
bad:
    memset(k, 0, sizeof *k);
    return -1;
}

size_t kways_write(const KWays *k, uint8_t o[KWAYS_BYTES]) {
    size_t n = 0;
#define PUT(p, l) do { memcpy(o + n, p, l); n += l; } while (0)
    if (kways_is_both(k)) return write_both(k, o);
    o[n++] = k->v == 3 ? 3 : 1;
    PUT(k->id, 16); PUT(k->nonce, 24); PUT(k->ct, 32); PUT(k->mac, 16);
    if (k->v == 3) PUT(k->salt, 32);
    o[n++] = (uint8_t)k->n;
    for (int i = 0; i < k->n; i++) {
        const KWay *w = &k->w[i];
        o[n++] = w->type;
        o[n++] = w->flags;
        PUT(w->salt, 32);
        o[n++] = w->ncred;
        PUT(w->cred, w->ncred);
        PUT(w->nonce, 24); PUT(w->ct, 32); PUT(w->mac, 16);
    }
#undef PUT
    return n;
}

int kways_parse(KWays *k, const uint8_t *p, size_t n) {
    size_t q = 0;
    memset(k, 0, sizeof *k);
#define GET(to, l) do { if (n - q < (size_t)(l)) goto bad; memcpy(to, p + q, l); q += (size_t)(l); } while (0)
    uint8_t b[3];
    if (!p) return -1;
    GET(b, 1);
    if (b[0] == 2) return parse_both(k, p, n);
    if (b[0] != 1 && b[0] != 3) goto bad;
    k->v = b[0];
    GET(k->id, 16); GET(k->nonce, 24); GET(k->ct, 32); GET(k->mac, 16);
    if (k->v == 3) GET(k->salt, 32);
    GET(b, 1);
    if (b[0] > KWAYS_MAX) goto bad;
    for (int i = 0; i < b[0]; i++) {
        KWay *w = &k->w[i];
        uint8_t h[2];
        GET(h, 2);
        w->type = h[0];
        w->flags = h[1];
        if (w->type < KW_FIDO2 || w->type > KW_KEYFILE || w->flags > 1) goto bad;
        GET(w->salt, 32);
        GET(&w->ncred, 1);
        if ((w->type == KW_FIDO2) != (w->ncred > 0)) goto bad;
        GET(w->cred, w->ncred);
        GET(w->nonce, 24); GET(w->ct, 32); GET(w->mac, 16);
        k->n++;
    }
    if (q != n) goto bad;                                    /* something after it: a later version, or not ours */
#undef GET
    return 0;
bad:
    memset(k, 0, sizeof *k);
    return -1;
}
