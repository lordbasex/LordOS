/* vkdbx.c — see vkdbx.h. */
#include "vkdbx.h"
#include "kdbxmap.h"
#include "kways.h"
#include "smem.h"
#include "vcrypto.h"
#include "monocypher.h"
#include "vlist.h"
#include "../pkg/crypto.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define FILE_MAX_BYTES (640u << 20)
#define M_VAULT "LordOS_Vault"
#define M_WAYS "LordOS_Ways"
#define M_BASE "LordOS_Base"
/* v-<id>/answer: "1" or "2", the slot of the YubiKey that opened it the last time. That there is one says that the vault needs it */
#define ANSWER "answer"
#define PROOF_MS 180000

int vault_place_fd = -1;
int vault_no_place;

#ifdef VKDBX_TEST
int (*vkdbx_step)(const char *where);                      /* tests/vkdbx_test.c: 1 makes that step fail */
#define FAILS(where) (vkdbx_step && vkdbx_step(where))
#else
#define FAILS(where) 0
#endif

/* what the file's own key is made from. It is only known here (the file doesn't say it) */
enum { KM_PASSWORD = 0, KM_BOTH, KM_KEYFILE, KM_RECOVERY };

/* How the vault opens, all of it: the file's key, the ring key, the ways that lead to it and their names. It changes whole,
 * in change_keys, or not at all. In smem. */
typedef struct {
    uint8_t comp[32], ring[32];
    int main, has_ring;
    int rec_new;                                /* there is a recovery key the person hasn't said they kept */
    int to4;                                    /* for change_keys: from 3.1 to 4.1 as well */
    /* a YubiKey's answer is part of comp, and it is the one to this salt (KdbxKept). check: what the person types, for same_factors; check_at: the day of the file's key then */
    int answer; uint8_t salt[32];
    int has_check; uint8_t check_n[16], check[32]; int64_t check_at;
    KWays w;
    char *labels;                               /* {"<8 bytes of the way's salt, hex>":{"l":label,"c":created}} */
} Opens;

/* A vault that needs its password and a key (kways.h, version 2), while it is being changed: the password's key and what the keys that are here
 * answered. In smem, and only while what the person showed lasts (PROOF_MS): with it the other keys, which aren't here, go on opening it. */
typedef struct { uint8_t pwkey[32], hs[KWAYS_MAX][32]; int n; } BothKey;

/* Mail's private keys: each computer has a file of its own, and the vault has the key of every one of those files. id: the
 * file's, mail-<id>.lvault; here: it is on this computer; was: what it had when it was read or saved */
#define MAIL_MAX 64
typedef struct { char id[17]; uint8_t key[32]; int here, bad; char *was; } MailFile;

#define RING 8
typedef struct Kd {
    /* Whose everything kept in our folder is: 32 hex digits, random, made with the vault and inside its encrypted part. What is
     * in v-<id> is this vault's; nothing outside it is read, joined or removed for it, whatever the file says. A file another
     * program made gets one when it is first opened here, and has it inside from the first save on */
    char id[33];
    int id_in;                                  /* it is in the file already */
    int untold;                                 /* lord-server doesn't know yet whose the vault in that place is */
    char from[33];                              /* the id this place gave it before the file had one: what is kept under it is still to be brought here */
    char pend[80];                              /* where changes that can't be saved go: v-<id>/pending….kdbx */
    KdbxDoc d;                                  /* always the one v->m was read from */
    Opens *o;
    uint8_t *maybe; int maybe_main;             /* the key of a change whose end wasn't confirmed: the file has one or the other */
    MailFile mf[MAIL_MAX]; int nmf;
    int mail_bad, mail_lost;                    /* one that can't be read; one the vault has no key for (it isn't touched) */
    KSnap base;                                 /* what the file had the last time it was read or saved */
    KSnap ring[RING]; int nring;                /* and the times before, the newest first: for a file that hasn't seen that one */
    int unseen;                                 /* the last version seen here couldn't be compared with the file: it is kept apart */
    int dirty;                                  /* d has changes the file doesn't, for now or waiting (waiting, why) */
    int waiting; char why[24];
    int behind, otherkey, damaged;              /* the file has a version that isn't in d: read before anything is saved */
    int other_both;                             /* otherkey: by what that file says, it asks for a password and a key */
    int stale, lost_ways, older;
    int apart;                                  /* the next "good" sets the last version of before apart */
    int unmerged;                               /* changes of this vault kept here that couldn't be opened, or joined yet: how many */
    int ro; const char *why_ro;
    double proved;                              /* the person showed again who they are, to change how it opens */
    int by_rec;                                 /* with the recovery key */
    BothKey *both;                              /* and with what, when it was a password and a key */
    int leftover;                               /* copies here that a key taken away still opens, and couldn't be removed */
    KConflict *cf; int ncf;
    KdbxReady *ready; pthread_t th; int th_on;
} Kd;

static int64_t now_s(void) { return (int64_t)time(NULL); }
static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
static void hexs(const uint8_t *b, size_t n, char *o) { for (size_t i = 0; i < n; i++) snprintf(o + 2 * i, 3, "%02x", b[i]); }
/* who a document says it is, as this code writes it: 32 hex digits, in lower case. 0 and "" when it says nothing, or something else:
 * it is read from a file and becomes a folder's name, so every use of a file's identity goes through here */
static int doc_id(const KdbxDoc *d, char o[33]) {
    const char *in = kdbxw_custom(kdbxw_meta(d), M_VAULT);
    o[0] = 0;
    if (!in || strlen(in) != 32 || strspn(in, "0123456789abcdefABCDEF") != 32) return 0;
    for (int i = 0; i < 33; i++) o[i] = in[i] >= 'A' && in[i] <= 'F' ? (char)(in[i] + 32) : in[i];
    return 1;
}
static int doc_is(const KdbxDoc *d, const char *id) { char o[33]; return doc_id(d, o) && !strcmp(o, id); }
int vp_kdbx(const Vault *v) { return v->unlocked && v->k; }

/* ================= lord-server, over the place's socket ================= */

/* one question, answered: the answer's JSON in rep, its descriptor in *fd. 0, or -1 (err: what lord-server says) */
static int rpc_lost;                                       /* the last one got no answer: it may have been done */
static int rpc(const char *json, int *fd, char *rep, size_t rn, char *err, size_t errn) {
    static uint32_t next = 1;
    if (fd) *fd = -1;
    rep[0] = 0;
    snprintf(err, errn, "io");
    rpc_lost = 0;
    if (vault_place_fd < 0 || FAILS(json)) return -1;
    uint32_t id = next++;
    if (vw_send(vault_place_fd, VW_REQ, id, json, strlen(json), NULL, 0)) return -1;
    double end = mono() + 60000;                         /* a stick syncing a large file takes its time */
    for (;;) {
        struct pollfd p = { vault_place_fd, POLLIN, 0 };
        int left = (int)(end - mono());
        int r = left > 0 ? poll(&p, 1, left) : 0;
        if (r < 0 && errno == EINTR) continue;
        VMsg m;
        if (r <= 0) { rpc_lost = 1; return -1; }
        if (vw_recv(vault_place_fd, &m, &vw_malloc)) { close(vault_place_fd); vault_place_fd = -1; rpc_lost = 1; return -1; }
        int ours = m.id == id && m.json;
        if (ours) {
            snprintf(rep, rn, "%.*s", (int)(m.len < rn ? m.len : rn - 1), m.json);
            if (fd && m.nfds > 0) { *fd = m.fds[0]; m.fds[0] = -1; }
        }
        vw_msg_free(&m, &vw_malloc);
        if (ours) break;                                 /* the answer to one that was given up: thrown away */
    }
    /* {"ok":true,…} or {"error":"code"}, always in that order (vplace.c), read without asking for memory: an answer that says
     * "done" is never taken for a failure */
    int bad = strncmp(rep, "{\"ok\":true", 10) != 0;
    if (bad) {
        size_t l = !strncmp(rep, "{\"error\":\"", 10) ? strcspn(rep + 10, "\"") : 0;
        if (l && l < errn) snprintf(err, errn, "%.*s", (int)l, rep + 10); else rpc_lost = 1;
    }
    if (!bad && FAILS("no-answer")) { bad = 1; rpc_lost = 1; snprintf(err, errn, "io"); }
    if (bad && fd && *fd >= 0) { close(*fd); *fd = -1; }
    if (!bad) err[0] = 0;
    return bad ? -1 : 0;
}

static int rpc_to(const char *op, unsigned to, const char *more, int *fd, char *rep, size_t rn, char *err, size_t errn) {
    char j[300];
    snprintf(j, sizeof j, "{\"op\":\"%s\",\"to\":%u%s}", op, to, more ? more : "");
    return rpc(j, fd, rep, rn, err, errn);
}

static char where_s[16384];
int vp_unknown;
const char *vp_where(void) {
    char err[64];
    vp_unknown = 0;
    if (vault_place_fd < 0 && vault_no_place) return where_s[0] = 0, NULL;
    if (rpc("{\"op\":\"where\"}", NULL, where_s, sizeof where_s, err, sizeof err) || strstr(where_s, "\"state\":\"unknown\"") == where_s + 11) return vp_unknown = 1, where_s[0] = 0, NULL;
    return strstr(where_s, "\"state\":\"none\"") == where_s + 11 ? NULL : where_s;
}

/* whose the vault in that place is, as far as is known without opening it: "" or its id */
static void where_vault(char id[33]) {
    const char *p = strstr(where_s, "\"vault\":\"");
    id[0] = 0;
    if (p && strspn(p + 9, "0123456789abcdef") == 32 && p[41] == '"') { memcpy(id, p + 9, 32); id[32] = 0; }
}

static uint8_t *read_all(int fd, size_t *n) {
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 1 || st.st_size > (off_t)FILE_MAX_BYTES) return NULL;
    uint8_t *b = malloc((size_t)st.st_size);              /* encrypted: it needs no arena */
    size_t at = 0;
    while (b && at < (size_t)st.st_size) {
        ssize_t r = pread(fd, b + at, (size_t)st.st_size - at, (off_t)at);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) { free(b); return NULL; }
        at += (size_t)r;
    }
    *n = at;
    return b;
}

/* these bytes in a memory file, handed over: op is "save", "stage" or "new". 0, 1 (another program changed the file: its
 * version in *fdout), -1. "stage" gives in *fdout the new file, read from the disk */
static int hand(const char *op, unsigned to, int again, const uint8_t *b, size_t n, int *fdout, char *err, size_t errn) {
    char rep[512], j[300], hex[65];
    uint8_t h[32];
    int fd = -1;
    if (fdout) *fdout = -1;
    if (rpc("{\"op\":\"buf\"}", &fd, rep, sizeof rep, err, errn) || fd < 0) { snprintf(err, errn, "io"); return -1; }
    int bad = vault_write_all(fd, b, n);
    close(fd);
    if (bad) { snprintf(err, errn, "io"); return -1; }
    sha256(b, n, h);
    hexs(h, 32, hex);
    snprintf(j, sizeof j, "{\"op\":\"%s\",\"to\":%u,\"size\":%zu,\"sha\":\"%s\"%s}", op, to, n, hex, again ? ",\"again\":true" : "");
    if (rpc(j, fdout, rep, sizeof rep, err, errn)) return -1;
    return strstr(rep, "\"changed\":true") ? 1 : 0;
}

/* ================= what the next request is for ================= */

typedef struct {
    int what; unsigned to; double at;
    int later;                                           /* VA_COPY: the version that was the last when an older one was put back */
    int leave;                                           /* the vault before stays where it is, forgotten */
    char *names, *title;
    KLook look;
    char slot[17];                                       /* VA_CHANGE: the way being taken off, or "" */
    int both;                                            /* VA_CHANGE: 1, it is to need the password and a key; 0, it isn't any more; -1, as it was */
    char sure[65];                                       /* VA_REKEY: it was them who changed how it opens, elsewhere: the file they were told of (file_mark) */
    uint8_t hs[KWAYS_MAX][32]; int nhs, made;            /* both == 1: what the keys that were touched answered; how many were made for this */
    KWKeep g[KWAYS_MAX]; uint8_t gid[KWAYS_MAX][8]; char gl[KWAYS_MAX][64]; int ng;     /* the ways that were proved, to keep */
} Armed;
static Armed *arm;

static unsigned arm_gen = 1;                             /* another number each time something is prepared or given up */

/* only between requests (vault.c): while one is handled, what was prepared doesn't go away by itself */
void va_tick(void) { if (arm && mono() - arm->at > 900000) va_disarm(); }
int va_armed(void) { return arm ? arm->what : VA_NONE; }
int va_named(const char *l) { for (int i = 0; arm && i < arm->ng; i++) if (!strcmp(arm->gl[i], l)) return 1; return 0; }
int va_both(void) { return arm && arm->what == VA_CHANGE && arm->both == 1; }
unsigned va_gen(void) { return arm_gen; }
static char outs[KWAYS_MAX][17];
static int nouts;
const char *va_outs(const Vault *v, const Vj *j) {
    int t = v->k ? vj_get(j, 0, "out") : -1;
    char *s = t >= 0 ? vj_str(j, t) : NULL, w[17];           /* "id,id", from the closed table of secret/secuse_app.c */
    size_t n = s ? strlen(s) : 0;
    const char *err = t >= 0 && (!s || !v->k->o || (n && n % 17 != 16) || n > 17 * KWAYS_MAX) ? "bad-request" : NULL;
    nouts = 0;
    for (size_t at = 0; !err && at < n; at += 17) {
        int is = 0;
        for (int k = 0; k < v->k->o->w.n; k++) { hexs(v->k->o->w.w[k].salt, 8, w); is |= v->k->o->w.w[k].type == KW_BOTH && !memcmp(s + at, w, 16); }
        if (s[at + 16] && s[at + 16] != ',') err = "bad-request";
        else if (!is) err = "changed-now";                   /* the ways changed while the window was open: they choose again, from what there is */
        else snprintf(outs[nouts++], 17, "%.16s", s + at);
    }
    sm_free(s);
    if (err) nouts = 0;
    return err;
}
static int out_is(const char *id) { for (int i = 0; i < nouts; i++) if (!strcmp(outs[i], id)) return 1; return 0; }
int va_out(const uint8_t id[8]) { char s[17]; hexs(id, 8, s); return arm && arm->what == VA_CHANGE && !strcmp(arm->slot, s) ? 2 : out_is(s); }
void va_disarm(void) {
    if (!arm) return;
    arm_gen++;
    sm_free(arm->names);
    sm_free(arm->title);
    sm_free(arm);
    arm = NULL;
}

/* ================= the ways to open ================= */

static Opens *opens_dup(const Opens *o) {
    Opens *n = sm_alloc(sizeof *n);
    if (!n) return NULL;
    *n = *o;
    n->labels = sm_strdup(o->labels);
    if (o->labels && !n->labels) { sm_free(n); return NULL; }
    return n;
}
static void opens_free(Opens *o) { if (o) { sm_free(o->labels); sm_free(o); } }

/* the name and date of a way or of the file's key ("main") */
static void label_get(const Opens *o, const char *id, char *l, size_t n, uint64_t *created) {
    Vj j;
    l[0] = 0;
    *created = 0;
    if (!o || !o->labels || vj_parse(&j, o->labels, strlen(o->labels))) return;
    int at = vj_get(&j, 0, id);
    if (at >= 0) { vj_getsbuf(&j, at, "l", l, n); double c = vj_getn(&j, at, "c", 0); *created = c > 0 && c < 1e12 ? (uint64_t)c : 0; }
    vj_free(&j);
}

static void way_id(const KWay *w, char id[17]) { hexs(w->salt, 8, id); }

/* writes a name, and forgets those of ways that are gone. 0, or -1 */
static int label_set(Opens *o, const char *id, const char *l) {
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    for (int i = -1; i < o->w.n; i++) {
        char w[17] = "main", old[64];
        uint64_t c;
        if (i >= 0) way_id(&o->w.w[i], w);
        label_get(o, w, old, sizeof old, &c);
        if (!strcmp(w, id)) { snprintf(old, sizeof old, "%s", l); c = (uint64_t)now_s(); }
        if (!c && !old[0]) continue;
        vb_key(&b, w);
        vb_open(&b, '{');
        vb_ks(&b, "l", old);
        vb_kn(&b, "c", (double)c);
        vb_close(&b, '}');
    }
    vb_close(&b, '}');
    if (b.oom) { vb_free(&b); return -1; }
    sm_free(o->labels);
    o->labels = b.p;
    return 0;
}

/* How this document opens, from what is in it and the key that opened it: OR_STALE, its wraps are of another password (a
 * program changed it); OR_COPY, it had none, and ours are right; OR_LOST, none that is any good. -1 without memory. */
enum { OR_STALE = 1, OR_COPY = 2, OR_LOST = 4 };
static int copy_ways(const char *id, KWays *w);

/* the keys of Mail's files that this M_WAYS has, added to the ones known: none is ever left out for another one */
static int mail_learn_one(Kd *k, const char *id, const char *b64) {
    uint8_t x[8];
    size_t n = 0;
    if (strlen(id) != 16 || strspn(id, "0123456789abcdef") != 16 || vault_hex(id, x, 8) || !b64) return 0;     /* it becomes a file name */
    uint8_t *b = b64_decode(b64, strlen(b64), &n);
    int at = 0, r = 0;
    while (at < k->nmf && strcmp(k->mf[at].id, id)) at++;
    if (b && n == 32 && at == k->nmf) {
        if (k->nmf == MAIL_MAX) r = -1;
        else { MailFile *f = &k->mf[k->nmf++]; memset(f, 0, sizeof *f); memcpy(f->id, id, 17); memcpy(f->key, b, 32); }
    }
    sm_free(b);
    return r;
}
/* how many there are in j; learn: they are added */
static int mail_learn(Kd *k, const Vj *j, int learn) {
    char id[24];
    int n = 0, arr = vj_get(j, 0, "mails");
    vj_getsbuf(j, 0, "mailid", id, sizeof id);
    char *m = vj_gets(j, 0, "mail");
    if (m && id[0]) { n++; if (learn) mail_learn_one(k, id, m); }
    sm_free(m);
    if (vj_type(j, arr) == VJ_ARR) for (int i = 0, q = arr + 1; i < j->t[arr].count; i++, q = j->t[q].next) {
        vj_getsbuf(j, q, "id", id, sizeof id);
        m = vj_gets(j, q, "key");
        if (m && id[0]) { n++; if (learn) mail_learn_one(k, id, m); }
        sm_free(m);
    }
    return n;
}
/* 1: this document hasn't got the key of one of Mail's files that is known here */
static int mail_missing(Kd *k, const KdbxDoc *d) {
    const char *s = kdbxw_custom(kdbxw_meta(d), M_WAYS);
    Vj j;
    int n = 0;
    if (s && !vj_parse(&j, s, strlen(s))) { n = mail_learn(k, &j, 1); vj_free(&j); }
    return n < k->nmf;
}

/* A file whose key has a YubiKey's answer in it gets another one each time a program saves it with another salt, and every one but LordOS does. The person's
 * password and key are the same all the same. "check" (LordOS_Ways, in the encrypted part): a random number, a hash under it of what is typed (kdbx_composite of the
 * password and the key file), and the day the file's key was changed (MasterKeyChanged) when it was made. Who reads it has opened the file; with it they could try passwords, as
 * with the file's key of any vault with a password. */
static int check_of(const uint8_t n[16], const VFactors *f, int type, int blank, uint8_t o[32]) {
    uint8_t c[32];
    char e[64];
    const char *pw = f->password ? f->password : blank ? "" : NULL;
    const uint8_t *kf = type == VS_PASSWORD ? NULL : f->kraw;
    if (type == VS_KEYFILE) pw = blank ? "" : NULL;
    if (!pw && !kf) memset(c, 0, 32);                    /* the key alone */
    else if (kdbx_composite(pw, kf, kf ? f->krawn : 0, c, e, sizeof e)) return -1;
    crypto_blake2b_keyed(o, 32, n, 16, c, 32);
    sm_wipe(c, sizeof c);
    return 0;
}
static int64_t key_day(const KdbxDoc *d) { return kdbxw_time(kdbxw_meta(d), "MasterKeyChanged"); }
static void check_read(Opens *o, const Vj *j) {
    int at = vj_get(j, 0, "check");
    char n[40] = "", h[72] = "";
    if (vj_type(j, at) != VJ_OBJ) return;
    vj_getsbuf(j, at, "n", n, sizeof n);
    vj_getsbuf(j, at, "h", h, sizeof h);
    double t = vj_getn(j, at, "at", -1);
    o->has_check = strlen(n) == 32 && strlen(h) == 64 && !vault_hex(n, o->check_n, 16) && !vault_hex(h, o->check, 32) && t >= 0 && t < 1e13;
    o->check_at = o->has_check ? (int64_t)t : 0;
}
/* 1: this is what was typed when the ways of now were made, and nobody has changed the file's password or key since: only its salt is another */
static int same_factors(const Opens *o, const KdbxDoc *d, int type, const VFactors *f) {
    uint8_t h[32];
    int same = o->has_check && o->check_at == key_day(d) && !check_of(o->check_n, f, type, f->fit->blank, h) && vc_equal(h, o->check, 32);
    sm_wipe(h, sizeof h);
    return same;
}

static int opens_read(Kd *k, const KdbxDoc *d, const uint8_t comp[32], int main, Opens **out) {
    unsigned f = sm_failures();
    Opens *o = sm_alloc(sizeof *o);
    const char *s = kdbxw_custom(kdbxw_meta(d), M_WAYS);
    Vj j;
    int flags = 0;
    if (!o) return -1;
    memcpy(o->comp, comp, 32);
    o->main = main;
    if (s && !vj_parse(&j, s, strlen(s))) {
        char *r = vj_gets(&j, 0, "ring");
        size_t n = 0;
        uint8_t *b = r ? b64_decode(r, strlen(r), &n) : NULL;
        if (b && n == 32) { memcpy(o->ring, b, 32); o->has_ring = 1; }
        sm_free(b);
        sm_free(r);
        mail_learn(k, &j, 1);
        o->rec_new = vj_getb(&j, 0, "recNew", 0);
        check_read(o, &j);
        int l = vj_get(&j, 0, "labels");
        if (vj_type(&j, l) == VJ_OBJ) o->labels = sm_strndup(j.s + j.t[l].start, j.t[l].end - j.t[l].start);
        vj_free(&j);
    }
    if (o->has_ring) {
        KWays w, mine;
        uint8_t c[32];
        size_t n = 0;
        const uint8_t *b = kdbxw_public(d, KWAYS_ITEM, &n);
        int have = b && !kways_parse(&w, b, n);
        if (have && !kways_file_key(&w, o->ring, c)) o->w = w;
        else if (!have && !copy_ways(k->id, &mine) && !kways_file_key(&mine, o->ring, c)) { o->w = mine; flags |= OR_COPY; }
        else flags |= OR_LOST;
        if (!(flags & OR_LOST) && memcmp(c, comp, 32)) flags |= OR_STALE;
        if (!flags && kways_is_both(&o->w)) o->main = KM_RECOVERY;      /* always: there is no password to such a file */
        sm_wipe(c, sizeof c);
    }
    o->answer = d->kept && d->major == 4 && vc_equal(d->kept->comp, comp, 32);
    if (o->answer) { memcpy(o->salt, d->kept->salt, 32); if (o->has_ring && !(flags & OR_LOST)) kways_challenge(&o->w, o->salt); }
    else { o->has_check = 0; if (o->has_ring && !kways_is_both(&o->w)) kways_challenge(&o->w, NULL); }
    /* a 3.1 file has no place for them: another program made it from ours */
    if (o->has_ring && d->major == 3) { o->has_ring = 0; flags = OR_LOST; }
    if (f != sm_failures()) { opens_free(o); return -1; }
    *out = o;
    return flags;
}

/* What o says, in the document about to be written. Every write goes through here (doc_write), so that what a change that
 * didn't go through left in the document is never saved. A file another program made stays as it is until it has a way of
 * ours, or a key of Mail's. */
static int ways_into(const Kd *k, KdbxDoc *d, const Opens *o) {
    XNode *m = kdbxw_meta(d);
    uint8_t block[KWAYS_BYTES];
    size_t n;
    if (o->has_ring) { if (kdbxw_public_set(d, KWAYS_ITEM, block, kways_write(&o->w, block))) return -1; }
    else if (kdbxw_public(d, KWAYS_ITEM, &n) && kdbxw_public_set(d, KWAYS_ITEM, NULL, 0)) return -1;
    if (!o->has_ring && !k->nmf) return kdbxw_custom(m, M_WAYS) ? kdbxw_custom_set(m, M_WAYS, NULL) : 0;
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_ki(&b, "v", 1);
    if (o->has_ring) { char *r = b64_encode(o->ring, 32); if (!r) b.oom = 1; vb_ks(&b, "ring", r); sm_free(r); }
    for (int i = 0; i < k->nmf; i++) {                   /* the first one where it has always been */
        char *r = b64_encode(k->mf[i].key, 32);
        if (!r) b.oom = 1;
        if (!i) { vb_ks(&b, "mail", r); vb_ks(&b, "mailid", k->mf[i].id); if (k->nmf > 1) { vb_key(&b, "mails"); vb_open(&b, '['); } }
        else { vb_sep(&b); vb_open(&b, '{'); vb_ks(&b, "id", k->mf[i].id); vb_ks(&b, "key", r); vb_close(&b, '}'); }
        if (i && i == k->nmf - 1) vb_close(&b, ']');
        sm_free(r);
    }
    if (o->rec_new) vb_kb(&b, "recNew", 1);
    if (o->has_check) {
        char x[65];
        vb_key(&b, "check");
        vb_open(&b, '{');
        hexs(o->check_n, 16, x); vb_ks(&b, "n", x);
        hexs(o->check, 32, x); vb_ks(&b, "h", x);
        vb_kn(&b, "at", (double)o->check_at);
        vb_close(&b, '}');
        sm_wipe(x, sizeof x);
    }
    vb_key(&b, "labels");
    vb_raw(&b, o->labels ? o->labels : "{}");
    vb_close(&b, '}');
    int r = b.oom || kdbxw_custom_set(m, M_WAYS, b.p);
    vb_free(&b);
    return r ? -1 : 0;
}

