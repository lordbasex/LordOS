/* vmove.c — an item from one open vault to another: see vmove.h for the order of things. */
#include "vmove.h"
#include "kdbxmap.h"
#include "smem.h"
#include "vcrypto.h"
#include "vkdbx.h"
#include "monocypher.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define PIPE_MS 20000                   /* a pipe lord-server gave and nobody used */
#ifdef VAULT_PROBE
#define MOVE_MS 4000                    /* tests/vmove_e2e.c waits for it */
#else
#define MOVE_MS 60000                   /* a whole parcel, from the request on, whatever the other side does meanwhile */
#endif
#define PASS (1u << 20)                 /* of it at a time: the other channels are heard in between */
#define GIVEN_MS 600000                 /* what was given is known for this long */

#ifdef VAULT_PROBE
/* tests/vmove_e2e.c, never built into what is installed: this process dies at the step its folder's file "die" names, once */
static void die_at(const char *w) {
    char b[32] = "";
    int fd = openat(vault_dirfd, "die", O_RDONLY | O_CLOEXEC);
    ssize_t n = fd >= 0 ? read(fd, b, sizeof b - 1) : 0;
    if (fd >= 0) close(fd);
    if (n > 0 && !strcmp(b, w)) { unlinkat(vault_dirfd, "die", 0); raise(SIGKILL); }
}
#define STEP(w) die_at(w)
#else
#define STEP(w) do { } while (0)
#endif

typedef uint8_t Id[16];
#define PARCEL_KDF (KdbxKdf){ KDBX_KDF_AES, 1, 0, 0 }
/* A parcel on its way, one each way at most. The pipe is one more descriptor of the main loop's, so a lock, from whoever it comes, is
 * heard at once: it ends the transfer (vmove_forget). The channel that asked is known by its serial: it may be gone by then. */
typedef struct {
    char again[40];                     /* taking a copy: the same in every try of the same press (new_id) */
    unsigned gen;                       /* the vault it was asked of: another one opened in its place isn't it (Vault.gen) */
    int part;                           /* taking a copy: also without what this vault can't hold */
    int on, fd, copy, cnt, stage;       /* stage: the head, the rest */
    unsigned n, serial;
    uint32_t rid;
    double end;                         /* the whole of it: a side that says a little now and then doesn't make it longer */
    uint8_t *head, *b;                  /* smem: the key and the length, and the parcel */
    size_t bn, at;
    Id *id, *sum;                       /* giving: what is in it */
} Move;
static Move mv[2] = { { .fd = -1 }, { .fd = -1 } };          /* give, take */
static struct { unsigned n; int fd; double at; } ends[2] = { { 0, -1, 0 }, { 0, -1, 0 } };        /* give, take */
static struct { unsigned n, gen; int cnt; double at; uint8_t *key; Id *id, *sum; } given;              /* key: smem */

static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
static int64_t now_s(void) { return (int64_t)time(NULL); }
static void hexs(const uint8_t b[16], char o[33]) { for (int i = 0; i < 16; i++) snprintf(o + 2 * i, 3, "%02x", b[i]); }

static void end_close(int i) { if (ends[i].fd >= 0) close(ends[i].fd); ends[i].fd = -1; ends[i].n = 0; }
static void mv_free(int i) {
    Move *x = &mv[i];
    if (x->fd >= 0) close(x->fd);
    sm_free(x->head); sm_free(x->b);
    free(x->id); free(x->sum);
    memset(x, 0, sizeof *x);
    x->fd = -1;
}
static void mv_end(int i, const char *why) {                 /* not done */
    if (!mv[i].on) return;
    Chan *c = vault_chan_by_serial(mv[i].serial);
    uint32_t rid = mv[i].rid;
    mv_free(i);
    if (c) reply_err(c, rid, why);
}
static void given_drop(void) { sm_free(given.key); free(given.id); free(given.sum); memset(&given, 0, sizeof given); }
void vmove_forget(void) { mv_end(0, "locked"); mv_end(1, "locked"); end_close(0); end_close(1); given_drop(); }
void vmove_tick(void) {
    for (int i = 0; i < 2; i++) if (mv[i].on && (mono() > mv[i].end || !vault_chan_by_serial(mv[i].serial))) mv_end(i, "pipe");
    for (int i = 0; i < 2; i++) if (ends[i].fd >= 0 && mono() - ends[i].at > PIPE_MS) end_close(i);
    if (given.n && mono() - given.at > GIVEN_MS) given_drop();
}

