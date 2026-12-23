/* vkdbx.c — see vkdbx.h. */
#include "vkdbx.h"
#include "kdbxmap.h"
#include "kways.h"
#include "smem.h"
#include "vcrypto.h"
#include "../pkg/crypto.h"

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
#define WAYS_FILE "ways"
#define PENDING "pending.kdbx"
#define M_WAYS "LordOS_Ways"
#define M_BASE "LordOS_Base"

int vault_place_fd = -1;

/* what the file's own key is made from. It is only known here (the file doesn't say it) */
enum { KM_PASSWORD = 0, KM_BOTH, KM_KEYFILE, KM_RECOVERY };

typedef struct { uint8_t comp[32], ring[32], mail[32]; } Keys;

typedef struct Kd {
    KdbxDoc d;
    Keys *key;                                  /* smem */
    int main;
    KWays w; int has_ring, ways_dirty;
    char *labels;                               /* {"<8 bytes of the way's salt, hex>":{"l":label,"c":created}} */
    char mailid[17]; char *mailwas; int mail_bad;
    KSnap base;
    char *bmeta[3];                             /* settings, tags and names as they were then */
    int ro; const char *why_ro;
    int waiting; char why[24];                  /* changes the file doesn't have yet, and why */
    int older, otherkey, damaged, unmerged, lost_ways;
    KConflict *cf; int ncf;
    KdbxReady *ready; pthread_t th; int th_on;
} Kd;

static const char *const META3[3] = { "LordOS_Settings", "LordOS_Tags", "LordOS_Names" };

static int64_t now_s(void) { return (int64_t)time(NULL); }
static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
static void hexs(const uint8_t *b, size_t n, char *o) { for (size_t i = 0; i < n; i++) snprintf(o + 2 * i, 3, "%02x", b[i]); }
static int seq(const char *a, const char *b) { return !strcmp(a ? a : "", b ? b : ""); }
int vp_kdbx(const Vault *v) { return v->unlocked && v->k; }

/* ================= lord-server, over the place's socket ================= */