static int own_write(const char *name, const uint8_t *b, size_t n) {
    char tmp[120];
    const char *sl = strrchr(name, '/');
    if (FAILS(name)) return -1;
    snprintf(tmp, sizeof tmp, "%.*s.%.60s.tmp", sl ? (int)(sl - name) + 1 : 0, name, sl ? sl + 1 : name);
    unlinkat(vault_dirfd, tmp, 0);
    int fd = openat(vault_dirfd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return -1;
    int bad = vault_write_all(fd, b, n) || fsync(fd);
    close(fd);
    if (bad || renameat(vault_dirfd, tmp, vault_dirfd, name)) { unlinkat(vault_dirfd, tmp, 0); return -1; }
    char dir[48];
    snprintf(dir, sizeof dir, "%.*s", sl ? (int)(sl - name) : 1, sl ? name : ".");
    fd = openat(vault_dirfd, dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd >= 0) { fsync(fd); close(fd); }
    return 0;
}
static char *own_path(const char *id, const char *name, char *o, size_t n) { snprintf(o, n, "v-%s/%s", id, name); return o; }

static uint8_t *own_read(const char *name, size_t *n) {
    int fd = openat(vault_dirfd, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    uint8_t *b = read_all(fd, n);
    if (fd >= 0) close(fd);
    return b;
}

/* our copy, v-<id>/ways: "LORDWAY2", what the file's key is made from, whether the id is in the file, a hash of its root
 * group's own number (a file without the id has to have it to be the same one), and the block as it is in the file */
#define WHEAD 26
static void root_of(const KdbxDoc *d, uint8_t h[16]) {
    uint8_t u[16] = { 0 }, o[32];
    kdbxw_uuid(kdbxw_top(d), u);
    sha256(u, 16, o);
    memcpy(h, o, 16);
}
static void copy_write(const Kd *k) {
    uint8_t b[WHEAD + KWAYS_BYTES];
    char p[80];
    memcpy(b, "LORDWAY2", 8);
    b[8] = (uint8_t)k->o->main;
    b[9] = (uint8_t)k->id_in;
    root_of(&k->d, b + 10);
    size_t n = WHEAD + (k->o->has_ring ? kways_write(&k->o->w, b + WHEAD) : 0), on = 0;
    uint8_t *o = own_read(own_path(k->id, "ways", p, sizeof p), &on);
    /* one that can't be written goes only if it is of another ring key: it has ways that were taken off */
    if ((!o || on != n || memcmp(o, b, n)) && own_write(p, b, n) && on >= WHEAD + 17 && memcmp(o + WHEAD + 1, k->o->w.id, 16)) unlinkat(vault_dirfd, p, 0);
    free(o);
}
/* v-<id>/last: the hash of the last version of the file that was here, and its mark. When its password has changed since, the copy
 * kept here can't be opened, and this says if the file came from it all the same. */
#define LAST_LEN (64 + 1 + 16)
static void last_write(const Kd *k, const uint8_t sum[32], const char *rev) {
    char t[LAST_LEN + 1], h[65], p[80];
    size_t n = 0;
    if (strlen(rev) != 16) return;
    hexs(sum, 32, h);
    snprintf(t, sizeof t, "%s %s", h, rev);
    uint8_t *o = own_read(own_path(k->id, "last", p, sizeof p), &n);
    if (!o || n != LAST_LEN || memcmp(o, t, n)) own_write(p, (const uint8_t *)t, LAST_LEN);
    free(o);
}
static int last_seen(const Kd *k, const uint8_t *f, size_t fn, const KdbxDoc *nd) {
    char p[80], h[65], rev[17] = "";
    uint8_t sum[32];
    size_t n = 0;
    uint8_t *o = own_read(own_path(k->id, "last", p, sizeof p), &n);
    sha256(f, fn, sum);
    hexs(sum, 32, h);
    if (o && n == LAST_LEN && !memcmp(o, h, 64)) memcpy(rev, o + 65, 16);
    free(o);
    return rev[0] && kmap_seen(nd, rev);
}
/* v-<id>/lastway: one word, the way that opened it the last time on this computer, so that the window asks for that one first (docs/UNLOCK-METHODS.md 4.4).
 * It opens nothing and proves nothing. Never the recovery key, nor which key, how many times or when; and nothing at all of a way that this computer doesn't
 * know yet. A word that isn't one of these is as if there were none. */
#define LASTWAY "lastway"
static const char *lastway_read(const char *id) {
    static const char *const word[] = { "password", "fido", "both", "keyfile", "passkey" };
    char p[80];
    size_t n = 0;
    const char *w = NULL;
    uint8_t *o = id[0] ? own_read(own_path(id, LASTWAY, p, sizeof p), &n) : NULL;
    for (size_t i = 0; o && i < sizeof word / sizeof *word; i++) if (n == strlen(word[i]) && !memcmp(o, word[i], n)) w = word[i];
    free(o);
    return w;
}
static void lastway_write(const char *id, int type) {
    const char *t = type == VS_PASSWORD || type == VS_FIDO2 || type == VS_BOTH || type == VS_KEYFILE || type == VS_PASSKEY ? vault_slot_type(type) : NULL, *o;
    char p[80];
    if (!t || ((o = lastway_read(id)) && !strcmp(o, t))) return;
    own_write(own_path(id, LASTWAY, p, sizeof p), (const uint8_t *)t, strlen(t));      /* one that can't be written is only not remembered */
}
/* v-<id>/known, for a vault that needs its password and a key: which file's key and which ways this computer made, or was told were the person's.
 * "LORDKNW1", the block's id, a hash of the file's key, how many ways, and a hash of each. The file is never the one to say it: what a block proves is that who wrote it had
 * opened the vault once (kways.h), and that can be somebody it was taken away from since. So
 *   - a file that asks for less, for another key or with other ways than the ones known is told before anything is typed (ways_less), and isn't opened
 *     unless the person says so ("anyway");
 *   - and then, or when it is only seen once it is open (ways_new), it opens only to look at until they say that it was them (op ways-mine): nothing of
 *     ours goes in it, not even what was left waiting;
 *   - when something is taken away, a way that isn't one of these is never kept.
 * Of the file's key only when it is made from a recovery key, 200 bits that nobody guesses: a hash of a password's would be a way to try passwords. */
#define KNOWN "known"
typedef struct { uint8_t id[16], key[32], way[KWAYS_MAX][32]; int n, bad; } Known;
static void known_key(const uint8_t comp[32], uint8_t o[32]) {
    static const char l[] = "LordOS vault known 1";
    crypto_blake2b_keyed(o, 32, comp, 32, (const uint8_t *)l, sizeof l);
}
static void known_way(int flags, const uint8_t salt[32], const uint8_t pk[32], const uint8_t *cred, uint8_t n, uint8_t o[32]) {
    uint8_t b[65 + 255];
    b[0] = flags != 0;
    memcpy(b + 1, salt, 32);
    memcpy(b + 33, pk, 32);
    memcpy(b + 65, cred, n);
    sha256(b, 65u + n, o);
}
static int known_read(const char *id, Known *w) {            /* 0; -1: nothing is remembered. bad: something is, and can't be read */
    char p[80];
    size_t n = 0;
    struct stat st;
    memset(w, 0, sizeof *w);
    if (!id[0] || (fstatat(vault_dirfd, own_path(id, KNOWN, p, sizeof p), &st, AT_SYMLINK_NOFOLLOW) && errno == ENOENT)) return -1;
    uint8_t *b = own_read(p, &n);
    w->bad = !b || n < 57 || memcmp(b, "LORDKNW1", 8) || b[56] > KWAYS_MAX || n != 57u + 32u * b[56];
    if (!w->bad) { memcpy(w->id, b + 8, 16); memcpy(w->key, b + 24, 32); w->n = b[56]; memcpy(w->way, b + 57, 32u * b[56]); }
    free(b);
    return 0;
}
/* the ways that they said weren't theirs, while this lord-vault lives: the vault opens as ever, so that they can take those off, and it goes on being said */
static uint8_t not_mine[KWAYS_MAX][32];
static int nnot_mine;
static int not_theirs(const KWay *y) {
    uint8_t h[32];
    known_way(y->flags, y->salt, y->pk, y->cred, y->ncred, h);
    for (int i = 0; i < nnot_mine; i++) if (!memcmp(not_mine[i], h, 32)) return 1;
    return 0;
}
static int known_has(const Known *w, const KWay *y) {
    uint8_t h[32];
    known_way(y->flags, y->salt, y->pk, y->cred, y->ncred, h);
    for (int i = 0; i < w->n; i++) if (!memcmp(w->way[i], h, 32)) return 1;
    return 0;
}
/* what is to be remembered of a vault that opens so; 0: nothing. only: of the ways it has, the ones that were known and this one; NULL: all of them */
#define KNOWN_MAX (57 + 32 * KWAYS_MAX)
static size_t known_make(const char *id, const Opens *o, const KWKeep *only, uint8_t b[KNOWN_MAX]) {
    Known w;
    if (!kways_is_both(&o->w)) return 0;
    if (only && known_read(id, &w)) only = NULL;         /* (what was known and can't be read isn't taken for all of them: only this one) */
    memcpy(b, "LORDKNW1", 8);
    memcpy(b + 8, o->w.id, 16);
    known_key(o->comp, b + 24);
    int n = 0;
    for (int i = 0; i < o->w.n; i++) {
        const KWay *y = &o->w.w[i];
        if (!only || known_has(&w, y) || !memcmp(y->salt, only->salt, 32)) known_way(y->flags, y->salt, y->pk, y->cred, y->ncred, b + 57 + 32 * n++);
    }
    b[56] = (uint8_t)n;
    return 57u + 32u * (size_t)n;
}
static int known_put(const char *id, const uint8_t *b, size_t n) {
    char p[80];
    own_path(id, KNOWN, p, sizeof p);
    return n ? own_write(p, b, n) : unlinkat(vault_dirfd, p, 0) && errno != ENOENT ? -1 : 0;
}
/* the vault as it is open now */
static void known_write(const Kd *k, const KWKeep *only) {
    uint8_t b[KNOWN_MAX];
    if (kways_is_both(&k->o->w) && (k->stale || k->o->main != KM_RECOVERY)) return;
    known_put(k->id, b, known_make(k->id, k->o, only, b));
}
/* A change of this computer's own, noted before its file takes the vault's place: the power may go right after it, and it would be asked about as if
 * somebody else had made it. The file's header, by its hash, and what is to be remembered with it. Nothing in it helps to try a password. */
#define KNOWN_NEXT "known-next"
static void header_hash(const uint8_t *f, size_t n, uint8_t o[32]) { size_t h = kdbxw_header_len(f, n); sha256(f, h ? h : n, o); }
static void next_drop(const char *id) { char p[80]; if (id[0]) unlinkat(vault_dirfd, own_path(id, KNOWN_NEXT, p, sizeof p), 0); }
static int next_note(const char *id, const Opens *o, const KWKeep *only, const uint8_t *f, size_t n) {
    uint8_t b[32 + KNOWN_MAX];
    char p[80];
    Known w;
    if (!kways_is_both(&o->w) && known_read(id, &w)) { next_drop(id); return 0; }
    header_hash(f, n, b);
    size_t m = known_make(id, o, only, b + 32);
    return own_write(own_path(id, KNOWN_NEXT, p, sizeof p), b, 32 + m);
}
/* the vault's file is that one, and not another that came in its place: from now on it is what is known. The note goes only once that is written. 1: it was */
static int next_take(const char *id, const uint8_t *f, size_t n) {
    char p[80];
    uint8_t h[32];
    size_t m = 0;
    uint8_t *b = id[0] ? own_read(own_path(id, KNOWN_NEXT, p, sizeof p), &m) : NULL;
    int r = 0;
    if (b && m >= 32 && m <= 32 + KNOWN_MAX) { header_hash(f, n, h); r = !memcmp(h, b, 32); }
    if (r && known_put(id, b + 32, m - 32)) r = 0;          /* no room: noted still, for the next time */
    if (r) next_drop(id);
    free(b);
    return r;
}
/* A change of ours that nobody had confirmed did reach the file: this is its key. What is known is what was going to be, and not what is in the file by now:
 * somebody may have saved over it, with a way more */
static void next_keep(const char *id, const uint8_t comp[32]) {
    char p[80];
    uint8_t h[32];
    size_t m = 0;
    uint8_t *b = own_read(own_path(id, KNOWN_NEXT, p, sizeof p), &m);
    known_key(comp, h);
    if (b && (m == 32 || (m >= 32 + 57 && m <= 32 + KNOWN_MAX && !memcmp(b + 32 + 24, h, 32))) && !known_put(id, b + 32, m - 32)) next_drop(id);
    free(b);
}
/* 1: it opens in another way than this computer knows, and the person has to say whether it was them. comp opened it, and w are its ways */
static int ways_new(const char *id, const uint8_t comp[32], const KWays *w) {
    Known k;
    uint8_t h[32];
    if (known_read(id, &k)) return 0;
    known_key(comp, h);
    return k.bad || !kways_is_both(w) || !vc_equal(h, k.key, 32);
}

/* The same before it is open, by what the file says to anyone: "both", it doesn't ask for both any more; "another", they are other ways; "added", there is one
 * that this computer never saw. NULL: as it was, or nothing is known of it here. there 0: it says nothing of its ways, or nothing that can be read. Another
 * program may have dropped them, and then ours open it; or it is a file that somebody put there, the easiest one to make: "another" too, before a password is typed in it */
static const char *ways_less(const char *id, const KWays *w, int there) {
    Known k;
    if (known_read(id, &k)) return NULL;
    if (k.bad || !there) return "another";
    if (!kways_is_both(w)) return "both";
    if (memcmp(w->id, k.id, 16)) return "another";
    for (int i = 0; i < w->n; i++) if (!known_has(&k, &w->w[i]) && !not_theirs(&w->w[i])) return "added";
    return NULL;
}

/* the ways that a file says it has, before it is open. 0: it says nothing of them, or nothing that can be read */
static int says_ways(const uint8_t *f, size_t n, KWays *w) {
    size_t bn = 0;
    const uint8_t *b = kdbxw_public_of(f, n, KWAYS_ITEM, &bn);
    return b && !kways_parse(w, b, bn);
}
/* of a file as it is on the disk */
static const char *file_less(const char *id, const uint8_t *f, size_t n) {
    KWays w;
    if (!kdbx_is(f, n) || (n > 10 && f[10] == 4 && !kdbxw_header_len(f, n))) return NULL;      /* cut short, or not one: nothing opens it, and that is what is said */
    next_take(id, f, n);
    return ways_less(id, &w, says_ways(f, n, &w));
}
/* its ways are of the salt it had: another program saved it since, and what they open is the key of before */
static int ways_are_old(const uint8_t *f, size_t n) {
    KWays w;
    const uint8_t *was = says_ways(f, n, &w) ? kways_challenge_of(&w) : NULL, *now = kdbx_challenge(f, n);
    return was && now && memcmp(was, now, 32);
}
/* what the person was told about, so that their yes is for that file and not for another one that came after: of what it says of itself (its whole header, which
 * is another at each save) and of what they were told */
static void file_mark(const char *kind, const uint8_t *f, size_t n, char o[65]) {
    uint8_t b[16 + 32], h[32];
    memset(b, 0, sizeof b);
    snprintf((char *)b, 16, "%s", kind);
    header_hash(f, n, b + 16);
    sha256(b, sizeof b, h);
    hexs(h, 32, o);
}
/* It says so before anything is typed: over half a GiB, or 4 GiB of memory times passes, it may take minutes */
static uint64_t asks_a_lot(const uint8_t *f, size_t n) {
    KdbxKdf k;
    if (kdbxw_kdf_of(f, n, &k) || k.alg == KDBX_KDF_AES || !k.mem_kib) return 0;
    return k.mem_kib > 512 * 1024 || k.iter > (4ull << 20) / k.mem_kib ? k.mem_kib : 0;
}
static int ways_old;                                       /* kways.h version 3, with another salt than the file's */
static uint64_t asks_kib;                                  /* a file that asks for a lot to be opened: how much memory. 0: it doesn't, or not known */
static const char *less_now;                               /* of the vault that is locked, as it was when it was looked at (kd_probe) */
static char less_mark[65];                                 /* and what the yes is for (file_mark) */
static char ask_mark[65];                                  /* the same, of the one that is open here and that somebody gave another key ("ways-ask") */
static char anyway[65];                                    /* the person was told, and said to open that one all the same: the last unlock that was asked for */
void kd_anyway(const char *mark) { snprintf(anyway, sizeof anyway, "%s", mark); }

typedef struct { int main, id_in, have; uint8_t root[16]; } Copy;
static int copy_read(const char *id, KWays *w, Copy *c) {
    size_t n = 0;
    char p[80];
    memset(c, 0, sizeof *c);
    uint8_t *b = id[0] ? own_read(own_path(id, "ways", p, sizeof p), &n) : NULL;
    c->have = b && n >= WHEAD && !memcmp(b, "LORDWAY2", 8) && b[8] <= KM_RECOVERY;
    if (c->have) { c->main = b[8]; c->id_in = b[9]; memcpy(c->root, b + 10, 16); }
    int r = c->have && n > WHEAD ? kways_parse(w, b + WHEAD, n - WHEAD) : -1;
    free(b);
    return r;
}

static int copy_ways(const char *id, KWays *w) { Copy c; return copy_read(id, w, &c); }

/* The file's block. Ours is used only when the file has none that can be read: another program dropped it. One that is
 * there and lacks a way is right, that way was taken off elsewhere. */
static int ways_of_file(const char *id, const uint8_t *f, size_t n, KWays *w, int *main) {
    size_t bn = 0;
    KWays mine;
    Copy c;
    const uint8_t *b = kdbxw_public_of(f, n, KWAYS_ITEM, &bn);
    int have = !copy_read(id, &mine, &c);
    *main = c.main;
    if (b && !kways_parse(w, b, bn)) {
        if (kways_is_both(w)) *main = KM_RECOVERY;
        else if (have && w->n && kways_is_both(&mine)) *main = KM_PASSWORD;      /* another computer stopped asking for both: what it has then is a password. With no way at all it was a LordOS that doesn't know them, and the recovery key is still its own */
        return 0;
    }
    if (have) { *w = mine; return 0; }
    memset(w, 0, sizeof *w);
    return -1;
}

/* How many ways a vault has besides the file's own: what its list has room for, so that every one of them is seen, is asked for, and can be taken off */
#define WAYS_ROOM (VF_MAX_SLOTS - 1)
_Static_assert(WAYS_ROOM <= KWAYS_MAX, "WAYS_ROOM");
/* The ways as slots: what the status shows and the security key's thread reads. */
static void slots_of(Vault *v, const Opens *o, const KWays *w, int main, const KdbxKdf *kdf) {
    static const uint8_t mt[] = { VS_PASSWORD, VS_PASSKEY, VS_KEYFILE, VS_RECOVERY };
    vf_header_free(&v->h);
    memset(&v->h, 0, sizeof v->h);
    VSlot *s = &v->h.slots[v->h.nslots++];
    memcpy(s->id, "\0\0\0main", 8);
    s->type = mt[main];
    s->kdf = VK_ARGON2ID;
    if (kdf && kdf->alg != KDBX_KDF_AES) { s->p.m_kib = (uint32_t)kdf->mem_kib; s->p.t_cost = (uint32_t)kdf->iter; s->p.lanes = kdf->lanes; }
    label_get(o, "main", s->label, sizeof s->label, &s->created);
    for (int i = 0; i < w->n && v->h.nslots < VF_MAX_SLOTS; i++) {
        const KWay *y = &w->w[i];
        char id[17];
        s = &v->h.slots[v->h.nslots++];
        s->type = y->type == KW_BOTH ? VS_BOTH : y->type == KW_FIDO2 ? VS_FIDO2 : y->type == KW_RECOVERY ? VS_RECOVERY : VS_KEYFILE;
        s->kdf = y->type == KW_BOTH ? VK_ARGON2ID : VK_BLAKE2B;
        if (y->type == KW_BOTH) { s->p.m_kib = w->pw.kib; s->p.t_cost = w->pw.passes; s->p.lanes = w->pw.lanes; }
        memcpy(s->id, y->salt, 8);
        memcpy(s->cred, y->cred, y->ncred);
        s->cred_len = y->ncred;
        memcpy(s->hmac_salt, y->salt, 32);
        s->fido_pin = y->flags & 1;
        way_id(y, id);
        label_get(o, id, s->label, sizeof s->label, &s->created);
    }
}
static void slots_now(Vault *v) { slots_of(v, v->k->o, &v->k->o->w, v->k->o->main, &v->k->d.kdf); }

/* ================= Mail's private keys: a small .lvault of their own, in each computer ================= */

static void mail_name(const MailFile *f, char *n, size_t c) { snprintf(n, c, "mail-%.16s.lvault", f->id); }

/* 1: this key is one of the ones this file had */
static int mail_owns(const MailFile *f, const VEntry *e) { return f->was && strstr(f->was, e->id) != NULL; }

/* what goes in file at: its own, and in main also the ones that are in none */
static char *mail_dump(const Kd *k, const VModel *m, int at, int main, size_t *len) {
    VModel t;
    memset(&t, 0, sizeof t);
    t.e = sm_alloc(sizeof *t.e * (size_t)(m->n + 1));
    if (!t.e) return NULL;
    for (int i = 0; i < m->n; i++) if (m->e[i]->mailkey) {
        int owner = -1;
        for (int q = 0; q < k->nmf && owner < 0; q++) if (k->mf[q].here && mail_owns(&k->mf[q], m->e[i])) owner = q;
        if (owner == at || (owner < 0 && at == main)) t.e[t.n++] = m->e[i];
    }
    t.meta = (char *)"{}"; t.cats = t.tags = (char *)"[]";
    char *s = vm_dump(&t, len);
    sm_free(t.e);
    return s;
}

/* whose each file is, noted in the vault's folder: one id of 16 digits per line. It is what tells another vault's file from one
 * this vault lost the key of */
static int mail_noted(const char *vault, const char *id) {
    char p[80];
    size_t n = 0;
    uint8_t *b = own_read(own_path(vault, "mail", p, sizeof p), &n);
    int hit = 0;
    for (size_t i = 0; b && i + 17 <= n && !hit; i += 17) hit = !memcmp(b + i, id, 16);
    free(b);
    return hit;
}
static void mail_note(const Kd *k) {
    char p[80], b[17 * MAIL_MAX + 1];
    size_t n = 0;
    int fresh = 0;
    for (int i = 0; i < k->nmf; i++) if (k->mf[i].here) { snprintf(b + n, 18, "%.16s\n", k->mf[i].id); n += 17; fresh |= !mail_noted(k->id, k->mf[i].id); }
    if (fresh) own_write(own_path(k->id, "mail", p, sizeof p), (const uint8_t *)b, n);
}
/* a file of Mail's keys the vault has no key for, that isn't known to be another vault's. It is told, and never touched */
static int mail_orphan(const Kd *k) {
    int fd = openat(vault_dirfd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC), hit = 0;
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d) { if (fd >= 0) close(fd); return 0; }
    for (struct dirent *e; (e = readdir(d)) && !hit;) {
        char id[17];
        if (strlen(e->d_name) != 28 || strncmp(e->d_name, "mail-", 5) || strcmp(e->d_name + 21, ".lvault")) continue;
        memcpy(id, e->d_name + 5, 16);
        id[16] = 0;
        int known = 0;
        for (int i = 0; i < k->nmf; i++) known |= !strcmp(k->mf[i].id, id);
        if (known) continue;
        int fd2 = openat(vault_dirfd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        DIR *v = fd2 >= 0 ? fdopendir(fd2) : NULL;
        for (struct dirent *f; v && !known && (f = readdir(v));) known = !strncmp(f->d_name, "v-", 2) && strlen(f->d_name) == 34 && strcmp(f->d_name + 2, k->id) && mail_noted(f->d_name + 2, id);
        if (v) closedir(v); else if (fd2 >= 0) close(fd2);
        hit = !known;
    }
    closedir(d);
    return hit;
}

/* one file's keys, put in m */
static int mail_load_one(MailFile *f, const uint8_t *b, size_t n, VModel *m) {
    size_t pn = 0, dn = 0;
    uint8_t vk[32], *plain = NULL;
    VHeader h;
    VModel t, mine;
    VFactors fk = { .keyfile = f->key };
    int bad = 1;
    if (vf_parse(b, n, &h) != VF_OK) return -1;
    if (vf_open_slot(&h, VS_KEYFILE, &fk, vk, NULL) == VF_OK && vf_read_body(b, n, &h, vk, &plain, &pn) == VF_OK && !vm_load(&t, (const char *)plain, pn)) {
        bad = 0;
        memset(&mine, 0, sizeof mine);
        mine.e = sm_alloc(sizeof *mine.e * (size_t)(t.n + 1));
        if (!mine.e) bad = 1;
        for (int i = 0; i < t.n && !bad; i++) if (t.e[i]->mailkey) {
            mine.e[mine.n++] = t.e[i];
            if (vm_find(m, t.e[i]->id)) continue;
            VEntry *c = vm_copy(t.e[i]);
            if (!c || vm_put(m, c)) bad = 1;
        }
        mine.meta = (char *)"{}"; mine.cats = mine.tags = (char *)"[]";
        if (!bad) bad = !(f->was = vm_dump(&mine, &dn));
        sm_free(mine.e);
        vm_free(&t);
    }
    vf_header_free(&h);
    sm_free(plain);
    sm_wipe(vk, sizeof vk);
    return bad ? -1 : 0;
}

/* puts them in m, the view of a .kdbx */
static void mail_load(Kd *k, VModel *m) {
    k->mail_bad = 0;
    for (int i = 0; i < k->nmf; i++) {
        MailFile *f = &k->mf[i];
        char name[64];
        size_t n = 0;
        f->here = f->bad = 0;
        f->was = NULL;
        mail_name(f, name, sizeof name);
        uint8_t *b = own_read(name, &n);
        if (!b) { f->bad = errno != ENOENT; k->mail_bad |= f->bad; continue; }      /* another computer's: its keys stayed in the one they were made on */
        f->here = 1;
        if (mail_load_one(f, b, n, m)) k->mail_bad = f->bad = 1;
        free(b);
    }
    k->mail_lost = mail_orphan(k);
    m->dirty = 0;
}

/* Saved apart, and only when they changed: each key in the file it was in, the new ones in the first that is here. A file that
 * can't be read is never written over. */
static int mail_save(Kd *k, const VModel *m) {
    int have = 0, main = -1;
    if (vault_other) return 0;                           /* Mail's keys are the principal's */
    for (int i = 0; i < m->n; i++) have |= m->e[i]->mailkey;
    for (int i = 0; i < k->nmf && main < 0; i++) if (k->mf[i].here && !k->mf[i].bad) main = i;
    if (k->mail_bad && main < 0) return have ? -1 : 0;
    if (!have && main < 0) return 0;
    if (main < 0) {
        uint8_t id[8];
        MailFile *f = &k->mf[k->nmf];
        if (k->nmf == MAIL_MAX) return -1;
        memset(f, 0, sizeof *f);
        if (vc_random(id, 8) || vc_random(f->key, 32)) return -1;
        hexs(id, 8, f->id);
        main = k->nmf++;
    }
    for (int i = 0; i < k->nmf; i++) {
        MailFile *f = &k->mf[i];
        size_t n = 0;
        if (i != main && (!f->here || f->bad)) continue;
        char *s = mail_dump(k, m, i, main, &n);
        if (!s) return -1;
        if (f->was && !strcmp(s, f->was)) { sm_free(s); continue; }
        VHeader h;
        VSlot sl;
        uint8_t vk[32];
        char name[64];
        VFactors fk = { .keyfile = f->key };
        mail_name(f, name, sizeof name);
        memset(&sl, 0, sizeof sl);
        int r = vf_header_new(&h) != VF_OK || vc_random(vk, 32) || vf_make_slot(&h, &sl, VS_KEYFILE, &fk, vk, NULL, "") != VF_OK;
        if (!r) { h.slots[h.nslots++] = sl; r = vf_save(vault_dirfd, name, &h, vk, (const uint8_t *)s, n, NULL, 0) != VF_OK; }
        sm_wipe(vk, sizeof vk);
        if (r) { sm_free(s); return -1; }
        sm_free(f->was);
        f->was = s;
        f->here = 1;
    }
    mail_note(k);
    return 0;
}

/* ================= the document and what is seen of it, together ================= */

static void ready_join(Kd *k) { if (k->th_on) pthread_join(k->th, NULL); k->th_on = 0; }
static void ready_drop(Kd *k) { ready_join(k); if (k->ready) k->ready->ok = 0; }
typedef struct { KdbxReady *r; KdbxKdf kdf; uint8_t comp[32]; } ReadyJob;
static void *ready_main(void *a) { ReadyJob *j = a; kdbxw_ready(j->r, &j->kdf, j->comp); sm_free(j); return NULL; }
/* the next save's key derivation, while the person reads */
static void ready_start(Kd *k) {
    ready_drop(k);
    if (!k->ready) k->ready = sm_alloc(sizeof *k->ready);
    if (!k->ready || k->d.kdfx || k->d.kept || k->ro) return;      /* kept: what the derivation gives is known already */
    ReadyJob *j = sm_alloc(sizeof *j);
    if (!j) return;
    j->r = k->ready;
    j->kdf = k->d.kdf;
    memcpy(j->comp, k->o->comp, 32);
    k->th_on = !pthread_create(&k->th, NULL, ready_main, j);
    if (!k->th_on) sm_free(j);
}

typedef KSnap Base;
static void base_free(Base *b) { ksnap_free(b); }
static int base_of_doc(Base *b, const KdbxDoc *d) { return ksnap_take(b, d); }
/* s goes with the ones of before; it is taken. The ones another program changed after the same save: only the last */
static void ring_put(Kd *k, KSnap *s) {
    if (!s->v || !s->rev[0]) { ksnap_free(s); return; }
    if (k->nring && !strcmp(k->ring[0].rev, s->rev) && k->ring[0].ext == s->ext) { ksnap_free(&k->ring[0]); k->ring[0] = *s; memset(s, 0, sizeof *s); return; }
    if (k->nring == RING) ksnap_free(&k->ring[--k->nring]);
    memmove(k->ring + 1, k->ring, sizeof *k->ring * (size_t)k->nring++);
    k->ring[0] = *s;
    memset(s, 0, sizeof *s);
}
static void base_put(Kd *k, Base *b) {
    ring_put(k, &k->base);
    k->base = *b;
    memset(b, 0, sizeof *b);
}
static void kd_free(Kd *k) {
    if (!k) return;
    kdbx_hurry++;                                        /* its turn isn't waited for */
    ready_join(k);
    kdbx_hurry--;
    k->d.ready = NULL;
    kdbxw_free(&k->d);
    ksnap_free(&k->base);
    for (int i = 0; i < k->nring; i++) ksnap_free(&k->ring[i]);
    opens_free(k->o);
    sm_free(k->maybe);
    sm_free(k->both);
    for (int i = 0; i < k->nmf; i++) sm_free(k->mf[i].was);
    sm_free(k->ready);
    sm_free(k->cf);
    sm_free(k);
}
static Kd *kd_new(void) {
    Kd *k = sm_alloc(sizeof *k);
    if (k) k->o = sm_alloc(sizeof *k->o);
    if (k && !k->o) { sm_free(k); k = NULL; }
    return k;
}

static const char *read_only(const KdbxDoc *d) {
    if (d->kept && d->major == 3) return "cant-write";   /* a 3.1 one asks the YubiKey for something else at each save */
    return d->notes & KDBXW_CANT_WRITE ? "cant-write" : d->notes & KDBXW_NEWER ? "newer" : d->notes & KDBXW_LOST_REF ? "lost-ref" : NULL;
}

static void autolock_of(Vault *v, const VModel *m) {
    Vj j;
    v->autolock_s = 300;
    if (m->meta && !vj_parse(&j, m->meta, strlen(m->meta))) { v->autolock_s = (int)vj_getn(&j, 0, "autolock", 300); vj_free(&j); }
}

static int model_of(Kd *k, const KdbxDoc *d, VModel *m) {
    if (FAILS("model") || kmap_load(m, d)) return -1;
    unsigned f = sm_failures();
    int was_bad = k->mail_bad, was_lost = k->mail_lost, n = k->nmf;
    MailFile *was = sm_alloc(sizeof *was * MAIL_MAX);
    if (was) { memcpy(was, k->mf, sizeof *was * MAIL_MAX); mail_load(k, m); }
    MailFile *gone = was && f == sm_failures() ? was : k->mf;      /* not one without them for lack of memory */
    if (was) for (int i = 0; i < n; i++) sm_free(gone[i].was);
    if (was && gone == k->mf) { memcpy(k->mf, was, sizeof *was * MAIL_MAX); k->mail_bad = was_bad; k->mail_lost = was_lost; }
    int r = was && gone == was ? 0 : -1;
    sm_free(was);
    if (r) vm_free(m); else mail_note(k);
    return r;
}

/* What the person has to decide, as the document says. Which version is ours is only known until it is locked. g is taken */
static void conflicts_now(Kd *k, KMerge *g) {
    KConflict *v;
    int n = kmap_conflicts(&k->d, &v);
    for (int i = 0; i < n; i++) {
        for (int q = 0; q < k->ncf; q++) if (kmap_conflict_is(&k->cf[q], &v[i])) v[i].mine = k->cf[q].mine;
        for (int q = 0; g && q < g->n; q++) if (kmap_conflict_is(&g->v[q], &v[i])) v[i].mine = g->v[q].mine;
    }
    sm_free(k->cf);
    k->cf = v;
    k->ncf = n;
    if (g) kmerge_free(g);
}

/* What is in ours goes into nd, a version of the same file. ours isn't what is saved from then on; it only gives. s: what the
 * file had when ours was made from it, if it is known. */
static int take_in(const Kd *k, KdbxDoc *nd, const KSnap *s, const KdbxDoc *ours, KMerge *g) {
    memset(g, 0, sizeof *g);
    return FAILS("merge") || kmap_merge(nd, ours, s, k->ring, k->nring, now_s(), g) ? -1 : 0;
}

/* A way to open added here that a file which hadn't seen it doesn't have: added again. Only to the same block (its id changes when
 * something is taken away), so nothing that was taken off anywhere comes back. 1 if there was one */
static int ways_join(Opens *o, const Opens *mine) {
    int more = 0;
    if (!o->has_ring || !mine->has_ring || memcmp(o->ring, mine->ring, 32) || memcmp(o->w.id, mine->w.id, 16) || memcmp(o->comp, mine->comp, 32)) return 0;
    for (int i = 0; i < mine->w.n && o->w.n < WAYS_ROOM; i++) {
        int have = 0;
        for (int q = 0; q < o->w.n; q++) have |= !memcmp(o->w.w[q].salt, mine->w.w[i].salt, 32);
        if (have) continue;
        char id[17], l[64];
        uint64_t c;
        o->w.w[o->w.n++] = mine->w.w[i];
        more = 1;
        way_id(&mine->w.w[i], id);
        label_get(mine, id, l, sizeof l, &c);
        label_set(o, id, l);
    }
    return more;
}

static void kd_drop_both(Kd *k) { sm_free(k->both); k->both = NULL; }
static int same_pw(const KWPw *a, const KWPw *b) { return a->kib == b->kib && a->passes == b->passes && a->lanes == b->lanes && !memcmp(a->salt, b->salt, 32); }

/* nd is what is open from now on, with everything that goes with it: the view, how it opens, what the file had (b). All of
 * it is made first; if something can't be, nothing changes and nd is thrown away. */
static int take_doc(Vault *v, KdbxDoc *nd, const uint8_t comp[32], int main, Base *b, KMerge *g) {
    Kd *k = v->k;
    Opens *o = NULL;
    VModel m;
    int fl = opens_read(k, nd, comp, main, &o), more = 0;
    if (fl >= 0 && !(fl & (OR_STALE | OR_LOST)) && k->base.v && !kmap_seen(nd, k->base.rev)) more = ways_join(o, k->o);
    if (fl < 0 || model_of(k, nd, &m)) { if (fl >= 0) opens_free(o); kdbxw_free(nd); if (b) base_free(b); if (g) kmerge_free(g); return -1; }
    ready_drop(k);
    if (!same_pw(&o->w.pw, &k->o->w.pw)) { kd_drop_both(k); k->proved = 0; }      /* what was shown was for the password it had: it is shown again (each password has a salt of its own) */
    k->d.ready = NULL;
    kdbxw_free(&k->d);
    k->d = *nd;
    memset(nd, 0, sizeof *nd);
    opens_free(k->o);
    k->o = o;
    k->stale = (fl & OR_STALE) != 0;
    k->lost_ways = (fl & OR_LOST) != 0;
    vm_free(&v->m);
    v->m = m;
    if (b) base_put(k, b);
    if (g) k->dirty = g->touched || more || mail_missing(k, &k->d);
    conflicts_now(k, g);
    k->why_ro = read_only(&k->d);
    k->ro = k->why_ro != NULL;
    autolock_of(v, &v->m);
    slots_now(v);
    return 0;
}

/* keys to try: the password's own, and what each way that opens leads to. m: what it is made from (KM_), -1 for a way's */
typedef struct { uint8_t c[4][32]; int m[4], n, ring; const char *why; BothKey *both; } Tries;      /* why: nothing to try, and what to say */
static void tries_end(Tries *t) { sm_free(t->both); sm_wipe(t, sizeof *t); }
static void try_add(Tries *t, const uint8_t c[32], int m) {
    for (int i = 0; i < t->n; i++) if (!memcmp(t->c[i], c, 32)) return;
    if (t->n < 4) { memcpy(t->c[t->n], c, 32); t->m[t->n++] = m; }
}
static void try_ways(Tries *t, const KWays *w, int type, const uint8_t secret[32]) {
    uint8_t ring[32], c[32];
    for (int i = 0; i < w->n; i++) if (w->w[i].type == type && !kways_open(w, i, secret, ring)) { t->ring = 1; if (!kways_file_key(w, ring, c)) try_add(t, c, -1); }
    sm_wipe(ring, sizeof ring);
    sm_wipe(c, sizeof c);
}

/* A password and a key. The key first: one that isn't this vault's is said before the password's slow part, and never as a wrong password */
static void try_both(Tries *t, const KWays *w, const VFactors *f) {
    uint8_t ring[32], c[32];
    int i = f->fido && f->password ? kways_answers(w, f->fido) : -1;
    if (i < 0) { t->why = "not-key"; return; }
    if (!(t->both = sm_alloc(sizeof *t->both))) { t->why = "memory"; return; }
    if (kways_pw_key(&w->pw, f->password, t->both->pwkey)) { t->why = f->password[0] ? "memory" : "bad-key"; return; }
    if (kways_open_both(w, i, f->fido, t->both->pwkey, ring)) return;
    memcpy(t->both->hs[t->both->n++], f->fido, 32);
    t->ring = 1;
    if (!kways_file_key(w, ring, c)) try_add(t, c, -1);
    sm_wipe(ring, sizeof ring);
    sm_wipe(c, sizeof c);
}

static int composite(int main, const VFactors *f, uint8_t c[32], char *err, size_t errn) {
    char rec[48];
    int r = -1;
    snprintf(err, errn, "bad-key");
    if (main == KM_RECOVERY) { if (!vf_recovery_print(f->recovery, rec)) r = kdbx_composite(rec, NULL, 0, c, err, errn); sm_wipe(rec, sizeof rec); }
    else if (main == KM_KEYFILE) r = f->kraw ? kdbx_composite(NULL, f->kraw, f->krawn, c, err, errn) : -1;
    else if (main == KM_BOTH) r = f->kraw && f->password ? kdbx_composite(f->password, f->kraw, f->krawn, c, err, errn) : -1;
    else r = f->password ? kdbx_composite(f->password, NULL, 0, c, err, errn) : -1;
    return r;
}

/* Nothing typed is no password or an empty one: programs let people make a file with one, and with a key file it isn't the same
 * key as the key file alone. Only here, to open: composite() asks for a password to be set as the vault's. */
static int tries_of(Tries *t, const KWays *w, int type, const VFactors *f) {
    uint8_t c[32], s[32];
    char e[64];
    VFactors blank = *f;
    memset(t, 0, sizeof *t);
    if (!f->password) blank.password = "";
    if (!type) type = f->fido ? VS_FIDO2 : f->recovery ? VS_RECOVERY : f->keyfile ? (f->password ? VS_PASSKEY : VS_KEYFILE) : VS_PASSWORD;
    if (type == VS_BOTH) try_both(t, w, f);
    if (type == VS_FIDO2 && f->fido) try_ways(t, w, KW_FIDO2, f->fido);
    if (type == VS_KEYFILE && f->keyfile) try_ways(t, w, KW_KEYFILE, f->keyfile);
    if (type == VS_RECOVERY && !vf_recovery_secret(f->recovery, s)) try_ways(t, w, KW_RECOVERY, s);
    int m = type == VS_PASSWORD ? KM_PASSWORD : type == VS_PASSKEY ? KM_BOTH : type == VS_KEYFILE ? KM_KEYFILE : type == VS_RECOVERY ? KM_RECOVERY : -1;
    if (m >= 0 && !composite(m, &blank, c, e, sizeof e)) try_add(t, c, m);
    if (m == KM_KEYFILE && !composite(KM_BOTH, &blank, c, e, sizeof e)) try_add(t, c, KM_BOTH);
    sm_wipe(c, sizeof c);
    sm_wipe(s, sizeof s);
    return t->n ? 0 : -1;
}

static const char *code(const char *e) {                 /* kdbx.c's words, as the app knows them */
    return !strcmp(e, "bad-password") || !strcmp(e, "bad-keyfile") ? "bad-key" : !strcmp(e, "truncated") ? "corrupt" : e;
}

/* every document that is read here: each entry of it with a UUID of its own (kdbxmap.h) */
static int doc_open(KdbxDoc *d, const uint8_t *b, size_t n, const uint8_t comp[32], char *err, size_t errn) {
    int r = kdbxw_open(d, b, n, comp, err, errn);
    if (r || !kmap_ids_once(d)) return r;
    kdbxw_free(d);
    snprintf(err, errn, "memory");
    return -1;
}

/* the same with the key that is open here, or one of a way of ours: with a YubiKey's answer in it, what is written over these bytes keeps their salt */
static int doc_ours(KdbxDoc *d, const uint8_t *b, size_t n, const uint8_t comp[32], int answer, char *err, size_t errn) {
    if (doc_open(d, b, n, comp, err, errn)) return -1;
    if (!answer || d->major != 4 || !kdbxw_keep_salt(d, b, n, comp)) return 0;
    kdbxw_free(d);
    snprintf(err, errn, "memory");
    return -1;
}

/* opens these bytes with whatever the factors lead to. main: what the file's key is made from, when that is what opened it */
static int open_with(KdbxDoc *d, const uint8_t *f, size_t n, const Tries *t, uint8_t comp[32], int *main, char *err, size_t errn) {
    char e[64] = "bad-key";
    const uint8_t *salt = NULL, *now = kdbx_challenge(f, n);
    KWays w;
    *main = -1;
    if (says_ways(f, n, &w)) salt = kways_challenge_of(&w);
    int answer = salt && now && !memcmp(salt, now, 32);  /* what its ways open is a key with a YubiKey's answer in it, to this salt */
    if (!t->n && t->why) snprintf(e, sizeof e, "%s", t->why);
    for (int i = 0; i < t->n; i++) {
        if (!doc_ours(d, f, n, t->c[i], answer && t->m[i] < 0, e, sizeof e)) { memcpy(comp, t->c[i], 32); *main = t->m[i]; return 0; }
        if (strcmp(e, "bad-password")) break;
    }
    /* a way of ours opened, and the file refuses the key it keeps: the password was changed by another program */
    snprintf(err, errn, "%s", !strcmp(e, "bad-password") && t->ring ? "ways-stale" : code(e));
    return -1;
}

/* ================= the file ================= */

int vp_source(Vault *v, int *fd, int *kdbx, char *err, size_t errn) {
    char rep[1024];
    *kdbx = 0;
    v->placed = 0;
    int a = v == &vaults[V_MAIN] ? va_armed() : VA_NONE;
    if (a == VA_OPEN) {
        if (rpc_to("check", arm->to, NULL, fd, rep, sizeof rep, err, errn)) return -1;
        v->placed = 1;
    } else if (v == &vaults[V_MAIN] && vp_where()) {
        if (rpc(a == VA_COPY ? (arm->later ? "{\"op\":\"read\",\"kept\":true,\"later\":true}" : "{\"op\":\"read\",\"kept\":true}") : "{\"op\":\"read\"}", fd, rep, sizeof rep, err, errn)) return -1;
        v->placed = 1;
        if (v->k) v->k->older = strstr(rep, "\"older\":true") != NULL;
        else if (strstr(rep, "\"older\":true")) v->placed = 2;
    } else {
        if (v == &vaults[V_MAIN] && vp_unknown) { snprintf(err, errn, "io"); return -1; }
        if (vault_other) { snprintf(err, errn, "not-found"); return -1; }
        *fd = openat(vault_dirfd, v->file, O_RDONLY | O_CLOEXEC);
        if (*fd < 0) { snprintf(err, errn, "%s", errno == ENOENT ? "not-found" : "io"); return -1; }
        return 0;
    }
    uint8_t sig[8];
    *kdbx = pread(*fd, sig, 8, 0) == 8 && kdbx_is(sig, 8);
    return 0;
}

int vp_peek(void) { char rep[256], err[64]; int fd = -1; return rpc("{\"op\":\"read\",\"peek\":true}", &fd, rep, sizeof rep, err, sizeof err) ? -1 : fd; }

void kd_probe(Vault *v) {
    int fd = -1, kdbx = 0, main = KM_PASSWORD;
    char err[64];
    KWays w;
    size_t n = 0;
    char id[33];
    Copy cp;
    v->exists = 1;                                       /* there is one, even if it can't be reached now */
    where_vault(id);
    less_now = NULL;
    asks_kib = 0;
    ways_old = 0;
    less_mark[0] = 0;
    if (vp_source(v, &fd, &kdbx, err, sizeof err)) { memset(&w, 0, sizeof w); if (copy_read(id, &w, &cp)) w.n = 0; main = cp.main; slots_of(v, NULL, &w, main, NULL); return; }
    uint8_t *b = read_all(fd, &n);
    close(fd);
    if (!b) v->exists = -1;
    else if (kdbx) { ways_of_file(id, b, n, &w, &main); less_now = file_less(id, b, n); asks_kib = asks_a_lot(b, n); ways_old = ways_are_old(b, n); if (less_now) file_mark(less_now, b, n, less_mark); slots_of(v, NULL, &w, main, NULL); }
    else if (vf_parse(b, n, &v->h) != VF_OK) v->exists = -1;
    free(b);
}

/* The document as a file, checked: opened again and compared. In smem. */
static int doc_write(Kd *k, const Opens *o, uint8_t **b, size_t *n, char *err, size_t errn) {
    *b = NULL;
    snprintf(err, errn, "memory");
    ready_join(k);
    if (o->answer != (k->d.kept != NULL) || (o->answer && memcmp(o->salt, k->d.kept->salt, 32))) { snprintf(err, errn, "missing-factor"); return -1; }      /* its key goes with the salt it has: a new one needs the YubiKey again */
    k->d.ready = o == k->o && k->ready && k->ready->ok && !k->d.kdfx ? k->ready : NULL;
    char have[33];
    int keepid = !k->id_in && doc_id(&k->d, have);       /* a real id is already in it and ours is only minted: never write the minted one over it */
    int r = FAILS("write") || kmap_rev_new(&k->d) || (!keepid && kdbxw_custom_set(kdbxw_meta(&k->d), M_VAULT, k->id)) || ways_into(k, &k->d, o) || kdbxw_write(&k->d, o->comp, b, n, err, errn) || kdbxw_verify(&k->d, *b, *n, o->comp, err, errn);
    if (k->d.ready) k->ready->ok = 0;                    /* it serves one write */
    k->d.ready = NULL;
    if (r && !strcmp(err, "kept-salt")) snprintf(err, errn, "missing-factor");
    if (!r) return 0;
    sm_free(*b);
    *b = NULL;
    return -1;
}

/* apart: the last version of before is set apart, for the person to open */
static int good_id(const char *id, int in, int apart) { char j[112], rep[256], e[64]; snprintf(j, sizeof j, "{\"op\":\"good\",\"vault\":\"%s\"%s%s}", id, in ? ",\"in\":true" : "", apart ? ",\"apart\":true" : ""); return rpc(j, NULL, rep, sizeof rep, e, sizeof e); }
/* an .lvault says who it is in its header */
void vp_good(Vault *v) { char id[33]; hexs(v->h.vault_id, 16, id); if (v->placed && !v->k) good_id(id, 0, 0); }

/* f is, untouched, a save ours came after: a backup put back, or an earlier copy that a service wrote again. (vplace knows the last few
 * by their bytes; this, any of the last 64 saves.) It may be on purpose, so it isn't undone: it is told, with a button to join the later one */
static int earlier(const KSnap *f, const KdbxDoc *fd, const KdbxDoc *ours, const char *rev) {
    return !f->ext && f->rev[0] && rev[0] && strcmp(f->rev, rev) && kmap_seen(ours, f->rev) && !kmap_seen(fd, rev);
}
/* 1 if nd is the same vault as k. A file that opens with our key but is a different vault must never be merged in: that would
 * mix two people's items, or show one vault's items through another. When our identity is the file's own (id_in), nd must
 * carry that identity. When we only minted it here (an imported file not yet saved by us: two computers each mint their own
 * for the same file), the identity isn't proof -- so the root group decides, as the first unlock does, and nothing of a
 * stranded machine's is lost when the other's version arrives. A different vault has a different root. */
static int same_vault(const Kd *k, const KdbxDoc *nd) {
    const char *in = kdbxw_custom(kdbxw_meta(nd), M_VAULT);
    if (k->id_in && in && in[0]) return doc_is(nd, k->id);
    uint8_t a[16], b[16];
    root_of(nd, a);
    root_of(&k->d, b);
    return !memcmp(a, b, 16);
}

/* 1 if two snapshots are of the same version: same mark, same outside-change flag, and item for item the same. Both are
 * sorted (snap_cmp), so they line up. Used to tell, when our document is past its mark (ext), whether a file is still exactly it. */
static int snap_same(const KSnap *a, const KSnap *b) {
    if (a->n != b->n || a->ext != b->ext || strcmp(a->rev, b->rev) || memcmp(a->mh, b->mh, sizeof a->mh)) return 0;
    for (int i = 0; i < a->n; i++) {
        const KSnapItem *x = &a->v[i], *y = &b->v[i];
        if (x->group != y->group || memcmp(x->id, y->id, 16) || memcmp(x->h, y->h, 16) || memcmp(x->l, y->l, 16) ||
            memcmp(x->p, y->p, 16) || memcmp(x->q, y->q, 8) || memcmp(x->w, y->w, 8)) return 0;
    }
    return 1;
}

/* the older copies that couldn't be removed, as lord-server says; and the changes kept here that nobody could ever open */
static int pending_names(const char *id, char v[][80], int max) {
    char dir[48];
    snprintf(dir, sizeof dir, "v-%s", id);
    int fd = openat(vault_dirfd, dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), n = 0;
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d) { if (fd >= 0) close(fd); return 0; }
    for (struct dirent *e; (e = readdir(d));) if (!strncmp(e->d_name, "pending", 7) && strlen(e->d_name) < 40 && strstr(e->d_name, ".kdbx") && n < max) snprintf(v[n++], 80, "%.34s/%.40s", dir, e->d_name);
    closedir(d);
    return n;
}
static int pending_left(const char *id) { char v[32][80]; return pending_names(id, v, 32); }

/* v-<id>/joined….kdbx: changes that waited and that the person joined (op_join_kin). They are in the file; what they were before stays until another save
 * has been read back, or until something is taken away from the vault: they open with what opened it then. Nothing asks about them */
static int joined_is(const char *name) { return !strncmp(name, "joined", 6); }
static void joined_put(const Kd *k, const char *from) {
    char p[80];
    size_t n = 0;
    struct stat st;
    int i = 0;
    do {
        if (i) snprintf(p, sizeof p, "v-%s/joined-%d.kdbx", k->id, i); else own_path(k->id, "joined.kdbx", p, sizeof p);
    } while (!fstatat(vault_dirfd, p, &st, AT_SYMLINK_NOFOLLOW) && ++i < 100);
    uint8_t *b = i < 100 ? own_read(from, &n) : NULL;
    if (b) own_write(p, b, n);
    free(b);
    unlinkat(vault_dirfd, from, 0);                          /* it is in the file, read back: were it left it would be asked about again */
}
static int joined_gone(const Kd *k, int go) {                /* how many there are; go: they are removed */
    char p[80];
    int fd = openat(vault_dirfd, own_path(k->id, "", p, sizeof p), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), n = 0;
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d) { if (fd >= 0) close(fd); return 0; }
    for (struct dirent *e; (e = readdir(d));) if (joined_is(e->d_name)) { n++; if (go) unlinkat(dirfd(d), e->d_name, 0); }
    closedir(d);
    return n;
}

