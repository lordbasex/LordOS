/* mailsig_test.c — Mail's signature checks (docs/MAIL.md "Signatures"): lord-server's strict reading of lord-mailsig's
 * answer (with a fuzz pass), the request line, then lord-mailsig itself (argv[1]) on messages this test signs in a
 * temporary folder: OpenPGP with gpg (detached and clearsigned; with the key, without it, changed), S/MIME with openssl
 * (detached and opaque; a test authority, no authority, changed). A part whose tool is missing prints "skipped". */
#include "mail/mailsigc.h"
#include "mail/mailsigp.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static unsigned long long rng = 0x9e3779b97f4a7c15ull;
static unsigned rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (unsigned)rng; }

static int parse(const char *s, MailSigAnswer *a) { return mailsig_answer_parse(s, strlen(s), a); }

static void test_lines(void) {
    MailSigAnswer a;
    const char *fp = "0123456789abcdef0123456789abcdef01234567";
    char line[200];
    snprintf(line, sizeof line, "valid pgp %s -\n", fp);
    CHECK(!parse(line, &a) && a.status == MAILSIG_VALID && a.kind == MAILSIG_PGP && !strcmp(a.id, fp) && !a.email[0]);
    CHECK(!parse("unknown pgp - -\n", &a) && a.status == MAILSIG_UNKNOWN);
    CHECK(!parse("unknown smime - ana@example.org\n", &a) && !strcmp(a.email, "ana@example.org"));
    CHECK(!parse("invalid bad-signature\n", &a) && a.status == MAILSIG_INVALID && !strcmp(a.reason, "bad-signature"));
    CHECK(!parse("error malformed\n", &a) && a.status == MAILSIG_ERROR);
    /* strict: everything else is refused */
    CHECK(parse("valid pgp - -\n", &a));                                  /* valid needs an id */
    CHECK(parse("valid smime 0123456789abcdef0123456789abcdef01234567 -\n", &a));   /* smime ids are SHA-256 */
    CHECK(parse("valid pgp 0123456789ABCDEF0123456789ABCDEF01234567 -\n", &a));    /* lower case only */
    CHECK(parse("valid pgp - -", &a) && parse("unknown pgp - -\nX", &a) && parse("unknown pgp - - extra\n", &a));
    CHECK(parse("unknown pgp -  -\n", &a) && parse("UNKNOWN pgp - -\n", &a) && parse("unknown gpg - -\n", &a));
    CHECK(parse("unknown pgp - a\"b@x\n", &a) && parse("unknown pgp - <a@x>\n", &a) && parse("unknown pgp - noat\n", &a));
    CHECK(parse("invalid Bad\n", &a) && parse("invalid a b\n", &a) && parse("invalid {\"x\":1}\n", &a) && parse("\n", &a));
    CHECK(mailsig_answer_parse("unknown pgp - -\0\n", 17, &a));
    char json[400];
    parse("invalid bad-signature\n", &a);
    mailsig_answer_json(&a, json, sizeof json);
    CHECK(!strcmp(json, "{\"status\":\"invalid\",\"kind\":\"\",\"id\":\"\",\"email\":\"\",\"reason\":\"bad-signature\"}"));
    /* answers written by the helper read back */
    MailSigAnswer w = { .status = MAILSIG_UNKNOWN, .kind = MAILSIG_SMIME };
    snprintf(w.email, sizeof w.email, "x\"y@z");                          /* never written as is */
    mailsig_answer_line(&w, line, sizeof line);
    CHECK(!strcmp(line, "unknown smime - -\n"));
    /* request */
    int k, m;
    int64_t now;
    char from[256];
    CHECK(!mailsig_request_parse("pgp detached 1700000000 Ana@X.example\n", &k, &m, &now, from, sizeof from) && k == MAILSIG_PGP &&
          m == MAILSIG_DETACHED && now == 1700000000 && !strcmp(from, "ana@x.example"));
    CHECK(!mailsig_request_parse("pgp detached 1 -\n", &k, &m, &now, from, sizeof from) && !from[0]);
    CHECK(mailsig_request_parse("pgp opaque 1 -\n", &k, &m, &now, from, sizeof from) && mailsig_request_parse("smime clear 1 -\n", &k, &m, &now, from, sizeof from));
    CHECK(mailsig_request_parse("pgp detached 1 -", &k, &m, &now, from, sizeof from) && mailsig_request_parse("pgp detached -1 -\n", &k, &m, &now, from, sizeof from));
    CHECK(mailsig_request_parse("pgp detached 1\n", &k, &m, &now, from, sizeof from));
    CHECK(mailsig_request_parse("pgp detached 1 a\"b@x\n", &k, &m, &now, from, sizeof from) && mailsig_request_parse("pgp detached 1 a@b@c\n", &k, &m, &now, from, sizeof from));
    mailsig_request_line(MAILSIG_SMIME, MAILSIG_OPAQUE, 42, "Bo@Y.example", line, sizeof line);
    CHECK(!strcmp(line, "smime opaque 42 bo@y.example\n"));
    mailsig_request_line(MAILSIG_PGP, MAILSIG_CLEAR, 42, "x y@z", line, sizeof line);
    CHECK(!strcmp(line, "pgp clear 42 -\n"));
    /* CRLF */
    size_t cl;
    char *c = mailsig_crlf("a\nb\r\nc\n", 7, &cl);
    CHECK(c && cl == 9 && !memcmp(c, "a\r\nb\r\nc\r\n", 9));
    free(c);
    /* fuzz the reader */
    const char *seeds[] = { "valid pgp 0123456789abcdef0123456789abcdef01234567 a@b.c\n", "invalid bad-signature\n", "unknown smime - -\n" };
    for (int i = 0; i < 20000; i++) {
        char buf[200];
        const char *sd = seeds[i % 3];
        size_t n = strlen(sd);
        memcpy(buf, sd, n);
        for (int j = 0; j < 1 + (int)(rnd() % 4); j++) buf[rnd() % n] = (char)(rnd() % 256);
        if (rnd() % 4 == 0) n = rnd() % n + 1;
        MailSigAnswer f;
        if (!mailsig_answer_parse(buf, n, &f)) {
            /* whatever passes is well-formed */
            CHECK(f.status >= MAILSIG_VALID && f.status <= MAILSIG_ERROR);
            for (const char *p = f.email; *p; p++) CHECK(*p != '"' && *p != '\\' && (unsigned char)*p > 0x20);
            for (const char *p = f.reason; *p; p++) CHECK((*p >= 'a' && *p <= 'z') || *p == '-');
        }
        checks++;
    }
}

