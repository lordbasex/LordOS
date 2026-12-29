/* bkways.c — how encrypted backups are opened, inside lord-vault (see bkways.h). */
#include "bkways.h"
#include "bkset.h"
#include "ctap2.h"
#include "safevault.h"
#include "luks2.h"
#include "smem.h"
#include "vcrypto.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define TOUCH_MS 30000
#define MAX_JOBS 4
#define NEW_KIB_MIN 65536u              /* what a new password costs, at least and at most: 64 and 256 MB */
#define NEW_KIB_MAX 262144u

/* Whether a security key that isn't at hand goes on in a new set by its two halves, without a touch (docs/UNLOCK-METHODS.md U3). The maintainer approved it for safes only:
 * here each one is touched, or left out after its name was said. tests/bkways_e2e.c tries both */
#ifdef BKW_ABSENT
#define KEEP_ABSENT 1
#else
#define KEEP_ABSENT 0
#endif

enum { BJ_OPEN = 1, BJ_MAKE, BJ_CHANGE };
enum { WH_ADD = 1, WH_REMOVE, WH_PASSWORD, WH_MODE, WH_RECOVERY, WH_SIGNER };

typedef struct BJob {
    struct BJob *next;
    Chan *c;
    uint32_t id;
    unsigned rid;
    int op, what, proof, mode, way, with_key;
    char *file, *text, *pin, *rec, *npass, *npin;      /* in smem. text, pin, rec: the proof's */
    char others[BKS_WAYS + 1], *keep[BKS_WAYS];        /* of the keys that stay: 'k', 'l' or '-'; and their PINs, in smem */
    int hand;                           /* the way of the key that proved who asks, or -1, and what it answered */
    uint8_t *hand_hs;
    char name[BKS_NAME * 4 + 1];
    BksSigner signer; int has_signer;
    /* with mu */
    int want, dev, dev_answer, cancelled, busy, staying;        /* staying: the way of the key that is asked for, or -1 */
    int out, nout;                      /* the pipe for what opens the backups */
    /* the answer */
    const char *err;
    char newrec[48];
    BkSet set;                          /* what is answered */
    BksInside *in;
} BJob;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static BJob *run, *queue;
static int note[2] = { -1, -1 };
static volatile int on_key;

int bkways_fd(void) { return note[0]; }
int bkways_uses_key(void) { return on_key; }
static void tell(char c) { while (write(note[1], &c, 1) < 0 && errno == EINTR) {} }

static void job_free(BJob *j) {
    if (!j) return;
    char *s[] = { j->file, j->text, j->pin, j->rec, j->npass, j->npin };
    for (size_t i = 0; i < sizeof s / sizeof *s; i++) sm_free(s[i]);
    for (int i = 0; i < BKS_WAYS; i++) sm_free(j->keep[i]);
    sm_free(j->hand_hs);
    if (j->dev >= 0) close(j->dev);
    if (j->out >= 0) close(j->out);
    bks_free(&j->set);
    sm_free(j->in);
    sm_wipe(j->newrec, sizeof j->newrec);
    free(j);
}

/* ================= on the request's thread ================= */

static int cancelled(BJob *j) {
    pthread_mutex_lock(&mu);
    int c = j->cancelled;
    pthread_mutex_unlock(&mu);
    if (c) j->err = "cancelled";
    return c;
}
static const char *set_word(int r) {
    switch (r) {
    case BKS_EBAD: return "not-set";
    case BKS_ENEWER: return "newer";
    case BKS_EWRONG: return "wrong";
    case BKS_EANSWER: return "other-key";
    case BKS_EFULL: return "full";
    default: return "failed";
    }
}
static const char *fido_word(int r) {
    switch (r) {
    case FIDO_ERR_PIN_REQUIRED: return "pin-needed";
    case FIDO_ERR_PIN_INVALID: return "pin";
    case FIDO_ERR_PIN_BLOCKED: return "pin-locked";
    case FIDO_ERR_NO_CREDENTIAL: return "other-key";
    case FIDO_ERR_TIMEOUT: case FIDO_ERR_DENIED: return "no-touch";
    case FIDO_ERR_NO_HMAC: return "key-unsupported";
    case FIDO_ERR_CANCELLED: return "cancelled";
    case FIDO_ERR_IO: return "no-key";
    default: return "failed";
    }
}
static int bad(BJob *j, int r) { if (r) j->err = set_word(r); return r != 0; }