/* The notes of what was taken away (v-<id>/forget, see forget_old), 16 bytes each. When there are more than fit, or they can't be
 * read, one that is of no ring in particular stands for them: a cleaning is due all the same, and it is for all of them at once */
#define NOTES_MAX 64
static int note_any(const uint8_t n[16]) { for (int i = 0; i < 16; i++) if (n[i] != 0xff) return 0; return 1; }
static int notes_read(const char *id, uint8_t v[NOTES_MAX][16]) {
    char p[80];
    size_t n = 0;
    struct stat st;
    own_path(id, "forget", p, sizeof p);
    uint8_t *b = own_read(p, &n);
    int c = b && n % 16 == 0 && n / 16 <= NOTES_MAX ? (int)(n / 16) : 0;
    if (c) memcpy(v, b, n);
    else if (b || !fstatat(vault_dirfd, p, &st, AT_SYMLINK_NOFOLLOW) || errno != ENOENT) { memset(v[0], 0xff, 16); c = 1; }      /* there, and it can't be read */
    free(b);
    return c;
}
/* writes them again without the one given (NULL: all); 0, or -1 and they are as they were */
static int notes_write(const char *id, uint8_t v[NOTES_MAX][16], int n, const uint8_t *without) {
    char p[80];
    int m = 0;
    for (int i = 0; i < n; i++) if (!without || memcmp(v[i], without, 16)) { if (m != i) memcpy(v[m], v[i], 16); m++; }
    own_path(id, "forget", p, sizeof p);
    if (!m) return unlinkat(vault_dirfd, p, 0) && errno != ENOENT ? -1 : 0;
    return own_write(p, v[0], (size_t)m * 16);
}
static int notes_add(uint8_t v[NOTES_MAX][16], int n, const uint8_t one[16]) {
    for (int i = 0; i < n; i++) if (!memcmp(v[i], one, 16)) return n;
    if (n == NOTES_MAX) { memset(v[0], 0xff, 16); n = 1; }
    memcpy(v[n], one, 16);
    return n + 1;
}
/* ---- an id this place gave a file, changed for the one the file has ----
 * What is kept under the first, v-<from>, goes to v-<k->id>. It is copied, and only when every copy is on the disk are the first ones
 * removed: lord-vault may not move anything between folders, nor rename one (its Landlock rule has no REFER or REMOVE_DIR). If it
 * fails, or the power goes, all of it is still where it was, and it is done again. The folder stays, empty.
 *   When both folders exist nothing is written over:
 *   pending…  a waiting change takes a name nobody has.
 *   kept/     a copy too (one whose contents are there already isn't repeated). They go with "forget": a note is taken away once the
 *             copies in its own folder are clean, so a note that went alone, or stayed alone, would leave copies here that a key
 *             somebody took away still opens. (It says nothing of items: one that was deleted can't come back because of it.)
 *   forget    both lists, together.
 *   mail      both lists. A file of Mail's keys noted in another vault's folder counts as that vault's, so a list left behind would
 *             silence the warning that this one lost the key of its own.
 *   last      the one from here: it is about the newest version kept, which is ours.
 *   swap      lord-server's: only if there is none. Without it a temporary file isn't removed, no more.
 * "ways" and "name" are written again from what is open. "ways" stays until lord-server knows the new id (tell): it is what says that
 * this isn't done, and lord-server writes copies under the id it knows. Doing it twice is the same as once. */
typedef struct { char from[340], to[340]; int made; } Carry;