void vmove_pipe(const Vj *j, VMsg *m) {
    char e[8] = "";
    vj_getsbuf(j, 0, "end", e, sizeof e);
    double n = vj_getn(j, 0, "n", 0);
    int i = !strcmp(e, "give") ? 0 : !strcmp(e, "take") ? 1 : -1;
    if (i < 0 || m->nfds < 1 || n < 1 || n > 0x7fffffff) return;
    end_close(i);
    ends[i].fd = m->fds[0];
    m->fds[0] = -1;
    ends[i].n = (unsigned)n;
    ends[i].at = mono();
}
static int end_take(int i, unsigned n, const Vault *v) {
    /* the pipe comes by lord-server's channel and the request by Passwords': it was sent before, and can be read after */
    if (n && ends[i].n != n) vault_hear_system();
    if (!n || ends[i].n != n || !v->unlocked) return -1;
    int fd = ends[i].fd;
    ends[i].fd = -1;
    ends[i].n = 0;
    return fd;
}

/* ---- the pipe: nothing here waits ---- */

static void give_done(Move *x);
static void take_done(Move *x);

#ifdef VAULT_PROBE
/* the other side as nobody would want it (a file "slow" in its folder): one byte at a time, or half of it and no more */
static int slow(size_t at, size_t n) {
    char b[8] = "";
    int fd = openat(vault_dirfd, "slow", O_RDONLY | O_CLOEXEC);
    ssize_t r = fd >= 0 ? read(fd, b, sizeof b - 1) : 0;
    if (fd >= 0) close(fd);
    if (r <= 0) return 0;
    usleep(20000);
    return b[0] == 'h' ? (at >= n / 2 ? -1 : 0) : 1;
}
#else
#define slow(at, n) 0
#endif

/* what can be done now. 1: whole; 0: more later; -1 the other side is gone */
static int mv_step(int i) {
    Move *x = &mv[i];
    for (size_t moved = 0; moved < PASS;) {
        uint8_t *b = x->stage ? x->b : x->head;
        size_t n = x->stage ? x->bn : 40;
        if (x->at == n) {
            if (x->stage) return 1;
            x->stage = 1;
            x->at = 0;
            if (i) {                                         /* taking: how much comes */
                x->bn = 0;
                for (int k = 7; k >= 0; k--) x->bn = x->bn << 8 | x->head[32 + k];
                if (x->bn < 64 || x->bn > VMOVE_BYTES || !(x->b = sm_alloc(x->bn))) return -2;
            }
            continue;
        }
        size_t k = n - x->at < 65536 ? n - x->at : 65536;
        int sl = x->stage ? slow(x->at, n) : 0;
        if (sl < 0) return 0;
        if (sl) k = 1;
        ssize_t w = i ? read(x->fd, b + x->at, k) : write(x->fd, b + x->at, k);
        if (w > 0) { x->at += (size_t)w; moved += (size_t)w; STEP(i ? "taking" : "giving"); if (sl) return 0; }
        else if (!w || (errno != EINTR && errno != EAGAIN)) return -1;                /* it ended before what it said */
        else if (errno == EAGAIN) return 0;
    }
    return 0;
}
static void mv_go(int i) {
    int r = mv_step(i);
    if (!r) return;
    if (r < 0) { mv_end(i, r == -2 ? (mv[i].bn > VMOVE_BYTES ? "too-big" : mv[i].bn < 64 ? "corrupt" : "memory") : "pipe"); return; }
    Move x = mv[i];                                          /* the descriptor goes first: the other side sees the end */
    close(x.fd);
    x.fd = -1;
    memset(&mv[i], 0, sizeof mv[i]);
    mv[i].fd = -1;
    if (i) take_done(&x); else give_done(&x);
    sm_free(x.head); sm_free(x.b);
    free(x.id); free(x.sum);
}
static void mv_start(int i, Chan *c, uint32_t rid, Move *x) {
    x->on = 1;
    x->serial = c->serial;
    x->gen = vaults[V_MAIN].gen;
    x->rid = rid;
    x->end = mono() + MOVE_MS;
    mv[i] = *x;
    mv_go(i);
}
int vmove_fds(struct pollfd pf[2]) {
    int n = 0;
    for (int i = 0; i < 2; i++) if (mv[i].on) pf[n++] = (struct pollfd){ mv[i].fd, i ? POLLIN : POLLOUT, 0 };
    return n;
}
void vmove_ready(const struct pollfd *pf, int n) {
    for (int k = 0; k < n; k++) for (int i = 0; i < 2; i++) if (mv[i].on && mv[i].fd == pf[k].fd && pf[k].revents) { mv_go(i); break; }
    vmove_tick();
}

/* ---- the parcel ---- */

