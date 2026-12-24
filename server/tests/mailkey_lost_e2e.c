/* mailkey_lost_e2e.c — a Mail key that lost its private part (LordOS 0.8.10-beta to 0.8.10.3-beta wrote the vault without it)
 * and what brings it back: importing the copy the person exported, OpenPGP and S/MIME. The real lord-vault and lord-mailpriv,
 * and lord-server's own code between them (vault/vclient.c, mail/mailkeys.c); keys and messages made with gpg and openssl.
 *
 *   1. both keys are imported from their files; messages encrypted for them open.
 *   2. their private parts are lost. LOST_BY=<a released lord-vault>: that program saves the vault, as it did. Without it, they
 *      are taken out of the file here, which leaves the same.
 *   3. the vault says so in its list, Mail is told "key-lost", exporting and revoking are refused with it.
 *   4. the same files are imported again: one key each, not two; the messages from before open, also after locking.
 * "skipped: needs gpg / openssl" when one is missing. A temporary HOME; nothing of the person's is touched. */
#include "../src/mail/mailkeys.c"
#include "vault/vwire.h"
#include "vault/vfile.h"
#include "vault/vmodel.h"
#include "vault/smem.h"

#include <poll.h>
#include <stdarg.h>
#include <sys/wait.h>

static int fails, total;
#define ok(c, w) do { total++; if (!(c)) { fails++; printf("FAIL: %s\n", w); } } while (0)

/* ---- what mailkeys.c asks of the rest of lord-server ---- */
static void (*crypto)(uint32_t, const char *, size_t, int *, int);
static pthread_mutex_t mu_ = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv_ = PTHREAD_COND_INITIALIZER;
static char got[16384], text[4096];
static int answered;
void mail_set_crypto_hook(void (*fn)(uint32_t id, const char *json, size_t len, int *fds, int nfds)) { crypto = fn; }
int mail_crypto_reply(uint32_t id, const char *json, int fd) {
    (void)id;
    pthread_mutex_lock(&mu_);
    snprintf(got, sizeof got, "%s", json);
    text[0] = 0;
    if (fd >= 0) { ssize_t n = pread(fd, text, sizeof text - 1, 0); text[n > 0 ? n : 0] = 0; }
    answered = 1;
    pthread_cond_signal(&cv_);
    pthread_mutex_unlock(&mu_);
    return 0;
}
int mail_account_info(const char *id, MailAcctInfo *o) { memset(o, 0, sizeof *o); snprintf(o->id, sizeof o->id, "%s", id); snprintf(o->email, sizeof o->email, "ana@example.test"); return 0; }
int mailkeys_take_grant(const char *a, int w) { (void)a; (void)w; return 1; }
int mailkeys_acct_ok(const char *a) { return a && a[0]; }

static int sh(const char *f, ...);

/* ---- the Passwords app's channel ---- */
static int app = -1;
static const char *ask(const char *json, int fd) {
    static char last[1 << 20];
    static uint32_t id;
    last[0] = 0;
    if (vw_send(app, VW_REQ, ++id, json, strlen(json), &fd, fd >= 0)) return last;
    for (struct pollfd p = { app, POLLIN, 0 }; poll(&p, 1, 30000) > 0;) {
        VMsg r;
        if (vw_recv(app, &r, &vw_malloc)) break;
        int mine = r.kind == VW_REP && r.id == id;
        if (mine) snprintf(last, sizeof last, "%s", r.json);
        vw_msg_free(&r, &vw_malloc);
        if (mine) break;
    }
    return last;
}
static int good(const char *r) { return strstr(r, "\"ok\":true") != NULL; }
static int file_fd(const char *name) { int fd = open(name, O_RDONLY | O_CLOEXEC); return fd; }
static int import(const char *kind, const char *file, const char *pass) { char j[200]; snprintf(j, sizeof j, "{\"op\":\"mailkey-import\",\"kind\":\"%s\",\"pass\":\"%s\"}", kind, pass); int fd = file_fd(file); const char *r = ask(j, fd); close(fd); if (!good(r)) printf("  import %s: %s\n", kind, r); return good(r); }