/* src's contents in dir, as name or, when that one is taken, as another. 0, and c says where */
static int carry_one(const Kd *k, Carry *c, const char *src, const char *dir, const char *name, int pending) {
    size_t n = 0, m = 0;
    struct stat st;
    snprintf(c->from, sizeof c->from, "%s", src);
    c->made = 0;
    uint8_t *b = own_read(src, &n);
    if (!b) return -1;
    for (int i = 0; i < 1000; i++) {
        if (pending) snprintf(c->to, sizeof c->to, i ? "%s/pending-%d.kdbx" : "%s/pending.kdbx", dir, i);
        else snprintf(c->to, sizeof c->to, i ? "%s/%s.%d" : "%s/%s", dir, name, i);
        if (!strcmp(c->to, k->pend)) continue;           /* the next change that has to wait goes there */
        if (!fstatat(vault_dirfd, c->to, &st, AT_SYMLINK_NOFOLLOW)) {
            uint8_t *o = own_read(c->to, &m);
            int same = o && m == n && !memcmp(o, b, n);
            free(o);
            if (!same) continue;
            free(b);
            return 0;
        }
        int r = errno == ENOENT ? own_write(c->to, b, n) : -1;
        c->made = !r;
        free(b);
        return r;
    }
    free(b);
    return -1;
}
/* both lists of removal notes, in to's folder */
static int carry_notes(const char *from, const char *to) {
    uint8_t a[NOTES_MAX][16], b[NOTES_MAX][16];
    int n = notes_read(from, a), m = notes_read(to, b), was = m;
    uint8_t first[16];
    if (!n) return 0;
    if (m) memcpy(first, b[0], 16);
    for (int i = 0; i < n; i++) m = notes_add(b, m, a[i]);
    return m == was && !memcmp(first, b[0], 16) && !note_any(b[0]) ? 0 : notes_write(to, b, m, NULL);
}
/* and both of Mail's files, 17 bytes each, in any order and as many as there are */
static int by_line(const void *a, const void *b) { return memcmp(a, b, 17); }
static int carry_mail(const char *from, const char *to) {
    char p[80], q[80];
    size_t n = 0, m = 0;
    struct stat st;
    if (fstatat(vault_dirfd, own_path(from, "mail", p, sizeof p), &st, AT_SYMLINK_NOFOLLOW)) return errno == ENOENT ? 0 : -1;
    if (!st.st_size) return 0;
    uint8_t *a = own_read(p, &n), *b = own_read(own_path(to, "mail", q, sizeof q), &m), *o = NULL;
    int r = -1;
    n = a ? n / 17 : 0;
    m = b ? m / 17 : 0;
    if (a && (b || (fstatat(vault_dirfd, q, &st, AT_SYMLINK_NOFOLLOW) && errno == ENOENT) || !st.st_size)) o = malloc((n + m) * 17 + 1);
    if (o) {
        size_t at = 0;
        if (m) memcpy(o, b, m * 17);
        if (n) memcpy(o + m * 17, a, n * 17);
        qsort(o, n + m, 17, by_line);
        for (size_t i = 0; i < n + m; i++) if (!at || memcmp(o + (at - 1) * 17, o + i * 17, 17)) { if (at != i) memmove(o + at * 17, o + i * 17, 17); at++; }
        r = at ? own_write(q, o, at * 17) : 0;
    }
    free(a); free(b); free(o);
    return r;
}
/* pn: names somebody has of the ones that wait, put right. 0; -1: all of it is where it was */
static int carry_own(const Kd *k, const char *from, char (*pn)[80], int np) {
    static const char *const sub[] = { "", "/kept" };
    char p[80], q[80], dir[2][48];
    struct stat st;
    int n = 0, room = 0, bad = 0;
    if (fstatat(vault_dirfd, own_path(from, "", p, sizeof p), &st, AT_SYMLINK_NOFOLLOW)) return errno == ENOENT ? 0 : -1;
    if (FAILS("adopt")) return -1;
    Carry *c = NULL;
    for (int s = 0; s < 2 && !bad; s++) {
        snprintf(p, sizeof p, "v-%.32s%s", from, sub[s]);
        snprintf(dir[s], sizeof dir[s], "v-%.32s%s", k->id, sub[s]);
        int fd = openat(vault_dirfd, p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) { bad = errno != ENOENT; continue; }
        if (mkdirat(vault_dirfd, dir[s], 0700) && errno != EEXIST) { close(fd); bad = 1; continue; }
        DIR *d = fdopendir(fd);
        if (!d) { close(fd); bad = 1; continue; }
        for (struct dirent *e; !bad && (e = readdir(d));) {
            char src[340];
            if (e->d_name[0] == '.' || (!s && !joined_is(e->d_name) && (strncmp(e->d_name, "pending", 7) || !strstr(e->d_name, ".kdbx")))) continue;
            snprintf(src, sizeof src, "%s/%.255s", p, e->d_name);
            if (fstatat(vault_dirfd, src, &st, AT_SYMLINK_NOFOLLOW)) { bad = 1; break; }
            if (!S_ISREG(st.st_mode) || !st.st_size) continue;
            if (n == room) {
                Carry *m = realloc(c, sizeof *c * (size_t)(room += 32));
                if (!m) { bad = 1; break; }
                c = m;
            }
            bad = carry_one(k, &c[n], src, dir[s], e->d_name, !s && !joined_is(e->d_name));
            if (!bad) n++;
        }
        closedir(d);
    }
    size_t ln = 0;
    uint8_t *l = bad ? NULL : own_read(own_path(from, "last", p, sizeof p), &ln);
    bad = bad || (l && own_write(own_path(k->id, "last", q, sizeof q), l, ln));
    free(l);
    l = bad ? NULL : own_read(own_path(from, "swap", p, sizeof p), &ln);
    if (l && fstatat(vault_dirfd, own_path(k->id, "swap", q, sizeof q), &st, AT_SYMLINK_NOFOLLOW)) bad = own_write(q, l, ln) != 0;
    free(l);
    bad = bad || carry_mail(from, k->id) || carry_notes(from, k->id);
    int fd = bad ? -1 : openat(vault_dirfd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);      /* the new folder's own name */
    if (fd >= 0) { bad = fsync(fd) != 0; close(fd); } else bad = 1;
    if (bad) { while (n--) if (c[n].made) unlinkat(vault_dirfd, c[n].to, 0); free(c); return -1; }
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < np; j++) if (!strcmp(pn[j], c[i].from)) snprintf(pn[j], 80, "%.79s", c[i].to);
        unlinkat(vault_dirfd, c[i].from, 0);
    }
    free(c);
    static const char *const rest[] = { "forget", "mail", "last", LASTWAY, "swap", "name", KNOWN, KNOWN_NEXT, ANSWER };
    for (size_t i = 0; i < sizeof rest / sizeof *rest; i++) unlinkat(vault_dirfd, own_path(from, rest[i], p, sizeof p), 0);
    return 0;
}

/* lord-server is told whose the vault in that place is. Not while something of it is still under the id it had before: that is how
 * the next unlock finds it. 0: told; -1: it is to be told again (untold), and with apart if that was asked for */
static int good_as(Kd *k, int apart, char (*pn)[80], int np) {
    char p[80];
    k->untold = 1;
    k->apart |= apart;
    if (k->from[0] && carry_own(k, k->from, pn, np)) return -1;
    if (good_id(k->id, k->id_in, k->apart)) return -1;
    if (k->from[0]) unlinkat(vault_dirfd, own_path(k->from, "ways", p, sizeof p), 0);
    k->from[0] = 0;
    k->untold = k->apart = 0;
    return 0;
}
static void good(Kd *k) { good_as(k, k->apart, NULL, 0); }

/* where the next change that has to wait goes: a name nobody has, as what is there isn't written over */
static int pend_free(Kd *k) {
    for (int i = 0; i < 1000; i++) {
        char f[32];
        struct stat st;
        snprintf(f, sizeof f, i ? "pending-%d.kdbx" : "pending.kdbx", i);
        if (fstatat(vault_dirfd, own_path(k->id, f, k->pend, sizeof k->pend), &st, AT_SYMLINK_NOFOLLOW) && errno == ENOENT) return 0;
    }
    return -1;
}

/* The file says who it is, and ours was only given here: another computer that opened the same file saved it first. Its identity is
 * the vault's from now on, so the one in the file never changes under that computer. The caller has seen that it is the same vault
 * (same_vault). 0; -1: what is kept here couldn't be brought along, and nothing has changed: the file isn't taken in, what isn't
 * saved goes on waiting under the id of before, and it is tried again. */
static int adopt_id(Kd *k, const KdbxDoc *nd) {
    char in[33], was[33], pend[1][80];
    struct stat st;
    if (k->id_in || !doc_id(nd, in)) return 0;
    if (!strcmp(in, k->id)) { k->id_in = 1; return 0; }  /* ours, in the file: a save whose answer never came did reach it */
    memcpy(was, k->id, 33);
    memcpy(pend[0], k->pend, 80);
    memcpy(k->id, in, 33);
    if (carry_own(k, was, pend, 1)) { memcpy(k->id, was, 33); return -1; }
    k->id_in = 1;
    if (strcmp(pend[0], k->pend)) memcpy(k->pend, pend[0], 80);
    else pend_free(k);
    k->unmerged = pending_left(k->id) - !fstatat(vault_dirfd, k->pend, &st, AT_SYMLINK_NOFOLLOW);      /* the next unlock brings them in */
    copy_write(k);
    memcpy(k->from, was, 33);
    good_as(k, 0, NULL, 0);                              /* if it can't be told now, it is with the next one, or when it is opened again */
    return 0;
}

/* The version that is in the file now, and what is here that it doesn't have, together. fd is closed. 0; -1: nothing
 * changed, and k says what is the matter. */
static int absorb(Vault *v, int fd, char *err, size_t errn) {
    Kd *k = v->k;
    KdbxDoc nd;
    Base b;
    KMerge g;
    size_t n = 0;
    int main = k->o->main, r = -1, mine = 0;
    uint8_t *f = read_all(fd, &n), comp[32];
    close(fd);
    k->behind = 1;
    memcpy(comp, k->o->comp, 32);
    snprintf(err, errn, "corrupt");
    if (f) r = doc_ours(&nd, f, n, comp, k->o->answer, err, errn);
    if (r && k->maybe && !strcmp(err, "bad-password")) {     /* a change of keys that did reach the file */
        memcpy(comp, k->maybe, 32);
        main = k->maybe_main;
        r = doc_open(&nd, f, n, comp, err, errn);
        mine = !r;
    }
    if (mine && next_take(k->id, f, n)) mine = 0;          /* and what is to be remembered with it is already */
    k->otherkey = r && !strcmp(err, "bad-password");
    if (k->otherkey) {
        KWays w;
        size_t bn = 0;
        const uint8_t *x = kdbxw_public_of(f, n, KWAYS_ITEM, &bn);
        k->other_both = x && !kways_parse(&w, x, bn) && kways_is_both(&w);
    }
    free(f);
    k->damaged = r && !k->otherkey;
    if (r) { snprintf(err, errn, "%s", k->otherkey ? "other-key" : "damaged"); sm_wipe(comp, sizeof comp); return -1; }
    if (!same_vault(k, &nd)) { kdbxw_free(&nd); sm_wipe(comp, sizeof comp); snprintf(err, errn, "join-other"); return -1; }   /* another vault in our place: never merged in */
    /* the same vault under another id (we only minted ours): take the file's. If the file has ours, it is in the file now */
    if (adopt_id(k, &nd)) { kdbxw_free(&nd); sm_wipe(comp, sizeof comp); snprintf(err, errn, "io"); return -1; }
    snprintf(err, errn, "memory");
    /* What it hadn't seen of our last save, and what hasn't been saved yet, goes in it, and is saved. Not in an old version somebody
     * put back: that one is told. */
    int join = k->dirty || (!k->older && !read_only(&nd));
    r = base_of_doc(&b, &nd);
    if (!r && !k->dirty && !k->older && !k->base.ext && earlier(&b, &nd, &k->d, k->base.rev)) { k->older = k->apart = 1; join = 0; }
    if (join) k->older = 0;                              /* there were changes of ours waiting, and with them all of ours goes in */
    if (r) kdbxw_free(&nd);
    else if (join && take_in(k, &nd, &k->base, &k->d, &g)) { kdbxw_free(&nd); base_free(&b); r = -1; }
    else r = take_doc(v, &nd, comp, main, &b, join ? &g : NULL);
    sm_wipe(comp, sizeof comp);
    if (r) return -1;
    k->behind = 0;
    if (mine) next_keep(k->id, k->o->comp);
    if (k->older && !k->ro && mail_missing(k, &k->d)) k->dirty = 1;      /* an earlier save, but the files of Mail's keys are the ones of now */
    sm_free(k->maybe);
    k->maybe = NULL;
    err[0] = 0;
    return 0;
}

/* reads the file again: when it has a version that isn't here */
static int refresh(Vault *v, char *err, size_t errn) {
    int fd = -1, kdbx = 0;
    if (vp_source(v, &fd, &kdbx, err, errn)) return -1;
    if (!kdbx) { close(fd); v->k->behind = v->k->damaged = 1; snprintf(err, errn, "damaged"); return -1; }
    return absorb(v, fd, err, errn);
}

/* What is in the file now, read from the disk, is what is here: only then a copy with changes can go. It needs no key
 * derivation: these are the bytes just written. */
static int in_the_file(Vault *v) {
    char err[64];
    size_t n = 0;
    int fd = vp_peek();
    if (fd < 0) return 0;
    uint8_t *b = read_all(fd, &n);
    close(fd);
    int ok = b && !kdbxw_verify(&v->k->d, b, n, v->k->o->comp, err, sizeof err);
    free(b);
    return ok;
}

/* what can't go to the file now, in this vault's folder, with the vault's key: the next unlock joins it. It is written over what
 * this same open vault left there before, which is all in it */
static int pending_out(Kd *k) {
    char *t = ksnap_text(&k->base), err[64];
    uint8_t *b = NULL;
    size_t n = 0;
    XNode *m = kdbxw_meta(&k->d);
    int bad = !t || kdbxw_custom_set(m, M_BASE, t) || doc_write(k, k->o, &b, &n, err, sizeof err);
    if (t) kdbxw_custom_set(m, M_BASE, NULL);
    sm_free(t);
    bad = bad || own_write(k->pend, b, n);
    sm_free(b);
    return bad ? -1 : 0;
}

static int save_ex(Vault *v, int again) {
    Kd *k = v->k;
    char err[64] = "";
    uint8_t sum[32];
    int was = k->waiting, merged = 0, r = -1;
    if (k->ro) return VF_EREADONLY;
    if (mail_save(k, &v->m)) return VF_EIO;
    /* on a failure nothing is saved, and what the person has stays: the next save compares again and finishes it */
    if (kmap_store(&k->d, &v->m, now_s())) return VF_ENOMEM;
    k->dirty = 1;
    if (k->behind) { if (!refresh(v, err, sizeof err)) merged = 1; }
    for (int turn = 0; turn < 6 && r && !err[0]; turn++) {
        uint8_t *b = NULL;
        size_t n = 0;
        int theirs = -1;
        if (doc_write(k, k->o, &b, &n, err, sizeof err)) return !strcmp(err, "too-big") ? VF_EFORMAT : VF_ENOMEM;     /* nothing was touched */
        int h = hand("save", 0, again, b, n, &theirs, err, sizeof err);
        if (!h) sha256(b, n, sum);
        sm_free(b);
        if (!h) r = 0;
        else if (h > 0 && !absorb(v, theirs, err, sizeof err)) merged = 1;     /* another program changed it since: both, and again */
        if (h && !err[0] && turn == 5) snprintf(err, sizeof err, "io");
    }
    int ret = VF_OK;
    if (!r) {
        Base b;
        k->waiting = k->dirty = 0;
        k->id_in = 1;
        k->why[0] = 0;
        if (!base_of_doc(&b, &k->d)) { last_write(k, sum, b.rev); base_put(k, &b); }      /* if not, the one before stays: more is asked, nothing is lost */
        copy_write(k);
        struct stat ps;
        if (!fstatat(vault_dirfd, k->pend, &ps, AT_SYMLINK_NOFOLLOW) && in_the_file(v)) unlinkat(vault_dirfd, k->pend, 0);
        if (joined_gone(k, 0) && in_the_file(v)) joined_gone(k, 1);
        v->m.dirty = 0;
    } else {
        k->waiting = 1;
        snprintf(k->why, sizeof k->why, "%.23s", err[0] ? err : "io");
        if (rpc_lost) k->behind = 1;                     /* it may have been written: looked at before the next one */
        if (pending_out(k)) ret = VF_ENOTSAVED;
    }
    slots_now(v);
    ready_start(k);
    if (merged) vault_event("outside", V_MAIN);
    else if (was != k->waiting) vault_event("place", V_MAIN);
    return ret;
}
int kd_save(Vault *v) { return save_ex(v, 0); }

/* ================= changing how it opens ================= */

static int composite(int main, const VFactors *f, uint8_t c[32], char *err, size_t errn);
/* The new file, opened as anyone would with the new key, holds the same as the document, and each way in p leads to it.
 * With a password and a key, both: the ones that are here open it, and there is always one. rec: the new recovery key, only when none can be asked for (kd_slot_both);
 * then it is what has to open it, as it will be shown. */
static int opens_right(const uint8_t *f, size_t n, const Opens *o, const KdbxDoc *d, const KWKeep *p, int np, const BothKey *both, const char *rec) {
    KdbxDoc t;
    KWays w;
    uint8_t ring[32], c[32];
    char err[64], *r64 = o->has_ring ? b64_encode(o->ring, 32) : NULL;
    size_t bn = 0;
    if (FAILS("read-back") || doc_open(&t, f, n, o->comp, err, sizeof err)) { sm_free(r64); return 0; }
    int ok = !d || kdbxw_equal(&t, d, err, sizeof err);
    const uint8_t *b = kdbxw_public(&t, KWAYS_ITEM, &bn);
    const char *s = kdbxw_custom(kdbxw_meta(&t), M_WAYS);
    if (o->has_ring) ok = ok && r64 && s && strstr(s, r64) && b && !kways_parse(&w, b, bn) && w.n == o->w.n && !kways_file_key(&w, o->ring, c) && !memcmp(c, o->comp, 32);
    for (int i = 0; ok && i < np; i++) {
        int hit = 0;
        if (p[i].type == KW_BOTH) {                      /* a key that may not be here: the block has it, and says that whoever had the ring key put it there */
            KWKeep z;
            for (int q = 0; q < w.n && !hit; q++) hit = !kways_keep(&w, q, o->ring, &z) && vc_equal(z.secret, p[i].secret, 32) && !memcmp(z.pk, p[i].pk, 32) && z.ncred == p[i].ncred && !memcmp(z.cred, p[i].cred, z.ncred);
            sm_wipe(&z, sizeof z);
            ok = hit;
            continue;
        }
        for (int q = 0; q < w.n && !hit; q++) hit = w.w[q].type == p[i].type && !kways_open(&w, q, p[i].secret, ring) && !kways_file_key(&w, ring, c) && !memcmp(c, o->comp, 32);
        ok = hit;
    }
    if (o->has_ring && kways_is_both(&o->w)) {
        int here = 0;
        for (int i = 0; ok && both && i < both->n; i++) {
            int q = kways_answers(&w, both->hs[i]);
            if (q < 0) continue;                         /* the one being taken off */
            ok = !kways_open_both(&w, q, both->hs[i], both->pwkey, ring) && !kways_file_key(&w, ring, c) && !memcmp(c, o->comp, 32);
            here++;
        }
        if (ok && np && !here) ok = rec && !composite(KM_RECOVERY, &(VFactors){ .recovery = rec }, c, err, sizeof err) && !memcmp(c, o->comp, 32);
    }
    sm_wipe(ring, sizeof ring);
    sm_wipe(c, sizeof c);
    sm_free(r64);
    kdbxw_free(&t);
    return ok;
}

/* Something is taken away. Before it is, the block of ways the vault has is noted in v-<id>/forget (16 bytes each, one per
 * removal): the copies made with any of those are to go, whatever happens in between. A note leaves only when that removal never
 * happened, or once the cleaning is confirmed; a new one is added to the ones that are still due. It is ours, in our folder:
 * nothing in a vault's file can order anything to be removed. */
static int forget_mark(const Kd *k) {
    uint8_t v[NOTES_MAX][16];
    int n = notes_read(k->id, v), m = notes_add(v, n, k->o->w.id);
    return m == n ? 0 : notes_write(k->id, v, m, NULL);
}
/* 1: there is work to do: the vault's block isn't one of those any more. The note of a removal that never happened is taken out */
static int forget_due(const Kd *k) {
    uint8_t v[NOTES_MAX][16];
    int n = notes_read(k->id, v), due = 0;
    if (!n || !k->o->has_ring || k->stale || k->lost_ways) return 0;
    for (int i = 0; i < n; i++) due |= note_any(v[i]) || memcmp(v[i], k->o->w.id, 16);
    for (int i = 0; i < n; i++) if (!note_any(v[i]) && !memcmp(v[i], k->o->w.id, 16)) { notes_write(k->id, v, n, k->o->w.id); break; }
    return due;
}

/* The older copies of this vault go. k->leftover: how many couldn't; -1, nobody knows, and it is said too: it isn't zero. The mark
 * stays until it is known, so it is asked again each time it opens.
 *   lord-server cleans the copies of the vault it has in that place, so it has to know first that it is this one, with everything
 * that was under another id brought here, and which later version is to be set apart. If it can't be told, nothing is cleaned and
 * no note is removed. It is asked by name as well: were it another, it says no. pn: as in carry_own */
static void forget_old(Kd *k, char (*pn)[80], int np) {
    char j[80], f[80], rep[256], err[64];
    int r = -1;
    k->leftover = -1;
    if ((k->untold || k->from[0] || k->apart || k->older) && good_as(k, 0, pn, np)) return;      /* once more does no harm */
    snprintf(j, sizeof j, "{\"op\":\"forget\",\"vault\":\"%s\"}", k->id);
    for (int i = 0; i < 2 && r; i++) r = rpc(j, NULL, rep, sizeof rep, err, sizeof err);
    const char *p = r ? NULL : strstr(rep, "\"left\":");
    if (!p) return;
    k->leftover = atoi(p + 7) + pending_left(k->id);
    joined_gone(k, 1);
    if (!atoi(p + 7)) unlinkat(vault_dirfd, own_path(k->id, "forget", f, sizeof f), 0);      /* confirmed: only the version of now is left, so it was for all of them */
}

/* The date the file's key was last changed ("MasterKeyChanged": other programs tell from it when it is time for a new one). It goes
 * with the key: only when what opens the file is another password or key file. *was: the text of before, for key_date_back.
 * -1: no memory, and nothing changed. */
static int key_date(Kd *k, const Opens *want, char **was) {
    XNode *m = kdbxw_meta(&k->d);
    if (!m || vc_equal(want->comp, k->o->comp, 32)) return 0;
    if (!(*was = sm_strdup(xml_text(xml_child(m, "MasterKeyChanged"))))) return -1;
    return kdbxw_time_set(m, "MasterKeyChanged", now_s());
}
static void key_date_back(Kd *k, char **was) {
    if (*was && **was) kdbxw_child_set(kdbxw_meta(&k->d), "MasterKeyChanged", *was);
    sm_free(*was);
    *was = NULL;
}

/* THE way a vault's keys change (docs/PASSWORDS-KDBX.md 4.3): a password, a way added or taken off, a new recovery key, the
 * ways put right after another program changed the password. want: how it is to open; taken, whatever happens.
 *   The new file is written beside the vault, read from the disk and opened with the new state, and only then takes its
 * place, in one rename. Until that moment the vault, our copy of the ways and what is in memory are the ones of before, and
 * a failure leaves them so. It never waits: with the disk missing, or changes from outside to take in first, it is refused.
 * forget: something was taken away, so the older copies kept here, which it still opens, go too. */
static int change_keys(Vault *v, Opens *want, int forget, const KWKeep *p, int np, const BothKey *both, const char *rec, char *err, size_t errn) {
    Kd *k = v->k;
    uint8_t *b = NULL, *disk = NULL, sum[32], got[32];
    size_t n = 0, dn = 0;
    int fd = -1, h, done = 0, asked = 0, v3 = -1;
    char rep[256], *dated = NULL;
    snprintf(err, errn, "%s", k->ro ? "read-only" : "waiting");
    if (k->ro || k->waiting || k->dirty) goto out;
    if (want->answer && want->has_ring) kways_challenge(&want->w, want->salt);      /* a new ring key makes a block that doesn't say it */
    if (k->behind && refresh(v, err, errn)) goto out;
    if (k->dirty && (kd_save(v), k->waiting || k->dirty)) { snprintf(err, errn, "waiting"); goto out; }
    if (forget && forget_mark(k)) { snprintf(err, errn, "io"); goto out; }
    if (key_date(k, want, &dated)) { snprintf(err, errn, "memory"); goto out; }
    if (want->to4 && k->d.major == 3) { v3 = k->d.minor; kdbxw_to4(&k->d); }
    want->to4 = 0;
    if (doc_write(k, want, &b, &n, err, errn)) goto out;
    if ((forget || np) && next_note(k->id, want, forget ? NULL : p, b, n)) { snprintf(err, errn, "io"); goto out; }
    h = hand("stage", 0, 0, b, n, &fd, err, errn);
    if (h > 0) goto changed;
    if (h < 0) { char e[64]; rpc("{\"op\":\"unstage\"}", NULL, rep, sizeof rep, e, sizeof e); goto out; }
    disk = read_all(fd, &dn);
    if (fd >= 0) close(fd);
    fd = -1;
    if (!disk || dn != n || memcmp(disk, b, n) || !opens_right(disk, dn, want, &k->d, p, np, both, rec)) {
        char e[64];
        rpc("{\"op\":\"unstage\"}", NULL, rep, sizeof rep, e, sizeof e);
        snprintf(err, errn, "read-back");
        goto out;
    }
    h = rpc("{\"op\":\"commit\"}", &fd, rep, sizeof rep, err, errn);
    if (!h && strstr(rep, "\"changed\":true")) goto changed;
    if (h && rpc_lost) {
        /* no answer: the file is one or the other, and it says which */
        char e[64];
        sha256(b, n, sum);
        int seen = !rpc("{\"op\":\"read\",\"peek\":true}", &fd, rep, sizeof rep, e, sizeof e);
        free(disk);
        disk = seen ? read_all(fd, &dn) : NULL;
        if (fd >= 0) close(fd);
        fd = -1;
        if (disk) { sha256(disk, dn, got); h = memcmp(sum, got, 32) != 0; }
        else {                                           /* not even that: known when the disk is back (absorb) */
            if (!k->maybe) k->maybe = sm_alloc(32);
            if (k->maybe) { memcpy(k->maybe, want->comp, 32); k->maybe_main = want->main; }
            k->behind = asked = 1;
            snprintf(err, errn, "unconfirmed");
        }
    }
    if (h) goto out;
    /* it is the vault. Nothing below can fail */
    ready_drop(k);
    opens_free(k->o);
    k->o = want;
    want = NULL;
    k->stale = k->lost_ways = k->older = 0;
    k->id_in = 1;                                        /* a key change confirmed in the file: our save, its id now the file's own */
    if (forget) forget_old(k, NULL, 0);
    copy_write(k);
    if ((forget || np) && !next_take(k->id, b, n)) known_write(k, forget ? NULL : p);
    char rev[17];
    sha256(b, n, sum);
    if (kmap_rev(&k->d, rev)) last_write(k, sum, rev);
    slots_now(v);
    ready_start(k);
    err[0] = 0;
    done = 1;
    goto out;
changed:                                                 /* by another program, right now: that goes first */
    key_date_back(k, &dated);
    if (v3 >= 0) { k->d.major = 3; k->d.minor = v3; v3 = -1; }
    if (fd >= 0) { char e[64]; if (!absorb(v, fd, e, sizeof e)) vault_event("outside", V_MAIN); else vault_event("place", V_MAIN); }
    if (k->dirty && !k->waiting) kd_save(v);                 /* it had written over something of ours: in the file again */
    snprintf(err, errn, "changed-now");
out:
    if (!done) key_date_back(k, &dated);
    if (!done && !asked) next_drop(k->id);
    if (!done && v3 >= 0) { k->d.major = 3; k->d.minor = v3; }
    sm_free(dated);
    if (!done && forget && !k->maybe) forget_due(k);     /* it takes the mark away: nothing changed */
    sm_free(b);
    free(disk);
    opens_free(want);
    return done ? 0 : -1;
}

/* Another program dropped the ways: a ring key of its own for the ones the person adds again.
 *   When another program changed the password nothing is done by itself (k->stale). The new key wrapped by the ring key there
 * would leave it to whoever has the old password and an earlier copy: the ring key is in that copy (review of 2026-12-24). The
 * ways that are there lead to the key of before, so they open nothing; the person puts them right in one step, the same as
 * taking something away (kd_slot, "recovery-new"): another ring key, each security key they keep touched again, a new recovery
 * key, and our copies of before removed. */
static int renew(Vault *v) {
    Kd *k = v->k;
    char err[64];
    if (!k->lost_ways || k->d.major == 3) return 0;
    Opens *o = opens_dup(k->o);
    if (!o) return -1;
    if (kways_new(&o->w, o->ring, o->comp)) { opens_free(o); return -1; }
    int r = change_keys(v, o, 0, NULL, 0, NULL, NULL, err, sizeof err);
    k->lost_ways = 1;                                    /* said until the person adds them again */
    return r;
}

static int answer_room(VjB *b);

/* ================= opening ================= */

/* another version of the vault nd is, whose key may be the one of before */
static int open_kin(Kd *k, const KdbxDoc *nd, const uint8_t comp[32], KdbxDoc *p, const uint8_t *b, size_t n, char *err, size_t errn) {
    Opens *o = NULL;
    uint8_t c[32];
    int r = doc_open(p, b, n, comp, err, errn);
    if (r && !strcmp(err, "bad-password") && opens_read(k, nd, comp, 0, &o) >= 0) {     /* the password was changed since: the ring key knows the one before */
        KWays w;
        size_t bn = 0;
        const uint8_t *x = kdbxw_public_of(b, n, KWAYS_ITEM, &bn);
        if (o->has_ring && x && !kways_parse(&w, x, bn) && !kways_file_key(&w, o->ring, c)) r = doc_open(p, b, n, c, err, errn);
        sm_wipe(c, sizeof c);
        opens_free(o);
    }
    return r;
}

/* It was locked, and the file isn't the last version that was seen here: what that one had and the file has never seen goes into
 * nd. Of the versions kept here, the newest is ours, and the newest the file has seen is the one both come from. more: the ways to
 * open ours had, if nd hadn't seen them. 1 if there was something; 0; -1: nd is half changed and is thrown away */
