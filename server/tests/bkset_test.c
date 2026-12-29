/* bkset_test.c — the key set of encrypted backups (src/vault/bkset.c): the vectors another program made, in both directions; every way in and
 * every half of one; every byte of a file changed; ways moved, put back, taken off and forged; new numbers for keys that aren't there; no memory
 * at every step. Under ASan and UBSan, with the arena over malloc. */
#include "vault/bkset.h"
#include "vault/smem.h"
#include "vault/vcrypto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern long sm_test_fail;
static int fails, total;
static void check_(int ok, const char *what, int line) { total++; if (!ok) { fails++; printf("FAIL line %d: %s\n", line, what); } }
#define ok(c, w) check_(!!(c), w, __LINE__)

static size_t unhex(const char *s, uint8_t *out, size_t max) {
    size_t n = 0;
    for (; s[0] && s[1] && n < max; s += 2) { unsigned v; sscanf(s, "%2x", &v); out[n++] = (uint8_t)v; }
    return n;
}

/* ---- the vectors ---- */
static uint8_t stream[4096]; static size_t nstream, at;
static int from_stream(void *b, size_t n) { if (at + n > nstream) return -1; memcpy(b, stream + at, n); at += n; return 0; }

static void vectors(void) {
    FILE *f = fopen("tests/bkset_vectors.json", "r");
    if (!f) { ok(0, "tests/bkset_vectors.json"); return; }
    static char text[1 << 20];
    size_t len = fread(text, 1, sizeof text, f);
    fclose(f);
    Vj j;
    if (vj_parse(&j, text, len)) { ok(0, "vectors: JSON"); return; }
    int sets = vj_get(&j, 0, "sets");
    ok(j.t[sets].count == 5, "five sets");
    for (int i = 0; i < j.t[sets].count; i++) {
        int o = vj_at(&j, sets, i);
        static char hex[8192];
        static uint8_t pw[BKS_PASS_MAX], cred[BKS_KEYS][BOTH_CRED_MAX], hs[BKS_KEYS][32], rec[32], want[32], sk[32];
        static BksPair pairs[BKS_PAIRS];
        static char names[BKS_KEYS][300];
        BksNewWay w[BKS_KEYS + 1];
        memset(w, 0, sizeof w);
        BksPlan p = { 0 };
        vj_getsbuf(&j, o, "set", hex, sizeof hex); unhex(hex, p.id, 16);
        vj_getsbuf(&j, o, "random", hex, sizeof hex); nstream = unhex(hex, stream, sizeof stream); at = 0;
        vj_getsbuf(&j, o, "password", hex, sizeof hex); p.pw = pw; p.npw = unhex(hex, pw, sizeof pw);
        char *mode = vj_gets(&j, o, "mode"), *file = vj_gets(&j, o, "file"), *paper = vj_gets(&j, o, "recovery");
        p.mode = !strcmp(mode, "password") ? BKW_PASSWORD : !strcmp(mode, "key") ? BKW_KEY : BKW_BOTH;
        p.n = (uint32_t)vj_getn(&j, o, "n", 0); p.now = (int64_t)vj_getn(&j, o, "now", 0); p.fresh = (int)vj_getn(&j, o, "fresh", 0);
        p.kdf = (VKdf){ (uint32_t)vj_getn(&j, o, "kib", 0), (uint32_t)vj_getn(&j, o, "passes", 0), 1 };
        int ks = vj_get(&j, o, "keys"), es = vj_get(&j, o, "earlier");
        for (int k = 0; k < j.t[ks].count; k++) {
            int q = vj_at(&j, ks, k);
            vj_getsbuf(&j, q, "hs", hex, sizeof hex); unhex(hex, hs[k], 32);
            vj_getsbuf(&j, q, "salt", hex, sizeof hex); unhex(hex, w[k].salt, 32);
            vj_getsbuf(&j, q, "credential", hex, sizeof hex); w[k].ncred = unhex(hex, cred[k], BOTH_CRED_MAX); w[k].cred = cred[k];
            vj_getsbuf(&j, q, "name", names[k], sizeof names[k]); w[k].name = names[k];
            w[k].kind = p.mode; w[k].pin = (int)vj_getn(&j, q, "pin", 0); w[k].added = (int64_t)vj_getn(&j, q, "added", 0); w[k].hs = hs[k];
            bks_halves(hs[k], w[k].half);
            p.nw++;
        }
        for (int k = 0; k < j.t[es].count; k++) {
            int q = vj_at(&j, es, k), t = vj_get(&j, q, "key");
            size_t n; uint8_t *b = b64_decode(j.s + j.t[t].start, j.t[t].end - j.t[t].start, &n);
            memcpy(pairs[k].key, b, 32); sm_free(b);
            pairs[k].kind = vj_streq(&j, vj_get(&j, q, "kind"), "lbk1") ? BKP_LBK1 : BKP_X25519; pairs[k].made = (int64_t)vj_getn(&j, q, "made", 0);
        }
        static BksSigner signers[BKS_SIGNERS];
        int gs = vj_get(&j, o, "signers");
        for (int k = 0; k < j.t[gs].count; k++) {
            int q = vj_at(&j, gs, k), t = vj_get(&j, q, "key");
            size_t n; uint8_t *b = b64_decode(j.s + j.t[t].start, j.t[t].end - j.t[t].start, &n);
            memcpy(signers[k].pub, b, 32); sm_free(b);
            vj_getsbuf(&j, q, "name", signers[k].name, sizeof signers[k].name); signers[k].added = (int64_t)vj_getn(&j, q, "added", 0);
        }
        p.s = signers; p.ns = j.t[gs].count;
        p.p = pairs; p.np = j.t[es].count; p.w = w;
        ok(!bks_recovery(paper, rec), "the recovery key is read");
        vj_getsbuf(&j, o, "rec", hex, sizeof hex); unhex(hex, want, 32);
        ok(!memcmp(rec, want, 32), "and it is what it should be");
        w[p.nw] = (BksNewWay){ .kind = BKW_RECOVERY, .added = p.now - 1, .hs = rec }; bks_halves(rec, w[p.nw].half); p.nw++;
        /* made here with the same random bytes, it is the same file, byte by byte */
        BkSet s, r;
        BksInside *in = bks_inside_new();
        bks_random = from_stream;
        ok(!bks_make(&p, &s, in), "made");
        ok(at == nstream, "with all the random bytes, and no more");
        bks_random = vc_random;
        VjB b;
        ok(!bks_write(&s, &b) && b.n == strlen(file) && !memcmp(b.p, file, b.n), "the same file");
        vb_free(&b); bks_free(&s);
        /* and theirs opens here */
        ok(!bks_parse(&r, file, strlen(file)) && bks_mode(&r) == p.mode, "read");
        uint8_t pwk[32];
        if (p.npw) { ok(!bks_password(&r, pw, p.npw, pwk), "pwk"); vj_getsbuf(&j, o, "pwk", hex, sizeof hex); unhex(hex, want, 32); ok(!memcmp(pwk, want, 32), "the same pwk"); }
        vj_getsbuf(&j, o, "sk", hex, sizeof hex); unhex(hex, want, 32);
        for (int k = 0; k < r.nw; k++) {
            const uint8_t *a = r.w[k].kind == BKW_PASSWORD ? NULL : r.w[k].kind == BKW_RECOVERY ? rec : hs[k];
            memset(sk, 0, 32);
            ok(!bks_open(&r, k, pwk, a, sk) && !memcmp(sk, want, 32), "each way gives the same key");
        }
        ok(!bks_inside(&r, sk, in) && !in->odd && !in->missing && in->np == p.np + p.fresh && in->ns == p.ns && in->mode == p.mode, "what is inside");
        for (int k = 0; k < p.nw - 1; k++) ok(!strcmp(in->w[k + (p.mode == BKW_PASSWORD)].name, names[k]), "the names");
        bks_free(&r); sm_free(in); sm_free(mode); sm_free(file); sm_free(paper);
    }
    vj_free(&j);
}