/* ---- the helper itself ---- */

static char tmp[256];

static int sh(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#include <stdarg.h>
static int sh(const char *fmt, ...) {
    char cmd[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cmd, sizeof cmd, fmt, ap);
    va_end(ap);
    return system(cmd);
}

static char *slurp_file(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *b = malloc(4 << 20);
    *n = b ? fread(b, 1, (4 << 20) - 1, f) : 0;
    fclose(f);
    if (b) b[*n] = 0;
    return b;
}

static int sealed(const void *p, size_t n) {
    int fd = memfd_create("t", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return -1;
    if (n && write(fd, p, n) != (ssize_t)n) { close(fd); return -1; }
    fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE);
    return fd;
}

static int sealed_file(const char *name) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", tmp, name);
    size_t n;
    char *b = slurp_file(p, &n);
    if (!b) return -1;
    int fd = sealed(b, n);
    free(b);
    return fd;
}

static const char *run_from = "";
static MailSigAnswer run(const char *helper, int kind, int mode, const char *data, const char *sig, const char *keys, const char *ca, int *content) {
    int df = sealed_file(data), sf = sig ? sealed_file(sig) : -1, kf = keys ? sealed_file(keys) : -1, cf = -1;
    if (ca) { char p[512]; snprintf(p, sizeof p, "%s/%s", tmp, ca); cf = open(p, O_RDONLY | O_CLOEXEC); }
    else if (kind == MAILSIG_SMIME) cf = sealed("", 0);
    MailSigAnswer a;
    mailsig_run_ca(helper, kind, mode, (int64_t)time(NULL), run_from, df, sf, kf, cf, &a, content);
    if (getenv("MAILSIG_DEBUG")) fprintf(stderr, "  %s/%s → %d %s %s %s\n", data, sig ? sig : "-", a.status, a.reason, a.id, a.email);
    if (df >= 0) close(df);
    if (sf >= 0) close(sf);
    if (kf >= 0) close(kf);
    if (cf >= 0) close(cf);
    return a;
}

static const char *DATA = "Content-Type: text/plain; charset=utf-8\r\n\r\nHello, this is signed.\r\n";

