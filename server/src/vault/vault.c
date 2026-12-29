/* vault.c — lord-vault: the passwords and keyring helper (see docs/PASSWORDS.md).
 *
 * lord-server (vclient.c) launches it from a fixed path (next to its own binary), without
 * arguments, with the control channel on fd 3. Before reading a single vault:
 *   - no core dumps or ptrace (PR_SET_DUMPABLE 0, RLIMIT_CORE 0), it dies with lord-server;
 *   - it receives the vaults folder (an fd) over the control channel and, if there is one, the
 *     socket already connected to the session's D-Bus bus; and confines itself with
 *     sandbox_apply_helper: no network, no new sockets, no exec, no files except that folder
 *     (and the fds passed to it later).
 * Decrypted data lives only in the secrets arena (smem.h: mlock, MADV_DONTDUMP, wiped on
 * lock). It serves several channels: the control one (lord-server) and those of the Passwords app.
 * Slow work that waits for a person (touching the FIDO2 key) runs in a separate thread; Argon2id
 * (≈0.5–1 s) runs in the loop, except a safe's, which has its own thread (safevault.c). */
#include "vault_int.h"
#include "vkdbx.h"
#include "vmove.h"
#include "kdbx.h"
#include "smem.h"
#include "vcrypto.h"
#include "vgen.h"
#include "totp.h"
#include "vimport.h"
#include "vstb.h"
#include "qr.h"
#include "ctap2.h"
#include "otpkey.h"
#include "safevault.h"
#include "../sec/sandbox.h"
#include "monocypher.h"

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdatomic.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#ifdef VAULT_PROBE
#include <spawn.h>
#include <sys/un.h>
#endif
#include <time.h>
#include <unistd.h>

#define CTL_FD 3
#define MAX_CHANS 8

extern const char _binary_words_txt_start[], _binary_words_txt_end[];
extern const char _binary_common_txt_start[], _binary_common_txt_end[];

Vault vaults[V_COUNT] = { { .file = "contrasenas.lvault", .fd = -1, .autolock_s = 300 }, { .file = "login.lvault", .fd = -1 } };
int vault_dirfd = -1;
static Chan chans[MAX_CHANS];
static int nchans;
static unsigned next_serial = 1;
static int fido_fd = -1;
int vault_other;                       /* vkdbx.h */

/* One lord-vault derives a key for a save at a time (docs/PASSWORDS-VAULTS.md 10): each takes hundreds of MiB, and several could start at once. An opening doesn't wait.
 * The turn is the kernel's lock on an empty file that nobody can write, open here on its own: when a process ends, its turn does.
 * One that keeps it is waited for 15 s and no more: a vault's process can't stop another's. And no more than what lord-server says
 * next, which may be a lock: the key is derived without the turn then, never left half done, since a change may be waiting to be
 * saved with it. The message is read by the main loop, as always, not here. */
static int turn_fd = -1;
static int turn_wait(void) {           /* 50 ms. 1: no longer */
    struct pollfd p = { CTL_FD, POLLIN, 0 };
    return poll(&p, 1, 50) > 0 || kdbx_hurry;
}
static void kdf_turn(int on) {
    static pthread_mutex_t tmu = PTHREAD_MUTEX_INITIALIZER;
    static int n;                      /* this process's threads at it: one turn for all of them */
    if (turn_fd < 0) return;
    pthread_mutex_lock(&tmu);
    if (!on) { if (!--n) flock(turn_fd, LOCK_UN); }
    else if (!n++) for (int i = 0; i < 300 && flock(turn_fd, LOCK_EX | LOCK_NB) && (errno == EWOULDBLOCK || errno == EINTR); i++) if (turn_wait()) break;
    pthread_mutex_unlock(&tmu);
}
static char fido_name[128];
static int debug;

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static int64_t now_s(void) { return (int64_t)time(NULL); }

/* ================= replies ================= */

static const VwAlloc smalloc = { sm_alloc, sm_realloc, sm_free };

void reply(Chan *c, uint32_t id, VjB *b) {
    if (b->oom) { vb_free(b); reply_err(c, id, "memory"); return; }
    vw_send(c->fd, VW_REP, id, b->p ? b->p : "{}", b->p ? b->n : 2, NULL, 0);
    vb_free(b);
}

void reply_err(Chan *c, uint32_t id, const char *code) {
    char buf[200];
    int n = snprintf(buf, sizeof buf, "{\"error\":\"%s\"}", code);
    vw_send(c->fd, VW_REP, id, buf, (size_t)n, NULL, 0);
}

void reply_ok(Chan *c, uint32_t id) { vw_send(c->fd, VW_REP, id, "{\"ok\":true}", 11, NULL, 0); }

void broadcast_event(const char *json) {
    for (int i = 0; i < nchans; i++) vw_send(chans[i].fd, VW_EVT, 0, json, strlen(json), NULL, 0);
}

/* an event with descriptors to lord-server's system channel only (Mail's key jobs, mailkeys.c) */
int system_event_fds(const char *json, const int *fds, int nfds) {
    return nchans > 0 && chans[0].role == ROLE_SYSTEM ? vw_send(chans[0].fd, VW_EVT, 0, json, strlen(json), fds, nfds) : -1;
}

/* the channel with that number (it may have gone away: NULL) */
Chan *vault_chan_by_serial(unsigned serial) {
    for (int i = 0; i < nchans && serial; i++) if (chans[i].serial == serial) return &chans[i];
    return NULL;
}

void vault_event(const char *ev, int v) {
    char b[96];
    snprintf(b, sizeof b, "{\"ev\":\"%s\",\"v\":\"%s\"}", ev, v == V_MAIN ? "main" : "login");
    broadcast_event(b);
}

/* ================= vaults ================= */

static uint8_t *read_fd_all(int fd, size_t max, size_t *len, int secure) {
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || (uint64_t)st.st_size > max) return NULL;
    size_t n = (size_t)st.st_size;
    uint8_t *b = secure ? sm_alloc(n + 1) : malloc(n + 1);
    if (!b) return NULL;
    size_t got = 0;
    while (got < n) {
        ssize_t r = pread(fd, b + got, n - got, (off_t)got);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        got += (size_t)r;
    }
    if (got != n) { if (secure) sm_free(b); else free(b); return NULL; }
    b[n] = 0;
    *len = n;
    return b;
}

uint8_t *vault_read_fd(int fd, size_t max, size_t *len) { return read_fd_all(fd, max, len, 1); }

static uint8_t *read_stream(int fd, size_t max, size_t *len) {
    /* an fd that may not be a regular file (a powerbox pipe): read up to the end */
    size_t cap = 65536, n = 0;
    uint8_t *b = sm_alloc(cap);
    if (!b) return NULL;
    for (;;) {
        if (n + 1 >= cap) {
            if (cap >= max) { sm_free(b); return NULL; }
            uint8_t *nb = sm_realloc(b, cap * 2);
            if (!nb) { sm_free(b); return NULL; }
            b = nb; cap *= 2;
        }
        ssize_t r = read(fd, b + n, cap - n - 1);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) { sm_free(b); return NULL; }
        if (r == 0) break;
        n += (size_t)r;
    }
    b[n] = 0;
    *len = n;
    return b;
}

/* reads the file header (without unlocking): exists (vault_int.h), slots */
void vault_probe(Vault *v) {
    if (v == &vaults[V_MAIN] && v->unlocked && v->k) return;      /* its slots are the open file's */
    vf_header_free(&v->h);
    memset(&v->h, 0, sizeof v->h);
    v->exists = v->placed = 0;                    /* where it is, asked again each time */
    if (v == &vaults[V_MAIN]) {
        if (vp_where()) { kd_probe(v); return; }
        if (vp_unknown) { v->exists = -1; return; }          /* where it is can't be known now: it isn't that there is none */
        if (vault_other) return;                             /* being added: it has no file yet, and no .lvault is ever its */
    }
    int fd = openat(vault_dirfd, v->file, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        /* nothing there. A link to a place that isn't there now (a disk not mounted) is a vault that can't be read */
        struct stat st;
        v->exists = errno == ENOENT && fstatat(vault_dirfd, v->file, &st, AT_SYMLINK_NOFOLLOW) && errno == ENOENT ? 0 : -1;
        return;
    }
    v->exists = -1;
    size_t len;
    uint8_t *d = read_fd_all(fd, vf_max_read, &len, 0);
    close(fd);
    if (!d) return;
    if (vf_parse(d, len, &v->h) == VF_OK) v->exists = 1;
    free(d);
}

void vault_release(Vault *v) {
    if (v == &vaults[V_MAIN]) vmove_forget();                /* locked, closed or changed for another: an item on its way isn't of the next one */
    v->gen++;
    kd_lock(v);
    vm_free(&v->m);
    sm_free(v->vk);
    v->vk = NULL;
    for (int i = 0; i < v->npend; i++) free(v->pend[i].cipher);
    free(v->pend);
    v->pend = NULL;
    v->npend = 0;
    if (v->fd >= 0) close(v->fd);
    v->fd = -1;
    v->unlocked = 0;
}

void vault_lock(Vault *v) {
    if (!v->unlocked) return;
    if (v == &vaults[V_MAIN]) va_disarm();
    vault_release(v);
    vault_event("locked", (int)(v - vaults));
    if (v == &vaults[V_LOGIN]) keyring_lock_changed();
}

const char *vault_slot_type(int t) {
    switch (t) {
    case VS_PASSWORD: return "password";
    case VS_KEYFILE: return "keyfile";
    case VS_PASSKEY: return "passkey";
    case VS_FIDO2: return "fido";
    case VS_RECOVERY: return "recovery";
    case VS_SESSION: return "session";
    case VS_BOTH: return "both";
    }
    return "?";
}

static int slot_type_of(const char *s) {
    if (!s) return 0;
    if (!strcmp(s, "password")) return VS_PASSWORD;
    if (!strcmp(s, "keyfile")) return VS_KEYFILE;
    if (!strcmp(s, "passkey")) return VS_PASSKEY;
    if (!strcmp(s, "fido")) return VS_FIDO2;
    if (!strcmp(s, "recovery")) return VS_RECOVERY;
    if (!strcmp(s, "session")) return VS_SESSION;
    if (!strcmp(s, "both")) return VS_BOTH;
    return 0;
}

/* unlocks with the factors; err receives the code for the interface */
int vault_unlock_with(Vault *v, int type, const VFactors *f, char *err, size_t errn) {
    if (v->unlocked) return 0;
    int fd = -1, kdbx = 0;
    if (vp_source(v, &fd, &kdbx, err, errn)) return -1;
    if (kdbx) {
        int r = kd_unlock(v, fd, type, f, err, errn);
        close(fd);
        if (!r) vault_event("unlocked", (int)(v - vaults));
        return r;
    }
    if (vault_other) { close(fd); snprintf(err, errn, "lvault-main"); return -1; }
    if (v == &vaults[V_MAIN] && v->placed && vp_swapped()) { close(fd); snprintf(err, errn, "corrupt"); return -1; }
    if (vault_load_lvault(v, fd, type, f, err, errn)) return -1;
    if (v == &vaults[V_MAIN] && vp_opened(v, err, errn)) { vault_release(v); return -1; }
    if (v == &vaults[V_MAIN]) vp_good(v);
    vault_event("unlocked", (int)(v - vaults));
    if (v == &vaults[V_LOGIN]) keyring_lock_changed();
    return 0;
}

/* an .lvault from its bytes: fd is taken, and stays open for its attachments */
int vault_load_lvault(Vault *v, int fd, int type, const VFactors *f, char *err, size_t errn) {
    size_t len;
    uint8_t *d = read_fd_all(fd, vf_max_read, &len, 0);
    if (!d) { close(fd); snprintf(err, errn, "io"); return -1; }
    VHeader h;
    int r = vf_parse(d, len, &h);
    if (r != VF_OK) { free(d); close(fd); snprintf(err, errn, "%s", vf_strerror(r)); return -1; }
    uint8_t *vk = sm_alloc(32);
    int slot = -1;
    double t0 = now_ms();
    r = vk ? vf_open_slot(&h, type, f, vk, &slot) : VF_ENOMEM;
    double kdf_ms = now_ms() - t0;
    if (r != VF_OK) {
        sm_free(vk); vf_header_free(&h); free(d); close(fd);
        snprintf(err, errn, "%s", r == VF_EBADKEY || r == VF_ENOSLOT ? "bad-key" : vf_strerror(r));
        return -1;
    }
    uint8_t *plain;
    size_t plen;
    r = vf_read_body(d, len, &h, vk, &plain, &plen);
    free(d);
    if (r != VF_OK) { sm_free(vk); vf_header_free(&h); close(fd); snprintf(err, errn, "%s", vf_strerror(r)); return -1; }
    VModel m;
    if (vm_load(&m, (const char *)plain, plen)) { sm_free(plain); sm_free(vk); vf_header_free(&h); close(fd); snprintf(err, errn, "corrupt"); return -1; }
    sm_free(plain);
    vf_header_free(&v->h);
    v->h = h;
    v->gen++;
    v->vk = vk;
    v->m = m;
    v->fd = fd;
    v->unlocked = 1;
    v->exists = 1;
    v->last_use = now_ms();
    if (v == &vaults[V_MAIN]) {
        /* the auto-lock comes from the vault's settings */
        Vj j;
        if (m.meta && !vj_parse(&j, m.meta, strlen(m.meta))) {
            v->autolock_s = (int)vj_getn(&j, 0, "autolock", 300);
            vj_free(&j);
        }
    }
    if (debug) fprintf(stderr, "lord-vault: %s abierta (ranura %d, %s, %.0f ms de KDF, %d entradas)\n",
                       v->file, slot, vault_slot_type(h.slots[slot].type), kdf_ms, m.n);
    return 0;
}

/* What the attachments of an .lvault add up to. more: some that are about to come. Over the limit, only if it isn't more than now: one
 * that is already over it can be made smaller */
static uint64_t atts_now(const Vault *v) { uint64_t s = 0; for (int i = 0; i < v->h.natts; i++) s += v->h.atts[i].len; return s; }
int vault_room(const Vault *v, uint64_t more) {
    uint64_t s = more;
    for (int i = 0; i < v->m.n; i++) for (int a = 0; a < v->m.e[i]->natt; a++) s += v->m.e[i]->att[a].size;
    return v->k || s <= vf_max_atts;
}
/* What is about to be written is read here first: a list of items that vm_load refuses would be a vault that doesn't open again */
static int reads_back(const char *plain, size_t n) {
    unsigned was = sm_failures();
    VModel m;
    if (vm_load(&m, plain, n)) return sm_failures() != was ? VF_ENOMEM : VF_ETOOBIG;
    vm_free(&m);
    return VF_OK;
}
int vault_save(Vault *v) {
    v->took = 0;
    if (!v->unlocked) return VF_EIO;
    if (v->k) return kd_save(v);
    size_t plen;
    char *plain = vm_dump(&v->m, &plen);
    if (!plain) return VF_ENOMEM;
    /* attachments: those of the entries; new (in memory) or from the current file */
    int total = 0;
    for (int i = 0; i < v->m.n; i++) total += v->m.e[i]->natt;
    VAttOut *outs = calloc((size_t)(total ? total : 1), sizeof *outs);
    int no = 0;
    for (int i = 0; outs && i < v->m.n; i++) {
        VEntry *e = v->m.e[i];
        for (int a = 0; a < e->natt; a++) {
            VAtt *at = &e->att[a];
            VAttOut *o = &outs[no];
            memcpy(o->id, at->id, 16);
            memcpy(o->nonce, at->nonce, 24);
            memcpy(o->mac, at->mac, 16);
            int found = 0;
            for (int p = 0; p < v->npend && !found; p++)
                if (!memcmp(v->pend[p].id, at->id, 16)) { o->cipher = v->pend[p].cipher; o->len = v->pend[p].len; found = 1; }
            for (int p = 0; p < v->h.natts && !found; p++)
                if (!memcmp(v->h.atts[p].id, at->id, 16)) { o->srcfd = v->fd; o->off = v->h.atts[p].off; o->len = v->h.atts[p].len; found = 1; }
            if (found) no++;
        }
    }
    uint64_t sum = 0;
    for (int i = 0; i < no; i++) sum += outs[i].len;
    int why = no > 100000 || (sum > vf_max_atts && sum > atts_now(v)) ? VF_ETOOBIG : reads_back(plain, plen);
    if (outs && why != VF_OK) { free(outs); sm_free(plain); return why; }
    int placed = v == &vaults[V_MAIN] && v->placed;
    int r = !outs ? VF_ENOMEM : placed ? vp_lvault_save(v, (const uint8_t *)plain, plen, outs, no) : vf_save(vault_dirfd, v->file, &v->h, v->vk, (const uint8_t *)plain, plen, outs, no);
    free(outs);
    sm_free(plain);
    if (r != VF_OK) return r;
    /* reopen the new file (attachments now come from there) */
    int fd = placed ? vp_peek() : -1;
    if (placed) { /* asked for */ }
    else fd = openat(vault_dirfd, v->file, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        size_t len;
        uint8_t *d = read_fd_all(fd, vf_max_read, &len, 0);
        VHeader h;
        int got = d && vf_parse(d, len, &h) == VF_OK;
        if (got && placed && (h.counter != v->h.counter || h.saved != v->h.saved)) { vf_header_free(&h); got = 0; }      /* another program's already: the next save finds out */
        if (got) {
            vf_header_free(&v->h);
            v->h = h;
            if (v->fd >= 0) close(v->fd);
            v->fd = fd;
            fd = -1;
            for (int i = 0; i < v->npend; i++) free(v->pend[i].cipher);
            free(v->pend);
            v->pend = NULL;
            v->npend = 0;
        }
        free(d);
        if (fd >= 0) close(fd);
    }
    v->m.dirty = 0;
    v->exists = 1;
    return VF_OK;
}

