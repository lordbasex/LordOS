/* mailsig.c — lord-mailsig: checks the signature of a received message (docs/MAIL.md "Signatures"; approved by the
 * maintainer on 2026-11-30 with the rest of Mail roadmap stage 3).
 *
 * lord-server (mail/mailsigc.c) starts it from the fixed path next to it, with no arguments and an empty environment,
 * for one check, and gives it only descriptors:
 *   fd 0  the request line (mailsigp.h): "<pgp|smime> <detached|clear|opaque> <unix time> <From address|->\n"
 *   fd 3  the signed data: the first part of a multipart/signed (CRLF lines), a clearsigned text, or an opaque
 *         S/MIME message's DER (sealed memfd, at most 32 MB)
 *   fd 4  the detached signature (sealed memfd, at most 512 KB; empty otherwise)
 *   fd 5  the person's OpenPGP public keys for Mail (sealed memfd, armored or binary, at most 2 MB; may be empty)
 *   fd 6  the system's certificate authorities (the CA bundle, read-only, at most 2 MB; S/MIME only)
 *   fd 7  where an opaque S/MIME message's content, or a clearsigned text exactly as verified, goes (a memfd, at most
 *         32 MB)
 *   fd 1  the one answer line; fd 2 is /dev/null
 * It applies the helpers' sandbox (no network, no files, no exec, no clone, a syscall allowlist, 64 MB) before it reads
 * a byte of any of them. OpenPGP is checked with LordOS's own code (pkg/pgp.c: v4 RSA and Ed25519 signatures, keys
 * the person imported, untrusted until their self-signatures verify); S/MIME with OpenSSL's CMS (RFC 8551): first the
 * signature itself against the certificate it carries, then the chain against the system's authorities. OpenSSL is
 * linked only by this helper among Mail's programs that read messages for display; never by lord-server. */
#include "mailsigp.h"
#include "../pkg/pgp.h"
#include "../sec/sandbox.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>

#include <openssl/bio.h>
#include <openssl/cms.h>
#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

/* all of fd, up to max bytes (more: NULL) */
static char *slurp(int fd, size_t max, size_t *len) {
    size_t cap = 65536, n = 0;
    char *b = malloc(cap + 1);
    if (!b) return NULL;
    for (;;) {
        if (n == cap) {
            if (cap > max) { free(b); return NULL; }
            cap = cap * 2 > max + 1 ? max + 1 : cap * 2;
            char *nb = realloc(b, cap + 1);
            if (!nb) { free(b); return NULL; }
            b = nb;
        }
        ssize_t r = read(fd, b + n, cap - n);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) { free(b); return NULL; }
        if (r == 0) break;
        n += (size_t)r;
        if (n > max) { free(b); return NULL; }
    }
    b[n] = 0;
    *len = n;
    return b;
}

static int write_all(int fd, const char *p, size_t n) {
    for (size_t o = 0; o < n;) {
        ssize_t w = write(fd, p + o, n - o);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        o += (size_t)w;
    }
    return 0;
}

static int say(const MailSigAnswer *a) {
    char line[MAILSIG_LINE_MAX];
    mailsig_answer_line(a, line, sizeof line);
    return write_all(1, line, strlen(line)) ? 4 : 0;
}

static int fail(int status, const char *reason) {
    MailSigAnswer a = { .status = status };
    snprintf(a.reason, sizeof a.reason, "%s", reason);
    return say(&a);
}

/* ---- OpenPGP ---- */

/* the lines between "-----BEGIN PGP SIGNED MESSAGE-----" and the empty line: only "Hash: <names>" */
static int clear_headers_ok(const char *d, size_t n) {
    const char *e = d + n, *p = memchr(d, '\n', n);
    if (!p) return 0;
    for (p++; p < e;) {
        const char *nl = memchr(p, '\n', (size_t)(e - p));
        if (!nl) return 0;
        size_t l = (size_t)(nl - p);
        if (l && p[l - 1] == '\r') l--;
        if (!l) return 1;
        if (l < 7 || memcmp(p, "Hash: ", 6)) return 0;
        for (size_t i = 6; i < l; i++) {
            char c = p[i];
            if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ',' || c == ' ' || c == '-')) return 0;
        }
        p = nl + 1;
    }
    return 0;
}

