/* mailsigd.c — lord-maild's side of Mail's signature checks (docs/MAIL.md "Signatures"): the person's OpenPGP public
 * keys for Mail (keys/ in Mail's cache folder, imported from Settings → Security), and the "sig-verify" request, which
 * sends the signed parts to lord-server as sealed memfds (MR_SIGCHECK) and waits for lord-mailsig's answer (MQ_SIGRES).
 * lord-maild never verifies anything itself and links no signature code. */
#include "maild.h"
#include "proto.h"
#include "mailsigp.h"
#include "../doc/wire.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define KEYS_MAX 200                    /* imported public keys */
#define KEY_MAX (256u << 10)            /* one key block */

/* ---- waiting for lord-server's answer ---- */

typedef struct { uint32_t id; int done, fd; char json[MAILSIG_LINE_MAX + 128]; } SPend;
#define BODY_MAX (2u << 20)            /* a clearsigned text shown as verified */
static SPend spend[8];
static pthread_mutex_t smu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t scv = PTHREAD_COND_INITIALIZER;
static uint32_t next_id = 1;

void sig_on_result(uint32_t id, const char *json, size_t len, int *fd) {
    pthread_mutex_lock(&smu);
    for (int i = 0; i < 8; i++) {
        if (spend[i].id != id || spend[i].done) continue;
        spend[i].done = 1;
        if (fd && *fd >= 0) { spend[i].fd = *fd; *fd = -1; }
        snprintf(spend[i].json, sizeof spend[i].json, "%.*s", (int)(len < sizeof spend[i].json ? len : sizeof spend[i].json - 1), json ? json : "");
    }
    pthread_cond_broadcast(&scv);
    pthread_mutex_unlock(&smu);
}

static int keyring_fd_of(const char *ext);
static int keyring_fd(void) { return keyring_fd_of(".asc"); }
int mail_pubkeys_fd(int smime) { return keyring_fd_of(smime ? ".pem" : ".asc"); }

/* the keyring for lord-mailsig / lord-mailpriv: every imported key (ext ".asc") or certificate (".pem"), one after the other */
static int keyring_fd_of(const char *ext) {
    JBuf b;
    jb_init(&b);
    DIR *d = NULL;
    int dfd = fs_open_dir("keys");
    if (dfd >= 0) d = fdopendir(dfd);
    for (struct dirent *e; d && (e = readdir(d)) && b.n < MAILSIG_KEYS_MAX;) {
        size_t nl = strlen(e->d_name);
        if (nl != 20 || strcmp(e->d_name + 16, ext)) continue;
        char rel[40], *t;
        size_t n;
        snprintf(rel, sizeof rel, "keys/%s", e->d_name);
        if ((t = fs_read(rel, &n, KEY_MAX))) {
            if (b.n + n + 1 <= MAILSIG_KEYS_MAX) { jb_rawn(&b, t, n); jb_raw(&b, "\n"); }
            free(t);
        }
    }
    if (d) closedir(d);
    else if (dfd >= 0) close(dfd);
    int fd = b.oom ? -1 : doc_memfd("lord-maild-keys", b.p ? b.p : "", b.n);
    jb_free(&b);
    return fd;
}

