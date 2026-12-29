/* safevault.c — safes inside lord-vault (see safevault.h). */
#include "safevault.h"
#include "ctap2.h"
#include "luks2.h"
#include "smem.h"
#include "vcrypto.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define TOUCH_MS 30000
#define MAX_JOBS 8

enum { SJ_CREATE = 1, SJ_OPEN, SJ_INFO, SJ_ADD, SJ_REMOVE, SJ_RECOVERY, SJ_TWIN };
enum { SW_NONE, SW_PASSWORD, SW_KEY, SW_RECOVERY, SW_PASSWORDS };

typedef struct SJob {
    struct SJob *next;
    Chan *c;
    uint32_t id;
    unsigned rid;
    int op, way, file, out;
    int file2, out2;                   /* twin: the new file, and the pipe for its key */
    char *text, *pin;                  /* the way's password or recovery key (the proof's, when one changes); its key's PIN */
    char *npass, *npin;                /* the new way's */
    int with_key, keep, slot;
    uint64_t max;                      /* create: how large it may get, from lord-server; 0: a file of its whole size */
    char *title, *where;
    /* with mu */
    int want, dev, dev_answer, cancelled, waits_item;
    /* the answer */
    const char *err;
    char rec[48];
    L2Info info, info2;
    L2SlotInfo sl[L2_MAX_SLOTS];
    int nsl, made;
    const char *left;                  /* what the disk failed to do in a change that is answered as made (safevault.h) */
    int one;                           /* the disk took only one of the header's two copies */
} SJob;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static SJob *run, *queue;
static int note[2] = { -1, -1 };
static volatile int on_key;

int safevault_fd(void) { return note[0]; }
int safevault_uses_key(void) { return on_key; }

static void tell(char c) { while (write(note[1], &c, 1) < 0 && errno == EINTR) {} }

static void job_free(SJob *j) {
    if (!j) return;
    sm_free(j->text); sm_free(j->pin); sm_free(j->npass); sm_free(j->npin);
    free(j->title); free(j->where);
    if (j->file >= 0) close(j->file);
    if (j->out >= 0) close(j->out);
    if (j->file2 >= 0) close(j->file2);
    if (j->out2 >= 0) close(j->out2);
    if (j->dev >= 0) close(j->dev);
    sm_wipe(j->rec, sizeof j->rec);
    free(j);
}

/* ================= on the request's thread ================= */

static int cancelled(SJob *j) {
    pthread_mutex_lock(&mu);
    int c = j->cancelled;
    pthread_mutex_unlock(&mu);
    if (c) j->err = "cancelled";
    return c;
}

static const char *luks_code(int r) {
    switch (r) {
    case LUKS2_ENOTLUKS: case LUKS2_EDAMAGED: return "not-safe";
    case LUKS2_EUNSUP: return "settings";
    case LUKS2_EUNSURE: return "unsure";
    case LUKS2_ECONFLICT: return "in-use";                     /* another program changed it meanwhile */
    case LUKS2_EBADKEY: return "wrong";
    case LUKS2_ELAST: return "last-way";
    default: return "failed";
    }
}

static const char *fido_word(int r) {
    switch (r) {
    case FIDO_ERR_PIN_REQUIRED: return "pin-needed";
    case FIDO_ERR_PIN_INVALID: return "pin";
    case FIDO_ERR_PIN_BLOCKED: case FIDO_ERR_PIN_REPLUG: return "pin-locked";
    case FIDO_ERR_NO_CREDENTIAL: return "other-key";
    case FIDO_ERR_TIMEOUT: case FIDO_ERR_DENIED: return "no-touch";
    case FIDO_ERR_NO_HMAC: return "key-unsupported";
    case FIDO_ERR_CANCELLED: return "cancelled";
    case FIDO_ERR_IO: return "no-key";
    default: return "failed";
    }
}

/* a security key from lord-server, which finds it (or waits for one to be plugged in) and opens it: 0 and j->dev */
static int get_device(SJob *j, int want) {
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
    pthread_mutex_unlock(&mu);
    return ok ? 0 : -1;
}

static void on_status(void *ud, int st) {
    int *said = ud;
    if (st == FIDO_ST_TOUCH && !*said) { *said = 1; tell('t'); }
}