static const uint8_t *of_doc(void *ctx, const VAtt *a, size_t *len, void **drop) {
    const KdbxDoc *d = ctx;
    int b = kmap_bin(a);
    (void)drop;
    if (b < 0 || b >= d->nbins) return NULL;
    *len = d->bins[b].len;
    return d->bins[b].data ? d->bins[b].data : (const uint8_t *)"";
}
/* all of an item of that document, its model beside: what says that two of them are the same */
static int sum_doc(const uint8_t key[32], const KdbxDoc *d, const VEntry *e, Id out) {
    Id id, rest;
    return vault_hex(e->id, id, 16) || kmap_rest(d, id, rest, NULL) || kmap_sum(key, e, rest, of_doc, (void *)d, out) ? -1 : 0;
}
static const uint8_t *of_vault(void *ctx, const VAtt *a, size_t *len, void **drop) { return *drop = vault_att_plain(ctx, a, len); }

/* what goes with a safe or with Mail isn't the person's to move, and a sealed one isn't even there (vmodel.h) */
static const VEntry *may_go(const Vault *v, const Id id, const char **why) {
    char h[33];
    hexs(id, h);
    const VEntry *e = vm_find(&v->m, h);
    if (!e || e->sealed || e->trash) { *why = "not-found"; return NULL; }
    if (e->mailkey || (e->cat && !strcmp(e->cat, "safe"))) { *why = "stays"; return NULL; }
    return e;
}

/* these items of the open vault as a document, and what each one holds. err: "not-found", "stays", "memory", "different" */
static int pack(Vault *v, const Id *id, int n, const uint8_t key[32], KdbxDoc *d, Id *sum, const char **err) {
    VModel m, was;
    memset(d, 0, sizeof *d);
    for (int i = 0; i < n; i++) if (!may_go(v, id[i], err)) return -1;
    *err = "memory";
    if (kdbxw_new(d, "-", now_s())) return -1;
    d->kdf = PARCEL_KDF;                                     /* its key is 32 random bytes: there is nothing to guess slowly */
    memset(&was, 0, sizeof was);
    int bad = 0;
    if (v->k) bad = kmap_bring(d, kd_doc(v), id, id, n, 1, now_s());
    else {                                                   /* an .lvault: as when it is converted (vkdbx.c kd_create) */
        vm_init(&was);
        was.meta = sm_strdup("{}");
        was.tags = sm_strdup("[]");
        was.cats = sm_strdup(v->m.cats ? v->m.cats : "[]");
        bad = !was.meta || !was.tags || !was.cats;
        for (int i = 0; i < n && !bad; i++) { VEntry *e = vm_copy(may_go(v, id[i], err)); bad = !e || vm_put(&was, e); }
        *err = "memory";
        int fits = bad ? -1 : kmap_fit(&was);
        bad = fits < 0;
        for (int i = 0; i < was.n && !bad; i++) for (int a = 0; a < was.e[i]->natt && !bad; a++) {
            size_t len = 0;
            uint8_t *p = vault_att_plain(v, &was.e[i]->att[a], &len);
            int bin = p ? kdbxw_bin(d, p, len, 1) : -1;
            if (bin >= 0) kmap_set_bin(&was.e[i]->att[a], was.e[i]->id, p, len, bin); else bad = 1;
            sm_free(p);
        }
        bad = bad || kmap_store(d, &was, now_s());
    }
    if (!bad && !(bad = kmap_load(&m, d))) {
        if (!v->k && !kmap_same(&was, of_doc, d, &m, of_doc, d, NULL, 0)) { bad = 1; *err = "different"; }
        for (int i = 0; i < n && !bad; i++) {
            char h[33];
            hexs(id[i], h);
            const VEntry *e = vm_find(&m, h);
            if (!e) { bad = 1; *err = "different"; } else bad = sum_doc(key, d, e, sum[i]);
        }
        vm_free(&m);
    }
    vm_free(&was);
    if (bad) { kdbxw_free(d); memset(d, 0, sizeof *d); }
    return bad ? -1 : 0;
}

/* the ids of the request, each once. how many, or -1 */
static int ids_of(const Vj *j, const char *key, Id **out) {
    int t = vj_get(j, 0, key), n = vj_type(j, t) == VJ_ARR ? j->t[t].count : 0, got = 0;
    if (n < 1 || n > VMOVE_ITEMS || !(*out = calloc((size_t)n, sizeof **out))) return -1;
    for (int i = 0, q = t + 1; i < n; i++, q = j->t[q].next) {
        char h[40];
        vj_strbuf(j, q, h, sizeof h);
        int bad = vj_type(j, q) != VJ_STR || strlen(h) != 32 || vault_hex(h, (*out)[got], 16);
        for (int k = 0; k < got && !bad; k++) bad = !memcmp((*out)[k], (*out)[got], 16);
        if (bad) { free(*out); *out = NULL; return -1; }
        got++;
    }
    return got;
}

