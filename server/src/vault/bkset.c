/* bkset.c — the key set of encrypted backups (see bkset.h, which has the rule). Its vectors, tests/bkset_vectors.json, are made by another program. */
#include "bkset.h"
#include "smem.h"
#include "vcrypto.h"
#include "monocypher.h"

#include <string.h>

#ifndef BKS_LOOSE
#define BKS_LOOSE 0        /* 1, tests/bkset_fuzz.c: what isn't written as we write it is read too, so that the fuzzer gets behind that check */
#endif

/* (each with its final zero) */
static const char L_REC[] = "LordOS backup keys 1 recovery", L_MIX[] = "LordOS backup keys 1 mix", L_WRAP[] = "LordOS backup keys 1 wrap",
                  L_CHECK[] = "LordOS backup keys 1 check", L_WAY[] = "LordOS backup keys 1 way", L_SEALED[] = "LordOS backup keys 1 sealed";
static const char *const kinds[] = { "", "password", "key", "both", "recovery" };
static const uint8_t zeros[32];

int (*bks_random)(void *buf, size_t n) = vc_random;

BksInside *bks_inside_new(void) { return sm_alloc(sizeof(BksInside)); }
void bks_free(BkSet *s) { sm_free(s->sealed); s->sealed = NULL; s->nsealed = 0; }

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void up_label(crypto_blake2b_ctx *c, const char *l) { crypto_blake2b_update(c, (const uint8_t *)l, strlen(l) + 1); }

static void up_way(crypto_blake2b_ctx *c, const BksWay *w) {
    const uint8_t head[2] = { w->kind, w->pin }, len[2] = { (uint8_t)(w->ncred >> 8), (uint8_t)w->ncred };
    crypto_blake2b_update(c, head, 2);
    crypto_blake2b_update(c, w->check, 32);
    crypto_blake2b_update(c, w->eph, 32);
    crypto_blake2b_update(c, w->salt, 32);
    crypto_blake2b_update(c, len, 2);
    crypto_blake2b_update(c, w->cred, w->ncred);
}

static void way_hash(const BksWay *w, uint8_t out[32]) {
    crypto_blake2b_ctx c;
    crypto_blake2b_init(&c, 32);
    up_label(&c, L_WAY);
    up_way(&c, w);
    crypto_blake2b_update(&c, w->wrap, BKS_WRAP);
    crypto_blake2b_final(&c, out);
}

static void kek_of(const BkSet *s, const BksWay *w, const uint8_t material[32], uint8_t kek[32]) {
    uint8_t n[4], kdf[25] = { 0 };
    put32(n, s->n);
    if (s->kdf.m_kib) { put32(kdf, s->kdf.m_kib); put32(kdf + 4, s->kdf.t_cost); kdf[8] = (uint8_t)s->kdf.lanes; memcpy(kdf + 9, s->salt, 16); }
    crypto_blake2b_ctx c;
    crypto_blake2b_keyed_init(&c, 32, material, 32);
    up_label(&c, L_WRAP);
    crypto_blake2b_update(&c, s->id, 16);
    crypto_blake2b_update(&c, n, 4);
    crypto_blake2b_update(&c, kdf, sizeof kdf);
    up_way(&c, w);
    crypto_blake2b_final(&c, kek);
    sm_wipe(&c, sizeof c);
}

/* what goes in both_lock's place of the password */
static const uint8_t *x_of(const BksWay *w, const uint8_t *pwk) { return w->kind == BKW_BOTH ? pwk : zeros; }

static void material_of(const uint8_t *locked, uint8_t out[32]) {
    crypto_blake2b_ctx c;
    crypto_blake2b_init(&c, 32);
    up_label(&c, L_MIX);
    crypto_blake2b_update(&c, locked, BOTH_PRE + 32);
    crypto_blake2b_final(&c, out);
    sm_wipe(&c, sizeof c);
}