int vault_create(Vault *v, int type, const VFactors *f, const VKdf *kdf, const char *label, const char *meta_json, char *recovery_out) {
    if (v->unlocked) return VF_EEXIST;
    VHeader mine = v->h;                          /* the caller's key, for a FIDO2 one: looking at the folder reads the slots there */
    memset(&v->h, 0, sizeof v->h);
    vault_probe(v);
    if (v->placed) return VF_EEXIST;              /* where the person chose: never written over from here (vkdbx.c, vplace.c) */
    /* one that can't be opened just now (its permissions, too many files) is there too */
    struct stat st;
    if ((v->exists || !fstatat(vault_dirfd, v->file, &st, AT_SYMLINK_NOFOLLOW) || errno != ENOENT)) return VF_EEXIST;
    VHeader h;
    if (vf_header_new(&h) != VF_OK) return VF_ERANDOM;
    uint8_t *vk = sm_alloc(32);
    if (!vk) return VF_ENOMEM;
    if (vc_random(vk, 32)) { sm_free(vk); return VF_ERANDOM; }
    VSlot s;
    memset(&s, 0, sizeof s);
    if (type == VS_FIDO2) s = mine.slots[0];     /* the caller left cred/salt in v->h.slots[0] */
    int r = vf_make_slot(&h, &s, type, f, vk, kdf, label);
    if (r != VF_OK) { sm_free(vk); return r; }
    h.slots[h.nslots++] = s;
    if (recovery_out) {
        VFactors rf = { .recovery = recovery_out };
        VSlot rs;
        memset(&rs, 0, sizeof rs);
        r = vf_recovery_new(recovery_out) ? VF_ERANDOM : vf_make_slot(&h, &rs, VS_RECOVERY, &rf, vk, kdf, "");
        if (r != VF_OK) { sm_wipe(recovery_out, 48); sm_free(vk); return r; }          /* no vault, rather than one whose recovery key opens nothing */
        h.slots[h.nslots++] = rs;
    }
    vf_header_free(&v->h);
    v->h = h;
    v->vk = vk;
    vm_init(&v->m);
    v->m.meta = sm_strdup(meta_json ? meta_json : "{}");
    v->m.cats = sm_strdup("[]");
    v->m.tags = sm_strdup("[]");
    v->unlocked = 1;
    v->fd = -1;
    v->gen++;
    r = vault_save(v);
    if (r != VF_OK) { vault_lock(v); return r; }
    v->last_use = now_ms();
    vault_event("unlocked", (int)(v - vaults));
    return VF_OK;
}

/* ================= FIDO2 in a thread ================= */

enum { FJ_UNLOCK = 1, FJ_CREATE, FJ_ADD, FJ_KEEP, FJ_INFO, FJ_PIN, FJ_ANSWER };      /* ANSWER: a YubiKey's challenge-response (answer_start) */
/* Somebody else may be using this computer: a remote viewer, or an AI agent. lord-server says it (vclient.c vc_person), and until it says that the person is
 * alone here, nobody is. What a vault opened with a password and a key is opened with, and a key's own PIN, aren't changed then, and a proof given before
 * is forgotten (AGENTS.md "The same for Passwords and Backups") */
static int elsewhere = 1;
static int only_here(const char *op, const Vj *j, const Vault *v);      /* KEEP: a key of the vault's, touched to go on opening it (kd_gather) */
/* What it is for is settled when it starts: purpose, the vault as it was then (vgen) and what had been prepared (agen). A
 * touch that comes after the person cancelled, locked or opened something else does nothing */
enum { FP_PLAIN = 0, FP_KDBX };          /* FP_KDBX: through what was prepared, or on the .kdbx that is open (vkdbx.c) */
typedef struct {
    int busy, kind, v, purpose;
    unsigned chan, vgen, agen;
    uint32_t id;
    char pin[72];
    int fd;
    VKdf kdf;
    char label[64];
    /* result */
    int err;
    uint8_t secret[32];
    uint8_t cred[FIDO_CRED_MAX]; size_t cred_len;
    uint8_t hmac_salt[32];
    int slot_tried;
    const char *kept;                  /* whether a key added with its PIN wants it: "yes", "no", or "unknown"; NULL: it wasn't looked at */
    FidoInfo info;
    int whose;                         /* FJ_INFO: also which of the ways of what is open are its own (mine), without its PIN or a touch */
    uint8_t mine[VF_MAX_SLOTS];
    int type;                          /* VS_FIDO2, or VS_BOTH: a key that opens it with the password */
    VSlot slots[VF_MAX_SLOTS];         /* the ways of what is about to be opened, as its file has them now; or of what is open */
    int nslots;
    uint8_t out[VF_MAX_SLOTS];         /* FJ_KEEP: the ones this change leaves out (va_out) */
    char *password;                    /* VS_BOTH, in the secrets arena until the key has answered */
    /* FJ_ANSWER: what was typed, there too, and what the key is asked */
    uint8_t *kraw; size_t krawn;
    KdAsk ask;
    KdFit *fit;                        /* it answered, and it is the file's key */
    unsigned want;                     /* the number lord-server was asked with; 0: it has said */
    double until;
} FidoJob;

static FidoJob fj;
static int place_due;                  /* the vault's file changed while a key was being touched */
static int fpipe[2] = { -1, -1 };
static volatile int fido_touch_note, fido_again;      /* again: it is asked once more, without its PIN */

static void fido_status(void *ud, int st) {
    (void)ud;
    if (st == FIDO_ST_TOUCH && !fido_touch_note) { fido_touch_note = 1; char b = fido_again ? 'a' : 't'; if (write(fpipe[1], &b, 1) < 0) { /* */ } }
}

#define FJ_HAS (-1001)                   /* it has a PIN already */
#define FJ_OUT (-1002)                   /* the key that is plugged in is the one being left out, or taken off */
#define FJ_HELD (-1000)                  /* another vault's process is asking the key something */
static void *fido_thread(void *arg) {
    (void)arg;
    int held = 0;
    for (int i = 0; (held = flock(fj.fd, LOCK_EX | LOCK_NB) && errno == EWOULDBLOCK) && i < 20; i++) nanosleep(&(struct timespec){ 0, 50000000 }, NULL);
    if (held) { fj.err = FJ_HELD; goto end; }
    const char *pin = fj.pin[0] ? fj.pin : NULL;
    if (fj.kind == FJ_INFO || fj.kind == FJ_PIN) {
        fj.err = fido_get_info(fj.fd, &fj.info);
        if (fj.kind == FJ_PIN && fj.err == FIDO_OK) {    /* only a key that has none: changing one, or a forgotten one, isn't done from here */
            if (fj.info.client_pin) fj.err = fj.info.client_pin < 0 ? FIDO_ERR_NO_HMAC : FJ_HAS;
            else if (!(fj.err = fido_set_pin(fj.fd, pin))) fj.err = fido_get_info(fj.fd, &fj.info);
        }
        for (int i = 0, r = 0; fj.err == FIDO_OK && r >= 0 && i < fj.nslots; i++)      /* one that doesn't say it isn't asked again */
            if (fj.slots[i].cred_len) fj.mine[i] = (r = fido_has_credential(fj.fd, FIDO_RP_ID, fj.slots[i].cred, fj.slots[i].cred_len)) == 1;
        flock(fj.fd, LOCK_UN);
        goto end;
    }
    if (fj.kind == FJ_UNLOCK || fj.kind == FJ_KEEP) {
        fj.err = FIDO_ERR_NO_CREDENTIAL;
        for (int i = 0; i < fj.nslots; i++)              /* one that is left out: asked first, without its PIN and without a touch */
            if (fj.out[i] && fido_has_credential(fj.fd, FIDO_RP_ID, fj.slots[i].cred, fj.slots[i].cred_len) == 1) { fj.err = FJ_OUT; fj.slot_tried = i; }
        for (int i = 0; fj.err != FJ_OUT && i < fj.nslots; i++) {
            VSlot *s = &fj.slots[i];
            if (fj.out[i] || (s->type != fj.type && !(fj.kind == FJ_KEEP && s->type == VS_BOTH))) continue;
            fj.slot_tried = i;
            /* A PIN is only for the key it was typed for: another one takes it for a wrong one of its own, and has eight tries. One that
             * always wants its PIN doesn't say whose it is: that one goes on */
            if (s->fido_pin && pin && !fido_has_credential(fj.fd, FIDO_RP_ID, s->cred, s->cred_len)) { fj.err = FIDO_ERR_NO_CREDENTIAL; continue; }
            fj.err = fido_hmac_secret(fj.fd, FIDO_RP_ID, s->fido_pin ? pin : NULL, s->cred, s->cred_len, s->hmac_salt, fj.secret, 30000, fido_status, NULL);
            if (fj.err == FIDO_OK || (fj.err != FIDO_ERR_NO_CREDENTIAL)) break;
        }
    } else {
        fj.cred_len = 0;
        fj.err = fido_make_credential(fj.fd, FIDO_RP_ID, pin, fj.cred, &fj.cred_len, 30000, fido_status, NULL);
        if (fj.err == FIDO_OK) {
            fido_touch_note = 0;
            fj.err = vc_random(fj.hmac_salt, 32) ? FIDO_ERR_IO : fido_hmac_secret(fj.fd, FIDO_RP_ID, pin, fj.cred, fj.cred_len, fj.hmac_salt, fj.secret, 30000, fido_status, NULL);
            /* does the key ask for the PIN by itself, or only we do? (ctap2.h fido_pin_kept). Before anything is made with it, and said: never a reason to stop */
            if (fj.err == FIDO_OK && pin) {
                fido_touch_note = 0;
                fido_again = 1;
                int k = fido_pin_kept(fj.fd, FIDO_RP_ID, fj.cred, fj.cred_len, fj.hmac_salt, fj.secret, 30000, fido_status, NULL);
                fido_again = 0;
                fj.kept = k == FIDO_PIN_KEPT ? "yes" : k == FIDO_PIN_NOT_KEPT ? "no" : "unknown";
            }
        }
    }
    flock(fj.fd, LOCK_UN);
end:;
    char b = 'd';
    if (write(fpipe[1], &b, 1) < 0) { /* */ }
    return NULL;
}

/* The YubiKey's answer to the file's own challenge (docs/PASSWORDS-COMPAT.md 3). The descriptor is lord-sessiond's, lent for this once, and closed here before anything
 * the file has inside is read; of the file, only its header's code is looked at in this thread (kd_ask_fits). */
#define FJ_NOTKEY (-1003)                /* no slot of it answers a challenge */
#define FJ_WRONG (-1004)                 /* it answered, and it isn't this file's with what was typed */
static atomic_int answer_stop;
static int answer_stopped(void *ud) { (void)ud; return answer_stop; }
static void answer_touch(void *ud) { (void)ud; fido_status(NULL, FIDO_ST_TOUCH); }
static void *answer_thread(void *arg) {
    (void)arg;
    OtpIo io;
    OtpStatus st;
    uint8_t a[OTPKEY_ANSWER];
    const KdAsk *q = &fj.ask;
    otpkey_fd_io(&io, &fj.fd);
    io.stop = answer_stopped;
    io.touch = answer_touch;
    int first = q->slot ? q->slot : 2, asked = 0;
    int r = otpkey_status(&io, &st);
    for (int i = 0; !r && i < (q->only ? 1 : 2); i++) {
        int slot = i ? 3 - first : first, e = otpkey_ask(&io, slot == 1 ? OTPKEY_SLOT_1 : OTPKEY_SLOT_2, q->challenge, a);
        if (e == OTPKEY_EMPTY || e == OTPKEY_REFUSED) continue;
        if (e) { r = e; break; }
        asked = 1;
        if (!kd_ask_fits(q, fj.type, &(VFactors){ .password = fj.password, .kraw = fj.kraw, .krawn = fj.krawn }, a, slot, fj.fit)) { asked = 2; break; }
    }
    sm_wipe(a, sizeof a);
    close(fj.fd);
    fj.fd = -1;
    fj.err = asked == 2 ? FIDO_OK : r == OTPKEY_TIMEOUT ? FIDO_ERR_TIMEOUT : r == OTPKEY_STOPPED ? FIDO_ERR_CANCELLED : r ? FIDO_ERR_IO : asked ? FJ_WRONG : FJ_NOTKEY;
    char b = 'd';
    if (write(fpipe[1], &b, 1) < 0) { /* */ }
    return NULL;
}

static const char *fido_code(int e) {
    const char *s = fido_strerror(e);
    return s ? s : "fido";
}

/* {"ok":true, what the key that was given is}: whether it has a PIN, the tries left when it says it, its shortest PIN. canPin: false, its model has none;
 * always: it wants it for everything; replug: it takes none until it has been taken out */
static void key_reply(Chan *c, uint32_t id, const FidoInfo *k) {
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    vb_kb(&b, "pin", k->client_pin == 1);
    if (k->pin_retries >= 0) vb_ki(&b, "tries", k->pin_retries);
    vb_ki(&b, "min", k->pin_min > 4 ? k->pin_min : 4);
    if (k->client_pin < 0) vb_kb(&b, "canPin", 0);
    if (k->always_uv) vb_kb(&b, "always", 1);
    if (k->replug) vb_kb(&b, "replug", 1);
    if (!k->hmac_secret) vb_kb(&b, "useless", 1);        /* it can't open a vault: said before anybody touches it */
    if (fj.whose) {
        vb_key(&b, "mine");
        vb_open(&b, '[');
        for (int i = 0; i < fj.nslots; i++) if (fj.mine[i]) { char h[17]; for (int q = 0; q < 8; q++) snprintf(h + 2 * q, 3, "%02x", fj.slots[i].id[q]); vb_sep(&b); vb_str(&b, h); }
        vb_close(&b, ']');
    }
    vb_close(&b, '}');
    reply(c, id, &b);
}

/* The ways in, as they were: a change that couldn't be saved is undone, or the next save would write it after the person was told that it failed. But not when the
 * save found the file changed by another program and took it: its ways are the ones there are, and one of them may have been taken off there. An .lvault's
 * only: a .kdbx is changed in a copy of its own (vkdbx.c change_keys). Nothing in them is more than what the file says to anyone */
typedef struct { VSlot s[VF_MAX_SLOTS]; int n; } Ways;
static void ways_now(const Vault *v, Ways *w) { memcpy(w->s, v->h.slots, sizeof w->s); w->n = v->h.nslots; }
static int ways_save(Vault *v, const Ways *before) {
    int r = vault_save(v);
    if (r != VF_OK && !v->took) { memcpy(v->h.slots, before->s, sizeof before->s); v->h.nslots = before->n; }
    return r;
}
static void ways_drop(Vault *v, int type) {
    for (int i = v->h.nslots - 1; i >= 0; i--) if (v->h.slots[i].type == type) {
        memmove(v->h.slots + i, v->h.slots + i + 1, sizeof(VSlot) * (size_t)(v->h.nslots - i - 1));
        v->h.nslots--;
    }
}

static void answer_done(void) {
    char ev[64], err[64] = "cancelled";
    Vault *v = &vaults[fj.v];
    Chan *c = vault_chan_by_serial(fj.chan);
    snprintf(ev, sizeof ev, "{\"ev\":\"otp-done\",\"n\":%u}", fj.want);
    system_event_fds(ev, NULL, 0);                       /* the key is taken back */
    fj.want = 0;
    if (!c) return;
    if (v->gen != fj.vgen || va_gen() != fj.agen) { reply_err(c, fj.id, err); return; }
    /* What is missing is only said of a file that is known to need a key. Of another, it is as if no key had been looked for */
    if (fj.err) {
        snprintf(err, sizeof err, "bad-key");
        if (fj.err == FJ_NOTKEY) { if (fj.ask.known) snprintf(err, sizeof err, "fido-no-credential"); }
        else if (fj.err != FJ_WRONG) snprintf(err, sizeof err, "fido-%s", fido_code(fj.err));
        reply_err(c, fj.id, err);
        return;
    }
    VFactors f = { .password = fj.password, .kraw = fj.kraw, .krawn = fj.krawn, .fit = fj.fit };
    if (kd_unlock_armed(c, fj.id, v, fj.type, &f)) return;
    if (vault_unlock_with(v, fj.type, &f, err, sizeof err)) reply_err(c, fj.id, err); else reply_ok(c, fj.id);
}
static void answer_free(void) {
    kd_ask_free(&fj.ask);
    sm_free(fj.fit);
    sm_free(fj.kraw);
    fj.fit = NULL;
    fj.kraw = NULL;
}