/* Other items take a field from one of these by its UUID, or one of these from another: that is lost with the change of file, so it is said before, and
 * nothing is given until the person says so ("refs":true). 1: it was answered */
static int refs_said(Chan *c, uint32_t rid, Vault *v, const Move *x) {
    Id by[20];
    int has = 0, n = kmap_refs(kd_doc(v), (const Id *)x->id, x->cnt, by, 20, &has);
    if (n < 0) { reply_err(c, rid, "memory"); return 1; }
    if (x->copy) n = 0;                                      /* the one they look for stays */
    if (!n && !has) return 0;
    VjB r;
    vb_init(&r);
    vb_open(&r, '{');
    vb_ks(&r, "error", "refs");
    vb_ki(&r, "count", n);
    vb_ki(&r, "has", has);
    vb_key(&r, "by");
    vb_open(&r, '[');
    for (int i = 0; i < n && i < 20; i++) { char h[33]; hexs(by[i], h); vb_sep(&r); vb_str(&r, h); }
    vb_close(&r, ']');
    vb_close(&r, '}');
    reply(c, rid, &r);
    return 1;
}
static void op_give(Chan *c, uint32_t rid, const Vj *j, Vault *v) {
    mv_end(0, "pipe");                                       /* one asked for before: this one is what the person wants now */
    Move x = { .n = (unsigned)vj_getn(j, 0, "n", 0), .copy = vj_getb(j, 0, "copy", 0) };
    x.fd = end_take(0, x.n, v);
    const char *why = "bad-request";
    KdbxDoc d;
    char err[64];
    x.head = sm_alloc(40);
    x.cnt = x.fd >= 0 ? ids_of(j, "ids", &x.id) : -1;
    if (x.cnt > 0 && !x.copy && kd_fixed(v)) { why = "read-only"; x.cnt = -1; }
    if (x.cnt > 0 && v->k && !vj_getb(j, 0, "refs", 0) && refs_said(c, rid, v, &x)) { close(x.fd); sm_free(x.head); free(x.id); return; }
    if (x.cnt > 0 && (!(x.sum = calloc((size_t)x.cnt, sizeof *x.sum)) || !x.head || vc_random(x.head, 32))) { why = "memory"; x.cnt = -1; }
    if (x.cnt > 0 && !pack(v, x.id, x.cnt, x.head, &d, x.sum, &why)) {
        why = "memory";
        if (!kdbxw_write(&d, x.head, &x.b, &x.bn, err, sizeof err)) {
            why = x.bn > VMOVE_BYTES ? "too-big" : NULL;
            for (int i = 0; i < 8; i++) x.head[32 + i] = (uint8_t)((uint64_t)x.bn >> (8 * i));
        } else if (!strcmp(err, "too-big")) why = "too-big";
        kdbxw_free(&d);
    }
    if (!why) { mv_start(0, c, rid, &x); return; }
    if (x.fd >= 0) close(x.fd);
    sm_free(x.head); sm_free(x.b); free(x.id); free(x.sum);
    reply_err(c, rid, why);
}
static void give_done(Move *x) {
    Chan *c = vault_chan_by_serial(x->serial);
    if (!c) return;
    if (x->gen != vaults[V_MAIN].gen) { reply_err(c, x->rid, "locked"); return; }
    uint8_t *key = sm_alloc(32);
    if (!key) { reply_err(c, x->rid, "memory"); return; }    /* it isn't taken away from here without that */
    memcpy(key, x->head, 32);
    given_drop();
    given.n = x->n; given.gen = x->gen; given.cnt = x->cnt; given.at = mono(); given.key = key; given.id = x->id; given.sum = x->sum;
    x->id = x->sum = NULL;
    VjB r;
    vb_init(&r);
    vb_open(&r, '{');
    vb_kb(&r, "ok", 1);
    vb_ki(&r, "count", x->cnt);
    vb_close(&r, '}');
    reply(c, x->rid, &r);
}

/* ---- what arrives ---- */

/* the id it gets here: the same one each time the same thing is moved here, so that a move that was cut and is asked for again finds
 * it. A copy, a new one for each press, and the same one if that press is tried again. turn: the ones before were deleted here for good. -1: no random
 * bytes for it */
