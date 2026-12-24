/* mailkeys.c — Mail's private keys in the Passwords vault (docs/MAIL-SIGN-ENCRYPT.md; approved by the maintainer on
 * 2026-11-30). lord-vault only stores and hands out key bytes; it never parses or builds a key format (lord-mailpriv
 * does, in its sandbox).
 *
 * Each key is an entry of the main vault in the system category "mailkeys" with an "x".mk object (vmodel.c marks it
 * e->mailkey). Its private_key field never leaves through a generic operation: get / list show it as "has" only,
 * reveal refuses it, save refuses to make or change such an entry, the CSV export and the vault import skip it.
 *
 * Closed verbs:
 *   lord-server's own C code only (VW_SREQ on the system channel, never a request JS wrote):
 *     mailkey-put  {kind,id,email,created,expires,name} + fds [key, public part]: a key lord-mailpriv made → a new entry
 *     mailkey-take {email,kind} + fd [the write end of a pipe]: the newest usable key of that address, written into the
 *                  pipe for one lord-mailpriv job (sign, encrypt, decrypt) → {eid,id}
 *     mailkey-list → [{eid,kind,id,email,created,expires,revoked,lost,pub}] (public parts only)
 *   the Passwords app only (its own channel: the person in a person-only window), each through lord-mailpriv:
 *     mailkey-import {kind,pass} + fd [the key file]: the file and the passphrase go to an import job; the bare key that
 *                  comes back is stored
 *     mailkey-backup {eid,pass}: the key and the passphrase go to a backup job; the encrypted copy that comes back waits here
 *     mailkey-backup {eid,made:true} + fd [the file to write]: that copy, written in the file. The file is chosen when there
 *                  is something to put in it: choosing it creates it, or empties the one that was there
 *     mailkey-revoke {eid}: a revocation (OpenPGP) → {revocation}; the entry goes to the Trash
 * A job goes to lord-server as an event on the system channel only ({"ev":"mailpriv-job"} with the descriptors: pipes
 * this process wrote the key and the passphrase into); lord-server runs lord-mailpriv and answers
 * with VW_CTL "mailpriv-done" (+ the outputs as memfds), and then the Passwords app gets its reply. */
#include "vault_int.h"
#include "smem.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define MAIN (&vaults[V_MAIN])
#define KEY_MAX (256u << 10)
#define PUB_MAX (512u << 10)
#define PASS_MAX 1024
#define PIPE_SZ (1u << 20)

enum { J_BACKUP = 1, J_REVOKE, J_IMPORT };
typedef struct { int used, type; unsigned chan; uint32_t jid, reqid; char eid[33]; time_t started; } Job;
static Job jobs[8];
static uint32_t next_jid = 1;
/* the encrypted copy just made (a sealed memfd), until its file is chosen: one, for the window that asked, ten minutes */
static struct { int fd, chanfd; char eid[33]; time_t at; } copy = { .fd = -1 };
static void copy_drop(void) { if (copy.fd >= 0) close(copy.fd); copy.fd = -1; }

static int ready(Chan *c, uint32_t id) {
    if (MAIN->unlocked) return 1;
    /* "no-vault" tells Mail that there never was a key, and a message may go unsigned: only when there is no vault */
    if (MAIN->exists != 1) vault_probe(MAIN);
    reply_err(c, id, !MAIN->exists ? "no-vault" : MAIN->exists == 1 ? "locked" : "vault-unreadable");
    return 0;
}

static void ymd(int64_t t, char out[16]) {
    out[0] = 0;
    if (t <= 0) return;
    time_t x = (time_t)t;
    struct tm tm;
    if (gmtime_r(&x, &tm)) strftime(out, 16, "%Y-%m-%d", &tm);
}

typedef struct { char kind[8], id[72], email[256]; long long created, expires; int revoked; } MkInfo;

static int mk_info(const VEntry *e, MkInfo *k) {
    memset(k, 0, sizeof *k);
    if (!e || !e->mailkey || !e->x) return 0;
    Vj j;
    if (vj_parse(&j, e->x, strlen(e->x))) return 0;
    int mk = vj_get(&j, 0, "mk");
    vj_getsbuf(&j, mk, "kind", k->kind, sizeof k->kind);
    vj_getsbuf(&j, mk, "id", k->id, sizeof k->id);
    vj_getsbuf(&j, mk, "email", k->email, sizeof k->email);
    k->created = (long long)vj_getn(&j, mk, "created", 0);
    k->expires = (long long)vj_getn(&j, mk, "expires", 0);
    k->revoked = vj_getb(&j, mk, "revoked", 0);
    vj_free(&j);
    return 1;
}