/* a message opened as Mail does it: the job goes through lord-server, the key from the vault to the helper in a pipe */
static const char *decrypt(const char *kind, const char *file) {
    int smime = !strcmp(kind, "smime"), fds[3], n = 0;
    char j[100], buf[65536];
    int in = file_fd(file);
    ssize_t l = read(in, buf, sizeof buf);
    close(in);
    fds[n] = memfd_create("m", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (write(fds[n], buf, (size_t)l) != l) return "";
    fcntl(fds[n], F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE);
    lseek(fds[n++], 0, SEEK_SET);
    if (!smime) { fds[n++] = memfd_text("k", ""); fds[n++] = memfd_text("a", ""); }
    snprintf(j, sizeof j, "{\"job\":\"decrypt-%s\",\"acct\":\"a1\"}", kind);
    pthread_mutex_lock(&mu_);
    answered = 0;
    crypto(1, j, strlen(j), fds, n);
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += 40;
    while (!answered && !pthread_cond_timedwait(&cv_, &mu_, &t)) {}
    pthread_mutex_unlock(&mu_);
    return got;
}
static int opens(const char *kind, const char *file) { decrypt(kind, file); int r = strstr(text, "for ana only") != NULL; if (!r) printf("  %s: %s\n", kind, got); return r; }
/* the public keys Mail is given to choose from and to send to people, asked as lord-maild does */
static const char *maillist(void) {
    const char *j = "{\"job\":\"list\"}";
    pthread_mutex_lock(&mu_);
    answered = 0;
    crypto(2, j, strlen(j), NULL, 0);
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += 20;
    while (!answered && !pthread_cond_timedwait(&cv_, &mu_, &t)) {}
    pthread_mutex_unlock(&mu_);
    return got;
}
/* an exported copy: made first, then written in the file */
static int made(const char *eid, const char *pass) { char j[200]; snprintf(j, sizeof j, "{\"op\":\"mailkey-backup\",\"eid\":\"%s\",\"pass\":\"%s\"}", eid, pass); return good(ask(j, -1)); }
static int kept(const char *eid, int fd) { char j[200]; snprintf(j, sizeof j, "{\"op\":\"mailkey-backup\",\"eid\":\"%s\",\"made\":true}", eid); return good(ask(j, fd)); }
static int says(const char *kind, const char *file, const char *code) { char c[60]; snprintf(c, sizeof c, "\"error\":\"%s\"", code); return strstr(decrypt(kind, file), c) != NULL; }
static int count(const char *s, const char *w) { int n = 0; for (; (s = strstr(s, w)); s++) n++; return n; }

static void start(void) { mailkeys_init(); app = vc_attach_app(NULL); if (app < 0) { printf("lord-vault doesn't start\n"); exit(1); } }
static const char UNLOCK[] = "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"master\"}";

static int part_first(void) {
    start();
    ok(good(ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"master\",\"targetMs\":100}", -1)), "a vault");
    ok(import("pgp", "ana.asc", "pw1") && import("smime", "ana.p12", "pw2"), "both keys imported from their files");
    ok(opens("pgp", "m.pgp") && opens("smime", "m.der"), "messages for them open");
    ok(good(ask("{\"op\":\"lock\"}", -1)), "locked");
    return fails;
}
static int part_after(void) {
    char j[200], eid[2][40] = { "", "" };
    start();
    ok(good(ask(UNLOCK, -1)), "the vault opens");
    const char *l = ask("{\"op\":\"list\"}", -1);
    ok(count(l, "\"keyLost\":true") == 2, "the list says that both lost their private part");
    const char *p = l;
    for (int i = 0; i < 2 && (p = strstr(p, "{\"id\":\"")); i++) { snprintf(eid[i], sizeof eid[i], "%.32s", p + 7); p += 7; }
    snprintf(j, sizeof j, "{\"op\":\"get\",\"id\":\"%s\",\"reveal\":false}", eid[0]);
    ok(strstr(ask(j, -1), "\"k\":\"private_key\",\"t\":\"hidden\",\"has\":false"), "and its page");
    ok(says("pgp", "m.pgp", "key-lost") && says("smime", "m.der", "key-lost"), "Mail is told that the key lost it, not that there is none");
    ok(count(maillist(), "\"lost\":true") == 2, "and its list says it of both, so it offers neither");
    int pgp = 0;
    for (int i = 0; i < 2; i++) {
        snprintf(j, sizeof j, "{\"op\":\"mailkey-backup\",\"eid\":\"%s\",\"pass\":\"12345678\"}", eid[i]);
        ok(strstr(ask(j, -1), "\"key-lost\""), "there is no copy to export, and no file was asked for");
        snprintf(j, sizeof j, "{\"op\":\"get\",\"id\":\"%s\",\"reveal\":false}", eid[i]);
        if (!strstr(ask(j, -1), "\"kind\":\"pgp\"")) continue;
        pgp = 1;
        snprintf(j, sizeof j, "{\"op\":\"mailkey-revoke\",\"eid\":\"%s\"}", eid[i]);
        ok(strstr(ask(j, -1), "\"key-lost\""), "nor can it be revoked");
    }
    ok(pgp, "one of each");
    ok(!import("pgp", "ana.asc", "wrong") && count(ask("{\"op\":\"list\"}", -1), "\"keyLost\":true") == 2, "with a wrong passphrase nothing changes");
    ok(import("pgp", "ana.asc", "pw1") && import("smime", "ana.p12", "pw2"), "the same files, imported again");
    l = ask("{\"op\":\"list\"}", -1);
    ok(!count(l, "keyLost") && count(l, "\"cat\":\"mailkeys\"") == 2, "two keys, whole: each in the place of the one that was lost");
    ok(opens("pgp", "m.pgp") && opens("smime", "m.der"), "the messages from before open again");
    ok(!strstr(maillist(), "lost") && count(got, "\"pub\":\"-----BEGIN") == 2, "Mail's list has them whole");
    /* a copy: nothing is written in the person's file until it is made */
    for (p = l; (p = strstr(p, "{\"id\":\"")); p += 7) {
        char e[40], f2[] = "copy";
        snprintf(e, sizeof e, "%.32s", p + 7);
        snprintf(j, sizeof j, "{\"op\":\"get\",\"id\":\"%s\",\"reveal\":false}", e);
        if (!strstr(ask(j, -1), "\"kind\":\"pgp\"")) continue;
        int f = open(f2, O_RDWR | O_CREAT | O_TRUNC, 0600);
        struct stat st;
        ok(!kept(e, f) && !fstat(f, &st) && !st.st_size, "no copy to keep before it is made");
        ok(made(e, "new pass 1"), "the copy is made without a file");
        ok(!kept(eid[0][0] && strcmp(eid[0], e) ? eid[0] : "x", f), "it is of that key only");
        ok(made(e, "new pass 1") && kept(e, f) && !fstat(f, &st) && st.st_size > 200, "then it is written");
        ok(!kept(e, f), "once");
        close(f);
        ok(made(e, "new pass 1") && good(ask("{\"op\":\"lock\"}", -1)), "made, and Passwords locks while the file is chosen");
        f = open(f2, O_RDWR | O_CREAT | O_TRUNC, 0600);
        ok(kept(e, f) && !fstat(f, &st) && st.st_size > 200, "it is still written: it is the encrypted copy");
        close(f);
        f = open("/dev/full", O_WRONLY);
        ok(good(ask(UNLOCK, -1)) && made(e, "new pass 1") && !kept(e, f), "a disk that is full is said");
        close(f);
        ok(!sh("mkdir -m 700 g2 && GNUPGHOME=\"$PWD/g2\" gpg --batch --pinentry-mode loopback --passphrase 'new pass 1' --import copy && GNUPGHOME=\"$PWD/g2\" gpg --batch --pinentry-mode loopback --passphrase 'new pass 1' -d m.pgp | grep -q 'for ana only'; r=$?; GNUPGHOME=\"$PWD/g2\" gpgconf --kill all; exit $r"), "gpg opens a message with it");
    }
    ok(good(ask("{\"op\":\"lock\"}", -1)) && good(ask(UNLOCK, -1)), "locked and opened");
    ok(opens("pgp", "m.pgp") && opens("smime", "m.der"), "and they still open");
    return fails;
}

