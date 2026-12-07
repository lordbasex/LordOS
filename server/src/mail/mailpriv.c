/* mailpriv.c — lord-mailpriv: the one program that uses Mail's private keys (docs/MAIL-SIGN-ENCRYPT.md; approved by
 * the maintainer on 2026-11-30). It signs, encrypts, decrypts, makes keys, reads key files (.asc, .p12) and writes their
 * encrypted backups, one job per run.
 *
 * lord-server (mail/mailprivc.c) starts it from the fixed path next to it, no arguments, an empty environment, and gives
 * it only descriptors (mailprivp.h): fd 0 the request line; fd 3 the key bytes (a pipe lord-vault wrote, or empty);
 * fd 4 the input; fd 5 the output (a memfd); fd 6 a passphrase (a pipe lord-vault wrote, or empty); fd 7 public keys or
 * certificates; fd 8 the job's arguments; fd 9 a second output (the public part); fd 1 its one answer line; fd 2
 * /dev/null. It applies the helpers' sandbox (no network, no files, no exec, no clone, no sockets, 128 MB) after only
 * loading OpenSSL's providers and seeding its generator, and before it reads a byte of any descriptor. The key, the
 * passphrase and every decrypted byte are wiped before it exits. OpenPGP is LordOS's own packets over OpenSSL's
 * primitives (pgpw.c); S/MIME is OpenSSL's CMS and PKCS #12. */
#include "mailprivp.h"
#include "mailsigp.h"
#include "pgpw.h"
#include "../pkg/pgp.h"
#include "../sec/sandbox.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

#include <openssl/bio.h>
#include <openssl/cms.h>
#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/pkcs12.h>
#include <openssl/provider.h>
#include <openssl/rand.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#define SMIME_MAGIC "LORDOS-SMIME-KEY 1\n"

static char *slurp(int fd, size_t max, size_t *len) {
    size_t cap = 65536, n = 0;
    char *b = malloc(cap + 1);
    if (!b) return NULL;
    for (;;) {
        if (n == cap) {
            if (cap > max) { OPENSSL_cleanse(b, n); free(b); return NULL; }
            size_t nc = cap * 2 > max + 1 ? max + 1 : cap * 2;
            char *nb = malloc(nc + 1);
            if (!nb) { OPENSSL_cleanse(b, n); free(b); return NULL; }
            memcpy(nb, b, n);
            OPENSSL_cleanse(b, n);
            free(b);
            b = nb;
            cap = nc;
        }
        ssize_t r = read(fd, b + n, cap - n);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) { *len = 0; b[0] = 0; return b; }      /* not given: empty */
        if (r == 0) break;
        n += (size_t)r;
        if (n > max) { OPENSSL_cleanse(b, n); free(b); return NULL; }
    }
    b[n] = 0;
    *len = n;
    return b;
}

static void wipe(char *p, size_t n) { if (p) { OPENSSL_cleanse(p, n); free(p); } }

static int write_all(int fd, const void *p, size_t n) {
    for (size_t o = 0; o < n;) {
        ssize_t w = write(fd, (const char *)p + o, n - o);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        o += (size_t)w;
    }
    return 0;
}

static int say(const MailPrivAnswer *a) {
    char line[MAILPRIV_LINE_MAX];
    mailpriv_answer_line(a, line, sizeof line);
    return write_all(1, line, strlen(line)) ? 4 : 0;
}

static int fail(const char *reason) {
    MailPrivAnswer a = { .type = MPA_ERROR };
    snprintf(a.reason, sizeof a.reason, "%s", reason);
    return say(&a);
}

static int ok(void) { MailPrivAnswer a = { .type = MPA_OK }; return say(&a); }

/* the addresses on fd 8, one per line, normalized; a line "bcc:<address>" is a hidden recipient (hid[i], may be NULL);
 * count or -1 */