/* ---- a set to play with ---- */
#define FAST { BKS_KIB_MIN, 1, 1 }
typedef struct { BkSet s; BksInside *in; } Made;
static uint8_t HS[4][32] = { { 1 }, { 2 }, { 3 }, { 4 } }, REC[32], REC2[32];
static const uint8_t CRED[64] = { 9 };
static char PAPER[48] = "ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH", PAPER2[48] = "ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGJ";

static BksNewWay key_way(int mode, int i, int with) {
    BksNewWay w = { .kind = mode, .pin = i & 1, .cred = CRED, .ncred = 48 + (size_t)i, .name = "Llave", .added = 5, .hs = with ? HS[i] : NULL };
    bks_halves(HS[i], w.half); w.salt[0] = (uint8_t)i;
    return w;
}
static BksNewWay rec_way(const uint8_t *rec, int with) { BksNewWay w = { .kind = BKW_RECOVERY, .added = 5, .hs = with ? rec : NULL }; bks_halves(rec, w.half); return w; }

/* way i of a set that was opened, for a new number of it, without its key */
static BksNewWay stays(const Made *m, int mode, int i) {
    const BksWay *f = &m->s.w[i];
    BksNewWay w = { .kind = f->kind == BKW_RECOVERY ? BKW_RECOVERY : mode, .pin = f->pin, .cred = f->cred, .ncred = f->ncred, .name = m->in->w[i].name, .added = m->in->w[i].added };
    memcpy(w.half, m->in->w[i].half, 64); memcpy(w.check, f->check, 32); memcpy(w.salt, f->salt, 32);
    return w;
}
static int make(Made *m, int mode, uint32_t n, const char *pw, const BksNewWay *w, int nw, const BksInside *from, int fresh) {
    BksPlan p = { .id = { 7 }, .n = n, .mode = mode, .pw = pw, .npw = pw ? strlen(pw) : 0, .kdf = FAST, .w = w, .nw = nw, .p = from ? from->p : NULL, .np = from ? from->np : 0, .fresh = fresh, .now = 10 };
    m->in = bks_inside_new();
    return bks_make(&p, &m->s, m->in);
}
static void drop(Made *m) { bks_free(&m->s); sm_free(m->in); m->in = NULL; }