static int plain_email(const char *s) {
    size_t n = strlen(s), at = 0;
    if (!n || n > 254) return 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c == '@') { at++; continue; }
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '%' || c == '+' || c == '-')) return 0;
    }
    return at == 1;
}

static int hex_len(const char *s, size_t n) {
    if (strlen(s) != n) return 0;
    for (size_t i = 0; i < n; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return 1;
}

/* key and public text: printable ASCII and line breaks only (armor, PEM) */
static int text_ok(const uint8_t *p, size_t n) {
    if (!n) return 0;
    for (size_t i = 0; i < n; i++) if (!((p[i] >= 0x20 && p[i] < 0x7f) || p[i] == '\n' || p[i] == '\r' || p[i] == '\t')) return 0;
    return 1;
}

static const char *private_of(const VEntry *e) { return vm_field(e, "private_key"); }

static VEntry *mk_by_eid(const char *eid) {
    VEntry *e = vm_find(&MAIN->m, eid);
    return e && e->mailkey ? e : NULL;
}

/* a new entry from lord-mailpriv's key (bytes in the secrets arena) and its public part; 0 ok */
static int mk_store(const char *kind, const char *id, const char *email, long long created, long long expires, const char *name,
                    const uint8_t *key, size_t kl, const uint8_t *pub, size_t pl, char eid[33], char *err, size_t ecap) {
    int smime = !strcmp(kind, "smime");
    if ((!smime && strcmp(kind, "pgp")) || !hex_len(id, smime ? 64 : 40) || (email[0] && !plain_email(email)) || !text_ok(key, kl) ||
        (pl && !text_ok(pub, pl)) || created < 0 || expires < 0) { snprintf(err, ecap, "bad-key"); return -1; }
    for (int i = 0; i < MAIN->m.n; i++) {
        MkInfo k;
        if (!mk_info(MAIN->m.e[i], &k) || strcmp(k.id, id) || MAIN->m.e[i]->trash) continue;
        /* versions before 0.8.10.4 wrote the vault without the private keys: one that has only its public part gives its
         * place to the same key, imported again from its backup */
        const char *have = private_of(MAIN->m.e[i]);
        if (!have || !have[0]) { vm_remove(&MAIN->m, MAIN->m.e[i]->id); break; }
        snprintf(eid, 33, "%s", MAIN->m.e[i]->id);
        return 0;
    }
    char c[16], x[16], fp[100] = "", title[300];
    ymd(created, c);
    ymd(expires, x);
    for (size_t i = 0, o = 0; id[i] && o + 6 < sizeof fp; i++) {    /* "7A3F 91C2 …" for OpenPGP; SHA-256 as it is */
        fp[o++] = (char)(id[i] >= 'a' && id[i] <= 'f' ? id[i] - 32 : id[i]);
        if (!smime && i % 4 == 3 && id[i + 1]) { fp[o++] = ' '; if (i == 19) fp[o++] = ' '; }
        fp[o] = 0;
    }
    snprintf(title, sizeof title, "%s — %s", name && name[0] ? name : email[0] ? email : "Mail", smime ? "S/MIME" : "OpenPGP");
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_ks(&b, "cat", "mailkeys");
    vb_ks(&b, "title", title);
    vb_key(&b, "f");
    vb_open(&b, '[');
    struct { const char *k, *t, *v; } fs[] = { { "account", "email", email }, { "mk_kind", "text", smime ? "S/MIME" : "OpenPGP" },
                                              { "mk_fingerprint", "text", fp }, { "mk_created", "date", c }, { "mk_expires", "date", x } };
    for (size_t i = 0; i < sizeof fs / sizeof *fs; i++) {
        vb_sep(&b); vb_open(&b, '{'); vb_ks(&b, "k", fs[i].k); vb_ks(&b, "t", fs[i].t); vb_ks(&b, "v", fs[i].v); vb_close(&b, '}');
    }
    vb_sep(&b); vb_open(&b, '{'); vb_ks(&b, "k", "public_key"); vb_ks(&b, "t", "multiline"); vb_key(&b, "v"); vb_strn(&b, (const char *)pub, pl); vb_close(&b, '}');
    vb_sep(&b); vb_open(&b, '{'); vb_ks(&b, "k", "private_key"); vb_ks(&b, "t", "hidden"); vb_key(&b, "v"); vb_strn(&b, (const char *)key, kl); vb_close(&b, '}');
    vb_close(&b, ']');
    vb_key(&b, "x");
    vb_open(&b, '{');
    vb_key(&b, "mk");
    vb_open(&b, '{');
    vb_ks(&b, "kind", kind); vb_ks(&b, "id", id); vb_ks(&b, "email", email);
    vb_ki(&b, "created", created); vb_ki(&b, "expires", expires); vb_kb(&b, "revoked", 0);
    vb_close(&b, '}');
    vb_close(&b, '}');
    vb_close(&b, '}');
    Vj j;
    VEntry *e = NULL;
    int r = -1;
    if (!b.oom && !vj_parse(&j, b.p, b.n)) {
        r = vm_upsert(&MAIN->m, &j, 0, &e, err, ecap);
        vj_free(&j);
    } else snprintf(err, ecap, "memory");
    vb_free(&b);
    if (r || !e) return -1;
    snprintf(eid, 33, "%s", e->id);                         /* before saving: the items may be read again there */
    if (vault_save(MAIN) != VF_OK) { snprintf(err, ecap, "save"); return -1; }
    broadcast_event("{\"ev\":\"changed\",\"v\":\"main\"}");
    return 0;
}

/* a pipe with room for len bytes, filled and closed: its read end, or -1 */
static int filled_pipe(const void *p, size_t len) {
    int fds[2];
    if (pipe2(fds, O_CLOEXEC)) return -1;
    if (len > 65536 && fcntl(fds[1], F_SETPIPE_SZ, (int)PIPE_SZ) < (int)len) { close(fds[0]); close(fds[1]); return -1; }
    size_t o = 0;
    while (o < len) {
        ssize_t w = write(fds[1], (const char *)p + o, len - o);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) break;
        o += (size_t)w;
    }
    close(fds[1]);
    if (o != len) { close(fds[0]); return -1; }
    return fds[0];
}