static int new_id(const char *into, const Id from, const uint8_t what[16], int copy, const char *again, unsigned turn, Id out) {
    if (copy && !again[0]) return vc_random(out, 16);
    const char *of = copy ? "LordOS: an item that was copied" : "LordOS: an item that was moved";
    crypto_blake2b_ctx h;
    crypto_blake2b_keyed_init(&h, 16, (const uint8_t *)of, strlen(of));
    crypto_blake2b_update(&h, (const uint8_t *)into, strlen(into));
    crypto_blake2b_update(&h, from, 16);
    crypto_blake2b_update(&h, what, 16);
    if (copy) crypto_blake2b_update(&h, (const uint8_t *)again, strlen(again));
    if (turn) crypto_blake2b_update(&h, (const uint8_t *)&turn, sizeof turn);
    crypto_blake2b_final(&h, out);
    return 0;
}

/* the category an item of the parcel gets in an .lvault: kmap_bring's rule (kdbxmap.c cat_like) */
static char *cat_here(const char *cats, const char *parcel, const char *id) {
    Vj j;
    char name[256] = "", q[256], got[80] = "";
    for (int turn = 0; turn < 2; turn++) {
        const char *s = turn ? cats : parcel;
        if (!s || vj_parse(&j, s, strlen(s))) return sm_strdup("general");
        int own = 0;
        for (int i = 0, t = 1; vj_type(&j, 0) == VJ_ARR && i < j.t[0].count; i++, t = j.t[t].next) {
            if (vj_type(&j, t) != VJ_OBJ) continue;
            vj_getsbuf(&j, t, "id", q, sizeof q);
            if (!turn && !strcmp(q, id)) { own = 1; vj_getsbuf(&j, t, "name", name, sizeof name); }
            if (turn) { char n[256]; vj_getsbuf(&j, t, "name", n, sizeof n); if (!got[0] && !strcmp(n, name)) snprintf(got, sizeof got, "%.79s", q); }
        }
        vj_free(&j);
        if (!turn && !own) return sm_strdup(id);             /* one everybody has */
    }
    return sm_strdup(got[0] ? got : "general");
}

/* An .lvault with an item over these isn't opened again (vmodel.c: load_fields, load_tags; vault_att_add): neither that item nor any
 * other of that vault (vault_save looks too) */
static int lv_fits(const VEntry *e) { return e->nf <= 512 && e->ntags <= 128 && e->natt <= 64; }
/* into the open .lvault, not saved yet */
static int lv_bring(Vault *v, KdbxDoc *d, const VModel *m, const Id *id, const Id *as, int n) {
    for (int i = 0; i < n; i++) {
        char h[33];
        hexs(id[i], h);
        const VEntry *e = vm_find(m, h);
        VEntry *c = e ? vm_copy(e) : NULL;
        if (!c) return -1;
        int64_t mod = c->modified;
        for (int a = 0; a < c->natt; a++) { sm_free(c->att[a].name); sm_free(c->att[a].mime); }
        c->natt = 0;
        hexs(as[i], c->id);
        sm_free(c->cat);
        if (!(c->cat = cat_here(v->m.cats, m->cats, e->cat))) { vm_entry_free(c); return -1; }
        if (vm_put(&v->m, c)) return -1;
        for (int a = 0; a < e->natt; a++) {
            size_t len = 0;
            void *drop = NULL;
            const uint8_t *p = of_doc(d, &e->att[a], &len, &drop);
            if (!p || vault_att_add(v, c, e->att[a].name, e->att[a].mime, p, len)) return -1;
        }
        c->modified = mod;
        vm_refresh(c);
    }
    v->m.dirty = 1;
    return 0;
}

/* The items as they are on the disk now, each one's sum with that key. 0 only if every one of them is there, and not in the Trash (1): what the
 * save joined may have deleted it, and the vault it comes from keeps its own */