/* 1: that opens the set, whatever the way */
static int opens(const BkSet *s, const char *pw, const uint8_t *hs, BksInside *in) {
    uint8_t pwk[32], sk[32];
    int has = pw && s->kdf.m_kib && !bks_password(s, pw, strlen(pw), pwk), yes = 0;
    for (int i = 0; i < s->nw && !yes; i++) yes = !bks_open(s, i, has ? pwk : NULL, hs, sk) && !bks_inside(s, sk, in);
    return yes;
}

static void ways(void) {
    BksInside *in = bks_inside_new();
    Made m;
    BksNewWay w[4] = { key_way(BKW_BOTH, 0, 1), key_way(BKW_BOTH, 1, 1), rec_way(REC, 1) };
    ok(!make(&m, BKW_BOTH, 1, "secreto", w, 3, NULL, 1), "both, two keys");
    ok(opens(&m.s, "secreto", HS[0], in) && opens(&m.s, "secreto", HS[1], in), "either key with the password");
    ok(opens(&m.s, NULL, REC, in), "the recovery key alone");
    ok(!opens(&m.s, "secreto", NULL, in), "not the password alone");
    ok(!opens(&m.s, NULL, HS[0], in), "not a key alone");
    ok(!opens(&m.s, "secreta", HS[0], in) && !opens(&m.s, "secreto", HS[2], in), "nor another password, or another key");
    ok(!opens(&m.s, "secreto", REC2, in), "nor another recovery key");
    /* which one was wrong */
    uint8_t pwk[32], bad[32], sk[32];
    bks_password(&m.s, "secreto", 7, pwk); bks_password(&m.s, "secreta", 7, bad);
    ok(bks_open(&m.s, 0, bad, HS[2], sk) == BKS_EANSWER && bks_open(&m.s, 0, pwk, HS[2], sk) == BKS_EANSWER, "another key says so, and nothing of the password");
    ok(bks_open(&m.s, 0, bad, HS[0], sk) == BKS_EWRONG, "with the key, a wrong password is told");
    ok(bks_open(&m.s, 0, pwk, NULL, sk) == BKS_EINVAL && bks_open(&m.s, 0, NULL, HS[0], sk) == BKS_EINVAL && bks_open(&m.s, 9, pwk, HS[0], sk) == BKS_EINVAL, "half of it isn't tried");
    /* key alone and password alone */
    Made k, q;
    BksNewWay a[2] = { key_way(BKW_KEY, 0, 1), rec_way(REC, 1) };
    ok(!make(&k, BKW_KEY, 1, NULL, a, 2, NULL, 1) && opens(&k.s, NULL, HS[0], in) && opens(&k.s, NULL, REC, in) && !opens(&k.s, "secreto", HS[1], in), "a key alone");
    ok(!make(&q, BKW_PASSWORD, 1, "secreto", &a[1], 1, NULL, 1) && opens(&q.s, "secreto", NULL, in) && opens(&q.s, NULL, REC, in) && !opens(&q.s, "Secreto", NULL, in), "a password alone");
    drop(&k); drop(&q);
    /* what no set may be */
    ok(make(&q, BKW_PASSWORD, 1, "x", NULL, 0, NULL, 1) == BKS_EINVAL, "never without a recovery key"); drop(&q);
    ok(make(&q, BKW_KEY, 1, NULL, &a[1], 1, NULL, 1) == BKS_EINVAL, "never 'key' without a key"); drop(&q);
    ok(make(&q, BKW_BOTH, 1, NULL, w, 3, NULL, 1) == BKS_EINVAL, "never 'both' without a password"); drop(&q);
    ok(make(&q, BKW_BOTH, 1, "x", a, 2, NULL, 1) == BKS_EINVAL, "never a key alone beside both"); drop(&q);
    BksNewWay lie = key_way(BKW_KEY, 0, 1); lie.hs = HS[1];
    BksNewWay l[2] = { lie, rec_way(REC, 1) };
    ok(make(&q, BKW_KEY, 1, NULL, l, 2, NULL, 1) == BKS_EWRONG, "a public half that isn't that key's is noticed before anything is given"); drop(&q);
    drop(&m); sm_free(in);
}