static int both_code(int r) { return r == BOTH_OK ? BKS_OK : r == BOTH_EANSWER ? BKS_EANSWER : r == BOTH_ENOMEM ? BKS_ENOMEM : r == BOTH_ERANDOM ? BKS_ERANDOM : BKS_EBAD; }

static void check_of(const uint8_t hs[32], uint8_t out[32]) { crypto_blake2b_keyed(out, 32, hs, 32, (const uint8_t *)L_CHECK, sizeof L_CHECK); }

/* the way as both.c takes it: only pk and E are used, for a set has its own checks */
static Both *as_both(const BksWay *w, const uint8_t *pk) {
    Both *b = sm_alloc(sizeof *b);
    if (b) { memcpy(b->pk, pk, 32); memcpy(b->eph, w->eph, 32); }
    return b;
}

int bks_halves(const uint8_t hs[32], uint8_t half[64]) { return both_code(both_halves(hs, half, half + 32)); }

int bks_password(const BkSet *s, const void *pw, size_t n, uint8_t pwk[32]) {
    if (!s->kdf.m_kib || !n || n > BKS_PASS_MAX) return BKS_EINVAL;
    return vf_argon2id(pw, n, s->salt, &s->kdf, pwk) ? BKS_ENOMEM : BKS_OK;
}

int bks_recovery(const char *typed, uint8_t rec[32]) {
    uint8_t v[32];
    if (vf_recovery_secret(typed, v)) return BKS_EWRONG;
    crypto_blake2b_keyed(rec, 32, v, 32, (const uint8_t *)L_REC, sizeof L_REC);
    sm_wipe(v, sizeof v);
    return BKS_OK;
}

int bks_answers(const BkSet *s, int i, const uint8_t hs[32]) {
    uint8_t c[32];
    if (i < 0 || i >= s->nw || s->w[i].kind == BKW_PASSWORD) return 0;
    check_of(hs, c);
    return vc_equal(c, s->w[i].check, 32);
}
int bks_open(const BkSet *s, int i, const uint8_t *pwk, const uint8_t *hs, uint8_t sk[32]) {
    if (i < 0 || i >= s->nw) return BKS_EINVAL;
    const BksWay *w = &s->w[i];
    const int needs_pw = w->kind == BKW_PASSWORD || w->kind == BKW_BOTH, needs_hs = w->kind != BKW_PASSWORD;
    if ((needs_pw && !pwk) || (needs_hs && !hs)) return BKS_EINVAL;
    uint8_t *m = sm_alloc(64), *locked = sm_alloc(BOTH_PRE + 32);
    int r = m && locked ? BKS_OK : BKS_ENOMEM;
    if (!r && needs_hs) {
        uint8_t c[32], half[64];
        check_of(hs, c);
        if (!vc_equal(c, w->check, 32)) r = BKS_EANSWER;
        else r = bks_halves(hs, half);
        Both *b = r ? NULL : as_both(w, half);
        if (!r) r = b ? both_code(both_unlock(b, hs, x_of(w, pwk), 32, locked)) : BKS_ENOMEM;
        if (!r) material_of(locked, m);
        sm_wipe(half, sizeof half);
        sm_free(b);
    } else if (!r) memcpy(m, pwk, 32);
    if (!r) {
        uint8_t nonce[24] = { 0 };
        kek_of(s, w, m, m + 32);
        r = crypto_aead_unlock(sk, w->wrap, m + 32, nonce, NULL, 0, w->wrap + 16, 32) ? BKS_EWRONG : BKS_OK;
    }
    sm_free(locked); sm_free(m);
    return r;
}