static int check_pgp(int mode, int64_t now, const char *from, const char *data, size_t dl, const char *sig, size_t sl, const char *keys, size_t kl) {
    PgpKeyring kr = { 0 };
    if (kl && pgp_keyring_add_untrusted(&kr, keys, kl, now)) { /* keys that don't parse are simply not there */ }
    char err[160], who[41];
    int r;
    if (mode == MAILSIG_CLEAR) {
        /* only "Hash:" armor headers (RFC 9580 7.1): anything else could make what Mail shows differ from what was hashed */
        while (dl && (*data == ' ' || *data == '\t' || *data == '\r' || *data == '\n')) { data++; dl--; }
        if (!clear_headers_ok(data, dl)) { pgp_keyring_free(&kr); return fail(MAILSIG_ERROR, "armor-header"); }
        char *body = NULL;
        size_t bl = 0;
        r = pgp_verify_clearsigned_who(&kr, data, dl, now, &body, &bl, err, sizeof err, who);
        /* the text exactly as verified (dash-escapes removed, line ends as hashed): what Mail shows instead of the part */
        if (r > 0 && body && bl <= MAILSIG_OUT_MAX && write_all(7, body, bl)) { /* the answer still says it */ }
        free(body);
    } else {
        if (!pgp_sigs_only(sig, sl)) { pgp_keyring_free(&kr); return fail(MAILSIG_ERROR, "trailing-data"); }
        r = pgp_verify_detached_who(&kr, data, dl, sig, sl, now, err, sizeof err, who);
    }
    MailSigAnswer a = { .kind = MAILSIG_PGP };
    if (r > 0) {
        a.status = MAILSIG_VALID;
        for (int i = 0; i < 40; i++) a.id[i] = (char)(who[i] >= 'A' && who[i] <= 'F' ? who[i] + 32 : who[i]);
        a.id[40] = 0;
        /* the address the key vouches for: the From address if it is one of its certified user IDs, else the first */
        const PgpKey *k = pgp_keyring_find(&kr, a.id);
        for (int i = 0; k && i < k->nemails; i++) {
            if (from[0] && !strcmp(k->emails[i], from)) { snprintf(a.email, sizeof a.email, "%s", from); break; }
            if (!a.email[0]) snprintf(a.email, sizeof a.email, "%s", k->emails[i]);
        }
        pgp_keyring_free(&kr);
        return say(&a);
    }
    pgp_keyring_free(&kr);
    if (r == 0) {
        /* no key of the person's could check it (or theirs is expired, revoked or not for signing) */
        a.status = MAILSIG_UNKNOWN;
        return say(&a);
    }
    return fail(strstr(err, "badSignature") ? MAILSIG_INVALID : MAILSIG_ERROR, strstr(err, "badSignature") ? "bad-signature" : "malformed");
}

/* ---- S/MIME ---- */

static void signer_info(CMS_ContentInfo *cms, const char *from, MailSigAnswer *a) {
    STACK_OF(X509) *signers = CMS_get0_signers(cms);
    X509 *c = signers && sk_X509_num(signers) > 0 ? sk_X509_value(signers, 0) : NULL;
    if (c) {
        unsigned char md[32];
        unsigned int ml = 0;
        if (X509_digest(c, EVP_sha256(), md, &ml) && ml == 32)
            for (unsigned i = 0; i < 32; i++) snprintf(a->id + i * 2, 3, "%02x", md[i]);
        /* the certificate's addresses: the From address if it is one of them, else the first */
        STACK_OF(OPENSSL_STRING) *em = X509_get1_email(c);
        for (int i = 0; em && i < sk_OPENSSL_STRING_num(em); i++) {
            char e[256];
            if (!mailsig_email_norm(sk_OPENSSL_STRING_value(em, i), e, sizeof e)) continue;
            if (from[0] && !strcmp(e, from)) { snprintf(a->email, sizeof a->email, "%s", e); break; }
            if (!a->email[0]) snprintf(a->email, sizeof a->email, "%s", e);
        }
        X509_email_free(em);
    }
    sk_X509_free(signers);
}