/* the same as those versions left: the two values gone from the file */
static int take_out(const char *file) {
    int fd = open(file, O_RDONLY), dir = open(".local/share/lordos/vault", O_RDONLY | O_DIRECTORY);
    static uint8_t b[1 << 20];
    ssize_t n = read(fd, b, sizeof b);
    uint8_t vk[32], *p = NULL;
    size_t pn = 0;
    VHeader h;
    VModel m;
    VFactors f = { .password = "master" };
    if (n <= 0 || vf_parse(b, (size_t)n, &h) != VF_OK || vf_open_slot(&h, VS_PASSWORD, &f, vk, NULL) != VF_OK || vf_read_body(b, (size_t)n, &h, vk, &p, &pn) != VF_OK || vm_load(&m, (const char *)p, pn)) return -1;
    int out = 0;
    for (int i = 0; i < m.n; i++) for (int k = 0; k < m.e[i]->nf; k++) if (m.e[i]->mailkey && !strcmp(m.e[i]->f[k].k, "private_key") && m.e[i]->f[k].v[0]) { m.e[i]->f[k].v[0] = 0; out++; }
    char *s = vm_dump(&m, &pn);
    return out == 2 && vf_save(dir, "contrasenas.lvault", &h, vk, (const uint8_t *)s, pn, NULL, 0) == VF_OK ? 0 : -1;
}