/* a new number, with a spare key that isn't there: only its public half */
static void changes(void) {
    BksInside *in = bks_inside_new(), *old = bks_inside_new();
    Made a, b, c;
    BksNewWay w[3] = { key_way(BKW_BOTH, 0, 1), key_way(BKW_BOTH, 1, 1), rec_way(REC, 1) };
    ok(!make(&a, BKW_BOTH, 1, "una", w, 3, NULL, 1), "the first");
    BksNewWay x[2] = { stays(&a, BKW_BOTH, 1), rec_way(REC2, 1) };       /* key 0 is lost; the password and the recovery key change; key 1 is in a drawer */
    ok(!make(&b, BKW_BOTH, 2, "dos", x, 2, a.in, 1), "the second");
    ok(opens(&b.s, "dos", HS[1], in) && in->np == 2 && !memcmp(in->p[0].key, a.in->p[0].key, 32), "the spare opens it, with the key of the backups of before");
    ok(!opens(&b.s, "dos", HS[0], in) && !opens(&b.s, "una", HS[1], in) && !opens(&b.s, NULL, REC, in), "the lost key, the old password and the old recovery key don't");
    ok(opens(&a.s, NULL, REC, old) && old->np == 1, "the old file and the old recovery key still open the backups of before, as is said");
    ok(!bks_ours(old, b.s.pub) && bks_ours(b.in, a.s.pub) && bks_ours(b.in, b.s.pub), "and not the ones made after");
    /* what the old one gives doesn't open the new one */
    uint8_t sk[32];
    ok(!bks_open(&a.s, 2, NULL, REC, sk) && bks_inside(&b.s, sk, in) == BKS_EBAD, "nor does the old key of the set");
    /* key alone: the same public half, so the spare follows also from one mode to the other */
    BksNewWay y[2] = { stays(&b, BKW_KEY, 0), stays(&b, BKW_KEY, 1) };
    ok(!make(&c, BKW_KEY, 3, NULL, y, 2, b.in, 0) && opens(&c.s, NULL, HS[1], in) && opens(&c.s, NULL, REC2, in) && in->np == 2 && !memcmp(c.s.pub, b.s.pub, 32), "both to key alone, with nothing at hand");
    drop(&a); drop(&b); drop(&c); sm_free(in); sm_free(old);
}