/* The PIN to use with the key that is plugged in, or j->err. A key that doesn't say what it is isn't taken for one without a PIN. making: a new way. Who types a PIN
 * for a key that has none is told, before any touch: without a word they would have a way that opens with a touch, and think that it asks for a PIN. To open it
 * is only a PIN too many */
static int pin_for(SJob *j, const char *typed, int making, const char **p) {
    FidoInfo fi;
    *p = NULL;
    if (!typed || !typed[0]) return 0;                       /* (a key that has one refuses to make a credential without it: ctap2.c) */
    int r = fido_get_info(j->dev, &fi);
    if (r != FIDO_OK) { j->err = fido_word(r); return -1; }
    if (fi.client_pin == 1) *p = typed;
    else if (making) { j->err = "pin-unset"; return -1; }
    return 0;
}

/* the volume key by a security key, from any slot but `except` */
static int open_by_key(SJob *j, const L2 *l, const char *pin, int except, uint8_t vk[L2_VK_LEN]) {
    L2SlotInfo s[L2_MAX_SLOTS];
    int n = luks2_slots(l, s), mine = 0;
    for (int i = 0; i < n; i++) mine += s[i].type == L2S_FIDO2 && s[i].usable && s[i].slot != except;
    if (!mine) { j->err = "other-key"; return -1; }
    uint8_t *secret = sm_alloc(32);
    if (!secret) { j->err = "failed"; return -1; }
    int ok = 0;
    for (int want = SAFE_DEV_ANY; !ok; want = SAFE_DEV_OTHER) {
        if (get_device(j, want)) { if (!cancelled(j)) j->err = want == SAFE_DEV_ANY ? "no-key" : j->err ? j->err : "other-key"; break; }
        const char *p, *why = "other-key";
        if (pin_for(j, pin, 0, &p)) break;
        for (int i = 0; i < n && !ok; i++) {
            L2Fido f;
            if (s[i].type != L2S_FIDO2 || !s[i].usable || s[i].slot == except || luks2_slot_fido(l, s[i].slot, &f)) continue;
            /* what our client can't ask for: a fingerprint, a long credential, another salt length */
            if (f.uv == 1 || f.cred_len > FIDO_CRED_MAX || f.salt_len != 32) { why = "key-unsupported"; continue; }
            int said = 0, r = FIDO_ERR_PIN_REQUIRED;
            if (f.pin != 1 || p) r = fido_hmac_secret(j->dev, f.rp, f.pin == 1 ? p : NULL, f.cred, f.cred_len, f.salt, secret, TOUCH_MS, on_status, &said);
            if (cancelled(j)) goto out;
            if (r == FIDO_ERR_NO_CREDENTIAL) continue;
            if (r != FIDO_OK) { why = fido_word(r); break; }
            tell('w');
            L2Key k = { .kind = L2K_FIDO2, .data = secret, .len = 32 };
            r = luks2_open(l, &k, s[i].slot, vk, NULL);
            sm_wipe(secret, 32);
            if (r == LUKS2_OK) ok = 1;
            else if (r != LUKS2_EBADKEY) { why = luks_code(r); break; }
        }
        if (!ok) { j->err = why; if (strcmp(why, "other-key")) break; }
    }
out:
    sm_free(secret);
    if (ok) j->err = NULL;
    return ok ? 0 : -1;
}

/* the volume key by a typed text, from any slot but `except` (-1: none is left out) */
static int open_by_text(SJob *j, const L2 *l, int way, const char *text, int except, uint8_t vk[L2_VK_LEN]) {
    if (!text || !text[0]) { j->err = "wrong"; return -1; }
    L2Key k = { .kind = way == SW_RECOVERY ? L2K_RECOVERY : L2K_PASSWORD, .data = text, .len = strlen(text) };
    int r = LUKS2_EBADKEY;
    if (except < 0) r = luks2_open(l, &k, -1, vk, NULL);
    else {
        L2SlotInfo s[L2_MAX_SLOTS];
        int n = luks2_slots(l, s);
        uint64_t work = 0;             /* the bound luks2_open has for one call, here for all of them together */
        for (int i = 0; i < n && r != LUKS2_OK; i++) {
            if (s[i].slot == except || !s[i].usable || s[i].type != (way == SW_RECOVERY ? L2S_RECOVERY : L2S_PASSWORD)) continue;
            if (s[i].argon2 && (work += (uint64_t)s[i].kib * s[i].passes) > L2_ARGON_WORK_OPEN) break;
            if (cancelled(j)) return -1;
            r = luks2_open(l, &k, s[i].slot, vk, NULL);
        }
        if (r != LUKS2_OK && r != LUKS2_EIO && r != LUKS2_ENOMEM) r = LUKS2_EBADKEY;
    }
    if (r != LUKS2_OK) { j->err = r == LUKS2_ENOSLOT ? "wrong" : luks_code(r); return -1; }
    return 0;
}