/* locks SK in a way whose fields but E and the wrap are in place */
static int lock_way(const BkSet *s, BksWay *w, const uint8_t half[64], const uint8_t *pwk, const uint8_t sk[32]) {
    uint8_t *m = sm_alloc(96), *locked = sm_alloc(BOTH_PRE + 32);       /* the material, the KEK, e */
    int r = m && locked ? BKS_OK : BKS_ENOMEM;
    if (!r && w->kind != BKW_PASSWORD) {
        Both *b = as_both(w, half);
        r = !b ? BKS_ENOMEM : bks_random(m + 64, 32) ? BKS_ERANDOM : both_code(both_lock_with(b, m + 64, half + 32, x_of(w, pwk), 32, locked));
        if (!r) { memcpy(w->eph, b->eph, 32); material_of(locked, m); }
        sm_free(b);
    } else if (!r) memcpy(m, pwk, 32);
    if (!r) {
        uint8_t nonce[24] = { 0 };
        kek_of(s, w, m, m + 32);
        crypto_aead_lock(w->wrap + 16, w->wrap, m + 32, nonce, NULL, 0, sk, 32);
    }
    sm_free(locked); sm_free(m);
    return r;
}

int bks_mode(const BkSet *s) {
    for (int i = 0; i < s->nw; i++) if (s->w[i].kind != BKW_RECOVERY) return s->w[i].kind;
    return 0;
}

/* ---- the file ---- */

static void vb_b64(VjB *b, const char *k, const uint8_t *p, size_t n) {
    char *t = b64_encode(p, n);
    if (!t) { b->oom = 1; return; }
    vb_ks(b, k, t);
    sm_free(t);
}

int bks_write(const BkSet *s, VjB *b) {
    char id[33];
    for (int i = 0; i < 16; i++) { id[2 * i] = "0123456789abcdef"[s->id[i] >> 4]; id[2 * i + 1] = "0123456789abcdef"[s->id[i] & 15]; }
    id[32] = 0;
    vb_init(b);
    vb_open(b, '{');
    vb_ki(b, "lordosBackupKeys", 1);
    vb_ks(b, "set", id);
    vb_ki(b, "n", s->n);
    vb_b64(b, "public", s->pub, 32);
    if (s->kdf.m_kib) {
        vb_key(b, "argon2id"); vb_open(b, '{');
        vb_ki(b, "kib", s->kdf.m_kib); vb_ki(b, "passes", s->kdf.t_cost); vb_b64(b, "salt", s->salt, 16);
        vb_close(b, '}');
    }
    vb_key(b, "ways"); vb_open(b, '[');
    for (int i = 0; i < s->nw; i++) {
        const BksWay *w = &s->w[i];
        vb_sep(b); vb_open(b, '{');
        vb_ks(b, "kind", kinds[w->kind]);
        if (w->kind == BKW_KEY || w->kind == BKW_BOTH) { vb_kb(b, "pin", w->pin); vb_b64(b, "credential", w->cred, w->ncred); vb_b64(b, "salt", w->salt, 32); }
        if (w->kind != BKW_PASSWORD) { vb_b64(b, "check", w->check, 32); vb_b64(b, "eph", w->eph, 32); }
        vb_b64(b, "wrap", w->wrap, BKS_WRAP);
        vb_close(b, '}');
    }
    vb_close(b, ']');
    vb_b64(b, "sealed", s->sealed, s->nsealed);
    vb_close(b, '}');
    vb_raw(b, "\n");
    return b->oom ? BKS_ENOMEM : BKS_OK;
}

/* exactly n bytes, in base64 */
static int get_bytes(const Vj *j, int o, const char *k, uint8_t *out, size_t min, size_t max, size_t *got) {
    int t = vj_get(j, o, k);
    if (vj_type(j, t) != VJ_STR) return -1;
    size_t have = j->t[t].end - j->t[t].start, n = 0;
    if (have > (max + 2) / 3 * 4) return -1;
    uint8_t *p = b64_decode(j->s + j->t[t].start, have, &n);
    int bad = !p || n < min || n > max;
    if (!bad) memcpy(out, p, n);
    if (got) *got = n;
    sm_free(p);
    return bad ? -1 : 0;
}

/* a whole number from lo to hi, or -1 */
static int64_t get_num(const Vj *j, int o, const char *k, int64_t lo, int64_t hi) {
    int t = vj_get(j, o, k);
    if (vj_type(j, t) != VJ_NUM) return -1;
    double v = vj_num(j, t, -1);
    if (!(v >= (double)lo && v <= (double)hi)) return -1;
    int64_t i = (int64_t)v;
    return (double)i == v ? i : -1;
}