/* mailkey-backup {made:true}: the copy that waits, into the person's file. All of it, or the file is left empty and said */
static void copy_write(Chan *c, uint32_t id, const Vj *j, VMsg *m) {
    char eid[40] = "";
    size_t n = 0, o = 0;
    vj_getsbuf(j, 0, "eid", eid, sizeof eid);
    int mine = copy.fd >= 0 && copy.chanfd == c->fd && !strcmp(copy.eid, eid) && time(NULL) - copy.at < 600;
    if (m->nfds < 1 || !mine) { reply_err(c, id, "helper"); return; }
    uint8_t *b = lseek(copy.fd, 0, SEEK_SET) ? NULL : vault_read_fd(copy.fd, PUB_MAX, &n);
    copy_drop();
    while (b && o < n) {
        ssize_t w = write(m->fds[0], b + o, n - o);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) break;
        o += (size_t)w;
    }
    int ok = b && n && o == n && (!fsync(m->fds[0]) || errno == EINVAL || errno == EROFS);
    if (b) sm_free(b);
    if (!ok && ftruncate(m->fds[0], 0)) { /* not a file of a disk */ }
    if (ok) reply_ok(c, id); else reply_err(c, id, "write");
}

static void list_json(VjB *b) {
    vb_key(b, "keys");
    vb_open(b, '[');
    for (int i = 0; i < MAIN->m.n; i++) {
        VEntry *e = MAIN->m.e[i];
        MkInfo k;
        if (!mk_info(e, &k)) continue;
        vb_sep(b);
        vb_open(b, '{');
        vb_ks(b, "eid", e->id); vb_ks(b, "kind", k.kind); vb_ks(b, "id", k.id); vb_ks(b, "email", k.email);
        vb_ki(b, "created", k.created); vb_ki(b, "expires", k.expires); vb_kb(b, "revoked", k.revoked); vb_kb(b, "trash", e->trash != 0);
        if (vm_mailkey_lost(e)) vb_kb(b, "lost", 1);              /* only its public part is left: Mail must not use it nor send it */
        const char *pub = vm_field(e, "public_key");
        vb_ks(b, "pub", pub ? pub : "");
        vb_close(b, '}');
    }
    vb_close(b, ']');
}