static int addresses_h(const char *args, char out[][256], int *hid, int max) {
    int n = 0;
    for (const char *p = args; p && *p;) {
        const char *e = strchr(p, '\n');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l) {
            char a[256];
            int h = l > 4 && !strncmp(p, "bcc:", 4);
            if (h) { p += 4; l -= 4; }
            if (n >= max || l >= sizeof a) return -1;
            memcpy(a, p, l);
            a[l] = 0;
            if (!mailsig_email_norm(a, out[n], 256)) return -1;
            if (hid) hid[n] = h;
            n++;
        }
        p = e ? e + 1 : NULL;
    }
    return n;
}
static int addresses(const char *args, char out[][256], int max) { return addresses_h(args, out, NULL, max); }

/* ---- OpenPGP ---- */

static int out_armor(int fd, const char *type, const PwBuf *b) {
    PwBuf a = { 0 };
    const uint8_t *parts[1] = { b->p };
    size_t lens[1] = { b->n };
    int bad = pw_armor(type, parts, lens, 1, &a) || write_all(fd, a.p, a.n);
    pwb_free(&a);
    return bad ? -1 : 0;
}

/* a key answer from k (its public part checked by pgp.c: verified self-signatures give the address and the expiry) */
static int key_answer(PwSecret *k, int64_t now) {
    PgpKeyring kr = { 0 };
    pgp_keyring_add_untrusted(&kr, (const char *)k->pub.p, k->pub.n, now);
    char fpr[41];
    pw_fpr_hex(k->primary.fpr, fpr);
    const PgpKey *pk = pgp_keyring_find(&kr, fpr);
    MailPrivAnswer a = { .type = MPA_KEY };
    memcpy(a.id, fpr, 41);
    a.created = k->primary.created;
    a.expires = pk ? pk->expires : k->expires;
    if (pk && pk->nemails) snprintf(a.email, sizeof a.email, "%s", pk->emails[0]);
    int bound = pk != NULL;
    pgp_keyring_free(&kr);
    if (!bound) return fail("malformed");                /* no self-signature of its own verifies */
    if (out_armor(5, "PRIVATE KEY BLOCK", &k->bare)) return fail("internal");     /* fd 5: for the vault, never shown */
    if (out_armor(9, "PUBLIC KEY BLOCK", &k->pub)) return fail("internal");
    return say(&a);
}

static int read_key(const char *key, size_t kl, PwSecret *k) {
    char err[32];
    return kl && !pw_secret_read((const uint8_t *)key, kl, NULL, 0, k, err, sizeof err) ? 0 : -1;
}

/* the newest usable encryption key for addr in kr, or NULL */
static const PgpKey *enc_for(const PgpKeyring *kr, const char *addr, int64_t now) {
    const PgpKey *best = NULL;
    for (int i = 0; i < kr->n; i++) {
        const PgpKey *k = &kr->keys[i];
        if (k->can_encrypt != 1 || k->revoked || (k->expires && k->expires <= now) || k->created > now + 300) continue;
        int match = 0;
        for (int e = 0; e < k->nemails && !match; e++) match = !strcmp(k->emails[e], addr);
        if (match && (!best || k->created > best->created)) best = k;
    }
    return best;
}