/* a security key from lord-server, which finds it (or waits for one to be plugged in) and opens it: 0 and j->dev */
static int get_device(BJob *j, int want) {
    pthread_mutex_lock(&mu);
    if (j->dev >= 0) close(j->dev);
    j->dev = -1;
    j->dev_answer = 0;
    j->want = want;
    pthread_mutex_unlock(&mu);
    tell('k');
    pthread_mutex_lock(&mu);
    while (!j->dev_answer && !j->cancelled) pthread_cond_wait(&cv, &mu);
    j->want = 0;
    int ok = !j->cancelled && j->dev >= 0;
    if (j->busy) j->err = "busy";
    pthread_mutex_unlock(&mu);
    return ok ? 0 : -1;
}
typedef struct { int said; char left; } Say;
static void on_status(void *ud, int st) { Say *s = ud; if (st == FIDO_ST_TOUCH && !s->said) { s->said = 1; tell(s->left); } }

/* SK with a security key. pwk: when a password is needed too */
static int open_by_key(BJob *j, const BkSet *s, const uint8_t *pwk, uint8_t sk[32]) {
    uint8_t *hs = sm_alloc(32);
    int ok = 0, mine = 0;
    if (!hs) { j->err = "failed"; return -1; }
    for (int i = 0; i < s->nw; i++) mine += s->w[i].kind == BKW_KEY || s->w[i].kind == BKW_BOTH;
    for (int want = BKW_DEV_ANY; mine && !ok; want = BKW_DEV_OTHER) {
        FidoInfo fi = { 0 };            /* one that is pulled out here says nothing of itself */
        const char *why = "other-key";
        if (get_device(j, want)) { if (!cancelled(j) && !j->busy) j->err = want == BKW_DEV_ANY ? "no-key" : j->err ? j->err : "other-key"; goto out; }
        int pin = j->pin && j->pin[0], has = fido_get_info(j->dev, &fi) == FIDO_OK && fi.client_pin == 1;
        for (int i = 0; i < s->nw && !ok; i++) {
            const BksWay *w = &s->w[i];
            Say said = { 0, '0' };
            if (w->kind != BKW_KEY && w->kind != BKW_BOTH) continue;
            if (w->ncred > FIDO_CRED_MAX) { why = "key-unsupported"; continue; }
            /* is it this key's? Without a touch and without the PIN: another key would take a PIN that isn't its own as a wrong one, and lose a try */
            int its = fido_has_credential(j->dev, BOTH_RP, w->cred, w->ncred);
            if (cancelled(j)) goto out;
            if (!its) continue;
            if (!w->pin && fi.always_uv) { why = "always-pin"; break; }         /* it was set to always ask since then: its answer is another one now */
            /* asked as it was when the way was made: with its PIN and without it a key may give two answers. (One that has no PIN any more was reset) */
            int r = w->pin && has && !pin ? FIDO_ERR_PIN_REQUIRED
                  : w->pin && !has ? FIDO_ERR_NO_CREDENTIAL : fido_hmac_secret(j->dev, BOTH_RP, w->pin ? j->pin : NULL, w->cred, w->ncred, w->salt, hs, TOUCH_MS, on_status, &said);
            if (cancelled(j)) goto out;
            if (r == FIDO_ERR_NO_CREDENTIAL) continue;
            if (r != FIDO_OK) { why = fido_word(r); break; }
            tell('w');
            r = bks_open(s, i, pwk, hs, sk);
            if (!r && j->hand_hs) { memcpy(j->hand_hs, hs, 32); j->hand = i; }
            sm_wipe(hs, 32);
            if (!r) ok = 1; else { why = set_word(r); break; }
        }
        if (!ok) { j->err = why; if (strcmp(why, "other-key")) break; }
    }
    if (!mine) j->err = "wrong";
out:
    sm_free(hs);
    if (ok) j->err = NULL;
    return ok ? 0 : -1;
}

