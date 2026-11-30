/* mailkeys.c — lord-server's part of Mail's keys (mailkeys.h, docs/MAIL-SIGN-ENCRYPT.md; approved by the maintainer on
 * 2026-11-30).
 *
 * lord-server runs every lord-mailpriv job (mailprivc.c) and is the only one that talks to both lord-maild and lord-vault,
 * but it never reads a private key or a passphrase: lord-vault writes them into pipes whose read ends go straight to
 * the helper (mailkey-take for lord-maild's jobs; the vault's own "mailpriv-job" events for the Passwords app's).
 *
 * lord-maild's jobs (MR_CRYPTO → MQ_CRYPTORES):
 *   list                      the public parts of the person's keys (vault mailkey-list)
 *   lookup-pgp / lookup-smime which recipients have a public key or certificate (no private key)
 *   sign-* / encrypt-*        only on a grant from Send pressed in Mail with Signed / Encrypted on
 *   decrypt-*                 only on a grant from Decrypt pressed in Mail
 *   gen-pgp                   only on a grant from Create Key in Mail; the new key goes straight into the vault
 * The account's address comes from the accounts file (mail_account_info), never from lord-maild, and picks the key.
 * Grants are given by mailkeys_gate, on Mail's own request, never while an AI agent owns the input (Hands), last two
 * minutes and are used once. lord-vault's jobs (import, backup, revoke) come only from the Passwords app's own channel
 * to the vault (the person, in a person-only window); they need no grant here. */
#include "mailkeys.h"
#include "mailc.h"
#include "mailprivc.h"
#include "mailprivp.h"
#include "mailsigp.h"
#include "../sec/json.h"
#include "../vault/vclient.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define GRANT_S 120
#define PIPE_SZ (1 << 20)

enum { G_SIGN = 1, G_ENCRYPT = 2, G_DECRYPT = 4, G_CREATE = 8 };
typedef struct { char acct[40]; int what; time_t until; } Grant;
static Grant grants[16];
static pthread_mutex_t gmu = PTHREAD_MUTEX_INITIALIZER;
static int running;

static void grant(const char *acct, int what) {
    time_t now = time(NULL);
    pthread_mutex_lock(&gmu);
    for (int bit = 1; bit <= G_CREATE; bit <<= 1) {
        if (!(what & bit)) continue;
        int slot = -1;
        for (int i = 0; i < 16 && slot < 0; i++) if (!grants[i].what || grants[i].until < now) slot = i;
        if (slot < 0) slot = 0;
        snprintf(grants[slot].acct, sizeof grants[slot].acct, "%s", acct);
        grants[slot].what = bit;
        grants[slot].until = now + GRANT_S;
    }
    pthread_mutex_unlock(&gmu);
}

static int take_grant(const char *acct, int what) {
    time_t now = time(NULL);
    int ok = 0;
    pthread_mutex_lock(&gmu);
    for (int i = 0; i < 16 && !ok; i++)
        if (grants[i].what == what && grants[i].until >= now && !strcmp(grants[i].acct, acct)) { grants[i].what = 0; ok = 1; }
    pthread_mutex_unlock(&gmu);
    return ok;
}

static int acct_ok(const char *a) {
    if (!a || !*a || strlen(a) >= 40) return 0;
    for (const char *p = a; *p; p++) if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '_')) return 0;
    return 1;
}

int mailkeys_gate(const char *json, size_t len, int agent_input, const char **code) {
    *code = NULL;
    JDoc d;
    if (!json || json_parse(json, len, &d, NULL, 0)) return 0;          /* not ours to judge: lord-maild refuses it */
    const char *op = json_str(d.root, "op"), *acct = json_str(d.root, "acct");
    int what = 0;
    if (op && !strcmp(op, "send")) {
        const JVal *c = json_get(d.root, "crypto");
        if (c && c->type == J_OBJ) {
            const char *sg = json_str(c, "sign");
            if (sg && (!strcmp(sg, "pgp") || !strcmp(sg, "smime"))) what |= G_SIGN;
            if (json_bool(c, "encrypt", 0)) what |= G_ENCRYPT;
        }
    } else if (op && !strcmp(op, "decrypt")) what = G_DECRYPT;
    else if (op && !strcmp(op, "crypto-create")) what = G_CREATE;
    int r = 0;
    if (what) {
        if (agent_input) { *code = "hands"; r = -1; }
        else if (!acct_ok(acct)) { *code = "sys.badArgument"; r = -1; }
        else grant(acct, what);
    }
    json_free(&d);
    return r;
}