static void test_pgp(const char *helper) {
    if (sh("command -v gpg >/dev/null 2>&1")) { printf("  pgp: skipped: needs gpg\n"); return; }
    if (sh("cd %s && mkdir -m 700 g && GNUPGHOME=%s/g gpg --batch --pinentry-mode loopback --passphrase '' --quick-gen-key 'Test <t@sig.example>' ed25519 sign never >/dev/null 2>&1", tmp, tmp) ||
        sh("cd %s && GNUPGHOME=%s/g gpg --batch --pinentry-mode loopback --passphrase '' --quick-add-uid t@sig.example 'Old <old@sig.example>' >/dev/null 2>&1", tmp, tmp) ||
        sh("cd %s && GNUPGHOME=%s/g gpg --batch --pinentry-mode loopback --passphrase '' --quick-add-uid t@sig.example 'Second <Two@Sig.example>' >/dev/null 2>&1", tmp, tmp) ||
        sh("cd %s && GNUPGHOME=%s/g gpg --batch --pinentry-mode loopback --passphrase '' --quick-revoke-uid t@sig.example 'Old <old@sig.example>' >/dev/null 2>&1", tmp, tmp) ||
        sh("cd %s && GNUPGHOME=%s/g gpg --batch --armor --export t@sig.example > pub.asc 2>/dev/null", tmp, tmp) ||
        sh("cd %s && GNUPGHOME=%s/g gpg --batch --with-colons --fingerprint t@sig.example 2>/dev/null | awk -F: '/^fpr/{print tolower($10); exit}' > fpr", tmp, tmp) ||
        sh("cd %s && GNUPGHOME=%s/g gpg --batch --pinentry-mode loopback --passphrase '' --armor --detach-sign -o data.sig data 2>/dev/null", tmp, tmp) ||
        sh("cd %s && GNUPGHOME=%s/g gpg --batch --pinentry-mode loopback --passphrase '' --clearsign -o clear.asc plain 2>/dev/null", tmp, tmp) ||
        sh("cd %s && GNUPGHOME=%s/g gpg --batch --pinentry-mode loopback --passphrase '' --detach-sign -o data.bsig data 2>/dev/null", tmp, tmp) ||
        sh("cd %s && sed 's/signed/SIGNED/' data > changed && sed 's/Hola/HOLA/' clear.asc > clear-changed.asc", tmp) ||
        sh("cd %s && sed '/^Hash:/a Comment: shown but never hashed' clear.asc > clear-comment.asc", tmp) ||
        sh("cd %s && cp data.sig data-trail.sig && printf 'extra text after the armor\\n' >> data-trail.sig", tmp) ||
        sh("cd %s && cp data.bsig data-pkt.bsig && printf '\\315\\001x' >> data-pkt.bsig", tmp)) {
        printf("  pgp: skipped: gpg could not make the test key\n");
        sh("gpgconf --homedir %s/g --kill gpg-agent >/dev/null 2>&1", tmp);
        return;
    }
    sh("gpgconf --homedir %s/g --kill gpg-agent >/dev/null 2>&1", tmp);
    size_t n;
    char p[512];
    snprintf(p, sizeof p, "%s/fpr", tmp);
    char *fpr = slurp_file(p, &n);
    if (fpr && n && fpr[n - 1] == '\n') fpr[n - 1] = 0;
    run_from = "t@sig.example";
    MailSigAnswer a = run(helper, MAILSIG_PGP, MAILSIG_DETACHED, "data", "data.sig", "pub.asc", NULL, NULL);
    CHECK(a.status == MAILSIG_VALID && fpr && !strcmp(a.id, fpr) && !strcmp(a.email, "t@sig.example"));
    /* the address that matches From, among the key's certified user IDs (case folded) */
    run_from = "two@sig.example";
    a = run(helper, MAILSIG_PGP, MAILSIG_DETACHED, "data", "data.sig", "pub.asc", NULL, NULL);
    CHECK(a.status == MAILSIG_VALID && !strcmp(a.email, "two@sig.example"));
    /* a revoked user ID names nobody: From old@ gets another address back, so Mail warns "not the sender" */
    run_from = "old@sig.example";
    a = run(helper, MAILSIG_PGP, MAILSIG_DETACHED, "data", "data.sig", "pub.asc", NULL, NULL);
    CHECK(a.status == MAILSIG_VALID && a.email[0] && strcmp(a.email, "old@sig.example"));
    /* someone else's From: the key's own address comes back, never the From */
    run_from = "boss@bank.example";
    a = run(helper, MAILSIG_PGP, MAILSIG_DETACHED, "data", "data.sig", "pub.asc", NULL, NULL);
    CHECK(a.status == MAILSIG_VALID && a.email[0] && strcmp(a.email, "boss@bank.example"));
    run_from = "t@sig.example";
    a = run(helper, MAILSIG_PGP, MAILSIG_DETACHED, "data", "data.sig", NULL, NULL, NULL);
    CHECK(a.status == MAILSIG_UNKNOWN);
    a = run(helper, MAILSIG_PGP, MAILSIG_DETACHED, "changed", "data.sig", "pub.asc", NULL, NULL);
    CHECK(a.status == MAILSIG_INVALID);
    a = run(helper, MAILSIG_PGP, MAILSIG_DETACHED, "data", "data", "pub.asc", NULL, NULL);     /* not a signature */
    CHECK(a.status == MAILSIG_ERROR);
    int body = -1;
    a = run(helper, MAILSIG_PGP, MAILSIG_CLEAR, "clear.asc", NULL, "pub.asc", NULL, &body);
    CHECK(a.status == MAILSIG_VALID && fpr && !strcmp(a.id, fpr));
    /* the text exactly as verified comes back (Mail shows it instead of the part) */
    CHECK(body >= 0);
    if (body >= 0) {
        char bt[100] = "";
        ssize_t br = pread(body, bt, sizeof bt - 1, 0);
        CHECK(br == 15 && !memcmp(bt, "Hola, firmado.\n", 15));
        close(body);
    }
    /* an armor header other than Hash: is refused (it would be shown but never hashed) */
    a = run(helper, MAILSIG_PGP, MAILSIG_CLEAR, "clear-comment.asc", NULL, "pub.asc", NULL, NULL);
    CHECK(a.status == MAILSIG_ERROR && !strcmp(a.reason, "armor-header"));
    /* a detached signature with anything after it: text after the armor, or another packet after a binary signature */
    a = run(helper, MAILSIG_PGP, MAILSIG_DETACHED, "data", "data.bsig", "pub.asc", NULL, NULL);
    CHECK(a.status == MAILSIG_VALID);
    a = run(helper, MAILSIG_PGP, MAILSIG_DETACHED, "data", "data-trail.sig", "pub.asc", NULL, NULL);
    CHECK(a.status == MAILSIG_ERROR && !strcmp(a.reason, "trailing-data"));
    a = run(helper, MAILSIG_PGP, MAILSIG_DETACHED, "data", "data-pkt.bsig", "pub.asc", NULL, NULL);
    CHECK(a.status == MAILSIG_ERROR && !strcmp(a.reason, "trailing-data"));
    a = run(helper, MAILSIG_PGP, MAILSIG_CLEAR, "clear-changed.asc", NULL, "pub.asc", NULL, NULL);
    CHECK(a.status == MAILSIG_INVALID);
    free(fpr);
    printf("  pgp: ok\n");
}