/* the set opened with the proof: what is inside. 0 */
static int open_set(BJob *j, BkSet *s, BksInside *in) {
    uint8_t *k = sm_alloc(96), *pwk = k, *rec = k + 32, *sk = k + 64;
    int r = -1, mode;
    if (!k) { j->err = "failed"; return -1; }
    if (bad(j, bks_parse(s, j->file, strlen(j->file)))) goto out;
    mode = bks_mode(s);
    j->err = "wrong";
    if (j->proof == BKW_RECOVERY) {
        if (!j->rec || bad(j, bks_recovery(j->rec, rec))) { j->err = "wrong"; goto out; }
        for (int i = 0; i < s->nw; i++) if (s->w[i].kind == BKW_RECOVERY) { r = bks_open(s, i, NULL, rec, sk); if (r) j->err = r == BKS_EANSWER ? "wrong" : set_word(r); break; }
    } else if (j->proof != mode) j->err = "other-way";          /* what opens it is something else now */
    else {
        if (mode != BKW_KEY) {
            if (!j->text || !j->text[0]) goto out;
            tell('w');
            if (bad(j, bks_password(s, j->text, strlen(j->text), pwk)) || cancelled(j)) goto out;
        }
        if (mode == BKW_PASSWORD) { for (int i = 0; i < s->nw; i++) if (s->w[i].kind == BKW_PASSWORD && bad(j, r = bks_open(s, i, pwk, NULL, sk))) break; }
        else r = open_by_key(j, s, mode == BKW_BOTH ? pwk : NULL, sk);
    }
    if (r || cancelled(j)) { r = -1; goto out; }
    j->err = NULL;
    r = bad(j, bks_inside(s, sk, in)) ? -1 : 0;
out:
    sm_free(k);
    return r ? -1 : 0;
}

/* the security key of way i, which stays: touched, and what it answers. hs: 32 bytes of smem */
static int stays(BJob *j, const BkSet *s, int i, uint8_t *hs) {
    const BksWay *w = &s->w[i];
    const char *pin = j->keep[i] && j->keep[i][0] ? j->keep[i] : NULL;
    int ok = 0;
    if (w->ncred > FIDO_CRED_MAX) { j->err = "key-unsupported"; return -1; }
    pthread_mutex_lock(&mu);
    j->staying = i;
    pthread_mutex_unlock(&mu);
    for (int want = BKW_DEV_ANY; !ok; want = BKW_DEV_NEXT) {            /* the one of before is still there, or another one: it is told to plug this one in */
        FidoInfo fi = { 0 };
        Say said = { 0, '0' };
        if (get_device(j, want)) { if (!cancelled(j) && !j->busy) j->err = "no-key"; break; }
        int has = fido_get_info(j->dev, &fi) == FIDO_OK && fi.client_pin == 1, its = fido_has_credential(j->dev, BOTH_RP, w->cred, w->ncred);
        if (cancelled(j)) break;
        if (!its) continue;
        if (!w->pin && fi.always_uv) { j->err = "always-pin"; break; }
        int r = w->pin && has && !pin ? FIDO_ERR_PIN_REQUIRED
              : w->pin && !has ? FIDO_ERR_NO_CREDENTIAL : fido_hmac_secret(j->dev, BOTH_RP, w->pin ? pin : NULL, w->cred, w->ncred, w->salt, hs, TOUCH_MS, on_status, &said);
        if (cancelled(j)) break;
        if (r == FIDO_ERR_NO_CREDENTIAL) continue;
        if (r != FIDO_OK) { j->err = fido_word(r); break; }
        tell('w');
        ok = bks_answers(s, i, hs);
        if (!ok) { j->err = "other-key"; break; }
    }
    if (!ok) return -1;                     /* (the answer still says which one it was) */
    pthread_mutex_lock(&mu);
    j->staying = -1;
    pthread_mutex_unlock(&mu);
    return 0;
}