static int read_way(const Vj *j, int o, BksWay *w) {
    if (vj_type(j, o) != VJ_OBJ) return -1;
    int k = vj_get(j, o, "kind");
    for (int i = BKW_PASSWORD; i <= BKW_RECOVERY; i++) if (vj_streq(j, k, kinds[i])) w->kind = (uint8_t)i;
    if (!w->kind || get_bytes(j, o, "wrap", w->wrap, BKS_WRAP, BKS_WRAP, NULL)) return -1;
    if (w->kind != BKW_PASSWORD && (get_bytes(j, o, "check", w->check, 32, 32, NULL) || get_bytes(j, o, "eph", w->eph, 32, 32, NULL))) return -1;
    if (w->kind == BKW_KEY || w->kind == BKW_BOTH) {
        size_t n = 0;
        int p = vj_type(j, vj_get(j, o, "pin"));
        if ((p != VJ_TRUE && p != VJ_FALSE) || get_bytes(j, o, "credential", w->cred, 1, BOTH_CRED_MAX, &n) || get_bytes(j, o, "salt", w->salt, 32, 32, NULL)) return -1;
        w->pin = p == VJ_TRUE;
        w->ncred = (uint16_t)n;
    }
    return 0;
}

static int read_set(BkSet *s, const Vj *j) {
    char id[40];
    if (vj_type(j, 0) != VJ_OBJ) return BKS_EBAD;
    int64_t v = get_num(j, 0, "lordosBackupKeys", 1, 1 << 30);
    if (v < 1) return BKS_EBAD;
    if (v > 1) return BKS_ENEWER;
    if (vj_getsbuf(j, 0, "set", id, sizeof id) != 32) return BKS_EBAD;
    for (int i = 0; i < 32; i++) {
        const char *hex = "0123456789abcdef", *p = id[i] ? strchr(hex, id[i]) : NULL;
        if (!p) return BKS_EBAD;
        s->id[i / 2] = (uint8_t)(s->id[i / 2] << 4 | (p - hex));
    }
    int64_t n = get_num(j, 0, "n", 1, BKS_N_MAX);
    if (n < 1 || get_bytes(j, 0, "public", s->pub, 32, 32, NULL)) return BKS_EBAD;
    s->n = (uint32_t)n;
    int k = vj_get(j, 0, "argon2id");
    if (k >= 0) {
        if (vj_type(j, k) != VJ_OBJ) return BKS_EBAD;
        int64_t kib = get_num(j, k, "kib", BKS_KIB_MIN, BKS_KIB_MAX), passes = get_num(j, k, "passes", 1, BKS_PASSES_MAX);
        if (kib < 0 || passes < 0 || (uint64_t)kib * (uint64_t)passes > BKS_WORK_MAX || get_bytes(j, k, "salt", s->salt, 16, 16, NULL)) return BKS_EBAD;
        s->kdf = (VKdf){ (uint32_t)kib, (uint32_t)passes, 1 };
    }
    int a = vj_get(j, 0, "ways");
    if (vj_type(j, a) != VJ_ARR || j->t[a].count < 1 || j->t[a].count > BKS_WAYS) return BKS_EBAD;
    int mode = 0, keys = 0, recs = 0;
    for (int i = 0; i < j->t[a].count; i++) {
        BksWay *w = &s->w[i];
        if (read_way(j, vj_at(j, a, i), w)) return BKS_EBAD;
        s->nw++;
        if (w->kind == BKW_RECOVERY) { recs++; continue; }
        if (mode && (mode != w->kind || mode == BKW_PASSWORD)) return BKS_EBAD;       /* one mode, and one password */
        mode = w->kind;
        keys += w->kind != BKW_PASSWORD;
    }
    if (recs > 1 || keys > BKS_KEYS || (mode == BKW_PASSWORD || mode == BKW_BOTH) != (s->kdf.m_kib != 0)) return BKS_EBAD;
    int t = vj_get(j, 0, "sealed");
    if (vj_type(j, t) != VJ_STR) return BKS_EBAD;
    s->sealed = b64_decode(j->s + j->t[t].start, j->t[t].end - j->t[t].start, &s->nsealed);
    return s->sealed && s->nsealed > 40 ? BKS_OK : BKS_EBAD;
}