static int kept_in(Kd *k, KdbxDoc *nd, const KSnap *now, const uint8_t *f, size_t fn, const uint8_t comp[32], Opens **more, KMerge *g) {
    KdbxDoc ours;
    KSnap last;
    int have = 0, r = 0;
    for (int i = 0; i < 4 && !r; i++) {
        char j[64], rep[256], err[64];
        int fd = -1;
        size_t n = 0;
        KdbxDoc p;
        KSnap s;
        snprintf(j, sizeof j, "{\"op\":\"read\",\"kept\":true,\"n\":%d}", i);
        if (rpc(j, &fd, rep, sizeof rep, err, sizeof err)) break;
        uint8_t *b = read_all(fd, &n);
        close(fd);
        if (!i && b && n == fn && !memcmp(b, f, n)) { free(b); return 0; }      /* the usual case: nobody touched it */
        int bad = !b || open_kin(k, nd, comp, &p, b, n, err, sizeof err), known = bad && b && !i && last_seen(k, b, n, nd);
        free(b);
        if (known) return 0;
        if (bad) { if (!i) { k->unseen = !k->older; return 0; } continue; }
        int not = kdbxw_custom(kdbxw_meta(&p), M_VAULT) && !doc_is(&p, k->id);
        if (not || ksnap_take(&s, &p)) { bad = not ? 0 : -1; kdbxw_free(&p); if (!i) return bad; continue; }
        if (!i && (k->older || (!s.ext && earlier(now, nd, &p, s.rev)))) {
            if (!k->older) k->older = k->apart = 1;      /* vplace sets apart the later one of the ones it knows */
            mail_missing(k, &p);                         /* the keys of Mail's files, all the same: the files are here */
            ksnap_free(&s); kdbxw_free(&p);
            return mail_missing(k, nd);
        }
        int seen = kmap_seen(nd, s.rev) && (!s.ext || !s.rev[0]);
        if (!i) { ours = p; have = 1; last = s; if (seen) break; continue; }
        kdbxw_free(&p);
        if (k->nring < RING && s.rev[0]) k->ring[k->nring++] = s; else ksnap_free(&s);      /* they come from the newest to the oldest */
        if (seen) break;
    }
    if (!have) return 0;
    if (!kmap_seen(nd, last.rev) && opens_read(k, &ours, comp, 0, more) < 0) r = -1;
    r = r || take_in(k, nd, &last, &ours, g) ? -1 : g->touched || mail_missing(k, nd);
    kdbxw_free(&ours);
    ksnap_free(&last);
    return r;
}

/* changes that were left waiting, put into nd. 1 if there were; -1: nd is half changed and is thrown away */
/* kin: the person says that it is of this vault, and only they know it (op_join_kin). What it was made from is no measure of this one then: without it nothing goes
 * away or to the Trash, and what was deleted there is asked (kmap_join_said) */
static int pending_in(Kd *k, const char *name, KdbxDoc *nd, const uint8_t comp[32], KMerge *g, int kin) {
    size_t n = 0;
    uint8_t *b = own_read(name, &n);
    char err[64];
    KdbxDoc p;
    if (!b) return 0;
    int r = open_kin(k, nd, comp, &p, b, n, err, sizeof err);
    free(b);
    if (r) return 0;
    if (!doc_is(&p, k->id)) {                            /* another id: ours only if the same vault */
        uint8_t rp[16], rn[16];
        root_of(&p, rp);
        root_of(nd, rn);
        if (memcmp(rp, rn, 16)) { kdbxw_free(&p); return 0; }      /* truly another vault's, whatever folder it is in */
    }
    KSnap s;
    memset(&s, 0, sizeof s);
    mail_missing(k, &p);                                 /* the keys of Mail's files it has, too */
    char *t = sm_strdup(kdbxw_custom(kdbxw_meta(&p), M_BASE));
    int based = !kin && t && !ksnap_parse(&s, t);
    sm_free(t);
    r = kdbxw_custom_set(kdbxw_meta(&p), M_BASE, NULL) || (kin ? FAILS("merge") || kmap_join_said(nd, &p, now_s(), g) : take_in(k, nd, based ? &s : NULL, &p, g)) ? -1 : 1;
    ksnap_free(&s);
    kdbxw_free(&p);
    return r;
}

/* ================= a password and a YubiKey, as KeePassXC does it ================= */

static int slot_noted(const char *id) {
    char p[80];
    size_t n = 0;
    uint8_t *o = id[0] ? own_read(own_path(id, ANSWER, p, sizeof p), &n) : NULL;
    int s = o && n == 1 && (o[0] == '1' || o[0] == '2') ? o[0] - '0' : 0;
    free(o);
    return s;
}
static void slot_note(const char *id, const VFactors *f, int main) {
    char p[80], b = f->fit ? (char)('0' + f->fit->slot) : 0;
    int was = slot_noted(id);
    if (b && was != f->fit->slot) own_write(own_path(id, ANSWER, p, sizeof p), (const uint8_t *)&b, 1);
    if (!f->fit && main >= 0 && was) unlinkat(vault_dirfd, own_path(id, ANSWER, p, sizeof p), 0);      /* what was typed is enough now */
}

static KdAsk asked;                                      /* what the last unlock that ended in "bad-key" would ask a key */
void kd_ask_free(KdAsk *a) { free(a->head); sm_wipe(a, sizeof *a); }
int kd_ask(KdAsk *a) {
    if (!asked.head && !asked.same) return 0;
    *a = asked;
    memset(&asked, 0, sizeof asked);
    return 1;
}
static void ask_file(const uint8_t *b, size_t n, int known, int slot) {
    const uint8_t *c = kdbx_challenge(b, n);
    size_t h = b[10] == 3 ? 0 : kdbxw_header_len(b, n);
    size_t need = h ? h + 64 : n;
    kd_ask_free(&asked);
    if (!c || need > n || !(asked.head = malloc(need))) return;
    memcpy(asked.head, b, need);
    asked.nhead = need;
    asked.v3 = b[10] == 3;
    memcpy(asked.challenge, c, 32);
    asked.known = known;
    asked.slot = slot;
    /* twice in a row with that slot and it didn't open: it may be in the other one now */
    static uint8_t missed[32];
    asked.only = slot && memcmp(missed, c, 32);
    memcpy(missed, c, 32);
}
static int typed(int type) { return type == VS_PASSWORD || type == VS_PASSKEY || type == VS_KEYFILE; }
/* 1: these bytes are the last version of that vault that was seen here */
static int last_is(const char *id, const uint8_t *f, size_t fn) {
    char p[80], h[65];
    uint8_t sum[32];
    size_t n = 0;
    uint8_t *o = id[0] ? own_read(own_path(id, "last", p, sizeof p), &n) : NULL;
    if (o) { sha256(f, fn, sum); hexs(sum, 32, h); }
    int is = o && n == LAST_LEN && !memcmp(o, h, 64);
    free(o);
    return is;
}
/* what was typed opens the last version of it that is kept here */
static int opens_kept(const Tries *t) {
    char rep[256], err[64];
    int fd = -1, ok = 0;
    size_t n = 0;
    uint8_t tk[32];
    if (rpc("{\"op\":\"read\",\"kept\":true,\"n\":0}", &fd, rep, sizeof rep, err, sizeof err)) return 0;
    uint8_t *b = read_all(fd, &n);
    close(fd);
    for (int i = 0; b && i < t->n && !ok; i++) ok = !kdbx_key_fits(b, n, t->c[i], NULL, tk, err, sizeof err);
    sm_wipe(tk, sizeof tk);
    free(b);
    return ok;
}
/* what was typed isn't the key of these bytes. Is a YubiKey to be asked? (vkdbx.h) */
static void ask_for(const char *wid, const uint8_t *b, size_t n, const KWays *w, int type, const Tries *t, int armed) {
    KWays said, none;
    Copy c;
    const char *id = armed == VA_OPEN ? "" : wid;
    kd_ask_free(&asked);
    if (!typed(type) || kways_is_both(w)) return;
    int block = says_ways(b, n, &said), slot = slot_noted(id), known = slot || (block && kways_challenge_of(&said));
    copy_read(id, &none, &c);
    if (!known && (block || c.have) && (!c.have || last_is(id, b, n) || !opens_kept(t))) return;      /* it opens with what is typed, or did: a wrong password, and nothing more */
    ask_file(b, n, known, slot);
}
/* the file of the vault that is open, that another program saved: with a YubiKey before, or with what was typed being today's */
static void ask_rekey(const Kd *k, const uint8_t *b, size_t n, const KWays *w, const Tries *t) {
    int due = k->o->answer;
    kd_ask_free(&asked);
    for (int i = 0; i < t->n; i++) due |= vc_equal(t->c[i], k->o->comp, 32);
    if (due && !kways_is_both(w)) ask_file(b, n, k->o->answer, slot_noted(k->id));
}
static void ask_same(const Kd *k, int type) {
    kd_ask_free(&asked);
    if (!typed(type)) return;
    asked.same = asked.known = 1;
    asked.slot = slot_noted(k->id);
    asked.only = asked.slot != 0;
    memcpy(asked.challenge, k->o->salt, 32);
    memcpy(asked.comp, k->o->comp, 32);
}
int kd_ask_fits(const KdAsk *a, int type, const VFactors *f, const uint8_t answer[20], int slot, KdFit *o) {
    char e[64];
    memset(o, 0, sizeof *o);
    memcpy(o->challenge, a->challenge, 32);
    o->v3 = a->v3;
    o->slot = slot;
    kdbx_answer_part(answer, o->mix);
    const uint8_t *kf = type == VS_PASSWORD ? NULL : f->kraw, *in = a->v3 ? NULL : answer;
    const char *pw = type == VS_KEYFILE ? NULL : f->password;
    for (int i = 0; i < 2; i++) {                        /* nothing typed is no password or an empty one (tries_of) */
        if (i && pw) break;
        o->blank = i;
        if (!pw && !i && !kf && a->v3) continue;         /* 3.1: the composite key can't be made from nothing */
        if (kdbx_composite_key(i ? "" : pw, kf, kf ? f->krawn : 0, in, o->comp, e, sizeof e)) break;
        if (a->same ? vc_equal(o->comp, a->comp, 32) : !kdbx_key_fits(a->head, a->nhead, o->comp, a->v3 ? o->mix : NULL, o->tk, e, sizeof e)) return 0;
    }
    sm_wipe(o, sizeof *o);
    return -1;
}
/* 1: what is about to be opened has no way of ours that needs a password and a key, so that who chose that means this one; and it is what kd_ask says next */
int kd_ask_both(Vault *v) {
    int fd = -1, kdbx = 0, main, a = va_armed();
    char err[64], id[33];
    size_t n = 0;
    KWays w;
    kd_ask_free(&asked);
    if ((v->unlocked && a != VA_OPEN && a != VA_COPY && a != VA_REKEY) || a == VA_BACK) return 0;
    if (vp_source(v, &fd, &kdbx, err, sizeof err)) return 0;
    uint8_t *b = kdbx ? read_all(fd, &n) : NULL;
    close(fd);
    where_vault(id);
    if (a == VA_OPEN) id[0] = 0;
    if (b) { ways_of_file(id, b, n, &w, &main); if (!kways_is_both(&w) && (a == VA_OPEN || a == VA_COPY || !file_less(id, b, n))) ask_file(b, n, 1, slot_noted(id)); }
    free(b);
    return asked.head != NULL;
}
int kd_ways_old(Vault *v) {
    int fd = -1, kdbx = 0, old = 0;
    char err[64];
    size_t n = 0;
    if (vp_source(v, &fd, &kdbx, err, sizeof err)) return 0;
    uint8_t *b = kdbx ? read_all(fd, &n) : NULL;
    close(fd);
    if (b) old = ways_are_old(b, n);
    free(b);
    return old;
}

/* opens these bytes with what was typed, or with what the YubiKey answered for them */
static int open_typed(KdbxDoc *d, const uint8_t *b, size_t n, const Tries *t, const char *id, const KWays *w, int type, const VFactors *f, int armed, uint8_t comp[32], int *main, char *err, size_t errn) {
    const uint8_t *c = f->fit || typed(type) ? kdbx_challenge(b, n) : NULL;
    *main = -1;
    if (f->fit) {
        if (!c || memcmp(c, f->fit->challenge, 32) || (b[10] == 3) != f->fit->v3) { snprintf(err, errn, "changed-now"); return -1; }      /* another program saved it while it was being touched */
        int r = kdbxw_open_key(d, b, n, f->fit->comp, f->fit->tk, f->fit->v3 ? f->fit->mix : NULL, err, errn);
        if (!r && kmap_ids_once(d)) { kdbxw_free(d); snprintf(err, errn, "memory"); r = -1; }
        if (r) { snprintf(err, errn, "%s", code(err)); return -1; }
        memcpy(comp, f->fit->comp, 32);
        *main = type == VS_PASSKEY ? KM_BOTH : type == VS_KEYFILE ? KM_KEYFILE : KM_PASSWORD;
        return 0;
    }
    /* the very file that opened here with a YubiKey: what is typed isn't enough, and there is nothing to try */
    if (c && armed != VA_OPEN && armed != VA_COPY && slot_noted(id) && last_is(id, b, n)) { snprintf(err, errn, "bad-key"); return -1; }
    if (typed(type) || !kways_challenge_of(w) || !ways_are_old(b, n)) return open_with(d, b, n, t, comp, main, err, errn);
    snprintf(err, errn, "ways-stale");                   /* its ways open the key it had with the salt of before */
    return -1;
}

/* It opened with the YubiKey: how it opens from now on. The ways of ours go around the key it has now, by themselves, when it is only the salt that is another
 * (same_factors); and there is always a ring key, so that what waits here and the copies of before, which have the key of another salt, can be joined (open_kin).
 * look: it is only to look at. 1: something of it is to be saved */
static int settle(Opens *o, const KdbxDoc *d, int *fl, int type, const VFactors *f, int look) {
    int some = 0;
    if (look || !o->answer || kways_is_both(&o->w)) return 0;
    if (*fl & OR_STALE) {
        if (same_factors(o, d, type, f) && !kways_again(&o->w, o->ring, o->comp)) *fl &= ~OR_STALE, some = 1;
        else if (!o->w.n && !kways_new(&o->w, o->ring, o->comp)) *fl &= ~OR_STALE, some = 1;      /* there is nobody's way in it */
    } else if (!o->has_ring && !(*fl & OR_LOST) && !kways_new(&o->w, o->ring, o->comp)) o->has_ring = 1;      /* it goes with the next save: opening it changes nothing in it */
    if (o->has_ring && !(*fl & (OR_STALE | OR_LOST))) {
        kways_challenge(&o->w, o->salt);
        if (!o->has_check || !same_factors(o, d, type, f)) {
            o->check_at = key_day(d);
            o->has_check = !vc_random(o->check_n, 16) && !check_of(o->check_n, f, type, f->fit->blank, o->check);
        }
    }
    return some;
}

int kd_unlock(Vault *v, int fd, int type, const VFactors *f, char *err, size_t errn) {
    size_t n = 0;
    uint8_t *b = read_all(fd, &n), comp[32];
    int armed = va_armed(), main = -1, saved_main, older = v->placed == 2, r, pend = 0, fl = 0;
    KWays w;
    Tries t;
    KdbxDoc nd;
    Base base;
    Opens *o = NULL;
    VModel m;
    char wid[33];
    uint8_t sum[32];
    if (!b) { snprintf(err, errn, "io"); return -1; }
    where_vault(wid);
    /* asked of these bytes, not of what the window saw before */
    const char *less = armed == VA_OPEN || armed == VA_COPY ? NULL : file_less(wid, b, n);
    if (less) {
        char mark[65];
        file_mark(less, b, n, mark);
        if (strcmp(mark, anyway)) { free(b); snprintf(err, errn, "asks-less"); return -1; }      /* they weren't told, or were told of another */
    }
    ways_of_file(armed == VA_OPEN ? "" : wid, b, n, &w, &saved_main);
    if (armed == VA_OPEN) saved_main = KM_PASSWORD;
    tries_of(&t, &w, type, f);
    r = open_typed(&nd, b, n, &t, wid, &w, type, f, armed, comp, &main, err, errn);
    if (r && !strcmp(err, "bad-key")) ask_for(wid, b, n, &w, type, &t, armed);
    tries_end(&t);
    if (r) { free(b); return -1; }
    int keeps = nd.kept != NULL;
    snprintf(err, errn, "memory");
    Kd *k = kd_new();
    r = !k || base_of_doc(&base, &nd);
    /* who it is: what it says; or, if it never said, what it was given here the last time, for the file in that same place */
    char oldid[33] = "";
    if (!r) {
        uint8_t rt[16], x[16];
        Copy cp;
        KWays none;
        root_of(&nd, rt);
        if (doc_id(&nd, k->id)) {
            k->id_in = 1;
            /* the place had an id it minted here for this same file (another computer saved it with one of its own): what was
             * left waiting under that minted id is this vault's too (its root is ours), and must not be orphaned. Only for the
             * file in this place, as its neighbours are: not when opening another (VA_OPEN) or peeking a copy (VA_COPY). */
            if (armed != VA_OPEN && armed != VA_COPY && wid[0] && strcmp(wid, k->id) && (copy_read(wid, &none, &cp), cp.have) && !cp.id_in && !memcmp(cp.root, rt, 16)) memcpy(oldid, wid, 33);
        }
        else if (armed != VA_OPEN && wid[0] && (copy_read(wid, &none, &cp), cp.have) && !cp.id_in && !memcmp(cp.root, rt, 16)) memcpy(k->id, wid, 33);
        else if (vc_random(x, 16)) r = -1;
        else hexs(x, 16, k->id);
    }
    /* one that said nothing of its ways, and it is the very key that is known: another program dropped them from the person's own file, and it stays open.
     * Whoever had that key once could have written in the file as it was, without a word */
    KWays said;
    if (less && !says_ways(b, n, &said)) less = NULL;
    /* a vault that needs both, and that opens in another way than this computer knows: it opens to look at, and nothing of ours goes in it */
    int ask = !r && armed != VA_COPY && (less || ways_new(wid, comp, &w) || (strcmp(wid, k->id) && ways_new(k->id, comp, &w)));
    /* one of several: lord-server says whether it is one of the list already (a copy, which isn't opened as another vault), and brings
     * what was kept of it when it was opened as the only one, or had another number. The one that takes the principal's place too: it may have been in
     * the list. Before anything of that is looked for */
    if (!r && (vault_other ? armed != VA_COPY : armed == VA_OPEN)) {
        char q[160], rep[256], rh[33];
        uint8_t rt[16];
        root_of(&nd, rt);
        hexs(rt, 16, rh);
        snprintf(q, sizeof q, "{\"op\":\"who\",\"vault\":\"%s\",\"in\":%s,\"root\":\"%s\"}", k->id, k->id_in ? "true" : "false", rh);
        r = rpc(q, NULL, rep, sizeof rep, err, errn);
        /* this very file was opened here before, and never said who it is: with the identity it was given that time, what is kept is its own */
        const char *as = r || k->id_in ? NULL : strstr(rep, "\"as\":\"");
        if (as && strspn(as + 6, "0123456789abcdef") == 32 && as[38] == '"') { memcpy(k->id, as + 6, 32); k->id[32] = 0; }
    }
    /* what was left waiting of this vault, one or several: each goes in, or stays where it is and it is said */
    char pn[32][80];
    int np = !r && !ask && armed != VA_COPY ? pending_names(k->id, pn, 32) : 0;
    if (oldid[0] && !ask && np < 32) np += pending_names(oldid, pn + np, 32 - np);   /* also what waited under the id this place minted before */
    int all = np, kept = 0;
    KMerge told;
    Opens *mine = NULL;
    memset(&told, 0, sizeof told);
    /* an old version somebody put back is told, not undone; and the ones kept here are of the vault of now, not of another being opened */
    int look = !r && !ask && armed != VA_COPY && armed != VA_OPEN && !strcmp(wid, k->id) && !read_only(&nd);
    if (look) k->older = older;
    if (look && (kept = kept_in(k, &nd, &base, b, n, comp, &mine, &told)) < 0) r = -1;
    for (int i = 0; i < np && !r; i++) {
        KMerge one;
        memset(&one, 0, sizeof one);
        int in = pend < 0 ? 0 : pending_in(k, pn[i], &nd, comp, &one, 0);
        if (in < 0) {                                    /* half in: the file as it is, and all of them wait for another time */
            kdbxw_free(&nd);
            pend = -1;                                   /* none of them is in it, the ones before this one neither */
            if (doc_ours(&nd, b, n, comp, keeps, err, errn)) { memset(&nd, 0, sizeof nd); r = -1; }
            kmerge_free(&told);
            while (k->nring) ksnap_free(&k->ring[--k->nring]);
            if (!r && look && (kept = kept_in(k, &nd, &base, b, n, comp, &mine, &told)) < 0) r = -1;
        }
        if (in > 0) {
            for (int q = 0; q < one.n; q++) { KConflict *nv = sm_realloc(told.v, sizeof *nv * (size_t)(told.n + 1)); if (nv) { told.v = nv; nv[told.n++] = one.v[q]; } }
            kmerge_free(&one);
            pend = 1;
            all--;
        } else if (pend >= 0) pn[i][0] = 0;
    }
    if (k) k->unmerged = pend < 0 ? np : all;
    if (!r && pend_free(k)) r = -1;
    sha256(b, n, sum);
    free(b);
    if (!r && armed == VA_OPEN && arm->names) kmap_names(&nd, arm->names);
    if (!r && (fl = opens_read(k, &nd, comp, main >= 0 ? main : saved_main, &o)) < 0) r = -1;
    sm_wipe(comp, sizeof comp);
    if (!r && mine && !(fl & (OR_STALE | OR_LOST)) && ways_join(o, mine)) kept = 1;
    opens_free(mine);
    if (!r && model_of(k, &nd, &m)) r = -1;
    if (!r && armed == VA_OPEN) {                        /* it opens: it is the vault from now on */
        char rep[256];
        char more[120];
        snprintf(more, sizeof more, ",\"kind\":\"kdbx\",\"vault\":\"%s\",\"before\":\"%s\"", k->id, arm->leave ? "leave" : "old");
        r = rpc_to("use", arm->to, more, NULL, rep, sizeof rep, err, errn);
        if (r) vm_free(&m);
    }
    if (r) { kmerge_free(&told); kdbxw_free(&nd); if (k) base_free(&base); opens_free(o); kd_free(k); return -1; }
    int again = f->fit ? settle(o, &nd, &fl, type, f, armed == VA_COPY || ask || read_only(&nd)) : 0;
    k->d = nd;
    opens_free(k->o);
    k->o = o;
    base_put(k, &base);
    k->stale = (fl & OR_STALE) != 0;
    k->lost_ways = (fl & OR_LOST) != 0;
    int apart = k->unseen || k->apart;
    k->apart = 0;
    k->older |= older;
    conflicts_now(k, &told);
    k->why_ro = armed == VA_COPY ? "copy" : ask ? "ways" : read_only(&k->d);
    k->ro = k->why_ro != NULL;
    v->gen++;
    v->k = k;
    v->m = m;
    v->vk = NULL;
    v->fd = -1;
    v->unlocked = v->exists = v->placed = 1;
    v->last_use = mono();
    autolock_of(v, &v->m);
    slots_now(v);
    if (armed != VA_COPY && !ask) {
        /* Our last version was written over and has just been put back: until that is in the file, the newest copy kept is still
         * that one, not the one that wrote over it. If the power goes now, the next time finds the same and does the same */
        int late = kept > 0 && !apart && !k->older;
        memcpy(k->from, oldid, 33);                      /* and the rest that is kept under that id comes too, before anybody is told */
        if (!late) { good_as(k, apart, pn, np); if (!k->base.ext) last_write(k, sum, k->base.rev); }
        if (!late && !k->ro && forget_due(k)) forget_old(k, pn, np);
        if ((kept > 0 || again) && pend <= 0) { k->dirty = 1; kd_save(v); }
        if (pend > 0) {                                  /* if it can't be saved now it goes on waiting, and it is shown */
            k->dirty = k->waiting = 1;
            if (kd_save(v) == VF_OK && !k->waiting && in_the_file(v)) for (int i = 0; i < np; i++) if (pn[i][0]) unlinkat(vault_dirfd, pn[i], 0);
        }
        if (late && !k->waiting) { good_as(k, 0, pn, np); if (!k->ro && forget_due(k)) forget_old(k, pn, np); }
        if (!k->ro) copy_write(k);
        Known kn;
        if (kways_is_both(&k->o->w) && known_read(k->id, &kn)) known_write(k, NULL);      /* the first time it is opened here */
        lastway_write(k->id, type);
        slot_note(k->id, f, main);
        if (k->lost_ways && !k->waiting) renew(v);       /* if not now, the next time it opens */
        if (k->stale && (main >= 0 || f->fit)) k->proved = mono();   /* they have just typed the file's new password */
        if (!k->th_on) ready_start(k);
    }
    if (armed == VA_OPEN || armed == VA_COPY) va_disarm();
    return 0;
}

/* where the person's vault was, that needs a password and a key, there is a file of the other kind now, which never does. Nobody's program does that */
int vp_swapped(void) {
    char id[33];
    Known k;
    const char *w = va_armed() == VA_OPEN ? NULL : vp_where();
    if (!w || !strstr(w, "\"kind\":\"kdbx\"")) return 0;
    where_vault(id);
    return !known_read(id, &k);
}

int vp_opened(Vault *v, char *err, size_t errn) {
    char rep[256];
    if (va_armed() != VA_OPEN) return 0;
    char more[120], id[33];
    hexs(v->h.vault_id, 16, id);
    snprintf(more, sizeof more, ",\"kind\":\"lvault\",\"vault\":\"%s\",\"before\":\"%s\"", id, arm->leave ? "leave" : "old");
    int r = rpc_to("use", arm->to, more, NULL, rep, sizeof rep, err, errn);
    va_disarm();
    v->placed = 1;
    return r;
}

void kd_lock(Vault *v) { kd_free(v->k); v->k = NULL; ask_mark[0] = 0; }

/* ================= an .lvault the person moved ================= */

int vp_lvault_save(Vault *v, const uint8_t *plain, size_t plen, const VAttOut *outs, int no) {
    char err[64], rep[256], j[300], hex[65];
    int fd = -1, theirs = -1;
    if (rpc("{\"op\":\"buf\"}", &fd, rep, sizeof rep, err, sizeof err) || fd < 0) return VF_EIO;
    VHeader h = v->h;
    h.atts = NULL;
    h.natts = 0;
    int r = vf_write_fd(fd, &h, v->vk, plain, plen, outs, no);
    size_t n = 0;
    uint8_t *b = r == VF_OK ? read_all(fd, &n) : NULL, sum[32];
    close(fd);
    if (!b) return r == VF_OK ? VF_EIO : r;
    sha256(b, n, sum);
    free(b);
    hexs(sum, 32, hex);
    snprintf(j, sizeof j, "{\"op\":\"save\",\"size\":%zu,\"sha\":\"%s\"}", n, hex);
    if (rpc(j, &theirs, rep, sizeof rep, err, sizeof err)) return VF_ENOTSAVED;
    if (theirs >= 0) {
        /* an .lvault can't be merged with another program's version: what is there is what is open now, and the change is
         * made again by the person */
        VHeader th;
        uint8_t *p = NULL;
        size_t pn = 0;
        VModel m;
        b = read_all(theirs, &n);
        if (b && vf_parse(b, n, &th) == VF_OK) {
            if (vf_read_body(b, n, &th, v->vk, &p, &pn) == VF_OK && !vm_load(&m, (const char *)p, pn)) {
                vm_free(&v->m);
                v->m = m;
                vf_header_free(&v->h);
                v->h = th;
                v->took = 1;
                close(v->fd);
                v->fd = theirs;
                theirs = -1;
            } else vf_header_free(&th);
        }
        sm_free(p);
        free(b);
        if (theirs >= 0) close(theirs);
        vault_event("outside", V_MAIN);
        return VF_ECHANGED;
    }
    v->h.saved = h.saved;
    v->h.counter = h.counter;
    return VF_OK;
}

/* the file changed, or its disk came or went */
void kd_place_event(const char *op, const char *state) {
    Vault *v = &vaults[V_MAIN];
    Kd *k = v->k;
    char err[64];
    if (!v->unlocked || !k || (k->ro && (!strcmp(k->why_ro, "copy") || !strcmp(k->why_ro, "ways")))) { vault_event("place", V_MAIN); return; }
    if (!strcmp(op, "place-state") && (strcmp(state, "ok") || !(k->waiting || k->behind || k->leftover < 0))) { vault_event("place", V_MAIN); return; }
    if (refresh(v, err, sizeof err)) {
        if (k->dirty && !k->waiting) kd_save(v);              /* what it wrote over is only here: again, or in a copy that waits */
        vault_event("place", V_MAIN);
        return;
    }
    if (!k->ro && forget_due(k)) forget_old(k, NULL, 0); /* it couldn't be done, or known, before */
    if (k->older) good(k);                               /* first: the later one is set apart before anything is saved over this one */
    if (k->waiting || k->dirty) kd_save(v);
    else {
        if (!k->older) good(k);
        if (!k->ro) copy_write(k);
        renew(v);
        if (!k->th_on) ready_start(k);
    }
    vault_event("outside", V_MAIN);
}

/* ================= attachments ================= */

const uint8_t *kd_att(Vault *v, const VAtt *a, size_t *len) {
    int b = kmap_bin(a);
    if (b < 0 || b >= v->k->d.nbins) return NULL;
    *len = v->k->d.bins[b].len;
    return v->k->d.bins[b].data ? v->k->d.bins[b].data : (const uint8_t *)"";
}
int kd_att_add(Vault *v, VEntry *e, VAtt *a, const uint8_t *data, size_t len) {
    if (v->k->ro || kmap_fit_att(e, (int)(a - e->att)) < 0) return -1;      /* beside one with its name, not in its place */
    int b = kdbxw_bin(&v->k->d, data, len, 1);
    if (b < 0) return -1;
    kmap_set_bin(a, e->id, data, len, b);
    return 0;
}