/* a new credential on a security key, and its answer for a new salt, the same two times. hs: 32 bytes of smem */
typedef struct { uint8_t cred[FIDO_CRED_MAX]; size_t ncred; uint8_t salt[32]; int pin; } NewKey;
static int new_key(BJob *j, const BkSet *old, const char *typed, NewKey *k, uint8_t *hs) {
    FidoInfo fi;
    uint8_t *again = sm_alloc(32);
    Say said = { 0, '2' };
    int r = FIDO_ERR_IO, has;
    const char *p;
    memset(k, 0, sizeof *k);
    if (!again) { j->err = "failed"; return -1; }
    for (int ours = 1; ours;) {             /* one that the set has already isn't a new one */
        if (get_device(j, BKW_DEV_NEW)) { if (!cancelled(j) && !j->busy) j->err = "no-key"; goto out; }
        ours = 0;
        for (int i = 0; old && i < old->nw && !ours; i++) ours = old->w[i].ncred && old->w[i].ncred <= FIDO_CRED_MAX && fido_has_credential(j->dev, BOTH_RP, old->w[i].cred, old->w[i].ncred) == 1;
        if (cancelled(j)) goto out;
    }
    if ((r = fido_get_info(j->dev, &fi)) != FIDO_OK) { j->err = fido_word(r); goto out; }
    has = fi.client_pin == 1;
    r = FIDO_ERR_IO;
    if (typed && typed[0] && !has) { j->err = "pin-unset"; goto out; }          /* nobody is told that a PIN protects it when there is none */
    if (has && !(typed && typed[0])) { j->err = "pin-needed"; goto out; }
    p = has ? typed : NULL;
    k->pin = p != NULL;
    r = fido_make_credential(j->dev, BOTH_RP, p, k->cred, &k->ncred, TOUCH_MS, on_status, &said);
    if (r == FIDO_OK && vc_random(k->salt, 32)) r = FIDO_ERR_IO;
    for (int i = 0; i < 2 && r == FIDO_OK && !cancelled(j); i++) {
        said = (Say){ 0, i ? '0' : '1' };
        r = fido_hmac_secret(j->dev, BOTH_RP, p, k->cred, k->ncred, k->salt, i ? again : hs, TOUCH_MS, on_status, &said);
    }
    if (cancelled(j)) r = FIDO_ERR_CANCELLED;
    else if (r != FIDO_OK) j->err = fido_word(r);
    else if (!vc_equal(hs, again, 32)) { j->err = "key-unsupported"; r = FIDO_ERR_PROTOCOL; }
    else tell('w');
out:
    sm_free(again);
    return r == FIDO_OK && !j->err ? 0 : -1;
}

static void cost(VKdf *k) {
    vf_calibrate(700, k, NULL);
    if (k->m_kib < NEW_KIB_MIN) k->m_kib = NEW_KIB_MIN;
    if (k->m_kib > NEW_KIB_MAX) k->m_kib = NEW_KIB_MAX;
    if (k->t_cost < 2) k->t_cost = 2;
    if (k->t_cost > BKS_PASSES_MAX) k->t_cost = BKS_PASSES_MAX;
    k->lanes = 1;
}

