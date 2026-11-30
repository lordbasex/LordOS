/* mailpriv_test.c — lord-mailpriv (docs/MAIL-SIGN-ENCRYPT.md): the answer line read strictly (with a fuzz pass), the
 * OpenPGP and S/MIME parsers on hostile input under ASan (in this process), then the helper itself against GnuPG and
 * OpenSSL in a temporary folder: keys made here and used by gpg, keys made by gpg (Ed25519 and RSA, with and without a
 * passphrase) and used here, detached signatures, messages encrypted both ways with compression and inline signatures,
 * backups gpg imports, revocations, lookups, and S/MIME with openssl's cms and pkcs12. A part whose tool is missing
 * prints "skipped: needs gpg / openssl".
 *
 *   build/mailpriv-test build/lord-mailpriv */
#include "../src/mail/mailprivc.h"
#include "../src/mail/mailprivp.h"
#include "../src/mail/pgpw.h"

#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int pass, failed;
#define CHECK(c, ...) do { if (c) pass++; else { failed++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

static const char *helper;
static char dir[256];

static int memfd_of(const void *p, size_t n) {
    int fd = memfd_create("t", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return -1;
    if (n && write(fd, p, n) != (ssize_t)n) { close(fd); return -1; }
    lseek(fd, 0, SEEK_SET);
    fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE);
    return fd;
}
static int memfd_str(const char *s) { return s ? memfd_of(s, strlen(s)) : -1; }

static char *read_fd(int fd, size_t *n) {
    struct stat st;
    *n = 0;
    if (fd < 0 || fstat(fd, &st)) return NULL;
    char *b = malloc((size_t)st.st_size + 1);
    if (!b) return NULL;
    ssize_t r = pread(fd, b, (size_t)st.st_size, 0);
    if (r < 0) r = 0;
    b[r] = 0;
    *n = (size_t)r;
    return b;
}

static char *read_file(const char *path, size_t *n) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    char *b = read_fd(fd, n);
    if (fd >= 0) close(fd);
    return b;
}

static int write_file(const char *path, const void *p, size_t n) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    int bad = n && write(fd, p, n) != (ssize_t)n;
    close(fd);
    return bad ? -1 : 0;
}

/* a job: strings in, outputs out (malloc'd, may be NULL) */
static int job(int j, const char *key, size_t kl, const char *in, size_t il, const char *passw, const char *keys, size_t ksl, const char *args,
               MailPrivAnswer *a, char **o1, size_t *o1l, char **o2, size_t *o2l) {
    MailPrivFds f = { key ? memfd_of(key, kl) : -1, in ? memfd_of(in, il) : -1, memfd_str(passw), keys ? memfd_of(keys, ksl) : -1, memfd_str(args) };
    int r1 = -1, r2 = -1;
    int rc = mailpriv_run(helper, j, (int64_t)time(NULL), &f, a, &r1, &r2);
    size_t d;
    if (o1) *o1 = read_fd(r1, o1l ? o1l : &d);
    if (o2) *o2 = read_fd(r2, o2l ? o2l : &d);
    if (r1 >= 0) close(r1);
    if (r2 >= 0) close(r2);
    int *all = &f.key;
    for (int i = 0; i < 5; i++) if (all[i] >= 0) close(all[i]);
    return rc;
}