/* ---- items that come from another vault, or go to one (vmove.c) ---- */
const KdbxDoc *kd_doc(const Vault *v) { return &v->k->d; }
int kd_fixed(const Vault *v) { return v->k && v->k->ro; }
int kd_waits(const Vault *v) { return v->k && (v->k->waiting || v->k->behind || v->k->older); }
int kd_in_place(Vault *v) { return in_the_file(v); }
void kd_id(const Vault *v, char id[33]) { memcpy(id, v->k->id, 33); }
/* Into the open vault, not saved yet. 0; -1: nothing changed */
int kd_bring(Vault *v, const KdbxDoc *from, const uint8_t (*id)[16], const uint8_t (*as)[16], int n) {
    Kd *k = v->k;
    VModel m;
    if (k->ro || kmap_bring(&k->d, from, id, as, n, 0, now_s())) return -1;
    if (model_of(k, &k->d, &m)) { kd_unbring(v, as, n); return -1; }
    vm_free(&v->m);
    v->m = m;
    v->m.dirty = 1;
    return 0;
}
void kd_unbring(Vault *v, const uint8_t (*as)[16], int n) {
    for (int i = 0; i < n; i++) { XNode *x = kdbxw_find(&v->k->d, "Entry", as[i]); if (x) kdbxw_drop(x); }
}

int kd_export(Vault *v, int fd) {
    uint8_t *b = NULL;
    size_t n = 0;
    char err[64];
    int r = doc_write(v->k, v->k->o, &b, &n, err, sizeof err) || vault_write_all(fd, b, n);
    if (!r && fsync(fd) && errno != EINVAL) r = -1;
    sm_free(b);
    ready_start(v->k);
    return r ? VF_EIO : VF_OK;
}

/* ================= a new one, and converting ================= */

/* 64 MiB, so that a phone can; as many passes as take about ms here, 3 at least */
static void kdf_for(KdbxKdf *k, int ms, int mib) {
#if defined VKDBX_TEST || defined VAULT_PROBE              /* never in what is installed: tests that open thousands of them */
    (void)ms;
    *k = (KdbxKdf){ KDBX_KDF_AES, (uint64_t)mib, 0, 1 };
    return;
#endif
    VKdf p = { (uint32_t)mib * 1024, 1, 4 };
    uint8_t salt[16] = { 0 }, o[32];
    double t = mono();
    vf_argon2id((const uint8_t *)"calibrate", 9, salt, &p, o);
    t = mono() - t;
    int n = t > 1 ? (int)(ms / t + 0.5) : 40;
    *k = (KdbxKdf){ KDBX_KDF_ARGON2ID, (uint64_t)(n < 3 ? 3 : n > 40 ? 40 : n), (uint64_t)mib * 1024, 4 };
}

static const uint8_t *get_ours(void *ctx, const VAtt *a, size_t *len, void **drop) { return *drop = vault_att_plain(ctx, a, len); }
static const uint8_t *get_doc(void *ctx, const VAtt *a, size_t *len, void **drop) {
    const KdbxDoc *d = ctx;
    int b = kmap_bin(a);
    (void)drop;
    if (b < 0 || b >= d->nbins) return NULL;
    *len = d->bins[b].len;
    return d->bins[b].data ? d->bins[b].data : (const uint8_t *)"";
}

/* reads the new file from the disk, opens it as anyone would, and compares it with what was meant */
static int read_back(unsigned to, const uint8_t *b, size_t n, const Kd *k, const VModel *want, const KWKeep *p, int np, const BothKey *both, char *err, size_t errn, char *where, size_t wn) {
    char rep[256];
    int fd = -1;
    size_t dn = 0;
    if (rpc_to("check", to, NULL, &fd, rep, sizeof rep, err, errn)) return -1;
    uint8_t *disk = read_all(fd, &dn);
    close(fd);
    KdbxDoc d;
    VModel m;
    int r = !disk || dn != n || memcmp(disk, b, n) || !opens_right(disk, dn, k->o, &k->d, p, np, both, NULL) || doc_open(&d, disk, dn, k->o->comp, err, errn);
    free(disk);
    if (r) { snprintf(err, errn, "read-back"); return -1; }
    r = kmap_load(&m, &d);
    if (!r) { r = !kmap_same(want, get_doc, (void *)&k->d, &m, get_doc, &d, where, wn); vm_free(&m); }
    kdbxw_free(&d);
    if (r) snprintf(err, errn, "different");
    return r ? -1 : 0;
}

/* a new recovery key as one of the ways to keep */
static int recovery_keep(char rec[48], KWKeep *g) {
    memset(g, 0, sizeof *g);
    g->type = KW_RECOVERY;
    return vf_recovery_new(rec) || vc_random(g->salt, 32) || vf_recovery_secret(rec, g->secret) ? -1 : 0;
}

/* How the vault opens from now on: main and f, the file's own key (f NULL: it stays); a new ring key; the ways that were
 * proved; a new recovery key. Nothing of before leads to it. g gets what was kept, *ng how many. */
static int rotated(Opens *o, int main, const VFactors *f, char rec[48], KWKeep *g, int *ng, char *err, size_t errn) {
    char id[17];
    *ng = 0;
    snprintf(err, errn, "memory");
    for (int i = 0; arm && i < arm->ng; i++) g[(*ng)++] = arm->g[i];
    if (recovery_keep(rec, &g[*ng])) return -1;
    if (main == KM_RECOVERY) {                           /* the recovery key is the file's own */
        VFactors rf = { .recovery = rec };
        if (composite(KM_RECOVERY, &rf, o->comp, err, errn)) return -1;
    } else {
        (*ng)++;
        if (f && composite(main, f, o->comp, err, errn)) return -1;
    }
    snprintf(err, errn, "too-many");
    if (*ng > WAYS_ROOM) return -1;
    snprintf(err, errn, "memory");
    o->main = main;
    if (kways_rotate(&o->w, o->ring, o->comp, g, *ng)) return -1;
    o->has_ring = o->rec_new = 1;
    for (int i = 0; arm && i < arm->ng; i++) {
        char l[64];
        uint64_t c;
        way_id(&o->w.w[i], id);
        label_get(o, id, l, sizeof l, &c);
        if (!l[0] && arm->gl[i][0] && label_set(o, id, arm->gl[i])) return -1;
    }
    /* the names of the ones that are gone go; and the day of the new recovery key, which its window says */
    if (main == KM_RECOVERY) return label_set(o, "main", "");
    way_id(&o->w.w[o->w.n - 1], id);
    return label_set(o, id, "");
}

/* The same for a vault that needs its password and a key: pw and both, the password's cost and salt and its key; the keys that were touched or
 * made now (arm), the ones of the vault that answered when the person showed who they are (both), and, when it already needed both (keep), the rest it
 * has, which aren't here: they go on opening it, by their halves (docs/UNLOCK-METHODS.md, U3). Of those, only the ones this computer knows (known), and only if
 * the block says that who put them there had the ring key (kways_keep). What the person leaves out goes first, touched or not: drop, the one taken off; outs, a
 * lost or a stolen one; and one they said wasn't theirs. One that can't be kept and of which nothing was said: "keys-away", *left of them in away, and nothing is made */
static int goes(const KWay *y, const char *drop) { char id[17]; way_id(y, id); return !strcmp(id, drop) || out_is(id) || not_theirs(y); }
/* by itself, without being touched: it is known here, and it is as who had the ring key put it */
static int stays(const Known *kn, const Opens *o, int i, KWKeep *g) { return known_has(kn, &o->w.w[i]) && !kways_keep(&o->w, i, o->ring, g); }
uint32_t kd_stays(Vault *v) {
    Known kn;
    KWKeep g;
    uint32_t r = 0;
    if (!v->unlocked || !v->k || !kways_is_both(&v->k->o->w) || !v->k->o->has_ring || v->k->stale || known_read(v->k->id, &kn) || kn.bad) return 0;
    for (int i = 0; i < v->k->o->w.n && i + 1 < 32; i++) if (!not_theirs(&v->k->o->w.w[i]) && stays(&kn, v->k->o, i, &g)) r |= 1u << (i + 1);      /* after the file's own (slots_of) */
    sm_wipe(&g, sizeof g);
    return r;
}
static int doesnt_prove(const KWay *w);
/* they open it, and don't show who is there: added in this session (proves) */
uint32_t kd_new_ways(const Vault *v) {
    uint32_t r = 0;
    if (!v->unlocked || !v->k) return 0;
    for (int i = 0; i < v->k->o->w.n && i + 1 < 32; i++) if (doesnt_prove(&v->k->o->w.w[i])) r |= 1u << (i + 1);
    return r;
}
static int from_answer(KWKeep *g, const KWay *w, const uint8_t hs[32]) {
    g->type = KW_BOTH;
    g->flags = w->flags;
    memcpy(g->salt, w->salt, 32);
    memcpy(g->cred, w->cred, w->ncred);
    g->ncred = w->ncred;
    return kways_halves(hs, g);
}
static int rotated_both(const char *o_id, Opens *o, const KWPw *pw, const BothKey *both, int keep, const char *drop, char rec[48], KWKeep *g, int *ng, int *left, char away[KWAYS_MAX][17], char *err, size_t errn) {
    char id[17];
    KWKeep r;
    Known kn;
    int seen = keep && !known_read(o_id, &kn) && !kn.bad;
    *ng = *left = 0;
    for (int i = 0; arm && i < arm->ng; i++) {
        hexs(arm->g[i].salt, 8, id);
        if (arm->g[i].type == KW_BOTH && !out_is(id)) g[(*ng)++] = arm->g[i];
    }
    for (int i = 0; keep && i < o->w.n; i++) {
        int have = 0;
        way_id(&o->w.w[i], id);
        if (goes(&o->w.w[i], drop)) continue;
        for (int q = 0; q < *ng; q++) have |= !memcmp(g[q].pk, o->w.w[i].pk, 32);
        if (have) continue;
        snprintf(err, errn, "too-many");
        if (*ng >= KWAYS_MAX) return -1;
        int at = -1;
        for (int q = 0; q < both->n && at < 0; q++) if (kways_answers(&o->w, both->hs[q]) == i) at = q;
        memset(&g[*ng], 0, sizeof g[*ng]);
        if (at >= 0 ? from_answer(&g[*ng], &o->w.w[i], both->hs[at]) : !seen || !stays(&kn, o, i, &g[*ng])) memcpy(away[(*left)++], id, 17); else (*ng)++;
    }
    snprintf(err, errn, "keys-away");
    if (*left) return -1;
    snprintf(err, errn, *ng ? "too-many" : "missing-factor");
    if (!*ng || *ng > WAYS_ROOM) return -1;
    snprintf(err, errn, "memory");
    int bad = recovery_keep(rec, &r);
    sm_wipe(&r, sizeof r);
    VFactors rf = { .recovery = rec };                   /* the file's own key, always: who doesn't know this block opens it with that one */
    if (bad || composite(KM_RECOVERY, &rf, o->comp, err, errn)) return -1;
    snprintf(err, errn, "memory");
    o->main = KM_RECOVERY;
    KWay gone[KWAYS_MAX];
    int ngone = 0;
    for (int i = 0; keep && i < o->w.n; i++) if (goes(&o->w.w[i], drop)) gone[ngone++] = o->w.w[i];
    if (kways_rotate_both(&o->w, o->ring, o->comp, g, *ng, pw, both->pwkey)) return -1;
    for (int i = 0; i < o->w.n; i++) for (int q = 0; q < ngone; q++) if ((o->w.w[i].ncred == gone[q].ncred && !memcmp(o->w.w[i].cred, gone[q].cred, gone[q].ncred)) || !memcmp(o->w.w[i].pk, gone[q].pk, 32)) return -1;      /* whatever was asked for, none of them is in it */
    o->has_ring = o->rec_new = 1;
    for (int i = 0; arm && i < arm->ng; i++) {
        char l[64];
        uint64_t c;
        hexs(arm->g[i].salt, 8, id);
        label_get(o, id, l, sizeof l, &c);
        if (!l[0] && arm->gl[i][0] && label_set(o, id, arm->gl[i])) return -1;
    }
    return label_set(o, "main", "");
}
/* the password's key, with a new salt and what this computer can take: never the cost a file says */
static int both_new(BothKey *b, KWPw *pw, const char *password, char *err, size_t errn) {
    VKdf c;
    snprintf(err, errn, "missing-factor");
    if (!password || !password[0]) return -1;
#if defined VKDBX_TEST                                     /* never in what is installed */
    c = (VKdf){ 64, 1, 1 };
#else
    vf_calibrate(700, &c, NULL);
#endif
    snprintf(err, errn, "memory");
    return kways_pw_new(pw, c.m_kib, c.t_cost, c.lanes) || kways_pw_key(pw, password, b->pwkey);
}

/* a key made now, as one to keep. 0, or -1 */
static int key_keep(KWKeep *g, const VSlot *s, const uint8_t hs[32], int both) {
    memset(g, 0, sizeof *g);
    g->type = both ? KW_BOTH : KW_FIDO2;
    g->flags = s->fido_pin;
    memcpy(g->salt, s->hmac_salt, 32);
    memcpy(g->cred, s->cred, s->cred_len);
    g->ncred = s->cred_len;
    if (both) return kways_halves(hs, g);
    memcpy(g->secret, hs, 32);
    return 0;
}

void kd_create(Chan *c, uint32_t id, Vault *v, int type, const VFactors *f, const char *label, const VSlot *fido) {
    int what = va_armed(), conv = what == VA_CONVERT, made = 0, fits = 0, items = 0, atts = 0, ng = 0, used = 0;
    char err[64] = "memory", where[300] = "", rec[48] = "", rep[256];
    uint8_t *b = NULL;
    size_t n = 0;
    VModel m, view;
    Base base;
    KWKeep *g = sm_alloc(sizeof *g * (KWAYS_MAX + 2));
    BothKey *both = NULL;
    memset(&m, 0, sizeof m);
    memset(&base, 0, sizeof base);
    if (!g) { reply_err(c, id, "memory"); return; }
    if (what != VA_CREATE && !conv) { sm_free(g); reply_err(c, id, "cancelled"); return; }
    if (!conv && v->unlocked) { sm_free(g); reply_err(c, id, "exists"); return; }
    if (conv && (!v->unlocked || v->k)) { sm_free(g); reply_err(c, id, "locked"); return; }
    if (conv) {                                          /* it has to be the vault's own password, when it has one */
        uint8_t vk[32];
        int has = 0;
        for (int i = 0; i < v->h.nslots; i++) has |= v->h.slots[i].type == VS_PASSWORD || v->h.slots[i].type == VS_PASSKEY;
        int mine = type == VS_FIDO2 || !has || vf_open_slot(&v->h, type, f, vk, NULL) == VF_OK;
        sm_wipe(vk, sizeof vk);
        if (!mine) { sm_free(g); reply_err(c, id, "bad-key"); return; }
    }
    Kd *k = kd_new();
    if (!k || kdbxw_new(&k->d, arm->title && arm->title[0] ? arm->title : "Passwords", now_s())) goto fail;
    uint8_t idb[16];
    if (vc_random(idb, 16)) goto fail;
    hexs(idb, 16, k->id);
    k->id_in = 1;
    own_path(k->id, "pending.kdbx", k->pend, sizeof k->pend);
    kdf_for(&k->d.kdf, 500, 64);
    if (arm->names) kmap_names(&k->d, arm->names);
    if (fido && arm->ng < KWAYS_MAX - 1) {               /* the key just made */
        if (key_keep(&arm->g[arm->ng], fido, f->fido, type == VS_BOTH)) goto fail;
        snprintf(arm->gl[arm->ng++], 64, "%s", label ? label : "");
    }
    if (type == VS_BOTH) {
        KWPw pw;
        int left;
        char away[KWAYS_MAX][17];
        if (!(both = sm_alloc(sizeof *both)) || both_new(both, &pw, f->password, err, sizeof err)) goto fail;
        memcpy(both->hs[both->n++], f->fido, 32);
        if (rotated_both(k->id, k->o, &pw, both, 0, "", rec, g, &ng, &left, away, err, sizeof err)) goto fail;
    } else if (rotated(k->o, type == VS_PASSKEY ? KM_BOTH : type == VS_KEYFILE ? KM_KEYFILE : type == VS_FIDO2 ? KM_RECOVERY : KM_PASSWORD, f, rec, g, &ng, err, sizeof err)) goto fail;
    if (!fido && label && label[0] && label_set(k->o, "main", label)) goto fail;
    /* the items: today's, or none */
    if (conv) {
        size_t pn = 0;
        char *s = vm_dump(&v->m, &pn);
        int bad = !s || vm_load(&m, s, pn);
        sm_free(s);
        if (bad) goto fail;
        fits = kmap_fit(&m);
        if (fits < 0) goto fail;
        for (int i = 0; i < m.n; i++) {
            if (m.e[i]->mailkey) continue;
            items++;
            for (int a = 0; a < m.e[i]->natt; a++, atts++) {
                size_t len = 0;
                uint8_t *p = vault_att_plain(v, &m.e[i]->att[a], &len);
                int bin = p ? kdbxw_bin(&k->d, p, len, 1) : -1;
                if (bin >= 0) kmap_set_bin(&m.e[i]->att[a], m.e[i]->id, p, len, bin);
                sm_free(p);
                if (bin < 0) { snprintf(err, sizeof err, "%s", p ? "memory" : "corrupt"); snprintf(where, sizeof where, "%s", m.e[i]->title); goto fail; }
            }
        }
    } else {
        vm_init(&m);
        m.meta = kmap_look_put("{\"autolock\":300,\"clip\":30}", &arm->look);
        m.cats = sm_strdup("[]");
        m.tags = sm_strdup("[]");
        if (!m.meta || !m.cats || !m.tags) goto fail;
    }
    if (mail_save(k, &m)) { snprintf(err, sizeof err, "io"); goto fail; }
    if (kmap_store(&k->d, &m, now_s()) || doc_write(k, k->o, &b, &n, err, sizeof err)) goto fail;
    if (hand("new", arm->to, 0, b, n, NULL, err, sizeof err)) { made = rpc_lost; goto fail; }
    made = 1;
    if (read_back(arm->to, b, n, k, &m, g, ng, both, err, sizeof err, where, sizeof where)) goto fail;
    snprintf(err, sizeof err, "memory");
    if (model_of(k, &k->d, &view)) goto fail;            /* made before the change, so that nothing after it can fail */
    if (conv && !fits && !kmap_same(&v->m, get_ours, v, &view, get_doc, &k->d, where, sizeof where)) {      /* against the open vault itself, not our copy of it */
        vm_free(&view);
        snprintf(err, sizeof err, "different");
        goto fail;
    }
    VjB o;
    if (base_of_doc(&base, &k->d) || answer_room(&o)) { vm_free(&view); goto fail; }
    char more[120];
    snprintf(more, sizeof more, ",\"kind\":\"kdbx\",\"vault\":\"%s\",\"before\":\"%s\"%s", k->id, conv ? "old" : "leave", conv ? ",\"made\":true" : "");
    int u = rpc_to("use", arm->to, more, NULL, rep, sizeof rep, err, sizeof err);
    if (u && rpc_lost) {                                 /* no answer: where the vault is says whether it was done */
        const char *w = vp_where();
        used = w && strstr(w, "\"kind\":\"kdbx\"") != NULL;
        u = !used;
    }
    if (u) { vb_free(&o); vm_free(&view); goto fail; }
    sm_free(b);
    sm_free(g);
    vm_free(&m);
    vault_release(v);
    base_put(k, &base);
    copy_write(k);
    known_write(k, NULL);
    v->gen++;
    k->proved = mono();                                  /* they have just typed it */
    k->both = both;
    v->k = k;
    v->m = view;
    v->vk = NULL;
    v->fd = -1;
    v->unlocked = v->exists = v->placed = 1;
    v->last_use = mono();
    autolock_of(v, &v->m);
    slots_now(v);
    ready_start(k);
    good(k);
    va_disarm();
    vb_open(&o, '{');
    vb_kb(&o, "ok", 1);
    vb_ks(&o, "recovery", rec);
    if (conv) { vb_ki(&o, "items", items); vb_ki(&o, "atts", atts); vb_ki(&o, "fixed", fits); }
    vb_close(&o, '}');
    sm_wipe(rec, sizeof rec);
    reply(c, id, &o);
    vault_event(conv ? "changed" : "unlocked", V_MAIN);
    return;
fail:
    if (made) { char e2[64]; rpc_to("undo", arm->to, NULL, NULL, rep, sizeof rep, e2, sizeof e2); }
    for (int i = 0; k && i < k->nmf; i++) { char name[64]; mail_name(&k->mf[i], name, sizeof name); unlinkat(vault_dirfd, name, 0); strcat(name, ".bak"); unlinkat(vault_dirfd, name, 0); }
    if (fido && arm->ng) arm->ng--;
    sm_free(b);
    sm_free(g);
    sm_free(both);
    vm_free(&m);
    base_free(&base);
    kd_free(k);
    sm_wipe(rec, sizeof rec);
    VjB e;
    vb_init(&e);
    vb_open(&e, '{');
    vb_ks(&e, "error", code(err));
    if (where[0]) vb_ks(&e, "where", where);
    vb_close(&e, '}');
    reply(c, id, &e);
}

/* Every change of how it opens asks who is there: the vault may have been left open. The person opened it again a moment ago
 * (VA_PROVE), touched one of its keys to keep it, or old is its password. A way added here isn't proof: whoever finds it open
 * could add one of theirs, and then prove with it; also after locking it and opening it with that key, so they are remembered
 * by this process, that is, until the session ends. When that can't be known (this isn't the first lord-vault of the session,
 * and what the one before remembered is lost; or there is no room for one more) no way proves it: the file's own key does. */
static uint8_t since[64][8];
static int nsince, since_lost;
void kd_not_first(void) { since_lost = 1; }
#ifdef VKDBX_TEST
void vkdbx_test_since(int n) { nsince = n; since_lost = 0; }              /* another session; or a full one */
#endif
static int was_added(const uint8_t salt[32]) { for (int i = 0; i < nsince; i++) if (!memcmp(since[i], salt, 8)) return 1; return 0; }
static int is_since(const uint8_t salt[32]) { return was_added(salt) || since_lost; }
static void since_add(const uint8_t salt[32]) { if (nsince < 64) memcpy(since[nsince++], salt, 8); else since_lost = 1; }
/* a password goes with every key of a vault that needs both: with those, only a key that is known to be new is left out */
static int doesnt_prove(const KWay *w) { return w->type == KW_BOTH ? was_added(w->salt) : is_since(w->salt); }
/* these factors open comp with what the file's key is made from, or with a way that was there before */
static int proves(const KWays *all, int type, const VFactors *f, const uint8_t comp[32], BothKey **both) {
    KWays w = *all;
    Tries t;
    int ok = 0;
    w.n = 0;
    for (int i = 0; i < all->n; i++) if (!doesnt_prove(&all->w[i])) w.w[w.n++] = all->w[i];
    tries_of(&t, &w, type, f);
    for (int i = 0; i < t.n; i++) ok |= vc_equal(t.c[i], comp, 32);
    if (ok && both) { sm_free(*both); *both = t.both; t.both = NULL; }
    tries_end(&t);
    return ok;
}
int kd_for_both(const Vault *v) { return v->k && (kways_is_both(&v->k->o->w) || (arm && arm->what == VA_CHANGE && arm->both >= 0)); }
int kd_proved(Vault *v) { return v->k && v->k->proved && mono() - v->k->proved < PROOF_MS; }
void kd_forget(Vault *v) {
    if (va_armed() == VA_CHANGE) va_disarm();
    if (v->k) { v->k->proved = 0; kd_tick(v); }
}
void kd_tick(Vault *v) { if (v->k && v->k->both && !kd_proved(v)) kd_drop_both(v->k); }
/* A way to keep, proved: the key was touched, or its file given. In a conversion, by opening today's vault with it; in a
 * change of keys, by opening the ring key. */
void kd_gather(Chan *c, uint32_t id, Vault *v, int type, const VFactors *f) {
    KWKeep g;
    uint8_t sid[8], x[32];
    char label[64] = "", ids[17];
    int hit = 0, what = va_armed();
    memset(&g, 0, sizeof g);
    if (what != VA_CONVERT && what != VA_CHANGE) { reply_err(c, id, "cancelled"); return; }
    if (!v->unlocked || (what == VA_CONVERT) == (v->k != NULL)) { reply_err(c, id, "locked"); return; }
    const uint8_t *secret = type == VS_FIDO2 ? f->fido : f->keyfile;
    int wb = v->k && kways_is_both(&v->k->o->w), to = !v->k || !secret ? 0 : arm->both < 0 ? wb && !v->k->stale : arm->both;
    if (to && type != VS_FIDO2) { reply_err(c, id, "bad-method"); return; }      /* a key file isn't one of the two */
    g.type = type == VS_FIDO2 ? KW_FIDO2 : KW_KEYFILE;
    if (v->k) {
        const KWays *w = &v->k->o->w;
        for (int i = 0; i < w->n && !hit && secret; i++) {
            if (wb ? type != VS_FIDO2 || kways_answers(w, secret) != i : w->w[i].type != g.type || kways_open(w, i, secret, x)) continue;
            hit = 1;
            g.flags = w->w[i].flags;
            memcpy(g.salt, w->w[i].salt, 32);
            memcpy(g.cred, w->w[i].cred, w->w[i].ncred);
            g.ncred = w->w[i].ncred;
            memcpy(sid, w->w[i].salt, 8);
            if (strcmp((hexs(sid, 8, ids), ids), arm->slot) && !wb && !is_since(g.salt)) v->k->proved = mono();     /* one of its keys, touched: it is them. Where both are needed the key is only half of it */
        }
    } else {
        int s = -1;
        hit = vf_open_slot(&v->h, type, f, x, &s) == VF_OK && s >= 0;
        if (hit) {
            const VSlot *y = &v->h.slots[s];
            g.flags = type == VS_FIDO2 && y->fido_pin;
            if (type == VS_FIDO2) memcpy(g.salt, y->hmac_salt, 32); else hit = !vc_random(g.salt, 32);
            memcpy(g.cred, y->cred, y->cred_len);
            g.ncred = y->cred_len;
            memcpy(sid, y->id, 8);
            snprintf(label, sizeof label, "%s", y->label);
        }
    }
    sm_wipe(x, sizeof x);
    if (!hit) { reply_err(c, id, "bad-key"); return; }
    hexs(sid, 8, ids);
    if (va_out(sid)) { sm_wipe(&g, sizeof g); reply_err(c, id, va_out(sid) == 2 ? "that-key" : "key-out"); return; }      /* the one being taken off, or left out */
    if (!to) memcpy(g.secret, secret, 32);
    else { g.type = KW_BOTH; if (kways_halves(secret, &g)) { reply_err(c, id, "memory"); return; } }
    int at = arm->ng;
    for (int i = 0; i < arm->ng; i++) if (!memcmp(arm->gid[i], sid, 8)) at = i;
    if (at >= KWAYS_MAX - 1) { sm_wipe(&g, sizeof g); reply_err(c, id, "too-many"); return; }
    if (to && at == arm->ng) memcpy(arm->hs[arm->nhs++], secret, 32);
    arm->g[at] = g;
    memcpy(arm->gid[at], sid, 8);
    snprintf(arm->gl[at], sizeof arm->gl[at], "%s", label);
    if (at == arm->ng) arm->ng++;
    arm->at = mono();
    sm_wipe(&g, sizeof g);
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    vb_ks(&b, "slot", ids);
    vb_close(&b, '}');
    reply(c, id, &b);
}