/* the set as it will be, from what there was (old, in: NULL for a new one), into j->set and j->in */
static void make_set(BJob *j, const BkSet *old, const BksInside *in) {
    uint8_t *sec = sm_alloc(64 + 32 * BKS_WAYS), *hs = sec, *rec = sec + 32, *said = sec + 64;       /* said: what each key that stays answers */
    BksNewWay *w = sm_alloc((BKS_WAYS + 1) * sizeof *w);        /* with the halves of the keys that stay */
    BksSigner s[BKS_SIGNERS + 1];
    NewKey k;
    BksPlan p = { .mode = j->what == WH_MODE || j->op == BJ_MAKE ? j->mode : in->mode, .w = w, .s = s, .now = time(NULL) };
    const char *pw = j->npass && j->npass[0] ? j->npass : j->proof == BKW_PASSWORD || j->proof == BKW_BOTH ? j->text : NULL;
    int keys = 0, removed = 0, left = 0, newrec = j->op == BJ_MAKE || j->what == WH_MODE || j->what == WH_RECOVERY, addkey = j->op == BJ_MAKE ? j->mode != BKW_PASSWORD : j->what == WH_ADD || (j->what == WH_MODE && j->with_key);
    memset(&k, 0, sizeof k);
    if (!sec || !w) { j->err = "failed"; goto out; }
    if (!p.mode) { j->err = "failed"; goto out; }
    if (j->what == WH_ADD && p.mode == BKW_PASSWORD) { j->err = "other-way"; goto out; }       /* with a password alone there are no keys: that is another mode */
    memset(s, 0, sizeof s);
    if (old) memcpy(p.id, old->id, 16); else if (vc_random(p.id, 16)) { j->err = "failed"; goto out; }
    p.n = old ? old->n + 1 : 1;
    if (p.n > BKS_N_MAX) { j->err = "full"; goto out; }
    for (int i = 0; old && i < old->nw; i++) {
        const BksWay *o = &old->w[i];
        int at = in->at[i];
        if (at < 0) continue;               /* somebody else put it there */
        int key = o->kind == BKW_KEY || o->kind == BKW_BOTH;
        if ((o->kind == BKW_RECOVERY && newrec) || o->kind == BKW_PASSWORD) continue;
        if (key && (p.mode == BKW_PASSWORD || (j->what == WH_REMOVE && j->way == i))) { removed++; continue; }
        const uint8_t *its = NULL;
        if (key) {
            char say = i < (int)strlen(j->others) ? j->others[i] : '-';
            if (i == j->hand && j->hand_hs) { memcpy(said + 32 * i, j->hand_hs, 32); its = said + 32 * i; }
            else if (say == 'l') { left++; continue; }
            else if (say == 'k') { if (stays(j, old, i, said + 32 * i)) goto out; its = said + 32 * i; }
            else if (!KEEP_ABSENT) { j->err = "keys-away"; goto out; }
        }
        keys += key;
        BksNewWay *n = &w[p.nw++];
        *n = (BksNewWay){ .kind = key ? p.mode : BKW_RECOVERY, .pin = o->pin, .cred = key ? o->cred : NULL, .ncred = key ? o->ncred : 0, .name = in->w[at].name, .added = in->w[at].added };
        if (its) { n->hs = its; if (bad(j, bks_halves(its, n->half))) goto out; }
        else memcpy(n->half, in->w[at].half, 64);       /* the recovery key's */
        memcpy(n->check, o->check, 32);
        memcpy(n->salt, o->salt, 32);
    }
    if (j->what == WH_REMOVE && (!removed || !keys)) { j->err = removed ? "last-way" : "failed"; goto out; }
    if (keys + addkey > BKS_KEYS) { j->err = "full"; goto out; }
    if (p.mode != BKW_PASSWORD && !keys && !addkey) { j->err = "key-needed"; goto out; }
    if (p.mode != BKW_KEY && !pw) { j->err = "password-needed"; goto out; }
    if (j->what == WH_PASSWORD && (p.mode == BKW_KEY || !j->npass || !j->npass[0])) { j->err = "failed"; goto out; }
    if (addkey) {
        if (new_key(j, old, j->npin, &k, hs)) goto out;
        BksNewWay *n = &w[p.nw++];
        *n = (BksNewWay){ .kind = p.mode, .pin = k.pin, .cred = k.cred, .ncred = k.ncred, .name = j->name, .added = p.now, .hs = hs };
        memcpy(n->salt, k.salt, 32);
        if (bad(j, bks_halves(hs, n->half))) goto out;
    }
    if (newrec) {
        if (luks2_recovery_new(j->newrec) || bad(j, bks_recovery(j->newrec, rec))) { j->err = "failed"; goto out; }
        BksNewWay *n = &w[p.nw++];
        *n = (BksNewWay){ .kind = BKW_RECOVERY, .name = "", .added = p.now, .hs = rec };
        if (bad(j, bks_halves(rec, n->half))) goto out;
    } else { int r = 0; for (int i = 0; i < p.nw; i++) r += w[i].kind == BKW_RECOVERY; if (!r) { j->err = "no-recovery"; goto out; } }      /* never a set without one */
    for (int i = 0; in && i < in->ns; i++) s[p.ns++] = in->s[i];
    if (j->has_signer) {
        int at = 0;
        while (at < p.ns && memcmp(s[at].pub, j->signer.pub, 32)) at++;
        if (at == p.ns) { if (p.ns == BKS_SIGNERS) { j->err = "full"; goto out; } s[p.ns++] = j->signer; s[at].added = p.now; }
    }
    if (p.mode != BKW_KEY) {
        p.pw = pw;
        p.npw = strlen(pw);
        if (p.npw > BKS_PASS_MAX) { j->err = "failed"; goto out; }
        cost(&p.kdf);
    }
    p.p = in ? in->p : NULL;
    p.np = in ? in->np : 0;
    p.fresh = !old || left || (j->what != WH_ADD && j->what != WH_SIGNER) || (j->npass && j->npass[0]);
    if (cancelled(j)) goto out;
    if (bad(j, bks_make(&p, &j->set, j->in))) goto out;
    cancelled(j);
out:
    sm_wipe(&k, sizeof k);
    sm_free(w);
    sm_free(sec);
}