/* a foreign memfd from lord-maild: sealed against shrinking, at most max bytes */
static int sealed_ok(int fd, size_t max) {
    if (fd < 0) return 0;
    int seals = fcntl(fd, F_GET_SEALS);
    struct stat st;
    return seals >= 0 && (seals & F_SEAL_SHRINK) && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size >= 0 && (size_t)st.st_size <= max;
}

/* the account's key from the vault into a pipe: its read end (for the helper's fd 3), or -1 with err */
static int take_key(const char *email, int smime, char *err, size_t ecap) {
    int p[2];
    if (pipe2(p, O_CLOEXEC)) { snprintf(err, ecap, "pipe"); return -1; }
    fcntl(p[1], F_SETPIPE_SZ, PIPE_SZ);
    char j[400];
    snprintf(j, sizeof j, "{\"op\":\"mailkey-take\",\"kind\":\"%s\",\"email\":\"%s\"}", smime ? "smime" : "pgp", email);
    char *rep = NULL;
    size_t rl = 0;
    int w = p[1];
    int r = vc_request_wait_fds(j, strlen(j), &w, 1, &rep, &rl, 15000);
    if (r || !rep || !strstr(rep, "\"ok\":true")) {
        const char *e = rep ? strstr(rep, "\"error\":\"") : NULL;
        if (e) { e += 9; size_t n = strcspn(e, "\""); snprintf(err, ecap, "%.*s", (int)(n < 31 ? n : 31), e); }
        else snprintf(err, ecap, "vault");
        if (rep) { explicit_bzero(rep, rl); free(rep); }
        close(p[0]);
        return -1;
    }
    explicit_bzero(rep, rl);
    free(rep);
    return p[0];
}