static int job_pgp(int job, int64_t now, const char *key, size_t kl, const char *in, size_t il, const char *pass, size_t pl,
                   const char *keys, size_t ksl, const char *args) {
    PwSecret k;
    char err[32] = "internal";
    int r;
    if (job == MP_GEN_PGP) {
        char name[128] = "", email[256] = "", ebuf[256];
        long days = 0;
        const char *a = args, *e1 = strchr(a, '\n'), *e2 = e1 ? strchr(e1 + 1, '\n') : NULL;
        if (!e1 || !e2) return fail("request");
        size_t nl = (size_t)(e1 - a), el = (size_t)(e2 - e1 - 1);
        if (nl >= sizeof name || el >= sizeof ebuf) return fail("request");
        memcpy(name, a, nl); name[nl] = 0;
        memcpy(ebuf, e1 + 1, el); ebuf[el] = 0;
        for (size_t i = 0; i < nl; i++) if ((unsigned char)name[i] < 0x20 || name[i] == '<' || name[i] == '>' || name[i] == 0x7f) return fail("request");
        if (!mailsig_email_norm(ebuf, email, sizeof email)) return fail("request");
        days = strtol(e2 + 1, NULL, 10);
        if (days < 0 || days > 3650) return fail("request");
        if (pw_generate(name, email, now, days * 86400, &k)) return fail("internal");
        r = key_answer(&k, now);
        pw_secret_free(&k);
        return r;
    }
    if (job == MP_IMPORT_PGP) {
        if (!il) return fail("malformed");
        if (pw_secret_read((const uint8_t *)in, il, pass, pl, &k, err, sizeof err)) return fail(err);
        r = key_answer(&k, now);
        pw_secret_free(&k);
        return r;
    }
    if (job == MP_LOOKUP_PGP) {
        char addr[MAILPRIV_ADDRS_MAX][256];
        int na = addresses(args, addr, MAILPRIV_ADDRS_MAX);
        if (na < 1) return fail("request");
        PgpKeyring kr = { 0 };
        pgp_keyring_add_untrusted(&kr, keys, ksl, now);
        MailPrivAnswer a = { .type = MPA_HAS };
        for (int i = 0; i < na; i++) a.has[i] = enc_for(&kr, addr[i], now) ? '1' : '0';
        pgp_keyring_free(&kr);
        return say(&a);
    }
    if (read_key(key, kl, &k)) return fail("no-key");
    PwBuf out = { 0 };
    if (job == MP_SIGN_PGP) {
        if (pw_sign_detached(&k, (const uint8_t *)in, il, now, &out)) r = fail("no-signing-key");
        else r = out_armor(5, "SIGNATURE", &out) ? fail("internal") : ok();
    } else if (job == MP_ENCRYPT_PGP) {
        char addr[MAILPRIV_ADDRS_MAX][256];
        int hid[MAILPRIV_ADDRS_MAX] = { 0 };
        int na = addresses_h(args, addr, hid, MAILPRIV_ADDRS_MAX);
        PgpKeyring kr = { 0 };
        pgp_keyring_add_untrusted(&kr, keys, ksl, now);
        const PgpKey *rc[MAILPRIV_ADDRS_MAX];
        int missing = na < 1;
        for (int i = 0; i < na && !missing; i++) if (!(rc[i] = enc_for(&kr, addr[i], now))) missing = 1;
        if (missing) r = fail("recipient-key");
        else if (pw_encrypt(rc, hid, na, &k, (const uint8_t *)in, il, now, &out, err, sizeof err)) r = fail(err);
        else r = out_armor(5, "MESSAGE", &out) ? fail("internal") : ok();
        pgp_keyring_free(&kr);
    } else if (job == MP_DECRYPT_PGP) {
        PgpKeyring kr = { 0 };
        pgp_keyring_add_untrusted(&kr, keys, ksl, now);
        pgp_keyring_add_untrusted(&kr, (const char *)k.pub.p, k.pub.n, now);       /* the person's own signatures too */
        uint8_t *pt = NULL;
        size_t ptl = 0;
        int sigst = 0;
        char who[41];
        if (pw_decrypt(&k, (const uint8_t *)in, il, &kr, now, MAILPRIV_OUT_MAX, &pt, &ptl, &sigst, who, err, sizeof err)) r = fail(err);
        else if (write_all(5, pt, ptl)) r = fail("internal");
        else {
            MailPrivAnswer a = { .type = MPA_DEC, .sig = sigst };
            if (sigst == MPS_VALID) {
                for (int i = 0; i < 41; i++) a.who[i] = (char)(who[i] >= 'A' && who[i] <= 'F' ? who[i] + 32 : who[i]);
                /* the address the signing key vouches for: the From address if it is one of its certified user IDs, else
                 * the first (pgp.h: verified self-certifications, no verified revocation; subkeys carry their primary's) */
                char from[256] = "";
                if (args[0]) { char f[256]; size_t fl = strcspn(args, "\n"); if (fl < sizeof f) { memcpy(f, args, fl); f[fl] = 0; mailsig_email_norm(f, from, sizeof from); } }
                const PgpKey *sk = pgp_keyring_find(&kr, a.who);
                for (int i = 0; sk && i < sk->nemails; i++) {
                    if (from[0] && !strcmp(sk->emails[i], from)) { snprintf(a.email, sizeof a.email, "%s", from); break; }
                    if (!a.email[0]) snprintf(a.email, sizeof a.email, "%s", sk->emails[i]);
                }
            }
            r = say(&a);
        }
        if (pt) { OPENSSL_cleanse(pt, ptl); free(pt); }
        pgp_keyring_free(&kr);
    } else if (job == MP_BACKUP_PGP) {
        if (pl < 1) r = fail("need-pass");
        else if (pw_secret_protect(&k, pass, pl, &out)) r = fail("internal");
        else r = out_armor(5, "PRIVATE KEY BLOCK", &out) ? fail("internal") : ok();
    } else if (job == MP_REVOKE_PGP) {
        if (pw_revoke(&k, now, &out)) r = fail("internal");
        else r = out_armor(5, "PUBLIC KEY BLOCK", &out) ? fail("internal") : ok();
    } else r = fail("request");
    pwb_free(&out);
    pw_secret_free(&k);
    return r;
}