static void test_smime(const char *helper) {
    if (sh("command -v openssl >/dev/null 2>&1")) { printf("  smime: skipped: needs openssl\n"); return; }
    if (sh("cd %s && openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout ca.key -out ca.pem -days 30 -subj '/CN=Test CA' "
           "-addext basicConstraints=critical,CA:TRUE -addext keyUsage=critical,keyCertSign >/dev/null 2>&1", tmp) ||
        sh("cd %s && openssl req -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout me.key -out me.csr -subj '/CN=Ana' >/dev/null 2>&1", tmp) ||
        sh("cd %s && printf 'subjectAltName=email:Ana@Sig.example\\nkeyUsage=digitalSignature\\nextendedKeyUsage=emailProtection\\n' > ext && "
           "openssl x509 -req -in me.csr -CA ca.pem -CAkey ca.key -CAcreateserial -out me.pem -days 30 -extfile ext >/dev/null 2>&1", tmp) ||
        sh("cd %s && openssl cms -sign -binary -in data -signer me.pem -inkey me.key -outform DER -out data.p7s >/dev/null 2>&1", tmp) ||
        sh("cd %s && openssl cms -sign -binary -nodetach -in data -signer me.pem -inkey me.key -outform DER -out data.p7m >/dev/null 2>&1", tmp) ||
        sh("cd %s && cp data.p7s trail.p7s && printf 'X' >> trail.p7s && cp data.p7m trail.p7m && printf '\\0\\0' >> trail.p7m", tmp)) {
        printf("  smime: skipped: openssl could not make the test certificates\n");
        return;
    }
    run_from = "ana@sig.example";
    MailSigAnswer a = run(helper, MAILSIG_SMIME, MAILSIG_DETACHED, "data", "data.p7s", NULL, "ca.pem", NULL);
    CHECK(a.status == MAILSIG_VALID && strlen(a.id) == 64 && !strcmp(a.email, "ana@sig.example"));
    run_from = "boss@bank.example";
    a = run(helper, MAILSIG_SMIME, MAILSIG_DETACHED, "data", "data.p7s", NULL, "ca.pem", NULL);
    CHECK(a.status == MAILSIG_VALID && !strcmp(a.email, "ana@sig.example"));       /* not the From: Mail warns */
    run_from = "ana@sig.example";
    a = run(helper, MAILSIG_SMIME, MAILSIG_DETACHED, "data", "data.p7s", NULL, NULL, NULL);       /* no authority */
    CHECK(a.status == MAILSIG_UNKNOWN && !strcmp(a.email, "ana@sig.example"));
    /* one DER object to its last byte: anything appended is refused */
    a = run(helper, MAILSIG_SMIME, MAILSIG_DETACHED, "data", "trail.p7s", NULL, "ca.pem", NULL);
    CHECK(a.status == MAILSIG_ERROR && !strcmp(a.reason, "trailing-data"));
    a = run(helper, MAILSIG_SMIME, MAILSIG_OPAQUE, "trail.p7m", NULL, NULL, "ca.pem", NULL);
    CHECK(a.status == MAILSIG_ERROR && !strcmp(a.reason, "trailing-data"));
    a = run(helper, MAILSIG_SMIME, MAILSIG_DETACHED, "changed", "data.p7s", NULL, "ca.pem", NULL);
    CHECK(a.status == MAILSIG_INVALID);
    a = run(helper, MAILSIG_SMIME, MAILSIG_DETACHED, "data", "data", NULL, "ca.pem", NULL);
    CHECK(a.status == MAILSIG_ERROR);
    int content = -1;
    a = run(helper, MAILSIG_SMIME, MAILSIG_OPAQUE, "data.p7m", NULL, NULL, "ca.pem", &content);
    CHECK(a.status == MAILSIG_VALID);
    CHECK(content >= 0);
    if (content >= 0) {
        char buf[200] = "";
        ssize_t r = pread(content, buf, sizeof buf - 1, 0);
        CHECK(r == (ssize_t)strlen(DATA) && !memcmp(buf, DATA, strlen(DATA)));
        CHECK((fcntl(content, F_GET_SEALS) & F_SEAL_WRITE) != 0);
        close(content);
    }
    /* a flipped byte inside the opaque message */
    char p[512];
    snprintf(p, sizeof p, "%s/data.p7m", tmp);
    size_t n;
    char *der = slurp_file(p, &n);
    if (der && n > 200) {
        for (size_t i = 0; i + 6 < n; i++) if (!memcmp(der + i, "signed", 6)) { der[i] = 'S'; break; }
        snprintf(p, sizeof p, "%s/bad.p7m", tmp);
        FILE *f = fopen(p, "wb");
        if (f) { fwrite(der, 1, n, f); fclose(f); }
        content = -1;
        a = run(helper, MAILSIG_SMIME, MAILSIG_OPAQUE, "bad.p7m", NULL, NULL, "ca.pem", &content);
        CHECK(a.status == MAILSIG_INVALID && content < 0);
    }
    free(der);
    /* random bytes as an opaque message */
    char junk[3000];
    for (size_t i = 0; i < sizeof junk; i++) junk[i] = (char)rnd();
    junk[0] = 0x30;
    snprintf(p, sizeof p, "%s/junk.p7m", tmp);
    FILE *f = fopen(p, "wb");
    if (f) { fwrite(junk, 1, sizeof junk, f); fclose(f); }
    a = run(helper, MAILSIG_SMIME, MAILSIG_OPAQUE, "junk.p7m", NULL, NULL, "ca.pem", NULL);
    CHECK(a.status == MAILSIG_ERROR);
    printf("  smime: ok\n");
}

int main(int argc, char **argv) {
    test_lines();
    if (argc > 1) {
        char helper[512];
        if (argv[1][0] == '/') snprintf(helper, sizeof helper, "%s", argv[1]);
        else { char cwd[400]; if (!getcwd(cwd, sizeof cwd)) return 1; snprintf(helper, sizeof helper, "%s/%s", cwd, argv[1]); }
        snprintf(tmp, sizeof tmp, "%s/mailsig-test-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
        if (!mkdtemp(tmp)) { perror("mkdtemp"); return 1; }
        char p[512];
        snprintf(p, sizeof p, "%s/data", tmp);
        FILE *f = fopen(p, "wb");
        if (f) { fputs(DATA, f); fclose(f); }
        snprintf(p, sizeof p, "%s/plain", tmp);
        f = fopen(p, "wb");
        if (f) { fputs("Hola, firmado.\n", f); fclose(f); }
        test_pgp(helper);
        test_smime(helper);
        if (!getenv("MAILSIG_KEEP")) sh("rm -rf -- '%s'", tmp); else printf("  kept %s\n", tmp);
    }
    printf("mailsig-test: %d/%d checks ok\n", checks - fails, checks);
    return fails ? 1 : 0;
}