static int memfd_text(const char *name, const char *s) {
    int fd = memfd_create(name, MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return -1;
    size_t n = strlen(s);
    if (n && write(fd, s, n) != (ssize_t)n) { close(fd); return -1; }
    fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
    lseek(fd, 0, SEEK_SET);
    return fd;
}

/* ---- lord-maild's jobs ---- */

typedef struct { uint32_t id; char *json; size_t len; int fds[4], nfds; } CReq;

static void reply_err(uint32_t id, const char *code) {
    char j[96];
    snprintf(j, sizeof j, "{\"error\":\"%s\"}", code);
    mail_crypto_reply(id, j, -1);
}

static void run_maild_job(CReq *q) {
    JDoc d;
    if (!q->json || json_parse(q->json, q->len, &d, NULL, 0)) { reply_err(q->id, "request"); return; }
    const char *job = json_str(d.root, "job"), *acct = json_str(d.root, "acct");
    char helper[PATH_MAX], err[40] = "";
    if (job && !strcmp(job, "list")) {
        const char *j = "{\"op\":\"mailkey-list\"}";
        char *rep = NULL;
        size_t rl = 0;
        if (vc_request_wait(j, strlen(j), &rep, &rl, 15000) || !rep) reply_err(q->id, "vault");
        else mail_crypto_reply(q->id, rep, -1);          /* public parts only (vault/mailkeys.c list_json) */
        free(rep);
        json_free(&d);
        return;
    }
    int jb = mailpriv_job_of(job);
    int g = jb == MP_GEN_PGP ? G_CREATE : jb == MP_SIGN_PGP || jb == MP_SIGN_SMIME ? G_SIGN : jb == MP_ENCRYPT_PGP || jb == MP_ENCRYPT_SMIME ? G_ENCRYPT
          : jb == MP_DECRYPT_PGP || jb == MP_DECRYPT_SMIME ? G_DECRYPT : jb == MP_LOOKUP_PGP || jb == MP_LOOKUP_SMIME ? 0 : -1;
    /* which of lord-maild's memfds each job takes: in, keys, args */
    int want_in = g == G_SIGN || g == G_ENCRYPT || g == G_DECRYPT, want_keys = g == G_ENCRYPT || jb == MP_DECRYPT_PGP || g == 0,
        want_args = g == G_ENCRYPT || g == 0;
    int need = want_in + want_keys + want_args;
    MailAcctInfo ai;
    char email[256] = "";
    if (g < 0 || !acct_ok(acct)) { reply_err(q->id, "request"); json_free(&d); return; }
    if (g && (mail_account_info(acct, &ai) || !mailsig_email_norm(ai.email, email, sizeof email))) { reply_err(q->id, "account"); json_free(&d); return; }
    if (q->nfds != need) { reply_err(q->id, "request"); json_free(&d); return; }
    for (int i = 0; i < q->nfds; i++) if (!sealed_ok(q->fds[i], MAILPRIV_IN_MAX)) { reply_err(q->id, "request"); json_free(&d); return; }
    if (g && !take_grant(acct, g)) {
        fprintf(stderr, "lord-server: Mail key job '%s' refused: no action of the person's asked for it\n", job);
        reply_err(q->id, "no-grant");
        json_free(&d);
        return;
    }
    if (mailpriv_helper_path(helper, sizeof helper)) { reply_err(q->id, "helper"); json_free(&d); return; }
    MailPrivFds f = { -1, -1, -1, -1, -1 };
    int k = 0, own_args = -1;
    if (want_in) f.in = q->fds[k++];
    if (want_keys) f.keys = q->fds[k++];
    if (want_args) f.args = q->fds[k++];
    if (jb == MP_GEN_PGP) {
        char name[128] = "", a[600];
        const char *n = json_str(d.root, "name");
        if (n) for (size_t i = 0, o = 0; n[i] && o < sizeof name - 1; i++) if ((unsigned char)n[i] >= 0x20 && n[i] != '<' && n[i] != '>' && n[i] != 0x7f) { name[o++] = n[i]; name[o] = 0; }
        double days = json_num(d.root, "days", 730);
        if (days < 0 || days > 3650) days = 730;
        snprintf(a, sizeof a, "%s\n%s\n%d\n", name, email, (int)days);
        f.args = own_args = memfd_text("lord-mailpriv-args", a);
    }
    if (mailpriv_job_needs_key(jb) && (f.key = take_key(email, mailpriv_job_smime(jb), err, sizeof err)) < 0) {
        reply_err(q->id, err[0] ? err : "no-key");
        if (own_args >= 0) close(own_args);
        json_free(&d);
        return;
    }
    MailPrivAnswer a;
    int o1 = -1, o2 = -1;
    mailpriv_run(helper, jb, (int64_t)time(NULL), &f, &a, &o1, &o2);
    if (f.key >= 0) close(f.key);
    if (own_args >= 0) close(own_args);
    char aj[MAILPRIV_LINE_MAX + 200], j[MAILPRIV_LINE_MAX + 400];
    mailpriv_answer_json(&a, aj, sizeof aj);
    if (jb == MP_GEN_PGP && a.type == MPA_KEY && o1 >= 0 && o2 >= 0) {
        /* the new key goes straight into the vault: lord-server never reads it */
        char put[800], nm[128] = "";
        const char *n = json_str(d.root, "name");
        if (n) for (size_t i = 0, o = 0; n[i] && o < sizeof nm - 1; i++) if ((unsigned char)n[i] >= 0x20 && n[i] != '"' && n[i] != '\\' && n[i] != 0x7f) { nm[o++] = n[i]; nm[o] = 0; }
        snprintf(put, sizeof put, "{\"op\":\"mailkey-put\",\"kind\":\"pgp\",\"id\":\"%s\",\"email\":\"%s\",\"created\":%lld,\"expires\":%lld,\"name\":\"%s\"}",
                 a.id, a.email, (long long)a.created, (long long)a.expires, nm);
        int fds[2] = { o1, o2 };
        o1 = o2 = -1;
        char *rep = NULL;
        size_t rl = 0;
        if (vc_request_wait_fds(put, strlen(put), fds, 2, &rep, &rl, 15000) || !rep || !strstr(rep, "\"ok\":true")) {
            const char *e = rep ? strstr(rep, "\"error\":\"") : NULL;
            char code[40] = "vault";
            if (e) { e += 9; size_t n2 = strcspn(e, "\""); snprintf(code, sizeof code, "%.*s", (int)(n2 < 31 ? n2 : 31), e); }
            reply_err(q->id, code);
        } else {
            snprintf(j, sizeof j, "{\"ans\":%s}", aj);
            mail_crypto_reply(q->id, j, -1);
        }
        free(rep);
    } else {
        snprintf(j, sizeof j, "{\"ans\":%s}", aj);
        mail_crypto_reply(q->id, j, a.type == MPA_ERROR ? -1 : o1);
    }
    if (o1 >= 0) close(o1);
    if (o2 >= 0) close(o2);
    json_free(&d);
}

static void *maild_thread(void *arg) {
    CReq *q = arg;
    run_maild_job(q);
    for (int i = 0; i < q->nfds; i++) if (q->fds[i] >= 0) close(q->fds[i]);
    free(q->json);
    free(q);
    __atomic_sub_fetch(&running, 1, __ATOMIC_ACQ_REL);
    return NULL;
}

static void on_crypto(uint32_t id, const char *json, size_t len, int *fds, int nfds) {
    CReq *q = nfds <= 4 && __atomic_load_n(&running, __ATOMIC_ACQUIRE) < 3 ? calloc(1, sizeof *q) : NULL;
    if (!q || !(q->json = json ? strndup(json, len) : NULL)) { free(q); reply_err(id, "busy"); return; }
    q->id = id;
    q->len = len;
    for (int i = 0; i < nfds; i++) { q->fds[i] = fds[i]; fds[i] = -1; }
    q->nfds = nfds;
    __atomic_add_fetch(&running, 1, __ATOMIC_ACQ_REL);
    pthread_t t;
    if (pthread_create(&t, NULL, maild_thread, q)) {
        __atomic_sub_fetch(&running, 1, __ATOMIC_ACQ_REL);
        for (int i = 0; i < q->nfds; i++) if (q->fds[i] >= 0) close(q->fds[i]);
        free(q->json);
        free(q);
        reply_err(id, "busy");
        return;
    }
    pthread_detach(t);
}

/* ---- lord-vault's jobs (the Passwords app) ---- */

typedef struct { int job; unsigned jid; int fds[3], nfds; } VReq;

static int write_all(int fd, const char *p, size_t n) {
    for (size_t o = 0; o < n;) {
        ssize_t w = write(fd, p + o, n - o);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        o += (size_t)w;
    }
    return 0;
}

static void *vault_thread(void *arg) {
    VReq *q = arg;
    char helper[PATH_MAX], aj[MAILPRIV_LINE_MAX + 200], j[MAILPRIV_LINE_MAX + 300];
    MailPrivAnswer a;
    memset(&a, 0, sizeof a);
    a.type = MPA_ERROR;
    snprintf(a.reason, sizeof a.reason, "helper");
    int o1 = -1, o2 = -1;
    MailPrivFds f = { -1, -1, -1, -1, -1 };
    int backup = q->job == MP_BACKUP_PGP || q->job == MP_BACKUP_SMIME, import = q->job == MP_IMPORT_PGP || q->job == MP_IMPORT_SMIME;
    if (backup && q->nfds == 3) { f.key = q->fds[0]; f.pass = q->fds[1]; }
    else if (q->job == MP_REVOKE_PGP && q->nfds == 1) f.key = q->fds[0];
    else if (import && q->nfds == 2) { f.in = q->fds[0]; f.pass = q->fds[1]; }
    else goto done;
    if (!mailpriv_helper_path(helper, sizeof helper)) mailpriv_run(helper, q->job, (int64_t)time(NULL), &f, &a, &o1, &o2);
    if (backup && a.type == MPA_OK) {
        /* the encrypted backup into the person's file */
        struct stat st;
        char *buf = NULL;
        int bad = o1 < 0 || fstat(o1, &st) || st.st_size <= 0 || !(buf = malloc((size_t)st.st_size));
        if (!bad) bad = pread(o1, buf, (size_t)st.st_size, 0) != st.st_size || ftruncate(q->fds[2], 0) || lseek(q->fds[2], 0, SEEK_SET) ||
                        write_all(q->fds[2], buf, (size_t)st.st_size);
        free(buf);
        if (bad) { a.type = MPA_ERROR; snprintf(a.reason, sizeof a.reason, "write"); }
    }
done:
    mailpriv_answer_json(&a, aj, sizeof aj);
    snprintf(j, sizeof j, "{\"op\":\"mailpriv-done\",\"jid\":%u,\"ans\":%s}", q->jid, aj);
    int out[2], no = 0;
    if (a.type != MPA_ERROR && !backup) { if (o1 >= 0) { out[no++] = o1; o1 = -1; } if (import && o2 >= 0) { out[no++] = o2; o2 = -1; } }
    vc_ctl_fds(j, out, no);
    if (o1 >= 0) close(o1);
    if (o2 >= 0) close(o2);
    for (int i = 0; i < q->nfds; i++) if (q->fds[i] >= 0) close(q->fds[i]);
    free(q);
    return NULL;
}

static int on_vault_job(const char *json, size_t len, int *fds, int nfds) {
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) return 0;
    int job = mailpriv_job_of(json_str(d.root, "job"));
    unsigned jid = (unsigned)json_num(d.root, "jid", 0);
    json_free(&d);
    if (!(job == MP_IMPORT_PGP || job == MP_IMPORT_SMIME || job == MP_BACKUP_PGP || job == MP_BACKUP_SMIME || job == MP_REVOKE_PGP) || nfds > 3) return 0;
    VReq *q = calloc(1, sizeof *q);
    if (!q) return 0;
    q->job = job;
    q->jid = jid;
    for (int i = 0; i < nfds; i++) { q->fds[i] = fds[i]; fds[i] = -1; }
    q->nfds = nfds;
    pthread_t t;
    if (pthread_create(&t, NULL, vault_thread, q)) {
        for (int i = 0; i < nfds; i++) { fds[i] = q->fds[i]; }
        free(q);
        return 0;
    }
    pthread_detach(t);
    return 1;
}

void mailkeys_init(void) {
    mail_set_crypto_hook(on_crypto);
    vc_set_job_hook(on_vault_job);
}