int bks_parse(BkSet *s, const char *text, size_t len) {
    Vj j;
    memset(s, 0, sizeof *s);
    if (!len || len > BKS_FILE_MAX || vj_parse(&j, text, len)) return BKS_EBAD;
    int r = read_set(s, &j);
    vj_free(&j);
    if (!r) {
        VjB b;
        r = bks_write(s, &b);
        if (!r && !BKS_LOOSE && (b.n != len || memcmp(b.p, text, len))) r = BKS_EBAD;
        vb_free(&b);
    }
    if (r) { bks_free(s); memset(s, 0, sizeof *s); }
    return r;
}

/* ---- what is inside ---- */

static void sealed_ad(const BkSet *s, uint8_t ad[sizeof L_SEALED + 52]) {
    memcpy(ad, L_SEALED, sizeof L_SEALED);
    memcpy(ad + sizeof L_SEALED, s->id, 16);
    put32(ad + sizeof L_SEALED + 16, s->n);
    memcpy(ad + sizeof L_SEALED + 20, s->pub, 32);
}

static int name_ok(const char *s) {
    size_t n = 0, len = strlen(s);
    for (size_t i = 0; i < len; i++) { uint8_t c = (uint8_t)s[i]; if (c < 0x20 || c == 0x7f) return 0; n += (c & 0xc0) != 0x80; }
    return len <= BKS_NAME * 4 && n <= BKS_NAME;
}

static int inside_write(const BksInside *in, VjB *b) {
    vb_init(b);
    vb_open(b, '{');
    vb_ki(b, "v", 1);
    vb_ks(b, "mode", kinds[in->mode]);
    vb_ki(b, "made", in->made);
    vb_key(b, "ways"); vb_open(b, '[');
    for (int i = 0; i < in->nw; i++) {
        vb_sep(b); vb_open(b, '{');
        vb_b64(b, "hash", in->w[i].hash, 32); vb_b64(b, "half", in->w[i].half, 64); vb_ks(b, "name", in->w[i].name); vb_ki(b, "added", in->w[i].added);
        vb_close(b, '}');
    }
    vb_close(b, ']');
    vb_key(b, "pairs"); vb_open(b, '[');
    for (int i = 0; i < in->np; i++) {
        vb_sep(b); vb_open(b, '{');
        vb_ks(b, "kind", in->p[i].kind == BKP_X25519 ? "x25519" : "lbk1"); vb_b64(b, "key", in->p[i].key, 32); vb_ki(b, "made", in->p[i].made);
        vb_close(b, '}');
    }
    vb_close(b, ']');
    vb_key(b, "signers"); vb_open(b, '[');
    for (int i = 0; i < in->ns; i++) {
        vb_sep(b); vb_open(b, '{');
        vb_b64(b, "key", in->s[i].pub, 32); vb_ks(b, "name", in->s[i].name); vb_ki(b, "added", in->s[i].added);
        vb_close(b, '}');
    }
    vb_close(b, ']');
    vb_close(b, '}');
    return b->oom ? BKS_ENOMEM : BKS_OK;
}

#define WHEN_MAX 9007199254740991ll

/* a name, into BKS_NAME * 4 + 1 bytes */
static int get_name(const Vj *j, int o, char *out) {
    int t = vj_get(j, o, "name");
    if (vj_type(j, t) != VJ_STR || j->t[t].end - j->t[t].start > BKS_NAME * 12) return -1;
    char *s = vj_str(j, t);
    int bad = !s || !name_ok(s);
    if (!bad) memcpy(out, s, strlen(s) + 1);
    sm_free(s);
    return bad ? -1 : 0;
}