/* ---- S/MIME ---- */

static int64_t asn1_unix(const ASN1_TIME *t) {
    struct tm tm;
    if (!t || ASN1_TIME_to_tm(t, &tm) != 1) return 0;
    return (int64_t)timegm(&tm);
}

static void cert_answer(X509 *c, MailPrivAnswer *a) {
    unsigned char md[32];
    unsigned int ml = 0;
    a->type = MPA_KEY;
    a->smime = 1;
    if (X509_digest(c, EVP_sha256(), md, &ml) && ml == 32) for (unsigned i = 0; i < 32; i++) snprintf(a->id + i * 2, 3, "%02x", md[i]);
    a->created = asn1_unix(X509_get0_notBefore(c));
    a->expires = asn1_unix(X509_get0_notAfter(c));
    STACK_OF(OPENSSL_STRING) *em = X509_get1_email(c);
    for (int i = 0; em && i < sk_OPENSSL_STRING_num(em) && !a->email[0]; i++) mailsig_email_norm(sk_OPENSSL_STRING_value(em, i), a->email, sizeof a->email);
    X509_email_free(em);
}

/* our key container: magic, the private key (PKCS #8 PEM), our certificate, then its chain */
static int smime_load(const char *b, size_t n, EVP_PKEY **pk, X509 **cert, STACK_OF(X509) **chain) {
    *pk = NULL; *cert = NULL; *chain = sk_X509_new_null();
    if (n < sizeof SMIME_MAGIC - 1 || memcmp(b, SMIME_MAGIC, sizeof SMIME_MAGIC - 1) || !*chain) return -1;
    BIO *bio = BIO_new_mem_buf(b + sizeof SMIME_MAGIC - 1, (int)(n - (sizeof SMIME_MAGIC - 1)));
    *pk = bio ? PEM_read_bio_PrivateKey(bio, NULL, NULL, NULL) : NULL;
    *cert = *pk ? PEM_read_bio_X509(bio, NULL, NULL, NULL) : NULL;
    for (X509 *x; *cert && (x = PEM_read_bio_X509(bio, NULL, NULL, NULL));) if (!sk_X509_push(*chain, x)) X509_free(x);
    ERR_clear_error();
    BIO_free(bio);
    if (!*pk || !*cert || X509_check_private_key(*cert, *pk) != 1) {
        EVP_PKEY_free(*pk); X509_free(*cert); sk_X509_pop_free(*chain, X509_free);
        *pk = NULL; *cert = NULL; *chain = NULL;
        return -1;
    }
    return 0;
}

static int bio_out(int fd, BIO *b) {
    char *p = NULL;
    long n = BIO_get_mem_data(b, &p);
    return n >= 0 && !write_all(fd, p, (size_t)n) ? 0 : -1;
}