/* what somebody who can write on the disk may try (both-review: S1, S4, S6 and "a forged safe") */
static void hostile(void) {
    BksInside *in = bks_inside_new();
    Made a, b, evil;
    BksNewWay w[3] = { key_way(BKW_BOTH, 0, 1), key_way(BKW_BOTH, 1, 1), rec_way(REC, 1) }, x[2] = { key_way(BKW_BOTH, 1, 1), rec_way(REC, 1) };
    make(&a, BKW_BOTH, 1, "una", w, 3, NULL, 1);
    make(&b, BKW_BOTH, 2, "una", x, 2, a.in, 1);
    /* a removed way put back: it opens nothing, and it is told */
    BkSet t = b.s; t.w[2] = a.s.w[0]; t.nw = 3;
    ok(!opens(&t, "una", HS[0], in), "a removed key put back doesn't open");
    ok(opens(&t, "una", HS[1], in) && in->odd == 4 && !in->missing, "the others do, and it is told");
    /* one in another's place */
    t = b.s; t.w[0] = a.s.w[1];
    ok(!opens(&t, "una", HS[1], in) && opens(&t, NULL, REC, in) && in->odd == 1 && in->missing == 1, "the old way of a key that stays: only the recovery key, and it is told");
    /* one taken off */
    t = a.s; t.w[1] = t.w[2]; t.nw = 2;
    ok(opens(&t, NULL, REC, in) && in->missing == 1 && !in->odd && in->mode == BKW_BOTH, "one taken off is told, and that it was 'both' too");
    t = a.s; t.w[0] = t.w[2]; t.nw = 1; memset(&t.kdf, 0, sizeof t.kdf);
    ok(!opens(&t, NULL, REC, in), "without the kdf it was made with no way opens");
    /* the number, the set, the public key, the PIN */
    t = a.s; t.n = 2; ok(!opens(&t, NULL, REC, in) && !opens(&t, "una", HS[0], in), "another number");
    t = a.s; t.id[3] ^= 1; ok(!opens(&t, NULL, REC, in), "another set");
    t = a.s; t.pub[0] ^= 1; ok(!opens(&t, NULL, REC, in), "another public key to seal to");
    t = a.s; t.w[0].pin ^= 1; ok(!opens(&t, "una", HS[0], in), "without asking for the PIN");
    /* a whole set made by somebody who has only the file, with all that can be taken from it: no way of the person's opens it */
    BksNewWay g[2] = { stays(&a, BKW_KEY, 0), stays(&a, BKW_KEY, 2) };
    memcpy(g[0].half, a.s.w[0].eph, 32); memcpy(g[1].half, a.s.w[2].eph, 32); memset(g[0].half + 32, 0, 32); memset(g[1].half + 32, 0, 32);
    ok(!make(&evil, BKW_KEY, 9, NULL, g, 2, NULL, 1) && !opens(&evil.s, NULL, HS[0], in) && !opens(&evil.s, NULL, REC, in), "a forged set doesn't open with the person's key, nor with the recovery key");
    drop(&evil);
    { VjB b; bks_write(&a.s, &b); int seen = 0;
      for (int i = 0; i < 6; i++) { char *t = b64_encode(a.in->w[i / 2].half + i % 2 * 32, 32); for (size_t q = 0; q + 44 <= b.n; q++) seen += !memcmp(b.p + q, t, 44); sm_free(t); }
      vb_free(&b); ok(!seen, "no half of a way is in the open"); }
    /* the same by somebody who also knows the password, and never had the security key nor the recovery key: with both together it isn't enough, on a computer that has nothing to compare with either */
    g[0].kind = BKW_BOTH;
    for (int w = 0; w < 3; w++) {           /* the halves that they can make up: none, the right public one without the secret one, and another key's */
        if (w == 1) { memcpy(g[0].half, a.in->w[0].half, 32); memcpy(g[1].half, a.in->w[2].half, 32); }
        if (w == 2) { bks_halves(HS[2], g[0].half); bks_halves(HS[2], g[1].half); }
        ok(!make(&evil, BKW_BOTH, 9, "una", g, 2, NULL, 1) && !opens(&evil.s, "una", HS[0], in) && !opens(&evil.s, NULL, REC, in), "forged with the password and without the key: it doesn't open with both");
        drop(&evil);
    }
    /* made by who could open it once: it opens, and it isn't ours */
    BksNewWay f[2] = { stays(&a, BKW_KEY, 0), stays(&a, BKW_KEY, 2) };
    ok(!make(&evil, BKW_KEY, 9, NULL, f, 2, NULL, 1) && opens(&evil.s, NULL, HS[0], in), "one made by who could open it once opens");
    ok(!bks_ours(in, a.s.pub) && bks_ours(a.in, a.s.pub) && bks_ours(b.in, a.s.pub), "and is told from a later one of ours");
    drop(&a); drop(&b); drop(&evil); sm_free(in);
}