static int inside_read(BksInside *in, const Vj *j) {
    if (vj_type(j, 0) != VJ_OBJ) return BKS_EBAD;
    int64_t v = get_num(j, 0, "v", 1, 1 << 30);
    if (v != 1) return v > 1 ? BKS_ENEWER : BKS_EBAD;
    int m = vj_get(j, 0, "mode");
    for (int i = BKW_PASSWORD; i <= BKW_BOTH; i++) if (vj_streq(j, m, kinds[i])) in->mode = i;
    in->made = get_num(j, 0, "made", 0, WHEN_MAX);
    int a = vj_get(j, 0, "ways"), p = vj_get(j, 0, "pairs"), g = vj_get(j, 0, "signers");
    if (!in->mode || in->made < 0 || vj_type(j, a) != VJ_ARR || vj_type(j, p) != VJ_ARR || j->t[a].count < 2 || j->t[a].count > BKS_WAYS || j->t[p].count < 1 || j->t[p].count > BKS_PAIRS)
        return BKS_EBAD;
    if (vj_type(j, g) != VJ_ARR || j->t[g].count > BKS_SIGNERS) return BKS_EBAD;
    for (int i = 0, o = a + 1; i < j->t[a].count; i++, o = j->t[o].next) {
        if (vj_type(j, o) != VJ_OBJ || get_name(j, o, in->w[i].name) || get_bytes(j, o, "hash", in->w[i].hash, 32, 32, NULL) || get_bytes(j, o, "half", in->w[i].half, 64, 64, NULL)) return BKS_EBAD;
        if ((in->w[i].added = get_num(j, o, "added", 0, WHEN_MAX)) < 0) return BKS_EBAD;
        in->nw++;
    }
    for (int i = 0, o = p + 1; i < j->t[p].count; i++, o = j->t[o].next) {
        BksPair *q = &in->p[i];
        if (vj_type(j, o) != VJ_OBJ) return BKS_EBAD;
        int t = vj_get(j, o, "kind");
        q->kind = vj_streq(j, t, "x25519") ? BKP_X25519 : vj_streq(j, t, "lbk1") ? BKP_LBK1 : 0;
        q->made = get_num(j, o, "made", 0, WHEN_MAX);
        if (!q->kind || q->made < 0 || get_bytes(j, o, "key", q->key, 32, 32, NULL)) return BKS_EBAD;
        in->np++;
    }
    for (int i = 0, o = g + 1; i < j->t[g].count; i++, o = j->t[o].next) {
        if (vj_type(j, o) != VJ_OBJ || get_name(j, o, in->s[i].name) || get_bytes(j, o, "key", in->s[i].pub, 32, 32, NULL)) return BKS_EBAD;
        if ((in->s[i].added = get_num(j, o, "added", 0, WHEN_MAX)) < 0) return BKS_EBAD;
        in->ns++;
    }
    return BKS_OK;
}

/* today's pair, or NULL */
static const BksPair *today(const BksPair *p, int n) { while (n-- > 0) if (p[n].kind == BKP_X25519) return &p[n]; return NULL; }

static int is_half(const BksPair *p, const uint8_t pub[32]) {
    uint8_t q[32];
    if (p->kind != BKP_X25519) return 0;
    crypto_x25519_public_key(q, p->key);
    return vc_equal(q, pub, 32);
}