/* What was typed didn't open it. It is a wrong password at once, or a YubiKey may be what is missing (kd_ask): then lord-server is asked for one, which looks at who is
 * asking and lends it, and the request goes on when it has answered. */
void vault_wrong(Chan *c, uint32_t id, Vault *v, int type, const VFactors *f, const char *err) {
    static unsigned next;
    char ev[96];
    KdAsk a;
    if (strcmp(err, "bad-key") || f->fit || c->role != ROLE_APP || !kd_ask(&a)) { reply_err(c, id, err); return; }
    const char *no = elsewhere ? "not-here" : fj.busy || safevault_uses_key() ? "busy" : NULL;
    if (no) { reply_err(c, id, a.known ? no : err); kd_ask_free(&a); return; }
    memset(&fj, 0, sizeof fj);
    fj.kind = FJ_ANSWER; fj.type = type; fj.v = (int)(v - vaults); fj.chan = c->serial; fj.id = id; fj.fd = -1;
    fj.vgen = v->gen;
    fj.agen = va_gen();
    fj.ask = a;
    fj.fit = sm_alloc(sizeof *fj.fit);
    fj.password = f->password ? sm_strdup(f->password) : NULL;
    if (f->kraw && (fj.kraw = sm_alloc(f->krawn ? f->krawn : 1))) { memcpy(fj.kraw, f->kraw, f->krawn); fj.krawn = f->krawn; }
    fj.want = ++next ? next : ++next;
    fj.until = now_ms() + 90000;                         /* the permission may have to be asked for */
    answer_stop = 0;
    fido_touch_note = 0;
    snprintf(ev, sizeof ev, "{\"ev\":\"otp-want\",\"n\":%u}", fj.want);
    if (!fj.fit || (f->password && !fj.password) || (f->kraw && !fj.kraw)) no = "memory";
    else if (system_event_fds(ev, NULL, 0)) no = "bad-key";
    if (no) { reply_err(c, id, no); answer_free(); sm_free(fj.password); fj.password = NULL; return; }
    fj.busy = 1;
}
/* lord-server's answer: the key's descriptor, or why there is none */
static void answer_end(const char *known, const char *other) {
    Chan *c = vault_chan_by_serial(fj.chan);
    if (c) reply_err(c, fj.id, vaults[fj.v].gen != fj.vgen || va_gen() != fj.agen ? "cancelled" : fj.ask.known ? known : other);
    fj.busy = 0;
    fj.want = 0;
    answer_free();
    sm_free(fj.password);
    fj.password = NULL;
}
static void answer_key(const Vj *j, VMsg *m) {
    char why[16] = "";
    if (!fj.busy || fj.kind != FJ_ANSWER || !fj.until || vj_getn(j, 0, "n", 0) != fj.want) return;      /* late: the descriptor is closed with the message */
    vj_getsbuf(j, 0, "why", why, sizeof why);
    pthread_t t;
    if (m->nfds == 1 && !elsewhere) {
        fj.fd = m->fds[0];
        m->fds[0] = -1;
        fj.until = 0;
        if (!pthread_create(&t, NULL, answer_thread, NULL)) { pthread_detach(t); return; }
        close(fj.fd);
        fj.fd = -1;
        answer_end("thread", "thread");
    } else if (elsewhere || !strcmp(why, "away")) answer_end("not-here", "bad-key");
    else if (!strcmp(why, "denied")) answer_end("fido-denied", "fido-denied");      /* they have just said no */
    else if (!strcmp(why, "restricted")) answer_end("fido-restricted", "bad-key");
    else if (!strcmp(why, "busy")) answer_end("busy", "bad-key");
    else answer_end("no-device", "bad-key");
}
/* it is given up: the vault was locked, something else was opened, the app was closed, or nobody answered. A key that is blinking stops */
static void answer_look(void) {
    if (!fj.busy || fj.kind != FJ_ANSWER) return;
    int gone = vaults[fj.v].gen != fj.vgen || va_gen() != fj.agen || !vault_chan_by_serial(fj.chan) || elsewhere;
    if (gone) answer_stop = 1;
    if (!fj.until || (!gone && now_ms() < fj.until)) return;
    char ev[64];
    snprintf(ev, sizeof ev, "{\"ev\":\"otp-done\",\"n\":%u}", fj.want);
    system_event_fds(ev, NULL, 0);
    answer_end(elsewhere ? "not-here" : "no-device", "bad-key");
}

/* the thread finished: complete the request in the loop */
static void fido_done(void) {
    fj.busy = 0;
    if (fj.kind == FJ_ANSWER) { answer_done(); answer_free(); sm_free(fj.password); fj.password = NULL; return; }
    Vault *v = &vaults[fj.v];
    Chan *c = vault_chan_by_serial(fj.chan);
    if (!c) goto out;                                       /* the app that asked was closed */
    if (v->gen != fj.vgen || va_gen() != fj.agen) { reply_err(c, fj.id, "cancelled"); goto out; }
    if (fj.err == FJ_HELD) { reply_err(c, fj.id, "busy"); goto out; }
    if (fj.err == FJ_OUT) { reply_err(c, fj.id, fj.out[fj.slot_tried] == 2 ? "that-key" : "key-out"); goto out; }
    if (fj.kind == FJ_PIN && fj.err == FIDO_ERR_PIN_POLICY) { reply_err(c, fj.id, "fido-pin-short"); goto out; }      /* the key's own word on a new PIN */
    if (fj.err == FJ_HAS) { reply_err(c, fj.id, "fido-pin-has"); goto out; }
    if (fj.err != FIDO_OK) { char e[64]; snprintf(e, sizeof e, "fido-%s", fido_code(fj.err)); reply_err(c, fj.id, e); goto out; }
    if (elsewhere && (fj.type == VS_BOTH || fj.kind == FJ_KEEP) && kd_for_both(v)) { reply_err(c, fj.id, "not-here"); goto out; }
    if (fj.kind == FJ_INFO || fj.kind == FJ_PIN) { key_reply(c, fj.id, &fj.info); goto out; }
    VFactors f = { .fido = fj.secret, .password = fj.password };
    if (fj.kind == FJ_UNLOCK) {
        char err[64];
        if (fj.purpose == FP_KDBX && kd_unlock_armed(c, fj.id, v, fj.type, &f)) goto out;
        if (vault_unlock_with(v, fj.type, &f, err, sizeof err)) reply_err(c, fj.id, err); else reply_ok(c, fj.id);
    } else if (fj.kind == FJ_KEEP) kd_gather(c, fj.id, v, VS_FIDO2, &f);
    else {
        VSlot s;
        if (fj.kept) { char ev[64]; snprintf(ev, sizeof ev, "{\"ev\":\"key-pin-kept\",\"kept\":\"%s\"}", fj.kept); broadcast_event(ev); }
        memset(&s, 0, sizeof s);
        memcpy(s.cred, fj.cred, fj.cred_len);
        s.cred_len = (uint8_t)fj.cred_len;
        memcpy(s.hmac_salt, fj.hmac_salt, 32);
        s.fido_pin = fj.pin[0] ? 1 : 0;
        if (fj.kind == FJ_CREATE && fj.purpose == FP_KDBX) kd_create(c, fj.id, v, fj.type, &f, fj.label, &s);
        else if (fj.kind == FJ_ADD && fj.purpose == FP_KDBX && va_both()) kd_gather_new(c, fj.id, v, &f, fj.label, &s);
        else if (fj.kind == FJ_ADD && fj.purpose == FP_KDBX) kd_slot(c, fj.id, v, "slot-add", VS_FIDO2, &f, NULL, fj.label, &s, NULL);
        else if (fj.kind == FJ_CREATE) {
            if (v->unlocked) { reply_err(c, fj.id, "exists"); goto out; }
            vf_header_free(&v->h);
            memset(&v->h, 0, sizeof v->h);
            v->h.slots[0] = s;
            char rec[48];
            char meta[64];
            snprintf(meta, sizeof meta, "{\"autolock\":300,\"clip\":30}");
            int r = vault_create(v, VS_FIDO2, &f, &fj.kdf, fj.label, meta, rec);
            if (r != VF_OK) { vault_probe(v); reply_err(c, fj.id, vf_strerror(r)); }
            else {
                VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_ks(&b, "recovery", rec); vb_close(&b, '}');
                reply(c, fj.id, &b);
            }
            sm_wipe(rec, sizeof rec);
        } else {
            if (!v->unlocked || v->h.nslots >= VF_MAX_SLOTS) { reply_err(c, fj.id, "locked"); goto out; }
            VSlot ns = s;
            int r = vf_make_slot(&v->h, &ns, VS_FIDO2, &f, v->vk, &fj.kdf, fj.label);
            if (r == VF_OK) { Ways was; ways_now(v, &was); v->h.slots[v->h.nslots++] = ns; r = ways_save(v, &was); }
            if (r != VF_OK) reply_err(c, fj.id, vf_strerror(r)); else reply_ok(c, fj.id);
        }
    }
out:
    sm_wipe(fj.secret, sizeof fj.secret);
    sm_wipe(fj.pin, sizeof fj.pin);
    sm_free(fj.password);
    fj.password = NULL;
}

/* A name for a key that is added: its model's, and when the vault has one by that name, "… (2)", "… (3)" */
static void key_named(const Vault *v, char out[64], const char *model) {
    size_t n = strlen(model);
    if (n > 57) n = 57;                                  /* room for the number */
    while (n && ((unsigned char)model[n] & 0xc0) == 0x80) n--;
    snprintf(out, 64, "%.*s", (int)n, model);
    for (int k = 2, had = 1; had && k <= 2 * VF_MAX_SLOTS + 1; k++) {
        had = va_named(out);
        for (int i = 0; i < v->h.nslots; i++) had |= !strcmp(v->h.slots[i].label, out);
        if (had) snprintf(out, 64, "%.*s (%d)", (int)n, model, k);
    }
}
static int fido_start(Chan *c, uint32_t id, int kind, int type, int vi, const Vj *j, int o) {
    if (fido_fd < 0) { reply_err(c, id, "no-device"); return 0; }
    if (fj.busy || safevault_uses_key()) { reply_err(c, id, "busy"); return 0; }
    memset(&fj, 0, sizeof fj);
    fj.busy = 1; fj.kind = kind; fj.type = type; fj.v = vi; fj.chan = c->serial; fj.id = id; fj.fd = fido_fd;
    int a = vi == V_MAIN ? va_armed() : VA_NONE;
    fj.vgen = vaults[vi].gen;
    fj.agen = va_gen();
    fj.purpose = (kind == FJ_CREATE ? a == VA_CREATE || a == VA_CONVERT : kind == FJ_UNLOCK ? a >= VA_OPEN : vaults[vi].k != NULL) ? FP_KDBX : FP_PLAIN;
    if (kind == FJ_UNLOCK || kind == FJ_KEEP) {
        Vault *v = &vaults[vi];
        if (kind == FJ_UNLOCK && vi == V_MAIN && (a == VA_OPEN || a == VA_COPY || a == VA_REKEY)) {       /* another file than the one open here, or a later one */
            VHeader open = v->h;
            int ex = v->exists, pl = v->placed;
            memset(&v->h, 0, sizeof v->h);
            kd_probe(v);
            fj.nslots = v->h.nslots;
            memcpy(fj.slots, v->h.slots, sizeof fj.slots);
            vf_header_free(&v->h);
            v->h = open;
            v->exists = ex;
            v->placed = pl;
        } else {
            if (kind == FJ_UNLOCK && !v->unlocked) vault_probe(v);       /* another computer may have changed it since it was looked at */
            fj.nslots = v->h.nslots;
            memcpy(fj.slots, v->h.slots, sizeof fj.slots);
            for (int i = 0; kind == FJ_KEEP && v->k && i < fj.nslots; i++) fj.out[i] = (uint8_t)va_out(fj.slots[i].id);
        }
    }
    vj_getsbuf(j, o, kind == FJ_PIN ? "newPin" : "pin", fj.pin, sizeof fj.pin);
    if (type == VS_BOTH) {                               /* asked for before the key is touched */
        if (!(fj.password = vj_gets(j, o, "password")) || !fj.password[0]) { sm_free(fj.password); fj.password = NULL; sm_wipe(fj.pin, sizeof fj.pin); fj.busy = 0; reply_err(c, id, "no-password"); return 0; }
    }
    vj_getsbuf(j, o, "label", fj.label, sizeof fj.label);
    if (!fj.label[0]) key_named(&vaults[vi], fj.label, fido_name[0] ? fido_name : "FIDO2");
    if (kind == FJ_INFO && vaults[vi].unlocked && vj_getb(j, o, "whose", 0)) { fj.whose = 1; fj.nslots = vaults[vi].h.nslots; memcpy(fj.slots, vaults[vi].h.slots, sizeof fj.slots); }
    if (kind != FJ_INFO && kind != FJ_PIN) vf_calibrate(700, &fj.kdf, NULL);
    fido_touch_note = 0;
    pthread_t t;
    if (pthread_create(&t, NULL, fido_thread, NULL)) { sm_free(fj.password); fj.password = NULL; sm_wipe(fj.pin, sizeof fj.pin); fj.busy = 0; reply_err(c, id, "thread"); return 0; }
    pthread_detach(t);
    return 0;
}

/* ================= requests ================= */

/* an entry for the generic operations: a sealed keyring item (vmodel.h vm_owner_sealed) is not there for them */
static VEntry *find_open(const VModel *m, const char *eid) {
    VEntry *e = vm_find(m, eid);
    return e && !e->sealed ? e : NULL;
}

static int vault_of(const Vj *j) {
    int k = vj_get(j, 0, "v");
    return vj_streq(j, k, "login") ? V_LOGIN : V_MAIN;
}

static void status_json(VjB *b) {
    vb_open(b, '{');
    vb_kb(b, "ok", 1);
    for (int i = 0; i < V_COUNT; i++) {
        Vault *v = &vaults[i];
        vb_key(b, i == V_MAIN ? "main" : "login");
        vb_open(b, '{');
        vb_kb(b, "exists", v->exists == 1);
        vb_kb(b, "unreadable", v->exists == -1);
        vb_kb(b, "unlocked", v->unlocked);
        if (v->unlocked) vb_ki(b, "count", v->m.n);
        vb_ki(b, "autolock", v->autolock_s);
        uint32_t stay = i == V_MAIN ? kd_stays(v) : 0, fresh = i == V_MAIN ? kd_new_ways(v) : 0;
        vb_key(b, "slots");
        vb_open(b, '[');
        for (int s = 0; s < v->h.nslots; s++) {
            const VSlot *sl = &v->h.slots[s];
            char idh[17];
            for (int k = 0; k < 8; k++) snprintf(idh + 2 * k, 3, "%02x", sl->id[k]);
            vb_sep(b);
            vb_open(b, '{');
            vb_ks(b, "id", idh);
            if (v->k && !s) vb_kb(b, "main", 1);
            vb_ks(b, "type", vault_slot_type(sl->type));
            vb_ks(b, "label", sl->label);
            vb_kn(b, "created", (double)sl->created);
            if (sl->kdf == VK_ARGON2ID) { vb_ki(b, "m", sl->p.m_kib); vb_ki(b, "t", sl->p.t_cost); }
            if (sl->type == VS_FIDO2 || sl->type == VS_BOTH) vb_kb(b, "pin", sl->fido_pin);
            if (sl->type == VS_BOTH && v->k) vb_kb(b, "stays", stay >> s & 1);
            if (fresh >> s & 1) vb_kb(b, "fresh", 1);        /* it opens it, and doesn't confirm a change in this session */
            vb_close(b, '}');
        }
        vb_close(b, ']');
        if (i == V_MAIN) kd_status(b, v);
        vb_close(b, '}');
    }
    vb_kb(b, "fido", fido_fd >= 0);
    if (fido_name[0]) vb_ks(b, "fidoName", fido_name);
    SmStats st;
    sm_stats(&st);
    vb_key(b, "mem");
    vb_open(b, '{');
    vb_ki(b, "inUse", (long long)st.in_use);
    vb_ki(b, "locked", (long long)st.locked);
    vb_kb(b, "allLocked", st.all_locked);
    vb_close(b, '}');
    vb_close(b, '}');
}

/* factors of a request: password, recovery and the key file (fd) */
typedef struct { char *password, *recovery; uint8_t kf[32]; int has_kf; uint8_t *kraw; size_t krawn; } Factors;

static int get_factors(const Vj *j, const VMsg *m, int kf_index, Factors *F) {
    memset(F, 0, sizeof *F);
    F->password = vj_gets(j, 0, "password");
    F->recovery = vj_gets(j, 0, "recovery");
    if (kf_index >= 0 && kf_index < m->nfds && m->fds[kf_index] >= 0) {
        size_t len;
        uint8_t *d = read_stream(m->fds[kf_index], 16u << 20, &len);
        if (!d) return -1;
        if (len < 32) { sm_free(d); return -2; }               /* too short to be a key */
        vf_keyfile_hash(d, len, F->kf);
        F->kraw = d;
        F->krawn = len;
        F->has_kf = 1;
    }
    return 0;
}