/* one check through lord-server; the answer's JSON into out (or an error JSON) */
static void sig_check(int kind, int mode, const char *from, const char *data, size_t dl, const char *sig, size_t sl, char *out, size_t cap,
                      char **body, size_t *blen) {
    *body = NULL;
    *blen = 0;
    snprintf(out, cap, "{\"status\":\"error\",\"reason\":\"helper\"}");
    int fds[3] = { doc_memfd("lord-maild-signed", data, dl), mode == MAILSIG_DETACHED ? doc_memfd("lord-maild-sig", sig, sl) : -1,
                   kind == MAILSIG_PGP ? keyring_fd() : -1 };
    int nf = 0, ok = fds[0] >= 0 && (mode != MAILSIG_DETACHED || fds[1] >= 0);
    int send[3];
    for (int i = 0; i < 3; i++) if (fds[i] >= 0) send[nf++] = fds[i];
    pthread_mutex_lock(&smu);
    int slot = -1;
    for (int i = 0; i < 8; i++) if (!spend[i].id) { slot = i; break; }
    uint32_t id = 0;
    if (slot >= 0 && ok) { id = next_id++; if (!id) id = next_id++; spend[slot] = (SPend){ id, 0, -1, "" }; }
    pthread_mutex_unlock(&smu);
    if (id) {
        JBuf j;
        jb_init(&j);
        jb_printf(&j, "{\"kind\":\"%s\",\"mode\":\"%s\",\"keys\":%s,\"from\":", kind == MAILSIG_SMIME ? "smime" : "pgp",
                  mode == MAILSIG_CLEAR ? "clear" : mode == MAILSIG_OPAQUE ? "opaque" : "detached", fds[2] >= 0 ? "true" : "false");
        jb_str(&j, from ? from : "");
        jb_raw(&j, "}");
        if (!j.oom) channel_send_fds(MR_SIGCHECK, id, j.p, j.n, send, nf);
        jb_free(&j);
        struct timespec dlm;
        clock_gettime(CLOCK_REALTIME, &dlm);
        dlm.tv_sec += 30;
        pthread_mutex_lock(&smu);
        while (!spend[slot].done) if (pthread_cond_timedwait(&scv, &smu, &dlm) == ETIMEDOUT) break;
        if (spend[slot].done && spend[slot].json[0] == '{') snprintf(out, cap, "%s", spend[slot].json);
        else snprintf(out, cap, "{\"status\":\"error\",\"reason\":\"timeout\"}");
        int bfd = spend[slot].fd;
        spend[slot].fd = -1;
        spend[slot].id = 0;
        pthread_mutex_unlock(&smu);
        /* the clearsigned text exactly as lord-mailsig verified it (a sealed memfd from lord-server) */
        long sz = bfd >= 0 ? doc_check_sealed(bfd, 0) : -1;
        if (sz > 0 && (size_t)sz <= BODY_MAX && mode == MAILSIG_CLEAR && (*body = malloc((size_t)sz + 1))) {
            size_t n = 0;
            while (n < (size_t)sz) { ssize_t r = pread(bfd, *body + n, (size_t)sz - n, (off_t)n); if (r < 0 && errno == EINTR) continue; if (r <= 0) break; n += (size_t)r; }
            if (n == (size_t)sz) { (*body)[n] = 0; *blen = n; } else { free(*body); *body = NULL; }
        }
        if (bfd >= 0) close(bfd);
    } else if (slot < 0) snprintf(out, cap, "{\"status\":\"error\",\"reason\":\"busy\"}");
    for (int i = 0; i < 3; i++) if (fds[i] >= 0) close(fds[i]);
}

/* {"op":"sig-verify","acct","folder","uid"} (its own thread) */
void sig_verify_request(uint32_t id, const JVal *args) {
    int kind, mode;
    char *data = NULL, *sig = NULL, from[256];
    size_t dl = 0, sl = 0;
    if (msg_sig_parts(id, args, &kind, &mode, &data, &dl, &sig, &sl, from, sizeof from)) return;     /* it answered */
    char res[MAILSIG_LINE_MAX + 128];
    char *body;
    size_t blen;
    sig_check(kind, mode, from, data, dl, sig, sl, res, sizeof res, &body, &blen);
    free(data);
    free(sig);
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"sig\":");
    jb_raw(&b, res);
    if (body) { jb_raw(&b, ",\"body\":"); jb_strn(&b, body, blen); free(body); }
    jb_raw(&b, "}");
    reply_done(id, &b);
}

/* ---- the person's public keys ---- */

/* {"op":"key-import","name":"file.asc"} with the file's fd (the system's file dialog), or {"data":"-----BEGIN…"}: an
 * armored OpenPGP public key block, kept as it is (lord-mailsig reads it as untrusted: a key whose self-signatures don't
 * verify checks nothing) */