int bks_inside(const BkSet *s, const uint8_t sk[32], BksInside *in) {
    memset(in, 0, sizeof *in);
    const size_t n = s->nsealed < 40 ? 0 : s->nsealed - 40;
    uint8_t ad[sizeof L_SEALED + 52], h[32];
    if (!n) return BKS_EBAD;
    char *t = sm_alloc(n + 1);
    if (!t) return BKS_ENOMEM;
    sealed_ad(s, ad);
    int r = crypto_aead_unlock((uint8_t *)t, s->sealed + 24, sk, s->sealed, ad, sizeof ad, s->sealed + 40, n) ? BKS_EBAD : BKS_OK;
    Vj j;
    if (!r && vj_parse(&j, t, n)) r = BKS_EBAD;
    else if (!r) {
        r = inside_read(in, &j);
        vj_free(&j);
        VjB b;
        if (!r) {
            r = inside_write(in, &b);
            if (!r && !BKS_LOOSE && (b.n != n || memcmp(b.p, t, n))) r = BKS_EBAD;
            vb_free(&b);
        }
    }
    sm_free(t);
    const BksPair *now = r ? NULL : today(in->p, in->np);
    if (!r && (!now || !is_half(now, s->pub))) r = BKS_EBAD;
    if (r) { sm_wipe(in, sizeof *in); return r; }
    uint32_t used = 0;
    for (int i = 0; i < s->nw; i++) {
        int at = -1;
        way_hash(&s->w[i], h);
        for (int k = 0; k < in->nw && at < 0; k++) if (!(used >> k & 1) && !memcmp(h, in->w[k].hash, 32)) at = k;
        in->at[i] = (signed char)at;
        if (at < 0) in->odd |= 1u << i; else used |= 1u << at;
    }
    for (int k = 0; k < in->nw; k++) in->missing += !(used >> k & 1);
    return BKS_OK;
}

int bks_ours(const BksInside *in, const uint8_t pub[32]) {
    int yes = 0;
    for (int i = 0; i < in->np; i++) yes |= is_half(&in->p[i], pub);
    return yes;
}

/* ---- a new number ---- */

static int plan_ok(const BksPlan *p) {
    const int pw = p->mode == BKW_PASSWORD || p->mode == BKW_BOTH;
    int recs = 0, keys = 0;
    if (p->mode < BKW_PASSWORD || p->mode > BKW_BOTH || !p->n || p->n > BKS_N_MAX || p->nw < 1 || p->nw > BKS_KEYS + 1 || p->np < 0 || p->np > BKS_PAIRS || p->ns < 0 || p->ns > BKS_SIGNERS || p->now < 0) return 0;
    for (int i = 0; i < p->ns; i++) if (!name_ok(p->s[i].name) || p->s[i].added < 0) return 0;
    if (pw != (p->npw > 0) || p->npw > BKS_PASS_MAX || (pw && (p->kdf.m_kib < BKS_KIB_MIN || p->kdf.m_kib > BKS_KIB_MAX || !p->kdf.t_cost || p->kdf.t_cost > BKS_PASSES_MAX ||
        (uint64_t)p->kdf.m_kib * p->kdf.t_cost > BKS_WORK_MAX))) return 0;
    for (int i = 0; i < p->nw; i++) {
        const BksNewWay *w = &p->w[i];
        if (w->kind == BKW_RECOVERY) { recs++; continue; }
        if (w->kind != p->mode || w->kind == BKW_PASSWORD || !w->ncred || w->ncred > BOTH_CRED_MAX || !w->cred || !w->name || !name_ok(w->name) || w->added < 0) return 0;
        keys++;
    }
    return recs == 1 && (p->mode == BKW_PASSWORD ? !keys : keys >= 1);
}