/* every byte changed, every length: never read as something else than what it was, never a fault */
static void bytes(void) {
    BksInside *in = bks_inside_new();
    Made m;
    BksNewWay w[2] = { key_way(BKW_KEY, 0, 1), rec_way(REC, 1) };
    make(&m, BKW_KEY, 3, NULL, w, 2, NULL, 1);
    VjB b;
    bks_write(&m.s, &b);
    int read = 0, opened = 0, cut = 0;
    for (size_t i = 0; i < b.n; i++) for (int k = 0; k < 8; k++) {
        b.p[i] = (char)(b.p[i] ^ 1 << k);
        BkSet t;
        if (!bks_parse(&t, b.p, b.n)) {
            uint8_t sk[32];
            int r = 0;
            read++;
            for (int q = 0; q < t.nw && k == (int)(i & 7); q++) r +=        /* (one bit of each byte: an X25519 each) */
                !bks_open(&t, q, NULL, q ? REC : HS[0], sk) && !bks_inside(&t, sk, in) && !in->odd && !in->missing;
            opened += r == 2;
            bks_free(&t);
        }
        b.p[i] = (char)(b.p[i] ^ 1 << k);
    }
    for (size_t i = 0; i < b.n; i++) { BkSet t; if (!bks_parse(&t, b.p, i)) { cut++; bks_free(&t); } }
    ok(read > 1000 && !opened && !cut, "no byte can change without its being told");
    /* more of it, and what isn't written like that */
    char more[8192];
    BkSet t;
    snprintf(more, sizeof more, "%.*s ", (int)b.n, b.p);
    ok(bks_parse(&t, more, b.n + 1) == BKS_EBAD, "something after it");
    snprintf(more, sizeof more, "{\"lordosBackupKeys\":2,\"later\":true}\n");
    ok(bks_parse(&t, more, strlen(more)) == BKS_ENEWER, "of a later version");
    snprintf(more, sizeof more, "{\"n\":3,%.*s", (int)b.n - 1, b.p + 1);
    ok(bks_parse(&t, more, strlen(more)) == BKS_EBAD, "a name twice");
    vb_free(&b); drop(&m); sm_free(in);
}