static int cert_usable(X509 *c, const char *addr, int64_t now) {
    time_t t = (time_t)now;
    if (X509_cmp_time(X509_get0_notBefore(c), &t) > 0 || X509_cmp_time(X509_get0_notAfter(c), &t) < 0) return 0;
    uint32_t ku = X509_get_key_usage(c);
    if (ku != UINT32_MAX && !(ku & (KU_KEY_ENCIPHERMENT | KU_KEY_AGREEMENT))) return 0;
    return !addr || X509_check_email(c, addr, strlen(addr), 0) == 1;
}

static int job_smime(int job, int64_t now, const char *key, size_t kl, const char *in, size_t il, const char *pass, size_t pl,
                     const char *keys, size_t ksl, const char *args) {
    int r;
    if (job == MP_IMPORT_SMIME) {
        const unsigned char *p = (const unsigned char *)in;
        PKCS12 *p12 = il ? d2i_PKCS12(NULL, &p, (long)il) : NULL;
        if (!p12) return fail("malformed");
        char pw[MAILPRIV_PASS_MAX + 1];
        memcpy(pw, pass, pl);
        pw[pl] = 0;
        if (!PKCS12_verify_mac(p12, pw, (int)pl) && !(pl == 0 && PKCS12_verify_mac(p12, NULL, 0))) {
            PKCS12_free(p12); OPENSSL_cleanse(pw, sizeof pw);
            return fail(pl ? "bad-pass" : "need-pass");
        }
        EVP_PKEY *pk = NULL;
        X509 *cert = NULL;
        STACK_OF(X509) *ca = NULL;
        int parsed = PKCS12_parse(p12, pl ? pw : NULL, &pk, &cert, &ca) == 1 || (pl == 0 && PKCS12_parse(p12, "", &pk, &cert, &ca) == 1);
        OPENSSL_cleanse(pw, sizeof pw);
        PKCS12_free(p12);
        ERR_clear_error();
        if (!parsed || !pk || !cert || X509_check_private_key(cert, pk) != 1) {
            EVP_PKEY_free(pk); X509_free(cert); sk_X509_pop_free(ca, X509_free);
            return fail(parsed ? "malformed" : "unsupported");
        }
        BIO *b = BIO_new(BIO_s_mem()), *pb = BIO_new(BIO_s_mem());
        int bad = !b || !pb || BIO_write(b, SMIME_MAGIC, (int)sizeof SMIME_MAGIC - 1) <= 0 ||
                  !PEM_write_bio_PKCS8PrivateKey(b, pk, NULL, NULL, 0, NULL, NULL) || !PEM_write_bio_X509(b, cert) || !PEM_write_bio_X509(pb, cert);
        for (int i = 0; !bad && ca && i < sk_X509_num(ca); i++) bad = !PEM_write_bio_X509(b, sk_X509_value(ca, i));
        MailPrivAnswer a = { 0 };
        cert_answer(cert, &a);
        if (!bad) bad = bio_out(5, b) || bio_out(9, pb);
        if (b) { char *d = NULL; long n = BIO_get_mem_data(b, &d); if (d && n > 0) OPENSSL_cleanse(d, (size_t)n); }
        BIO_free(b); BIO_free(pb);
        EVP_PKEY_free(pk); X509_free(cert); sk_X509_pop_free(ca, X509_free);
        return bad ? fail("internal") : say(&a);
    }
    if (job == MP_LOOKUP_SMIME) {
        char addr[MAILPRIV_ADDRS_MAX][256];
        int na = addresses(args, addr, MAILPRIV_ADDRS_MAX);
        if (na < 1) return fail("request");
        STACK_OF(X509) *all = sk_X509_new_null();
        BIO *b = BIO_new_mem_buf(keys, (int)ksl);
        for (X509 *x; all && b && (x = PEM_read_bio_X509(b, NULL, NULL, NULL));) if (!sk_X509_push(all, x)) X509_free(x);
        ERR_clear_error();
        BIO_free(b);
        MailPrivAnswer a = { .type = MPA_HAS };
        for (int i = 0; i < na; i++) {
            a.has[i] = '0';
            for (int c = 0; all && c < sk_X509_num(all); c++) if (cert_usable(sk_X509_value(all, c), addr[i], now)) { a.has[i] = '1'; break; }
        }
        sk_X509_pop_free(all, X509_free);
        return say(&a);
    }
    EVP_PKEY *pk;
    X509 *cert;
    STACK_OF(X509) *chain;
    if (smime_load(key, kl, &pk, &cert, &chain)) return fail("no-key");
    BIO *inb = BIO_new_mem_buf(in, (int)il), *out = BIO_new(BIO_s_mem());
    r = -1;
    if (job == MP_SIGN_SMIME) {
        CMS_ContentInfo *cms = CMS_sign(cert, pk, chain, inb, CMS_DETACHED | CMS_BINARY);
        r = cms && i2d_CMS_bio(out, cms) == 1 && !bio_out(5, out) ? ok() : fail("internal");
        CMS_ContentInfo_free(cms);
    } else if (job == MP_ENCRYPT_SMIME) {
        char addr[MAILPRIV_ADDRS_MAX][256];
        int hid[MAILPRIV_ADDRS_MAX] = { 0 };
        int na = addresses_h(args, addr, hid, MAILPRIV_ADDRS_MAX);
        for (int i = 0; i < na; i++) if (hid[i]) na = -2;          /* CMS names every recipient: lord-maild never asks */
        STACK_OF(X509) *all = sk_X509_new_null(), *to = sk_X509_new_null();
        BIO *b = BIO_new_mem_buf(keys, (int)ksl);
        for (X509 *x; all && b && (x = PEM_read_bio_X509(b, NULL, NULL, NULL));) if (!sk_X509_push(all, x)) X509_free(x);
        ERR_clear_error();
        BIO_free(b);
        int missing = na < 1 || !all || !to;
        for (int i = 0; i < na && !missing; i++) {
            X509 *found = NULL;
            for (int c = 0; c < sk_X509_num(all) && !found; c++) if (cert_usable(sk_X509_value(all, c), addr[i], now)) found = sk_X509_value(all, c);
            if (!found) missing = 1; else sk_X509_push(to, found);
        }
        if (!missing && cert_usable(cert, NULL, now)) sk_X509_push(to, cert);        /* the sender's own copy */
        if (missing) r = fail("recipient-key");
        else {
            CMS_ContentInfo *cms = CMS_encrypt(to, inb, EVP_aes_256_cbc(), CMS_BINARY);
            r = cms && i2d_CMS_bio(out, cms) == 1 && !bio_out(5, out) ? ok() : fail("internal");
            CMS_ContentInfo_free(cms);
        }
        sk_X509_free(to);
        sk_X509_pop_free(all, X509_free);
    } else if (job == MP_DECRYPT_SMIME) {
        const unsigned char *p = (const unsigned char *)in;
        CMS_ContentInfo *cms = il ? d2i_CMS_ContentInfo(NULL, &p, (long)il) : NULL;
        if (!cms) r = fail("malformed");
        else if (OBJ_obj2nid(CMS_get0_type(cms)) != NID_pkcs7_enveloped && OBJ_obj2nid(CMS_get0_type(cms)) != NID_id_smime_ct_authEnvelopedData) r = fail("unsupported");
        else if (CMS_decrypt(cms, pk, cert, NULL, out, CMS_BINARY) != 1) r = fail("not-for-me");
        else {
            char *d = NULL;
            long n = BIO_get_mem_data(out, &d);
            if (n < 0 || (size_t)n > MAILPRIV_OUT_MAX) r = fail("too-large");
            else if (write_all(5, d, (size_t)n)) r = fail("internal");
            else { MailPrivAnswer a = { .type = MPA_DEC, .sig = MPS_NONE }; r = say(&a); }
            if (d && n > 0) OPENSSL_cleanse(d, (size_t)n);
        }
        CMS_ContentInfo_free(cms);
        ERR_clear_error();
    } else if (job == MP_BACKUP_SMIME) {
        char pw[MAILPRIV_PASS_MAX + 1];
        memcpy(pw, pass, pl);
        pw[pl] = 0;
        PKCS12 *p12 = pl ? PKCS12_create(pw, "LordOS Mail", pk, cert, chain, NID_aes_256_cbc, NID_aes_256_cbc, 600000, -1, 0) : NULL;
        if (p12 && !PKCS12_set_mac(p12, pw, (int)pl, NULL, 0, 600000, EVP_sha256())) { PKCS12_free(p12); p12 = NULL; }
        OPENSSL_cleanse(pw, sizeof pw);
        if (!pl) r = fail("need-pass");
        else r = p12 && i2d_PKCS12_bio(out, p12) == 1 && !bio_out(5, out) ? ok() : fail("internal");
        PKCS12_free(p12);
    } else r = fail("request");
    BIO_free(inb);
    BIO_free(out);
    EVP_PKEY_free(pk);
    X509_free(cert);
    sk_X509_pop_free(chain, X509_free);
    return r;
}