/* what opens the backups, into lord-server's pipe: the newest first, for what is looked at most is what was made last. (BKS_PAIRS of them fit in any pipe) */
static void give_keys(BJob *j) {
    for (int i = j->in->np - 1; i >= 0; i--) {
        if (j->in->p[i].kind != BKP_X25519) continue;
        ssize_t w;
        do w = write(j->out, j->in->p[i].key, 32); while (w < 0 && errno == EINTR);
        if (w != 32) { j->err = "failed"; break; }
        j->nout++;
    }
    close(j->out);
    j->out = -1;
}

static void *job_thread(void *arg) {
    BJob *j = arg;
    BksInside *in = bks_inside_new();
    j->in = bks_inside_new();
    if (!in || !j->in) j->err = "failed";
    else if (j->op == BJ_MAKE) make_set(j, NULL, NULL);
    else if (j->op == BJ_OPEN) { if (!open_set(j, &j->set, j->in)) give_keys(j); else if (!j->err) j->err = "failed"; }
    else {
        BkSet s;
        memset(&s, 0, sizeof s);
        if (!open_set(j, &s, in)) make_set(j, &s, in); else if (!j->err) j->err = "failed";
        bks_free(&s);
    }
    sm_free(in);
    tell('d');
    return NULL;
}

/* ================= in lord-vault's loop ================= */

static void start_next(void) {
    while (!run && queue) {
        BJob *j = queue;
        queue = j->next;
        j->next = NULL;
        run = j;
        pthread_t t;
        if (!pthread_create(&t, NULL, job_thread, j)) { pthread_detach(t); return; }
        run = NULL;
        reply_err(j->c, j->id, "failed");
        job_free(j);
    }
}
static const char *const kinds[] = { "", "password", "key", "both", "recovery" };
static int kind_of(const char *s) { for (int i = 1; i < 5; i++) if (!strcmp(s, kinds[i])) return i; return 0; }
static void vb_b64(VjB *b, const char *k, const uint8_t *p, size_t n) { char *t = b64_encode(p, n); vb_ks(b, k, t ? t : ""); if (!t) b->oom = 1; sm_free(t); }

