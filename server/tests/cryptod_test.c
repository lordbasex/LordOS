/* cryptod_test.c — lord-maild's signing and encrypting (mail/cryptod.c) end to end with the real lord-mailpriv: a key is
 * made by the helper, a message is composed (compose.c), signed and/or encrypted by crypto_transform — its jobs answered
 * here as lord-server would, running lord-mailpriv (mailprivc.c) — and the result is checked with GnuPG: the PGP/MIME
 * structure (RFC 3156), the signature over the first part, the legend in the preamble, RFC 9788 header protection (the
 * outer Subject "[...]", the real one inside), Bcc recipients as hidden recipients, S/MIME refused with Bcc, and which public
 * key Autocrypt carries.
 *
 *   build/cryptod-test build/lord-mailpriv        ("skipped: needs gpg" when gpg is missing) */
#include "../src/mail/maild.h"
#include "../src/mail/compose.h"
#include "../src/mail/mailprivc.h"
#include "../src/mail/proto.h"
#include "../src/doc/wire.h"

#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

pthread_mutex_t G = PTHREAD_MUTEX_INITIALIZER;
static int pass, failed;
#define CHECK(c, ...) do { if (c) pass++; else { failed++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

static const char *helper;
static char *keybuf;            /* the sender's bare key (what lord-vault would hand over) */
static size_t keylen;
static char *keyring;           /* the recipients' public keys (lord-maild's keys/) */
static size_t keyringlen;
static char last_args[4096];
static const char *vault_list = "{\"keys\":[]}";

static Account the_acct;
Account *acct_get(const char *id) { return id && !strcmp(id, the_acct.id) ? &the_acct : NULL; }
void reply_done(uint32_t id, JBuf *b) { (void)id; jb_free(b); }
void reply_err(uint32_t id, const char *code, const char *detail) { (void)id; (void)code; (void)detail; }

static int memfd_of(const void *p, size_t n) {
    int fd = memfd_create("t", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd >= 0 && n && write(fd, p, n) != (ssize_t)n) { close(fd); return -1; }
    if (fd >= 0) { lseek(fd, 0, SEEK_SET); fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE); }
    return fd;
}
int mail_pubkeys_fd(int smime) { (void)smime; return memfd_of(keyring, keyringlen); }

/* lord-server's part, as mailkeys.c does it (without the vault or the grants: those have their own tests) */
void channel_send_fds(uint32_t op, uint32_t id, const char *json, size_t len, const int *fds, int nfds) {
    (void)len;
    if (op != MR_CRYPTO) return;
    char job[40] = "";
    const char *j = strstr(json, "\"job\":\"");
    if (j) sscanf(j + 7, "%39[^\"]", job);
    if (!strcmp(job, "list")) { crypto_on_result(id, vault_list, strlen(vault_list), NULL, 0); return; }       /* lord-vault's mailkey-list */
    int jb = mailpriv_job_of(job);
    MailPrivFds f = { -1, -1, -1, -1, -1 };
    int k = 0;
    if (jb == MP_SIGN_PGP || jb == MP_SIGN_SMIME) f.in = fds[k++];
    else if (jb == MP_ENCRYPT_PGP || jb == MP_ENCRYPT_SMIME) { f.in = fds[k++]; f.keys = fds[k++]; f.args = fds[k++]; }
    if (f.args >= 0) { ssize_t r = pread(f.args, last_args, sizeof last_args - 1, 0); last_args[r > 0 ? r : 0] = 0; }
    (void)nfds;
    int kf = memfd_of(keybuf, keylen);
    f.key = kf;
    MailPrivAnswer a;
    int o1 = -1;
    mailpriv_run(helper, jb, (int64_t)time(NULL), &f, &a, &o1, NULL);
    close(kf);
    char aj[600], rj[700];
    mailpriv_answer_json(&a, aj, sizeof aj);
    snprintf(rj, sizeof rj, "{\"ans\":%s}", aj);
    int out[1] = { o1 };
    crypto_on_result(id, rj, strlen(rj), out, o1 >= 0 && a.type != MPA_ERROR ? 1 : 0);
    if (out[0] >= 0) close(out[0]);
}

static char dir[64];
static int sh(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static int sh(const char *fmt, ...) {
    char cmd[2048], full[2600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cmd, sizeof cmd, fmt, ap);
    va_end(ap);
    snprintf(full, sizeof full, "cd '%s' && export GNUPGHOME='%s/g' && { %s ; } >/dev/null 2>&1", dir, dir, cmd);
    return system(full);
}
static char *slurp(const char *name, size_t *n) {
    char p[200];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    int fd = open(p, O_RDONLY);
    struct stat st;
    if (fd < 0 || fstat(fd, &st)) { if (fd >= 0) close(fd); *n = 0; return NULL; }
    char *b = malloc((size_t)st.st_size + 1);
    ssize_t r = read(fd, b, (size_t)st.st_size);
    close(fd);
    b[r > 0 ? r : 0] = 0;
    *n = r > 0 ? (size_t)r : 0;
    return b;
}
static void put(const char *name, const char *d, size_t n) {
    char p[200];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd >= 0) { if (write(fd, d, n) < 0) { } close(fd); }
}