int main(int argc, char **argv) {
    (void)argv;
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    prctl(PR_SET_DUMPABLE, 0);
    struct rlimit nocore = { 0, 0 };
    setrlimit(RLIMIT_CORE, &nocore);
    signal(SIGPIPE, SIG_IGN);
    alarm(30);
    if (argc != 1) return 2;
    /* OpenSSL now, without its configuration file: inside the sandbox there are no files. The legacy provider reads old
     * .p12 files (RC2, 3DES); the generator is seeded here, and reseeds with getrandom afterwards. */
    OPENSSL_init_crypto(OPENSSL_INIT_NO_LOAD_CONFIG | OPENSSL_INIT_ADD_ALL_CIPHERS | OPENSSL_INIT_ADD_ALL_DIGESTS, NULL);
    OSSL_PROVIDER_load(NULL, "default");
    OSSL_PROVIDER_load(NULL, "legacy");
    ERR_clear_error();
    unsigned char seed[32];
    if (RAND_bytes(seed, sizeof seed) != 1) return 3;
    OPENSSL_cleanse(seed, sizeof seed);
    SandboxHelperCfg cfg = {
        .name = "lordos-mailpriv",
        .ro_paths = NULL,
        .extra_syscalls = (int[]){ -1 },
        .allow_ioctl_classes = 0,
        .mem_max_mb = 128,
        .ro_dir_fds = NULL,
        .rw_dir_fds = NULL,
    };
    sandbox_apply_helper(&cfg);

    char req[128];
    size_t rn = 0;
    while (rn < sizeof req - 1) {
        ssize_t r = read(0, req + rn, 1);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        if (req[rn++] == '\n') break;
    }
    req[rn] = 0;
    int job;
    int64_t now;
    if (mailpriv_request_parse(req, &job, &now)) return fail("request");
    size_t kl = 0, il = 0, pl = 0, ksl = 0, al = 0;
    char *key = mailpriv_job_needs_key(job) ? slurp(3, MAILPRIV_KEY_MAX, &kl) : NULL;
    size_t inmax = job == MP_IMPORT_PGP || job == MP_IMPORT_SMIME ? MAILPRIV_FILE_MAX : MAILPRIV_IN_MAX;
    char *in = slurp(4, inmax, &il);
    char *pass = slurp(6, MAILPRIV_PASS_MAX, &pl);
    char *keys = slurp(7, MAILPRIV_KEYS_MAX, &ksl);
    char *args = slurp(8, MAILPRIV_ARGS_MAX, &al);
    int r;
    if ((mailpriv_job_needs_key(job) && !key) || !in || !pass || !keys || !args) r = fail("too-large");
    else if (strlen(args) != al) r = fail("request");
    else if (mailpriv_job_smime(job)) r = job_smime(job, now, key, kl, in, il, pass, pl, keys, ksl, args);
    else r = job_pgp(job, now, key, kl, in, il, pass, pl, keys, ksl, args);
    wipe(key, kl);
    wipe(in, il);
    wipe(pass, pl);
    wipe(keys, ksl);
    wipe(args, al);
    return r;
}