/* one question, answered: the answer's JSON in rep, its descriptor in *fd. 0, or -1 (err: what lord-server says) */
static int rpc(const char *json, int *fd, char *rep, size_t rn, char *err, size_t errn) {
    static uint32_t next = 1;
    if (fd) *fd = -1;
    rep[0] = 0;
    snprintf(err, errn, "io");
    if (vault_place_fd < 0) return -1;
    uint32_t id = next++;
    if (vw_send(vault_place_fd, VW_REQ, id, json, strlen(json), NULL, 0)) return -1;
    static const VwAlloc a = { sm_alloc, sm_realloc, sm_free };
    double end = mono() + 60000;                         /* a stick syncing a large file takes its time */
    for (;;) {
        struct pollfd p = { vault_place_fd, POLLIN, 0 };
        int left = (int)(end - mono());
        int r = left > 0 ? poll(&p, 1, left) : 0;
        if (r < 0 && errno == EINTR) continue;
        VMsg m;
        if (r <= 0) return -1;
        if (vw_recv(vault_place_fd, &m, &a)) { close(vault_place_fd); vault_place_fd = -1; return -1; }
        int ours = m.id == id && m.json;
        if (ours) {
            snprintf(rep, rn, "%.*s", (int)(m.len < rn ? m.len : rn - 1), m.json);
            if (fd && m.nfds > 0) { *fd = m.fds[0]; m.fds[0] = -1; }
        }
        vw_msg_free(&m, &a);
        if (ours) break;                                 /* the answer to one that was given up: thrown away */
    }
    Vj j;
    int bad = vj_parse(&j, rep, strlen(rep)) || vj_type(&j, 0) != VJ_OBJ;
    if (!bad && vj_get(&j, 0, "error") >= 0) { vj_getsbuf(&j, 0, "error", err, errn); bad = 1; }
    vj_free(&j);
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
const char *vp_where(void) {
    char err[64];
    if (vault_place_fd < 0 || rpc("{\"op\":\"where\"}", NULL, where_s, sizeof where_s, err, sizeof err)) return where_s[0] = 0, NULL;
    return strstr(where_s, "\"state\":\"none\"") == where_s + 11 ? NULL : where_s;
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

/* a memory file filled by fill, or with these bytes, handed over: op is "save" or "new" */
static int hand(const char *op, unsigned to, int again, const uint8_t *b, size_t n, int *theirs, char *err, size_t errn) {
    char rep[512], j[300], hex[65];
    uint8_t h[32];
    int fd = -1;
    if (theirs) *theirs = -1;
    if (rpc("{\"op\":\"buf\"}", &fd, rep, sizeof rep, err, errn) || fd < 0) { snprintf(err, errn, "io"); return -1; }
    int bad = vault_write_all(fd, b, n);
    close(fd);
    if (bad) { snprintf(err, errn, "io"); return -1; }
    sha256(b, n, h);
    hexs(h, 32, hex);
    snprintf(j, sizeof j, "{\"op\":\"%s\",\"to\":%u,\"size\":%zu,\"sha\":\"%s\"%s}", op, to, n, hex, again ? ",\"again\":true" : "");
    if (rpc(j, theirs, rep, sizeof rep, err, errn)) return -1;
    return strstr(rep, "\"changed\":true") ? 1 : 0;
}

/* ================= what the next request is for ================= */

typedef struct { int type, flags; uint8_t salt[32], cred[255], ncred, secret[32], slot[8]; char label[64]; } Gathered;
typedef struct {
    int what; unsigned to; double at;
    int leave;                                           /* the vault before stays where it is, forgotten */
    int absorb;                                          /* going back with what changed since */
    char *names, *title;
    Gathered g[KWAYS_MAX]; int ng;
} Armed;
static Armed *arm;

int va_armed(void) {
    if (arm && mono() - arm->at > 900000) va_disarm();
    return arm ? arm->what : VA_NONE;
}
void va_disarm(void) {
    if (!arm) return;
    sm_free(arm->names);
    sm_free(arm->title);
    sm_free(arm);
    arm = NULL;
}

/* ================= the ways to open ================= */

static void ways_custom_read(Kd *k) {
    const char *s = kdbxw_custom(kdbxw_meta(&k->d), M_WAYS);
    Vj j;
    k->has_ring = 0;
    sm_free(k->labels);
    k->labels = NULL;
    if (!s || vj_parse(&j, s, strlen(s))) return;
    char *r = vj_gets(&j, 0, "ring"), *m = vj_gets(&j, 0, "mail");
    size_t n = 0;
    uint8_t *b = r ? b64_decode(r, strlen(r), &n) : NULL;
    if (b && n == 32) { memcpy(k->key->ring, b, 32); k->has_ring = 1; }
    sm_free(b);
    b = m ? b64_decode(m, strlen(m), &n) : NULL;
    k->mailid[0] = 0;
    if (b && n == 32) {
        memcpy(k->key->mail, b, 32);
        uint8_t id[8];
        vj_getsbuf(&j, 0, "mailid", k->mailid, sizeof k->mailid);
        if (vault_hex(k->mailid, id, 8)) k->mailid[0] = 0;       /* it becomes a file name */
    }
    sm_free(b);
    sm_free(r);
    sm_free(m);
    int l = vj_get(&j, 0, "labels");
    if (vj_type(&j, l) == VJ_OBJ) k->labels = sm_strndup(j.s + j.t[l].start, j.t[l].end - j.t[l].start);
    vj_free(&j);
}

/* the name and date of a way or of the file's key ("main") */
static void label_get(const Kd *k, const char *id, char *l, size_t n, uint64_t *created) {
    Vj j;
    l[0] = 0;
    *created = 0;
    if (!k || !k->labels || vj_parse(&j, k->labels, strlen(k->labels))) return;
    int o = vj_get(&j, 0, id);
    if (o >= 0) { vj_getsbuf(&j, o, "l", l, n); double c = vj_getn(&j, o, "c", 0); *created = c > 0 && c < 1e12 ? (uint64_t)c : 0; }
    vj_free(&j);
}

static void way_id(const KWay *w, char id[17]) { hexs(w->salt, 8, id); }

/* writes a name (l NULL: takes it away), and forgets those of ways that are gone */
static void label_set(Kd *k, const char *id, const char *l) {
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    for (int i = -1; i < k->w.n; i++) {
        char w[17] = "main", old[64];
        uint64_t c;
        if (i >= 0) way_id(&k->w.w[i], w);
        label_get(k, w, old, sizeof old, &c);
        if (!strcmp(w, id)) { if (!l) continue; snprintf(old, sizeof old, "%s", l); c = (uint64_t)now_s(); }
        if (!c && !old[0]) continue;
        vb_key(&b, w);
        vb_open(&b, '{');
        vb_ks(&b, "l", old);
        vb_kn(&b, "c", (double)c);
        vb_close(&b, '}');
    }
    vb_close(&b, '}');
    if (!b.oom) { sm_free(k->labels); k->labels = b.p; } else vb_free(&b);
}

/* the ways and what goes with them, in the document about to be saved. A file another program made stays as it is until it
 * has a way of ours, or a key of Mail's */
static int ways_into(Kd *k) {
    if (!k->has_ring && !k->mailid[0]) return 0;
    uint8_t block[KWAYS_BYTES];
    if (k->has_ring && kdbxw_public_set(&k->d, KWAYS_ITEM, block, kways_write(&k->w, block))) return -1;
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_ki(&b, "v", 1);
    if (k->has_ring) { char *r = b64_encode(k->key->ring, 32); vb_ks(&b, "ring", r); sm_free(r); }
    if (k->mailid[0]) { char *r = b64_encode(k->key->mail, 32); vb_ks(&b, "mail", r); vb_ks(&b, "mailid", k->mailid); sm_free(r); }
    vb_key(&b, "labels");
    vb_raw(&b, k->labels ? k->labels : "{}");
    vb_close(&b, '}');
    int r = b.oom || kdbxw_custom_set(kdbxw_meta(&k->d), M_WAYS, b.p);
    vb_free(&b);
    return r ? -1 : 0;
}

static int own_write(const char *name, const uint8_t *b, size_t n) {
    char tmp[80];
    snprintf(tmp, sizeof tmp, ".%s.tmp", name);
    unlinkat(vault_dirfd, tmp, 0);
    int fd = openat(vault_dirfd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return -1;
    int bad = vault_write_all(fd, b, n) || fsync(fd);
    close(fd);
    if (bad || renameat(vault_dirfd, tmp, vault_dirfd, name)) { unlinkat(vault_dirfd, tmp, 0); return -1; }
    fsync(vault_dirfd);
    return 0;
}

static uint8_t *own_read(const char *name, size_t *n) {
    int fd = openat(vault_dirfd, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    uint8_t *b = read_all(fd, n);
    if (fd >= 0) close(fd);
    return b;
}

/* our copy: "LORDWAYS", what the file's key is made from, and the block as it is in the file */
static void copy_write(const Kd *k) {
    uint8_t b[9 + KWAYS_BYTES];
    memcpy(b, "LORDWAYS", 8);
    b[8] = (uint8_t)k->main;
    size_t n = 9 + (k->has_ring ? kways_write(&k->w, b + 9) : 0), on = 0;
    uint8_t *o = own_read(WAYS_FILE, &on);
    if (!o || on != n || memcmp(o, b, n)) own_write(WAYS_FILE, b, n);
    free(o);
}
static int copy_read(KWays *w, int *main) {
    size_t n = 0;
    uint8_t *b = own_read(WAYS_FILE, &n);
    int ok = b && n >= 9 && !memcmp(b, "LORDWAYS", 8) && b[8] <= KM_RECOVERY;
    *main = ok ? b[8] : KM_PASSWORD;
    int r = ok && n > 9 ? kways_parse(w, b + 9, n - 9) : -1;
    free(b);
    return r;
}

/* The file's block. Ours is used only when the file has none that can be read: another program dropped it. One that is
 * there and lacks a way is right, that way was taken off elsewhere. */
static int ways_of_file(const uint8_t *f, size_t n, KWays *w, int *main) {
    size_t bn = 0;
    KWays mine;
    const uint8_t *b = kdbxw_public_of(f, n, KWAYS_ITEM, &bn);
    int have = !copy_read(&mine, main);
    if (b && !kways_parse(w, b, bn)) return 0;
    if (have) { *w = mine; return 0; }
    memset(w, 0, sizeof *w);
    return -1;
}

/* The ways as slots: what the status shows and the security key's thread reads. */
static void slots_of(Vault *v, const Kd *k, const KWays *w, int main, const KdbxKdf *kdf) {
    static const uint8_t mt[] = { VS_PASSWORD, VS_PASSKEY, VS_KEYFILE, VS_RECOVERY };
    vf_header_free(&v->h);
    memset(&v->h, 0, sizeof v->h);
    VSlot *s = &v->h.slots[v->h.nslots++];
    memcpy(s->id, "\0\0\0main", 8);
    s->type = mt[main];
    s->kdf = VK_ARGON2ID;
    if (kdf && kdf->alg != KDBX_KDF_AES) { s->p.m_kib = (uint32_t)kdf->mem_kib; s->p.t_cost = (uint32_t)kdf->iter; s->p.lanes = kdf->lanes; }
    label_get(k, "main", s->label, sizeof s->label, &s->created);
    for (int i = 0; i < w->n && v->h.nslots < VF_MAX_SLOTS; i++) {
        const KWay *y = &w->w[i];
        char id[17];
        s = &v->h.slots[v->h.nslots++];
        s->type = y->type == KW_FIDO2 ? VS_FIDO2 : y->type == KW_RECOVERY ? VS_RECOVERY : VS_KEYFILE;
        s->kdf = VK_BLAKE2B;
        memcpy(s->id, y->salt, 8);
        memcpy(s->cred, y->cred, y->ncred);
        s->cred_len = y->ncred;
        memcpy(s->hmac_salt, y->salt, 32);
        s->fido_pin = y->flags & 1;
        way_id(y, id);
        label_get(k, id, s->label, sizeof s->label, &s->created);
    }
}
static void slots_now(Vault *v) { slots_of(v, v->k, &v->k->w, v->k->main, &v->k->d.kdf); }

/* ================= Mail's private keys: a small .lvault of their own ================= */

static void mail_name(const Kd *k, char *n, size_t c) { snprintf(n, c, "mail-%s.lvault", k->mailid); }

static char *mail_dump(const VModel *m, size_t *len) {
    VModel t;
    memset(&t, 0, sizeof t);
    t.e = sm_alloc(sizeof *t.e * (size_t)(m->n + 1));
    if (!t.e) return NULL;
    for (int i = 0; i < m->n; i++) if (m->e[i]->mailkey) t.e[t.n++] = m->e[i];
    t.meta = (char *)"{}"; t.cats = t.tags = (char *)"[]";
    char *s = vm_dump(&t, len);
    sm_free(t.e);
    return s;
}

/* puts them in m, the view of a .kdbx */
static void mail_load(Kd *k, VModel *m) {
    char name[64];
    size_t n = 0, pn = 0;
    uint8_t vk[32], *plain = NULL;
    VHeader h;
    k->mail_bad = 0;
    if (!k->mailid[0]) return;
    mail_name(k, name, sizeof name);
    uint8_t *b = own_read(name, &n);
    if (!b) return;                                      /* another computer: the keys stayed in the one they were made on */
    VFactors f = { .keyfile = k->key->mail };
    if (vf_parse(b, n, &h) == VF_OK) {
        VModel t;
        if (vf_open_slot(&h, VS_KEYFILE, &f, vk, NULL) == VF_OK && vf_read_body(b, n, &h, vk, &plain, &pn) == VF_OK && !vm_load(&t, (const char *)plain, pn)) {
            for (int i = 0; i < t.n; i++) if (t.e[i]->mailkey && !vm_find(m, t.e[i]->id)) { VEntry *c = vm_copy(t.e[i]); if (!c || vm_put(m, c)) k->mail_bad = 1; }
            vm_free(&t);
        } else k->mail_bad = 1;
        vf_header_free(&h);
    } else k->mail_bad = 1;
    sm_free(plain);
    sm_wipe(vk, sizeof vk);
    free(b);
    m->dirty = 0;
    if (!k->mail_bad) k->mailwas = mail_dump(m, &n);
}

/* saved apart, and only when they changed. A file of theirs that can't be read is never written over. */
static int mail_save(Kd *k, const VModel *m) {
    size_t n = 0;
    int have = 0;
    for (int i = 0; i < m->n; i++) have |= m->e[i]->mailkey;
    if (!have && !k->mailid[0]) return 0;
    if (k->mail_bad) return have ? -1 : 0;
    char *s = mail_dump(m, &n);
    if (!s) return -1;
    if (k->mailwas && !strcmp(s, k->mailwas)) { sm_free(s); return 0; }
    if (!k->mailid[0]) {
        uint8_t id[8];
        if (vc_random(id, 8) || vc_random(k->key->mail, 32)) { sm_free(s); return -1; }
        hexs(id, 8, k->mailid);
    }
    VHeader h;
    VSlot sl;
    uint8_t vk[32];
    char name[64];
    VFactors f = { .keyfile = k->key->mail };
    mail_name(k, name, sizeof name);
    vf_header_new(&h);
    memset(&sl, 0, sizeof sl);
    int r = vc_random(vk, 32) || vf_make_slot(&h, &sl, VS_KEYFILE, &f, vk, NULL, "") != VF_OK;
    if (!r) { h.slots[h.nslots++] = sl; r = vf_save(vault_dirfd, name, &h, vk, (const uint8_t *)s, n, NULL, 0) != VF_OK; }
    sm_wipe(vk, sizeof vk);
    if (r) { sm_free(s); return -1; }
    sm_free(k->mailwas);
    k->mailwas = s;
    return 0;
}

/* ================= opening ================= */

static void ready_join(Kd *k) { if (k->th_on) pthread_join(k->th, NULL); k->th_on = 0; }
typedef struct { KdbxReady *r; KdbxKdf kdf; uint8_t comp[32]; } ReadyJob;
static void *ready_main(void *a) { ReadyJob *j = a; kdbxw_ready(j->r, &j->kdf, j->comp); sm_free(j); return NULL; }
/* the next save's key derivation, while the person reads */
static void ready_start(Kd *k) {
    ready_join(k);
    if (!k->ready) k->ready = sm_alloc(sizeof *k->ready);
    if (!k->ready) return;
    k->ready->ok = 0;
    if (k->d.kdfx || k->ro) return;
    ReadyJob *j = sm_alloc(sizeof *j);
    if (!j) return;
    j->r = k->ready;
    j->kdf = k->d.kdf;
    memcpy(j->comp, k->key->comp, 32);
    k->th_on = !pthread_create(&k->th, NULL, ready_main, j);
    if (!k->th_on) sm_free(j);
}

static void base_take(Kd *k) {
    KSnap s;
    if (ksnap_take(&s, &k->d)) return;                   /* the one before stays: more is asked, nothing is lost */
    ksnap_free(&k->base);
    k->base = s;
    for (int i = 0; i < 3; i++) { sm_free(k->bmeta[i]); k->bmeta[i] = sm_strdup(kdbxw_custom(kdbxw_meta(&k->d), META3[i])); }
}

static void kd_free(Kd *k) {
    if (!k) return;
    ready_join(k);
    k->d.ready = NULL;
    kdbxw_free(&k->d);
    ksnap_free(&k->base);
    for (int i = 0; i < 3; i++) sm_free(k->bmeta[i]);
    sm_free(k->labels);
    sm_free(k->mailwas);
    sm_free(k->ready);
    sm_free(k->key);
    free(k->cf);
    sm_free(k);
}
static Kd *kd_new(void) {
    Kd *k = sm_alloc(sizeof *k);
    if (k) k->key = sm_alloc(sizeof *k->key);
    if (k && !k->key) { sm_free(k); k = NULL; }
    return k;
}

static int model_new(Kd *k, VModel *m) {
    if (kmap_load(m, &k->d)) return -1;
    sm_free(k->mailwas);
    k->mailwas = NULL;
    mail_load(k, m);
    return 0;
}

/* the view again, from the document */
static int reload(Vault *v) {
    VModel m;
    if (model_new(v->k, &m)) return -1;
    vm_free(&v->m);
    v->m = m;
    Vj j;
    if (m.meta && !vj_parse(&j, m.meta, strlen(m.meta))) { v->autolock_s = (int)vj_getn(&j, 0, "autolock", 300); vj_free(&j); }
    return 0;
}

/* keys to try: the password's own, and what each way that opens leads to */
typedef struct { uint8_t c[4][32]; int n, ring; } Tries;
static void try_add(Tries *t, const uint8_t c[32]) {
    for (int i = 0; i < t->n; i++) if (!memcmp(t->c[i], c, 32)) return;
    if (t->n < 4) memcpy(t->c[t->n++], c, 32);
}
static void try_ways(Tries *t, const KWays *w, int type, const uint8_t secret[32]) {
    uint8_t ring[32], c[32];
    for (int i = 0; i < w->n; i++) if (w->w[i].type == type && !kways_open(w, i, secret, ring)) { t->ring = 1; if (!kways_file_key(w, ring, c)) try_add(t, c); }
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

static int tries_of(Tries *t, const KWays *w, int type, const VFactors *f, int *main) {
    uint8_t c[32], s[32];
    char e[64];
    memset(t, 0, sizeof *t);
    *main = -1;
    if (!type) type = f->fido ? VS_FIDO2 : f->recovery ? VS_RECOVERY : f->keyfile ? (f->password ? VS_PASSKEY : VS_KEYFILE) : VS_PASSWORD;
    if (type == VS_FIDO2 && f->fido) try_ways(t, w, KW_FIDO2, f->fido);
    if (type == VS_KEYFILE && f->keyfile) try_ways(t, w, KW_KEYFILE, f->keyfile);
    if (type == VS_RECOVERY && !vf_recovery_secret(f->recovery, s)) try_ways(t, w, KW_RECOVERY, s);
    int m = type == VS_PASSWORD ? KM_PASSWORD : type == VS_PASSKEY ? KM_BOTH : type == VS_KEYFILE ? KM_KEYFILE : type == VS_RECOVERY ? KM_RECOVERY : -1;
    int direct = -1;
    if (m >= 0 && !composite(m, f, c, e, sizeof e)) { int n = t->n; try_add(t, c); if (t->n > n) direct = n; }
    sm_wipe(c, sizeof c);
    sm_wipe(s, sizeof s);
    *main = direct >= 0 ? m | direct << 8 : -1;
    return t->n ? 0 : -1;
}

static const char *code(const char *e) {                 /* kdbx.c's words, as the app knows them */
    return !strcmp(e, "bad-password") || !strcmp(e, "bad-keyfile") ? "bad-key" : !strcmp(e, "truncated") ? "corrupt" : e;
}

/* opens these bytes with whatever the factors lead to. main: what the file's key is made from, when that is what opened it */
static int open_with(KdbxDoc *d, const uint8_t *f, size_t n, const Tries *t, uint8_t comp[32], int *main, char *err, size_t errn) {
    int direct = *main >= 0 ? *main >> 8 : -1, m = *main & 0xff;
    char e[64] = "bad-key";
    *main = -1;
    for (int i = 0; i < t->n; i++) {
        if (!kdbxw_open(d, f, n, t->c[i], e, sizeof e)) { memcpy(comp, t->c[i], 32); if (i == direct) *main = m; return 0; }
        if (strcmp(e, "bad-password")) break;
    }
    /* a way of ours opened, and the file refuses the key it keeps: the password was changed by another program */
    snprintf(err, errn, "%s", !strcmp(e, "bad-password") && t->ring ? "ways-stale" : code(e));
    return -1;
}

static void conflicts_add(Kd *k, KMerge *g) {
    for (int i = 0; i < g->n; i++) {
        int had = 0;
        for (int q = 0; q < k->ncf; q++) if (!memcmp(k->cf[q].id, g->v[i].id, 16)) { k->cf[q] = g->v[i]; had = 1; }
        KConflict *nc = had ? NULL : realloc(k->cf, sizeof *nc * (size_t)(k->ncf + 1));
        if (nc) { k->cf = nc; k->cf[k->ncf++] = g->v[i]; }
    }
}

/* What is here goes into nd, a version from outside that opened with our key, and nd is what is open from now on. */
static int take_in(Kd *k, KdbxDoc *nd, const KSnap *base, KdbxDoc *ours) {
    KMerge g;
    memset(&g, 0, sizeof g);
    XNode *om = kdbxw_meta(ours), *tm = kdbxw_meta(nd);
    for (int i = 0; i < 3 && base == &k->base; i++) {    /* settings only they changed: theirs */
        const char *o = kdbxw_custom(om, META3[i]), *t = kdbxw_custom(tm, META3[i]);
        if (t && seq(o, k->bmeta[i]) && !seq(o, t)) kdbxw_custom_set(om, META3[i], t);
    }
    if (kmap_merge(nd, ours, base, now_s(), &g)) return -1;
    conflicts_add(k, &g);
    kmerge_free(&g);
    return 0;
}

static void swap_doc(Kd *k, KdbxDoc *nd) {
    ready_join(k);
    k->d.ready = NULL;
    KdbxDoc t = k->d;
    k->d = *nd;
    if (&t != nd) kdbxw_free(&t);
    memset(nd, 0, sizeof *nd);
}

/* the ways of the document just opened, checked with the ring key inside it. 1: they have to be written again */
static int ways_adopt(Kd *k) {
    KWays w, mine;
    uint8_t c[32];
    size_t n = 0;
    int main, fix = 0;
    if (k->ways_dirty) return 1;
    ways_custom_read(k);
    k->lost_ways = 0;
    memset(&k->w, 0, sizeof k->w);
    if (!k->has_ring) return 0;
    const uint8_t *b = kdbxw_public(&k->d, KWAYS_ITEM, &n);
    int have = b && !kways_parse(&w, b, n) ? 1 : 0, ok = have && !kways_file_key(&w, k->key->ring, c);
    if (!ok && !have && !copy_read(&mine, &main) && !kways_file_key(&mine, k->key->ring, c)) { w = mine; ok = fix = 1; }     /* another program dropped them */
    if (ok) {
        k->w = w;
        if (memcmp(c, k->key->comp, 32)) { kways_wrap(&k->w, k->key->ring, k->key->comp); fix = 1; }     /* it changed the password */
    } else {
        k->lost_ways = 1;                                /* none that is ours: they are added again, and it is said */
        k->has_ring = !kways_new(&k->w, k->key->ring, k->key->comp);
        fix = 1;
    }
    sm_wipe(c, sizeof c);
    return fix;
}

/* changes that were left waiting, with the vault's own key: merged into what is open now. 1 if there were */
static int pending_in(Vault *v) {
    Kd *k = v->k;
    size_t n = 0;
    uint8_t *b = own_read(PENDING, &n), c[32];
    char err[64];
    KdbxDoc p;
    if (!b) return 0;
    int r = kdbxw_open(&p, b, n, k->key->comp, err, sizeof err);
    if (r && !strcmp(err, "bad-password") && k->has_ring) {     /* the password was changed since: the ring key knows the one before */
        KWays w;
        size_t bn = 0;
        const uint8_t *x = kdbxw_public_of(b, n, KWAYS_ITEM, &bn);
        if (x && !kways_parse(&w, x, bn) && !kways_file_key(&w, k->key->ring, c)) r = kdbxw_open(&p, b, n, c, err, sizeof err);
        sm_wipe(c, sizeof c);
    }
    free(b);
    if (r) { k->unmerged = 1; return 0; }
    KSnap s;
    memset(&s, 0, sizeof s);
    char *t = sm_strdup(kdbxw_custom(kdbxw_meta(&p), M_BASE));
    int based = t && !ksnap_parse(&s, t);
    sm_free(t);
    kdbxw_custom_set(kdbxw_meta(&p), M_BASE, NULL);
    r = take_in(k, &k->d, based ? &s : NULL, &p);
    ksnap_free(&s);
    kdbxw_free(&p);
    if (r) { k->unmerged = 1; return -1; }
    k->waiting = 1;
    return 1;
}

int vp_source(Vault *v, int *fd, int *kdbx, char *err, size_t errn) {
    char rep[1024];
    *kdbx = 0;
    v->placed = 0;
    int a = v == &vaults[V_MAIN] ? va_armed() : VA_NONE;
    if (a == VA_OPEN) {
        if (rpc_to("check", arm->to, NULL, fd, rep, sizeof rep, err, errn)) return -1;
        v->placed = 1;
    } else if (v == &vaults[V_MAIN] && vp_where()) {
        if (rpc(a == VA_COPY ? "{\"op\":\"read\",\"kept\":true}" : "{\"op\":\"read\"}", fd, rep, sizeof rep, err, errn)) return -1;
        v->placed = 1;
        if (v->k) v->k->older = strstr(rep, "\"older\":true") != NULL;
        else if (strstr(rep, "\"older\":true")) v->placed = 2;
    } else {
        *fd = openat(vault_dirfd, v->file, O_RDONLY | O_CLOEXEC);
        if (*fd < 0) { snprintf(err, errn, "not-found"); return -1; }
        return 0;
    }
    uint8_t sig[8];
    *kdbx = pread(*fd, sig, 8, 0) == 8 && kdbx_is(sig, 8);
    return 0;
}

void kd_probe(Vault *v) {
    int fd = -1, kdbx = 0, main = KM_PASSWORD;
    char err[64];
    KWays w;
    size_t n = 0;
    v->exists = 1;                                       /* there is one, even if it can't be reached now */
    if (vp_source(v, &fd, &kdbx, err, sizeof err)) { memset(&w, 0, sizeof w); if (copy_read(&w, &main)) w.n = 0; slots_of(v, NULL, &w, main, NULL); return; }
    uint8_t *b = read_all(fd, &n);
    close(fd);
    if (!b) v->exists = -1;
    else if (kdbx) { ways_of_file(b, n, &w, &main); slots_of(v, NULL, &w, main, NULL); }
    else if (vf_parse(b, n, &v->h) != VF_OK) v->exists = -1;
    free(b);
}

static const char *read_only(const Kd *k) {
    return k->d.notes & KDBXW_CANT_WRITE ? "cant-write" : k->d.notes & KDBXW_NEWER ? "newer" : k->d.notes & KDBXW_LOST_REF ? "lost-ref" : NULL;
}

/* k is what is open from now on */
static void open_now(Vault *v, Kd *k, VModel *m) {
    v->k = k;
    v->m = *m;
    v->vk = NULL;
    v->fd = -1;
    v->unlocked = 1;
    v->exists = 1;
    v->placed = 1;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    v->last_use = (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
    Vj j;
    v->autolock_s = 300;
    if (m->meta && !vj_parse(&j, m->meta, strlen(m->meta))) { v->autolock_s = (int)vj_getn(&j, 0, "autolock", 300); vj_free(&j); }
    slots_now(v);
}

int kd_unlock(Vault *v, int fd, int type, const VFactors *f, char *err, size_t errn) {
    size_t n = 0;
    uint8_t *b = read_all(fd, &n);
    int armed = va_armed(), main = -1, saved_main, older = v->placed == 2;
    KWays w;
    Tries t;
    if (!b) { snprintf(err, errn, "io"); return -1; }
    ways_of_file(b, n, &w, &saved_main);
    if (armed == VA_OPEN) saved_main = KM_PASSWORD;
    tries_of(&t, &w, type, f, &main);
    Kd *k = kd_new();
    int r = k ? open_with(&k->d, b, n, &t, k->key->comp, &main, err, errn) : -1;
    if (!k) snprintf(err, errn, "memory");
    sm_wipe(&t, sizeof t);
    free(b);
    if (r) { if (k) { memset(&k->d, 0, sizeof k->d); kd_free(k); } return -1; }
    k->main = main >= 0 ? main : saved_main;
    k->older = older;
    k->why_ro = armed == VA_COPY ? "copy" : read_only(k);
    k->ro = k->why_ro != NULL;
    if (arm && armed == VA_OPEN && arm->names) kmap_names(&k->d, arm->names);
    base_take(k);
    int fix = ways_adopt(k);
    VModel m;
    if (armed == VA_OPEN) {                              /* it opens: it is the vault from now on */
        char rep[256];
        if (rpc_to("use", arm->to, arm->leave ? ",\"kind\":\"kdbx\",\"before\":\"leave\"" : ",\"kind\":\"kdbx\",\"before\":\"old\"", NULL, rep, sizeof rep, err, errn)) { kd_free(k); return -1; }
    }
    if (model_new(k, &m)) { kd_free(k); snprintf(err, errn, "memory"); return -1; }
    open_now(v, k, &m);
    if (armed != VA_COPY) {
        char rep[256], e2[64];
        rpc("{\"op\":\"good\"}", NULL, rep, sizeof rep, e2, sizeof e2);
        int p = armed == VA_OPEN ? 0 : pending_in(v);
        if (p > 0) reload(v);
        if (!k->ro) copy_write(k);
        if ((fix || p > 0) && !k->ro) kd_save(v);        /* if it can't be saved now it waits, and it is shown */
        else ready_start(k);
    }
    if (armed == VA_OPEN || armed == VA_COPY) va_disarm();
    return 0;
}

int vp_opened(Vault *v, char *err, size_t errn) {
    char rep[256];
    if (va_armed() != VA_OPEN) return 0;
    int r = rpc_to("use", arm->to, arm->leave ? ",\"kind\":\"lvault\",\"before\":\"leave\"" : ",\"kind\":\"lvault\",\"before\":\"old\"", NULL, rep, sizeof rep, err, errn);
    va_disarm();
    v->placed = 1;
    return r;
}

void kd_lock(Vault *v) { kd_free(v->k); v->k = NULL; }

/* ================= saving ================= */

/* what can't go to the file now, in our folder, with the vault's key: the next unlock merges it */
static int pending_out(Kd *k) {
    char *t = ksnap_text(&k->base), err[64];
    uint8_t *b = NULL;
    size_t n = 0;
    XNode *m = kdbxw_meta(&k->d);
    int bad = !t || kdbxw_custom_set(m, M_BASE, t) || kdbxw_write(&k->d, k->key->comp, &b, &n, err, sizeof err);
    kdbxw_custom_set(m, M_BASE, NULL);
    sm_free(t);
    if (!bad && k->unmerged) {                           /* one from before that couldn't be opened: it isn't written over */
        char o[64];
        snprintf(o, sizeof o, "pending-%lld.kdbx", (long long)now_s());
        renameat(vault_dirfd, PENDING, vault_dirfd, o);
        k->unmerged = 0;
    }
    bad = bad || own_write(PENDING, b, n);
    sm_free(b);
    return bad ? -1 : 0;
}

static int save_ex(Vault *v, int again) {
    Kd *k = v->k;
    char err[64] = "";
    if (k->ro) return VF_EREADONLY;
    if (k->otherkey) snprintf(err, sizeof err, "other-key");
    int r = -1, merged = 0;
    if (mail_save(k, &v->m)) return VF_EIO;
    /* on a failure nothing is saved, and what the person has stays: the next save compares again and finishes it */
    if (kmap_store(&k->d, &v->m, now_s()) || ways_into(k)) return VF_ENOMEM;
    for (int turn = 0; turn < 6 && r && !err[0]; turn++) {
        uint8_t *b = NULL;
        size_t n = 0;
        int theirs = -1;
        ready_join(k);
        k->d.ready = k->ready && k->ready->ok && !k->d.kdfx ? k->ready : NULL;
        int w = kdbxw_write(&k->d, k->key->comp, &b, &n, err, sizeof err);
        k->d.ready = NULL;
        if (k->ready) k->ready->ok = 0;
        if (!w) w = kdbxw_verify(&k->d, b, n, k->key->comp, err, sizeof err);
        if (w) { sm_free(b); return !strcmp(err, "too-big") ? VF_EFORMAT : VF_ENOMEM; }      /* nothing was touched */
        int h = hand("save", 0, again, b, n, &theirs, err, sizeof err);
        sm_free(b);
        if (!h) { r = 0; break; }
        if (h < 0) break;
        /* another program changed it since: what is there and what is here, together */
        KdbxDoc nd;
        size_t tn = 0;
        uint8_t *tb = read_all(theirs, &tn);
        close(theirs);
        int o = tb ? kdbxw_open(&nd, tb, tn, k->key->comp, err, sizeof err) : -1;
        free(tb);
        if (o) { snprintf(err, sizeof err, "%s", tb && !strcmp(err, "bad-password") ? "other-key" : "damaged"); break; }
        if (take_in(k, &nd, &k->base, &k->d)) { kdbxw_free(&nd); snprintf(err, sizeof err, "memory"); break; }
        swap_doc(k, &nd);
        if (ways_into(k)) { snprintf(err, sizeof err, "memory"); break; }
        base_take(k);
        merged = 1;
        err[0] = 0;
    }
    int was = k->waiting, ret = VF_OK;
    if (!r) {
        k->waiting = k->otherkey = k->damaged = k->ways_dirty = k->older = 0;
        k->why[0] = 0;
        base_take(k);
        copy_write(k);
        if (!k->unmerged) unlinkat(vault_dirfd, PENDING, 0);
        v->m.dirty = 0;
    } else {
        k->waiting = 1;
        k->otherkey = !strcmp(err, "other-key");
        k->damaged = !strcmp(err, "damaged");
        snprintf(k->why, sizeof k->why, "%.23s", err[0] ? err : "io");
        if (pending_out(k)) ret = VF_ENOTSAVED;
    }
    if (merged) reload(v);
    slots_now(v);
    ready_start(k);
    if (was != k->waiting || merged) vault_event(merged ? "outside" : "place", V_MAIN);
    return ret;
}
int kd_save(Vault *v) { return save_ex(v, 0); }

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
    if (!v->unlocked || !k || (k->ro && !strcmp(k->why_ro, "copy"))) { vault_event("place", V_MAIN); return; }
    if (!strcmp(op, "place-state") && (strcmp(state, "ok") || !k->waiting)) { vault_event("place", V_MAIN); return; }
    if (k->waiting && !k->otherkey) { kd_save(v); vault_event("place", V_MAIN); return; }      /* it merges by itself */
    int fd = -1, kdbx = 0, r = -1;
    char err[64];
    size_t n = 0;
    KdbxDoc nd;
    if (vp_source(v, &fd, &kdbx, err, sizeof err)) { vault_event("place", V_MAIN); return; }
    uint8_t *b = read_all(fd, &n);
    close(fd);
    if (b && kdbx) r = kdbxw_open(&nd, b, n, k->key->comp, err, sizeof err); else snprintf(err, sizeof err, "corrupt");
    free(b);
    if (r) {
        k->otherkey = !strcmp(err, "bad-password");
        k->damaged = !k->otherkey;
        vault_event("place", V_MAIN);
        return;
    }
    k->otherkey = k->damaged = 0;
    if (k->waiting && take_in(k, &nd, &k->base, &k->d)) { kdbxw_free(&nd); return; }
    swap_doc(k, &nd);
    if (!k->waiting) base_take(k);
    k->why_ro = read_only(k);
    k->ro = k->why_ro != NULL;
    int fix = ways_adopt(k);
    reload(v);
    slots_now(v);
    if ((k->waiting || fix) && !k->ro) kd_save(v);
    else { char rep[256]; rpc("{\"op\":\"good\"}", NULL, rep, sizeof rep, err, sizeof err); if (!k->ro) copy_write(k); ready_start(k); }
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
    if (v->k->ro) return -1;
    int b = kdbxw_bin(&v->k->d, data, len, 1);
    if (b < 0) return -1;
    kmap_set_bin(a, e->id, data, len, b);
    return 0;
}

int kd_export(Vault *v, int fd) {
    Kd *k = v->k;
    uint8_t *b = NULL;
    size_t n = 0;
    char err[64];
    ready_join(k);
    k->d.ready = NULL;
    int r = kdbxw_write(&k->d, k->key->comp, &b, &n, err, sizeof err) || vault_write_all(fd, b, n);
    if (!r && fsync(fd) && errno != EINVAL) r = -1;
    sm_free(b);
    return r ? VF_EIO : VF_OK;
}

/* ================= a new one, and converting ================= */

/* 64 MiB, so that a phone can; as many passes as take about ms here, 3 at least */
static void kdf_for(KdbxKdf *k, int ms, int mib) {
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
static int read_back(unsigned to, const uint8_t *b, size_t n, const uint8_t comp[32], const VModel *want, KmapGet g, void *ctx, char *err, size_t errn, char *where, size_t wn) {
    char rep[256];
    int fd = -1;
    size_t dn = 0;
    if (rpc_to("check", to, NULL, &fd, rep, sizeof rep, err, errn)) return -1;
    uint8_t *disk = read_all(fd, &dn);
    close(fd);
    KdbxDoc d;
    VModel m;
    int r = !disk || dn != n || memcmp(disk, b, n) || kdbxw_open(&d, disk, dn, comp, err, errn);
    free(disk);
    if (r) { snprintf(err, errn, "read-back"); return -1; }
    r = kmap_load(&m, &d);
    if (!r) { r = !kmap_same(want, g, ctx, &m, get_doc, &d, where, wn); vm_free(&m); }
    kdbxw_free(&d);
    if (r) snprintf(err, errn, "different");
    return r ? -1 : 0;
}

/* The file's key, the ring key and the ways of a new one. rec: the recovery key to show. */
static int new_keys(Kd *k, int type, const VFactors *f, const char *label, const VSlot *fido, char rec[48], char *err, size_t errn) {
    uint8_t s[32];
    k->main = type == VS_PASSKEY ? KM_BOTH : type == VS_KEYFILE ? KM_KEYFILE : type == VS_FIDO2 ? KM_RECOVERY : KM_PASSWORD;
    vf_recovery_new(rec);
    VFactors rf = { .recovery = rec };
    if (composite(k->main, k->main == KM_RECOVERY ? &rf : f, k->key->comp, err, errn)) return -1;
    if (kways_new(&k->w, k->key->ring, k->key->comp)) { snprintf(err, errn, "memory"); return -1; }
    k->has_ring = 1;
    int r = 0;
    if (fido) {
        r = kways_add(&k->w, k->key->ring, KW_FIDO2, fido->fido_pin, fido->hmac_salt, fido->cred, fido->cred_len, f->fido) < 0;
        char id[17];
        if (!r) { way_id(&k->w.w[0], id); label_set(k, id, label); }
    }
    if (k->main != KM_RECOVERY) {
        r = r || vf_recovery_secret(rec, s) || kways_add(&k->w, k->key->ring, KW_RECOVERY, 0, NULL, NULL, 0, s) < 0;
        sm_wipe(s, sizeof s);
        if (!fido) label_set(k, "main", label);
    }
    for (int i = 0; arm && arm->what == VA_CONVERT && i < arm->ng && !r; i++) {
        const Gathered *g = &arm->g[i];
        char id[17];
        int at = kways_add(&k->w, k->key->ring, g->type, g->flags, g->salt, g->cred, g->ncred, g->secret);
        r = at < 0;
        if (!r) { way_id(&k->w.w[at], id); label_set(k, id, g->label); }
    }
    if (r) snprintf(err, errn, "memory");
    return r ? -1 : 0;
}

static void vb_where(VjB *b, const char *w) { vb_ks(b, "where", w); }

void kd_create(Chan *c, uint32_t id, Vault *v, int type, const VFactors *f, const char *label, const VSlot *fido) {
    int conv = va_armed() == VA_CONVERT, made = 0, fits = 0, items = 0, atts = 0;
    char err[64] = "memory", where[300] = "", rec[48] = "", rep[256];
    uint8_t *b = NULL;
    size_t n = 0;
    VModel m, *want = &m;
    memset(&m, 0, sizeof m);
    if (conv && (!v->unlocked || v->k)) { reply_err(c, id, "locked"); return; }
    if (conv) {                                          /* it has to be the vault's own password, when it has one */
        uint8_t vk[32];
        int has = 0;
        for (int i = 0; i < v->h.nslots; i++) has |= v->h.slots[i].type == VS_PASSWORD || v->h.slots[i].type == VS_PASSKEY;
        int mine = type == VS_FIDO2 || !has || vf_open_slot(&v->h, type, f, vk, NULL) == VF_OK;
        sm_wipe(vk, sizeof vk);
        if (!mine) { reply_err(c, id, "bad-key"); return; }
    }
    Kd *k = kd_new();
    if (!k || kdbxw_new(&k->d, arm->title && arm->title[0] ? arm->title : "Passwords", now_s())) { kd_free(k); reply_err(c, id, "memory"); return; }
    kdf_for(&k->d.kdf, 500, 64);
    if (arm->names) kmap_names(&k->d, arm->names);
    if (new_keys(k, type, f, label, fido, rec, err, sizeof err)) goto fail;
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
        m.meta = sm_strdup("{\"autolock\":300,\"clip\":30}");
        m.cats = sm_strdup("[]");
        m.tags = sm_strdup("[]");
    }
    if (mail_save(k, &m)) { snprintf(err, sizeof err, "io"); goto fail; }
    if (kmap_store(&k->d, &m, now_s()) || ways_into(k)) goto fail;
    if (kdbxw_write(&k->d, k->key->comp, &b, &n, err, sizeof err) || kdbxw_verify(&k->d, b, n, k->key->comp, err, sizeof err)) goto fail;
    if (hand("new", arm->to, 0, b, n, NULL, err, sizeof err)) goto fail;
    made = 1;
    if (read_back(arm->to, b, n, k->key->comp, want, get_doc, &k->d, err, sizeof err, where, sizeof where)) goto fail;
    if (conv && !fits) {                                 /* and against the open vault itself, not our copy of it */
        VModel t;
        int same = !kmap_load(&t, &k->d);
        if (same) { same = kmap_same(&v->m, get_ours, v, &t, get_doc, &k->d, where, sizeof where); vm_free(&t); }
        if (!same) { snprintf(err, sizeof err, "different"); goto fail; }
    }
    if (rpc_to("use", arm->to, conv ? ",\"kind\":\"kdbx\",\"before\":\"old\"" : ",\"kind\":\"kdbx\",\"before\":\"leave\"", NULL, rep, sizeof rep, err, sizeof err)) goto fail;
    sm_free(b);
    vm_free(&m);
    base_take(k);
    unlinkat(vault_dirfd, PENDING, 0);
    copy_write(k);
    if (model_new(k, &m)) { kd_free(k); va_disarm(); vault_release(v); vault_event("locked", V_MAIN); reply_err(c, id, "locked"); return; }
    vault_release(v);
    open_now(v, k, &m);
    ready_start(k);
    rpc("{\"op\":\"good\"}", NULL, rep, sizeof rep, err, sizeof err);
    va_disarm();
    VjB o;
    vb_init(&o);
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
    if (k && k->mailid[0]) { char name[64]; mail_name(k, name, sizeof name); unlinkat(vault_dirfd, name, 0); strcat(name, ".bak"); unlinkat(vault_dirfd, name, 0); }
    sm_free(b);
    vm_free(&m);
    kd_free(k);
    sm_wipe(rec, sizeof rec);
    VjB e;
    vb_init(&e);
    vb_open(&e, '{');
    vb_ks(&e, "error", code(err));
    if (where[0]) vb_where(&e, where);
    vb_close(&e, '}');
    reply(c, id, &e);
}

void kd_gather(Chan *c, uint32_t id, Vault *v, int type, const VFactors *f, int slot, const uint8_t salt[32]) {
    if (va_armed() != VA_CONVERT || !v->unlocked || v->k || slot < 0 || slot >= v->h.nslots) { reply_err(c, id, "locked"); return; }
    const VSlot *s = &v->h.slots[slot];
    int at = arm->ng;
    for (int i = 0; i < arm->ng; i++) if (!memcmp(arm->g[i].slot, s->id, 8)) at = i;
    if (at >= KWAYS_MAX - 1) { reply_err(c, id, "too-many"); return; }
    Gathered *g = &arm->g[at];
    memset(g, 0, sizeof *g);
    g->type = type == VS_FIDO2 ? KW_FIDO2 : KW_KEYFILE;
    g->flags = type == VS_FIDO2 && s->fido_pin;
    if (salt) memcpy(g->salt, salt, 32); else vc_random(g->salt, 32);
    memcpy(g->cred, s->cred, s->cred_len);
    g->ncred = s->cred_len;
    memcpy(g->secret, type == VS_FIDO2 ? f->fido : f->keyfile, 32);
    memcpy(g->slot, s->id, 8);
    snprintf(g->label, sizeof g->label, "%s", s->label);
    if (at == arm->ng) arm->ng++;
    arm->at = mono();
    reply_ok(c, id);
}

/* ================= the ways, changed ================= */

static void answer_save(Chan *c, uint32_t id, Vault *v, const char *rec, int dropped) {
    int r = kd_save(v);
    if (r != VF_OK) { reply_err(c, id, vf_strerror(r)); return; }
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    if (rec) vb_ks(&b, "recovery", rec);
    if (dropped) vb_ki(&b, "dropped", dropped);
    vb_close(&b, '}');
    reply(c, id, &b);
}

static int recovery_way(Kd *k, char rec[48]) {
    uint8_t s[32];
    for (int i = k->w.n - 1; i >= 0; i--) if (k->w.w[i].type == KW_RECOVERY) kways_del(&k->w, i);
    vf_recovery_new(rec);
    int r = vf_recovery_secret(rec, s) || kways_add(&k->w, k->key->ring, KW_RECOVERY, 0, NULL, NULL, 0, s) < 0;
    sm_wipe(s, sizeof s);
    return r;
}

static int ring_have(Kd *k) {
    if (!k->has_ring) k->has_ring = !kways_new(&k->w, k->key->ring, k->key->comp);
    return k->has_ring;
}

/* slot-add, slot-del, password-change and recovery-new. type, f: what is added, or the new password. */
void kd_slot(Chan *c, uint32_t id, Vault *v, const char *op, int type, const VFactors *f, const char *old, const char *label, const VSlot *fido, const char *slot_id) {
    Kd *k = v->k;
    char rec[48] = "", err[64], w[17];
    uint8_t nc[32];
    int renew = va_armed() == VA_RENEW, dropped = 0;
    if (k->ro) { reply_err(c, id, "read-only"); return; }
    if (k->waiting) { reply_err(c, id, "waiting"); return; }      /* two keys at once, in two places, is how one gets lost */
    if (!strcmp(op, "slot-del")) {
        int at = -1;
        for (int i = 0; i < k->w.n; i++) { way_id(&k->w.w[i], w); if (!strcmp(w, slot_id)) at = i; }
        if (at < 0) { reply_err(c, id, strcmp(slot_id, "0000006d61696e00") ? "no-slot" : "last-slot"); return; }
        KWays was = k->w;
        kways_del(&k->w, at);
        label_set(k, slot_id, NULL);
        k->ways_dirty = 1;
        int r = kd_save(v);
        if (r != VF_OK) { k->w = was; reply_err(c, id, vf_strerror(r)); return; }
        reply_ok(c, id);
        return;
    }
    if (!ring_have(k)) { reply_err(c, id, "memory"); return; }
    k->ways_dirty = 1;
    if (!strcmp(op, "recovery-new")) {
        if (k->main == KM_RECOVERY) {                    /* it is the file's own key */
            vf_recovery_new(rec);
            VFactors rf = { .recovery = rec };
            if (composite(KM_RECOVERY, &rf, k->key->comp, err, sizeof err)) { reply_err(c, id, "memory"); return; }
            kways_wrap(&k->w, k->key->ring, k->key->comp);
            ready_join(k);
            if (k->ready) k->ready->ok = 0;
        } else if (recovery_way(k, rec)) { reply_err(c, id, "memory"); return; }
        answer_save(c, id, v, rec, 0);
        sm_wipe(rec, sizeof rec);
        return;
    }
    if (!strcmp(op, "slot-add") && (type == VS_FIDO2 || type == VS_KEYFILE)) {
        int at = type == VS_FIDO2 ? kways_add(&k->w, k->key->ring, KW_FIDO2, fido->fido_pin, fido->hmac_salt, fido->cred, fido->cred_len, f->fido)
                                  : kways_add(&k->w, k->key->ring, KW_KEYFILE, 0, NULL, NULL, 0, f->keyfile);
        if (at < 0) { reply_err(c, id, "too-many"); return; }
        way_id(&k->w.w[at], w);
        label_set(k, w, label);
        k->lost_ways = 0;
        answer_save(c, id, v, NULL, 0);
        return;
    }
    /* the file's key: another password, or a password and a key file */
    int main = type == VS_PASSKEY ? KM_BOTH : KM_PASSWORD;
    if (!strcmp(op, "password-change")) {
        VFactors of = { .password = old };
        int ok = k->main != KM_PASSWORD || (!composite(KM_PASSWORD, &of, nc, err, sizeof err) && vc_equal(nc, k->key->comp, 32));
        sm_wipe(nc, sizeof nc);
        if (k->main == KM_BOTH || k->main == KM_KEYFILE) { reply_err(c, id, "need-keyfile"); return; }
        if (!ok) { reply_err(c, id, "bad-key"); return; }
    }
    if (composite(main, f, nc, err, sizeof err)) { reply_err(c, id, "missing-factor"); return; }
    int had = 0;
    for (int i = 0; i < k->w.n; i++) had |= k->w.w[i].type == KW_RECOVERY;
    memcpy(k->key->comp, nc, 32);
    sm_wipe(nc, sizeof nc);
    if (renew) {                                         /* somebody may have the old one, or a key: nothing old leads here any more */
        for (int i = 0; i < k->w.n; i++) dropped += k->w.w[i].type != KW_RECOVERY;
        if (kways_new(&k->w, k->key->ring, k->key->comp)) { reply_err(c, id, "memory"); return; }
        va_disarm();
    } else kways_wrap(&k->w, k->key->ring, k->key->comp);
    int newrec = renew || k->main == KM_RECOVERY || !had;       /* the recovery key was the file's key until now, or there was none */
    k->main = main;
    if (newrec && recovery_way(k, rec)) { reply_err(c, id, "memory"); return; }
    label_set(k, "main", label ? label : "");
    ready_join(k);
    if (k->ready) k->ready->ok = 0;
    answer_save(c, id, v, newrec ? rec : NULL, dropped);
    sm_wipe(rec, sizeof rec);
}

/* ================= going back, moving, and the rest ================= */

/* the vault from before the conversion, with today's items in it when asked */
static void op_back(Chan *c, uint32_t id, Vault *v) {
    char rep[512], err[64];
    int fd = -1;
    if (rpc("{\"op\":\"read\",\"old\":true}", &fd, rep, sizeof rep, err, sizeof err)) { reply_err(c, id, err); return; }
    close(fd);
    if (rpc("{\"op\":\"back\"}", NULL, rep, sizeof rep, err, sizeof err)) { reply_err(c, id, err); return; }
    unlinkat(vault_dirfd, PENDING, 0);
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
    if (rpc("{\"op\":\"read\",\"old\":true}", &fd, rep, sizeof rep, err, sizeof err)) { reply_err(c, id, err); return -1; }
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
    *v = o;
    v->autolock_s = al;
    v->unlocked = v->exists = 1;
    v->last_use = mono();
    memset(&o, 0, sizeof o);
    int r = vault_save(v);
    unlinkat(vault_dirfd, PENDING, 0);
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
    char more[64];
    snprintf(more, sizeof more, ",\"kind\":\"%s\",\"before\":\"%s\"", kdbx ? "kdbx" : "lvault", leave ? "leave" : "drop");
    if (!ok) { char e2[64]; rpc_to("undo", to, NULL, NULL, rep, sizeof rep, e2, sizeof e2); reply_err(c, id, err); return; }
    if (rpc_to("use", to, more, NULL, rep, sizeof rep, err, sizeof err)) { reply_err(c, id, err); return; }
    int left = strstr(rep, "\"left\":true") != NULL;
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

/* {"op":"prepare","what":…,"to":n,…}: nothing is done; it answers what a conversion would find */
static void op_prepare(Chan *c, uint32_t id, const Vj *j, Vault *v) {
    static const char *const w[] = { "", "create", "convert", "open", "copy", "back", "renew", "rekey" };
    char what[16] = "";
    int k = 0;
    vj_getsbuf(j, 0, "what", what, sizeof what);
    for (int i = 1; i < 8; i++) if (!strcmp(what, w[i])) k = i;
    va_disarm();
    if (!k) { reply_ok(c, id); return; }                 /* "": the person cancelled */
    if (c->role != ROLE_APP && k != VA_NONE) { reply_err(c, id, "denied"); return; }
    if ((k == VA_CONVERT && (!v->unlocked || v->k)) || ((k == VA_RENEW || k == VA_REKEY || k == VA_BACK) && !vp_kdbx(v))) { reply_err(c, id, "locked"); return; }
    if (k == VA_OPEN && v->k && v->k->waiting) { reply_err(c, id, "waiting"); return; }
    if (vault_place_fd < 0) { reply_err(c, id, "no-place"); return; }
    arm = sm_alloc(sizeof *arm);
    if (!arm) { reply_err(c, id, "memory"); return; }
    arm->what = k;
    arm->at = mono();
    double to = vj_getn(j, 0, "to", 0);
    arm->to = to >= 1 && to < 4e9 ? (unsigned)to : 0;
    arm->leave = vj_getb(j, 0, "leave", 0);
    arm->names = vj_gets(j, 0, "names");
    arm->title = vj_gets(j, 0, "title");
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
    uint8_t comp[32];
    if (vp_source(v, &fd, &kdbx, err, sizeof err)) { reply_err(c, id, err); return; }
    uint8_t *b = read_all(fd, &n);
    close(fd);
    int r = -1;
    if (b && kdbx) { ways_of_file(b, n, &w, &old); tries_of(&t, &w, type, f, &main); r = open_with(&nd, b, n, &t, comp, &main, err, sizeof err); sm_wipe(&t, sizeof t); }
    free(b);
    if (r) { reply_err(c, id, err); return; }
    if (take_in(k, &nd, &k->base, &k->d)) { kdbxw_free(&nd); sm_wipe(comp, sizeof comp); reply_err(c, id, "memory"); return; }
    swap_doc(k, &nd);
    memcpy(k->key->comp, comp, 32);
    sm_wipe(comp, sizeof comp);
    if (main >= 0) k->main = main;
    if (k->ready) k->ready->ok = 0;
    k->otherkey = 0;
    va_disarm();
    ways_adopt(k);
    reload(v);
    r = kd_save(v);
    slots_now(v);
    if (r != VF_OK) reply_err(c, id, vf_strerror(r)); else reply_ok(c, id);
    vault_event("outside", V_MAIN);
}

int kd_unlock_armed(Chan *c, uint32_t id, Vault *v, int type, const VFactors *f) {
    if (v != &vaults[V_MAIN] || !v->unlocked) return 0;
    int a = va_armed();
    if (a == VA_BACK) { kd_back_with(c, id, v, type, f); return 1; }
    if (a == VA_REKEY && v->k) { rekey(c, id, v, type, f); return 1; }
    if (a == VA_OPEN) { vault_release(v); vault_event("locked", V_MAIN); }      /* another vault: the one open here is closed first */
    return 0;
}

int kd_handle(Chan *c, uint32_t id, const char *op, const Vj *j, VMsg *m, Vault *v) {
    (void)m;
    char rep[512], err[64];
    double to = vj_getn(j, 0, "to", 0);
    unsigned t = to >= 1 && to < 4e9 ? (unsigned)to : 0;
    Kd *k = v->k;
    if (v != &vaults[V_MAIN]) return 0;
    if (!strcmp(op, "prepare")) { op_prepare(c, id, j, v); return 1; }
    int mine = !strcmp(op, "place-move") || !strcmp(op, "place-back") || !strcmp(op, "old-delete") || !strcmp(op, "merge-list") || !strcmp(op, "merge-choose") ||
               !strcmp(op, "place-again") || !strcmp(op, "vault-kdf") || !strcmp(op, "place-accept");
    if (!mine) return 0;
    if (c->role != ROLE_APP) { reply_err(c, id, "denied"); return 1; }
    if (!v->unlocked) { reply_err(c, id, "locked"); return 1; }
    v->last_use = mono();
    if (!strcmp(op, "place-move")) op_move(c, id, v, t, vj_getb(j, 0, "leave", 0));
    else if (!strcmp(op, "old-delete")) {
        if (rpc("{\"op\":\"old-delete\"}", NULL, rep, sizeof rep, err, sizeof err)) reply_err(c, id, err); else reply_ok(c, id);
    } else if (!k) reply_err(c, id, "no-place");
    else if (!strcmp(op, "place-back")) op_back(c, id, v);
    else if (!strcmp(op, "place-again")) {               /* the file was deleted while it was open: the person says to write it again */
        int r = save_ex(v, 1);
        if (r != VF_OK || k->waiting) reply_err(c, id, r != VF_OK ? vf_strerror(r) : k->why); else reply_ok(c, id);
    } else if (!strcmp(op, "place-accept")) {            /* it has something a version after ours wrote, and saving loses it: the person's to say */
        if (k->ro && (!strcmp(k->why_ro, "newer") || !strcmp(k->why_ro, "lost-ref"))) { k->ro = 0; k->why_ro = NULL; ready_start(k); reply_ok(c, id); }
        else reply_err(c, id, "read-only");
    } else if (!strcmp(op, "vault-kdf")) {
        char l[16] = "";
        vj_getsbuf(j, 0, "level", l, sizeof l);
        if (k->ro || k->waiting) { reply_err(c, id, k->ro ? "read-only" : "waiting"); return 1; }
        KdbxKdf was = k->d.kdf;
        kdf_for(&k->d.kdf, !strcmp(l, "computers") ? 700 : 500, !strcmp(l, "computers") ? 256 : 64);
        sm_free(k->d.kdfx);
        k->d.kdfx = NULL;
        k->d.kdfxlen = 0;
        ready_join(k);
        if (k->ready) k->ready->ok = 0;
        int r = kd_save(v);
        if (r != VF_OK) { k->d.kdf = was; reply_err(c, id, vf_strerror(r)); } else reply_ok(c, id);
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
            vb_kb(&b, "mine", k->cf[i].mine);
            vb_close(&b, '}');
        }
        vb_close(&b, ']');
        vb_close(&b, '}');
        reply(c, id, &b);
    } else {                                             /* merge-choose {id, other}: the other version, or the other's deletion */
        char h[40] = "";
        uint8_t u[16];
        int at = -1, r = VF_OK;
        vj_getsbuf(j, 0, "id", h, sizeof h);
        if (!vault_hex(h, u, 16)) for (int i = 0; i < k->ncf; i++) if (!memcmp(k->cf[i].id, u, 16)) at = i;
        if (at < 0) { reply_err(c, id, "not-found"); return 1; }
        if (vj_getb(j, 0, "other", 0)) {
            if (k->ro) { reply_err(c, id, "read-only"); return 1; }
            if (k->cf[at].kind == KC_BOTH) r = kmap_swap(&k->d, u, now_s()) || reload(v) ? VF_ENOMEM : VF_OK;
            else { VEntry *e = vm_find(&v->m, h); if (e) { e->trash = e->modified = now_s(); v->m.dirty = 1; } }
            if (r == VF_OK) r = kd_save(v);
        }
        if (r != VF_OK) { reply_err(c, id, vf_strerror(r)); return 1; }
        memmove(k->cf + at, k->cf + at + 1, sizeof *k->cf * (size_t)(k->ncf - at - 1));
        k->ncf--;
        reply_ok(c, id);
        vault_event("changed", V_MAIN);
    }
    return 1;
}

void kd_status(VjB *b, Vault *v) {
    const char *w = v->k || v->placed || vault_place_fd >= 0 ? vp_where() : NULL;
    const Kd *k = v->k;
    vb_kb(b, "places", vault_place_fd >= 0);
    if (where_s[0]) { vb_key(b, "place"); vb_raw(b, where_s); }
    vb_ks(b, "format", w && strstr(w, "\"kind\":\"kdbx\"") ? "kdbx" : "lvault");
    if (!k) return;
    static const char *const mn[] = { "password", "passkey", "keyfile", "recovery" };
    vb_ks(b, "mainKey", mn[k->main]);
    if (k->ro) vb_ks(b, "readOnly", k->why_ro);
    if (k->waiting) vb_ks(b, "waiting", k->why);
    if (k->older) vb_kb(b, "older", 1);
    if (k->otherkey) vb_kb(b, "otherKey", 1);
    if (k->damaged) vb_kb(b, "damaged", 1);
    if (k->unmerged) vb_kb(b, "unmerged", 1);
    if (k->lost_ways) vb_kb(b, "waysLost", 1);
    if (k->mail_bad) vb_kb(b, "mailkeysBad", 1);
    if (k->d.notes & KDBXW_WAS_V3) vb_kb(b, "wasV3", 1);
    if (k->ncf) vb_ki(b, "conflicts", k->ncf);
    vb_key(b, "kdf");
    vb_open(b, '{');
    vb_ks(b, "alg", k->d.kdf.alg == KDBX_KDF_AES ? "aes" : "argon2");
    vb_kn(b, "mib", (double)k->d.kdf.mem_kib / 1024);
    vb_kn(b, "passes", (double)k->d.kdf.iter);
    vb_close(b, '}');
}