static void finish(BJob *j) {
    pthread_mutex_lock(&mu);
    run = NULL;
    pthread_mutex_unlock(&mu);
    on_key = 0;
    VjB b, f;
    memset(&f, 0, sizeof f);
    if (!j->err && j->op != BJ_OPEN && bks_write(&j->set, &f)) j->err = "failed";
    if (j->err) reply_err(j->c, j->id, j->err);
    else {
        const BksInside *in = j->in;
        vb_init(&b);
        vb_open(&b, '{');
        vb_kb(&b, "ok", 1);
        char set[33];
        static const char hex[] = "0123456789abcdef";
        for (int i = 0; i < 16; i++) { set[2 * i] = hex[j->set.id[i] >> 4]; set[2 * i + 1] = hex[j->set.id[i] & 15]; }
        set[32] = 0;
        vb_ks(&b, "set", set);
        vb_ki(&b, "n", j->set.n);
        vb_b64(&b, "public", j->set.pub, 32);
        vb_ks(&b, "mode", kinds[in->mode]);
        vb_ki(&b, "made", in->made);
        if (in->missing) vb_ki(&b, "missing", in->missing);
        vb_key(&b, "ways"); vb_open(&b, '[');
        for (int i = 0; i < j->set.nw; i++) {
            int at = j->op == BJ_OPEN ? in->at[i] : i;
            vb_sep(&b); vb_open(&b, '{');
            vb_ks(&b, "kind", kinds[j->set.w[i].kind]);
            vb_kb(&b, "pin", j->set.w[i].pin);
            if (at < 0) vb_kb(&b, "odd", 1);
            else { vb_ks(&b, "name", in->w[at].name); vb_ki(&b, "added", in->w[at].added); }
            vb_close(&b, '}');
        }
        vb_close(&b, ']');
        vb_key(&b, "signers"); vb_open(&b, '[');
        for (int i = 0; i < in->ns; i++) { vb_sep(&b); vb_open(&b, '{'); vb_b64(&b, "key", in->s[i].pub, 32); vb_ks(&b, "name", in->s[i].name); vb_ki(&b, "added", in->s[i].added); vb_close(&b, '}'); }
        vb_close(&b, ']');
        if (j->op == BJ_OPEN) vb_ki(&b, "keys", j->nout);
        else { vb_key(&b, "file"); vb_strn(&b, f.p, f.n); }
        if (j->newrec[0]) vb_ks(&b, "recovery", j->newrec);
        vb_close(&b, '}');
        reply(j->c, j->id, &b);
    }
    vb_free(&f);
    job_free(j);
    start_next();
}

void bkways_dispatch(void) {
    char buf[16];
    ssize_t n = read(note[0], buf, sizeof buf);
    for (ssize_t i = 0; i < n; i++) {
        BJob *j = run;
        char ev[112];
        if (!j) continue;
        if (buf[i] == 'd') { finish(j); continue; }
        if (buf[i] == 'k' && (vault_uses_key() || safevault_uses_key())) {        /* one at a time talks to a security key */
            pthread_mutex_lock(&mu);
            j->busy = j->dev_answer = 1;
            pthread_cond_broadcast(&cv);
            pthread_mutex_unlock(&mu);
            continue;
        }
        if (buf[i] == 'k') { on_key = 1; snprintf(ev, sizeof ev, "{\"ev\":\"backup-keys\",\"rid\":%u,\"st\":\"device\",\"want\":%d,\"way\":%d}", j->rid, j->want, j->staying); }
        else if (buf[i] == 'w') { on_key = 0; snprintf(ev, sizeof ev, "{\"ev\":\"backup-keys\",\"rid\":%u,\"st\":\"work\"}", j->rid); }
        else snprintf(ev, sizeof ev, "{\"ev\":\"backup-keys\",\"rid\":%u,\"st\":\"touch\",\"left\":%c}", j->rid, buf[i]);
        system_event_fds(ev, NULL, 0);
    }
}

static void cancel(unsigned rid) {
    pthread_mutex_lock(&mu);
    BJob *j = run && run->rid == rid ? run : NULL;
    for (BJob *q = queue; q && !j; q = q->next) if (q->rid == rid) j = q;
    if (j) j->cancelled = 1;
    int dev = j && j == run ? j->dev : -1;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    if (dev >= 0) fido_cancel(dev);
}