/* 1: there is a place for one key more, in a vault that needs both or is to: the ones that were touched or made for the change, and the ones that stay without it */
int kd_room(const Vault *v) {
    const Opens *o = v->k->o;
    char id[17];
    int n = 0;
    if (!va_both()) return o->w.n < WAYS_ROOM;
    for (int i = 0; i < arm->ng; i++) n += !out_is((hexs(arm->g[i].salt, 8, id), id));
    for (int i = 0; kways_is_both(&o->w) && !v->k->stale && i < o->w.n; i++) {
        int in = goes(&o->w.w[i], arm->slot);
        for (int q = 0; q < arm->ng && !in; q++) in = !memcmp(arm->g[q].salt, o->w.w[i].salt, 32);
        n += !in;
    }
    return n < WAYS_ROOM && arm->ng < KWAYS_MAX;
}
/* a key the vault doesn't have, made for a vault that is to need both: it goes in with the change, not before */
void kd_gather_new(Chan *c, uint32_t id, Vault *v, const VFactors *f, const char *label, const VSlot *fido) {
    char ids[17];
    if (!va_both() || !v->unlocked || !v->k) { reply_err(c, id, "cancelled"); return; }
    if (!kd_proved(v)) { reply_err(c, id, "prove"); return; }
    if (!kd_room(v)) { reply_err(c, id, "too-many"); return; }
    if (key_keep(&arm->g[arm->ng], fido, f->fido, 1)) { reply_err(c, id, "memory"); return; }
    memcpy(arm->gid[arm->ng], fido->hmac_salt, 8);
    snprintf(arm->gl[arm->ng++], sizeof arm->gl[0], "%s", label ? label : "");
    memcpy(arm->hs[arm->nhs++], f->fido, 32);
    arm->made++;
    arm->at = mono();
    hexs(fido->hmac_salt, 8, ids);
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    vb_ks(&b, "slot", ids);
    vb_close(&b, '}');
    reply(c, id, &b);
}

static int proved(Kd *k, const char *old, char *err, size_t errn) {
    uint8_t c[32];
    VFactors f = { .password = old };
    if (k->proved && mono() - k->proved < PROOF_MS) return 1;
    snprintf(err, errn, old && k->o->main == KM_PASSWORD ? "bad-key" : "prove");
    int ok = old && k->o->main == KM_PASSWORD && !composite(KM_PASSWORD, &f, c, err, errn) && vc_equal(c, k->o->comp, 32);
    sm_wipe(c, sizeof c);
    return ok;
}

/* room for an answer that tells a new recovery key, had before the change it tells of is made: with no memory left after it,
 * the key would never be seen. -1: no memory */
static int answer_room(VjB *b) {
    vb_init(b);
    b->p = sm_alloc(1024);
    b->cap = b->p ? 1024 : 0;
    return b->p ? 0 : -1;
}

/* 1: the password is the one the vault has today without any key. With both needed it has to be another: a copy from before, that opens with it
 * alone, would be a way to try passwords, and to know one of the two without the key */
static int same_as_today(const Kd *k, const char *password) {
    uint8_t c[32];
    char e[64];
    VFactors f = { .password = password };
    int same = k->o->main == KM_PASSWORD && password && !composite(KM_PASSWORD, &f, c, e, sizeof e) && vc_equal(c, k->o->comp, 32);
    sm_wipe(c, sizeof c);
    return same;
}

/* The same four for a vault that needs its password and a key, or that is to need them from now on (va_both):
 *   password-change  the password from now on, and that both are needed. It takes the keys touched or made for it, and the ones it had;
 *   slot-add         one more key, with the same password;
 *   slot-del, recovery-new: with the same password, a new recovery key and ring key.
 * All but the first need the password's key, so who is there has shown it with the password and a key, not with the recovery key. Every one but
 * slot-add changes the file's own key and removes the copies of before kept here: some open with the password alone. */
static void keys_away(Chan *c, uint32_t id, char away[KWAYS_MAX][17], int n) {
    VjB e;
    vb_init(&e);
    vb_open(&e, '{');
    vb_ks(&e, "error", "keys-away");
    vb_key(&e, "keys");                                  /* which ones it is about */
    vb_open(&e, '[');
    for (int i = 0; i < n; i++) { vb_sep(&e); vb_str(&e, away[i]); }
    vb_close(&e, ']');
    vb_close(&e, '}');
    reply(c, id, &e);
}
static void kd_slot_both(Chan *c, uint32_t id, Vault *v, const char *op, const VFactors *f, const char *old, const char *label, const VSlot *fido, const char *slot_id) {
    Kd *k = v->k;
    char rec[48] = "", err[64] = "memory", w[17], away[KWAYS_MAX][17];
    int was = kways_is_both(&k->o->w), add = !strcmp(op, "slot-add"), del = !strcmp(op, "slot-del"), pw = !strcmp(op, "password-change");
    int ng = 0, left = 0, had = 0, stay = 0, heard = 0, blind = 0, r = -1;
    const char *drop = del ? slot_id : arm && pw ? arm->slot : "";
    KWPw cost = k->o->w.pw;
    KWKeep *g = sm_alloc(sizeof *g * (KWAYS_MAX + 2));
    BothKey *b = sm_alloc(sizeof *b);
    Opens *o = opens_dup(k->o);
    VjB a;
    if (!g || !b || !o) goto no;
    snprintf(err, sizeof err, "old-format");
    if (k->d.major == 3) goto no;
    if (!proved(k, pw ? old : NULL, err, sizeof err)) goto no;
    snprintf(err, sizeof err, "ways-renew");             /* another program put a password of its own: what it has leads nowhere, and is made again */
    if (k->stale && !(pw && va_both())) goto no;
    snprintf(err, sizeof err, "prepare");
    if (!pw && !was) goto no;
    snprintf(err, sizeof err, "bad-method");             /* a key file, or a password, on its own */
    if (add && !fido) goto no;
    if (arm && arm->what == VA_CHANGE && strcmp(arm->slot, drop)) goto no;
    if (!pw) {
        snprintf(err, sizeof err, "need-both");
        if (!k->both || !k->both->n) goto no;
        *b = *k->both;
        snprintf(err, sizeof err, "weak-cost");          /* a cost this computer wouldn't give it: with another password it gets one */
        if (kways_pw_weak(&cost)) goto no;
    } else {
        snprintf(err, sizeof err, "same-password");
        if (same_as_today(k, f->password)) goto no;
        if (both_new(b, &cost, f->password, err, sizeof err)) goto no;
        if (arm) for (int i = 0; i < arm->nhs; i++) memcpy(b->hs[b->n++], arm->hs[i], 32);
        for (int i = 0; was && k->both && i < k->both->n && b->n < KWAYS_MAX; i++) memcpy(b->hs[b->n++], k->both->hs[i], 32);
    }
    for (int i = 0; i < k->o->w.n; i++) {
        way_id(&k->o->w.w[i], w);
        if (!strcmp(w, drop)) stay = 1; else had += k->o->w.w[i].type != KW_RECOVERY;
    }
    snprintf(err, sizeof err, "%s", !strcmp(drop, "0000006d61696e00") ? "last-slot" : "no-slot");
    if (del && !stay) goto no;
    snprintf(err, sizeof err, "last-slot");
    if (del && !had) goto no;
    snprintf(err, sizeof err, "that-key");               /* shown with the one being taken off: with another, so that it is known that one of the rest opens it */
    if ((stay || nouts) && !add) {
        int other = 0, shown = was && k->both && k->both->n;
        for (int i = 0; arm && pw && i < arm->ng; i++) { hexs(arm->g[i].salt, 8, w); other |= arm->g[i].type == KW_BOTH && !out_is(w); }
        for (int i = 0; was && k->both && i < k->both->n; i++) { int q = kways_answers(&k->o->w, k->both->hs[i]); if (q >= 0) other |= !goes(&k->o->w.w[q], drop); }
        if (!stay) snprintf(err, sizeof err, "key-out");
        if (!other && (stay || shown)) goto no;
    }
    if (add) {
        snprintf(err, sizeof err, "too-many");
        if (o->w.n >= WAYS_ROOM) goto no;
        snprintf(err, sizeof err, "memory");
        if (key_keep(g, fido, f->fido, 1) || kways_add_both(&o->w, o->ring, g, b->pwkey) < 0) goto no;
        way_id(&o->w.w[o->w.n - 1], w);
        if (label_set(o, w, label ? label : "")) goto no;
        if (b->n < KWAYS_MAX) memcpy(b->hs[b->n++], f->fido, 32);
        ng = 1;
    } else if (rotated_both(k->id, o, &cost, b, was && !k->stale, drop, rec, g, &ng, &left, away, err, sizeof err)) goto no;
    /* one of the keys that open it from now on is tried with its password, here: one that was touched, or made. With none at hand there is a way out only for a
     * forgotten password: who showed the recovery key gets a new one, and it is that one that is tried (opens_right) */
    for (int i = 0; i < b->n; i++) heard += kways_answers(&o->w, b->hs[i]) >= 0;
    blind = !heard && pw && k->by_rec;
    snprintf(err, sizeof err, "need-key");
    if (!heard && !blind) goto no;
    snprintf(err, sizeof err, "memory");
    if (answer_room(&a)) goto no;
    if (add) since_add(g->salt);                         /* before, as in kd_slot */
    int mine = 0;                                        /* of the ones it had, how many go on */
    for (int i = 0; i < ng; i++) for (int q = 0; q < k->o->w.n; q++) mine += k->o->w.w[q].type != KW_KEYFILE && !memcmp(k->o->w.w[q].salt, g[i].salt, 32);
    r = change_keys(v, o, !add, g, ng, b, blind ? rec : NULL, err, sizeof err);
    o = NULL;
    if (r) { vb_free(&a); goto no; }
    sm_free(k->both);                                    /* for the next thing they do, while it is still them */
    k->both = b;
    if (!add) va_disarm();
    vb_open(&a, '{');
    vb_kb(&a, "ok", 1);
    if (rec[0]) vb_ks(&a, "recovery", rec);
    if (!add && had > mine) vb_ki(&a, "dropped", had - mine);
    if (!add && k->leftover) vb_ki(&a, "leftover", k->leftover);
    vb_close(&a, '}');
    reply(c, id, &a);
    sm_wipe(rec, sizeof rec);
    sm_free(g);
    return;
no:                                                      /* everything is as it was, and no recovery key is told */
    sm_wipe(rec, sizeof rec);
    if (g && !strcmp(err, "keys-away")) keys_away(c, id, away, left);
    else reply_err(c, id, code(err));
    sm_free(g);
    sm_free(b);
    opens_free(o);
}

/* slot-add, slot-del, password-change and recovery-new: what is wanted is built apart, and change_keys does the rest. */
void kd_slot(Chan *c, uint32_t id, Vault *v, const char *op, int type, const VFactors *f, const char *old, const char *label, const VSlot *fido, const char *slot_id) {
    Kd *k = v->k;
    char rec[48] = "", err[64] = "memory", w[17];
    int add = !strcmp(op, "slot-add") && (type == VS_FIDO2 || type == VS_KEYFILE), del = !strcmp(op, "slot-del"), pw = !add && !del && strcmp(op, "recovery-new");
    int ng = 0, others = 0, kept = 0, at = -1, lost = k->lost_ways;
    /* the password is one part of the file's key, and the YubiKey's answer another, which LordOS never makes nor takes off: it is changed in the program that made it */
    if (k->o->answer && (pw || (arm && arm->what == VA_CHANGE && arm->both == 1))) { reply_err(c, id, "missing-factor"); return; }
    int was = kways_is_both(&k->o->w), to = arm && arm->what == VA_CHANGE && arm->both >= 0 ? arm->both : was && !k->stale;
    if (nouts && (!to || !was || add)) { reply_err(c, id, "bad-request"); return; }      /* only what rotates a vault that needed both leaves one out */
    if (to) { kd_slot_both(c, id, v, op, f, old, label, fido, slot_id); return; }
    if (was && !k->stale && (strcmp(op, "password-change") || type != VS_PASSWORD)) { reply_err(c, id, "prepare"); return; }      /* it stops asking for both only with the password it has from then on */
    KWKeep *g = sm_alloc(sizeof *g * (KWAYS_MAX + 2));
    Opens *o = opens_dup(k->o);
    if (!g || !o) goto no;
    snprintf(err, sizeof err, "old-format");             /* every one of these leaves a recovery key or a way in the file */
    if (k->d.major == 3) goto no;
    snprintf(err, sizeof err, "memory");
    if (!proved(k, !strcmp(op, "password-change") ? old : NULL, err, sizeof err)) goto no;
    snprintf(err, sizeof err, "ways-renew");
    if (add && k->stale) goto no;                        /* it would go under the ring key of before (renew) */
    snprintf(err, sizeof err, "memory");
    if (add) {
        if (!o->has_ring && kways_new(&o->w, o->ring, o->comp)) goto no;
        o->has_ring = 1;
        g->type = type == VS_FIDO2 ? KW_FIDO2 : KW_KEYFILE;
        g->flags = type == VS_FIDO2 && fido->fido_pin;
        if (type == VS_FIDO2) { memcpy(g->salt, fido->hmac_salt, 32); memcpy(g->cred, fido->cred, fido->cred_len); g->ncred = fido->cred_len; memcpy(g->secret, f->fido, 32); }
        else { if (vc_random(g->salt, 32)) goto no; memcpy(g->secret, f->keyfile, 32); }
        ng = 1;
        snprintf(err, sizeof err, "too-many");
        if ((at = kways_add(&o->w, o->ring, g->type, g->flags, g->salt, g->cred, g->ncred, g->secret)) < 0) goto no;
        way_id(&o->w.w[at], w);
        snprintf(err, sizeof err, "memory");
        if (label_set(o, w, label ? label : "")) goto no;
        lost = 0;
    } else {
        /* something is taken away: a password, a key or a recovery key. The others have to have been proved, or the person
         * told that they go (VA_CHANGE) */
        for (int i = 0; i < k->o->w.n; i++) {
            way_id(&k->o->w.w[i], w);
            if (del && !strcmp(w, slot_id)) at = i;
            else others += k->o->w.w[i].type != KW_RECOVERY;
        }
        snprintf(err, sizeof err, "%s", !strcmp(slot_id ? slot_id : "", "0000006d61696e00") ? "last-slot" : "no-slot");
        if (del && at < 0) goto no;
        int armed = va_armed() == VA_CHANGE;
        snprintf(err, sizeof err, "prepare");
        /* prepared for something else. A new password also takes off the way that was being taken off (kd_gather never keeps it) */
        if (armed && strcmp(arm->slot, del ? slot_id : pw ? arm->slot : "")) goto no;
        if (!armed && others) goto no;
        if (!armed) va_disarm();                         /* nothing gathered for anything else goes in */
        kept = arm ? arm->ng : 0;
        snprintf(err, sizeof err, "missing-factor");
        if (rotated(o, pw ? (type == VS_PASSKEY ? KM_BOTH : KM_PASSWORD) : o->main, pw ? f : NULL, rec, g, &ng, err, sizeof err)) goto no;
        snprintf(err, sizeof err, "memory");
        if (pw && label_set(o, "main", label ? label : "")) goto no;
    }
    VjB b;
    if (answer_room(&b)) goto no;
    /* the key added, or the new recovery key. Before: a change that fails, or isn't confirmed, may be in the file all the same */
    if (add) since_add(g->salt); else if (o->main != KM_RECOVERY) since_add(g[ng - 1].salt);
    int r = change_keys(v, o, !add, g, ng, NULL, NULL, err, sizeof err);
    o = NULL;
    k->lost_ways = lost && (r || add);
    if (r) { vb_free(&b); goto no; }
    if (!add) va_disarm();
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    if (rec[0]) vb_ks(&b, "recovery", rec);
    if (others > kept) vb_ki(&b, "dropped", others - kept);
    if (!add && k->leftover) vb_ki(&b, "leftover", k->leftover);
    vb_close(&b, '}');
    reply(c, id, &b);
    sm_wipe(rec, sizeof rec);
    sm_free(g);
    return;
no:                                                      /* everything is as it was, and no recovery key is told */
    sm_wipe(rec, sizeof rec);
    sm_free(g);
    opens_free(o);
    reply_err(c, id, code(err));
}

/* ================= going back, moving, and the rest ================= */

/* the vault from before the conversion, with today's items in it when asked */
static void op_back(Chan *c, uint32_t id, Vault *v) {
    char rep[512], err[64];
    int fd = -1;
    if (v->k->waiting) { reply_err(c, id, "waiting"); return; }
    if (rpc("{\"op\":\"read\",\"old\":true}", &fd, rep, sizeof rep, err, sizeof err)) { reply_err(c, id, err); return; }
    close(fd);
    if (rpc("{\"op\":\"back\"}", NULL, rep, sizeof rep, err, sizeof err)) { reply_err(c, id, err); return; }
    vault_release(v);
    vault_probe(v);
    vault_event("locked", V_MAIN);
    reply_ok(c, id);
}

/* VA_BACK: the old vault opened with its own password (or key), and today's items written in it. The .kdbx isn't touched. */
static int kd_back_with(Chan *c, uint32_t id, Vault *v, int type, const VFactors *f) {
    char rep[512], err[64] = "io";
    int fd = -1;
    static Vault o;                                      /* the old one, beside the one that is open */
    if (!vp_kdbx(v)) { reply_err(c, id, "locked"); return -1; }
    if (rpc("{\"op\":\"read\",\"old\":true,\"over\":true}", &fd, rep, sizeof rep, err, sizeof err)) { reply_err(c, id, err); return -1; }
    memset(&o, 0, sizeof o);
    o.file = v->file;
    o.fd = -1;
    if (vault_load_lvault(&o, fd, type, f, err, sizeof err)) { reply_err(c, id, err); return -1; }
    VModel m;
    size_t pn = 0;
    char *s = vm_dump(&v->m, &pn);
    int bad = !s || vm_load(&m, s, pn);
    sm_free(s);
    if (bad) { vault_release(&o); reply_err(c, id, "memory"); return -1; }
    vm_free(&o.m);
    o.m = m;
    for (int i = 0; i < o.m.n && !bad; i++) for (int a = 0; a < o.m.e[i]->natt && !bad; a++) {
        VAtt *at = &o.m.e[i]->att[a];
        size_t len = 0;
        const uint8_t *p = kd_att(v, at, &len);
        PendAtt *np = p ? realloc(o.pend, sizeof *np * (size_t)(o.npend + 1)) : NULL;
        if (np) o.pend = np;
        uint8_t *ct = np ? malloc(len ? len : 1) : NULL;
        if (!ct) { bad = 1; break; }
        PendAtt *q = &o.pend[o.npend++];
        vf_att_seal(o.vk, o.h.vault_id, at->id, p, len, ct, at->nonce, at->mac);
        q->cipher = ct;
        q->len = len;
        memcpy(q->id, at->id, 16);
        memcpy(q->nonce, at->nonce, 24);
        memcpy(q->mac, at->mac, 16);
        at->size = len;
    }
    if (bad || rpc("{\"op\":\"back\"}", NULL, rep, sizeof rep, err, sizeof err)) { vault_release(&o); reply_err(c, id, bad ? "memory" : err); return -1; }
    o.placed = vp_where() != NULL;
    if (o.placed && !rpc("{\"op\":\"read\"}", &fd, rep, sizeof rep, err, sizeof err)) close(fd);       /* lord-server knows which version we write over */
    vault_release(v);
    int al = v->autolock_s;
    unsigned gen = v->gen;
    *v = o;
    v->gen = gen + 1;
    v->autolock_s = al;
    v->unlocked = v->exists = 1;
    v->last_use = mono();
    memset(&o, 0, sizeof o);
    int r = vault_save(v);
    va_disarm();
    if (r != VF_OK) reply_err(c, id, vf_strerror(r)); else reply_ok(c, id);
    vault_event("changed", V_MAIN);
    return r == VF_OK ? 0 : -1;
}

/* the same bytes in another place, read back from it, and only then the one here goes */
static void op_move(Chan *c, uint32_t id, Vault *v, unsigned to, int leave) {
    char rep[512], err[64] = "io";
    int fd = -1, kdbx = 0;
    size_t n = 0, dn = 0;
    if (v->k && v->k->waiting) { reply_err(c, id, "waiting"); return; }
    if (vp_source(v, &fd, &kdbx, err, sizeof err)) { reply_err(c, id, err); return; }
    uint8_t *b = read_all(fd, &n), *d = NULL;
    close(fd);
    if (!b || hand("new", to, 0, b, n, NULL, err, sizeof err)) { free(b); reply_err(c, id, b ? err : "io"); return; }
    int ok = !rpc_to("check", to, NULL, &fd, rep, sizeof rep, err, sizeof err);
    if (ok) { d = read_all(fd, &dn); close(fd); ok = d && dn == n && !memcmp(d, b, n); if (!ok) snprintf(err, sizeof err, "read-back"); }
    free(b);
    free(d);
    char more[120], vid[33];
    if (v->k) memcpy(vid, v->k->id, 33); else hexs(v->h.vault_id, 16, vid);
    snprintf(more, sizeof more, ",\"kind\":\"%s\",\"vault\":\"%s\",\"before\":\"%s\"", kdbx ? "kdbx" : "lvault", vid, leave ? "leave" : "drop");
    if (!ok) { char e2[64]; rpc_to("undo", to, NULL, NULL, rep, sizeof rep, e2, sizeof e2); reply_err(c, id, err); return; }
    if (rpc_to("use", to, more, NULL, rep, sizeof rep, err, sizeof err)) { reply_err(c, id, err); return; }
    int left = strstr(rep, "\"left\":true") != NULL;
    if (v->k) v->k->behind = 1;                          /* the bytes moved may be another program's: looked at before the next save */
    if (v->unlocked) {
        v->placed = 1;
        if (!v->k && !rpc("{\"op\":\"read\"}", &fd, rep, sizeof rep, err, sizeof err)) { if (v->fd >= 0) close(v->fd); v->fd = fd; }
    }
    VjB o;
    vb_init(&o);
    vb_open(&o, '{');
    vb_kb(&o, "ok", 1);
    if (left) vb_kb(&o, "left", 1);
    vb_close(&o, '}');
    reply(c, id, &o);
    vault_event("place", V_MAIN);
}

/* later: the version set apart here, that was the last one when an earlier one was put back.
 * Or another copy of this vault, that the person chose (a sync service leaves one when two computers save at once): what it has and
 * the file doesn't goes in the file. The copy is only read, and stays where it is. */
static void op_join(Chan *c, uint32_t id, Vault *v, unsigned to, int later) {
    Kd *k = v->k;
    char rep[512], err[64] = "io";
    int fd = -1, main = k->o->main;
    size_t n = 0;
    KdbxDoc nd, p;
    Base b;
    KMerge g;
    uint8_t comp[32];
    if (k->ro || k->waiting || (k->stale && !later)) { reply_err(c, id, k->ro ? "read-only" : k->waiting ? "waiting" : "ways-renew"); return; }
    if (k->dirty || v->m.dirty || k->behind) { int r = kd_save(v); if (r != VF_OK || k->waiting) { reply_err(c, id, r != VF_OK ? vf_strerror(r) : "waiting"); return; } }
    if (later ? rpc("{\"op\":\"read\",\"kept\":true,\"later\":true}", &fd, rep, sizeof rep, err, sizeof err) : rpc_to("check", to, NULL, &fd, rep, sizeof rep, err, sizeof err)) { reply_err(c, id, err); return; }
    uint8_t *f = read_all(fd, &n);
    close(fd);
    memcpy(comp, k->o->comp, 32);
    int r = f ? open_kin(k, &k->d, comp, &p, f, n, err, sizeof err) : -1;
    free(f);
    if (r) { sm_wipe(comp, sizeof comp); reply_err(c, id, !f ? "io" : !strcmp(err, "bad-password") ? k->o->answer ? "missing-factor" : "join-key" : code(err)); return; }      /* saved elsewhere, it would need the YubiKey again, which isn't asked here */
    if (!doc_is(&p, k->id)) { kdbxw_free(&p); sm_wipe(comp, sizeof comp); reply_err(c, id, "join-other"); return; }
    /* into the file as it is on the disk; an external write since our save (or a credential rotation) is caught here, not lost.
     * behind until that version is taken in: any failure then forces refresh()/absorb() before the next save, as absorb does. */
    k->behind = 1;
    r = rpc("{\"op\":\"read\"}", &fd, rep, sizeof rep, err, sizeof err);
    f = r ? NULL : read_all(fd, &n);
    if (!r) close(fd);
    snprintf(err, sizeof err, "%s", r ? "io" : "changed-now");
    r = !f || doc_ours(&nd, f, n, comp, k->o->answer, rep, sizeof rep) ? -1 : 0;
    free(f);
    if (!r && !same_vault(k, &nd)) { kdbxw_free(&nd); snprintf(err, sizeof err, "join-other"); r = -1; }   /* another vault in our place */
    if (!r && adopt_id(k, &nd)) { kdbxw_free(&nd); snprintf(err, sizeof err, "io"); r = -1; }      /* the same vault under another id (we only minted ours): take the file's */
    if (!r && base_of_doc(&b, &nd)) { kdbxw_free(&nd); r = -1; }
    /* the fast join below only adds what the copy has, trusting the file to hold everything in our document. When our document
     * is a clean save (its mark not past, !base.ext), the file holding that mark (kmap_seen) is enough: it descends from the
     * save, whatever a program changed on top, which the join keeps. When our document is already past its mark (base.ext: a
     * foreign version taken in but not re-saved), the mark doesn't prove the file still has all of it -- a sibling from the same
     * save could be missing some -- so the file must be exactly our document (same snapshot; a file LordOS never saved has no mark at
     * all, and this is the only way for it). Otherwise fold it in first through
     * the usual change path (a three-way merge that loses nothing), and let the copy go in on the next press. */
    if (!r && !(k->base.v && (snap_same(&b, &k->base) || (!k->base.ext && k->base.rev[0] && kmap_seen(&nd, k->base.rev))))) { kdbxw_free(&nd); base_free(&b); snprintf(err, sizeof err, "changed-now"); r = -1; }
    KSnap seen[RING + 1];
    int ns = 0;
    if (!r) seen[ns++] = b;
    if (!r && k->base.v) seen[ns++] = k->base;
    for (int i = 0; !r && i < k->nring && ns < RING + 1; i++) seen[ns++] = k->ring[i];
    if (!r && (FAILS("join") || kmap_join(&nd, &p, seen, ns, now_s(), &g))) { kdbxw_free(&nd); base_free(&b); snprintf(err, sizeof err, "memory"); r = -1; }
    int some = 0, ask = 0;
    if (!r) mail_missing(k, &p);                         /* the keys of Mail's files it has, too */
    kdbxw_free(&p);
    if (!r) {
        ask = g.n;
        r = take_doc(v, &nd, comp, main, &b, &g);
        if (r) snprintf(err, sizeof err, "memory");
        else { k->behind = 0; if ((some = k->dirty)) { r = kd_save(v) == VF_OK ? 0 : -1; if (r) snprintf(err, sizeof err, "not-saved"); } }
    }
    sm_wipe(comp, sizeof comp);
    if (r) {
        /* fold in what the file now holds, exactly as a change noticed while open does (older set apart first, saved, copies
         * written, ways renewed). If it can't be read as ours (other key, damaged, another vault), that is surfaced there and
         * behind stays until the next save takes it in. Then the copy can be joined with another press. */
        if (k->behind) kd_place_event("place-changed", "");
        reply_err(c, id, err);
        return;
    }
    if (later) k->older = k->unseen = 0;
    VjB o;
    vb_init(&o);
    vb_open(&o, '{');
    vb_kb(&o, "ok", 1);
    if (!some) vb_kb(&o, "nothing", 1);
    vb_ki(&o, "ask", ask);
    vb_close(&o, '}');
    reply(c, id, &o);
    if (some) vault_event("changed", V_MAIN);
}

/* 1: what is kept under that identity is of a file that never said who it is, with this one's root group: this vault, or a copy of it. Which, only the
 * person knows */
static int is_kin(const Kd *k, const char *id) {
    KWays none;
    Copy c;
    uint8_t root[16];
    if (!strcmp(id, k->id) || (copy_read(id, &none, &c), !c.have) || c.id_in) return 0;
    root_of(&k->d, root);
    return !memcmp(c.root, root, 16);
}
/* {"op":"place-join","kin":id}: the person says that the changes kept under that identity are of this vault (is_kin): they go into the file as it is on the
 * disk, and once they are in it the rest that was kept under it comes too. A copy, or a file made from the same one, has this root group as well, and only
 * the person said that it isn't: so it is joined as two that nobody knows the past of (pending_in, kin), and nothing is lost if they were wrong */