int bks_make(const BksPlan *p, BkSet *s, BksInside *in) {
    memset(s, 0, sizeof *s);
    memset(in, 0, sizeof *in);
    if (!plan_ok(p)) return BKS_EINVAL;
    uint8_t *k = sm_alloc(96), ad[sizeof L_SEALED + 52];       /* SK, pwk, SK again */
    BksInside *again = bks_inside_new();
    VjB b = { 0 };
    int r = k && again ? BKS_OK : BKS_ENOMEM;
    const uint8_t *pwk = k ? k + 32 : NULL;
    memcpy(s->id, p->id, 16);
    s->n = p->n;
    in->mode = p->mode;
    in->made = p->now;
    if (!r && bks_random(k, 32)) r = BKS_ERANDOM;
    if (p->ns) memcpy(in->s, p->s, sizeof *p->s * (size_t)p->ns);
    in->ns = p->ns;
    /* the keys of backups */
    if (!r) {
        if (p->np) memcpy(in->p, p->p, sizeof *p->p * (size_t)p->np);
        in->np = p->np;
        if (p->fresh || !today(in->p, in->np)) {
            if (in->np == BKS_PAIRS) r = BKS_EFULL;
            else {
                BksPair *q = &in->p[in->np++];
                q->kind = BKP_X25519; q->made = p->now;
                if (bks_random(q->key, 32)) r = BKS_ERANDOM;
            }
        }
    }
    if (!r) crypto_x25519_public_key(s->pub, today(in->p, in->np)->key);
    /* the password */
    if (!r && p->npw) {
        s->kdf = p->kdf; s->kdf.lanes = 1;
        r = bks_random(s->salt, 16) ? BKS_ERANDOM : bks_password(s, p->pw, p->npw, k + 32);
        if (!r && p->mode == BKW_PASSWORD) { BksWay *w = &s->w[s->nw++]; w->kind = BKW_PASSWORD; }
    }
    /* the others */
    for (int i = 0; i < p->nw && !r; i++) {
        const BksNewWay *f = &p->w[i];
        BksWay *w = &s->w[s->nw];
        w->kind = (uint8_t)f->kind;
        memcpy(in->w[s->nw].half, f->half, 64);
        memcpy(w->check, f->check, 32);
        if (f->hs) check_of(f->hs, w->check);
        if (f->kind != BKW_RECOVERY) {
            w->pin = f->pin != 0;
            memcpy(w->salt, f->salt, 32);
            memcpy(w->cred, f->cred, f->ncred);
            w->ncred = (uint16_t)f->ncred;
            memcpy(in->w[s->nw].name, f->name, strlen(f->name) + 1);
        }
        in->w[s->nw].added = f->added;
        s->nw++;
    }
    for (int i = 0; i < s->nw && !r; i++) { r = lock_way(s, &s->w[i], in->w[i].half, pwk, k); if (!r) way_hash(&s->w[i], in->w[i].hash); }
    in->nw = s->nw;
    if (!r && p->mode == BKW_PASSWORD) in->w[0].added = p->now;
    if (!r) r = inside_write(in, &b);
    if (!r) {
        s->nsealed = b.n + 40;
        s->sealed = sm_alloc(s->nsealed);
        if (!s->sealed) r = BKS_ENOMEM;
        else if (bks_random(s->sealed, 24)) r = BKS_ERANDOM;
        else { sealed_ad(s, ad); crypto_aead_lock(s->sealed + 40, s->sealed + 24, k, s->sealed, ad, sizeof ad, (const uint8_t *)b.p, b.n); }
    }
    vb_free(&b);
    /* and it opens: read as a file is, by the password and by every answer that is at hand */
    if (!r) {
        r = bks_write(s, &b);
        BkSet f;
        if (!r) r = b.n > BKS_FILE_MAX ? BKS_EFULL : bks_parse(&f, b.p, b.n);
        if (!r) {
            for (int i = 0; i < f.nw && !r; i++) {
                const uint8_t *hs = f.w[i].kind == BKW_PASSWORD ? NULL : p->w[i - (p->mode == BKW_PASSWORD)].hs;
                if (f.w[i].kind != BKW_PASSWORD && !hs) continue;
                sm_wipe(k + 64, 32);
                r = bks_open(&f, i, pwk, hs, k + 64);
                if (!r) r = bks_inside(&f, k + 64, again);
                if (!r && (again->odd || again->missing || again->np != in->np || again->ns != in->ns)) r = BKS_EBAD;
            }
            bks_free(&f);
        }
        vb_free(&b);
    }
    sm_free(again); sm_free(k);
    if (r) { bks_free(s); memset(s, 0, sizeof *s); sm_wipe(in, sizeof *in); }
    return r;
}