static int open_way(SJob *j, const L2 *l, int except, uint8_t vk[L2_VK_LEN]) {
    if (j->way == SW_KEY) return open_by_key(j, l, j->pin, except, vk);
    return open_by_text(j, l, j->way == SW_PASSWORDS ? SW_PASSWORD : j->way, j->text, except, vk);
}

/* a new credential on a security key, and the secret it gives for a new salt */
static int new_key(SJob *j, const char *typed, L2Fido *f, uint8_t *secret) {
    if (get_device(j, SAFE_DEV_NEW)) { if (!cancelled(j)) j->err = "no-key"; return -1; }
    const char *p;
    if (pin_for(j, typed, 1, &p)) return -1;
    memset(f, 0, sizeof *f);
    snprintf(f->rp, sizeof f->rp, "%s", L2_FIDO_RP);
    uint8_t cred[FIDO_CRED_MAX];
    int said = 0, r = fido_make_credential(j->dev, f->rp, p, cred, &f->cred_len, TOUCH_MS, on_status, &said);
    if (r == FIDO_OK && !cancelled(j)) {
        memcpy(f->cred, cred, f->cred_len);
        f->salt_len = 32;
        f->pin = p != NULL; f->up = 1; f->uv = 0;
        said = 0;
        r = vc_random(f->salt, 32) ? FIDO_ERR_IO : fido_hmac_secret(j->dev, f->rp, p, f->cred, f->cred_len, f->salt, secret, TOUCH_MS, on_status, &said);
    }
    if (cancelled(j)) return -1;
    if (r != FIDO_OK) { j->err = fido_word(r); return -1; }
    tell('w');
    return 0;
}

static void password_cost(L2Kdf *k) {
    VKdf v;
    vf_calibrate(700, &v, NULL);
    k->kib = v.m_kib < L2_NEW_KIB_MIN ? L2_NEW_KIB_MIN : v.m_kib;
    k->passes = v.t_cost < L2_NEW_PASSES_MIN ? L2_NEW_PASSES_MIN : v.t_cost;
    k->lanes = 1;
}

static int bad(SJob *j, int r) { if (r != LUKS2_OK) { j->err = luks_code(r); return 1; } return 0; }

static int add_recovery(SJob *j, L2 *l, const uint8_t *vk, int *slot) {
    if (bad(j, luks2_recovery_new(j->rec))) return -1;
    L2Key k = { .kind = L2K_RECOVERY, .data = j->rec, .len = strlen(j->rec) };
    return bad(j, luks2_add(l, vk, &k, NULL, slot)) ? -1 : 0;
}

/* the one place the volume key leaves this process */
static int give_key(SJob *j, int *out, const uint8_t *vk) {
    ssize_t w;
    if (cancelled(j)) return -1;
    do w = write(*out, vk, L2_VK_LEN); while (w < 0 && errno == EINTR);
    close(*out);
    *out = -1;
    if (w != L2_VK_LEN) { j->err = "failed"; return -1; }
    return 0;
}

static L2 *do_create(SJob *j, const L2Io *io, uint8_t *vk, uint8_t *secret) {
    L2 *l = NULL;
    L2Fido f;
    L2Kdf kdf = { 0, 0, 0 };
    int pass = j->text && j->text[0];
    if (!pass && !j->with_key) { j->err = "failed"; return NULL; }
    if (j->with_key && new_key(j, j->pin, &f, secret)) return NULL;
    L2Key kk = { .kind = L2K_FIDO2, .data = secret, .len = 32, .fido = &f };
    if (pass) password_cost(&kdf);
    L2Key kp = { .kind = L2K_PASSWORD, .data = j->text, .len = pass ? strlen(j->text) : 0 };
    if (cancelled(j) || bad(j, luks2_create_growing(io, SAFE_SECTOR, j->max, pass ? &kp : &kk, pass ? &kdf : NULL, vk, &l))) return NULL;
    if ((pass && j->with_key && bad(j, luks2_add(l, vk, &kk, NULL, NULL))) || add_recovery(j, l, vk, NULL) || give_key(j, &j->out, vk)) {
        if (j->err && !strcmp(j->err, "unsure")) j->err = "failed";      /* lord-server deletes the file */
        luks2_free(l);
        return NULL;
    }
    return l;
}