int bkways_handle(Chan *c, uint32_t id, const char *op, const Vj *j, VMsg *m, int own) {
    if (strncmp(op, "backup-keys-", 12)) return 0;
    const char *o = op + 12;
    int what = !strcmp(o, "open") ? BJ_OPEN : !strcmp(o, "make") ? BJ_MAKE : !strcmp(o, "change") ? BJ_CHANGE : 0, waiting = 0;
    if (!own || !what) { reply_err(c, id, "unknown-op"); return 1; }
    for (BJob *q = queue; q; q = q->next) waiting++;
    BJob *s = waiting < MAX_JOBS && (note[0] >= 0 || !pipe2(note, O_CLOEXEC | O_NONBLOCK)) ? calloc(1, sizeof *s) : NULL;
    if (!s) { reply_err(c, id, "failed"); return 1; }
    s->c = c; s->id = id; s->rid = (unsigned)vj_getn(j, 0, "rid", 0); s->op = what; s->dev = s->out = s->hand = s->staying = -1;
    if (what == BJ_OPEN && m->nfds > 0) { s->out = m->fds[0]; m->fds[0] = -1; }
    static const char *const whats[] = { "", "add", "remove", "password", "mode", "recovery", "signer" };
    char w[16] = "", signer[64] = "";
    vj_getsbuf(j, 0, "what", w, sizeof w);
    for (int i = 1; i < 7; i++) if (what == BJ_CHANGE && !strcmp(w, whats[i])) s->what = i;
    vj_getsbuf(j, 0, "proof", w, sizeof w);
    s->proof = what == BJ_MAKE ? 0 : kind_of(w);
    vj_getsbuf(j, 0, "mode", w, sizeof w);
    s->mode = kind_of(w);
    if (s->mode == BKW_RECOVERY) s->mode = 0;
    s->way = (int)vj_getn(j, 0, "way", -1);
    s->with_key = vj_getb(j, 0, "key", 0);
    s->file = vj_gets(j, 0, "file");
    s->text = vj_gets(j, 0, "proofPassword");
    s->pin = vj_gets(j, 0, "proofPin");
    s->rec = vj_gets(j, 0, "proofRecovery");
    s->npass = vj_gets(j, 0, "password");
    s->npin = vj_gets(j, 0, "pin");
    vj_getsbuf(j, 0, "others", s->others, sizeof s->others);
    for (int i = 0; what == BJ_CHANGE && i < (int)strlen(s->others); i++) { snprintf(w, sizeof w, "keep%d", i); if (s->others[i] == 'k') s->keep[i] = vj_gets(j, 0, w); }
    vj_getsbuf(j, 0, "keyName", s->name, sizeof s->name);
    vj_getsbuf(j, 0, "signerName", s->signer.name, sizeof s->signer.name);
    if (vj_getsbuf(j, 0, "signer", signer, sizeof signer)) {
        size_t n = 0;
        uint8_t *k = b64_decode(signer, strlen(signer), &n);
        if (k && n == 32) { memcpy(s->signer.pub, k, 32); s->has_signer = 1; }
        sm_free(k);
        if (!s->has_signer) s->op = 0;
    }
    if (what == BJ_CHANGE && !(s->hand_hs = sm_alloc(32))) s->op = 0;
    if (!s->op || (what != BJ_MAKE && (!s->file || !s->proof)) || (what == BJ_CHANGE && !s->what) || (what == BJ_OPEN && s->out < 0) || ((what == BJ_MAKE || s->what == WH_MODE) && !s->mode) || ((what == BJ_MAKE || s->what == WH_SIGNER) && !s->has_signer)) {
        reply_err(c, id, "failed");
        job_free(s);
        return 1;
    }
    BJob **q = &queue;
    while (*q) q = &(*q)->next;
    *q = s;
    start_next();
    return 1;
}

int bkways_ctl(const char *op, const Vj *j, VMsg *m) {
    if (!strcmp(op, "backup-keys-cancel")) { cancel((unsigned)vj_getn(j, 0, "rid", 0)); return 1; }
    if (strcmp(op, "backup-keys-device")) return 0;
    pthread_mutex_lock(&mu);
    if (run && run->want && !run->dev_answer && run->rid == (unsigned)vj_getn(j, 0, "rid", 0)) {
        if (m->nfds > 0) { run->dev = m->fds[0]; m->fds[0] = -1; }
        if (run->want == BKW_DEV_NEW && !run->name[0]) vj_getsbuf(j, 0, "name", run->name, sizeof run->name);       /* the person gave it none: the maker's */
        run->dev_answer = 1;
        pthread_cond_broadcast(&cv);
    }
    pthread_mutex_unlock(&mu);
    return 1;
}