static int job_new(int type, Chan *c, uint32_t reqid, const char *eid) {
    time_t now = time(NULL);
    for (int i = 0; i < 8; i++) if (jobs[i].used && now - jobs[i].started > 120) jobs[i].used = 0;      /* lord-server never answered */
    for (int i = 0; i < 8; i++) if (!jobs[i].used) {
        jobs[i] = (Job){ 1, type, c->serial, next_jid++, reqid, "", now };
        if (!next_jid) next_jid = 1;
        if (eid) snprintf(jobs[i].eid, sizeof jobs[i].eid, "%s", eid);
        return i;
    }
    return -1;
}

/* send job i to lord-server with fds (closed here); 0 sent */
static int job_send(int i, const char *name, int *fds, int nfds) {
    char ev[160];
    snprintf(ev, sizeof ev, "{\"ev\":\"mailpriv-job\",\"job\":\"%s\",\"jid\":%u}", name, jobs[i].jid);
    int r = system_event_fds(ev, fds, nfds);
    for (int k = 0; k < nfds; k++) if (fds[k] >= 0) close(fds[k]);
    if (r) jobs[i].used = 0;
    return r;
}

int mailkeys_handle(Chan *c, uint32_t id, const char *op, const Vj *j, VMsg *m, int own) {
    if (strncmp(op, "mailkey-", 8)) return 0;
    const char *verb = op + 8;
    int system = own && c->role == ROLE_SYSTEM, app = c->role == ROLE_APP;
    if (!strcmp(verb, "list") && (system || app)) {
        if (!ready(c, id)) return 1;
        VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); list_json(&b); vb_close(&b, '}');
        reply(c, id, &b);
        return 1;
    }
    if (!strcmp(verb, "put") && system) {
        if (!ready(c, id)) return 1;
        char kind[8] = "", kid[72] = "", email[256] = "", name[128] = "", err[64] = "bad-key", eid[33];
        vj_getsbuf(j, 0, "kind", kind, sizeof kind);
        vj_getsbuf(j, 0, "id", kid, sizeof kid);
        vj_getsbuf(j, 0, "email", email, sizeof email);
        vj_getsbuf(j, 0, "name", name, sizeof name);
        size_t kl = 0, pl = 0;
        uint8_t *key = m->nfds >= 1 ? vault_read_fd(m->fds[0], KEY_MAX, &kl) : NULL;
        uint8_t *pub = m->nfds >= 2 ? vault_read_fd(m->fds[1], PUB_MAX, &pl) : NULL;
        int r = key && pub ? mk_store(kind, kid, email, (long long)vj_getn(j, 0, "created", 0), (long long)vj_getn(j, 0, "expires", 0), name,
                                      key, kl, pub, pl, eid, err, sizeof err) : -1;
        if (key) sm_free(key);
        if (pub) sm_free(pub);
        if (r) { reply_err(c, id, err); return 1; }
        VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_ks(&b, "eid", eid); vb_close(&b, '}');
        reply(c, id, &b);
        return 1;
    }
    if (!strcmp(verb, "take") && system) {
        if (!ready(c, id)) return 1;
        char kind[8] = "", email[256] = "";
        vj_getsbuf(j, 0, "kind", kind, sizeof kind);
        vj_getsbuf(j, 0, "email", email, sizeof email);
        int64_t now = (int64_t)time(NULL);
        VEntry *best = NULL;
        int lost = 0;                                    /* there is one, without its private part */
        MkInfo bk = { 0 };
        for (int i = 0; i < MAIN->m.n; i++) {
            VEntry *e = MAIN->m.e[i];
            MkInfo k;
            if (!mk_info(e, &k) || e->trash || k.revoked || strcmp(k.kind, kind) || strcmp(k.email, email) || (k.expires && k.expires <= now)) continue;
            if (vm_mailkey_lost(e)) { lost = 1; continue; }
            if (!best || k.created > bk.created) { best = e; bk = k; }
        }
        const char *key = best ? private_of(best) : NULL;
        if (!key || m->nfds < 1) { reply_err(c, id, !key && lost ? "key-lost" : "no-key"); return 1; }
        size_t kl = strlen(key);
        int sz = fcntl(m->fds[0], F_GETPIPE_SZ);
        if (sz < 0 || (size_t)sz < kl) { reply_err(c, id, "pipe"); return 1; }
        size_t o = 0;
        while (o < kl) {
            ssize_t w = write(m->fds[0], key + o, kl - o);
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) break;
            o += (size_t)w;
        }
        close(m->fds[0]);
        m->fds[0] = -1;
        if (o != kl) { reply_err(c, id, "pipe"); return 1; }
        VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_ks(&b, "eid", best->id); vb_ks(&b, "id", bk.id); vb_close(&b, '}');
        reply(c, id, &b);
        return 1;
    }
    /* the person, in the Passwords app */
    if (!app) { reply_err(c, id, "denied"); return 1; }
    /* before the lock is looked at: it may have locked while the file was chosen, and the copy is encrypted already */
    if (!strcmp(verb, "backup") && vj_getb(j, 0, "made", 0)) { copy_write(c, id, j, m); return 1; }
    if (!ready(c, id)) return 1;
    char *pass = vj_gets(j, 0, "pass");
    size_t pl = pass ? strlen(pass) : 0;
    int r = 1;
    if (!strcmp(verb, "import")) {
        char kind[8] = "";
        vj_getsbuf(j, 0, "kind", kind, sizeof kind);
        int i = (strcmp(kind, "pgp") && strcmp(kind, "smime")) || m->nfds < 1 || pl > PASS_MAX ? -2 : job_new(J_IMPORT, c, id, NULL);
        if (i == -2) reply_err(c, id, "bad-request");
        else if (i < 0) reply_err(c, id, "busy");
        else {
            int fds[2] = { m->fds[0], filled_pipe(pass ? pass : "", pl) };
            m->fds[0] = -1;
            if (fds[1] < 0) { close(fds[0]); jobs[i].used = 0; reply_err(c, id, "helper"); }
            else if (job_send(i, !strcmp(kind, "pgp") ? "import-pgp" : "import-smime", fds, 2)) reply_err(c, id, "helper");
        }
    } else if (!strcmp(verb, "backup") || !strcmp(verb, "revoke")) {
        char eid[40] = "";
        vj_getsbuf(j, 0, "eid", eid, sizeof eid);
        VEntry *e = mk_by_eid(eid);
        MkInfo k;
        int backup = verb[0] == 'b';
        const char *key = e ? private_of(e) : NULL;
        if (!e || !mk_info(e, &k) || !key) reply_err(c, id, "not-found");
        else if (!key[0] && (backup || !strcmp(k.kind, "pgp"))) reply_err(c, id, "key-lost");
        else if (backup && (m->nfds || pl < 1 || pl > PASS_MAX)) reply_err(c, id, "bad-request");
        else if (!backup && strcmp(k.kind, "pgp")) {
            /* an S/MIME certificate is revoked by its authority: here it only goes to the Trash */
            e->trash = (int64_t)time(NULL);
            MAIN->m.dirty = 1;
            if (vault_save(MAIN) != VF_OK) reply_err(c, id, "save");
            else { reply_ok(c, id); broadcast_event("{\"ev\":\"changed\",\"v\":\"main\"}"); }
        } else {
            int i = job_new(backup ? J_BACKUP : J_REVOKE, c, id, eid);
            if (i < 0) reply_err(c, id, "busy");
            else {
                int kfd = filled_pipe(key, strlen(key));
                int fds[2] = { kfd, backup ? filled_pipe(pass, pl) : -1 };
                if (backup) copy_drop();
                const char *name = backup ? (!strcmp(k.kind, "pgp") ? "backup-pgp" : "backup-smime") : "revoke-pgp";
                if (kfd < 0 || (backup && fds[1] < 0)) {
                    for (int q = 0; q < 2; q++) if (fds[q] >= 0) close(fds[q]);
                    jobs[i].used = 0;
                    reply_err(c, id, "helper");
                } else if (job_send(i, name, fds, backup ? 2 : 1)) reply_err(c, id, "helper");     /* it closed them */
            }
        }
    } else r = 0;
    if (pass) { sm_wipe(pass, pl); sm_free(pass); }
    if (!r) reply_err(c, id, "unknown-op");
    return 1;
}