static void do_change(SJob *j, L2 *l, uint8_t *vk, uint8_t *secret) {
    L2SlotInfo s[L2_MAX_SLOTS];
    int n = luks2_slots(l, s);
    if (j->op == SJ_REMOVE) {
        /* the recovery key is replaced, never removed, and a password or a security key only while another one stays */
        int found = 0, others = 0;
        for (int i = 0; i < n; i++) {
            if (s[i].slot == j->slot) found = s[i].type == L2S_PASSWORD || s[i].type == L2S_FIDO2;
            else others += s[i].usable && (s[i].type == L2S_PASSWORD || s[i].type == L2S_FIDO2);
        }
        if (!found) { j->err = "failed"; return; }
        if (!others) { j->err = "last-way"; return; }
        if (open_way(j, l, j->slot, vk) || cancelled(j)) return;
        int r = luks2_remove(l, j->slot);
        if (r == LUKS2_ELEFT) j->left = "data";              /* it is out: that is what is answered */
        else bad(j, r);
        return;
    }
    if (open_way(j, l, -1, vk) || cancelled(j)) return;
    if (j->op == SJ_RECOVERY) {
        int left = LUKS2_OK;
        if (bad(j, luks2_recovery_new(j->rec))) return;
        L2Key k = { .kind = L2K_RECOVERY, .data = j->rec, .len = strlen(j->rec) };
        int r = luks2_renew_recovery(l, vk, &k, &left);
        /* a key that is in the file, or may be, always reaches the person, with what is known of it and of the old one */
        if (r == LUKS2_EUNSURE) j->left = "unsure";
        else if (bad(j, r)) sm_wipe(j->rec, sizeof j->rec);
        else j->left = left == LUKS2_ELEFT ? "data" : left ? "old" : NULL;
        return;
    }
    if (j->with_key) {
        L2Fido f;
        if (new_key(j, j->npin, &f, secret)) return;
        L2Key k = { .kind = L2K_FIDO2, .data = secret, .len = 32, .fido = &f };
        bad(j, luks2_add(l, vk, &k, NULL, &j->made));
        return;
    }
    if (!j->npass || !j->npass[0]) { j->err = "short"; return; }
    L2Kdf kdf;
    password_cost(&kdf);
    if (cancelled(j)) return;
    L2Key k = { .kind = L2K_PASSWORD, .data = j->npass, .len = strlen(j->npass) };
    bad(j, luks2_add(l, vk, &k, &kdf, &j->made));
}