static int sh(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static int sh(const char *fmt, ...) {
    char cmd[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cmd, sizeof cmd, fmt, ap);
    va_end(ap);
    char full[8192];
    snprintf(full, sizeof full, "cd '%s' && export GNUPGHOME='%s/g' && { %s ; } >/dev/null 2>&1", dir, dir, cmd);
    return system(full);
}

static int have(const char *tool) { char c[128]; snprintf(c, sizeof c, "command -v %s >/dev/null 2>&1", tool); return system(c) == 0; }

/* ---- the answer line ---- */

static void test_lines(void) {
    MailPrivAnswer a;
    static const char *good[] = {
        "ok\n", "error bad-pass\n", "has 1011\n", "dec none - -\n", "dec valid 0123456789abcdef0123456789abcdef01234567 ana@x.test\n",
        "key pgp 0123456789abcdef0123456789abcdef01234567 1700000000 0 ana@example.test\n",
        "key smime 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef 1 2 -\n",
    };
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) CHECK(!mailpriv_answer_parse(good[i], strlen(good[i]), &a), "good %s", good[i]);
    static const char *bad[] = {
        "", "ok", "ok \n", " ok\n", "OK\n", "error\n", "error Bad\n", "error a b\n", "has 12\n", "has \n", "dec maybe - -\n", "dec none - ana@x.test\n", "dec unknown - ana@x.test\n",
        "dec none 0123456789abcdef0123456789abcdef01234567 -\n", "dec valid 0123 -\n", "dec valid 0123456789ABCDEF0123456789abcdef01234567 -\n",
        "key pgp 0123 1 2 -\n", "key gpg 0123456789abcdef0123456789abcdef01234567 1 2 -\n",
        "key pgp 0123456789abcdef0123456789abcdef01234567 -1 2 -\n", "key pgp 0123456789abcdef0123456789abcdef01234567 1 2 Ana@x.y\n",
        "key pgp 0123456789abcdef0123456789abcdef01234567 1 2 a\"b@x.y\n", "ok\nok\n",
        "error aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) CHECK(mailpriv_answer_parse(bad[i], strlen(bad[i]), &a), "bad #%zu", i);
    CHECK(mailpriv_answer_parse("ok\0\n", 4, &a), "a NUL in the line");
    /* fuzz: mutations of the good lines never crash and never give a key id or address with a character outside the sets */
    srand(7);
    for (int it = 0; it < 20000; it++) {
        char l[MAILPRIV_LINE_MAX + 8];
        const char *g = good[rand() % (int)(sizeof good / sizeof *good)];
        size_t n = strlen(g);
        memcpy(l, g, n + 1);
        for (int m = 0; m < 1 + rand() % 3; m++) l[rand() % (int)n] = (char)(rand() % 256);
        if (!mailpriv_answer_parse(l, n, &a)) {
            CHECK(strspn(a.id, "0123456789abcdef") == strlen(a.id), "id");
            CHECK(strspn(a.email, "abcdefghijklmnopqrstuvwxyz0123456789._%+-@") == strlen(a.email), "email");
            CHECK(strspn(a.reason, "abcdefghijklmnopqrstuvwxyz-") == strlen(a.reason), "reason");
        } else pass++;
    }
    int job;
    int64_t now;
    CHECK(!mailpriv_request_parse("sign-pgp 1700000000\n", &job, &now) && job == MP_SIGN_PGP && now == 1700000000, "request");
    CHECK(mailpriv_request_parse("sign-pgp 1700000000\nx", &job, &now) && mailpriv_request_parse("rm 1\n", &job, &now) &&
          mailpriv_request_parse("sign-pgp -1\n", &job, &now), "bad requests");
    CHECK(mailpriv_job_needs_key(MP_DECRYPT_PGP) && !mailpriv_job_needs_key(MP_GEN_PGP) && !mailpriv_job_needs_key(MP_LOOKUP_PGP) &&
          !mailpriv_job_needs_key(MP_IMPORT_SMIME), "needs key");
}

/* ---- the parsers on hostile input, in this process (ASan) ---- */

static void test_hostile(void) {
    PwSecret k;
    int64_t now = 1800000000;
    CHECK(!pw_generate("Fuzz", "fuzz@example.test", now, 0, &k), "generate");
    static const uint8_t msg[] = "Content-Type: text/plain\r\n\r\nhola\r\n";
    PwBuf enc = { 0 }, sig = { 0 };
    PgpKeyring kr = { 0 };
    pgp_keyring_add_untrusted(&kr, (const char *)k.pub.p, k.pub.n, now);
    CHECK(kr.n == 2 && kr.keys[1].can_encrypt == 1 && kr.keys[0].can_sign && !kr.keys[0].can_encrypt, "own key reads back (%d)", kr.n);
    char err[32];
    CHECK(!pw_encrypt(NULL, NULL, 0, &k, msg, sizeof msg - 1, now, &enc, err, sizeof err), "encrypt to self");
    CHECK(!pw_sign_detached(&k, msg, sizeof msg - 1, now, &sig), "sign");
    CHECK(pgp_verify_detached(&kr, (const char *)msg, sizeof msg - 1, (const char *)sig.p, sig.n, now, err, sizeof err) > 0, "own signature verifies");
    uint8_t *out = NULL;
    size_t ol = 0;
    int st = 0;
    char who[41];
    CHECK(!pw_decrypt(&k, enc.p, enc.n, &kr, now, 1 << 20, &out, &ol, &st, who, err, sizeof err) && ol == sizeof msg - 1 && !memcmp(out, msg, ol),
          "decrypt own (%s)", err);
    free(out);
    /* every single-byte change of the message: refused or (at most) the same text, never a crash */
    int refused = 0;
    for (size_t i = 0; i < enc.n; i++) {
        uint8_t *m = malloc(enc.n);
        memcpy(m, enc.p, enc.n);
        m[i] ^= (uint8_t)(1 + i % 255);
        out = NULL;
        if (pw_decrypt(&k, m, enc.n, &kr, now, 1 << 20, &out, &ol, &st, who, err, sizeof err)) refused++;
        else CHECK(ol == sizeof msg - 1 && !memcmp(out, msg, ol), "a changed message decrypted to something else at %zu", i);
        free(out);
        free(m);
    }
    CHECK(refused >= (int)enc.n - 40, "changed messages refused (%d of %zu)", refused, enc.n);
    srand(11);
    for (int it = 0; it < 3000; it++) {
        size_t n = (size_t)(rand() % 600);
        uint8_t *m = malloc(n + 1);
        for (size_t i = 0; i < n; i++) m[i] = (uint8_t)rand();
        if (n && it % 3 == 0) m[0] = (uint8_t)(0xC0 | (rand() % 64));
        out = NULL;
        pw_decrypt(&k, m, n, &kr, now, 1 << 20, &out, &ol, &st, who, err, sizeof err);
        free(out);
        PwSecret x;
        if (!pw_secret_read(m, n, "p", 1, &x, err, sizeof err)) pw_secret_free(&x);
        PgpKeyring r2 = { 0 };
        pgp_keyring_add_untrusted(&r2, (const char *)m, n, now);
        pgp_keyring_free(&r2);
        free(m);
    }
    /* truncations of the key itself */
    for (size_t n = 0; n < k.bare.n; n += 7) {
        PwSecret x;
        if (!pw_secret_read(k.bare.p, n, NULL, 0, &x, err, sizeof err)) pw_secret_free(&x);
    }
    pass++;
    pgp_keyring_free(&kr);
    pwb_free(&enc);
    pwb_free(&sig);
    pw_secret_free(&k);
}

/* ---- against GnuPG ---- */

static char *gpg_out(const char *cmd, size_t *n) {
    char path[300];
    snprintf(path, sizeof path, "%s/out.txt", dir);
    unlink(path);
    char full[1200];
    snprintf(full, sizeof full, "%s > out.txt", cmd);
    sh("%s", full);
    return read_file(path, n);
}

static void test_gpg(void) {
    if (!have("gpg")) { printf("skipped: needs gpg (OpenPGP interop)\n"); return; }
    sh("mkdir -p g && chmod 700 g");
    sh("gpg --batch --pinentry-mode loopback --passphrase '' --quick-gen-key 'Bob <bob@example.test>' ed25519 sign 1y");
    size_t n;
    char *fprline = gpg_out("gpg --batch --with-colons --list-keys bob@example.test | grep '^fpr' | head -1 | cut -d: -f10", &n);
    char bobfpr[64] = "";
    if (fprline) sscanf(fprline, "%63s", bobfpr);
    free(fprline);
    CHECK(strlen(bobfpr) == 40, "gpg made Bob's key");
    sh("gpg --batch --pinentry-mode loopback --passphrase '' --quick-add-key %s cv25519 encr 1y", bobfpr);
    sh("gpg --batch --armor --export bob@example.test > bob.pub");
    size_t bobl;
    char *bobpub = read_file("bob.pub", &bobl);
    char p[300];
    snprintf(p, sizeof p, "%s/bob.pub", dir);
    free(bobpub);
    bobpub = read_file(p, &bobl);
    CHECK(bobpub && bobl > 100, "Bob's public key");

    /* 1. a key made here */
    MailPrivAnswer a;
    char *sec = NULL, *pub = NULL;
    size_t sl = 0, pl = 0;
    CHECK(!job(MP_GEN_PGP, NULL, 0, NULL, 0, NULL, NULL, 0, "Ana Prueba\nana@example.test\n730\n", &a, &sec, &sl, &pub, &pl) && a.type == MPA_KEY &&
          !a.smime && !strcmp(a.email, "ana@example.test") && a.expires > a.created, "gen-pgp (%s)", a.reason);
    CHECK(sec && strstr(sec, "BEGIN PGP PRIVATE KEY BLOCK") && pub && strstr(pub, "BEGIN PGP PUBLIC KEY BLOCK"), "gen outputs");
    char anafpr[41];
    memcpy(anafpr, a.id, 41);
    snprintf(p, sizeof p, "%s/ana.pub", dir); write_file(p, pub, pl);
    snprintf(p, sizeof p, "%s/ana.sec", dir); write_file(p, sec, sl);
    CHECK(!sh("gpg --batch --import ana.pub"), "gpg imports the public key");
    char *col = gpg_out("gpg --batch --with-colons --list-keys ana@example.test", &n);
    char up[41];
    for (int i = 0; i < 41; i++) up[i] = (char)(anafpr[i] >= 'a' && anafpr[i] <= 'f' ? anafpr[i] - 32 : anafpr[i]);
    CHECK(col && strstr(col, up) && strstr(col, "ana@example.test") && !strstr(col, "pub:e:") && !strstr(col, "pub:i:") && !strstr(col, "pub:r:"), "gpg sees Ana's key, valid");
    CHECK(col && strstr(col, "sub:") && strstr(col, ":ed25519:") && strstr(col, ":cv25519:"), "gpg sees ed25519 + cv25519");
    free(col);
    CHECK(!sh("gpg --batch --import ana.sec"), "gpg imports the bare secret key");

    /* 2. a detached signature gpg verifies */
    const char *ent = "Content-Type: text/plain; charset=utf-8\r\n\r\nHola, esto es una prueba.\r\n";
    char *sig = NULL;
    size_t sgl = 0;
    CHECK(!job(MP_SIGN_PGP, sec, sl, ent, strlen(ent), NULL, NULL, 0, NULL, &a, &sig, &sgl, NULL, NULL) && a.type == MPA_OK, "sign-pgp (%s)", a.reason);
    snprintf(p, sizeof p, "%s/ent.txt", dir); write_file(p, ent, strlen(ent));
    snprintf(p, sizeof p, "%s/ent.sig", dir); write_file(p, sig ? sig : "", sgl);
    CHECK(!sh("gpg --batch --verify ent.sig ent.txt"), "gpg verifies our signature");
    snprintf(p, sizeof p, "%s/ent2.txt", dir); write_file(p, "Content-Type: text/plain\r\n\r\nchanged\r\n", 37);
    CHECK(sh("gpg --batch --verify ent.sig ent2.txt"), "gpg refuses it over changed text");
    free(sig);

    /* 3. a message to Bob (and Ana's own copy) that gpg decrypts */
    char *msg = NULL;
    size_t ml = 0;
    CHECK(!job(MP_ENCRYPT_PGP, sec, sl, ent, strlen(ent), NULL, bobpub, bobl, "bob@example.test\n", &a, &msg, &ml, NULL, NULL) && a.type == MPA_OK,
          "encrypt-pgp (%s)", a.reason);
    snprintf(p, sizeof p, "%s/m.asc", dir); write_file(p, msg ? msg : "", ml);
    char *dec = gpg_out("gpg --batch --decrypt m.asc", &n);
    CHECK(dec && n == strlen(ent) && !memcmp(dec, ent, n), "gpg decrypts our message");
    free(dec);
    free(msg);
    /* Bcc: a hidden recipient (wildcard key ID), which gpg still decrypts */
    msg = NULL;
    CHECK(!job(MP_ENCRYPT_PGP, sec, sl, ent, strlen(ent), NULL, bobpub, bobl, "bcc:bob@example.test\n", &a, &msg, &ml, NULL, NULL) && a.type == MPA_OK,
          "encrypt-pgp to a hidden recipient (%s)", a.reason);
    snprintf(p, sizeof p, "%s/mh.asc", dir); write_file(p, msg ? msg : "", ml);
    char *lst = gpg_out("gpg --batch --list-packets mh.asc 2>&1", &n);
    char bobid[17];
    memcpy(bobid, bobfpr + 24, 16); bobid[16] = 0;
    CHECK(lst && strstr(lst, "keyid 0000000000000000") && !strstr(lst, bobid), "the hidden recipient's key ID is not in the message");
    free(lst);
    dec = gpg_out("gpg --batch --try-all-secrets --decrypt mh.asc", &n);
    CHECK(dec && n == strlen(ent) && !memcmp(dec, ent, n), "gpg decrypts it as a hidden recipient");
    free(dec);
    free(msg);
    CHECK(!job(MP_ENCRYPT_SMIME, NULL, 0, ent, strlen(ent), NULL, NULL, 0, "bcc:dana@example.test\n", &a, NULL, NULL, NULL, NULL) && a.type == MPA_ERROR,
          "S/MIME never takes a hidden recipient");
    CHECK(!job(MP_ENCRYPT_PGP, sec, sl, ent, strlen(ent), NULL, bobpub, bobl, "bob@example.test\nnobody@example.test\n", &a, NULL, NULL, NULL, NULL) &&
          a.type == MPA_ERROR && !strcmp(a.reason, "recipient-key"), "no key for a recipient: refused");
    CHECK(!job(MP_LOOKUP_PGP, NULL, 0, NULL, 0, NULL, bobpub, bobl, "bob@example.test\nnobody@example.test\nBOB@example.test\n", &a, NULL, NULL, NULL, NULL) &&
          a.type == MPA_HAS && !strcmp(a.has, "101"), "lookup-pgp (%s)", a.has);

    /* 4. a message gpg encrypts to Ana, signed by Bob and compressed: decrypted here, the signature checked */
    snprintf(p, sizeof p, "%s/plain.txt", dir); write_file(p, ent, strlen(ent));
    sh("gpg --batch --yes --trust-model always --armor -u bob@example.test --sign --encrypt -r ana@example.test -o g2a.asc plain.txt");
    size_t gl;
    snprintf(p, sizeof p, "%s/g2a.asc", dir);
    char *g2a = read_file(p, &gl);
    char *pt = NULL;
    size_t ptl = 0;
    CHECK(g2a && !job(MP_DECRYPT_PGP, sec, sl, g2a, gl, NULL, bobpub, bobl, "bob@example.test\n", &a, &pt, &ptl, NULL, NULL) && a.type == MPA_DEC, "decrypt-pgp (%s)", a.reason);
    CHECK(!strcmp(a.email, "bob@example.test"), "the inline signer's certified address is the From address (%s)", a.email);
    CHECK(pt && ptl == strlen(ent) && !memcmp(pt, ent, ptl), "the text gpg encrypted");
    char lb[41];
    for (int i = 0; i < 41; i++) lb[i] = (char)(bobfpr[i] >= 'A' && bobfpr[i] <= 'F' ? bobfpr[i] + 32 : bobfpr[i]);
    CHECK(a.sig == MPS_VALID && !strcmp(a.who, lb), "Bob's inline signature verifies (%d %s)", a.sig, a.who);
    free(pt);
    CHECK(!job(MP_DECRYPT_PGP, sec, sl, g2a, gl, NULL, NULL, 0, NULL, &a, NULL, NULL, NULL, NULL) && a.type == MPA_DEC && a.sig == MPS_UNKNOWN,
          "without Bob's key: unknown");
    CHECK(!job(MP_DECRYPT_PGP, sec, sl, g2a, gl, NULL, bobpub, bobl, "mallory@example.test\n", &a, NULL, NULL, NULL, NULL) && a.sig == MPS_VALID &&
          !strcmp(a.email, "bob@example.test"), "another From: the key's own address comes back, never the claimed one");
    free(g2a);
    sh("gpg --batch --yes --trust-model always -z 0 --encrypt -r bob@example.test -o g2b.gpg plain.txt");
    snprintf(p, sizeof p, "%s/g2b.gpg", dir);
    char *g2b = read_file(p, &gl);
    CHECK(g2b && !job(MP_DECRYPT_PGP, sec, sl, g2b, gl, NULL, NULL, 0, NULL, &a, NULL, NULL, NULL, NULL) && a.type == MPA_ERROR &&
          !strcmp(a.reason, "not-for-me"), "a message for someone else (%s)", a.reason);
    free(g2b);

    /* 5. a backup gpg imports with its passphrase, and that we read back */
    char *bk = NULL;
    size_t bkl = 0;
    CHECK(!job(MP_BACKUP_PGP, sec, sl, NULL, 0, "frase segura", NULL, 0, NULL, &a, &bk, &bkl, NULL, NULL) && a.type == MPA_OK, "backup-pgp (%s)", a.reason);
    CHECK(!job(MP_BACKUP_PGP, sec, sl, NULL, 0, NULL, NULL, 0, NULL, &a, NULL, NULL, NULL, NULL) && a.type == MPA_ERROR && !strcmp(a.reason, "need-pass"),
          "no backup without a passphrase");
    snprintf(p, sizeof p, "%s/bk.asc", dir); write_file(p, bk ? bk : "", bkl);
    sh("mkdir -p g3 && chmod 700 g3");
    char cmd[600];
    snprintf(cmd, sizeof cmd, "GNUPGHOME='%s/g3' gpg --batch --pinentry-mode loopback --passphrase 'frase segura' --import bk.asc", dir);
    CHECK(!sh("%s", cmd), "gpg imports the backup");
    snprintf(cmd, sizeof cmd, "GNUPGHOME='%s/g3' gpg --batch --with-colons --list-secret-keys", dir);
    col = gpg_out(cmd, &n);
    CHECK(col && strstr(col, up) && strstr(col, "ssb:"), "the backup's secret keys are in gpg");
    free(col);
    char *back = NULL;
    CHECK(!job(MP_IMPORT_PGP, NULL, 0, bk, bkl, "frase segura", NULL, 0, NULL, &a, &back, NULL, NULL, NULL) && a.type == MPA_KEY && !strcmp(a.id, anafpr),
          "our backup reads back (%s)", a.reason);
    free(back);
    CHECK(!job(MP_IMPORT_PGP, NULL, 0, bk, bkl, "otra", NULL, 0, NULL, &a, NULL, NULL, NULL, NULL) && a.type == MPA_ERROR && !strcmp(a.reason, "bad-pass"),
          "wrong passphrase (%s)", a.reason);
    CHECK(!job(MP_IMPORT_PGP, NULL, 0, bk, bkl, NULL, NULL, 0, NULL, &a, NULL, NULL, NULL, NULL) && a.type == MPA_ERROR && !strcmp(a.reason, "need-pass"),
          "no passphrase (%s)", a.reason);
    free(bk);

    /* 6. keys gpg made, protected: Ed25519 (Bob) and RSA (Carl), imported and used here */
    sh("gpg --batch --pinentry-mode loopback --passphrase 'pw1' --armor --export-secret-keys bob@example.test > bob.sec");
    snprintf(p, sizeof p, "%s/bob.sec", dir);
    size_t bsl;
    char *bobsec = read_file(p, &bsl);
    char *bobbare = NULL;
    size_t bbl = 0;
    CHECK(bobsec && !job(MP_IMPORT_PGP, NULL, 0, bobsec, bsl, "pw1", NULL, 0, NULL, &a, &bobbare, &bbl, NULL, NULL) && a.type == MPA_KEY &&
          !strcmp(a.id, lb) && !strcmp(a.email, "bob@example.test"), "gpg's Ed25519 key imported (%s)", a.reason);
    sh("gpg --batch --yes --trust-model always --encrypt -r bob@example.test -o a2b.gpg plain.txt");
    snprintf(p, sizeof p, "%s/a2b.gpg", dir);
    char *a2b = read_file(p, &gl);
    pt = NULL;
    CHECK(a2b && bobbare && !job(MP_DECRYPT_PGP, bobbare, bbl, a2b, gl, NULL, NULL, 0, NULL, &a, &pt, &ptl, NULL, NULL) && a.type == MPA_DEC &&
          pt && ptl == strlen(ent) && !memcmp(pt, ent, ptl), "decrypted with gpg's Curve25519 subkey (%s)", a.reason);
    free(pt); free(a2b); free(bobsec); free(bobbare);

    sh("gpg --batch --pinentry-mode loopback --passphrase '' --quick-gen-key 'Carl <carl@example.test>' rsa2048 default 1y");
    char *cf = gpg_out("gpg --batch --with-colons --list-keys carl@example.test | grep '^fpr' | head -1 | cut -d: -f10", &n);
    char carlfpr[64] = "";
    if (cf) sscanf(cf, "%63s", carlfpr);
    free(cf);
    sh("gpg --batch --pinentry-mode loopback --passphrase '' --quick-add-key %s rsa2048 encr 1y", carlfpr);
    sh("gpg --batch --armor --export carl@example.test > carl.pub");
    sh("gpg --batch --pinentry-mode loopback --passphrase 'pw2' --armor --export-secret-keys carl@example.test > carl.sec");
    snprintf(p, sizeof p, "%s/carl.pub", dir);
    size_t cpl;
    char *carlpub = read_file(p, &cpl);
    snprintf(p, sizeof p, "%s/carl.sec", dir);
    size_t csl;
    char *carlsec = read_file(p, &csl);
    char *carlbare = NULL;
    size_t cbl = 0;
    CHECK(carlsec && !job(MP_IMPORT_PGP, NULL, 0, carlsec, csl, "pw2", NULL, 0, NULL, &a, &carlbare, &cbl, NULL, NULL) && a.type == MPA_KEY &&
          !strcmp(a.email, "carl@example.test"), "gpg's RSA key imported (%s)", a.reason);
    msg = NULL;
    CHECK(carlpub && !job(MP_ENCRYPT_PGP, sec, sl, ent, strlen(ent), NULL, carlpub, cpl, "carl@example.test\n", &a, &msg, &ml, NULL, NULL) && a.type == MPA_OK,
          "encrypt to an RSA key (%s)", a.reason);
    snprintf(p, sizeof p, "%s/m2.asc", dir); write_file(p, msg ? msg : "", ml);
    dec = gpg_out("gpg --batch --decrypt m2.asc", &n);
    CHECK(dec && n == strlen(ent) && !memcmp(dec, ent, n), "gpg decrypts our RSA message");
    free(dec); free(msg);
    sh("gpg --batch --yes --trust-model always --encrypt -r carl@example.test -o a2c.gpg plain.txt");
    snprintf(p, sizeof p, "%s/a2c.gpg", dir);
    char *a2c = read_file(p, &gl);
    pt = NULL;
    CHECK(a2c && carlbare && !job(MP_DECRYPT_PGP, carlbare, cbl, a2c, gl, NULL, NULL, 0, NULL, &a, &pt, &ptl, NULL, NULL) && a.type == MPA_DEC &&
          pt && ptl == strlen(ent) && !memcmp(pt, ent, ptl), "decrypted with an RSA key (%s)", a.reason);
    free(pt); free(a2c);
    sig = NULL;
    CHECK(carlbare && !job(MP_SIGN_PGP, carlbare, cbl, ent, strlen(ent), NULL, NULL, 0, NULL, &a, &sig, &sgl, NULL, NULL) && a.type == MPA_OK, "RSA signature");
    snprintf(p, sizeof p, "%s/ent.sig", dir); write_file(p, sig ? sig : "", sgl);
    CHECK(!sh("gpg --batch --verify ent.sig ent.txt"), "gpg verifies our RSA signature");
    free(sig); free(carlpub); free(carlsec); free(carlbare);

    /* 7. a revocation gpg takes */
    char *rev = NULL;
    size_t rl = 0;
    CHECK(!job(MP_REVOKE_PGP, sec, sl, NULL, 0, NULL, NULL, 0, NULL, &a, &rev, &rl, NULL, NULL) && a.type == MPA_OK, "revoke-pgp");
    snprintf(p, sizeof p, "%s/rev.asc", dir); write_file(p, rev ? rev : "", rl);
    CHECK(!sh("gpg --batch --import rev.asc"), "gpg imports the revocation");
    col = gpg_out("gpg --batch --with-colons --list-keys ana@example.test", &n);
    CHECK(col && strstr(col, "pub:r:"), "gpg shows Ana's key revoked");
    free(col);
    free(rev);
    CHECK(!job(MP_SIGN_PGP, "junk", 4, ent, strlen(ent), NULL, NULL, 0, NULL, &a, NULL, NULL, NULL, NULL) && a.type == MPA_ERROR && !strcmp(a.reason, "no-key"),
          "a key that isn't one");
    free(sec); free(pub); free(bobpub);
}

/* ---- against OpenSSL ---- */

static void test_smime(void) {
    if (!have("openssl")) { printf("skipped: needs openssl (S/MIME interop)\n"); return; }
    CHECK(!sh("openssl req -x509 -newkey rsa:2048 -nodes -keyout dana.key -out dana.crt -days 30 -subj '/CN=Dana/emailAddress=dana@example.test' "
              "-addext 'subjectAltName=email:dana@example.test' -addext 'keyUsage=digitalSignature,keyEncipherment'"), "openssl made a certificate");
    CHECK(!sh("openssl pkcs12 -export -inkey dana.key -in dana.crt -passout pass:pw3 -out dana.p12"), "a .p12");
    char p[300];
    size_t n, pl;
    snprintf(p, sizeof p, "%s/dana.p12", dir);
    char *p12 = read_file(p, &pl);
    MailPrivAnswer a;
    char *blob = NULL, *cert = NULL;
    size_t bl = 0, cl = 0;
    CHECK(p12 && !job(MP_IMPORT_SMIME, NULL, 0, p12, pl, "pw3", NULL, 0, NULL, &a, &blob, &bl, &cert, &cl) && a.type == MPA_KEY && a.smime &&
          !strcmp(a.email, "dana@example.test") && a.expires > a.created, "import-smime (%s)", a.reason);
    CHECK(!job(MP_IMPORT_SMIME, NULL, 0, p12, pl, "wrong", NULL, 0, NULL, &a, NULL, NULL, NULL, NULL) && a.type == MPA_ERROR && !strcmp(a.reason, "bad-pass"),
          "a wrong .p12 passphrase");
    CHECK(cert && strstr(cert, "BEGIN CERTIFICATE") && !strstr(cert, "PRIVATE"), "the certificate alone comes back");
    const char *ent = "Content-Type: text/plain\r\n\r\nS/MIME prueba\r\n";
    snprintf(p, sizeof p, "%s/sent.txt", dir); write_file(p, ent, strlen(ent));
    char *sig = NULL;
    size_t sgl = 0;
    CHECK(!job(MP_SIGN_SMIME, blob, bl, ent, strlen(ent), NULL, NULL, 0, NULL, &a, &sig, &sgl, NULL, NULL) && a.type == MPA_OK, "sign-smime");
    snprintf(p, sizeof p, "%s/s.der", dir); write_file(p, sig ? sig : "", sgl);
    CHECK(!sh("openssl cms -verify -binary -inform DER -in s.der -content sent.txt -noverify"), "openssl verifies our S/MIME signature");
    free(sig);
    char *enc = NULL;
    size_t el = 0;
    CHECK(!job(MP_ENCRYPT_SMIME, blob, bl, ent, strlen(ent), NULL, cert, cl, "dana@example.test\n", &a, &enc, &el, NULL, NULL) && a.type == MPA_OK,
          "encrypt-smime (%s)", a.reason);
    snprintf(p, sizeof p, "%s/e.der", dir); write_file(p, enc ? enc : "", el);
    snprintf(p, sizeof p, "%s/e.out", dir);
    sh("openssl cms -decrypt -binary -inform DER -in e.der -recip dana.crt -inkey dana.key -out e.out");
    char *d = read_file(p, &n);
    CHECK(d && n == strlen(ent) && !memcmp(d, ent, n), "openssl decrypts our S/MIME message");
    free(d); free(enc);
    CHECK(!job(MP_ENCRYPT_SMIME, blob, bl, ent, strlen(ent), NULL, cert, cl, "nobody@example.test\n", &a, NULL, NULL, NULL, NULL) && a.type == MPA_ERROR,
          "no certificate for a recipient");
    sh("openssl cms -encrypt -binary -aes256 -outform DER -in sent.txt -out o2d.der dana.crt");
    snprintf(p, sizeof p, "%s/o2d.der", dir);
    size_t ol;
    char *o2d = read_file(p, &ol);
    char *pt = NULL;
    size_t ptl = 0;
    CHECK(o2d && !job(MP_DECRYPT_SMIME, blob, bl, o2d, ol, NULL, NULL, 0, NULL, &a, &pt, &ptl, NULL, NULL) && a.type == MPA_DEC && pt && ptl == strlen(ent) &&
          !memcmp(pt, ent, ptl), "decrypt-smime (%s)", a.reason);
    free(pt); free(o2d);
    char *bk = NULL;
    size_t bkl = 0;
    CHECK(!job(MP_BACKUP_SMIME, blob, bl, NULL, 0, "pw4", NULL, 0, NULL, &a, &bk, &bkl, NULL, NULL) && a.type == MPA_OK, "backup-smime");
    snprintf(p, sizeof p, "%s/bk.p12", dir); write_file(p, bk ? bk : "", bkl);
    CHECK(!sh("openssl pkcs12 -in bk.p12 -passin pass:pw4 -nodes -out bk.pem"), "openssl opens the backup");
    snprintf(p, sizeof p, "%s/bk.pem", dir);
    d = read_file(p, &n);
    CHECK(d && strstr(d, "PRIVATE KEY") && strstr(d, "CERTIFICATE"), "the backup holds the key and the certificate");
    free(d); free(bk);
    CHECK(!job(MP_LOOKUP_SMIME, NULL, 0, NULL, 0, NULL, cert, cl, "dana@example.test\nnobody@example.test\n", &a, NULL, NULL, NULL, NULL) && a.type == MPA_HAS &&
          !strcmp(a.has, "10"), "lookup-smime");
    /* hostile .p12 and CMS: refused, never a crash */
    srand(5);
    int answered = 0;
    for (int it = 0; it < 60; it++) {
        char *m = malloc(pl);
        memcpy(m, p12, pl);
        for (int k = 0; k < 4; k++) m[rand() % (int)pl] ^= (char)(1 + rand() % 255);
        if (!job(it % 2 ? MP_IMPORT_SMIME : MP_DECRYPT_SMIME, blob, bl, m, pl, "pw3", NULL, 0, NULL, &a, NULL, NULL, NULL, NULL)) answered++;
        free(m);
    }
    CHECK(answered == 60, "every hostile .p12 / CMS answered (%d)", answered);
    free(p12); free(blob); free(cert);
}

int main(int argc, char **argv) {
    if (argc != 2) { fprintf(stderr, "usage: mailpriv-test build/lord-mailpriv\n"); return 2; }
    helper = argv[1];
    test_lines();
    test_hostile();
    snprintf(dir, sizeof dir, "/tmp/mailpriv-test-XXXXXX");
    if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
    test_gpg();
    test_smime();
    char rm[1200];
    snprintf(rm, sizeof rm, "gpgconf --homedir '%s/g' --kill all >/dev/null 2>&1; gpgconf --homedir '%s/g3' --kill all >/dev/null 2>&1; rm -rf '%s'", dir, dir, dir);
    if (system(rm)) { }
    printf("mailpriv-test: %d passed, %d failed\n", pass, failed);
    return failed ? 1 : 0;
}