void key_import(uint32_t id, const JVal *args, const int *fds, int nfds) {
    const char *name = json_str(args, "name");
    char *own = NULL;
    const char *data = json_str(args, "data");
    if (nfds >= 1 && fds[0] >= 0) {
        own = malloc(KEY_MAX + 2);
        size_t n = 0;
        while (own && n <= KEY_MAX) {
            ssize_t r = pread(fds[0], own + n, KEY_MAX + 1 - n, (off_t)n);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) break;
            n += (size_t)r;
        }
        if (own) { own[n] = 0; if (n > KEY_MAX || strlen(own) != n) { free(own); own = NULL; } }
        data = own;
    }
    static const char head[] = "-----BEGIN PGP PUBLIC KEY BLOCK-----", chead[] = "-----BEGIN CERTIFICATE-----";
    const char *x = data;
    while (x && (*x == ' ' || *x == '\r' || *x == '\n' || *x == '\t')) x++;
    /* an S/MIME certificate (PEM) too, for encrypting to its address (lord-mailpriv reads it as untrusted) */
    int cert = x && !strncmp(x, chead, sizeof chead - 1) && !strstr(x, "PRIVATE");
    if (!x || strlen(x) > KEY_MAX || (strncmp(x, head, sizeof head - 1) && !cert)) { free(own); reply_err(id, "not-a-key", ""); return; }
    data = x;
    int n = 0;
    int dfd = fs_open_dir("keys");
    DIR *d = dfd >= 0 ? fdopendir(dfd) : NULL;
    for (struct dirent *e; d && (e = readdir(d));) if (strlen(e->d_name) == 20 && !strcmp(e->d_name + 16, ".asc")) n++;
    if (d) closedir(d); else if (dfd >= 0) close(dfd);
    if (n >= KEYS_MAX) { free(own); reply_err(id, "too-many", ""); return; }
    char h[17], rel[40], nrel[40];
    fs_hash(data, h);
    snprintf(rel, sizeof rel, "keys/%s%s", h, cert ? ".pem" : ".asc");
    snprintf(nrel, sizeof nrel, "keys/%s.name", h);
    fs_mkdirs("keys");
    char safe[200];
    fs_safe_name(name && *name ? name : "key.asc", safe, sizeof safe);
    char meta[260];
    int ml = snprintf(meta, sizeof meta, "%s\n%lld\n", safe, (long long)time(NULL));
    int bad = fs_write(rel, data, strlen(data)) || fs_write(nrel, meta, (size_t)ml);
    free(own);
    if (bad) { reply_err(id, "write", ""); return; }
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"ok\":true,\"id\":\"%s\"}", h);
    reply_done(id, &b);
}

void key_list(uint32_t id) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"keys\":[");
    int first = 1;
    int dfd = fs_open_dir("keys");
    DIR *d = dfd >= 0 ? fdopendir(dfd) : NULL;
    for (struct dirent *e; d && (e = readdir(d));) {
        if (strlen(e->d_name) != 20 || (strcmp(e->d_name + 16, ".asc") && strcmp(e->d_name + 16, ".pem"))) continue;
        char h[17], nrel[40];
        memcpy(h, e->d_name, 16);
        h[16] = 0;
        snprintf(nrel, sizeof nrel, "keys/%s.name", h);
        size_t n;
        char *m = fs_read(nrel, &n, 512);
        char nm[200] = "key.asc";
        long long added = 0;
        if (m) { sscanf(m, "%199[^\n]\n%lld", nm, &added); free(m); }
        if (!first) jb_raw(&b, ",");
        first = 0;
        jb_printf(&b, "{\"id\":\"%s\",\"kind\":\"%s\",\"name\":", h, strcmp(e->d_name + 16, ".pem") ? "pgp" : "smime");
        jb_str(&b, nm);
        jb_printf(&b, ",\"added\":%lld}", added * 1000);
    }
    if (d) closedir(d); else if (dfd >= 0) close(dfd);
    jb_raw(&b, "]}");
    reply_done(id, &b);
}

void key_remove(uint32_t id, const JVal *args) {
    const char *k = json_str(args, "id");
    if (!k || strlen(k) != 16 || strspn(k, "0123456789abcdef") != 16) { reply_err(id, "bad-args", ""); return; }
    char rel[40];
    snprintf(rel, sizeof rel, "keys/%s.asc", k);
    fs_unlink(rel);
    snprintf(rel, sizeof rel, "keys/%s.pem", k);
    fs_unlink(rel);
    snprintf(rel, sizeof rel, "keys/%s.name", k);
    fs_unlink(rel);
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"ok\":true}");
    reply_done(id, &b);
}