static void limits(void) {
    static const struct { const char *kib, *passes; int good; } c[] = { { "8192", "1", 1 }, { "8191", "1", 0 }, { "524288", "8", 1 }, { "524289", "1", 0 }, { "524288", "9", 0 }, { "8192", "25", 0 }, { "8192", "0", 0 },
        { "4294967296", "1", 0 }, { "-8192", "1", 0 }, { "8192.5", "1", 0 }, { "1e999", "1", 0 } };
    Made m;
    BksNewWay w[1] = { rec_way(REC, 1) };
    make(&m, BKW_PASSWORD, 1, "x", w, 1, NULL, 1);
    VjB b;
    bks_write(&m.s, &b);
    char text[4096];
    snprintf(text, sizeof text, "%.*s", (int)b.n, b.p);
    char *k = strstr(text, "\"kib\":8192,\"passes\":1");
    ok(k, "the cost is in the file");
    for (size_t i = 0; k && i < sizeof c / sizeof *c; i++) {
        char t[8192]; BkSet s;
        snprintf(t, sizeof t, "%.*s\"kib\":%s,\"passes\":%s%s", (int)(k - text), text, c[i].kib, c[i].passes, k + 21);
        int r = bks_parse(&s, t, strlen(t));
        ok((r == 0) == c[i].good, c[i].kib);
        if (!r) bks_free(&s);
    }
    vb_free(&b);
    BksInside *full = bks_inside_new();
    *full = *m.in;
    for (int i = 0; i < BKS_PAIRS; i++) full->p[i] = m.in->p[0];
    full->np = BKS_PAIRS;
    Made q;
    ok(make(&q, BKW_PASSWORD, 2, "x", w, 1, full, 1) == BKS_EFULL, "one key more than there is room for is refused, none is dropped"); drop(&q);
    ok(!make(&q, BKW_PASSWORD, 2, "x", w, 1, full, 0) && q.in->np == BKS_PAIRS, "and without a new one it goes on"); drop(&q);
    sm_free(full); drop(&m);
}

/* no memory at each allocation: nothing, or all of it. (Comparing a name with one that is another may fail and change nothing: then it is made) */
static void memory(void) {
    BksInside *in = bks_inside_new();
    BksNewWay w[2] = { key_way(BKW_BOTH, 0, 1), rec_way(REC, 1) };
    int steps = 0, half = 0, made = 0;
    for (long i = 1; ; i++) {
        BksPlan p = { .id = { 7 }, .n = 1, .mode = BKW_BOTH, .pw = "x", .npw = 1, .kdf = FAST, .w = w, .nw = 2, .fresh = 1, .now = 10 };
        Made m = { .in = bks_inside_new() };
        sm_test_fail = i;
        int r = bks_make(&p, &m.s, m.in), over = sm_test_fail > 0;
        sm_test_fail = 0;
        steps++;
        half += r ? m.s.nw || m.s.sealed || m.in->np : !m.s.sealed;
        if (!r && !over && i % 8 == 0) { made += !opens(&m.s, "x", HS[0], in) || in->odd || in->missing || !opens(&m.s, NULL, REC, in); }
        drop(&m);
        if (over) { ok(!r, "with all the memory it is made"); break; }
    }
    ok(steps > 40 && !half && !made, "never half of one");
    sm_free(in);
}

int main(void) {
    vectors();
    if (bks_recovery(PAPER, REC) || bks_recovery(PAPER2, REC2)) { puts("the recovery keys of the test"); return 1; }
    uint8_t r[32];
    ok(!bks_recovery("abcde fghjk mnpqr stvwx yzol2 34567 89abc defgh", r) && !memcmp(r, REC, 32), "typed in small letters, with O and L");
    ok(bks_recovery("ABCDE", r) == BKS_EWRONG && bks_recovery("", r) == BKS_EWRONG, "not a recovery key");
    ways(); changes(); hostile(); bytes(); limits(); memory();
    printf("bkset: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