static int check_smime(int mode, int64_t now, const char *from, const char *data, size_t dl, const char *sig, size_t sl, const char *ca, size_t cl) {
    const char *der = mode == MAILSIG_OPAQUE ? data : sig;
    size_t derl = mode == MAILSIG_OPAQUE ? dl : sl;
    const unsigned char *p = (const unsigned char *)der;
    CMS_ContentInfo *cms = derl ? d2i_CMS_ContentInfo(NULL, &p, (long)derl) : NULL;
    if (!cms) return fail(MAILSIG_ERROR, "malformed");
    /* one DER object, to its last byte: nothing appended after it */
    if (p != (const unsigned char *)der + derl) { CMS_ContentInfo_free(cms); return fail(MAILSIG_ERROR, "trailing-data"); }
    if (OBJ_obj2nid(CMS_get0_type(cms)) != NID_pkcs7_signed) { CMS_ContentInfo_free(cms); return fail(MAILSIG_ERROR, "not-signed"); }
    X509_STORE *store = X509_STORE_new();
    BIO *cab = BIO_new_mem_buf(ca, (int)cl);
    int ncas = 0;
    for (X509 *x; cab && (x = PEM_read_bio_X509(cab, NULL, NULL, NULL)); X509_free(x)) if (X509_STORE_add_cert(store, x)) ncas++;
    ERR_clear_error();
    BIO_free(cab);
    X509_VERIFY_PARAM *vp = X509_STORE_get0_param(store);
    X509_VERIFY_PARAM_set_time(vp, (time_t)now);
    X509_VERIFY_PARAM_set_purpose(vp, X509_PURPOSE_SMIME_SIGN);
    BIO *in = mode == MAILSIG_DETACHED ? BIO_new_mem_buf(data, (int)dl) : NULL;
    BIO *out = mode == MAILSIG_OPAQUE ? BIO_new(BIO_s_mem()) : NULL;
    MailSigAnswer a = { .kind = MAILSIG_SMIME };
    /* 1. the signature over the content, by the certificate it carries (no chain yet) */
    int intact = CMS_verify(cms, NULL, store, in, out, CMS_BINARY | CMS_NO_SIGNER_CERT_VERIFY) == 1;
    ERR_clear_error();
    if (intact) signer_info(cms, from, &a);      /* the signers are known once CMS_verify found their certificates */
    int r;
    if (!intact) r = fail(MAILSIG_INVALID, "bad-signature");
    else {
        /* 2. the chain to the system's authorities (its time and purpose too) */
        if (in) BIO_reset(in);
        int trusted = ncas > 0 && CMS_verify(cms, NULL, store, in, NULL, CMS_BINARY) == 1;
        ERR_clear_error();
        a.status = trusted ? MAILSIG_VALID : MAILSIG_UNKNOWN;
        if (out) {
            char *c = NULL;
            long n = BIO_get_mem_data(out, &c);
            if (n > 0 && (size_t)n <= MAILSIG_OUT_MAX && write_all(7, c, (size_t)n)) { /* the answer still says it */ }
        }
        r = say(&a);
    }
    BIO_free(in);
    BIO_free(out);
    X509_STORE_free(store);
    CMS_ContentInfo_free(cms);
    return r;
}

int main(int argc, char **argv) {
    (void)argv;
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    prctl(PR_SET_DUMPABLE, 0);
    struct rlimit nocore = { 0, 0 };
    setrlimit(RLIMIT_CORE, &nocore);
    signal(SIGPIPE, SIG_IGN);
    alarm(20);
    if (argc != 1) return 2;
    /* OpenSSL's tables now, without its configuration file: inside the sandbox there are no files */
    OPENSSL_init_crypto(OPENSSL_INIT_NO_LOAD_CONFIG | OPENSSL_INIT_ADD_ALL_CIPHERS | OPENSSL_INIT_ADD_ALL_DIGESTS, NULL);
    EVP_MD_free(EVP_MD_fetch(NULL, "SHA256", NULL));
    SandboxHelperCfg cfg = {
        .name = "lordos-mailsig",
        .ro_paths = NULL,
        .extra_syscalls = (int[]){ -1 },
        .allow_ioctl_classes = 0,
        .mem_max_mb = 64,
        .ro_dir_fds = NULL,
        .rw_dir_fds = NULL,
    };
    sandbox_apply_helper(&cfg);

    char req[400];
    size_t rn = 0;
    while (rn < sizeof req - 1) {
        ssize_t r = read(0, req + rn, 1);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        if (req[rn++] == '\n') break;
    }
    req[rn] = 0;
    int kind, mode;
    int64_t now;
    char from[256];
    if (mailsig_request_parse(req, &kind, &mode, &now, from, sizeof from)) return fail(MAILSIG_ERROR, "request");

    size_t dl = 0, sl = 0, kl = 0, cl = 0;
    char *data = slurp(3, MAILSIG_DATA_MAX, &dl);
    char *sig = mode == MAILSIG_DETACHED ? slurp(4, MAILSIG_SIG_MAX, &sl) : NULL;
    char *keys = kind == MAILSIG_PGP ? slurp(5, MAILSIG_KEYS_MAX, &kl) : NULL;
    char *ca = kind == MAILSIG_SMIME ? slurp(6, MAILSIG_CA_MAX, &cl) : NULL;
    int r;
    if (!data || (mode == MAILSIG_DETACHED && !sig) || (kind == MAILSIG_PGP && !keys) || (kind == MAILSIG_SMIME && !ca)) r = fail(MAILSIG_ERROR, "too-large");
    else if (kind == MAILSIG_PGP) r = check_pgp(mode, now, from, data, dl, sig, sl, keys, kl);
    else r = check_smime(mode, now, from, data, dl, sig, sl, ca, cl);
    free(data); free(sig); free(keys); free(ca);
    return r;
}