static void work(SJob *j, uint8_t *vk, uint8_t *secret) {
    L2Io io;
    L2 *l = NULL;
    if (luks2_io_fd(&io, j->file)) { j->err = "not-safe"; return; }
    if (j->op == SJ_CREATE) l = do_create(j, &io, vk, secret);
    else {
        if (bad(j, luks2_load(&io, SAFE_ARGON_KIB, &l, NULL))) return;
        luks2_info(l, &j->info);
        if (j->info.sector_size != SAFE_SECTOR || j->info.data_off % SAFE_SECTOR || !j->info.data_len) { j->err = "settings"; luks2_free(l); return; }
        if (j->way == SW_PASSWORDS) {      /* the item is Passwords': the main loop reads it, by the safe's own id */
            pthread_mutex_lock(&mu);
            j->waits_item = 1;
            pthread_mutex_unlock(&mu);
            tell('p');
            pthread_mutex_lock(&mu);
            while (j->waits_item) pthread_cond_wait(&cv, &mu);
            pthread_mutex_unlock(&mu);
        }
        if (j->op == SJ_OPEN) {
            if (!j->err && !cancelled(j) && !open_way(j, l, -1, vk)) {
                /* what a cut left. A disk that doesn't take it doesn't keep the safe from opening. One with both copies isn't written to open it */
                if (j->info.one_copy) j->one = luks2_repair(l) == LUKS2_EIO;
                give_key(j, &j->out, vk);
            }
        } else if (j->op == SJ_TWIN) {
            /* a new file beside it with the same ways (luks2_twin), for a copy that is as small as what it holds. The first file is never written: its descriptor can't */
            L2Io to;
            L2 *n = NULL;
            uint64_t max = j->info.max > j->info.data_len ? j->info.max : j->info.data_len;
            if (luks2_io_fd(&to, j->file2)) j->err = "failed";
            else if (!j->err && !open_way(j, l, -1, vk) && !cancelled(j) && !bad(j, luks2_twin(l, &to, max, &n)) && !bad(j, luks2_check_vk(n, vk)) && !give_key(j, &j->out, vk)) {
                give_key(j, &j->out2, vk);
                luks2_info(n, &j->info2);
            }
            luks2_free(n);
        } else if (j->op != SJ_INFO) do_change(j, l, vk, secret);
    }
    if (l) { luks2_info(l, &j->info); if (j->op == SJ_CREATE || j->op == SJ_ADD || j->op == SJ_REMOVE || j->op == SJ_RECOVERY) j->one = j->info.one_copy; j->nsl = luks2_slots(l, j->sl); luks2_free(l); }
}

static void *job_thread(void *arg) {
    SJob *j = arg;
    uint8_t *vk = sm_alloc(L2_VK_LEN), *secret = sm_alloc(32);
    if (vk && secret) work(j, vk, secret); else j->err = "failed";
    sm_free(vk);
    sm_free(secret);
    tell('d');
    return NULL;
}

/* ================= in lord-vault's loop ================= */