/* a composed message, then crypto_transform with the given "crypto" object */
static char *make(const char *crypto, const char *bcc, size_t *ol, char *err) {
    char req[1600];
    snprintf(req, sizeof req, "{\"to\":[{\"name\":\"Bob\",\"email\":\"bob@example.test\"}],%s\"subject\":\"Secreto de prueba\","
             "\"text\":\"Hola Bob, esto es secreto.\",\"html\":\"<p>Hola Bob, <b>esto</b> es secreto.</p>\",\"crypto\":%s}", bcc ? bcc : "", crypto);
    JDoc d;
    if (json_parse(req, strlen(req), &d, NULL, 0)) return NULL;
    char msgid[300], e[200];
    size_t rl;
    char *raw = compose_build("Ana", "ana@example.test", d.root, NULL, 0, NULL, NULL, time(NULL), &rl, msgid, sizeof msgid, NULL, e, sizeof e);
    err[0] = 0;
    if (raw && crypto_transform(&the_acct, d.root, &raw, &rl, err, 64)) { free(raw); raw = NULL; }
    json_free(&d);
    *ol = rl;
    return raw;
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    helper = argv[1];
    if (system("command -v gpg >/dev/null 2>&1")) { printf("cryptod-test: skipped: needs gpg\n"); return 0; }
    snprintf(dir, sizeof dir, "/tmp/cryptod-test-XXXXXX");
    if (!mkdtemp(dir)) return 1;
    sh("mkdir -p g && chmod 700 g");
    snprintf(the_acct.id, sizeof the_acct.id, "a1");
    snprintf(the_acct.email, sizeof the_acct.email, "ana@example.test");
    /* Ana's key, made by the helper; Bob's and Carl's by gpg */
    MailPrivAnswer a;
    int o1 = -1, o2 = -1, args = memfd_of("Ana\nana@example.test\n30\n", strlen("Ana\nana@example.test\n30\n"));
    MailPrivFds f = { -1, -1, -1, -1, args };
    CHECK(!mailpriv_run(helper, MP_GEN_PGP, (int64_t)time(NULL), &f, &a, &o1, &o2) && a.type == MPA_KEY, "Ana's key");
    struct stat st;
    fstat(o1, &st); keybuf = malloc((size_t)st.st_size); keylen = (size_t)pread(o1, keybuf, (size_t)st.st_size, 0);
    fstat(o2, &st); char *anapub = malloc((size_t)st.st_size); size_t anapl = (size_t)pread(o2, anapub, (size_t)st.st_size, 0);
    put("ana.pub", anapub, anapl); put("ana.sec", keybuf, keylen);
    sh("gpg --batch --import ana.pub ana.sec");
    sh("gpg --batch --pinentry-mode loopback --passphrase '' --quick-gen-key 'Bob <bob@example.test>' default default 1y");
    sh("gpg --batch --pinentry-mode loopback --passphrase '' --quick-gen-key 'Carl <carl@example.test>' default default 1y");
    sh("gpg --batch --armor --export bob@example.test carl@example.test > rcpt.pub");
    keyring = slurp("rcpt.pub", &keyringlen);
    CHECK(keyring && keyringlen > 100, "recipients' public keys");

    size_t n;
    char err[64];
    /* 1. signed only */
    char *m = make("{\"sign\":\"pgp\"}", NULL, &n, err);
    CHECK(m && strstr(m, "Content-Type: multipart/signed; micalg=pgp-sha256; protocol=\"application/pgp-signature\"") &&
          strstr(m, "application/pgp-signature") && strstr(m, "Subject: Secreto de prueba"), "signed: multipart/signed (%s)", err);
    if (m) put("signed.eml", m, n);
    /* gpg checks the first part exactly as sent: extract it with the boundary */
    if (m) {
        const char *b = strstr(m, "boundary=\""), *be = b ? strchr(b + 10, '"') : NULL;
        char bd[100] = "";
        if (b && be && be - b - 10 < 99) { memcpy(bd, b + 10, (size_t)(be - b - 10)); bd[be - b - 10] = 0; }
        char d1[140], d2[140];
        snprintf(d1, sizeof d1, "--%s\r\n", bd);
        snprintf(d2, sizeof d2, "\r\n--%s\r\n", bd);
        const char *s1 = strstr(m, d1), *s2 = s1 ? strstr(s1 + strlen(d1), d2) : NULL;
        const char *sg = s2 ? strstr(s2, "-----BEGIN PGP SIGNATURE-----") : NULL, *se = sg ? strstr(sg, "-----END PGP SIGNATURE-----") : NULL;
        if (s1 && s2 && sg && se) {
            put("part1", s1 + strlen(d1), (size_t)(s2 - s1 - strlen(d1)));
            put("part1.sig", sg, (size_t)(se - sg) + 27);
            CHECK(!sh("gpg --batch --verify part1.sig part1"), "gpg verifies the signed part");
        } else CHECK(0, "signed parts found");
    }
    free(m);
    /* 2. signed and encrypted, with the legend; Carl in Bcc */
    m = make("{\"sign\":\"pgp\",\"encrypt\":true,\"legend\":\"Este mensaje está cifrado.\\n\\nThis message is encrypted.\"}",
             "\"bcc\":[{\"email\":\"carl@example.test\"}],", &n, err);
    CHECK(m && strstr(m, "Subject: [...]") && !strstr(m, "Secreto de prueba") && strstr(m, "multipart/encrypted") &&
          strstr(m, "Este mensaje está cifrado.\r\n\r\nThis message is encrypted.\r\n"), "encrypted: outer Subject hidden, legend in the preamble (%s)", err);
    CHECK(strstr(last_args, "bob@example.test\n") && strstr(last_args, "bcc:carl@example.test\n"), "Bcc goes to the helper as a hidden recipient");
    if (m) {
        const char *a1 = strstr(m, "-----BEGIN PGP MESSAGE-----"), *a2 = a1 ? strstr(a1, "-----END PGP MESSAGE-----") : NULL;
        if (a1 && a2) {
            put("enc.asc", a1, (size_t)(a2 - a1) + 25);
            char *pk = NULL;
            sh("gpg --batch --list-packets enc.asc > pk.txt 2>&1");
            size_t pl;
            pk = slurp("pk.txt", &pl);
            CHECK(pk && strstr(pk, "keyid 0000000000000000"), "a hidden recipient's PKESK in the message");
            free(pk);
            sh("gpg --batch --try-all-secrets --decrypt enc.asc > dec.txt");
            size_t dl;
            char *dec = slurp("dec.txt", &dl);
            CHECK(dec && strstr(dec, "hp=\"cipher\"") && strstr(dec, "Subject: Secreto de prueba") && strstr(dec, "multipart/signed"),
                  "inside: the real Subject, header protection, the signed message");
            free(dec);
        } else CHECK(0, "armored message");
    }
    free(m);
    /* 3. S/MIME with Bcc: refused */
    m = make("{\"sign\":\"smime\",\"encrypt\":true}", "\"bcc\":[{\"email\":\"carl@example.test\"}],", &n, err);
    CHECK(!m, "S/MIME with Bcc refused (%s)", err);
    free(m);
    /* 4. a recipient without a key: refused, never sent in clear */
    m = make("{\"encrypt\":true,\"kind\":\"pgp\"}", "\"cc\":[{\"email\":\"nokey@example.test\"}],", &n, err);
    CHECK(!m && !strcmp(err, "recipient-key"), "a recipient without a key refuses the send (%s)", err);
    free(m);
    /* 5. the public key in the message (Autocrypt): the newest that can still be used, never one that lost its private part */
#define PUB(x) "\"kind\":\"pgp\",\"email\":\"ana@example.test\",\"revoked\":false,\"trash\":false,\"pub\":\"-----BEGIN PGP PUBLIC KEY BLOCK-----\\n\\n" x "\\n=AAAA\\n-----END PGP PUBLIC KEY BLOCK-----\\n\""
    vault_list = "{\"keys\":[{\"created\":10," PUB("V0hPTEU") "},{\"created\":20,\"lost\":true," PUB("TE9TVA") "}]}";
    m = make("{\"kind\":\"pgp\",\"attachKey\":true}", NULL, &n, err);
    CHECK(m && strstr(m, "Autocrypt: addr=ana@example.test") && strstr(m, "V0hPTEU") && !strstr(m, "TE9TVA"), "the whole key goes, not the newer lost one (%s)", err);
    free(m);
    vault_list = "{\"keys\":[{\"created\":20,\"lost\":true," PUB("TE9TVA") "}]}";
    m = make("{\"kind\":\"pgp\",\"attachKey\":true}", NULL, &n, err);
    CHECK(m && !strstr(m, "Autocrypt") && !strstr(m, "TE9TVA"), "with only a lost key the message carries none (%s)", err);
    free(m);
    char rm[300];
    snprintf(rm, sizeof rm, "gpgconf --homedir '%s/g' --kill all >/dev/null 2>&1; rm -rf '%s'", dir, dir);
    if (system(rm)) { }
    printf("cryptod-test: %d passed, %d failed\n", pass, failed);
    return failed ? 1 : 0;
}