static void op_join_kin(Chan *c, uint32_t id, Vault *v, const char *from) {
    Kd *k = v->k;
    char rep[512], err[64] = "io", pn[32][80];
    int fd = -1, main = k->o->main, in = 0, r;
    size_t n = 0;
    KdbxDoc nd;
    Base b;
    KMerge g;
    uint8_t comp[32];
    struct stat st;
    if (k->ro || k->waiting || k->stale) { reply_err(c, id, k->ro ? "read-only" : k->waiting ? "waiting" : "ways-renew"); return; }
    if (strspn(from, "0123456789abcdef") != 32 || from[32] || !is_kin(k, from)) { reply_err(c, id, "not-found"); return; }
    if (k->dirty || v->m.dirty || k->behind) { r = kd_save(v); if (r != VF_OK || k->waiting) { reply_err(c, id, r != VF_OK ? vf_strerror(r) : "waiting"); return; } }
    if ((k->from[0] || k->untold) && good_as(k, 0, NULL, 0)) { reply_err(c, id, "io"); return; }
    memcpy(comp, k->o->comp, 32);
    memset(&g, 0, sizeof g);
    k->behind = 1;                                       /* as in op_join, and for the same */
    uint8_t *f = rpc("{\"op\":\"read\"}", &fd, rep, sizeof rep, err, sizeof err) ? NULL : read_all(fd, &n);
    if (fd >= 0) close(fd);
    snprintf(err, sizeof err, "%s", f ? "changed-now" : "io");
    r = !f || doc_ours(&nd, f, n, comp, k->o->answer, rep, sizeof rep) ? -1 : 0;
    free(f);
    if (!r && !same_vault(k, &nd)) { kdbxw_free(&nd); snprintf(err, sizeof err, "join-other"); r = -1; }
    if (!r && base_of_doc(&b, &nd)) { kdbxw_free(&nd); r = -1; }
    if (!r && !(k->base.v && snap_same(&b, &k->base))) { kdbxw_free(&nd); base_free(&b); snprintf(err, sizeof err, "changed-now"); r = -1; }      /* the next press */
    int whole = !r, np = r ? 0 : pending_names(from, pn, 32);
    for (int i = 0; i < np && !r; i++) {
        KMerge one;
        memset(&one, 0, sizeof one);
        int got = pending_in(k, pn[i], &nd, comp, &one, 1);
        if (got <= 0) pn[i][0] = 0;
        for (int q = 0; got > 0 && q < one.n; q++) { KConflict *nv = sm_realloc(g.v, sizeof *nv * (size_t)(g.n + 1)); if (nv) { g.v = nv; nv[g.n++] = one.v[q]; } }
        if (got > 0) in++;
        kmerge_free(&one);
        if (got < 0) { snprintf(err, sizeof err, "memory"); r = -1; }
    }
    if (!r && !in) { snprintf(err, sizeof err, "join-key"); r = -1; k->behind = 0; }      /* they don't open with this vault's keys */
    if (r && whole) { kmerge_free(&g); kdbxw_free(&nd); base_free(&b); }
    int ask = g.n;
    if (!r && (r = take_doc(v, &nd, comp, main, &b, &g))) snprintf(err, sizeof err, "memory");
    sm_wipe(comp, sizeof comp);
    if (!r) {
        k->behind = 0;
        k->dirty = 1;
        if (kd_save(v) != VF_OK) { snprintf(err, sizeof err, "not-saved"); r = -1; }
        else if (!k->waiting && in_the_file(v)) {
            for (int i = 0; i < np; i++) if (pn[i][0]) joined_put(k, pn[i]);
            memcpy(k->from, from, 33);
            good_as(k, 0, NULL, 0);                      /* if it can't be now, it is with the next one */
            k->unmerged = pending_left(k->id) - !fstatat(vault_dirfd, k->pend, &st, AT_SYMLINK_NOFOLLOW);
        }
    }
    if (r) { if (k->behind) kd_place_event("place-changed", ""); reply_err(c, id, err); return; }
    VjB o;
    vb_init(&o);
    vb_open(&o, '{');
    vb_kb(&o, "ok", 1);
    vb_ki(&o, "ask", ask);
    vb_close(&o, '}');
    reply(c, id, &o);
    vault_event("changed", V_MAIN);
}

/* {"op":"prepare","what":…,"to":n,…}: nothing is done; it answers what a conversion would find */
static void op_prepare(Chan *c, uint32_t id, const Vj *j, Vault *v) {
    static const char *const w[] = { "", "create", "convert", "open", "copy", "back", "change", "rekey", "prove" };
    char what[16] = "";
    int k = 0;
    vj_getsbuf(j, 0, "what", what, sizeof what);
    for (int i = 1; i < 9; i++) if (!strcmp(what, w[i])) k = i;
    va_disarm();
    if (!k) { reply_ok(c, id); return; }                 /* "": the person cancelled */
    if (c->role != ROLE_APP) { reply_err(c, id, "denied"); return; }
    if ((k == VA_CONVERT && (!v->unlocked || v->k)) || (k >= VA_BACK && !vp_kdbx(v))) { reply_err(c, id, "locked"); return; }
    if ((k == VA_OPEN || k == VA_CHANGE || k == VA_BACK) && v->k && v->k->waiting) { reply_err(c, id, "waiting"); return; }
    if (vault_place_fd < 0) { reply_err(c, id, "no-place"); return; }
    arm = sm_alloc(sizeof *arm);
    if (!arm) { reply_err(c, id, "memory"); return; }
    arm->what = k;
    arm_gen++;
    arm->at = mono();
    double to = vj_getn(j, 0, "to", 0);
    arm->to = to >= 1 && to < 4e9 ? (unsigned)to : 0;
    arm->leave = vj_getb(j, 0, "leave", 0);
    arm->later = vj_getb(j, 0, "later", 0);
    if (k == VA_REKEY) vj_getsbuf(j, 0, "sure", arm->sure, sizeof arm->sure);
    arm->names = vj_gets(j, 0, "names");
    arm->title = vj_gets(j, 0, "title");
    vj_getsbuf(j, 0, "color", arm->look.color, sizeof arm->look.color);
    vj_getsbuf(j, 0, "icon", arm->look.icon, sizeof arm->look.icon);
    if (!vlist_color_ok(arm->look.color)) arm->look.color[0] = 0;
    if (!vlist_icon_ok(arm->look.icon)) arm->look.icon[0] = 0;
    vj_getsbuf(j, 0, "slot", arm->slot, sizeof arm->slot);
    arm->both = k == VA_CHANGE ? vj_getb(j, 0, "both", -1) : -1;
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    if (k == VA_CONVERT) {
        double bytes = 0;
        int items = 0, atts = 0, mail = 0;
        for (int i = 0; i < v->m.n; i++) {
            if (v->m.e[i]->mailkey) { mail++; continue; }
            items++;
            for (int a = 0; a < v->m.e[i]->natt; a++, atts++) bytes += (double)v->m.e[i]->att[a].size;
        }
        vb_ki(&b, "items", items);
        vb_ki(&b, "atts", atts);
        vb_ki(&b, "mailkeys", mail);
        vb_kn(&b, "bytes", bytes);
        vb_kb(&b, "big", bytes > (double)kdbxw_max_plain * 0.9);
    }
    vb_close(&b, '}');
    reply(c, id, &b);
}

/* VA_REKEY: the password another program put on the file, typed once. What is open here is merged into it. */
static void rekey(Chan *c, uint32_t id, Vault *v, int type, const VFactors *f) {
    Kd *k = v->k;
    int fd = -1, kdbx = 0, main = -1, old;
    char err[64] = "io";
    size_t n = 0;
    Tries t;
    KWays w;
    KdbxDoc nd;
    Base base;
    KMerge g;
    uint8_t comp[32];
    if (vp_source(v, &fd, &kdbx, err, sizeof err)) { reply_err(c, id, err); return; }
    uint8_t *b = read_all(fd, &n);
    close(fd);
    int r = -1;
    if (b && kdbx) { ways_of_file(k->id, b, n, &w, &old); tries_of(&t, &w, type, f); r = open_typed(&nd, b, n, &t, k->id, &w, type, f, VA_REKEY, comp, &main, err, sizeof err); if (r && !strcmp(err, "bad-key")) ask_rekey(k, b, n, &w, &t); tries_end(&t); }
    char mark[65] = "";
    if (!r) file_mark("ways", b, n, mark);
    free(b);
    if (r) { vault_wrong(c, id, v, type, f, err); return; }
    /* the file opens with the key it had: nothing to type again, and it isn't a way to prove who is there */
    if (vc_equal(comp, k->o->comp, 32)) { kdbxw_free(&nd); sm_wipe(comp, sizeof comp); va_disarm(); reply_err(c, id, "changed-now"); return; }
    if (!same_vault(k, &nd)) { kdbxw_free(&nd); sm_wipe(comp, sizeof comp); va_disarm(); reply_err(c, id, "join-other"); return; }   /* a different vault that opens with the typed key: never merged in */
    ask_mark[0] = 0;
    if (strcmp(arm->sure, mark) && ways_new(k->id, comp, &w)) { memcpy(ask_mark, mark, 65); kdbxw_free(&nd); sm_wipe(comp, sizeof comp); va_disarm(); reply_err(c, id, "ways-ask"); return; }      /* what is here goes in it only if it was them who changed it */
    int shown = doc_is(&nd, k->id) && (f->fit || proves(&w, type, f, comp, NULL));       /* this vault, with its new password or a way that isn't of this session */
    if (adopt_id(k, &nd)) { kdbxw_free(&nd); sm_wipe(comp, sizeof comp); reply_err(c, id, "io"); return; }      /* the same vault under another id (we only minted ours): take the file's */
    if (base_of_doc(&base, &nd)) { kdbxw_free(&nd); r = -1; }
    else if (take_in(k, &nd, &k->base, &k->d, &g)) { kdbxw_free(&nd); base_free(&base); r = -1; }
    else r = take_doc(v, &nd, comp, main >= 0 ? main : kways_is_both(&k->o->w) ? KM_PASSWORD : k->o->main, &base, &g);      /* no longer both: a password (opens_read says when it still is) */
    sm_wipe(comp, sizeof comp);
    if (r) { reply_err(c, id, "memory"); return; }       /* all as it was */
    k->otherkey = k->damaged = k->behind = 0;
    sm_free(k->maybe);
    k->maybe = NULL;
    va_disarm();
    known_write(k, NULL);
    slot_note(k->id, f, main);
    if (f->fit) {
        int fl = (k->stale ? OR_STALE : 0) | (k->lost_ways ? OR_LOST : 0);
        if (settle(k->o, &k->d, &fl, type, f, k->ro)) k->dirty = 1;
        k->stale = (fl & OR_STALE) != 0;
    }
    if (k->dirty) kd_save(v); else { good(k); copy_write(k); ready_start(k); }
    if (!k->waiting) renew(v);
    if (shown) { k->proved = mono(); k->by_rec = type == VS_RECOVERY; }      /* they have just typed it */
    reply_ok(c, id);                                     /* what is still waiting is in the status */
    vault_event("outside", V_MAIN);
}

/* VA_PROVE: the person opens the vault that is open, before changing its key */
static void prove(Chan *c, uint32_t id, Vault *v, int type, const VFactors *f) {
    kd_drop_both(v->k);
    kd_ask_free(&asked);
    if (f->fit ? !vc_equal(f->fit->comp, v->k->o->comp, 32) : !proves(&v->k->o->w, type, f, v->k->o->comp, &v->k->both)) {
        Tries t;                                         /* a key added here is right, and doesn't count: it is said */
        int mine = 0;
        tries_of(&t, &v->k->o->w, type, f);
        for (int i = 0; i < t.n; i++) mine |= vc_equal(t.c[i], v->k->o->comp, 32);
        if (!mine && !t.why && !f->fit && v->k->o->answer) ask_same(v->k, type);
        vault_wrong(c, id, v, type, f, mine ? "new-key" : t.why ? t.why : "bad-key");
        tries_end(&t);
        return;
    }
    v->k->proved = mono();
    v->k->by_rec = type == VS_RECOVERY;
    va_disarm();
    int at = v->k->both && v->k->both->n ? kways_answers(&v->k->o->w, v->k->both->hs[0]) : -1;
    VjB b;
    char w[17];
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    if (at >= 0) { way_id(&v->k->o->w.w[at], w); vb_ks(&b, "slot", w); }      /* with which key: it needs no other touch to stay */
    vb_close(&b, '}');
    reply(c, id, &b);
}

int kd_unlock_armed(Chan *c, uint32_t id, Vault *v, int type, const VFactors *f) {
    if (v != &vaults[V_MAIN] || !v->unlocked) return 0;
    int a = va_armed();
    if (a == VA_BACK) { kd_back_with(c, id, v, type, f); return 1; }
    if (a == VA_REKEY && v->k) { rekey(c, id, v, type, f); return 1; }
    if (a == VA_PROVE && v->k) { prove(c, id, v, type, f); return 1; }
    if (a == VA_OPEN) { vault_release(v); vault_event("locked", V_MAIN); }      /* another vault: the one open here is closed first */
    return 0;
}

int kd_handle(Chan *c, uint32_t id, const char *op, const Vj *j, Vault *v) {
    char rep[512], err[64];
    double to = vj_getn(j, 0, "to", 0);
    unsigned t = to >= 1 && to < 4e9 ? (unsigned)to : 0;
    Kd *k = v->k;
    if (v != &vaults[V_MAIN]) return 0;
    if (!strcmp(op, "prepare")) { op_prepare(c, id, j, v); return 1; }
    static const char *const mine[] = { "place-move", "place-join", "place-back", "old-delete", "merge-list", "merge-choose", "place-again", "vault-kdf", "vault-to4", "vault-look", "place-accept", "recovery-seen", "ways-mine", NULL };
    int m = 0;
    for (int i = 0; mine[i]; i++) m |= !strcmp(op, mine[i]);
    if (!m) return 0;
    if (c->role != ROLE_APP) { reply_err(c, id, "denied"); return 1; }
    if (!v->unlocked) { reply_err(c, id, "locked"); return 1; }
    v->last_use = mono();
    if (!strcmp(op, "place-move")) op_move(c, id, v, t, vj_getb(j, 0, "leave", 0));
    else if (!strcmp(op, "old-delete")) {
        if (rpc("{\"op\":\"old-delete\"}", NULL, rep, sizeof rep, err, sizeof err)) reply_err(c, id, err); else reply_ok(c, id);
    } else if (!k) reply_err(c, id, "no-place");
    else if (!strcmp(op, "place-back")) op_back(c, id, v);
    else if (!strcmp(op, "ways-mine")) {                 /* it was them, on another computer: known from now on, and it is opened again, this time to stay */
        char wid[33], p[80];
        if (!k->ro || strcmp(k->why_ro, "ways")) { reply_err(c, id, "bad-request"); return 1; }
        where_vault(wid);
        if (!vj_getb(j, 0, "mine", 1)) {                 /* it wasn't. When only a key was put in it, the vault is still theirs: the next change of how it opens leaves that key out */
            if (ways_new(k->id, k->o->comp, &k->o->w) || (wid[0] && strcmp(wid, k->id) && ways_new(wid, k->o->comp, &k->o->w))) { reply_err(c, id, "read-only"); return 1; }
            Known kn;
            nnot_mine = 0;
            if (!known_read(k->id, &kn) && !kn.bad) for (int i = 0; i < k->o->w.n; i++) {
                const KWay *y = &k->o->w.w[i];
                if (!known_has(&kn, y)) known_way(y->flags, y->salt, y->pk, y->cred, y->ncred, not_mine[nnot_mine++]);
            }
            vault_release(v);
            vault_probe(v);
            vault_event("locked", V_MAIN);
            reply_ok(c, id);
            return 1;
        }
        if (wid[0]) unlinkat(vault_dirfd, own_path(wid, KNOWN, p, sizeof p), 0);
        unlinkat(vault_dirfd, own_path(k->id, KNOWN, p, sizeof p), 0);
        known_write(k, NULL);
        vault_release(v);
        vault_probe(v);
        vault_event("locked", V_MAIN);
        reply_ok(c, id);
    }
    else if (!strcmp(op, "place-join") && vj_get(j, 0, "kin") >= 0) { char from[40] = ""; vj_getsbuf(j, 0, "kin", from, sizeof from); op_join_kin(c, id, v, from); }
    else if (!strcmp(op, "place-join")) op_join(c, id, v, t, vj_getb(j, 0, "later", 0));
    else if (!strcmp(op, "place-again")) {               /* the file was deleted while it was open: the person says to write it again */
        int r = save_ex(v, 1);
        if (r != VF_OK || k->waiting) reply_err(c, id, r != VF_OK ? vf_strerror(r) : k->why); else reply_ok(c, id);
    } else if (!strcmp(op, "place-accept")) {            /* it has something a version after ours wrote, and saving loses it: the person's to say */
        if (k->ro && (!strcmp(k->why_ro, "newer") || !strcmp(k->why_ro, "lost-ref"))) { k->ro = 0; k->why_ro = NULL; ready_start(k); reply_ok(c, id); }
        else reply_err(c, id, "read-only");
    } else if (!strcmp(op, "recovery-seen")) {           /* the person kept it: it isn't offered again */
        int was = k->o->rec_new;
        k->o->rec_new = 0;
        int r = was ? kd_save(v) : VF_OK;
        if (r != VF_OK) { k->o->rec_new = was; reply_err(c, id, vf_strerror(r)); } else reply_ok(c, id);
    } else if (!strcmp(op, "vault-kdf")) {
        char l[16] = "";
        vj_getsbuf(j, 0, "level", l, sizeof l);
        if (k->ro || k->waiting || k->stale) { reply_err(c, id, k->ro ? "read-only" : k->waiting ? "waiting" : "ways-renew"); return 1; }
        if (k->d.major == 3) { reply_err(c, id, "old-format"); return 1; }      /* it only has the method it uses */
        if (k->o->answer) { reply_err(c, id, "missing-factor"); return 1; }      /* it would be another key, with another answer */
        KdbxKdf was = k->d.kdf;
        uint8_t *x = k->d.kdfx;
        size_t xn = k->d.kdfxlen;
        kdf_for(&k->d.kdf, !strcmp(l, "computers") ? 700 : 500, !strcmp(l, "computers") ? 256 : 64);
        k->d.kdfx = NULL;
        k->d.kdfxlen = 0;
        ready_drop(k);
        Opens *o = opens_dup(k->o);                      /* the same keys, another cost: it goes the same way */
        int r = o ? change_keys(v, o, 0, NULL, 0, NULL, NULL, err, sizeof err) : -1;
        if (!o) snprintf(err, sizeof err, "memory");
        if (r && k->d.kdfx == NULL) { k->d.kdf = was; k->d.kdfx = x; k->d.kdfxlen = xn; } else sm_free(x);
        ready_start(k);
        slots_now(v);
        if (r) reply_err(c, id, err); else reply_ok(c, id);
    } else if (!strcmp(op, "vault-to4")) {               /* from 3.1: the person asked for it, and older programs won't open it any more */
        if (k->d.major != 3) { reply_ok(c, id); return 1; }
        if (k->ro || k->waiting) { reply_err(c, id, k->ro ? "read-only" : "waiting"); return 1; }
        Opens *o = opens_dup(k->o);
        snprintf(err, sizeof err, "memory");
        if (o) o->to4 = 1;
        int r = o ? change_keys(v, o, 0, NULL, 0, NULL, NULL, err, sizeof err) : -1;
        slots_now(v);
        if (r) reply_err(c, id, err); else reply_ok(c, id);
    } else if (!strcmp(op, "vault-look")) {              /* its name, colour and icon, in the file (docs/PASSWORDS-VAULTS.md 4) */
        char raw[256] = "", name[VLIST_NAME];
        KLook l, n = { .color = "" };
        if (k->ro) { reply_err(c, id, "read-only"); return 1; }
        vj_getsbuf(j, 0, "title", raw, sizeof raw);
        vj_getsbuf(j, 0, "color", n.color, sizeof n.color);
        vj_getsbuf(j, 0, "icon", n.icon, sizeof n.icon);
        if (!vlist_name(raw, name) || !vlist_color_ok(n.color) || !vlist_icon_ok(n.icon)) { reply_err(c, id, "bad-json"); return 1; }
        kmap_look(v->m.meta, &l);
        XNode *m = kdbxw_meta(&k->d);
        int same = !strcmp(name, xml_text(xml_child(m, "DatabaseName")));
        if (same && !strcmp(l.color, n.color) && !strcmp(l.icon, n.icon)) { reply_ok(c, id); return 1; }
        n.times = l.times + 1;
        char *meta = kmap_look_put(v->m.meta ? v->m.meta : "{}", &n);
        if (!meta || (!same && (kdbxw_child_set(m, "DatabaseName", name) || kdbxw_time_set(m, "DatabaseNameChanged", now_s())))) { sm_free(meta); reply_err(c, id, "memory"); return 1; }
        sm_free(v->m.meta);
        v->m.meta = meta;
        v->m.dirty = 1;
        int r = vault_save(v);
        if (r != VF_OK) { reply_err(c, id, vf_strerror(r)); return 1; }
        reply_ok(c, id);
        vault_event("changed", V_MAIN);
    } else if (!strcmp(op, "merge-list")) {
        static const char *const kn[] = { "", "both", "deleted-there", "deleted-here" };
        VjB b;
        vb_init(&b);
        vb_open(&b, '{');
        vb_kb(&b, "ok", 1);
        vb_key(&b, "conflicts");
        vb_open(&b, '[');
        for (int i = 0; i < k->ncf; i++) {
            char h[33];
            hexs(k->cf[i].id, 16, h);
            if (!vm_find(&v->m, h)) continue;
            vb_sep(&b);
            vb_open(&b, '{');
            vb_ks(&b, "id", h);
            vb_ks(&b, "kind", kn[k->cf[i].kind]);
            hexs(k->cf[i].other, 16, h);
            vb_ks(&b, "which", h);
            if (k->cf[i].mine >= 0) vb_kb(&b, "mine", k->cf[i].mine);
            char *past = k->cf[i].kind == KC_BOTH ? kmap_past(&k->d, k->cf[i].id, k->cf[i].other) : NULL;
            if (past) { vb_key(&b, "past"); vb_raw(&b, past); }
            sm_free(past);
            vb_close(&b, '}');
        }
        vb_close(&b, ']');
        vb_close(&b, '}');
        reply(c, id, &b);
    } else {                                             /* merge-choose {id, which, other}: the other version, or the other's deletion */
        char h[40] = "";
        char w[40] = "";
        uint8_t u[16], wh[16];
        int at = -1, r = VF_OK;
        vj_getsbuf(j, 0, "which", w, sizeof w);
        int one = w[0] && !vault_hex(w, wh, 16);
        vj_getsbuf(j, 0, "id", h, sizeof h);
        if (!vault_hex(h, u, 16)) for (int i = k->ncf - 1; i >= 0; i--) if (!memcmp(k->cf[i].id, u, 16) && (!one || !memcmp(k->cf[i].other, wh, 16))) at = i;
        if (at < 0) { reply_err(c, id, "not-found"); return 1; }
        const KConflict asked = k->cf[at];
        int kind = asked.kind, other = vj_getb(j, 0, "other", 0);
        uint8_t which[16], cur[16];
        memcpy(which, asked.other, 16);
        if (other && k->ro) { reply_err(c, id, "read-only"); return 1; }
        if (other && kind == KC_BOTH) {
            VModel m2;
            if (kmap_swap(&k->d, u, which, now_s(), cur)) r = VF_ENOMEM;
            else if (model_of(k, &k->d, &m2)) { kmap_swap(&k->d, u, cur, now_s(), NULL); r = VF_ENOMEM; }      /* back: the view is still the one of before */
            else { vm_free(&v->m); v->m = m2; }
        } else if (other) { VEntry *e = vm_find(&v->m, h); if (e) { e->trash = e->modified = now_s(); v->m.dirty = 1; } }
        if (r == VF_OK && !k->ro) { r = kmap_conflict_done(&k->d, &asked) ? VF_ENOMEM : kd_save(v); }      /* decided: in the file, for the other computers too */
        if (r != VF_OK) { reply_err(c, id, vf_strerror(r)); return 1; }
        for (at = 0; at < k->ncf && !kmap_conflict_is(&k->cf[at], &asked); at++) {}      /* the save may have merged, and moved it */
        if (at < k->ncf) { memmove(k->cf + at, k->cf + at + 1, sizeof *k->cf * (size_t)(k->ncf - at - 1)); k->ncf--; }
        reply_ok(c, id);
        vault_event("changed", V_MAIN);
    }
    return 1;
}

/* changes of other vaults that were never saved: the person is told, by the name of the file they are of. Nothing is done with
 * them here: opening that vault brings them in */
static void strays(VjB *b, const Kd *k, const char *mine) {
    int fd = openat(vault_dirfd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC), n = 0;
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d) { if (fd >= 0) close(fd); return; }
    for (struct dirent *e; (e = readdir(d)) && n < 20;) {
        char v[32][80], nm[60];
        struct stat st;
        if (strncmp(e->d_name, "v-", 2) || strlen(e->d_name) != 34 || !strcmp(e->d_name + 2, mine) || !pending_names(e->d_name + 2, v, 32) || fstatat(vault_dirfd, v[0], &st, AT_SYMLINK_NOFOLLOW)) continue;
        if (!n++) { vb_key(b, "strays"); vb_open(b, '['); }
        size_t l = 0;
        snprintf(nm, sizeof nm, "%.34s/name", e->d_name);
        uint8_t *t = own_read(nm, &l);
        vb_sep(b);
        vb_open(b, '{');
        vb_key(b, "name");
        vb_strn(b, t ? (const char *)t : "", t && l < 256 ? l : 0);
        vb_kn(b, "date", (double)st.st_mtime);
        if (k && is_kin(k, e->d_name + 2)) vb_ks(b, "kin", e->d_name + 2);
        vb_close(b, '}');
        free(t);
    }
    if (n) vb_close(b, ']');
    closedir(d);
}

void kd_status(VjB *b, Vault *v) {
    const char *w = v->k || v->placed || vault_place_fd >= 0 ? vp_where() : NULL;
    const Kd *k = v->k;
    vb_kb(b, "places", vault_place_fd >= 0);
    if (where_s[0]) { vb_key(b, "place"); vb_raw(b, where_s); }
    char wv[33];
    where_vault(wv);
    strays(b, k, k ? k->id : wv);
    vb_ks(b, "format", w && strstr(w, "\"kind\":\"kdbx\"") ? "kdbx" : "lvault");
    const char *lw = lastway_read(k ? k->id : wv);
    if (!k && ways_old && lw && !strcmp(lw, "fido")) lw = "password";      /* its keys are of the salt before: what opens it now is what it was made with */
    if (lw && !(k ? k->ro && !strcmp(k->why_ro, "ways") : less_now != NULL)) vb_ks(b, "last", lw);      /* the way it is opened with is in doubt: nothing is said of the one of before */
    if (!k) { if (asks_kib) vb_ki(b, "asks", (long long)((asks_kib + 1023) / 1024)); if (less_now) { vb_ks(b, "less", less_now); vb_ks(b, "lessMark", less_mark); } return; }
    if (ask_mark[0]) vb_ks(b, "lessMark", ask_mark);
    static const char *const mn[] = { "password", "passkey", "keyfile", "recovery" };
    vb_ks(b, "mainKey", mn[k->o->main]);
    char name[VLIST_NAME];
    KLook l;
    kmap_look(v->m.meta, &l);
    if (vlist_name(xml_text(xml_child(kdbxw_meta(&k->d), "DatabaseName")), name)) vb_ks(b, "title", name);
    if (vlist_color_ok(l.color)) vb_ks(b, "color", l.color);
    if (l.icon[0] && vlist_icon_ok(l.icon)) vb_ks(b, "icon", l.icon);
    if (k->ro) vb_ks(b, "readOnly", k->why_ro);
    if (k->waiting) vb_ks(b, "waiting", k->why);
    if (k->older) vb_kb(b, "older", 1);
    if (k->otherkey) { vb_kb(b, "otherKey", 1); if (k->other_both) vb_kb(b, "otherBoth", 1); }
    if (k->damaged) vb_kb(b, "damaged", 1);
    if (k->unmerged) vb_kb(b, "unmerged", 1);
    if (k->leftover) vb_ki(b, "leftover", k->leftover);
    if (k->lost_ways) vb_kb(b, "waysLost", 1);
    if (k->stale) { vb_kb(b, "waysStale", 1); vb_kb(b, "proved", kd_proved(v)); }
    if (kways_is_both(&k->o->w)) {
        Known kn;
        int more = 0;
        vb_kb(b, "both", 1);
        if (!known_read(k->id, &kn)) for (int i = 0; i < k->o->w.n; i++) more += !known_has(&kn, &k->o->w.w[i]);
        if (more) vb_ki(b, "unknownKeys", more);
    }
    if (k->o->rec_new) vb_kb(b, "recoveryNew", 1);
    if (k->mail_bad) vb_kb(b, "mailkeysBad", 1);
    if (k->mail_lost) vb_kb(b, "mailkeysLost", 1);
    if (k->unseen) vb_kb(b, "unseen", 1);
    if (k->d.major == 3) vb_kb(b, "v3", 1);
    if (k->ncf) vb_ki(b, "conflicts", k->ncf);
    vb_key(b, "kdf");
    vb_open(b, '{');
    vb_ks(b, "alg", k->d.kdf.alg == KDBX_KDF_AES ? "aes" : "argon2");
    vb_kn(b, "mib", (double)k->d.kdf.mem_kib / 1024);
    vb_kn(b, "passes", (double)k->d.kdf.iter);
    vb_close(b, '}');
}