/* lord-server's answer to a job: {"op":"mailpriv-done","jid","ans":{…}} + outputs (memfds) */
void mailkeys_done(const Vj *j, VMsg *m) {
    uint32_t jid = (uint32_t)vj_getn(j, 0, "jid", 0);
    int i = -1;
    for (int k = 0; k < 8; k++) if (jobs[k].used && jobs[k].jid == jid) i = k;
    if (i < 0) return;
    Job jb = jobs[i];
    jobs[i].used = 0;
    Chan *c = vault_chan_by_serial(jb.chan);
    int ans = vj_get(j, 0, "ans");
    char err[40] = "";
    vj_getsbuf(j, ans, "error", err, sizeof err);
    if (!c) return;                                      /* the Passwords app went away */
    if (err[0]) { reply_err(c, jb.reqid, err); return; }
    if (jb.type == J_BACKUP) {
        if (m->nfds < 1) { reply_err(c, jb.reqid, "helper"); return; }
        copy_drop();
        copy.fd = m->fds[0];
        m->fds[0] = -1;
        copy.chanfd = c->fd;
        copy.at = time(NULL);
        snprintf(copy.eid, sizeof copy.eid, "%s", jb.eid);
        reply_ok(c, jb.reqid);
        return;
    }
    if (!MAIN->unlocked) { reply_err(c, jb.reqid, "locked"); return; }
    if (jb.type == J_REVOKE) {
        VEntry *e = mk_by_eid(jb.eid);
        size_t rl = 0;
        uint8_t *rev = m->nfds >= 1 ? vault_read_fd(m->fds[0], PUB_MAX, &rl) : NULL;
        if (!e || !rev || !text_ok(rev, rl)) { if (rev) sm_free(rev); reply_err(c, jb.reqid, "helper"); return; }
        /* the entry keeps its public key with the revocation, is marked revoked and goes to the Trash */
        char *x = sm_alloc(strlen(e->x) + 32);
        if (x) {
            const char *p = strstr(e->x, "\"revoked\":false");
            if (p) { size_t a = (size_t)(p - e->x); memcpy(x, e->x, a); strcpy(x + a, "\"revoked\":true"); strcat(x, p + 15); sm_free(e->x); e->x = x; }
            else sm_free(x);
        }
        for (int f = 0; f < e->nf; f++) if (!strcmp(e->f[f].k, "public_key")) { sm_free(e->f[f].v); e->f[f].v = sm_strndup((const char *)rev, rl); }
        vm_refresh(e);
        e->trash = (int64_t)time(NULL);
        e->modified = e->trash;
        MAIN->m.dirty = 1;
        int bad = vault_save(MAIN) != VF_OK;
        if (bad) { sm_free(rev); reply_err(c, jb.reqid, "save"); return; }
        VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_key(&b, "revocation"); vb_strn(&b, (const char *)rev, rl); vb_close(&b, '}');
        sm_free(rev);
        reply(c, jb.reqid, &b);
        broadcast_event("{\"ev\":\"changed\",\"v\":\"main\"}");
        return;
    }
    /* an import: the bare key (fd 0) and its public part (fd 1) */
    char kind[8] = "", kid[72] = "", email[256] = "", eid[33], e2[64] = "bad-key";
    vj_getsbuf(j, ans, "kind", kind, sizeof kind);
    vj_getsbuf(j, ans, "id", kid, sizeof kid);
    vj_getsbuf(j, ans, "email", email, sizeof email);
    size_t kl = 0, pl = 0;
    uint8_t *key = m->nfds >= 1 ? vault_read_fd(m->fds[0], KEY_MAX, &kl) : NULL;
    uint8_t *pub = m->nfds >= 2 ? vault_read_fd(m->fds[1], PUB_MAX, &pl) : NULL;
    int r = key && pub ? mk_store(kind, kid, email, (long long)vj_getn(j, ans, "created", 0), (long long)vj_getn(j, ans, "expires", 0), NULL,
                                  key, kl, pub, pl, eid, e2, sizeof e2) : -1;
    if (key) sm_free(key);
    if (pub) sm_free(pub);
    if (r) { reply_err(c, jb.reqid, e2); return; }
    VjB b; vb_init(&b); vb_open(&b, '{'); vb_kb(&b, "ok", 1); vb_ks(&b, "eid", eid); vb_ks(&b, "kind", kind); vb_ks(&b, "id", kid); vb_close(&b, '}');
    reply(c, jb.reqid, &b);
}