static int on_disk(Vault *v, const Id *as, int n, const uint8_t key[32], Id *sum) {
    VModel m;
    int bad = -1;
    char h[33];
    if (v->k) {
        if (!kd_in_place(v) || kmap_load(&m, kd_doc(v))) return -1;
        bad = 0;
        for (int i = 0; i < n && !bad; i++) { hexs(as[i], h); const VEntry *e = vm_find(&m, h); bad = !e || sum_doc(key, kd_doc(v), e, sum[i]) ? -1 : e->trash != 0; }
        vm_free(&m);
        return bad;
    }
    int fd = v->placed ? vp_peek() : openat(vault_dirfd, v->file, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    size_t len = 0, pn = 0;
    uint8_t *f = fd >= 0 ? vault_read_fd(fd, vf_max_read, &len) : NULL, *plain = NULL;
    Vault d;
    memset(&d, 0, sizeof d);
    d.fd = fd;
    d.vk = v->vk;
    if (f && vf_parse(f, len, &d.h) == VF_OK) {
        if (vf_read_body(f, len, &d.h, v->vk, &plain, &pn) == VF_OK && !vm_load(&m, (const char *)plain, pn)) {
            bad = 0;
            for (int i = 0; i < n && !bad; i++) { hexs(as[i], h); const VEntry *e = vm_find(&m, h); bad = !e || kmap_sum(key, e, NULL, of_vault, &d, sum[i]) ? -1 : e->trash != 0; }
            vm_free(&m);
        }
        sm_free(plain);
        vf_header_free(&d.h);
    }
    sm_free(f);
    if (fd >= 0) close(fd);
    return bad;
}

/* The parcel's header is only what pack writes: its key is random, so its derivation is one round, and a header that asks for another
 * (hours of it, or gigabytes) isn't from here. Compared with one made now, but for what is random in it: the seed, the salt, the IV. */
static size_t field_at(const uint8_t *b, size_t n, size_t at, uint8_t *id, size_t *len) {
    if (at + 5 > n) return 0;
    *id = b[at];
    *len = (size_t)b[at + 1] | (size_t)b[at + 2] << 8 | (size_t)b[at + 3] << 16 | (size_t)b[at + 4] << 24;
    return *len <= n - at - 5 ? at + 5 : 0;
}
static int as_packed(const uint8_t *b, size_t n) {
    static const uint8_t key[32];
    static uint8_t ours[1024];
    static size_t on;
    if (!on) {
        KdbxDoc d;
        uint8_t *w = NULL;
        size_t wn = 0;
        char err[64];
        if (kdbxw_new(&d, "-", now_s())) return 0;
        d.kdf = PARCEL_KDF;
        int bad = kdbxw_write(&d, key, &w, &wn, err, sizeof err) || wn < 12;
        kdbxw_free(&d);
        if (!bad) { on = wn < sizeof ours ? wn : sizeof ours; memcpy(ours, w, on); }
        sm_free(w);
        if (!on) return 0;
    }
    if (n < 12 || memcmp(b, ours, 12)) return 0;
    for (size_t at = 12;;) {
        uint8_t i1, i2;
        size_t l1, l2, p1 = field_at(b, n, at, &i1, &l1), p2 = field_at(ours, on, at, &i2, &l2);
        if (!p1 || !p2 || i1 != i2 || l1 != l2) return 0;
        const uint8_t *x = b + p1, *y = ours + p2;
        if (i1 == 11) {                                      /* the derivation: all but its salt, "S", 32 bytes */
            size_t s = 0;
            while (s + 42 <= l1 && memcmp(y + s, "\x42\x01\0\0\0S\x20\0\0\0", 10)) s++;
            if (s + 42 > l1 || memcmp(x, y, s + 10) || memcmp(x + s + 42, y + s + 42, l1 - s - 42)) return 0;
        } else if (i1 != 4 && i1 != 7 && memcmp(x, y, l1)) return 0;
        if (!i1) return 1;
        at = p1 + l1;
    }
}

static void op_take(Chan *c, uint32_t rid, const Vj *j, Vault *v) {
    mv_end(1, "pipe");
    Move x = { .n = (unsigned)vj_getn(j, 0, "n", 0), .copy = vj_getb(j, 0, "copy", 0) };
    if (x.copy) vj_getsbuf(j, 0, "again", x.again, sizeof x.again);
    x.part = x.copy && vj_getb(j, 0, "part", 0);
    x.fd = end_take(1, x.n, v);
    const char *why = x.fd < 0 ? "bad-request" : kd_fixed(v) ? "read-only" : (x.head = sm_alloc(40)) ? NULL : "memory";
    if (!why) { mv_start(1, c, rid, &x); return; }
    if (x.fd >= 0) close(x.fd);
    reply_err(c, rid, why);
}
/* it is all here, and the vault is open: a lock would have ended it */
static void take_done(Move *x) {
    static const uint8_t nokey[32];
    Vault *v = &vaults[V_MAIN];
    Chan *c = vault_chan_by_serial(x->serial);
    uint32_t rid = x->rid;
    uint8_t *head = x->head;
    int copy = x->copy, cnt = 0, saved = 0, opened = 0, loaded = 0;
    const char *why = NULL;
    char err[64], into[33];
    KdbxDoc d;
    VModel m;
    Id *from = NULL, *as = NULL, *sum = NULL, *nf = NULL, *na = NULL, *want = NULL;
    int nn = 0;
    unsigned lost = 0;
    if (!c) return;                                          /* nobody would hear that it is here */
    if (!v->unlocked || x->gen != v->gen) why = "locked";
    else if (kd_fixed(v)) why = "read-only";                 /* another program changed it meanwhile */
    else if (!as_packed(x->b, x->bn)) why = "corrupt";
    else if (kdbxw_open(&d, x->b, x->bn, head, err, sizeof err)) why = "corrupt";
    else opened = 1;
    sm_free(x->b);
    x->b = NULL;
    if (!why && kmap_load(&m, &d)) why = "memory";
    else if (!why) loaded = 1;
    if (!why && (m.n < 1 || m.n > VMOVE_ITEMS)) why = "corrupt";
    if (!why) {
        size_t z = (size_t)m.n;
        from = calloc(z, 16); as = calloc(z, 16); sum = calloc(z, 16); nf = calloc(z, 16); na = calloc(z, 16); want = calloc(z, 16);
        if (!want || !from || !as || !sum || !nf || !na) why = "memory";
        if (v->k) kd_id(v, into); else hexs(v->h.vault_id, into);
    }
    for (int i = 0; !why && i < m.n; i++) {
        const VEntry *e = m.e[i];
        char h[33];
        Id what, here, rest;
        const uint8_t *left = rest;
        unsigned w = 0;
        if (e->mailkey || e->sealed || e->trash || !e->cat || !strcmp(e->cat, "safe")) { why = "stays"; break; }      /* the other side doesn't send them; one that lies might */
        if (vault_hex(e->id, from[i], 16) || kmap_rest(&d, from[i], rest, &w)) { why = "corrupt"; break; }
        if (!v->k) { lost |= w; if (w && x->part) left = NULL; }        /* an .lvault has no place for that: nothing is saved, and it is said */
        if (kmap_sum(nokey, e, left, of_doc, &d, what) || kmap_sum(head, e, left, of_doc, &d, want[i])) { why = "corrupt"; break; }
        /* never the id of one that was deleted for good: another program, or another computer, would take this one away too */
        const VEntry *have = NULL;
        unsigned turn = 0;
        do {
            if (new_id(into, from[i], what, copy, x->again, turn, as[i])) { why = "random"; break; }
            hexs(as[i], h);
            have = vm_find(&v->m, h);
        } while (!have && v->k && kmap_buried(kd_doc(v), as[i]) && ++turn < 1000);
        if (!why && turn == 1000) why = "corrupt";
        if (why) break;
        if (have && !have->trash && !(v->k ? sum_doc(nokey, kd_doc(v), have, here) : kmap_sum(nokey, have, NULL, of_vault, v, here)) && !memcmp(here, what, 16)) { cnt++; continue; }    /* it had arrived */
        /* it had, and was changed since: both. Never with the id of the one that is here: it would be brought over it */
        if ((have || (v->k && kdbxw_find(kd_doc(v), "Entry", as[i]))) && vc_random(as[i], 16)) { why = "random"; break; }
        memcpy(nf[nn], from[i], 16);
        memcpy(na[nn++], as[i], 16);
        cnt++;
    }
    if (!why && lost && !x->part) why = "part";
    if (!why && !v->k) {
        uint64_t more = 0;
        for (int i = 0; i < m.n; i++) { if (!lv_fits(m.e[i])) why = "too-big"; for (int a = 0; a < m.e[i]->natt; a++) more += m.e[i]->att[a].size; }
        if (more && !vault_room(v, more)) why = "too-big";
    }
    STEP("taken");
    if (!why && nn) {
        int bad = v->k ? kd_bring(v, &d, (const uint8_t (*)[16])nf, (const uint8_t (*)[16])na, nn) : lv_bring(v, &d, &m, nf, na, nn);
        if (bad) why = "memory";
        STEP("before-save");
        int r = why ? VF_OK : vault_save(v);
        if (r != VF_OK) why = vf_strerror(r);
        if (why) {                                           /* not here at all: it is still in the other */
            for (int i = 0; i < nn; i++) { char h[33]; hexs(na[i], h); vm_remove(&v->m, h); }
            if (v->k && !bad) kd_unbring(v, (const uint8_t (*)[16])na, nn);
        }
    } else if (!why && kd_waits(v)) vault_save(v);           /* it had arrived, and was waiting for the file */
    STEP("saved");
    if (!why) {
        int r = kd_waits(v) ? -1 : on_disk(v, as, cnt, head, sum);
        saved = !r;
        if (r > 0) why = "different";
    }
    /* what is on the disk has all that came, or nothing is said to be here: neither goes from there, nor is a copy said to be made */
    if (saved) for (int i = 0; i < cnt; i++) if (memcmp(sum[i], want[i], 16)) why = "different";
    STEP("read-back");
    if (!why) {
        VjB r;
        vb_init(&r);
        vb_open(&r, '{');
        vb_kb(&r, "ok", 1);
        vb_kb(&r, "saved", saved);
        vb_key(&r, "items");
        vb_open(&r, '[');
        for (int i = 0; i < cnt; i++) {
            char h[33];
            vb_sep(&r);
            vb_open(&r, '{');
            hexs(from[i], h); vb_ks(&r, "from", h);
            hexs(as[i], h); vb_ks(&r, "id", h);
            if (saved) { hexs(sum[i], h); vb_ks(&r, "sum", h); }
            vb_close(&r, '}');
        }
        vb_close(&r, ']');
        vb_close(&r, '}');
        reply(c, rid, &r);
        vault_event("changed", V_MAIN);
    } else if (!strcmp(why, "part")) {
        static const struct { unsigned bit; const char *name; } W[] = { { KMAP_PASSKEY, "passkey" }, { KMAP_FIELDS, "fields" }, { KMAP_ICON, "icon" }, { KMAP_EXPIRES, "expires" }, { KMAP_PAST, "past" }, { KMAP_OTHER, "other" } };
        VjB r;
        vb_init(&r);
        vb_open(&r, '{');
        vb_ks(&r, "error", why);
        vb_key(&r, "what");
        vb_open(&r, '[');
        for (size_t i = 0; i < sizeof W / sizeof *W; i++) if (lost & W[i].bit) { vb_sep(&r); vb_str(&r, W[i].name); }
        vb_close(&r, ']');
        vb_close(&r, '}');
        reply(c, rid, &r);
    } else reply_err(c, rid, why);
    if (loaded) vm_free(&m);
    if (opened) kdbxw_free(&d);
    free(from); free(as); free(sum); free(nf); free(na); free(want);
}

/* ---- what the other has on its disk goes from here ---- */

static void op_drop(Chan *c, uint32_t rid, const Vj *j, Vault *v) {
    unsigned n = (unsigned)vj_getn(j, 0, "n", 0);
    int t = vj_get(j, 0, "items"), cnt = vj_type(j, t) == VJ_ARR ? j->t[t].count : 0, go = 0, gone = 0;
    if (!n || given.n != n || given.gen != v->gen || cnt < 1 || cnt > given.cnt) { reply_err(c, rid, "bad-request"); return; }
    if (kd_fixed(v)) { reply_err(c, rid, "read-only"); return; }
    Id *id = calloc((size_t)cnt, 16);
    for (int i = 0, q = t + 1; id && i < cnt; i++, q = j->t[q].next) {
        char h[40] = "", s[40] = "";
        Id a, b, now;
        if (vj_type(j, q) != VJ_OBJ) continue;
        vj_getsbuf(j, q, "id", h, sizeof h);
        vj_getsbuf(j, q, "sum", s, sizeof s);
        if (strlen(h) != 32 || strlen(s) != 32 || vault_hex(h, a, 16) || vault_hex(s, b, 16)) continue;
        int k = 0;
        while (k < given.cnt && memcmp(given.id[k], a, 16)) k++;
        if (k == given.cnt || memcmp(given.sum[k], b, 16)) continue;       /* not what was given */
        KdbxDoc d;
        const char *why;
        if (pack(v, (const Id *)&a, 1, given.key, &d, &now, &why)) continue;
        kdbxw_free(&d);
        if (memcmp(now, b, 16)) continue;                    /* it changed since: the one of now stays */
        memcpy(id[go++], a, 16);
    }
    for (int i = 0; i < go; i++) { char h[33]; hexs(id[i], h); gone += !vm_remove(&v->m, h); }
    given_drop();
    free(id);
    STEP("dropped");
    int r = gone ? vault_save(v) : VF_OK;
    STEP("drop-saved");
    if (r != VF_OK) { reply_err(c, rid, vf_strerror(r)); return; }
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    vb_ki(&b, "gone", gone);
    vb_close(&b, '}');
    reply(c, rid, &b);
    if (gone) vault_event("changed", V_MAIN);
}

int vmove_handle(Chan *c, uint32_t id, const char *op, const Vj *j, Vault *v) {
    if (strncmp(op, "move-", 5) || v != &vaults[V_MAIN] || c->role != ROLE_APP) return 0;
    if (!strcmp(op, "move-give")) op_give(c, id, j, v);
    else if (!strcmp(op, "move-take")) op_take(c, id, j, v);
    else if (!strcmp(op, "move-drop")) op_drop(c, id, j, v);
    else return 0;
    return 1;
}