static void start_next(void) {
    while (!run && queue) {
        SJob *j = queue;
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

/* the item of Passwords that keeps this safe's password: known by the safe's own id, so a file that moved is still found */
static VEntry *item_of(const char *uuid) {
    Vault *v = &vaults[V_MAIN];
    if (!v->unlocked || !uuid[0]) return NULL;
    for (int i = 0; i < v->m.n; i++) {
        VEntry *e = v->m.e[i];
        const char *u = vm_field(e, "safe_id"), *p = vm_field(e, "password");
        if (!e->trash && !e->sealed && !e->mailkey && e->cat && !strcmp(e->cat, "safe") && u && !strcmp(u, uuid) && p && p[0]) return e;
    }
    return NULL;
}

static void field(VjB *b, const char *k, const char *t, const char *v) {
    vb_sep(b); vb_open(b, '{');
    vb_ks(b, "k", k); vb_ks(b, "t", t); vb_ks(b, "v", v);
    vb_close(b, '}');
}

static int keep_password(SJob *j) {
    Vault *v = &vaults[V_MAIN];
    if (!v->unlocked) return 0;
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_ks(&b, "cat", "safe");
    vb_ks(&b, "title", j->title ? j->title : "");
    vb_key(&b, "f");
    vb_open(&b, '[');
    field(&b, "password", "hidden", j->text);
    field(&b, "safe_file", "text", j->where ? j->where : "");
    field(&b, "safe_id", "text", j->info.uuid);
    vb_close(&b, ']');
    vb_close(&b, '}');
    Vj p;
    int ok = 0;
    if (!b.oom && !vj_parse(&p, b.p, b.n)) {
        VEntry *e = NULL;
        char err[64], id[33] = "";
        if (!vm_upsert(&v->m, &p, 0, &e, err, sizeof err)) {
            if (e) snprintf(id, sizeof id, "%s", e->id);      /* before saving: the items may be read again there (vkdbx.c) */
            ok = vault_save(v) == VF_OK;
            if (!ok && id[0]) vm_remove(&v->m, id);
        }
        vj_free(&p);
    }
    vb_free(&b);
    if (ok) broadcast_event("{\"ev\":\"changed\",\"v\":\"main\"}");
    return ok;
}

static void finish(SJob *j) {
    pthread_mutex_lock(&mu);
    run = NULL;
    pthread_mutex_unlock(&mu);
    on_key = 0;
    if (j->err) reply_err(j->c, j->id, j->err);
    else {
        int kept = j->op == SJ_CREATE ? j->keep && keep_password(j) : vaults[V_MAIN].unlocked ? item_of(j->info.uuid) != NULL : -1;
        VjB b;
        vb_init(&b);
        vb_open(&b, '{');
        vb_kb(&b, "ok", 1);
        vb_ks(&b, "uuid", j->info.uuid);
        vb_kn(&b, "off", (double)j->info.data_off);
        vb_kn(&b, "len", (double)j->info.data_len);
        if (j->info.max > j->info.data_len) vb_kn(&b, "max", (double)j->info.max); else if (j->info.max) vb_kn(&b, "max", (double)j->info.data_len);
        if (j->op == SJ_TWIN) { vb_kn(&b, "len2", (double)j->info2.data_len); vb_kn(&b, "max2", (double)j->info2.max); }
        vb_ki(&b, "kept", kept);
        if (j->rec[0]) vb_ks(&b, "recovery", j->rec);
        if (j->op == SJ_ADD) vb_ki(&b, "made", j->made);
        if (j->left) vb_ks(&b, "left", j->left);
        if (j->one) vb_kb(&b, "one", 1);
        vb_key(&b, "slots");
        vb_open(&b, '[');
        for (int i = 0; i < j->nsl; i++) {
            const char *k = j->sl[i].type == L2S_FIDO2 ? "key" : j->sl[i].type == L2S_RECOVERY ? "recovery" : j->sl[i].type == L2S_PASSWORD ? "password" : NULL;
            if (!k) continue;
            vb_sep(&b); vb_open(&b, '{');
            vb_ki(&b, "slot", j->sl[i].slot);
            vb_ks(&b, "kind", k);
            vb_close(&b, '}');
        }
        vb_close(&b, ']');
        vb_close(&b, '}');
        reply(j->c, j->id, &b);
    }
    job_free(j);
    start_next();
}

void safevault_dispatch(void) {
    char buf[16];
    ssize_t n = read(note[0], buf, sizeof buf);
    for (ssize_t i = 0; i < n; i++) {
        SJob *j = run;
        if (!j) continue;
        char ev[96];
        if (buf[i] == 'd') { finish(j); continue; }
        if (buf[i] == 'p') {
            VEntry *e = item_of(j->info.uuid);
            Vault *v = &vaults[V_MAIN];
            if (!v->unlocked) j->err = "vault-locked";
            else if (!e) j->err = "not-kept";
            else { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); v->last_use = t.tv_sec * 1e3 + t.tv_nsec / 1e6; j->text = sm_strdup(vm_field(e, "password")); }
            pthread_mutex_lock(&mu);
            j->waits_item = 0;
            pthread_cond_broadcast(&cv);
            pthread_mutex_unlock(&mu);
            continue;
        }
        if (buf[i] == 'k') { on_key = 1; snprintf(ev, sizeof ev, "{\"ev\":\"safe\",\"rid\":%u,\"st\":\"device\",\"want\":%d}", j->rid, j->want); }
        else { if (buf[i] == 'w') on_key = 0; snprintf(ev, sizeof ev, "{\"ev\":\"safe\",\"rid\":%u,\"st\":\"%s\"}", j->rid, buf[i] == 't' ? "touch" : "work"); }
        system_event_fds(ev, NULL, 0);
    }
}

static int way_of(const char *s) {
    return !strcmp(s, "password") ? SW_PASSWORD : !strcmp(s, "key") ? SW_KEY : !strcmp(s, "recovery") ? SW_RECOVERY : SW_NONE;
}

static int take_fd(VMsg *m, int i) { if (i >= m->nfds) return -1; int fd = m->fds[i]; m->fds[i] = -1; return fd; }
static char *plain(const Vj *j, const char *k) { char *s = vj_gets(j, 0, k), *o = s ? strdup(s) : NULL; sm_free(s); return o; }

static void cancel(unsigned rid) {
    pthread_mutex_lock(&mu);
    SJob *j = run && run->rid == rid ? run : NULL;
    for (SJob *q = queue; q && !j; q = q->next) if (q->rid == rid) j = q;
    if (j) j->cancelled = 1;
    int dev = j && j == run ? j->dev : -1;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    if (dev >= 0) fido_cancel(dev);
}

int safevault_handle(Chan *c, uint32_t id, const char *op, const Vj *j, VMsg *m, int own) {
    if (strncmp(op, "safe-", 5)) return 0;
    static const struct { const char *n; int op; } ops[] = { { "safe-create", SJ_CREATE }, { "safe-open", SJ_OPEN }, { "safe-info", SJ_INFO },
                                                             { "safe-add", SJ_ADD }, { "safe-remove", SJ_REMOVE }, { "safe-recovery", SJ_RECOVERY }, { "safe-twin", SJ_TWIN } };
    if (!own) { reply_err(c, id, "unknown-op"); return 1; }
    unsigned rid = (unsigned)vj_getn(j, 0, "rid", 0);
    int what = 0, waiting = 0;
    for (size_t i = 0; i < sizeof ops / sizeof *ops; i++) if (!strcmp(op, ops[i].n)) what = ops[i].op;
    for (SJob *q = queue; q; q = q->next) waiting++;
    if (!what || waiting >= MAX_JOBS || (note[0] < 0 && pipe2(note, O_CLOEXEC | O_NONBLOCK))) { reply_err(c, id, what ? "failed" : "unknown-op"); return 1; }
    SJob *s = calloc(1, sizeof *s);
    if (!s) { reply_err(c, id, "failed"); return 1; }
    s->c = c; s->id = id; s->rid = rid; s->op = what; s->dev = -1; s->made = -1;
    s->file = take_fd(m, 0);
    s->out = what == SJ_CREATE || what == SJ_OPEN || what == SJ_TWIN ? take_fd(m, 1) : -1;
    s->file2 = what == SJ_TWIN ? take_fd(m, 2) : -1;
    s->out2 = what == SJ_TWIN ? take_fd(m, 3) : -1;
    char w[16] = "";
    int change = what == SJ_ADD || what == SJ_REMOVE || what == SJ_RECOVERY;
    vj_getsbuf(j, 0, change ? "proof" : "way", w, sizeof w);
    s->way = way_of(w);
    if ((what == SJ_OPEN || what == SJ_TWIN) && !strcmp(w, "passwords")) s->way = SW_PASSWORDS;
    if (what == SJ_CREATE) s->way = SW_NONE;
    s->text = vj_gets(j, 0, change ? s->way == SW_RECOVERY ? "proofRecovery" : "proofPassword" : s->way == SW_RECOVERY ? "recovery" : "password");
    s->pin = vj_gets(j, 0, change ? "proofPin" : "pin");
    if (what == SJ_ADD) { s->npass = vj_gets(j, 0, "password"); s->npin = vj_gets(j, 0, "pin"); }
    s->with_key = vj_getb(j, 0, "key", 0);
    s->keep = vj_getb(j, 0, "keep", 0) && s->text && s->text[0];
    s->slot = (int)vj_getn(j, 0, "slot", -1);
    double max = vj_getn(j, 0, "max", 0);
    s->max = max > 0 && max <= (double)L2_GROW_MAX ? (uint64_t)max : 0;
    s->title = plain(j, "title");
    s->where = plain(j, "where");
    const char *no = s->file < 0 || (what <= SJ_OPEN && s->out < 0) || ((change || what == SJ_OPEN || what == SJ_TWIN) && !s->way) || (what == SJ_TWIN && (s->out < 0 || s->file2 < 0 || s->out2 < 0)) ? "failed"
                   : (s->keep || s->way == SW_PASSWORDS) && !vaults[V_MAIN].unlocked ? "vault-locked" : NULL;
    if (no) { reply_err(c, id, no); job_free(s); return 1; }
    SJob **q = &queue;
    while (*q) q = &(*q)->next;
    *q = s;
    start_next();
    return 1;
}

int safevault_ctl(const char *op, const Vj *j, VMsg *m) {
    if (!strcmp(op, "safe-cancel")) { cancel((unsigned)vj_getn(j, 0, "rid", 0)); return 1; }
    if (strcmp(op, "safe-device")) return 0;
    pthread_mutex_lock(&mu);
    if (run && run->want && !run->dev_answer && run->rid == (unsigned)vj_getn(j, 0, "rid", 0)) {
        run->dev = take_fd(m, 0);
        run->dev_answer = 1;
        pthread_cond_broadcast(&cv);
    }
    pthread_mutex_unlock(&mu);
    return 1;
}