static int sh(const char *f, ...) { char c[4096], g[8300]; va_list a; va_start(a, f); vsnprintf(c, sizeof c, f, a); va_end(a); snprintf(g, sizeof g, "export GNUPGHOME=\"$PWD/g\"; { %s ; } >>log 2>&1", c); return system(g); }
static int run(const char *home, const char *bin, const char *part) {
    pid_t p = fork();
    if (!p) { setenv("HOME", home, 1); setenv("GNUPGHOME", "g", 1); unsetenv("DBUS_SESSION_BUS_ADDRESS"); unsetenv("XDG_RUNTIME_DIR"); execl(bin, bin, part, (char *)NULL); _exit(9); }
    int st = 1;
    waitpid(p, &st, 0);
    return st;
}

int main(int argc, char **argv) {
    if (argc > 1) {
        int r = !strcmp(argv[1], "first") ? part_first() : part_after();
        printf("mailkey-lost-e2e, %s: %d/%d\n", argv[1], total - fails, total);
        fflush(stdout);
        _exit(r ? 1 : 0);
    }
    if (system("command -v gpg >/dev/null 2>&1")) { printf("skipped: needs gpg\n"); return 0; }
    if (system("command -v openssl >/dev/null 2>&1")) { printf("skipped: needs openssl\n"); return 0; }
    char self[PATH_MAX], build[PATH_MAX], d[PATH_MAX], old[PATH_MAX] = "";
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    self[n > 0 ? n : 0] = 0;
    snprintf(build, sizeof build, "%s", self);
    *strrchr(build, '/') = 0;
    const char *by = getenv("LOST_BY");
    if (by && !realpath(by, old)) { printf("LOST_BY: not there\n"); return 1; }
    snprintf(d, sizeof d, "/tmp/mkl-XXXXXX");                  /* short: gpg's socket has a limit */
    if (!mkdtemp(d) || chdir(d)) return 1;
    umask(077);
    /* a folder for each: vclient.c starts the lord-vault that is beside the program */
    if (sh("mkdir -m 700 g now was && cp '%s' now/t && cp '%s' was/t && cp '%s/lord-vault' '%s/lord-mailpriv' now/ && cp '%s/lord-mailpriv' was/ && cp '%s' was/lord-vault && chmod go-w now/* was/*", self, self, build, build, build, old[0] ? old : "now/lord-vault") ||
        sh("printf 'for ana only' > plain.txt") ||
        sh("gpg --batch --pinentry-mode loopback --passphrase pw1 --quick-gen-key 'Ana <ana@example.test>' ed25519 sign 1y") ||
        sh("F=$(gpg --batch --with-colons --list-keys ana@example.test | grep '^fpr' | head -1 | cut -d: -f10); gpg --batch --pinentry-mode loopback --passphrase pw1 --quick-add-key $F cv25519 encr 1y") ||
        sh("gpg --batch --pinentry-mode loopback --passphrase pw1 --armor --export-secret-keys ana@example.test > ana.asc") ||
        sh("gpg --batch --yes --trust-model always --encrypt -r ana@example.test -o m.pgp plain.txt") ||
        sh("openssl req -x509 -newkey rsa:2048 -nodes -keyout k.pem -out c.pem -days 365 -subj '/CN=Ana' -addext 'subjectAltName=email:ana@example.test' -addext 'keyUsage=digitalSignature,keyEncipherment'") ||
        sh("openssl pkcs12 -export -inkey k.pem -in c.pem -passout pass:pw2 -out ana.p12") ||
        sh("openssl cms -encrypt -binary -aes256 -outform DER -in plain.txt -out m.der c.pem")) { printf("the keys couldn't be made: see %s/log\n", d); return 1; }
    printf("lost by: %s\n", old[0] ? old : "this test, as those versions left it");
    int bad = run(d, "was/t", "first");
    if (!bad && !old[0] && take_out(".local/share/lordos/vault/contrasenas.lvault")) { printf("FAIL: taking the keys out\n"); bad = 1; }
    if (!bad) bad = run(d, "now/t", "after");
    sh("gpgconf --kill all");
    if (!bad) { if (chdir("/") || !strncmp(d, "/tmp/mkl-", 9)) { char c[PATH_MAX + 40]; snprintf(c, sizeof c, "find '%s' -delete", d); if (system(c)) { /* */ } } }
    else printf("left to look at: %s\n", d);
    printf("mailkey-lost-e2e: %s\n", bad ? "FAILED" : "ok");
    return bad ? 1 : 0;
}