static void factors_free(Factors *F) { sm_free(F->password); sm_free(F->recovery); sm_free(F->kraw); sm_wipe(F->kf, sizeof F->kf); }

static VFactors vfactors(const Factors *F) {
    VFactors f = { .password = F->password && F->password[0] ? F->password : NULL, .keyfile = F->has_kf ? F->kf : NULL, .kraw = F->kraw, .krawn = F->krawn,
                   .recovery = F->recovery && F->recovery[0] ? F->recovery : NULL };
    return f;
}

int vault_write_all(int fd, const void *p, size_t n) {
    const uint8_t *b = p;
    while (n) {
        ssize_t w = write(fd, b, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        b += w; n -= (size_t)w;
    }
    return 0;
}

static void op_create(Chan *c, uint32_t id, const Vj *j, const VMsg *m) {
    int vi = vault_of(j);
    Vault *v = &vaults[vi];
    /* where the person chose, as a .kdbx (vkdbx.c): the place and the rest were said before ("prepare") */
    int placed = vi == V_MAIN && (va_armed() == VA_CREATE || va_armed() == VA_CONVERT);
    if (vault_other && !placed) { reply_err(c, id, "denied"); return; }
    if (!placed || !v->unlocked) vault_probe(v);
    if (v->exists && va_armed() != VA_CONVERT) { reply_err(c, id, "exists"); return; }
    char method[16] = "";
    vj_getsbuf(j, 0, "method", method, sizeof method);
    int type = slot_type_of(method);
    if (!type || type == VS_RECOVERY || type == VS_SESSION) { reply_err(c, id, "bad-method"); return; }
    if (type == VS_BOTH && !(placed && va_armed() == VA_CREATE)) { reply_err(c, id, "bad-method"); return; }      /* only a .kdbx has it, and one being converted is changed afterwards */
    if (type == VS_FIDO2 || type == VS_BOTH) { fido_start(c, id, FJ_CREATE, type, vi, j, 0); return; }
    Factors F;
    /* key file: "newkey" → generated and written to fds[0]; otherwise read from fds[0] */
    int newkey = vj_getb(j, 0, "newkey", 0);
    uint8_t key[64];
    if ((type == VS_KEYFILE || type == VS_PASSKEY) && newkey) {
        if (m->nfds < 1) { reply_err(c, id, "no-keyfile"); return; }
        if (vc_random(key, sizeof key)) { reply_err(c, id, "random"); return; }
        if (vault_write_all(m->fds[0], key, sizeof key) || fsync(m->fds[0]) < 0) {
            if (errno != EINVAL) { sm_wipe(key, sizeof key); reply_err(c, id, "keyfile-write"); return; }
        }
        get_factors(j, m, -1, &F);
        vf_keyfile_hash(key, sizeof key, F.kf);
        F.has_kf = 1;
        if ((F.kraw = sm_alloc(sizeof key))) { memcpy(F.kraw, key, sizeof key); F.krawn = sizeof key; }
        sm_wipe(key, sizeof key);
    } else if (get_factors(j, m, (type == VS_KEYFILE || type == VS_PASSKEY) ? 0 : -1, &F)) { reply_err(c, id, "keyfile-read"); return; }
    VFactors f = vfactors(&F);
    if ((type == VS_PASSWORD || type == VS_PASSKEY) && (!f.password || strlen(f.password) < 1)) { factors_free(&F); reply_err(c, id, "no-password"); return; }
    if ((type == VS_KEYFILE || type == VS_PASSKEY) && !f.keyfile) { factors_free(&F); reply_err(c, id, "no-keyfile"); return; }
    if (placed) {
        char l[64] = "";
        vj_getsbuf(j, 0, "label", l, sizeof l);
        kd_create(c, id, v, type, &f, l, NULL);
        factors_free(&F);
        return;
    }
    VKdf kdf;
    int ms = 0;
    int target = (int)vj_getn(j, 0, "targetMs", 700);
    vf_calibrate(target, &kdf, &ms);
    char rec[48];
    char meta[96];
    snprintf(meta, sizeof meta, "{\"autolock\":%d,\"clip\":30}", vi == V_MAIN ? 300 : 0);
    char label[64] = "";
    vj_getsbuf(j, 0, "label", label, sizeof label);
    int r = vault_create(v, type, &f, &kdf, label, meta, vi == V_MAIN ? rec : NULL);
    factors_free(&F);
    if (r != VF_OK) { reply_err(c, id, vf_strerror(r)); return; }
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    if (vi == V_MAIN) vb_ks(&b, "recovery", rec);
    vb_ki(&b, "kdfMs", ms);
    vb_ki(&b, "m", kdf.m_kib);
    vb_ki(&b, "t", kdf.t_cost);
    vb_close(&b, '}');
    sm_wipe(rec, sizeof rec);
    reply(c, id, &b);
}

static void op_unlock(Chan *c, uint32_t id, const Vj *j, const VMsg *m) {
    int vi = vault_of(j);
    Vault *v = &vaults[vi];
    if (v->unlocked && (vi != V_MAIN || va_armed() < VA_OPEN)) { reply_ok(c, id); return; }
    char method[16] = "";
    vj_getsbuf(j, 0, "method", method, sizeof method);
    int type = slot_type_of(method);
    /* "a password and a key" of a file with no such way of ours: it is how KeePassXC has it, and the password alone isn't tried */
    int other = type == VS_BOTH && vi == V_MAIN && kd_ask_both(v);
    if (other) type = VS_PASSWORD;
    if (type == VS_FIDO2 || type == VS_BOTH) { fido_start(c, id, FJ_UNLOCK, type, vi, j, 0); return; }
    Factors F;
    int kfi = (type == VS_KEYFILE || type == VS_PASSKEY) ? 0 : -1;
    int g = get_factors(j, m, kfi, &F);
    if (g) { factors_free(&F); reply_err(c, id, g == -2 ? "keyfile-short" : "keyfile-read"); return; }
    VFactors f = vfactors(&F);
    char err[64];
    double t0 = now_ms();
    if (other) { if (f.password) vault_wrong(c, id, v, type, &f, "bad-key"); else reply_err(c, id, "no-password"); factors_free(&F); return; }
    if (kd_unlock_armed(c, id, v, type, &f)) { factors_free(&F); return; }
    int r = vault_unlock_with(v, type, &f, err, sizeof err);
    double ms = now_ms() - t0;
    if (r) { vault_wrong(c, id, v, type, &f, err); factors_free(&F); return; }
    factors_free(&F);
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    vb_kn(&b, "ms", round(ms));
    vb_close(&b, '}');
    reply(c, id, &b);
}

static int need_unlocked(Chan *c, uint32_t id, Vault *v) {
    if (!v->unlocked) { reply_err(c, id, "locked"); return 0; }
    v->last_use = now_ms();
    return 1;
}

static void op_list(Chan *c, uint32_t id, Vault *v) {
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    vb_key(&b, "meta"); vb_raw(&b, v->m.meta ? v->m.meta : "{}");
    vb_key(&b, "cats"); vb_raw(&b, v->m.cats ? v->m.cats : "[]");
    vb_key(&b, "tags"); vb_raw(&b, v->m.tags ? v->m.tags : "[]");
    vb_key(&b, "entries");
    vm_list_json(&b, &v->m);
    vb_close(&b, '}');
    reply(c, id, &b);
}

static void list_item(VjB *b, const VEntry *e) {
    VModel one = { .e = (VEntry **)&e, .n = 1 };
    VjB t;
    vb_init(&t);
    vm_list_json(&t, &one);
    /* "[{…}]" → "{…}" */
    if (t.p && t.n > 2) vb_rawn(b, t.p + 1, t.n - 2); else vb_raw(b, "null");
    vb_free(&t);
}

static void after_change(Vault *v, Chan *c, uint32_t id, const VEntry *e) {
    char eid[33] = "";
    if (e) snprintf(eid, sizeof eid, "%s", e->id);
    int r = vault_save(v);
    e = eid[0] ? vm_find(&v->m, eid) : NULL;        /* saving may bring in what another program changed: the items are read again */
    if (r != VF_OK) { reply_err(c, id, vf_strerror(r)); return; }
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    if (e) { vb_ks(&b, "id", e->id); vb_key(&b, "item"); list_item(&b, e); }
    vb_close(&b, '}');
    reply(c, id, &b);
    vault_event("changed", (int)(v - vaults));
}

static void op_report(Chan *c, uint32_t id, Vault *v, const VMsg *m) {
    int64_t now = now_s();
    int hibp = m->nfds > 0 ? m->fds[0] : -1;
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    vb_key(&b, "weak");
    vb_open(&b, '[');
    for (int i = 0; i < v->m.n; i++) {
        VEntry *e = v->m.e[i];
        const char *pw = vm_field(e, "password");
        if (e->trash || e->sealed || !pw || !pw[0]) continue;
        double bits;
        int sc = vg_strength(pw, &bits);
        int rank = vg_common_rank(pw);
        if (sc > 1 && !rank) continue;
        vb_sep(&b);
        vb_open(&b, '{');
        vb_ks(&b, "id", e->id);
        vb_ki(&b, "score", sc);
        vb_kn(&b, "bits", round(bits));
        if (rank) vb_kb(&b, "common", 1);
        vb_close(&b, '}');
    }
    vb_close(&b, ']');
    /* reused: grouped by the password's hash */
    vb_key(&b, "reused");
    vb_open(&b, '[');
    char *seen = calloc((size_t)(v->m.n ? v->m.n : 1), 1);
    static const uint8_t zero[16];
    for (int i = 0; seen && i < v->m.n; i++) {
        VEntry *e = v->m.e[i];
        if (seen[i] || e->trash || e->sealed || !memcmp(e->pwhash, zero, 16)) continue;
        int cnt = 0;
        for (int k = i + 1; k < v->m.n; k++) if (!seen[k] && !v->m.e[k]->trash && !v->m.e[k]->sealed && !memcmp(v->m.e[k]->pwhash, e->pwhash, 16)) cnt++;
        if (!cnt) continue;
        vb_sep(&b);
        vb_open(&b, '[');
        vb_sep(&b); vb_str(&b, e->id);
        for (int k = i + 1; k < v->m.n; k++)
            if (!seen[k] && !v->m.e[k]->trash && !v->m.e[k]->sealed && !memcmp(v->m.e[k]->pwhash, e->pwhash, 16)) { seen[k] = 1; vb_sep(&b); vb_str(&b, v->m.e[k]->id); }
        vb_close(&b, ']');
    }
    free(seen);
    vb_close(&b, ']');
    /* old: more days than their reminder (or a year without a reminder) */
    vb_key(&b, "old");
    vb_open(&b, '[');
    for (int i = 0; i < v->m.n; i++) {
        VEntry *e = v->m.e[i];
        const char *pw = vm_field(e, "password");
        if (e->trash || e->sealed || !pw || !pw[0]) continue;
        int64_t since = e->pwch ? e->pwch : e->created;
        int days = (int)((now - since) / 86400);
        int limit = e->rotate > 0 ? e->rotate : 365;
        if (since <= 0 || days < limit) continue;
        vb_sep(&b);
        vb_open(&b, '{');
        vb_ks(&b, "id", e->id);
        vb_ki(&b, "days", days);
        vb_ki(&b, "limit", limit);
        vb_close(&b, '}');
    }
    vb_close(&b, ']');
    if (hibp >= 0) {
        vb_key(&b, "breached");
        vb_open(&b, '[');
        for (int i = 0; i < v->m.n; i++) {
            VEntry *e = v->m.e[i];
            const char *pw = vm_field(e, "password");
            if (e->trash || e->sealed || !pw || !pw[0]) continue;
            long n = vg_hibp_lookup(hibp, pw);
            if (n < 0) break;
            if (!n) continue;
            vb_sep(&b);
            vb_open(&b, '{');
            vb_ks(&b, "id", e->id);
            vb_ki(&b, "count", n);
            vb_close(&b, '}');
        }
        vb_close(&b, ']');
    }
    vb_close(&b, '}');
    reply(c, id, &b);
}

static void op_totp(Chan *c, uint32_t id, Vault *v, const Vj *j) {
    int64_t now = now_s();
    int ids = vj_get(j, 0, "ids");
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    vb_kn(&b, "now", (double)now);
    vb_key(&b, "codes");
    vb_open(&b, '[');
    for (int i = 0; i < v->m.n; i++) {
        VEntry *e = v->m.e[i];
        if (e->trash || e->sealed) continue;
        if (vj_type(j, ids) == VJ_ARR) {
            int want = 0;
            for (int a = 0, k = ids + 1; a < j->t[ids].count && !want; a++, k = j->t[k].next) if (vj_streq(j, k, e->id)) want = 1;
            if (!want) continue;
        }
        for (int f = 0; f < e->nf; f++) {
            if (strcmp(e->f[f].t, "totp") || !e->f[f].v[0]) continue;
            Totp t;
            if (totp_parse(e->f[f].v, &t)) continue;
            int rem = 0;
            char code[12];
            if (t.hotp) { snprintf(code, sizeof code, "—"); rem = 0; }
            else totp_format(&t, totp_code(&t, (uint64_t)now, &rem), code);
            vb_sep(&b);
            vb_open(&b, '{');
            vb_ks(&b, "id", e->id);
            vb_ks(&b, "k", e->f[f].k);
            vb_ks(&b, "code", code);
            vb_ki(&b, "period", t.period);
            vb_ki(&b, "remaining", rem);
            vb_ki(&b, "digits", t.digits);
            if (t.issuer[0]) vb_ks(&b, "issuer", t.issuer);
            if (t.account[0]) vb_ks(&b, "account", t.account);
            vb_close(&b, '}');
            totp_wipe(&t);
            sm_wipe(code, sizeof code);
        }
    }
    vb_close(&b, ']');
    vb_close(&b, '}');
    reply(c, id, &b);
}

/* QR: from a given text or an entry's Wi-Fi; replies with the rows as hex */
static void wifi_escape(VjB *b, const char *s) {
    for (; s && *s; s++) {
        if (strchr("\\;,:\"", *s)) vb_raw(b, "\\");
        char t[2] = { *s, 0 };
        vb_raw(b, t);
    }
}

static void op_qr(Chan *c, uint32_t id, Vault *v, const Vj *j) {
    VjB txt;
    vb_init(&txt);
    char eid[40] = "";
    vj_getsbuf(j, 0, "id", eid, sizeof eid);
    if (eid[0]) {
        if (!need_unlocked(c, id, v)) { vb_free(&txt); return; }
        VEntry *e = find_open(&v->m, eid);
        if (!e) { vb_free(&txt); reply_err(c, id, "not-found"); return; }
        const char *ssid = vm_field(e, "ssid"), *pw = vm_field(e, "password"), *sec = vm_field(e, "security"), *hid = vm_field(e, "hidden");
        const char *T = !sec || !sec[0] ? "WPA" : (!strncasecmp(sec, "wep", 3) ? "WEP" : !strncasecmp(sec, "none", 4) || !strncasecmp(sec, "open", 4) || !strcmp(sec, "nopass") ? "nopass" : "WPA");
        vb_raw(&txt, "WIFI:T:");
        vb_raw(&txt, T);
        vb_raw(&txt, ";S:");
        wifi_escape(&txt, ssid);
        if (strcmp(T, "nopass")) { vb_raw(&txt, ";P:"); wifi_escape(&txt, pw); }
        if (hid && (!strcmp(hid, "true") || !strcmp(hid, "1"))) vb_raw(&txt, ";H:true");
        vb_raw(&txt, ";;");
    } else {
        char *t = vj_gets(j, 0, "text");
        if (!t) { vb_free(&txt); reply_err(c, id, "no-text"); return; }
        vb_raw(&txt, t);
        sm_free(t);
    }
    uint8_t *mods = sm_alloc(QR_MAX_SIZE * QR_MAX_SIZE);
    int size = 0;
    int ver = mods && txt.p ? qr_encode((const uint8_t *)txt.p, txt.n, QR_ECC_M, mods, &size) : -1;
    vb_free(&txt);
    if (ver < 0) { sm_free(mods); reply_err(c, id, "qr-too-long"); return; }
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    vb_ki(&b, "size", size);
    vb_ki(&b, "version", ver);
    vb_key(&b, "rows");
    vb_open(&b, '[');
    char row[QR_MAX_SIZE / 4 + 2];
    for (int y = 0; y < size; y++) {
        int k = 0;
        for (int x = 0; x < size; x += 4) {
            int nib = 0;
            for (int q = 0; q < 4; q++) nib = nib << 1 | (x + q < size ? mods[y * size + x + q] : 0);
            row[k++] = "0123456789abcdef"[nib];
        }
        row[k] = 0;
        vb_sep(&b);
        vb_str(&b, row);
    }
    vb_close(&b, ']');
    vb_close(&b, '}');
    sm_free(mods);
    reply(c, id, &b);
}

static void op_qr_scan(Chan *c, uint32_t id, const VMsg *m) {
    if (m->nfds < 1) { reply_err(c, id, "no-file"); return; }
    size_t len;
    uint8_t *d = read_stream(m->fds[0], 32u << 20, &len);
    if (!d) { reply_err(c, id, "read"); return; }
    int w, h;
    uint32_t *px = vstb_decode_argb(d, len, &w, &h);
    sm_free(d);
    if (!px) { reply_err(c, id, "not-an-image"); return; }
    uint8_t *out = sm_alloc(4097);
    int n = out ? qr_decode(px, w, h, out, 4096) : -1;
    sm_free(px);
    if (n < 0) { sm_free(out); reply_err(c, id, "no-qr"); return; }
    out[n] = 0;
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    vb_ks(&b, "text", (const char *)out);
    Totp t;
    if (!totp_parse((const char *)out, &t)) {
        vb_kb(&b, "totp", 1);
        vb_ks(&b, "issuer", t.issuer);
        vb_ks(&b, "account", t.account);
        totp_wipe(&t);
    }
    vb_close(&b, '}');
    sm_free(out);
    reply(c, id, &b);
}

static void op_generate(Chan *c, uint32_t id, const Vj *j) {
    VGenOpts o = { .length = (int)vj_getn(j, 0, "length", 20), .upper = vj_getb(j, 0, "upper", 1), .lower = vj_getb(j, 0, "lower", 1),
                   .digits = vj_getb(j, 0, "digits", 1), .symbols = vj_getb(j, 0, "symbols", 1), .no_ambiguous = vj_getb(j, 0, "noAmbiguous", 0),
                   .words = (int)vj_getn(j, 0, "words", 0), .capitalize = vj_getb(j, 0, "capitalize", 0), .add_digit = vj_getb(j, 0, "addDigit", 0) };
    if (!vj_getsbuf(j, 0, "sep", o.sep, sizeof o.sep) && vj_get(j, 0, "sep") < 0) snprintf(o.sep, sizeof o.sep, "-");
    char *pw = sm_alloc(512);
    double bits = 0;
    if (!pw || vg_generate(&o, pw, 512, &bits)) { sm_free(pw); reply_err(c, id, "bad-options"); return; }
    double sb;
    int score = vg_strength(pw, &sb);
    if (o.words) score = bits >= 80 ? 4 : bits >= 60 ? 3 : bits >= 36 ? 2 : 1;
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    vb_ks(&b, "password", pw);
    vb_kn(&b, "bits", round(bits));
    vb_ki(&b, "score", score);
    vb_close(&b, '}');
    sm_free(pw);
    reply(c, id, &b);
}

static void op_strength(Chan *c, uint32_t id, const Vj *j) {
    char *pw = vj_gets(j, 0, "password");
    double bits = 0;
    int sc = pw ? vg_strength(pw, &bits) : 0;
    int rank = pw ? vg_common_rank(pw) : 0;
    sm_free(pw);
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    vb_ki(&b, "score", sc);
    vb_kn(&b, "bits", round(bits));
    vb_kb(&b, "common", rank > 0);
    vb_close(&b, '}');
    reply(c, id, &b);
}

/* ---- attachments ---- */

int vault_hex(const char *s, uint8_t *out, size_t n) {
    if (!s || strlen(s) != n * 2) return -1;
    for (size_t i = 0; i < n; i++) { unsigned v; if (sscanf(s + 2 * i, "%2x", &v) != 1) return -1; out[i] = (uint8_t)v; }
    return 0;
}

static int att_find(VEntry *e, const char *hid) {
    uint8_t aid[16];
    if (vault_hex(hid, aid, 16)) return -1;
    for (int i = 0; i < e->natt; i++) if (!memcmp(e->att[i].id, aid, 16)) return i;
    return -1;
}

/* decrypts an attachment → smem */
uint8_t *vault_att_plain(Vault *v, const VAtt *a, size_t *len) {
    if (v->k) {
        size_t n = 0;
        const uint8_t *p = kd_att(v, a, &n);
        uint8_t *o = p ? sm_alloc(n + 1) : NULL;
        if (o) { memcpy(o, p, n); *len = n; }
        return o;
    }
    const uint8_t *cipher = NULL;
    uint8_t *tmp = NULL;
    size_t clen = 0;
    for (int p = 0; p < v->npend && !cipher; p++) if (!memcmp(v->pend[p].id, a->id, 16)) { cipher = v->pend[p].cipher; clen = v->pend[p].len; }
    for (int p = 0; p < v->h.natts && !cipher; p++) {
        if (memcmp(v->h.atts[p].id, a->id, 16)) continue;
        clen = v->h.atts[p].len;
        tmp = malloc(clen ? clen : 1);
        if (!tmp) return NULL;
        size_t got = 0;
        while (got < clen) {
            ssize_t r = pread(v->fd, tmp + got, clen - got, (off_t)(v->h.atts[p].off + got));
            if (r <= 0) { if (r < 0 && errno == EINTR) continue; break; }
            got += (size_t)r;
        }
        if (got != clen || memcmp(v->h.atts[p].mac, a->mac, 16)) { free(tmp); return NULL; }
        cipher = tmp;
    }
    if (!cipher) return NULL;
    uint8_t *pt = sm_alloc(clen + 1);
    if (pt && vf_att_open(v->vk, v->h.vault_id, a->id, cipher, clen, a->nonce, a->mac, pt) != VF_OK) { sm_free(pt); pt = NULL; }
    free(tmp);
    if (pt) *len = clen;
    return pt;
}

static int att_add_bytes(Vault *v, VEntry *e, const char *name, const char *mime, const uint8_t *data, size_t len) {
    if (len > VF_MAX_ATT || e->natt >= 64) return -1;
    VAtt *na = sm_realloc(e->att, sizeof(VAtt) * (size_t)(e->natt + 1));
    if (!na) return -1;
    e->att = na;
    VAtt *a = &e->att[e->natt];
    memset(a, 0, sizeof *a);
    if (v->k) {
        a->name = sm_strdup(name && name[0] ? name : "file");
        a->mime = sm_strdup(mime && mime[0] ? mime : "application/octet-stream");
        if (!a->name || !a->mime || kd_att_add(v, e, a, data, len)) { sm_free(a->name); sm_free(a->mime); memset(a, 0, sizeof *a); return -1; }
        a->size = len;
        e->natt++;
        e->modified = now_s();
        v->m.dirty = 1;
        return 0;
    }
    if (vc_random(a->id, 16)) return -1;
    PendAtt *np = realloc(v->pend, sizeof(PendAtt) * (size_t)(v->npend + 1));
    if (!np) return -1;
    v->pend = np;
    PendAtt *p = &v->pend[v->npend];
    p->cipher = malloc(len ? len : 1);
    if (!p->cipher) return -1;
    p->len = len;
    memcpy(p->id, a->id, 16);
    vf_att_seal(v->vk, v->h.vault_id, a->id, data, len, p->cipher, a->nonce, a->mac);
    memcpy(p->nonce, a->nonce, 24);
    memcpy(p->mac, a->mac, 16);
    v->npend++;
    a->name = sm_strdup(name && name[0] ? name : "file");
    a->mime = sm_strdup(mime && mime[0] ? mime : "application/octet-stream");
    a->size = len;
    e->natt++;
    e->modified = now_s();
    v->m.dirty = 1;
    return 0;
}

int vault_att_add(Vault *v, VEntry *e, const char *name, const char *mime, const uint8_t *data, size_t len) { return att_add_bytes(v, e, name, mime, data, len); }

static void op_att(Chan *c, uint32_t id, Vault *v, const char *op, const Vj *j, const VMsg *m) {
    char eid[40] = "", aid[40] = "";
    vj_getsbuf(j, 0, "id", eid, sizeof eid);
    vj_getsbuf(j, 0, "att", aid, sizeof aid);
    VEntry *e = find_open(&v->m, eid);
    if (!e) { reply_err(c, id, "not-found"); return; }
    if (!strcmp(op, "att-add")) {
        if (m->nfds < 1) { reply_err(c, id, "no-file"); return; }
        size_t len;
        uint8_t *d = read_stream(m->fds[0], VF_MAX_ATT, &len);
        if (!d) { reply_err(c, id, "too-big"); return; }
        if (!vault_room(v, len)) { sm_free(d); reply_err(c, id, "too-big"); return; }      /* before it is in the item: nothing else could be saved with it there */
        char *name = vj_gets(j, 0, "name"), *mime = vj_gets(j, 0, "mime");
        int r = att_add_bytes(v, e, name, mime, d, len);
        sm_free(d); sm_free(name); sm_free(mime);
        if (r) { reply_err(c, id, "memory"); return; }
        after_change(v, c, id, e);
        return;
    }
    int ai = att_find(e, aid);
    if (ai < 0) { reply_err(c, id, "no-attachment"); return; }
    if (!strcmp(op, "att-del")) {
        sm_free(e->att[ai].name); sm_free(e->att[ai].mime);
        memmove(e->att + ai, e->att + ai + 1, sizeof(VAtt) * (size_t)(e->natt - ai - 1));
        e->natt--;
        e->modified = now_s();
        after_change(v, c, id, e);
        return;
    }
    size_t len;
    uint8_t *pt = vault_att_plain(v, &e->att[ai], &len);
    if (!pt) { reply_err(c, id, "corrupt"); return; }
    if (!strcmp(op, "att-get")) {
        int ok = m->nfds >= 1 && vault_write_all(m->fds[0], pt, len) == 0;
        sm_free(pt);
        if (!ok) { reply_err(c, id, "write"); return; }
        VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_kn(&b, "size", (double)len); vb_close(&b, '}');
        reply(c, id, &b);
        return;
    }
    if (!strcmp(op, "att-text")) {           /* text (licenses, keys): up to 256 KB */
        if (len > 262144) { sm_free(pt); reply_err(c, id, "too-big"); return; }
        VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_key(&b, "text"); vb_strn(&b, (const char *)pt, len); vb_close(&b, '}');
        sm_free(pt);
        reply(c, id, &b);
        return;
    }
    /* att-preview: image shrunk to max px, RGBA in base64 */
    int w, h;
    uint32_t *px = vstb_decode_argb(pt, len, &w, &h);
    sm_free(pt);
    if (!px) { reply_err(c, id, "not-an-image"); return; }
    int max = (int)vj_getn(j, 0, "max", 320);
    if (max < 16) max = 16;
    if (max > 1024) max = 1024;
    double sc = w > h ? (double)max / w : (double)max / h;
    if (sc > 1) sc = 1;
    int ow = (int)(w * sc + 0.5), oh = (int)(h * sc + 0.5);
    if (ow < 1) ow = 1;
    if (oh < 1) oh = 1;
    uint8_t *rgba = sm_alloc((size_t)ow * oh * 4);
    for (int y = 0; rgba && y < oh; y++)
        for (int x = 0; x < ow; x++) {
            /* average of the source box */
            int x0 = (int)(x / sc), x1 = (int)((x + 1) / sc), y0 = (int)(y / sc), y1 = (int)((y + 1) / sc);
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            if (x1 > w) x1 = w;
            if (y1 > h) y1 = h;
            uint32_t r = 0, g = 0, bl = 0, a = 0, n = 0;
            for (int yy = y0; yy < y1; yy += (y1 - y0 > 8 ? (y1 - y0) / 8 : 1))
                for (int xx = x0; xx < x1; xx += (x1 - x0 > 8 ? (x1 - x0) / 8 : 1)) {
                    uint32_t p = px[(size_t)yy * w + xx];
                    a += p >> 24; r += p >> 16 & 255; g += p >> 8 & 255; bl += p & 255; n++;
                }
            uint8_t *o = rgba + ((size_t)y * ow + x) * 4;
            o[0] = (uint8_t)(r / n); o[1] = (uint8_t)(g / n); o[2] = (uint8_t)(bl / n); o[3] = (uint8_t)(a / n);
        }
    sm_free(px);
    if (!rgba) { reply_err(c, id, "memory"); return; }
    char *b64 = b64_encode(rgba, (size_t)ow * oh * 4);
    sm_free(rgba);
    VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_ki(&b, "w", ow); vb_ki(&b, "h", oh); vb_ks(&b, "rgba", b64); vb_close(&b, '}');
    sm_free(b64);
    reply(c, id, &b);
}

/* ---- import/export ---- */

static const char *kind_cat(const ImpEntry *ie) {
    const char *k = ie->kind ? ie->kind : "";
    if (!strcmp(k, "card")) return "cards";
    if (!strcmp(k, "identity")) return "identity";
    if (!strcmp(k, "note")) return "notes";
    if (!strcmp(k, "wifi")) return "wifi";
    if (!strcmp(k, "ssh")) return "ssh";
    if (ie->url || ie->username || ie->otp) return "internet";
    return "general";
}

/* adds to cats (JSON) a user category for each imported folder; returns its id */
typedef struct { char path[256]; char id[40]; } GroupMap;

static const char *group_cat(Vault *v, GroupMap **gm, int *ngm, const char *path, int *added) {
    if (!path || !path[0]) return NULL;
    for (int i = 0; i < *ngm; i++) if (!strcmp((*gm)[i].path, path)) return (*gm)[i].id;
    /* the parent first */
    char parent[256];
    snprintf(parent, sizeof parent, "%s", path);
    char *slash = strrchr(parent, '/');
    const char *pid = NULL, *name = path;
    if (slash) { *slash = 0; pid = group_cat(v, gm, ngm, parent, added); name = strrchr(path, '/') + 1; }
    GroupMap *ng = realloc(*gm, sizeof(GroupMap) * (size_t)(*ngm + 1));
    if (!ng) return NULL;
    *gm = ng;
    GroupMap *g = &ng[(*ngm)++];
    snprintf(g->path, sizeof g->path, "%s", path);
    uint8_t h[8];
    crypto_blake2b(h, 8, (const uint8_t *)path, strlen(path));
    snprintf(g->id, sizeof g->id, "g%02x%02x%02x%02x%02x%02x", h[0], h[1], h[2], h[3], h[4], h[5]);
    /* already in cats? */
    if (v->m.cats && strstr(v->m.cats, g->id)) return g->id;
    VjB b;
    vb_init(&b);
    size_t cl = v->m.cats ? strlen(v->m.cats) : 0;
    if (cl >= 2 && v->m.cats[cl - 1] == ']') {
        vb_rawn(&b, v->m.cats, cl - 1);
        if (cl > 2) vb_raw(&b, ",");
    } else vb_raw(&b, "[");
    b.first[0] = 1;
    vb_open(&b, '{');
    vb_ks(&b, "id", g->id);
    vb_ks(&b, "name", name);
    vb_ks(&b, "icon", "\xf0\x9f\x93\x81");
    vb_ks(&b, "color", "#8e8e93");
    vb_ks(&b, "template", "general");
    if (pid) vb_ks(&b, "parent", pid);
    vb_close(&b, '}');
    vb_raw(&b, "]");
    if (!b.oom) { sm_free(v->m.cats); v->m.cats = b.p; (*added)++; } else vb_free(&b);
    return g->id;
}

static void add_field(VjB *b, const char *k, const char *t, const char *l, const char *val) {
    if (!val || !val[0]) return;
    vb_sep(b);
    vb_open(b, '{');
    vb_ks(b, "k", k);
    vb_ks(b, "t", t);
    if (l) vb_ks(b, "l", l);
    vb_ks(b, "v", val);
    vb_close(b, '}');
}

/* What an import leaves out, told to the person: by the item's name, how many and why. what: "item", "fields" or "files"; why: "many" (it holds
 * no more), "big" (over VF_MAX_ATT), "long" (a text over what an item takes), "broken" (couldn't be read), "own" (an item that is only of use to the
 * vault it is in). The first LEFT_MAX by name; all of them in the counts. */
#define LEFT_MAX 100
#define IMP_FIELDS 256                       /* what vm_upsert takes in an item */
#define IMP_TEXT (1u << 20)
#define IMP_TITLE 1024
typedef struct { VjB b; int n, more, items, fields, files, same; } Left;
static void left_init(Left *l) { memset(l, 0, sizeof *l); vb_init(&l->b); vb_open(&l->b, '['); }
static void left_add(Left *l, const char *name, const char *what, const char *why, int n) {
    if (n < 1) return;
    *(what[0] == 'i' ? &l->items : !strcmp(what, "files") ? &l->files : &l->fields) += n;
    if (l->n >= LEFT_MAX) { l->more++; return; }
    char t[200];
    size_t k = name ? strlen(name) : 0;
    if (k >= sizeof t) for (k = sizeof t - 1; k && ((unsigned char)name[k] & 0xc0) == 0x80; k--) {}
    memcpy(t, name ? name : "", k);
    t[k] = 0;
    l->n++;
    vb_sep(&l->b);
    vb_open(&l->b, '{');
    vb_ks(&l->b, "name", t);
    vb_ks(&l->b, "what", what);
    vb_ks(&l->b, "why", why);
    vb_ki(&l->b, "n", n);
    vb_close(&l->b, '}');
}
static void left_put(VjB *b, Left *l) {
    vb_close(&l->b, ']');
    if (l->n) {
        vb_ki(b, "leftItems", l->items); vb_ki(b, "leftFields", l->fields); vb_ki(b, "leftFiles", l->files); vb_ki(b, "leftMore", l->more);
        if (!l->b.oom) { vb_key(b, "left"); vb_raw(b, l->b.p); }
    }
    if (l->same) vb_ki(b, "same", l->same);
    vb_free(&l->b);
}
static void left_file(Left *l, const char *name, const VEntry *e, uint64_t len, int bad) {
    if (bad) left_add(l, name, "files", len > VF_MAX_ATT ? "big" : e->natt >= 64 ? "many" : "broken", 1);
}

static int import_list(Vault *v, ImpList *L, int *cats_added, Left *left) {
    GroupMap *gm = NULL;
    int ngm = 0, count = 0;
    for (int i = 0; i < L->ngroups; i++) group_cat(v, &gm, &ngm, L->groups[i], cats_added);
    for (int i = 0; i < L->n; i++) {
        ImpEntry *ie = &L->v[i];
        const char *cat = group_cat(v, &gm, &ngm, ie->group, cats_added);
        if (!cat) cat = kind_cat(ie);
        const char *name = ie->title && ie->title[0] ? ie->title : (ie->url ? ie->url : "");
        int nf = 0, many = 0, lng = 0;
        VjB b;
        if (strlen(name) > IMP_TITLE) { left_add(left, name, "item", "long", 1); continue; }
        vb_init(&b);
        vb_open(&b, '{');
        vb_ks(&b, "cat", cat);
        vb_ks(&b, "title", name);
        if (ie->notes && strlen(ie->notes) > IMP_TEXT) lng++;
        else if (ie->notes) vb_ks(&b, "notes", ie->notes);
        vb_kb(&b, "fav", ie->favorite);
        if (ie->created) vb_kn(&b, "created", (double)ie->created);
        if (ie->modified) vb_kn(&b, "modified", (double)ie->modified);
        vb_key(&b, "tags");
        vb_open(&b, '[');
        for (int t = 0; t < ie->ntags; t++) { vb_sep(&b); vb_str(&b, ie->tags[t]); }
        vb_close(&b, ']');
        vb_key(&b, "f");
        vb_open(&b, '[');
#define FIELD(k, t, l, val) do { const char *x_ = val; if (x_ && x_[0]) { if (strlen(x_) > IMP_TEXT) lng++; else if (nf >= IMP_FIELDS) many++; else { nf++; add_field(&b, k, t, l, x_); } } } while (0)
        FIELD("username", "text", NULL, ie->username);
        FIELD("password", "hidden", NULL, ie->password);
        FIELD("url", "url", NULL, ie->url);
        int code = ie->otp && ie->otp[0];                    /* its place is kept: of what an item has, it is what can't be typed again */
        nf += code;
        for (int u = 0; u < ie->nurls; u++) FIELD("url", "url", NULL, ie->urls[u]);
        nf -= code;
        FIELD("totp", "totp", NULL, ie->otp);
        for (int f = 0; f < ie->nfields; f++) {
            static const char *tn[] = { "text", "hidden", "url", "date", "number", "totp" };
            const ImpField *fi = &ie->fields[f];
            int ty = fi->type >= 0 && fi->type <= 5 ? fi->type : 0;
            char key[24];
            snprintf(key, sizeof key, "c%d", f + 1);
            /* known template fields (cards, identity) come in with their key */
            const char *known = NULL;
            static const char *keys[] = { "holder", "number", "expiry", "cvv", "pin", "brand", "email", "phone", "address", "ssid", "security",
                                          "host", "port", "server", "account", "service", "product", "license", "document", NULL };
            for (int q = 0; keys[q]; q++) if (fi->key && !strcmp(fi->key, keys[q])) known = keys[q];
            FIELD(known ? known : key, tn[ty], known ? NULL : fi->key, fi->value);
        }
#undef FIELD
        vb_close(&b, ']');
        vb_close(&b, '}');
        Vj j;
        VEntry *e = NULL;
        char err[64];
        if (!b.oom && !vj_parse(&j, b.p, b.n)) {
            if (!vm_upsert(&v->m, &j, 0, &e, err, sizeof err)) count++;
            vj_free(&j);
        }
        vb_free(&b);
        if (!e) { left_add(left, name, "item", "broken", 1); continue; }
        left_add(left, name, "fields", "many", many);
        left_add(left, name, "fields", "long", lng);
        int big = 0, over = 0, bad = 0;
        for (int a = 0; a < ie->natts; a++) if (att_add_bytes(v, e, ie->atts[a].name, NULL, ie->atts[a].data, ie->atts[a].len)) *(ie->atts[a].len > VF_MAX_ATT ? &big : e->natt >= 64 ? &over : &bad) += 1;
        left_add(left, name, "files", "big", big);
        left_add(left, name, "files", "many", over);
        left_add(left, name, "files", "broken", bad);
    }
    free(gm);
    return count;
}

static void op_import(Chan *c, uint32_t id, Vault *v, const Vj *j, const VMsg *m) {
    if (m->nfds < 1) { reply_err(c, id, "no-file"); return; }
    size_t len;
    uint8_t *d = read_stream(m->fds[0], 128u << 20, &len);
    if (!d) { reply_err(c, id, "too-big"); return; }
    char name[256] = "";
    vj_getsbuf(j, 0, "name", name, sizeof name);
    int kind = imp_detect(d, len, name);
    char fmt[32] = "";
    vj_getsbuf(j, 0, "format", fmt, sizeof fmt);
    if (!strcmp(fmt, "kdbx")) kind = IMP_KDBX;
    if (kind == IMP_UNKNOWN) { sm_free(d); reply_err(c, id, "unknown-format"); return; }
    char *pw = vj_gets(j, 0, "password");
    uint8_t *kf = NULL;
    size_t kflen = 0;
    if (m->nfds > 1) kf = read_stream(m->fds[1], 16u << 20, &kflen);
    ImpList L;
    memset(&L, 0, sizeof L);
    double t0 = now_ms();
    int r = imp_parse(kind, d, len, pw, kf, kflen, &L);
    double ms = now_ms() - t0;
    sm_free(d); sm_free(pw); sm_free(kf);
    if (r) { char e[200]; snprintf(e, sizeof e, "%s", L.err[0] ? L.err : "corrupt"); imp_free(&L); reply_err(c, id, e); return; }
    uint64_t more = 0;
    for (int i = 0; i < L.n; i++) for (int a = 0; a < L.v[i].natts; a++) more += L.v[i].atts[a].len;
    if (more && !vault_room(v, more)) { imp_free(&L); reply_err(c, id, "too-big"); return; }
    int added = 0;
    Left left;
    left_init(&left);
    int count = import_list(v, &L, &added, &left);
    imp_free(&L);
    int sr = vault_save(v);
    if (sr != VF_OK) { vb_free(&left.b); reply_err(c, id, vf_strerror(sr)); return; }
    static const char *kn[] = { "unknown", "kdbx", "keepassxc-csv", "bitwarden-json", "bitwarden-csv", "chrome-csv", "firefox-csv", "apple-csv", "lordos-csv" };
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_kb(&b, "ok", 1);
    vb_ki(&b, "count", count);
    vb_ki(&b, "cats", added);
    vb_ks(&b, "format", kind >= 0 && kind <= IMP_LORD_CSV ? kn[kind] : "?");
    vb_kn(&b, "ms", round(ms));
    left_put(&b, &left);
    vb_close(&b, '}');
    reply(c, id, &b);
    vault_event("changed", (int)(v - vaults));
}

static void op_export_csv(Chan *c, uint32_t id, Vault *v, const VMsg *m) {
    if (m->nfds < 1) { reply_err(c, id, "no-file"); return; }
    ImpList L;
    memset(&L, 0, sizeof L);
    for (int i = 0; i < v->m.n; i++) {
        VEntry *e = v->m.e[i];
        if (e->trash || e->sealed || e->mailkey) continue;
        ImpEntry *ie = imp_add(&L);
        if (!ie) break;
        ie->title = imp_strdup(e->title);
        ie->username = imp_strdup(vm_field(e, "username") ? vm_field(e, "username") : vm_field(e, "email"));
        ie->password = imp_strdup(vm_field(e, "password"));
        ie->url = imp_strdup(vm_field(e, "url"));
        ie->notes = imp_strdup(e->notes);
        ie->otp = imp_strdup(vm_field_type(e, "totp"));
        ie->group = imp_strdup(e->cat);
        ie->favorite = e->fav;
        ie->created = e->created;
        ie->modified = e->modified;
        if (e->ntags) {
            ie->tags = sm_alloc(sizeof(char *) * (size_t)e->ntags);
            for (int t = 0; ie->tags && t < e->ntags; t++) ie->tags[ie->ntags++] = imp_strdup(e->tags[t]);
        }
        int nf = 0;
        for (int f = 0; f < e->nf; f++) {
            const char *k = e->f[f].k;
            if (!strcmp(k, "username") || !strcmp(k, "password") || !strcmp(k, "url") || !strcmp(e->f[f].t, "totp")) continue;
            nf++;
        }
        if (nf) {
            ie->fields = sm_alloc(sizeof(ImpField) * (size_t)nf);
            for (int f = 0; ie->fields && f < e->nf; f++) {
                const char *k = e->f[f].k;
                if (!strcmp(k, "username") || !strcmp(k, "password") || !strcmp(k, "url") || !strcmp(e->f[f].t, "totp")) continue;
                ImpField *fi = &ie->fields[ie->nfields++];
                fi->key = imp_strdup(e->f[f].l && e->f[f].l[0] ? e->f[f].l : k);
                fi->value = imp_strdup(e->f[f].v);
                fi->type = !strcmp(e->f[f].t, "hidden") || !strcmp(e->f[f].t, "pin") ? IMPF_HIDDEN : !strcmp(e->f[f].t, "url") ? IMPF_URL : IMPF_TEXT;
            }
        }
    }
    char *out = NULL;
    size_t olen = 0;
    int r = exp_csv(&L, &out, &olen);
    int n = L.n;
    imp_free(&L);
    if (r) { reply_err(c, id, "memory"); return; }
    int ok = vault_write_all(m->fds[0], out, olen) == 0;
    sm_free(out);
    if (!ok) { reply_err(c, id, "write"); return; }
    VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_ki(&b, "count", n); vb_close(&b, '}');
    reply(c, id, &b);
}

static void op_export_vault(Chan *c, uint32_t id, Vault *v, const VMsg *m) {
    if (m->nfds < 1) { reply_err(c, id, "no-file"); return; }
    if (v->k) { int r = kd_export(v, m->fds[0]); if (r != VF_OK) reply_err(c, id, vf_strerror(r)); else reply_ok(c, id); return; }
    size_t plen;
    char *plain = vm_dump(&v->m, &plen);
    if (!plain) { reply_err(c, id, "memory"); return; }
    int total = 0;
    for (int i = 0; i < v->m.n; i++) total += v->m.e[i]->natt;
    VAttOut *outs = calloc((size_t)(total ? total : 1), sizeof *outs);
    int no = 0;
    for (int i = 0; outs && i < v->m.n; i++)
        for (int a = 0; a < v->m.e[i]->natt; a++) {
            VAtt *at = &v->m.e[i]->att[a];
            VAttOut *o = &outs[no];
            memcpy(o->id, at->id, 16); memcpy(o->nonce, at->nonce, 24); memcpy(o->mac, at->mac, 16);
            int found = 0;
            for (int p = 0; p < v->npend && !found; p++) if (!memcmp(v->pend[p].id, at->id, 16)) { o->cipher = v->pend[p].cipher; o->len = v->pend[p].len; found = 1; }
            for (int p = 0; p < v->h.natts && !found; p++) if (!memcmp(v->h.atts[p].id, at->id, 16)) { o->srcfd = v->fd; o->off = v->h.atts[p].off; o->len = v->h.atts[p].len; found = 1; }
            if (found) no++;
        }
    VHeader h = v->h;                         /* same header and slots: it unlocks like the original */
    h.atts = NULL; h.natts = 0;
    int r = outs ? vf_write_fd(m->fds[0], &h, v->vk, (const uint8_t *)plain, plen, outs, no) : VF_ENOMEM;
    free(outs);
    sm_free(plain);
    if (r != VF_OK) reply_err(c, id, vf_strerror(r)); else reply_ok(c, id);
}

/* open another .lvault vault (a copy, another machine) and merge its entries */
static void op_import_vault(Chan *c, uint32_t id, Vault *v, const Vj *j, const VMsg *m) {
    if (m->nfds < 1) { reply_err(c, id, "no-file"); return; }
    size_t len;
    uint8_t *d = read_stream(m->fds[0], VF_MAX_BODY + (512u << 20), &len);
    if (!d) { reply_err(c, id, "too-big"); return; }
    VHeader h;
    int r = vf_parse(d, len, &h);
    if (r != VF_OK) { sm_free(d); reply_err(c, id, vf_strerror(r)); return; }
    Factors F;
    if (get_factors(j, m, m->nfds > 1 ? 1 : -1, &F)) { sm_free(d); vf_header_free(&h); reply_err(c, id, "keyfile-read"); return; }
    VFactors f = vfactors(&F);
    uint8_t vk[32];
    r = vf_open_slot(&h, 0, &f, vk, NULL);
    factors_free(&F);
    uint8_t *plain = NULL;
    size_t plen = 0;
    if (r == VF_OK) r = vf_read_body(d, len, &h, vk, &plain, &plen);
    VModel om;
    if (r == VF_OK && vm_load(&om, (const char *)plain, plen)) r = VF_ECORRUPT;
    sm_free(plain);
    if (r != VF_OK) { sm_wipe(vk, 32); sm_free(d); vf_header_free(&h); reply_err(c, id, r == VF_EBADKEY || r == VF_ENOSLOT ? "bad-key" : vf_strerror(r)); return; }
    int count = 0;
    Left left;
    uint64_t more = 0;
    for (int i = 0; i < om.n; i++) if (!vm_find(&v->m, om.e[i]->id)) for (int a = 0; a < om.e[i]->natt; a++) more += om.e[i]->att[a].size;
    if (more && !vault_room(v, more)) { vm_free(&om); sm_wipe(vk, 32); sm_free(d); vf_header_free(&h); reply_err(c, id, "too-big"); return; }
    left_init(&left);
    for (int i = 0; i < om.n; i++) {
        VEntry *e = om.e[i];
        if (e->trash) continue;                                          /* deleted: as from every other format */
        if (vm_find(&v->m, e->id)) { left.same++; continue; }            /* already there (same entry) */
        if (e->sealed || e->mailkey) { left_add(&left, e->title, "item", "own", 1); continue; }
        VjB b; vb_init(&b);
        vm_entry_json(&b, e, 1, 0);
        Vj ej; VEntry *ne = NULL; char err[64];
        if (!b.oom && !vj_parse(&ej, b.p, b.n)) { if (!vm_upsert(&v->m, &ej, 0, &ne, err, sizeof err)) count++; vj_free(&ej); }
        vb_free(&b);
        if (!ne) { left_add(&left, e->title, "item", "broken", 1); continue; }
        for (int a = 0; a < e->natt; a++) {
            int bad = 1;
            for (int p = 0; p < h.natts && bad; p++) {
                if (memcmp(h.atts[p].id, e->att[a].id, 16) || h.atts[p].off + h.atts[p].len > len) continue;
                uint8_t *pt = sm_alloc(h.atts[p].len + 1);
                if (pt && vf_att_open(vk, h.vault_id, e->att[a].id, d + h.atts[p].off, h.atts[p].len, e->att[a].nonce, e->att[a].mac, pt) == VF_OK)
                    bad = att_add_bytes(v, ne, e->att[a].name, e->att[a].mime, pt, h.atts[p].len) != 0;
                sm_free(pt);
            }
            left_file(&left, e->title, ne, e->att[a].size, bad);
        }
    }
    vm_free(&om);
    sm_wipe(vk, 32);
    sm_free(d);
    vf_header_free(&h);
    r = vault_save(v);
    if (r != VF_OK) { vb_free(&left.b); reply_err(c, id, vf_strerror(r)); return; }
    VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_ki(&b, "count", count); left_put(&b, &left); vb_close(&b, '}');
    reply(c, id, &b);
    vault_event("changed", (int)(v - vaults));
}

/* ---- slots ---- */

static int slot_index(Vault *v, const char *hid) {
    uint8_t sid[8];
    if (vault_hex(hid, sid, 8)) return -1;
    for (int i = 0; i < v->h.nslots; i++) if (!memcmp(v->h.slots[i].id, sid, 8)) return i;
    return -1;
}

static void op_slot(Chan *c, uint32_t id, Vault *v, const char *op, const Vj *j, const VMsg *m) {
    const char *no = va_outs(v, j);
    if (no) { reply_err(c, id, no); return; }
    if (!strcmp(op, "slot-del")) {
        char sid[40] = "";
        vj_getsbuf(j, 0, "slot", sid, sizeof sid);
        if (v->k) { kd_slot(c, id, v, op, 0, NULL, NULL, NULL, NULL, sid); return; }
        int si = slot_index(v, sid);
        if (si < 0) { reply_err(c, id, "no-slot"); return; }
        int others = 0;
        for (int i = 0; i < v->h.nslots; i++) if (i != si && v->h.slots[i].type != VS_RECOVERY) others++;
        if (!others) { reply_err(c, id, "last-slot"); return; }
        Ways was;
        ways_now(v, &was);
        memmove(v->h.slots + si, v->h.slots + si + 1, sizeof(VSlot) * (size_t)(v->h.nslots - si - 1));
        v->h.nslots--;
        int r = ways_save(v, &was);
        if (r != VF_OK) reply_err(c, id, vf_strerror(r)); else reply_ok(c, id);
        return;
    }
    if (v->k && !strcmp(op, "recovery-new")) { kd_slot(c, id, v, op, 0, NULL, NULL, NULL, NULL, NULL); return; }
    if (!strcmp(op, "recovery-new")) {
        int others = 0;
        for (int i = 0; i < v->h.nslots; i++) others += v->h.slots[i].type != VS_RECOVERY;
        if (others >= VF_MAX_SLOTS) { reply_err(c, id, "too-many"); return; }      /* full, and today's doesn't leave its place: there is none */
        char rec[48];
        if (vf_recovery_new(rec)) { reply_err(c, id, "random"); return; }           /* before today's is taken out */
        VFactors rf = { .recovery = rec };
        VSlot s;
        memset(&s, 0, sizeof s);
        VKdf none = { 0, 0, 0 };
        int r = vf_make_slot(&v->h, &s, VS_RECOVERY, &rf, v->vk, &none, "");
        if (r == VF_OK) {                           /* the new one is made: today's goes */
            Ways was;
            ways_now(v, &was);
            ways_drop(v, VS_RECOVERY);
            v->h.slots[v->h.nslots++] = s;
            r = ways_save(v, &was);
        }
        if (r != VF_OK) { sm_wipe(rec, sizeof rec); reply_err(c, id, vf_strerror(r)); return; }
        VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_ks(&b, "recovery", rec); vb_close(&b, '}');
        sm_wipe(rec, sizeof rec);
        reply(c, id, &b);
        return;
    }
    /* slot-add / password-change: method + factors; password-change replaces the password slot(s) */
    char method[16] = "";
    vj_getsbuf(j, 0, "method", method, sizeof method);
    int type = slot_type_of(method);
    if (!strcmp(op, "password-change")) type = VS_PASSWORD;
    if (!type || type == VS_RECOVERY || type == VS_BOTH) { reply_err(c, id, "bad-method"); return; }
    int both = v->k && kd_for_both(v);
    if (!both && v->h.nslots >= VF_MAX_SLOTS) { reply_err(c, id, "too-many"); return; }
    /* a key the vault already has, touched to go on opening it: a conversion, or the others when one is taken off */
    int keep = v == &vaults[V_MAIN] && !strcmp(op, "slot-add") && (va_armed() == VA_CONVERT || va_armed() == VA_CHANGE);
    if (keep && type == VS_FIDO2 && va_both() && vj_getb(j, 0, "new", 0)) keep = 0;      /* one the vault doesn't have, for a vault that is to need both (kd_gather_new) */
    if (v->k && !keep && type == VS_FIDO2 && !kd_proved(v)) { reply_err(c, id, "prove"); return; }      /* before asking for a touch */
    if (both && !keep && type == VS_FIDO2 && !kd_room(v)) { reply_err(c, id, "too-many"); return; }     /* the same: only a key more takes a place */
    if (type == VS_FIDO2) { fido_start(c, id, keep ? FJ_KEEP : FJ_ADD, VS_FIDO2, (int)(v - vaults), j, 0); return; }
    if (!strcmp(op, "password-change") && !v->k) {
        /* ask for the current password (even if it is unlocked) */
        char *old = vj_gets(j, 0, "old");
        VFactors of = { .password = old };
        uint8_t tmp[32];
        int ok = 0;
        for (int i = 0; old && i < v->h.nslots; i++) if (v->h.slots[i].type == VS_PASSWORD || v->h.slots[i].type == VS_SESSION) ok = 1;
        int r = ok ? vf_open_slot(&v->h, 0, &of, tmp, NULL) : VF_ENOSLOT;
        sm_wipe(tmp, sizeof tmp);
        sm_free(old);
        if (r == VF_EBADKEY) { reply_err(c, id, "bad-key"); return; }
    }
    Factors F;
    int newkey = vj_getb(j, 0, "newkey", 0);
    if ((type == VS_KEYFILE || type == VS_PASSKEY) && newkey) {
        uint8_t key[64];
        if (m->nfds < 1) { reply_err(c, id, "no-keyfile"); return; }
        if (vc_random(key, sizeof key)) { reply_err(c, id, "random"); return; }
        if (vault_write_all(m->fds[0], key, sizeof key)) { sm_wipe(key, sizeof key); reply_err(c, id, "keyfile-write"); return; }
        get_factors(j, m, -1, &F);
        vf_keyfile_hash(key, sizeof key, F.kf);
        F.has_kf = 1;
        if ((F.kraw = sm_alloc(sizeof key))) { memcpy(F.kraw, key, sizeof key); F.krawn = sizeof key; }
        sm_wipe(key, sizeof key);
    } else if (get_factors(j, m, (type == VS_KEYFILE || type == VS_PASSKEY) ? 0 : -1, &F)) { reply_err(c, id, "keyfile-read"); return; }
    VFactors f = vfactors(&F);
    char label[64] = "";
    vj_getsbuf(j, 0, "label", label, sizeof label);
    if (type == VS_KEYFILE && keep) { kd_gather(c, id, v, type, &f); factors_free(&F); return; }
    if (v->k) {
        char *old = vj_gets(j, 0, "old");
        kd_slot(c, id, v, op, type, &f, old, label, NULL, NULL);
        sm_free(old);
        factors_free(&F);
        return;
    }
    VKdf kdf;
    vf_calibrate((int)vj_getn(j, 0, "targetMs", 700), &kdf, NULL);
    VSlot s;
    memset(&s, 0, sizeof s);
    int r = vf_make_slot(&v->h, &s, type, &f, v->vk, &kdf, label);
    factors_free(&F);
    if (r != VF_OK) { reply_err(c, id, r == VF_ENOSLOT ? "missing-factor" : vf_strerror(r)); return; }
    Ways was;
    ways_now(v, &was);
    if (!strcmp(op, "password-change") || vj_getb(j, 0, "replaceSame", 0)) {
        ways_drop(v, type);
    }
    /* "password + key file" replaces the password alone (otherwise the second factor is useless) */
    if (type == VS_PASSKEY && vj_getb(j, 0, "dropPassword", 1)) ways_drop(v, VS_PASSWORD);
    v->h.slots[v->h.nslots++] = s;
    r = ways_save(v, &was);
    if (r != VF_OK) reply_err(c, id, vf_strerror(r)); else reply_ok(c, id);
}

/* ---- dispatch ---- */

static int only_here(const char *op, const Vj *j, const Vault *v) {
    char how[12] = "";
    vj_getsbuf(j, 0, "method", how, sizeof how);
    if (!strcmp(op, "key-pin") || !strcmp(op, "recovery-new") || !strcmp(op, "ways-mine")) return 1;
    if (!strcmp(op, "create")) return !strcmp(how, "both");
    if (!strcmp(op, "unlock")) return vj_get(j, 0, "anyway") >= 0;
    if (!strcmp(op, "prepare")) return vj_get(j, 0, "both") >= 0 || kd_for_both(v);
    return (!strcmp(op, "slot-add") || !strcmp(op, "slot-del") || !strcmp(op, "password-change")) && kd_for_both(v);
}

/* own: a VW_SREQ on the system channel (lord-server's own C code, never JS; vwire.h) */
static void handle_request(Chan *c, VMsg *m, int own) {
    Vj j;
    va_tick();
    vmove_tick();
    if (vj_parse(&j, m->json, m->len) || vj_type(&j, 0) != VJ_OBJ) { vj_free(&j); reply_err(c, m->id, "bad-json"); return; }
    char op[32] = "";
    vj_getsbuf(&j, 0, "op", op, sizeof op);
    uint32_t id = m->id;
    int vi = vault_of(&j);
    Vault *v = &vaults[vi];
    if (debug > 1) fprintf(stderr, "lord-vault: op %s (%s)\n", op, vi == V_MAIN ? "main" : "login");
    /* the session keyring, Mail's keys and the safes are the principal's process's alone */
    if (vault_other && (vi != V_MAIN || own || !strncmp(op, "kr-", 3) || !strncmp(op, "mailkey-", 8) || !strncmp(op, "safe-", 5))) reply_err(c, id, "denied");
    else if (elsewhere && only_here(op, &j, v)) reply_err(c, id, "not-here");
#ifdef VAULT_PROBE
    /* tests/vaults_e2e.c, never built into what is installed: what this process reaches under its own sandbox */
    else if (!strcmp(op, "probe")) {
        char how[16] = "", *p = vj_gets(&j, 0, "path");
        int yes = 0;
        vj_getsbuf(&j, 0, "how", how, sizeof how);
        if (!p) { /* */ }
        else if (!strcmp(how, "connect")) {
            struct sockaddr_un sa = { .sun_family = AF_UNIX };
            snprintf(sa.sun_path, sizeof sa.sun_path, "%s", p);
            int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            yes = s >= 0 && !connect(s, (struct sockaddr *)&sa, sizeof sa);
            if (s >= 0) close(s);
        } else if (!strcmp(how, "run")) { char *av[] = { p, NULL }; pid_t k; yes = !posix_spawn(&k, p, NULL, NULL, av, av + 1); }
        else {
            int f = openat(!strcmp(how, "beside") ? vault_dirfd : AT_FDCWD, p, !strcmp(how, "write") ? O_WRONLY | O_CREAT | O_CLOEXEC : O_RDONLY | O_CLOEXEC, 0600);
            yes = f >= 0;
            if (f >= 0) close(f);
        }
        sm_free(p);
        VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_kb(&b, "reached", yes); vb_close(&b, '}');
        reply(c, id, &b);
    }
#endif
    else if (!strcmp(op, "status")) { vault_probe(&vaults[V_MAIN]); if (!vaults[V_LOGIN].unlocked && !vault_other) vault_probe(&vaults[V_LOGIN]); VjB b; vb_init(&b); status_json(&b); reply(c, id, &b); }
    else if (!strcmp(op, "key-state")) fido_start(c, id, FJ_INFO, 0, vi, &j, 0);
    else if (!strcmp(op, "key-pin")) fido_start(c, id, FJ_PIN, 0, vi, &j, 0);
    else if (!strcmp(op, "create")) op_create(c, id, &j, m);
    else if (!strcmp(op, "unlock")) {
        char mark[65] = "";
        vj_getsbuf(&j, 0, "anyway", mark, sizeof mark);
        kd_anyway(mark);
        op_unlock(c, id, &j, m);
    }
    else if (!strcmp(op, "lock")) { vault_lock(v); reply_ok(c, id); }
    else if (!strcmp(op, "generate")) op_generate(c, id, &j);
    else if (!strcmp(op, "strength")) op_strength(c, id, &j);
    else if (!strcmp(op, "qr-scan")) op_qr_scan(c, id, m);
    else if (!strcmp(op, "calibrate")) {
        VKdf k; int ms;
        vf_calibrate((int)vj_getn(&j, 0, "targetMs", 700), &k, &ms);
        VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_ki(&b, "m", k.m_kib); vb_ki(&b, "t", k.t_cost); vb_ki(&b, "ms", ms); vb_close(&b, '}');
        reply(c, id, &b);
    }
    else if (!strcmp(op, "totp-parse")) {
        char *t = vj_gets(&j, 0, "text");
        Totp tp;
        int ok = t && !totp_parse(t, &tp);
        sm_free(t);
        VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", ok);
        if (ok) { vb_ks(&b, "issuer", tp.issuer); vb_ks(&b, "account", tp.account); vb_ki(&b, "digits", tp.digits); vb_ki(&b, "period", tp.period);
                  vb_ks(&b, "algo", tp.algo == TOTP_SHA256 ? "SHA256" : tp.algo == TOTP_SHA512 ? "SHA512" : "SHA1"); vb_kb(&b, "hotp", tp.hotp); totp_wipe(&tp); }
        vb_close(&b, '}');
        reply(c, id, &b);
    }
    else if (keyring_handle(c, id, op, &j, own)) { /* kr-* */ }
    else if (mailkeys_handle(c, id, op, &j, m, own)) { /* mailkey-* */ }
    else if (kd_handle(c, id, op, &j, v)) { /* the vault's file (vkdbx.c) */ }
    else if (safevault_handle(c, id, op, &j, m, own)) { /* safe-* */ }
    else if (!strcmp(op, "qr")) op_qr(c, id, v, &j);
    else if (!need_unlocked(c, id, v)) { /* replied "locked" */ }
    else if (vmove_handle(c, id, op, &j, v)) { /* an item to another vault, or from one: answered */ }
    else if (!strcmp(op, "list")) op_list(c, id, v);
    else if (!strcmp(op, "get")) {
        char eid[40] = "";
        vj_getsbuf(&j, 0, "id", eid, sizeof eid);
        VEntry *e = find_open(&v->m, eid);
        if (!e) reply_err(c, id, "not-found");
        else { VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_key(&b, "entry"); vm_entry_json(&b, e, vj_getb(&j, 0, "reveal", 0), vj_getb(&j, 0, "hist", 0)); vb_close(&b, '}'); reply(c, id, &b); }
    }
    else if (!strcmp(op, "reveal")) {
        char eid[40] = "", k[72] = "";
        vj_getsbuf(&j, 0, "id", eid, sizeof eid);
        vj_getsbuf(&j, 0, "k", k, sizeof k);
        int idx = (int)vj_getn(&j, 0, "i", 0);
        VEntry *e = find_open(&v->m, eid);
        const char *val = NULL;
        for (int f = 0, seen = 0; e && f < e->nf; f++) if (!strcmp(e->f[f].k, k) && seen++ == idx) { val = e->f[f].v; break; }
        if (e && e->mailkey && !strcmp(k, "private_key")) val = NULL;      /* Mail's private keys never leave (mailkeys.c) */
        if (!val) reply_err(c, id, "not-found");
        else { VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_ks(&b, "value", val); vb_close(&b, '}'); reply(c, id, &b); }
    }
    else if (!strcmp(op, "save")) {
        int et = vj_get(&j, 0, "entry");
        VEntry *e = NULL;
        char err[64], eid[40] = "";
        if (vj_type(&j, et) == VJ_OBJ) vj_getsbuf(&j, et, "id", eid, sizeof eid);
        VEntry *cur = eid[0] ? vm_find(&v->m, eid) : NULL;
        /* a sealed item is neither changed nor made here (only keyring.c's kr-set by its own owner) */
        if ((cur && cur->sealed) || vm_ui_sealed(&j, et)) reply_err(c, id, "not-found");
        /* nor one of Mail's keys: only the mailkey verbs make and change them (mailkeys.c) */
        else if ((cur && cur->mailkey) || vm_ui_mailkey(&j, et)) reply_err(c, id, "mailkey");
        else if (vm_upsert(&v->m, &j, et, &e, err, sizeof err)) reply_err(c, id, err);
        else after_change(v, c, id, e);
    }
    else if (!strcmp(op, "trash") || !strcmp(op, "restore") || !strcmp(op, "purge") || !strcmp(op, "fav") || !strcmp(op, "archive")) {
        char eid[40] = "";
        vj_getsbuf(&j, 0, "id", eid, sizeof eid);
        VEntry *e = find_open(&v->m, eid);
        if (!e) { reply_err(c, id, "not-found"); vj_free(&j); return; }
        if (!strcmp(op, "purge")) { vm_remove(&v->m, eid); e = NULL; }
        else if (!strcmp(op, "trash")) e->trash = now_s();
        else if (!strcmp(op, "restore")) e->trash = 0;
        else if (!strcmp(op, "fav")) e->fav = vj_getb(&j, 0, "on", !e->fav);
        else e->arch = vj_getb(&j, 0, "on", !e->arch);
        if (e && strcmp(op, "fav")) e->modified = now_s();
        v->m.dirty = 1;
        after_change(v, c, id, e);
    }
    else if (!strcmp(op, "empty-trash")) {
        for (int i = v->m.n - 1; i >= 0; i--) if (v->m.e[i]->trash && !v->m.e[i]->sealed) vm_remove(&v->m, v->m.e[i]->id);
        after_change(v, c, id, NULL);
    }
    else if (!strcmp(op, "set-meta") || !strcmp(op, "set-cats") || !strcmp(op, "set-tags")) {
        const char *key = op[4] == 'm' ? "meta" : op[4] == 'c' ? "cats" : "tags";
        int k = vj_get(&j, 0, key);
        int want = op[4] == 'm' ? VJ_OBJ : VJ_ARR;
        if (vj_type(&j, k) != want) { reply_err(c, id, "bad-json"); vj_free(&j); return; }
        char *raw = sm_strndup(j.s + j.t[k].start, j.t[k].end - j.t[k].start);
        char **dst = op[4] == 'm' ? &v->m.meta : op[4] == 'c' ? &v->m.cats : &v->m.tags;
        sm_free(*dst);
        *dst = raw;
        if (op[4] == 'm' && v == &vaults[V_MAIN]) v->autolock_s = (int)vj_getn(&j, k, "autolock", 300);
        after_change(v, c, id, NULL);
    }
    else if (!strcmp(op, "rename-tag")) {
        char from[128] = "", to[128] = "";
        vj_getsbuf(&j, 0, "from", from, sizeof from);
        vj_getsbuf(&j, 0, "to", to, sizeof to);
        for (int i = 0; i < v->m.n; i++) {
            VEntry *e = v->m.e[i];
            for (int t = 0; t < e->ntags; t++) if (!strcmp(e->tags[t], from)) {
                if (to[0]) { sm_free(e->tags[t]); e->tags[t] = sm_strdup(to); }
                else { sm_free(e->tags[t]); memmove(e->tags + t, e->tags + t + 1, sizeof(char *) * (size_t)(e->ntags - t - 1)); e->ntags--; t--; }
            }
            vm_refresh(e);
        }
        after_change(v, c, id, NULL);
    }
    else if (!strcmp(op, "search")) {
        char *q = vj_gets(&j, 0, "q");
        double t0 = now_ms();
        VjB ids;
        vb_init(&ids);
        vm_search_json(&ids, &v->m, q, (int)vj_getn(&j, 0, "max", 100000));
        double ms = now_ms() - t0;
        sm_free(q);
        VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_kn(&b, "ms", ms); vb_key(&b, "ids"); vb_raw(&b, ids.p ? ids.p : "[]"); vb_close(&b, '}');
        vb_free(&ids);
        reply(c, id, &b);
    }
    else if (!strcmp(op, "report")) op_report(c, id, v, m);
    else if (!strcmp(op, "totp")) op_totp(c, id, v, &j);
    else if (!strncmp(op, "att-", 4)) op_att(c, id, v, op, &j, m);
    else if (!strcmp(op, "import")) op_import(c, id, v, &j, m);
    else if (!strcmp(op, "import-vault")) op_import_vault(c, id, v, &j, m);
    else if (!strcmp(op, "export-csv")) op_export_csv(c, id, v, m);
    else if (!strcmp(op, "export-vault")) op_export_vault(c, id, v, m);
    else if (!strcmp(op, "slot-add") || !strcmp(op, "slot-del") || !strcmp(op, "password-change") || !strcmp(op, "recovery-new")) op_slot(c, id, v, op, &j, m);
    else reply_err(c, id, "unknown-op");
    vj_free(&j);
}

/* ================= control (lord-server only) ================= */

static void handle_ctl(Chan *c, VMsg *m) {
    Vj j;
    if (vj_parse(&j, m->json, m->len) || vj_type(&j, 0) != VJ_OBJ) { vj_free(&j); reply_err(c, m->id, "bad-json"); return; }
    char op[32] = "";
    vj_getsbuf(&j, 0, "op", op, sizeof op);
    if (!strcmp(op, "attach") && m->nfds >= 1 && nchans < MAX_CHANS) {
        Chan *n = &chans[nchans++];
        memset(n, 0, sizeof *n);
        n->fd = m->fds[0];
        m->fds[0] = -1;
        fcntl(n->fd, F_SETFL, O_NONBLOCK);
        n->role = ROLE_APP;
        n->serial = next_serial++;
        double tag = vj_getn(&j, 0, "tag", 0);
        n->tag = tag >= 1 && tag <= 0x7fffffff ? (unsigned)tag : 0;
        reply_ok(c, m->id);
    } else if (!strcmp(op, "app-req")) {
        /* (0.8.10, docs/TEXT-INPUT-SECRET.md "Isolated apps") A request of the Passwords app's that lord-server put
         * together: the app typed a password into a secret field, whose text is lord-server's alone, and named the
         * request it is for. {"op":"app-req","tag":<the app channel's>,"rid":<the app's request id>,"req":"<the request's
         * JSON, as a string>"}, with the request's files. It is handled exactly as if it had come on that app's own
         * channel (handle_request, VW_REQ: the app's role, the same checks, nothing of the system channel's), and the
         * answer goes to the app there under rid. Nothing is answered for a channel that is gone. */
        double tag = vj_getn(&j, 0, "tag", 0), rid = vj_getn(&j, 0, "rid", 0);
        char *req = vj_gets(&j, 0, "req");
        Chan *to = NULL;
        for (int i = 0; i < nchans && tag >= 1; i++) if (chans[i].role == ROLE_APP && chans[i].tag && chans[i].tag == (unsigned)tag) to = &chans[i];
        reply_ok(c, m->id);                         /* before the work: the request may take a key derivation's time */
        if (to && req && rid >= 1 && rid <= 0x7fffffff) {
            VMsg am = { .kind = VW_REQ, .id = (uint32_t)rid, .json = req, .len = strlen(req), .nfds = m->nfds };
            for (int i = 0; i < m->nfds; i++) { am.fds[i] = m->fds[i]; m->fds[i] = -1; }
            handle_request(to, &am, 0);
            for (int i = 0; i < am.nfds; i++) if (am.fds[i] >= 0) close(am.fds[i]);
        }
        sm_free(req);
    } else if (!strcmp(op, "lock-all")) {
        char why[16] = "";
        vj_getsbuf(&j, 0, "why", why, sizeof why);
        vault_lock(&vaults[V_MAIN]);
        if (!strcmp(why, "logout")) vault_lock(&vaults[V_LOGIN]);
        reply_ok(c, m->id);
    } else if (!strcmp(op, "move-pipe")) {
        vmove_pipe(&j, m);
        reply_ok(c, m->id);
    } else if (!strcmp(op, "here")) {
        elsewhere = !vj_getb(&j, 0, "yes", 0);
        if (elsewhere) kd_forget(&vaults[V_MAIN]);
        reply_ok(c, m->id);
    } else if (!strcmp(op, "place-changed") || !strcmp(op, "place-state")) {
        char st[16] = "";
        vj_getsbuf(&j, 0, "state", st, sizeof st);
        if (fj.busy) place_due = 1;                 /* a key is being touched: afterwards */
        else kd_place_event(op, st);
        reply_ok(c, m->id);
    } else if (!strcmp(op, "otp-key")) {
        answer_key(&j, m);
        reply_ok(c, m->id);
    } else if (vault_other && strcmp(op, "fido-device")) {
        reply_err(c, m->id, "denied");              /* from here on, only the security key is also for another vault's process */
    } else if (!strcmp(op, "session-password")) {
        char *p = vj_gets(&j, 0, "password");
        if (p) keyring_session_password(p);
        sm_free(p);
        reply_ok(c, m->id);
    } else if (!strcmp(op, "fido-device")) {
        if (fido_fd >= 0 && !fj.busy) close(fido_fd);
        fido_fd = -1;
        if (m->nfds >= 1) { fido_fd = m->fds[0]; m->fds[0] = -1; }
        vj_getsbuf(&j, 0, "name", fido_name, sizeof fido_name);
        reply_ok(c, m->id);
    } else if (!strcmp(op, "bus") && m->nfds >= 1) {
        keyring_start_bus(m->fds[0]);
        m->fds[0] = -1;
        reply_ok(c, m->id);
    } else if (safevault_ctl(op, &j, m)) {
        reply_ok(c, m->id);
    } else if (!strcmp(op, "mailpriv-done")) {
        mailkeys_done(&j, m);
        reply_ok(c, m->id);
    } else if (!strcmp(op, "prompt-done")) {
        keyring_prompt_result((unsigned)vj_getn(&j, 0, "prompt", 0), vj_getb(&j, 0, "ok", 0));
        reply_ok(c, m->id);
    } else reply_err(c, m->id, "unknown-ctl");
    vj_free(&j);
}

#ifdef VKDBX_TEST
/* tests/vkdbx_test.c: a request as if it had come from the app, the security key's thread included */
void vault_test_open(int fd) { chans[0].fd = -1; chans[0].role = ROLE_SYSTEM; chans[1].fd = fd; chans[1].role = ROLE_APP; chans[1].serial = next_serial++; nchans = 2; if (fpipe[0] < 0 && pipe2(fpipe, O_CLOEXEC)) _exit(9); fido_fd = 0; }
int vault_test_async;                  /* the key isn't touched yet: vault_test_wait ends it */
void (*vault_test_idle)(void);         /* lord-server's part, for a test that has one */
void vault_test_system(int fd) { chans[0].fd = fd; }
void vault_test_look(void) { answer_look(); }
void vault_test_late(void) { if (fj.busy && fj.kind == FJ_ANSWER && fj.until) { fj.until = 1; answer_look(); } }      /* the 90 seconds went by */
void vault_test_wait(void) { char b = 0; if (fj.busy && vault_test_idle) vault_test_idle(); while (fj.busy) if (read(fpipe[0], &b, 1) == 1 && b == 'd') fido_done(); }
int vault_test_busy(void) { return fj.busy; }
void vault_test_request(VMsg *m) {
    if (nchans < 2) return;
    handle_request(&chans[1], m, 0);
    struct pollfd pf[2];
    for (int i = 0, k; i < 1000 && (k = vmove_fds(pf)) > 0 && poll(pf, (nfds_t)k, 0) > 0; i++) vmove_ready(pf, k);
    if (!vault_test_async) vault_test_wait();
}
void vault_test_close(void) { if (nchans > 1) { close(chans[1].fd); nchans = 1; } }
void vault_test_ctl(VMsg *m) { handle_ctl(&chans[0], m); }
#endif

/* ================= startup ================= */

static void lockdown(void) {
    static const int sys[] = { SYS_mlock, SYS_munlock,
#ifdef SYS_mlock2
                               SYS_mlock2,
#endif
                               SYS_fsync, SYS_fdatasync, SYS_flock, -1 };
    int rw[2] = { vault_dirfd, -1 };
    static const char *ro[] = { NULL };
    char name[20] = "lordos-vault";
    if (vault_other) snprintf(name, sizeof name, "lordos-vault-%d", vault_other);
    SandboxHelperCfg cfg = { .name = name, .ro_paths = ro, .extra_syscalls = sys, .mem_max_mb = 1024, .rw_dir_fds = rw, .ro_dir_fds = NULL, .allow_ioctl_classes = SANDBOX_IOCTL_OTPKEY };
    int mask = sandbox_apply_helper(&cfg);
    if (debug) fprintf(stderr, "lord-vault[%d]: caja=%#x\n", getpid(), (unsigned)mask);
}

void vault_hear_system(void) {
    for (int i = 0; i < nchans; i++) if (chans[i].role == ROLE_SYSTEM) {
        VMsg m;
        while (vw_feed(chans[i].fd, &chans[i].rx, &m, &smalloc) == 1) {          /* its end is the main loop's to see */
            if (m.kind == VW_CTL) handle_ctl(&chans[i], &m);
            else if (m.kind == VW_REQ || m.kind == VW_SREQ) handle_request(&chans[i], &m, m.kind == VW_SREQ);
            vw_msg_free(&m, &smalloc);
        }
        return;
    }
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    sm_harden_process();
    debug = getenv("LORD_VAULT_DEBUG") ? atoi(getenv("LORD_VAULT_DEBUG")) + 1 : 0;
    if (debug < 0) debug = 1;
    /* nothing inherited except 0–3 */
    for (int fd = 4; fd < 1024; fd++) close(fd);
    /* 1) init: the vaults folder (and maybe the bus) */
    VMsg m;
    if (vw_recv(CTL_FD, &m, &smalloc)) return 1;
    if (m.kind != VW_CTL || m.nfds < 1) { fprintf(stderr, "lord-vault: the folder is missing\n"); return 1; }
    vault_dirfd = m.fds[0];
    m.fds[0] = -1;
    int busfd = -1;
    /* {"op":"init","bus":…,"place":…,"first":…}: the session's bus, and the socket for the vault's own file (vkdbx.h), in that order. "place":
     * false: this lord-server keeps every vault in the folder. Fewer than it says (too many files open), or neither said: we
     * don't know where the vault is, and end; the next request starts another */
    /* "other": this is one of the others' (vkdbx.h): its place among those open, for a memory limit of its own. "turn": last, the file whose lock is the turn to derive a key */
    int bus = m.json && strstr(m.json, "\"bus\":true"), place = m.json && strstr(m.json, "\"place\":true"), turn = m.json && strstr(m.json, "\"turn\":true");
    const char *oth = m.json ? strstr(m.json, "\"other\":") : NULL;
    if (oth) vault_other = oth[8] >= '1' && oth[8] <= '9' ? oth[8] - '0' : 9;
    vault_no_place = m.json && strstr(m.json, "\"place\":false");
    if (!m.json || !strstr(m.json, "\"first\":true")) kd_not_first();        /* another one ran in this session, or nobody says */
    if (m.nfds != 1 + bus + place + turn || (!place && !vault_no_place) || (vault_other && (bus || !place))) { fprintf(stderr, "lord-vault: started without all it needs\n"); return 1; }
    if (place) { vault_place_fd = m.fds[1 + bus]; m.fds[1 + bus] = -1; }
    if (bus) { busfd = m.fds[1]; m.fds[1] = -1; }
    if (turn) { turn_fd = m.fds[1 + bus + place]; m.fds[1 + bus + place] = -1; kdbx_turn = kdf_turn; }
    uint32_t init_id = m.id;
    vw_msg_free(&m, &smalloc);
    /* 2) confine ourselves before touching a vault */
    lockdown();
    if (pipe2(fpipe, O_CLOEXEC | O_NONBLOCK)) return 1;
    vg_set_lists(_binary_words_txt_start, (size_t)(_binary_words_txt_end - _binary_words_txt_start),
                 _binary_common_txt_start, (size_t)(_binary_common_txt_end - _binary_common_txt_start));
    chans[0].fd = CTL_FD;
    chans[0].role = ROLE_SYSTEM;
    chans[0].serial = next_serial++;
    nchans = 1;
    for (int i = 0; i < (vault_other ? 1 : V_COUNT); i++) vault_probe(&vaults[i]);
    if (busfd >= 0) keyring_start_bus(busfd);
    reply_ok(&chans[0], init_id);
    /* 3) loop */
    for (;;) {
        struct pollfd pf[MAX_CHANS + 5];
        int n = 0;
        for (int i = 0; i < nchans; i++) { pf[n].fd = chans[i].fd; pf[n].events = POLLIN; n++; }
        pf[n].fd = fpipe[0]; pf[n].events = POLLIN; n++;
        int bfd = keyring_bus_fd();
        if (bfd >= 0) { pf[n].fd = bfd; pf[n].events = POLLIN | (keyring_bus_wants_out() ? POLLOUT : 0); n++; }
        int sfi = safevault_fd() >= 0 ? n : -1;
        if (sfi >= 0) { pf[n].fd = safevault_fd(); pf[n].events = POLLIN; n++; }
        int mvi = n;                                         /* an item on its way to another vault, or from one (vmove.c) */
        n += vmove_fds(pf + n);
        int r = poll(pf, (nfds_t)n, 1000);
        if (r < 0 && errno != EINTR) break;
        /* auto-lock */
        Vault *mv = &vaults[V_MAIN];
        if (mv->unlocked && mv->autolock_s > 0 && !fj.busy && now_ms() - mv->last_use > mv->autolock_s * 1000.0) {
            if (debug) fprintf(stderr, "lord-vault: automatic lock\n");
            vault_lock(mv);
        }
        kd_tick(mv);
        answer_look();
        if (r <= 0) { vmove_tick(); continue; }
        if (sfi >= 0 && (pf[sfi].revents & POLLIN)) safevault_dispatch();
        int k = 0;
        for (int i = 0; i < nchans; i++, k++) {
            if (!(pf[k].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            Chan *c = &chans[i];
            for (;;) {
                VMsg msg;
                int fr = vw_feed(c->fd, &c->rx, &msg, &smalloc);
                if (fr == 0) break;
                if (fr < 0) {
                    if (c->role == ROLE_SYSTEM) { for (int v = 0; v < V_COUNT; v++) vault_lock(&vaults[v]); sm_wipe_all(); _exit(0); }
                    close(c->fd);
                    vw_rx_free(&c->rx, &smalloc);
                    /* app channel closed: remove it */
                    chans[i] = chans[--nchans];
                    i--;
                    break;
                }
                if (msg.kind == VW_CTL && c->role == ROLE_SYSTEM) handle_ctl(c, &msg);
                else if (msg.kind == VW_REQ) handle_request(c, &msg, 0);
                else if (msg.kind == VW_SREQ && c->role == ROLE_SYSTEM) handle_request(c, &msg, 1);
                vw_msg_free(&msg, &smalloc);
            }
        }
        if (pf[k].revents & POLLIN) {
            char buf[16];
            ssize_t got = read(fpipe[0], buf, sizeof buf);
            for (ssize_t i = 0; i < got; i++) {
                if (buf[i] == 't') broadcast_event("{\"ev\":\"touch\"}");
                else if (buf[i] == 'a') broadcast_event("{\"ev\":\"touch\",\"again\":true}");
                else if (buf[i] == 'd') { fido_done(); if (place_due) { place_due = 0; kd_place_event("place-changed", ""); } }
            }
        }
        k++;
        if (bfd >= 0 && k < mvi && k != sfi && (pf[k].revents & (POLLIN | POLLOUT | POLLHUP | POLLERR))) keyring_bus_dispatch();
        vmove_ready(pf + mvi, n - mvi);                      /* last: a lock that came with it goes first */
    }
    return 0;
}
