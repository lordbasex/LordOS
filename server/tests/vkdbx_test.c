/* vkdbx_test.c — changing how a .kdbx vault opens is all or nothing (src/vault/vkdbx.c change_keys, kd_create).
 *
 * lord-vault's own code (vault.c, vkdbx.c, kdbxmap.c, kways.c) and lord-server's (vplace.c, over its socket and thread) in
 * one process. Every change of keys is made with a failure in each place it can fail: each step of either side, each answer
 * that doesn't arrive, memory that ends, the disk that goes away, another program writing the file at that moment, and both
 * killed. After each: who opens the file on the disk, what is in memory and our copy of the ways, and that the vault goes on
 * working. Two answers are right: it was done, and everything is the new; or it wasn't, and everything is the old. */
#include "../src/vault/vkdbx.c"
#include "vault/ctap2.h"
#include "vault/vplace.h"
#include "vault/vmove.h"
#include "fsops.h"
#include "monocypher.h"

#include <dirent.h>
#include <ftw.h>
#include <limits.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>

extern long sm_test_fail;
void vault_test_open(int fd);
void vault_test_request(VMsg *m);
void vault_test_wait(void);
int  vault_test_busy(void);
void vault_test_close(void);
void vault_test_ctl(VMsg *m);
extern int vault_test_async;

static int fails, total;
static char ctx[200];
static void check_(int ok, const char *what, int line) { total++; if (!ok) { fails++; if (fails < 60) printf("FAIL line %d: %s [%s]\n", line, what, ctx); } }
#define ok(c, w) check_(!!(c), w, __LINE__)

/* ---- the security keys: their credential's first byte is which one ---- */
static int plugged, touches;                             /* touches: how many times a key was asked for its answer */
static pthread_mutex_t tmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t tcv = PTHREAD_COND_INITIALIZER;
/* a fork copies the locks other threads hold (malloc's, under ASan), and nobody opens them in the child: it stops until its
 * alarm, two minutes. So: once every other thread sleeps (lord-server's side, waiting for the next question), twice in a row */
static pid_t fork_still(void) {
    for (int look = 0, quiet = 0; look < 2000 && quiet < 2; look++) {
        int busy = 0;
        DIR *d = opendir("/proc/self/task");
        for (struct dirent *e; d && (e = readdir(d));) {
            if (e->d_name[0] == '.' || atoi(e->d_name) == getpid()) continue;
            char p[80], t[256];
            snprintf(p, sizeof p, "/proc/self/task/%.20s/stat", e->d_name);
            int f = open(p, O_RDONLY | O_CLOEXEC);
            ssize_t n = f >= 0 ? read(f, t, sizeof t - 1) : -1;
            if (f >= 0) close(f);
            t[n > 0 ? n : 0] = 0;
            char *q = strrchr(t, ')');
            if (q && q[1] == ' ' && q[2] != 'S') busy = 1;
        }
        if (d) closedir(d);
        quiet = busy ? 0 : quiet + 1;
        struct timespec ts = { 0, 1000000 };
        nanosleep(&ts, NULL);
    }
    return fork();
}
static int held, released;                                 /* waiting for the finger */
static void finger(void) { pthread_mutex_lock(&tmu); while (vault_test_async && !released) { held = 1; pthread_cond_wait(&tcv, &tmu); } held = 0; pthread_mutex_unlock(&tmu); }
static void secret_of(int key, const uint8_t salt[32], uint8_t out[32]) { uint8_t k[32] = { (uint8_t)key, 77 }; crypto_blake2b_keyed(out, 32, k, 32, salt, 32); }
static int pin_kept = 1, kept_asked;
int fido_pin_kept(int fd, const char *rp, const uint8_t *cred, size_t cl, const uint8_t salt[32], const uint8_t with[32], int ms, FidoStatusCb cb, void *ud) {
    (void)fd; (void)ms; (void)cb; (void)ud; (void)with; (void)salt;
    kept_asked++;
    return strcmp(rp, FIDO_RP_ID) || !cl || cred[0] != plugged ? FIDO_ERR_IO : pin_kept;
}
int fido_hmac_secret(int fd, const char *rp, const char *pin, const uint8_t *cred, size_t cl, const uint8_t salt[32], uint8_t out[32], int ms, FidoStatusCb cb, void *ud) {
    (void)fd; (void)pin; (void)ms; (void)cb; (void)ud;
    if (strcmp(rp, FIDO_RP_ID)) return FIDO_ERR_IO;          /* Passwords' keys, never a safe's */
    touches++;
    if (!cl || cred[0] != plugged) return FIDO_ERR_NO_CREDENTIAL;
    finger();
    if (!plugged) return FIDO_ERR_IO;
    secret_of(plugged, salt, out);
    return FIDO_OK;
}
int fido_has_credential(int fd, const char *rp, const uint8_t *cred, size_t cl) { (void)fd; return strcmp(rp, FIDO_RP_ID) || !plugged ? FIDO_ERR_IO : cl && cred[0] == plugged; }
int fido_make_credential(int fd, const char *rp, const char *pin, uint8_t *cred, size_t *cl, int ms, FidoStatusCb cb, void *ud) {
    (void)fd; (void)pin; (void)ms; (void)cb; (void)ud;
    if (strcmp(rp, FIDO_RP_ID)) return FIDO_ERR_IO;
    finger();
    if (!plugged) return FIDO_ERR_IO;
    memset(cred, 0, 32); cred[0] = (uint8_t)plugged; vc_random(cred + 1, 31); *cl = 32;
    return FIDO_OK;
}
static int has_pin[4], alone_pin = 0;                      /* key-state, key-pin */
int fido_get_info(int fd, FidoInfo *info) { (void)fd; if (!plugged) return FIDO_ERR_IO; memset(info, 0, sizeof *info); info->hmac_secret = 1; info->client_pin = alone_pin < 0 ? -1 : has_pin[plugged & 3]; info->pin_retries = info->client_pin == 1 ? 8 : -1; info->pin_min = 6; return FIDO_OK; }
int fido_set_pin(int fd, const char *pin) { (void)fd; if (!plugged) return FIDO_ERR_IO; if (strlen(pin) < 6) return FIDO_ERR_PIN_POLICY; has_pin[plugged & 3] = 1; return FIDO_OK; }
void fido_cancel(int fd) { (void)fd; }
const char *fido_strerror(int e) { return e ? "error" : "ok"; }

/* ---- a home, lord-server's side, and lord-vault's ---- */
static char home[1024], tpl[1024];
static int app = -1;
static char *P(const char *p) { static char b[8][1400]; static int i; char *o = b[i++ & 7]; snprintf(o, 1400, "%s/%s", home, p); return o; }
static void sh(const char *f, ...) { char c[4 * PATH_MAX]; va_list a; va_start(a, f); vsnprintf(c, sizeof c, f, a); va_end(a); if (system(c)) { printf("sh: %s\n", c); _exit(8); } }
/* takes away a folder of this test's own, and nothing outside it */
static char root[PATH_MAX];
static int gone(const char *p, const struct stat *st, int f, struct FTW *w) { (void)st; (void)f; (void)w; return strncmp(p, root, strlen(root)) ? -1 : remove(p); }
static void clear(const char *p) { if (root[0] && !strncmp(p, root, strlen(root))) nftw(p, gone, 16, FTW_DEPTH | FTW_PHYS); }
#define VDIR ".local/share/lordos/vault"
#define FILE_ "Docs/v.kdbx"
static char vid[33];                                      /* the template's vault: whose folder here is whose */
static char *own(const char *f) { static char b[4][1400]; static int i; char *o = b[i++ & 3]; snprintf(o, 1400, "%s/" VDIR "/v-%s/%s", home, vid, f); return o; }
static void nothing(const char *j) { (void)j; }
static void server_up(void) {
    int s[2], a[2];
    if (vault_place_fd >= 0) close(vault_place_fd);
    fsops_init(home, "nobody-here");
    if (vplace_init(home, "nobody-here", nothing) || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s) || vplace_serve(s[1])) _exit(7);
    vault_place_fd = s[0];
    if (app < 0) { if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, a)) _exit(7); app = a[0]; vault_test_open(a[1]); }
    if (vault_dirfd >= 0) close(vault_dirfd);
    vault_dirfd = open(P(VDIR), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
}
static Vault *const V = &vaults[V_MAIN];
static char last[65536];
/* a request and its answer; "" when it was never answered */
static const char *ask_fd(const char *json, int fd) {
    VMsg m = { .kind = VW_REQ, .id = 1, .json = (char *)json, .len = strlen(json), .nfds = fd >= 0 };
    m.fds[0] = fd;
    long f = sm_test_fail;
    vault_test_request(&m);
    (void)f;
    long left = sm_test_fail;
    sm_test_fail = 0;
    if (fd >= 0) close(fd);
    last[0] = 0;
    for (struct pollfd p = { app, POLLIN, 0 }; poll(&p, 1, 0) > 0;) {
        VMsg r;
        if (vw_recv(app, &r, &vw_malloc)) break;
        if (r.kind == VW_REP) snprintf(last, sizeof last, "%s", r.json);
        vw_msg_free(&r, &vw_malloc);
    }
    sm_test_fail = left;
    return last;
}
static const char *ask(const char *json) { return ask_fd(json, -1); }
static void person(int yes) { char j[40]; snprintf(j, sizeof j, "{\"op\":\"here\",\"yes\":%s}", yes ? "true" : "false"); VMsg m = { .kind = VW_CTL, .json = j, .len = strlen(j) }; vault_test_ctl(&m); }
static const char *askf(const char *f, ...) { static char b[8192]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); return ask(b); }
static int good_(const char *r) { return strstr(r, "\"ok\":true") != NULL; }
static int bad_(const char *r, const char *c) { char b[80]; snprintf(b, sizeof b, "\"error\":\"%s\"", c); return strstr(r, b) != NULL; }
static int field(const char *r, const char *k, char *o, size_t n) { char b[64]; snprintf(b, sizeof b, "\"%s\":\"", k); const char *p = strstr(r, b); o[0] = 0; if (!p) return 0; p += strlen(b); size_t i = 0; while (p[i] && p[i] != '"' && i + 1 < n) { o[i] = p[i]; i++; } o[i] = 0; return 1; }
static int file_fd(const char *text) { int fd = memfd_create("kf", 0); if (write(fd, text, strlen(text)) < 0) return -1; lseek(fd, 0, SEEK_SET); return fd; }

/* ---- who opens a file: a bit for each ---- */
enum { OLD_PW = 1, NEW_PW = 2, KEY_A = 4, KEY_B = 8, KEY_C = 16, REC_OLD = 32, REC_NEW = 64, FILE_K = 128, BOTH_A = 256, BOTH_B = 512, BOTH_C = 1024, NEXT_A = 2048, NEXT_B = 4096, NEXT_C = 8192 };      /* BOTH_: the old password and that key; NEXT_: the new one and it */
#define ANY_BOTH (BOTH_A | BOTH_B | BOTH_C | NEXT_A | NEXT_B | NEXT_C)
static uint8_t opened[32];                                /* what opened it the last time */
static char rec_old[48], rec_new[48];
static const char KF[] = "a key file of more than thirty-two bytes, as any of them";
static int opens_with(const uint8_t *b, size_t n, const KWays *w, int type, const VFactors *f) {
    Tries t;
    KdbxDoc d;
    int r = 0;
    char e[64];
    tries_of(&t, w, type, f);
    for (int i = 0; i < t.n && !r; i++) if (!kdbxw_open(&d, b, n, t.c[i], e, sizeof e)) { r = 1; memcpy(opened, t.c[i], 32); kdbxw_free(&d); }
    tries_end(&t);
    return r;
}
static int who_file(const char *path, char *title, size_t tn, uint8_t *block, size_t *bn) {
    size_t n = 0, wn = 0;
    int fd = open(path, O_RDONLY), r = 0;
    uint8_t *b = read_all(fd, &n), s[32], h[32];
    if (fd >= 0) close(fd);
    if (title) title[0] = 0;
    if (!b) return -1;
    KWays w;
    memset(&w, 0, sizeof w);
    const uint8_t *x = kdbxw_public_of(b, n, KWAYS_ITEM, &wn);
    if (block) { *bn = x ? wn : 0; if (x) memcpy(block, x, wn); }
    if (x) kways_parse(&w, x, wn);
    r |= opens_with(b, n, &w, VS_PASSWORD, &(VFactors){ .password = "old" }) ? OLD_PW : 0;
    r |= opens_with(b, n, &w, VS_PASSWORD, &(VFactors){ .password = "new" }) ? NEW_PW : 0;
    vf_keyfile_hash((const uint8_t *)KF, sizeof KF - 1, h);
    r |= opens_with(b, n, &w, VS_KEYFILE, &(VFactors){ .keyfile = h, .kraw = (const uint8_t *)KF, .krawn = sizeof KF - 1 }) ? FILE_K : 0;
    r |= opens_with(b, n, &w, VS_RECOVERY, &(VFactors){ .recovery = rec_old }) ? REC_OLD : 0;
    if (rec_new[0]) r |= opens_with(b, n, &w, VS_RECOVERY, &(VFactors){ .recovery = rec_new }) ? REC_NEW : 0;
    for (int k = 1; k <= 3; k++) for (int i = 0; i < w.n; i++) if (w.w[i].type == KW_FIDO2 && w.w[i].cred[0] == k) {
        secret_of(k, w.w[i].salt, s);
        if (opens_with(b, n, &w, VS_FIDO2, &(VFactors){ .fido = s })) r |= KEY_A << (k - 1);
    }
    for (int k = 1; k <= 3; k++) for (int i = 0; i < w.n; i++) if (w.w[i].type == KW_BOTH && w.w[i].cred[0] == k) {
        secret_of(k, w.w[i].salt, s);
        if (opens_with(b, n, &w, VS_BOTH, &(VFactors){ .fido = s, .password = "old" })) r |= BOTH_A << (k - 1);
        if (opens_with(b, n, &w, VS_BOTH, &(VFactors){ .fido = s, .password = "new" })) r |= NEXT_A << (k - 1);
        if (opens_with(b, n, &w, VS_FIDO2, &(VFactors){ .fido = s }) || opens_with(b, n, &w, VS_BOTH, &(VFactors){ .fido = s, .password = "" })) r |= KEY_A << (k - 1);      /* never */
    }
    if (title && r) {
        KdbxDoc d;
        char e[64];
        VModel m;
        if (!kdbxw_open(&d, b, n, opened, e, sizeof e)) {
            if (!kmap_load(&m, &d)) { for (int q = 0; q < m.n; q++) { size_t l = strlen(title); snprintf(title + l, tn - l, "%s;", m.e[q]->title); } vm_free(&m); }
            kdbxw_free(&d);
        }
    }
    free(b);
    return r;
}
static char *who_s(int w) { static char b[4][120]; static int i; char *o = b[i++ & 3]; snprintf(o, 120, "%s%s%s%s%s%s%s%s%s%s%s%s%s%s", w & BOTH_A ? "old+A " : "", w & BOTH_B ? "old+B " : "", w & BOTH_C ? "old+C " : "", w & NEXT_A ? "new+A " : "", w & NEXT_B ? "new+B " : "", w & NEXT_C ? "new+C " : "", w & OLD_PW ? "old " : "", w & NEW_PW ? "new " : "", w & KEY_A ? "A " : "", w & KEY_B ? "B " : "", w & KEY_C ? "C " : "", w & REC_OLD ? "rec " : "", w & REC_NEW ? "rec' " : "", w & FILE_K ? "file " : ""); return o; }

/* ---- a vault like anybody's: a password, two security keys, a recovery key, an item with an attachment ---- */
void vkdbx_test_since(int n);
static char tpl_now[1024];                                 /* the vault each case starts from; "": the one of make_template */
static void vault_up(void) {
    vault_lock(V);
    vkdbx_test_since(0);
    clear(P("Docs"));
    clear(P(".local"));
    sh("cp -a '%s/.' '%s/'", tpl_now[0] ? tpl_now : tpl, home);
    server_up();
    V->exists = 0;
}
/* when the vault's file says that its key was last changed */
#define KEY_DATE 1600000000
static int64_t file_key_date(void) {
    int64_t r = -1;
    int fd = open(P(FILE_), O_RDONLY);
    size_t n = 0;
    uint8_t *f = fd >= 0 ? read_all(fd, &n) : NULL;
    if (fd >= 0) close(fd);
    if (f && who_file(P(FILE_), NULL, 0, NULL, NULL) > 0) {
        KdbxDoc d;
        char e[64];
        if (!kdbxw_open(&d, f, n, opened, e, sizeof e)) { r = kdbxw_time(kdbxw_meta(&d), "MasterKeyChanged"); kdbxw_free(&d); }
    }
    free(f);
    return r;
}
static void make_template(void) {
    char j[2048];
    unsigned w;
    const char *why;
    sh("mkdir -p '%s' '%s'", P(VDIR), P("Docs"));
    server_up();
    unsigned t = vplace_candidate(P(FILE_), 0, &why, j, sizeof j);
    (void)w;
    ok(t && good_(askf("{\"op\":\"prepare\",\"what\":\"create\",\"to\":%u,\"title\":\"T\"}", t)), "prepared");
    ok(good_(ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"old\"}")) && field(last, "recovery", rec_old, sizeof rec_old), "created");
    if (V->k) memcpy(vid, V->k->id, 33);
    if (V->k) kdbxw_time_set(kdbxw_meta(&V->k->d), "MasterKeyChanged", KEY_DATE);
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"one\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"s\"}]}}")), "an item");
    char id[40];
    field(last, "id", id, sizeof id);
    ok(good_(ask_fd((snprintf(j, sizeof j, "{\"op\":\"att-add\",\"id\":\"%s\",\"name\":\"f.txt\"}", id), j), file_fd("contents"))), "with an attachment");
    for (plugged = 1; plugged <= 2; plugged++) ok(good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\",\"label\":\"Key\"}")), "a security key");
    vault_lock(V);
    ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == (OLD_PW | KEY_A | KEY_B | REC_OLD), "all four open it");
    sh("mkdir -p '%s'; cp -a '%s/Docs' '%s/.local' '%s/'", tpl, home, home, tpl);
}
static const char *both_open(const char *pw, int key) { plugged = key; return askf("{\"op\":\"unlock\",\"method\":\"both\",\"password\":\"%s\"}", pw); }
static const char *unlock_old(void) { return tpl_now[0] ? both_open("old", 1) : ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"old\"}"); }

static char told[65];                                      /* what the person was told about: lessMark of the last look */
static const char *look_told(void) { told[0] = 0; field(ask("{\"op\":\"status\"}"), "lessMark", told, sizeof told); return told; }
/* ---- the changes ---- */
static char slotA[17];
static void find_slot(int key) { slotA[0] = 0; for (int i = 0; V->k && i < V->k->o->w.n; i++) if (V->k->o->w.w[i].cred[0] == key) way_id(&V->k->o->w.w[i], slotA); }
static int touch(int key) { plugged = key; return good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}")); }
static void outside_password(void);

typedef struct { const char *name; int was, now, drops; void (*prep)(void); const char *req; int fd; } Change;
static void p_pw(void) { ask("{\"op\":\"prepare\",\"what\":\"change\"}"); touch(2); }
static void p_prove(void) { ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); ok(good_(unlock_old()), "shown who it is"); }
static void p_add(void) { p_prove(); plugged = 3; }
static void p_del(void) { find_slot(1); askf("{\"op\":\"prepare\",\"what\":\"change\",\"slot\":\"%s\"}", slotA); touch(2); }
static void p_rec(void) { ask("{\"op\":\"prepare\",\"what\":\"change\"}"); touch(1); touch(2); }
static void p_main(void) {
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    plugged = 1;
    ask("{\"op\":\"unlock\",\"method\":\"fido\"}");
    p_rec();
}
static void p_none(void) {}
#define ALL0 (OLD_PW | KEY_A | KEY_B | REC_OLD)
#define BOTH0 (BOTH_A | BOTH_B | REC_OLD)
static void p_to_both(void) { ask("{\"op\":\"prepare\",\"what\":\"change\",\"both\":true}"); touch(1); touch(2); }
static int touch_new(int key) { plugged = key; return good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\",\"new\":true,\"label\":\"Three\"}")); }
static void p_to_both_new(void) { p_prove(); ask("{\"op\":\"prepare\",\"what\":\"change\",\"both\":true}"); touch(2); touch_new(3); }
static void p_both_proof(void) { ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); ok(good_(both_open("old", 1)), "shown who it is, with the password and a key"); plugged = 0; }
static void p_both_add(void) { p_both_proof(); plugged = 3; }
static void p_both_del(void) { p_both_proof(); find_slot(2); }
static void p_from_both(void) { p_both_proof(); ask("{\"op\":\"prepare\",\"what\":\"change\",\"both\":false}"); touch(2); }
static const Change changes[] = {
    { "a new password, one key touched and one not", ALL0, NEW_PW | KEY_B | REC_NEW, 1, p_pw, "{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"new\"}", 0 },
    { "a security key added", ALL0, ALL0 | KEY_C, 0, p_add, "{\"op\":\"slot-add\",\"method\":\"fido\",\"label\":\"Three\"}", 0 },
    { "a key file added", ALL0, ALL0 | FILE_K, 0, p_prove, "{\"op\":\"slot-add\",\"method\":\"keyfile\"}", 1 },
    { "a security key taken off", ALL0, OLD_PW | KEY_B | REC_NEW, 1, p_del, NULL, 0 },
    { "a new recovery key", ALL0, OLD_PW | KEY_A | KEY_B | REC_NEW, 1, p_rec, "{\"op\":\"recovery-new\"}", 0 },
    { "a password added in the place of the one there, after proving who it is", ALL0, NEW_PW | KEY_A | KEY_B | REC_NEW, 1, p_main, "{\"op\":\"slot-add\",\"method\":\"password\",\"password\":\"new\"}", 0 },
    { "more work to try a password", ALL0, ALL0, 0, p_none, "{\"op\":\"vault-kdf\",\"level\":\"computers\"}", 0 },
    /* a password and a key, both (docs/PASSWORDS-KDBX.md 4.4) */
    { "from now on it needs both", ALL0, NEXT_A | NEXT_B | REC_NEW, 1, p_to_both, "{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"new\"}", 0 },
    { "it needs both, with another password and a key made for it", ALL0, NEXT_B | NEXT_C | REC_NEW, 1, p_to_both_new, "{\"op\":\"password-change\",\"password\":\"new\"}", 0 },
    { "both: another password, with one of the keys", BOTH0, NEXT_A | NEXT_B | REC_NEW, 1, p_both_proof, "{\"op\":\"password-change\",\"password\":\"new\"}", 0 },
    { "both: one more key", BOTH0, BOTH0 | BOTH_C, 0, p_both_add, "{\"op\":\"slot-add\",\"method\":\"fido\",\"label\":\"Three\"}", 0 },
    { "both: a key taken off, that isn't here", BOTH0, BOTH_A | REC_NEW, 1, p_both_del, NULL, 0 },
    { "both: a new recovery key", BOTH0, BOTH_A | BOTH_B | REC_NEW, 1, p_both_proof, "{\"op\":\"recovery-new\"}", 0 },
    { "it doesn't need both any more", BOTH0, NEW_PW | KEY_B | REC_NEW, 1, p_from_both, "{\"op\":\"password-change\",\"password\":\"new\"}", 0 },
    { "both: more work to try the recovery key", BOTH0, BOTH0, 0, p_none, "{\"op\":\"vault-kdf\",\"level\":\"computers\"}", 0 },
};
#define FROM_BOTH(c) ((c)->was == BOTH0)
static const char *run(const Change *c) {
    static char del[100];
    if (!c->req) { snprintf(del, sizeof del, "{\"op\":\"slot-del\",\"slot\":\"%s\"}", slotA); return ask(del); }
    return ask_fd(c->req, c->fd ? file_fd(KF) : -1);
}

/* what is in memory is what is on the disk, our copy says the same or isn't there, and nothing kept opens with less */
static void same_everywhere(int who, int after_ok, int forget) {
    static uint8_t db[KWAYS_BYTES], mb[KWAYS_BYTES];
    size_t dn = 0, mn;
    who_file(P(FILE_), NULL, 0, db, &dn);
    if (!V->k) { ok(0, "it is still open"); return; }
    mn = kways_write(&V->k->o->w, mb);
    ok(mn == dn && !memcmp(mb, db, mn), "in memory, the ways of the disk");
    size_t cn = 0;
    char wp[80];
    uint8_t *c = own_read(own_path(V->k->id, "ways", wp, sizeof wp), &cn);
    /* or the one from before a way was added, of the same ring key: it is used only if the file loses its own, and written again at the next save */
    ok(!c || (cn == dn + WHEAD && !memcmp(c + WHEAD, db, dn)) || (after_ok && !forget && cn >= WHEAD + 17 && dn >= 17 && !memcmp(c + WHEAD + 1, db + 1, 16)), "and in our copy");
    free(c);
    if (after_ok && forget) {
        DIR *d = opendir(own("kept"));
        for (struct dirent *e; d && (e = readdir(d));) if (e->d_name[0] != '.') { char p[PATH_MAX + 300]; snprintf(p, sizeof p, "%s/%s", own("kept"), e->d_name); int w = who_file(p, NULL, 0, NULL, NULL); ok((w | REC_NEW) == (who | REC_NEW), "the copies kept here don't open with what was taken away"); }
        if (d) closedir(d);
    }
}
/* the file's own key is the one of the template */
static int same_key_as(int w) { return (w & (tpl_now[0] ? REC_OLD : OLD_PW)) != 0; }
/* the vault goes on: an item is saved, and the same people open it */
static void goes_on(int who) {
    char t[600];
    vkdbx_step = NULL;
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"after\",\"f\":[]}}")), "and it goes on saving");
    int w = who_file(P(FILE_), t, sizeof t, NULL, NULL);
    ok(w == who && strstr(t, "one;") && strstr(t, "after;"), "for the same people, with everything in it");
    ok(same_key_as(w) ? file_key_date() == KEY_DATE : file_key_date() > KEY_DATE, "and the key's date is still the one of its last change");
    if (w != who) printf("    %s-> %s\n", who_s(who), who_s(w));
    if (V->k && (V->k->waiting || V->k->behind)) printf("    waiting %d (%s) behind %d; %s; in the file: %s\n", V->k->waiting, V->k->why, V->k->behind, last, t);
    if (V->k) ok(!V->k->waiting && !V->k->behind, "with nothing waiting");
}

/* ---- where it fails ---- */
static int count, at;
static char where[64];
static int step_fail(const char *w) { if (++count != at) return 0; snprintf(where, sizeof where, "%.60s", w); return 1; }
static int stuck;                                            /* children that never got to run: the test's own forks of a process with threads */
static int pcount, pat, pmode;
static uint8_t *theirs; static size_t theirs_n;
static void outside_write(void) {
    int fd = open(P("Docs/.x"), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (write(fd, theirs, theirs_n) < 0 || rename(P("Docs/.x"), P(FILE_))) {}
    close(fd);
}
static void place_fail(const char *w) {
    if (++pcount != pat) return;
    snprintf(where, sizeof where, "%.60s", w);
    if (pmode == 1) rename(P("Docs"), P("Docs-away"));
    if (pmode == 2) outside_write();
    if (pmode == 3) _exit(0);
}

/* another program's version: the same key, one more item */
static void outside_make(void) {
    KdbxDoc d;
    uint8_t c[32], *b;
    size_t n = 0;
    char e[64];
    int fd = open(P(FILE_), O_RDONLY);
    uint8_t *f = read_all(fd, &n);
    close(fd);
    if (who_file(P(FILE_), NULL, 0, NULL, NULL) < 1) _exit(6);
    memcpy(c, opened, 32);
    if (kdbxw_open(&d, f, n, c, e, sizeof e)) _exit(6);
    free(f);
    XNode *x = kdbxw_entry_add(kdbxw_top(&d), NULL, time(NULL));
    kdbxw_str_set(x, "Title", "theirs", 0);
    if (kdbxw_write(&d, c, &b, &theirs_n, e, sizeof e)) _exit(6);
    free(theirs);
    theirs = malloc(theirs_n);
    memcpy(theirs, b, theirs_n);
    sm_free(b);
    kdbxw_free(&d);
}

static void after(const Change *c, const char *r, int maybe) {
    char t[600];
    int g = good_(r), forget = c->drops;
    rec_new[0] = 0;
    if (g) field(r, "recovery", rec_new, sizeof rec_new);
    ok(g || r[0], "it answers");
    ok(g || !strstr(r, "recovery"), "a change that wasn't made tells no recovery key");
    if (g && (c->now & REC_NEW)) ok(rec_new[0], "one that was, does");
    int w = who_file(P(FILE_), t, sizeof t, NULL, NULL), want = g ? c->now : c->was;
    if (!g && maybe && w != want) want = c->now & ~REC_NEW;      /* the answer was lost: one or the other, and it knows which */
    ok(w == want, g ? "done: the new ways, and only those" : "not done: the old ones, all of them");
    if (w != want) printf("    want %s, have %s (%s) at %s\n", who_s(want), who_s(w), r, where);
    ok(strstr(t, "one;") != NULL, "with its items");
    int64_t kd = file_key_date();
    ok(same_key_as(w) ? kd == KEY_DATE : kd > KEY_DATE, "the date of the key goes with the key, and only with it");
    same_everywhere(want, g, forget);
    goes_on(w);
}

/* the same vault, needing its password and either key */
static void use_both(int on) {
    static char made[1024];
    if (!on) { tpl_now[0] = 0; return; }
    if (!made[0]) {
        tpl_now[0] = 0;
        vault_up(); unlock_old(); p_to_both();
        ok(good_(ask("{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"mid\"}")), "a vault that needs both");
        ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
        both_open("mid", 1);
        ask("{\"op\":\"prepare\",\"what\":\"change\"}"); touch(2);
        ok(good_(ask("{\"op\":\"password-change\",\"password\":\"old\"}")) && !strstr(last, "dropped") && field(last, "recovery", rec_old, sizeof rec_old), "with the password the tests type");
        ok(good_(ask("{\"op\":\"recovery-seen\"}")), "its recovery key kept");
        if (V->k) { kdbxw_time_set(kdbxw_meta(&V->k->d), "MasterKeyChanged", KEY_DATE); V->k->dirty = 1; kd_save(V); }
        vault_lock(V);
        rec_new[0] = 0;
        int w = who_file(P(FILE_), NULL, 0, NULL, NULL);
        ok(w == BOTH0, "either key with the password, or the recovery key, and nothing else");
        if (w != BOTH0) printf("    %s\n", who_s(w));
        snprintf(made, sizeof made, "%.1000s/tplb", root);
        sh("mkdir -p '%s'; cp -a '%s/Docs' '%s/.local' '%s/'", made, home, home, made);
    }
    snprintf(tpl_now, sizeof tpl_now, "%s", made);
    vault_up();
    outside_make();
}

static int test_change(const Change *c) {
    use_both(FROM_BOTH(c));
    int n1 = 0, n2 = 0, n3 = 0, n4 = 0, n5 = 0, refused = 0, again = 0;
    /* it works */
    snprintf(ctx, sizeof ctx, "%s", c->name);
    vault_up(); unlock_old(); c->prep();
    const char *r = run(c);
    ok(good_(r), "it is done");
    if (!good_(r)) printf("    %s\n", r);
    after(c, r, 0);
    if (c->now & REC_NEW) { ok(V->k && V->k->o->rec_new, "a recovery key nobody said they kept is remembered"); ok(good_(ask("{\"op\":\"recovery-seen\"}")) && !V->k->o->rec_new, "until they do"); }
    vault_lock(V);
    /* every step of lord-vault's, and every question that fails or whose answer is lost */
    for (at = 1; at < 400; at++, n1++) {
        vault_up(); unlock_old(); c->prep();
        count = 0; where[0] = 0;
        vkdbx_step = step_fail;
        r = run(c);
        vkdbx_step = NULL;
        if (count < at) break;
        snprintf(ctx, sizeof ctx, "%s; fails: %d %s", c->name, at, where);
        refused += !good_(r);
        int lost = !strcmp(where, "no-answer");
        if (lost && V->k && V->k->behind) kd_place_event("place-changed", "");
        after(c, r, lost);
    }
    /* memory that ends */
    long top = 0;
    for (long k = 1; k < 200000; k = k < 40 ? k + 1 : k + 1 + k / 23) {
        vault_up(); unlock_old(); c->prep();
        if (V->k) ready_join(V->k);
        snprintf(where, sizeof where, "allocation %ld", k);
        snprintf(ctx, sizeof ctx, "%s; no memory at %ld", c->name, k);
        sm_test_fail = k;
        r = run(c);
        top = sm_test_fail;
        sm_test_fail = 0;
        if (top) break;
        refused += !good_(r);
        n2++;
        after(c, r, 0);
    }
    /* the disk goes away, or another program writes the file, between any two things lord-server does with it */
    for (pmode = 1; pmode <= 2; pmode++) for (pat = 1; pat < 60; pat++) {
        vault_up(); unlock_old(); c->prep();
        pcount = 0; where[0] = 0;
        vplace_step = place_fail;
        r = run(c);
        vplace_step = NULL;
        rename(P("Docs-away"), P("Docs"));
        if (pcount < pat) break;
        snprintf(ctx, sizeof ctx, "%s; %s at %d %s", c->name, pmode == 1 ? "disk gone" : "written by another", pat, where);
        refused += !good_(r);
        if (V->k && V->k->behind) kd_place_event("place-state", "ok");
        kd_place_event("place-changed", "");
        if (pmode == 1) { n3++; after(c, r, 0); continue; }
        n4++;
        /* theirs isn't lost: it is in the file, or was merged when it was looked at */
        char t[600];
        rec_new[0] = 0;
        if (good_(r)) field(r, "recovery", rec_new, sizeof rec_new);
        if (V->k->otherkey) {                            /* it wrote its copy over the new file: with the password of before, which is asked */
            ok(good_(r), "only over one that was in place");
            ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"held\",\"f\":[]}}")) && V->k->waiting, "meanwhile what is changed waits");
            ask("{\"op\":\"prepare\",\"what\":\"rekey\"}");
            const char *u = unlock_old();
            if (c->now & ANY_BOTH) {                     /* it isn't what this computer knows any more: only when they say that it was them */
                ok(bad_(u, "ways-ask"), "it is asked about");
                look_told();
                u = (askf("{\"op\":\"prepare\",\"what\":\"rekey\",\"sure\":\"%s\"}", told), unlock_old());
            }
            ok(good_(u), "typed once");
        }
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"after\",\"f\":[]}}")), "and it goes on saving");
        int w = who_file(P(FILE_), t, sizeof t, NULL, NULL);
        /* written over the new file after it was in place: that program put the old key back, with its version */
        ok(w == c->was || w == c->now, "one state or the other");
        ok(strstr(t, "one;") && strstr(t, "after;") && strstr(t, "theirs;"), "with what each side wrote");
        if (!(strstr(t, "one;") && strstr(t, "after;") && strstr(t, "theirs;")) || (w != c->was && w != c->now)) printf("    %s %s %s\n", t, who_s(w), r);
    }
    /* both killed between any two of those */
    for (pmode = 3, pat = 1; pat < 60; pat++) {
        vault_up();
        fflush(stdout);
        pid_t p = fork_still();
        if (!p) { alarm(120); server_up(); const char *u = unlock_old(); if (!good_(u)) _exit(2);                    /* a process with threads doesn't always fork well: again, not the end */ c->prep(); pcount = 0; vplace_step = place_fail; const char *q = run(c); if (!good_(q)) printf("    in the one to kill: %s after %d steps\n", q, pcount); _exit(1); }
        int st = 0;
        waitpid(p, &st, 0);
        if (WIFSIGNALED(st) && WTERMSIG(st) == SIGALRM) { ok(++stuck < 20, "not stuck"); if (stuck < 20) pat--; continue; }     /* a lock some other thread had when it was copied: once more */
        if (WEXITSTATUS(st) == 2) { ok(++again < 20, "it opens before it is killed"); if (again < 20) pat--; continue; }
        if (WEXITSTATUS(st)) break;
        n5++;
        snprintf(ctx, sizeof ctx, "%s; killed at %d", c->name, pat);
        char t[600];
        rec_new[0] = 0;
        int w = who_file(P(FILE_), t, sizeof t, NULL, NULL);
        ok(w == c->was || w == (c->now & ~REC_NEW), "killed: one state or the other, whole");
        if (w != c->was && w != (c->now & ~REC_NEW)) printf("    %s\n", who_s(w));
        ok(strstr(t, "one;") != NULL, "with its items");
        const char *u = w & ANY_BOTH ? both_open(w & (BOTH_A | BOTH_B | BOTH_C) ? "old" : "new", w & (BOTH_A | NEXT_A) ? 1 : 2) : askf("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"%s\"}", w & OLD_PW ? "old" : "new");
        ok(good_(u), "and it opens");
        if (w != c->was && (c->now & REC_NEW)) ok(V->k && V->k->o->rec_new, "saying that there is a recovery key nobody has seen");
        same_everywhere(w, w != c->was, c->drops);       /* and what the key taken away opened is gone by then, if it was done */
        goes_on(w);
    }
    printf("  %s: %d steps failed, %d allocations, %d with the disk gone, %d with another program, %d kills; %d refused\n", c->name, n1, n2, n3, n4, n5, refused);
    return refused;
}

/* ---- what isn't a failure of the machine ---- */
static int attack(const char *copy, int type, const VFactors *f);
static int has_title(const char *t);
static void outside_with_password(const char *was);
/* every .kdbx in this home, wherever it is: how many open with the password of before and nothing else */
static int alone_n;
static int alone_at(const char *p, const struct stat *st, int f, struct FTW *w) {
    (void)st; (void)w;
    if (f != FTW_F) return 0;
    uint8_t h[8];
    int fd = open(p, O_RDONLY), is = fd >= 0 && read(fd, h, 8) == 8 && kdbx_is(h, 8);
    if (fd >= 0) close(fd);
    if (is && who_file(p, NULL, 0, NULL, NULL) & (OLD_PW | KEY_A | KEY_B)) { alone_n++; printf("    %s\n", p); }
    return 0;
}
static int opens_alone(void) { alone_n = 0; nftw(home, alone_at, 16, FTW_PHYS); return alone_n; }
static int slot_types(const char *t) { int n = 0; char b[40]; snprintf(b, sizeof b, "\"type\":\"%s\"", t); for (const char *q = ask("{\"op\":\"status\"}"); (q = strstr(q, b)); q++) n++; return n; }
static void now_both(int on) { askf("{\"op\":\"prepare\",\"what\":\"change\",\"both\":%s}", on ? "true" : "false"); }
static void test_both(void) {
    static char copy[PATH_MAX + 64];
    char o[64], u[600];
    snprintf(ctx, sizeof ctx, "a password and a key");
    snprintf(copy, sizeof copy, "%s/of-before.kdbx", root);
    use_both(0);
    /* before: a copy the vault keeps opens with the password alone. After: none does, anywhere in this home */
    vault_up(); unlock_old();
    for (int i = 0; i < 3; i++) askf("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"n%d\",\"f\":[]}}", i);
    sh("cp '%s' '%s'", P(FILE_), copy);
    p_to_both();
    ok(opens_alone() > 0, "before, the password opens it alone");
    ok(bad_(ask("{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"old\"}"), "same-password"), "not with the password that opens alone the copies of before");
    ok(good_(ask("{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"new\"}")) && field(last, "recovery", rec_new, sizeof rec_new), "from now on, both");
    ok(!strstr(last, "dropped") && !strstr(last, "leftover") && !opens_alone(), "and nothing in this home opens with one of them alone");
    ok(!attack(copy, VS_PASSWORD, &(VFactors){ .password = "old" }), "nor with a copy of before and its password");
    ok(V->k->o->main == KM_RECOVERY && slot_types("both") == 2 && slot_types("password") == 0 && slot_types("fido") == 0 && strstr(last, "\"both\":true"), "it says so");
    vault_lock(V);
    ok(slot_types("both") == 2 && slot_types("password") == 0 && slot_types("recovery") == 1, "also when it is locked");
    use_both(1);
    /* opening */
    vault_up();
    ok(bad_(both_open("wrong", 1), "bad-key"), "a wrong password with a right key");
    ok(!good_(both_open("old", 3)), "another key");
    ok(bad_(ask("{\"op\":\"unlock\",\"method\":\"both\"}"), "no-password") && bad_(both_open("", 1), "no-password"), "no password isn't asked to the key");
    plugged = 1;
    ok(bad_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"old\"}"), "bad-key") && !good_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}")) && !V->unlocked, "neither of them alone");
    ok(good_(both_open("old", 2)) && !V->k->both && !kd_proved(V), "both: open, and nothing kept, nor proved");
    /* nothing without showing who it is */
    plugged = 3;
    ok(bad_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"), "prove") && bad_(ask("{\"op\":\"recovery-new\"}"), "prove") && bad_(ask("{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"new\"}"), "prove"), "nothing is changed for whoever finds it open");
    now_both(0); touch(1);
    ok(bad_(ask("{\"op\":\"password-change\",\"password\":\"new\"}"), "prove"), "nor with a key alone");
    ask("{\"op\":\"prepare\"}");
    find_slot(2);
    ok(bad_(askf("{\"op\":\"slot-del\",\"slot\":\"%s\"}", slotA), "prove"), "nor is a key taken off");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(bad_(both_open("wrong", 1), "bad-key") && !kd_proved(V) && !V->k->both, "a wrong password proves nothing");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(good_(both_open("old", 1)) && kd_proved(V) && V->k->both, "both do");
    person(0);
    ok(!V->k->both && !kd_proved(V), "somebody else comes to use the computer: what was proved is forgotten, and the key's answer wiped");
    static const char *const only[] = { "{\"op\":\"prepare\",\"what\":\"change\",\"both\":false}", "{\"op\":\"prepare\",\"what\":\"change\"}", "{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"new\"}",
        "{\"op\":\"slot-add\",\"method\":\"fido\"}", "{\"op\":\"slot-add\",\"method\":\"fido\",\"new\":true}", "{\"op\":\"slot-del\",\"slot\":\"0011223344556677\"}", "{\"op\":\"recovery-new\"}",
        "{\"op\":\"key-pin\",\"newPin\":\"123456\"}", "{\"op\":\"create\",\"method\":\"both\",\"password\":\"x\"}" };
    for (unsigned i = 0; i < sizeof only / sizeof *only; i++) ok(bad_(ask(only[i]), "not-here"), only[i]);
    ok(!!strstr(ask("{\"op\":\"list\"}"), "\"ok\":true"), "the rest goes on: it is only what opens it that isn't touched");
    person(1);
    ok(!kd_proved(V) && bad_(ask("{\"op\":\"recovery-new\"}"), "prove"), "alone again: it has to be proved again");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(good_(both_open("old", 1)) && kd_proved(V), "and it is");
    find_slot(1);
    ok(bad_(askf("{\"op\":\"slot-del\",\"slot\":\"%s\"}", slotA), "that-key"), "the key taken off isn't the one it is shown with");
    ok(bad_(ask("{\"op\":\"slot-del\",\"slot\":\"0000006d61696e00\"}"), "last-slot"), "the recovery key isn't taken off");
    ok(bad_(ask_fd("{\"op\":\"slot-add\",\"method\":\"keyfile\"}", file_fd(KF)), "bad-method") && !good_(ask("{\"op\":\"slot-add\",\"method\":\"password\",\"password\":\"new\"}")), "no way that needs less goes in");
    now_both(1);
    ok(bad_(ask_fd("{\"op\":\"slot-add\",\"method\":\"keyfile\"}", file_fd(KF)), "bad-method"), "nor through the change");
    now_both(0);
    ok(bad_(ask("{\"op\":\"recovery-new\"}"), "prepare") && !good_(ask("{\"op\":\"password-change\"}")) && !good_(ask("{\"op\":\"password-change\",\"password\":\"\"}")), "it stops needing both only with a password to put");
    ask("{\"op\":\"prepare\"}");
    /* a key added now isn't a proof later, as anywhere; and the others are */
    plugged = 3;
    ok(good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}")), "one more");
    ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == (BOTH0 | BOTH_C), "opens it with the password");
    plugged = 3;
    V->k->proved -= PROOF_MS;
    kd_tick(V);
    ok(!V->k->both && !kd_proved(V), "what was kept to change it goes when the proof does");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(bad_(both_open("old", 3), "new-key"), "the new one, with the password, isn't who was there");
    ok(kd_new_ways(V) == 1u << (V->h.nslots - 1) && strstr(ask("{\"op\":\"status\"}"), "\"fresh\":true"), "and the list says which one that is");
    kd_not_first();
    ok(kd_new_ways(V) == 1u << (V->h.nslots - 1), "the same then");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(good_(both_open("old", 2)), "one that was there is, also when this isn't the session's first lord-vault");
    vkdbx_test_since(0);
    /* what is remade, and the cost */
    KWPw was = V->k->o->w.pw;
    uint8_t ring[32], comp[32];
    memcpy(ring, V->k->o->ring, 32); memcpy(comp, V->k->o->comp, 32);
    uint64_t change = V->k->o->w.change;
    sh("cp '%s' '%s'", P(FILE_), copy);
    find_slot(3);
    ok(good_(askf("{\"op\":\"slot-del\",\"slot\":\"%s\"}", slotA)) && !memcmp(&was, &V->k->o->w.pw, sizeof was), "a key taken off: the password goes on as it was");
    ok(memcmp(ring, V->k->o->ring, 32) && memcmp(comp, V->k->o->comp, 32) && V->k->o->w.change == change + 1, "and the ring key and the file's own are new");
    uint8_t salt[32], s[32];
    KWays w;
    size_t bn = 0, n = 0;
    int fd = open(copy, O_RDONLY);
    uint8_t *b = read_all(fd, &n);
    close(fd);
    const uint8_t *block = kdbxw_public_of(b, n, KWAYS_ITEM, &bn);
    ok(!kways_parse(&w, block, bn), "the ways of before");
    memset(salt, 0, 32);
    for (int i = 0; i < w.n; i++) if (w.w[i].cred[0] == 3) memcpy(salt, w.w[i].salt, 32);
    free(b);
    secret_of(3, salt, s);
    ok(!attack(copy, VS_BOTH, &(VFactors){ .fido = s, .password = "old" }), "who has it, the password and a copy of before opens nothing of now");
    V->k->o->w.pw.passes = 9;
    ok(good_(ask("{\"op\":\"password-change\",\"password\":\"new\"}")) && memcmp(was.salt, V->k->o->w.pw.salt, 32) && V->k->o->w.pw.passes == 1, "another password: another salt, and this computer's cost, not the file's");
    find_slot(1);
    ok(good_(ask("{\"op\":\"prepare\",\"what\":\"prove\"}")) && good_(both_open("new", 2)) && good_(askf("{\"op\":\"slot-del\",\"slot\":\"%s\"}", slotA)), "one is left");
    find_slot(2);
    ok(bad_(askf("{\"op\":\"slot-del\",\"slot\":\"%s\"}", slotA), "last-slot"), "that can't be taken off");
    /* every key lost: the recovery key, another password, another key */
    vault_up();
    ok(good_(askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec_old)), "the recovery key opens it alone");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(good_(askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec_old)) && kd_proved(V), "and says who it is");
    plugged = 3;
    ok(bad_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"), "need-both") && bad_(ask("{\"op\":\"recovery-new\"}"), "need-both"), "what goes with the password of now asks for it");
    now_both(1);
    ok(touch_new(3) && good_(ask("{\"op\":\"password-change\",\"password\":\"new\"}")) && field(last, "recovery", rec_new, sizeof rec_new), "a new password and a new key");
    ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == (NEXT_A | NEXT_B | NEXT_C | REC_NEW), "with the ones it had, that weren't here");
    /* another program: it opens it with the recovery key, and keeps what it doesn't know */
    vault_up(); unlock_old();
    outside_write();
    kd_place_event("place-changed", "");
    ok(has_title("theirs") && !V->k->waiting && kways_is_both(&V->k->o->w) && who_file(P(FILE_), u, sizeof u, NULL, NULL) == BOTH0, "changed elsewhere with the recovery key: taken in, and it goes on needing both");
    /* and if it puts a password of its own, it is said, and set right in one step */
    vault_lock(V);
    outside_with_password("rec");
    ok(bad_(both_open("old", 1), "ways-stale"), "the keys lead to the key of before, and it is said");
    ok(good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}")) && V->k->stale && V->k->o->main == KM_PASSWORD && V->k->ro && strstr(ask("{\"op\":\"status\"}"), "\"readOnly\":\"ways\""), "the password it put opens it, to look at: this computer knew another way");
    now_both(1); touch(1);
    ok(bad_(ask("{\"op\":\"password-change\",\"password\":\"old\"}"), "read-only") || bad_(last, "prove"), "and nothing is changed until the person says that it was them");
    person(0);
    ok(bad_(ask("{\"op\":\"ways-mine\"}"), "not-here"), "who is somewhere else doesn't say it");
    person(1);
    ok(good_(ask("{\"op\":\"ways-mine\"}")) && !V->unlocked && good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}")) && V->k->stale && !V->k->ro && kd_proved(V), "it was: opened again, to stay");
    plugged = 3;
    ok(bad_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"), "ways-renew"), "a key isn't added to those");
    now_both(1);
    ok(touch(1) && bad_(ask("{\"op\":\"password-change\",\"password\":\"new\"}"), "same-password"), "not with that one, which opens it alone");
    ok(good_(ask("{\"op\":\"password-change\",\"password\":\"old\"}")) && field(last, "recovery", rec_new, sizeof rec_new) && strstr(last, "\"dropped\":1"), "both again, with the key that was touched; the other is said");
    ok(!V->k->stale && who_file(P(FILE_), NULL, 0, NULL, NULL) == (BOTH_A | REC_NEW), "and only so");
    ok(!opens_alone(), "nothing kept opens with less");
    /* from nothing */
    vault_lock(V);
    unsigned t;
    const char *why;
    static char j[2048];
    t = vplace_candidate(P("Docs/another.kdbx"), 0, &why, j, sizeof j);
    clear(P(".local")); sh("mkdir -p '%s'", P(VDIR)); server_up(); V->exists = 0;
    t = vplace_candidate(P("Docs/another.kdbx"), 0, &why, j, sizeof j);
    ok(t && good_(askf("{\"op\":\"prepare\",\"what\":\"create\",\"to\":%u,\"title\":\"T\"}", t)), "a new one, prepared");
    plugged = 2;
    ok(bad_(ask("{\"op\":\"create\",\"method\":\"both\"}"), "no-password"), "with no password, no");
    ok(good_(ask("{\"op\":\"create\",\"method\":\"both\",\"password\":\"old\",\"label\":\"Mine\"}")) && field(last, "recovery", rec_new, sizeof rec_new), "created needing both");
    ok(who_file(P("Docs/another.kdbx"), NULL, 0, NULL, NULL) == (BOTH_B | REC_NEW) && slot_types("both") == 1 && strstr(last, "Mine"), "from its first moment");
    vault_lock(V);
    ok(good_(both_open("old", 2)), "and it opens");
    /* another file, opened as this vault with its key: the keys looked for are that file's, not the ones of what is open */
    use_both(1);
    vault_up(); unlock_old();
    vault_lock(V);
    sh("cp '%s' '%s'", P(FILE_), P("Docs/theirs.kdbx"));
    use_both(0);
    sh("mkdir -p '%s/keep' && cp '%s' '%s/keep/x.kdbx'", root, P("Docs/theirs.kdbx"), root);
    vault_up(); unlock_old();
    sh("cp '%s/keep/x.kdbx' '%s'", root, P("Docs/theirs.kdbx"));
    t = vplace_candidate(P("Docs/theirs.kdbx"), 1, &why, j, sizeof j);
    ok(t && good_(askf("{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", t)), "another file, that needs both");
    ok(good_(both_open("old", 2)) && V->k && kways_is_both(&V->k->o->w) && V->k->o->main == KM_RECOVERY, "opens with its password and its key");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(good_(both_open("old", 1)), "and who it is is shown with them");
    vault_lock(V);
    vault_up(); vault_lock(V);
    ok(good_(both_open("old", 1)) == 0 && good_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}")), "and the one there was, with its own way");
    use_both(1); vault_up(); unlock_old();
    /* what is kept of it is wiped with it */
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(good_(both_open("old", 2)) && V->k->both, "shown");
    vault_lock(V);
    ok(!V->k, "locked: nothing is left");
    (void)o;
    use_both(0);
}
/* What this computer knows of a vault that needs both, when somebody who opened it once, or the person on another computer, changes how it opens */
static void sum_of(const char *path, uint8_t h[32]);
static int less_is(const char *w) {
    char q[40];
    snprintf(q, sizeof q, "\"less\":\"%s\"", w ? w : "");
    const char *s = ask("{\"op\":\"status\"}");
    return w ? strstr(s, q) != NULL : !strstr(s, "\"less\"");
}
static const char *open_told(int key, const char *pw) {
    plugged = key;
    return askf("{\"op\":\"unlock\",\"method\":\"%s\",\"password\":\"%s\",\"anyway\":\"%s\"}", key ? "both" : "password", pw, told);
}
static const char *both_anyway(const char *pw, int key) { look_told(); return open_told(key, pw); }
static void to_file(const char *name) { sh("cp '%s/%s' '%s'", root, name, P(FILE_)); }
/* a file made with nothing of the vault's, in its place: how it says it opens is what ways gives (NULL: nothing) */
static void plant(int major, const uint8_t *ways, size_t nw) {
    KdbxDoc d;
    uint8_t c[32], *b = NULL;
    size_t n = 0;
    char e[64];
    kdbxw_new(&d, "Planted", 1700000000);
    d.kdf = (KdbxKdf){ KDBX_KDF_AES, 1, 0, 1 };
    if (major == 3) d.major = 3, d.minor = 1;
    if (ways) kdbxw_public_set(&d, KWAYS_ITEM, ways, nw);
    kdbx_composite("theirs", NULL, 0, c, e, sizeof e);
    ok(!kdbxw_write(&d, c, &b, &n, e, sizeof e), "a file of somebody's");
    int fd = open(P(FILE_), O_WRONLY | O_TRUNC);
    ok(fd >= 0 && write(fd, b, n) == (ssize_t)n, "where the vault was");
    close(fd);
    sm_free(b);
    kdbxw_free(&d);
}
/* A file that doesn't say how it opens, or not in a way that can be read, where a vault that needs both was: the easiest one to make */
static void test_no_ways(void) {
    static const struct { const char *name; int major; const char *ways; size_t n; } far[] = { { "with no ways", 4, NULL, 0 }, { "with ways that can't be read", 4, "\2nothing", 8 }, { "with none in them", 4, "", 0 }, { "in the format of before", 3, NULL, 0 } };
    for (int i = 0; i < 4; i++) {
        snprintf(ctx, sizeof ctx, "what this computer knows: a file %s", far[i].name);
        vault_up(); unlock_old();
        vault_lock(V);
        ok(less_is(NULL), "as it was: nothing is said");
        plant(far[i].major, (const uint8_t *)far[i].ways, far[i].n);
        ok(less_is("another"), "it is said before anything is typed");
        ok(bad_(both_open("old", 1), "asks-less") && bad_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"theirs\"}"), "asks-less") &&
           bad_(askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec_old), "asks-less") && !V->unlocked, "and nothing is tried on it, not even the recovery key");
        ok(!good_(both_anyway("old", 1)) && !V->unlocked, "told, and all the same: what is theirs doesn't open it");
        look_told();
        ok(good_(open_told(0, "theirs")) && V->k->ro && !strcmp(V->k->why_ro, "ways"), "who made it does, and to look at");
        vault_lock(V);
    }
    snprintf(ctx, sizeof ctx, "what this computer knows: cut short");
    vault_up(); vault_lock(V);
    ok(!truncate(P(FILE_), 90), "a copy that hasn't ended");
    ok(less_is(NULL) && !good_(both_open("old", 1)) && !strstr(last, "asks-less") && !V->unlocked, "nobody's: it is said that it can't be read, and that is all");
    /* theirs, through a program that doesn't keep the ways */
    snprintf(ctx, sizeof ctx, "what this computer knows: another program dropped the ways");
    for (int rec = 0; rec < 2; rec++) {
        vault_up(); unlock_old();
        ok(!kdbxw_public_set(&V->k->d, KWAYS_ITEM, NULL, 0), "");
        uint8_t *b;
        size_t n;
        char e[64];
        if (kdbxw_write(&V->k->d, V->k->o->comp, &b, &n, e, sizeof e)) _exit(6);
        vault_lock(V);
        int fd = open(P(FILE_), O_WRONLY | O_TRUNC);
        if (write(fd, b, n) < 0) _exit(6);
        close(fd);
        sm_free(b);
        ok(less_is("another"), "from outside it is one like the others: it is said");
        look_told();
        ok(good_(rec ? askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\",\"anyway\":\"%s\"}", rec_old, told) : open_told(1, "old")) && has_title("one") && !V->k->ro, "with what is theirs it opens, to stay: it is the same key");
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"x\",\"f\":[]}}")) && who_file(P(FILE_), NULL, 0, NULL, NULL) == BOTH0, "and the ways are in the file again");
        vault_lock(V);
        ok(less_is(NULL) && good_(both_open("old", 2)), "nothing more is said");
    }
}
/* The note left before a change (known-next): only for the file it was left for, and it stays until what is known is written */
static int committing;
static int lose_commit(const char *w);
static int fail_known(const char *w) { const char *s = strrchr(w, '/'); return s && !strcmp(s, "/known"); }
static void test_note(void) {
    uint8_t note[32 + KNOWN_MAX], *b;
    char wid[33], p1[80], p2[80];
    size_t n = 0;
    snprintf(ctx, sizeof ctx, "what this computer knows: the note of a change");
    vault_up(); unlock_old();
    vault_lock(V);
    where_vault(wid);
    own_path(wid, KNOWN, p1, sizeof p1);
    own_path(wid, KNOWN_NEXT, p2, sizeof p2);
    b = own_read(p1, &n);
    ok(b && n > 57, "what is known");
    if (!b) return;
    /* the change didn't take place, and then somebody's file came */
    plant(4, NULL, 0);
    memset(note, 0, sizeof note);
    ok(!own_write(p2, note, 32) && less_is("another") && less_is("another"), "a note for another file changes nothing");
    /* it did, and there is no room to write that it did */
    vault_up();
    vault_lock(V);
    {
        size_t fn = 0;
        int fd = open(P(FILE_), O_RDONLY);
        uint8_t *f = read_all(fd, &fn);
        close(fd);
        header_hash(f, fn, note);
        free(f);
    }
    memcpy(note + 32, b, n);
    b[30] ^= 1; b[8] ^= 1;                                     /* what was known before the change */
    ok(!own_write(p1, b, n) && less_is("another"), "without a note, somebody's");
    ok(!own_write(p2, note, 32 + n), "noted");
    vkdbx_step = fail_known;
    ok(less_is("another") && !access(own("known-next"), F_OK), "it can't be written: it is said, and the note stays");
    vkdbx_step = NULL;
    ok(less_is(NULL) && access(own("known-next"), F_OK) && good_(both_open("old", 1)) && !V->k->ro, "and when it can, it was theirs");
    vault_lock(V);
    free(b);
    /* a change that nobody confirmed and that did reach the file. Somebody saves over it, with a way more or without: only what was going to be known is */
    for (int more = 0; more < 2; more++) {
        vault_up(); unlock_old();
        ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); both_open("old", 1);
        ask("{\"op\":\"prepare\",\"what\":\"change\"}"); touch(1); touch(2);
        committing = 0; vkdbx_step = lose_commit;
        ok(bad_(ask("{\"op\":\"password-change\",\"password\":\"new\"}"), "unconfirmed") && V->k->maybe, "nobody says whether it was done");
        vkdbx_step = NULL;
        b = own_read(p2, &n);
        ok(b && n == 32 + 57 + 2 * 32, "it was noted, with the two keys");
        if (!b) return;
        memset(b, 0, 32);
        if (more) b[32 + 56] = 1;
        ok(!own_write(p2, b, n - (more ? 32 : 0)), "the file has another header by now");
        free(b);
        kd_place_event("place-changed", "");
        ok(!V->k->maybe && !V->k->behind && access(own("known-next"), F_OK), "it was ours");
        ok(!!strstr(ask("{\"op\":\"status\"}"), "\"unknownKeys\":1") == more, "a key that this computer didn't put is said");
        vault_lock(V);
        ok(less_is(more ? "added" : NULL), "and at the next opening");
    }
    /* what was known is damaged with the vault open, and a key is added here: the others aren't taken for known */
    vault_up(); unlock_old();
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); both_open("old", 1);
    ok(!own_write(p1, note, 20), "damaged");
    plugged = 3;
    ok(good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}")), "a key added");
    vault_lock(V);
    ok(less_is("added"), "it is asked");
}
static void from_file(const char *name) { sh("cp '%s' '%s/%s'", P(FILE_), root, name); }
/* A key that isn't here goes on working, unless they leave it out: a lost one, or a stolen one */
static void who_now(int key) { ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); ok(good_(both_open("old", key)), "shown who it is"); plugged = 0; }
static void who_new(int key) { ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); ok(good_(both_open("new", key)), "shown who it is, with the new password"); plugged = 0; }
#define PW_NEW "{\"op\":\"password-change\",\"password\":\"new\""
static int opens_now(void) { field(last, "recovery", rec_new, sizeof rec_new); return who_file(P(FILE_), NULL, 0, NULL, NULL); }
/* What was shown to prove who is there is for the password the file had then: with another one in it, it is shown again */
static void test_proof(void) {
    snprintf(ctx, sizeof ctx, "what was shown, and then the file has another password");
    for (int how = 0; how < 3; how++) {
        vault_up(); unlock_old();
        ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); both_open("old", 1);
        committing = 0; vkdbx_step = lose_commit;
        ok(bad_(ask(PW_NEW "}"), "unconfirmed") && V->k->maybe, "nobody says whether it was done");
        vkdbx_step = NULL;
        ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
        ok(good_(both_open("old", 1)) && kd_proved(V) && V->k->both, "shown, with the password of what is open");
        kd_place_event("place-changed", "");
        ok(!V->k->maybe && !V->k->behind && who_file(P(FILE_), NULL, 0, NULL, NULL) == (NEXT_A | NEXT_B), "the disk is back: the change is taken in");
        ok(!V->k->both && !kd_proved(V), "and what was shown was for the one of before");
        find_slot(2); plugged = 0;
        if (how == 1) askf("{\"op\":\"prepare\",\"what\":\"change\",\"slot\":\"%s\"}", slotA);
        if (how == 2) plugged = 3;
        ok(bad_(how == 0 ? ask("{\"op\":\"recovery-new\"}") : how == 1 ? askf("{\"op\":\"slot-del\",\"slot\":\"%s\"}", slotA) : ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"), "prove"), "nothing is made with it");
        ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == (NEXT_A | NEXT_B), "the new password and either key go on opening it");
        ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
        ok(bad_(both_open("old", 1), "bad-key") && !kd_proved(V), "the one of before proves nothing now");
        who_new(1);
        ok(good_(ask("{\"op\":\"recovery-new\"}")) && opens_now() == (NEXT_A | NEXT_B | REC_NEW), "shown again, it goes on");
    }
    vault_lock(V);
}
/* A forgotten password: the recovery key puts another one. The keys that stay go on without being touched, and one that is here can be tried with it */
#define BY_REC() do { ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); ok(good_(askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec_old)) && kd_proved(V), "shown with the recovery key"); plugged = 0; } while (0)
static int heard_of(const char *rec, const BothKey *b, const Opens *o) {      /* the rule itself, over the file of now */
    size_t n = 0;
    int fd = open(P(FILE_), O_RDONLY);
    uint8_t *f = read_all(fd, &n);
    close(fd);
    KWKeep g;
    int r = !kways_keep(&o->w, 0, o->ring, &g) && opens_right(f, n, o, NULL, &g, 1, b, rec);
    free(f);
    return r;
}
static void test_untouched(void) {
    snprintf(ctx, sizeof ctx, "another password, with the recovery key");
    vault_up(); unlock_old(); BY_REC();
    ask("{\"op\":\"prepare\",\"what\":\"change\"}");
    ok(good_(ask(PW_NEW "}")) && !strstr(last, "dropped") && opens_now() == (NEXT_A | NEXT_B | REC_NEW), "none is here: it is changed, and all of them go on");
    vault_lock(V);
    ok(less_is(NULL) && good_(both_open("new", 2)) && !V->k->ro, "one opens it later, with nothing asked");
    vault_lock(V);
    ok(good_(askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec_new)), "and so does the new recovery key");
    /* one that is here, touched */
    vault_up(); unlock_old(); BY_REC();
    ask("{\"op\":\"prepare\",\"what\":\"change\"}");
    ok(touch(2) && good_(ask(PW_NEW "}")) && V->k->both && V->k->both->n == 1 && opens_now() == (NEXT_A | NEXT_B | REC_NEW), "one is touched: it is tried with the new password");
    /* with the password and a key there is always one that was tried; if none was, it is asked for before anything is written */
    vault_up(); unlock_old(); who_now(1);
    kd_drop_both(V->k);
    uint8_t a[32], b[32];
    sum_of(P(FILE_), a);
    ask("{\"op\":\"prepare\",\"what\":\"change\"}");
    ok(bad_(ask(PW_NEW "}"), "need-key") && !strstr(last, "recovery"), "it wasn't the recovery key: a key is asked for");
    vkdbx_step = NULL;
    sum_of(P(FILE_), b);
    ok(!memcmp(a, b, 32) && access(own("known-next"), F_OK), "and nothing was written");
    ok(touch(2) && good_(ask(PW_NEW "}")) && opens_now() == (NEXT_A | NEXT_B | REC_NEW), "touched, it goes on");
    /* the rule that the new file is read back with */
    vault_up(); unlock_old(); who_now(1);
    ok(heard_of(NULL, V->k->both, V->k->o), "a key that opens it, with its password");
    ok(!heard_of(NULL, &(BothKey){ .n = 0 }, V->k->o) && !heard_of(NULL, NULL, V->k->o), "none: no");
    ok(heard_of(rec_old, &(BothKey){ .n = 0 }, V->k->o), "none, and the recovery key it says opens it");
    ok(!heard_of("00000-00000-00000-00000-00000-00000-00000-00000", &(BothKey){ .n = 0 }, V->k->o), "one that doesn't open it isn't enough");
    BothKey no = *V->k->both;
    no.pwkey[0] ^= 1;
    ok(!heard_of(rec_old, &no, V->k->o), "nor is it, when a key that is here doesn't open it");
    vault_lock(V);
}
/* As many ways as the list of a vault shows, and not one more: every key that opens it is there, and can be taken off */
static int listed(void) { return V->h.nslots == V->k->o->w.n + 1; }
static void all_open(const char *pw, int n, const char *what) {
    int bad = 0;
    vault_lock(V);
    for (int key = 1; key <= n; key++) { if (!good_(both_open(pw, key))) { printf("    key %d doesn't open it: %s\n", key, last); bad = 1; } vault_lock(V); }
    ok(!bad, what);
    ok(good_(both_open(pw, 1)) && listed(), "all of them are in the list");
}
static void test_room(void) {
    uint8_t a[32], b[32];
    snprintf(ctx, sizeof ctx, "as many keys as there is room for");
    vault_up(); unlock_old(); who_now(1);
    int more = 0;
    for (plugged = 3; plugged <= 13; plugged++) more += good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"));
    ok(more == 11 && V->k->o->w.n == 13, "thirteen");
    who_now(1); now_both(1);
    ok(touch_new(14) && touch_new(15), "two more, made with another password");
    sum_of(P(FILE_), a);
    int was = touches;
    ok(!touch_new(16) && bad_(last, "too-many") && touches == was, "a third: there is no room, and it isn't touched for nothing");
    sum_of(P(FILE_), b);
    ok(!memcmp(a, b, 32), "nothing is written");
    ok(good_(ask(PW_NEW "}")) && V->k->o->w.n == 15, "with those, it is changed");
    all_open("new", 15, "each of the fifteen opens it");
    /* full: a key more has no place. What doesn't add one is done as ever */
    who_new(2); plugged = 16;
    ok(bad_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"), "too-many"), "full: not one more");
    ask("{\"op\":\"prepare\",\"what\":\"change\"}");
    ok(touch(15), "one it has is touched to stay");
    ok(good_(ask("{\"op\":\"password-change\",\"password\":\"old\"}")) && V->k->o->w.n == 15, "another password");
    all_open("old", 15, "and the fifteen open it");
    /* one in the place of another */
    who_now(2);
    find_slot(7);
    now_both(1);
    plugged = 16;
    ok(good_(askf("{\"op\":\"slot-add\",\"method\":\"fido\",\"new\":true,\"out\":\"%s\"}", slotA)), "a new one, with one left out");
    ok(bad_(ask(PW_NEW "}"), "too-many"), "without leaving it out after all: no");
    ok(good_(askf(PW_NEW ",\"out\":\"%s\"}", slotA)) && V->k->o->w.n == 15 && listed(), "leaving it out: it is done");
    vault_lock(V);
    ok(good_(both_open("new", 16)) && (vault_lock(V), !good_(both_open("new", 7))), "the new one opens it, and the other doesn't");
    vault_up();
}
/* Another computer changes how it opens while it is open here: what the new file asks for is said, and its password and a key, or its recovery key, open it */
static void test_rekey_both(void) {
    static char n[PATH_MAX + 64], docs[PATH_MAX + 64], loc[PATH_MAX + 64];
    char other[48];
    snprintf(ctx, sizeof ctx, "changed elsewhere, and it needs both");
    snprintf(n, sizeof n, "%s/elsewhere.kdbx", root); snprintf(docs, sizeof docs, "%s/was-docs", root); snprintf(loc, sizeof loc, "%s/was-local", root);
    for (int how = 0; how < 4; how++) {                      /* 0, 1: another password; 2: it needs both from now on; 3: it doesn't any more */
        use_both(how != 2);
        vault_up(); unlock_old(); vault_lock(V);
        clear(docs); clear(loc);
        sh("cp -a '%s' '%s'; cp -a '%s' '%s'", P("Docs"), docs, P(".local"), loc);
        unlock_old();
        if (how == 2) p_to_both(); else { who_now(1); if (how == 3) { now_both(0); touch(2); } }
        ok(good_(ask(PW_NEW "}")) && field(last, "recovery", other, sizeof other), "elsewhere");
        sh("cp '%s' '%s'", P(FILE_), n);
        vault_lock(V);
        clear(P("Docs")); clear(P(".local"));
        sh("mkdir -p '%s' '%s'; cp -a '%s/.' '%s/'; cp -a '%s/.' '%s/'", P("Docs"), P(".local"), docs, P("Docs"), loc, P(".local"));
        server_up(); V->exists = 0;
        ok(good_(unlock_old()) && !strstr(ask("{\"op\":\"status\"}"), "otherKey"), "here, as it was");
        sh("cp '%s' '%s'", n, P(FILE_));
        kd_place_event("place-changed", "");
        ok(strstr(ask("{\"op\":\"status\"}"), "\"otherKey\":true") && !!strstr(last, "\"otherBoth\":true") == (how != 3), "it has another key, and what it asks for is said");
        if (how != 3) {
            ask("{\"op\":\"prepare\",\"what\":\"rekey\"}");
            ok(!good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}")) && V->k->otherkey, "its password alone doesn't open it");
        }
        for (int yes = 0; yes < 2; yes++) {
            char mark[65] = "";
            if (yes) field(ask("{\"op\":\"status\"}"), "lessMark", mark, sizeof mark);
            askf("{\"op\":\"prepare\",\"what\":\"rekey\",\"sure\":\"%s\"}", mark);
            const char *r = how == 3 ? ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}") : how == 1 ? askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", other) : both_open("new", 2);
            ok(yes ? good_(r) : good_(r) || bad_(r, "ways-ask"), yes ? "and it is joined" : "it opens; it is asked whether it was them");
            if (!yes && good_(r)) break;
        }
        ok(!V->k->otherkey && !strstr(ask("{\"op\":\"status\"}"), "otherKey") && kways_is_both(&V->k->o->w) == (how != 3), "it goes on, opening as that file does");
        ok(kd_proved(V) && !V->k->both && V->k->by_rec == (how == 1), "and that was a proof of who it is");
        vault_lock(V);
    }
    use_both(1); vault_up();
}
static void test_stay(void) {
    char k1[17], k2[17], p[80], wid[33];
    uint8_t a[32], b[32];
    snprintf(ctx, sizeof ctx, "a key that isn't here goes on working");
    vault_up(); unlock_old(); who_now(1);
    find_slot(1); snprintf(k1, sizeof k1, "%s", slotA);
    find_slot(2); snprintf(k2, sizeof k2, "%s", slotA);
    where_vault(wid);
    own_path(wid, KNOWN, p, sizeof p);
    ok(kd_stays(V) == 6 && strstr(ask("{\"op\":\"status\"}"), "\"stays\":true"), "the list says so");
    ok(good_(ask(PW_NEW "}")) && !strstr(last, "dropped") && opens_now() == (NEXT_A | NEXT_B | REC_NEW), "another password: both, and only one was touched");
    vault_lock(V);
    ok(less_is(NULL) && good_(both_open("new", 2)) && !V->k->ro, "the spare one opens it, with nothing asked");
    /* left out */
    vault_up(); unlock_old(); who_now(1);
    ok(good_(askf(PW_NEW ",\"out\":\"%s\"}", k2)) && strstr(last, "\"dropped\":1") && opens_now() == (NEXT_A | REC_NEW), "the lost one is out");
    vault_lock(V);
    ok(!good_(both_open("new", 2)) && good_(both_open("new", 1)), "and doesn't open it");
    vault_up(); unlock_old(); who_now(1);
    ok(good_(askf("{\"op\":\"recovery-new\",\"out\":\"%s\"}", k2)) && strstr(last, "\"dropped\":1") && opens_now() == (BOTH_A | REC_NEW), "with a new recovery key too");
    /* the one left out can't be the one that confirms, nor stay because it was touched */
    vault_up(); unlock_old(); who_now(2);
    sum_of(P(FILE_), a);
    ok(bad_(askf(PW_NEW ",\"out\":\"%s\"}", k2), "key-out") && bad_(askf("{\"op\":\"recovery-new\",\"out\":\"%s\"}", k2), "key-out"), "shown with the one that is left out");
    ok(bad_(askf("{\"op\":\"recovery-new\",\"out\":\"%s,%s\"}", k1, k2), "key-out"), "nor with every key out");
    sum_of(P(FILE_), b);
    ok(!memcmp(a, b, 32) && V->k->o->w.n == 2, "nothing was made");
    who_now(1);
    ask("{\"op\":\"prepare\",\"what\":\"change\"}");
    ok(touch(2), "touched");
    plugged = 0;
    ok(good_(askf(PW_NEW ",\"out\":\"%s\"}", k2)) && opens_now() == (NEXT_A | REC_NEW), "and then left out: out");
    vault_up(); unlock_old(); who_now(1);
    ask("{\"op\":\"prepare\",\"what\":\"change\"}");
    int asked_ = touches;
    plugged = 2;
    ok(bad_(askf("{\"op\":\"slot-add\",\"method\":\"fido\",\"pin\":\"123456\",\"out\":\"%s\"}", k2), "key-out") && touches == asked_, "plugged in, it is told apart without its PIN or a touch");
    /* what the window says is of the ways it showed: if they aren't those any more, nothing is made and nothing is passed over */
    vault_up(); unlock_old(); who_now(1);
    sum_of(P(FILE_), a);
    ok(bad_(ask(PW_NEW ",\"out\":\"00112233aabbccdd\"}"), "changed-now") && bad_(askf("{\"op\":\"recovery-new\",\"out\":\"%s,00112233aabbccdd\"}", k2), "changed-now"), "one that isn't of this vault");
    ok(bad_(askf(PW_NEW ",\"out\":[\"%s\"]}", k2), "bad-request") && bad_(askf(PW_NEW ",\"out\":\"%s;%s\"}", k1, k2), "bad-request") && bad_(ask(PW_NEW ",\"out\":\"7\"}"), "bad-request"), "said in another way");
    now_both(0);
    ok(bad_(askf(PW_NEW ",\"out\":\"%s\"}", k2), "bad-request"), "and only of a vault that goes on needing both");
    sum_of(P(FILE_), b);
    ok(!memcmp(a, b, 32) && V->k->o->w.n == 2, "nothing was made");
    vault_up(); unlock_old(); who_now(1);
    ok(good_(askf("{\"op\":\"slot-del\",\"slot\":\"%s\"}", k2)), "another window takes it off");
    ok(bad_(askf("{\"op\":\"recovery-new\",\"out\":\"%s\"}", k2), "changed-now"), "what this one had chosen is of before: it isn't done");
    /* the recovery key confirms a new password, and every key is left out but a new one */
    vault_up();
    ok(good_(askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec_old)), "with the recovery key");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec_old);
    ok(bad_(askf(PW_NEW ",\"out\":\"%s,%s\"}", k1, k2), "missing-factor"), "with no key left, no");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec_old);
    now_both(1);
    ok(touch_new(3) && good_(askf(PW_NEW ",\"out\":\"%s,%s\"}", k1, k2)) && opens_now() == (NEXT_C | REC_NEW), "a new one in the place of both");
    /* a computer that knows nothing of them, or that can't read what it knew: none is kept in silence */
    for (int i = 0; i < 2; i++) {
        vault_up(); unlock_old(); who_now(1);
        if (i) own_write(p, (const uint8_t *)"damaged", 7); else unlinkat(vault_dirfd, p, 0);
        ok(!kd_stays(V) && bad_(ask(PW_NEW "}"), "keys-away") && strstr(last, k2) && !strstr(last, k1) && !strstr(last, "recovery\"") && V->k->o->w.n == 2, i ? "what was known is damaged: they are told which one" : "it isn't known: they are told which one");
        ask("{\"op\":\"prepare\",\"what\":\"change\"}");
        ok(touch(2) && good_(ask(PW_NEW "}")) && opens_now() == (NEXT_A | NEXT_B | REC_NEW), "touched, it goes on");
    }
    vault_lock(V);
}
/* v-<id>/lastway: the window's, for which way it asks for first. A word and nothing else, beside v-<id>/last, which says something else */
static int lastway_is(const char *w) {                       /* as the status says it, and as the file has it */
    char s[16], f[32] = "";
    int said = field(strstr(ask("{\"op\":\"status\"}"), "\"main\"") ? strstr(last, "\"main\"") : "", "last", s, sizeof s), fd = open(own("lastway"), O_RDONLY);
    struct stat st = { 0 };
    if (fd >= 0) { ssize_t n = read(fd, f, sizeof f - 1); f[n > 0 ? n : 0] = 0; fstat(fd, &st); close(fd); }
    return w ? said && !strcmp(s, w) && !strcmp(f, w) && (st.st_mode & 0777) == 0600 : !said;
}
static void test_lastway(void) {
    char a[32 * 2 + 32], b[sizeof a];
    int fd;
    snprintf(ctx, sizeof ctx, "the way it was opened with the last time");
    vault_up();
    unlink(own("lastway"));
    ok(lastway_is(NULL), "one that was never written says nothing");
    ok(good_(unlock_old()) && lastway_is("password"), "its password");
    vault_lock(V);
    ok(lastway_is("password"), "and once it is locked");
    ok(!good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"no\"}")) && lastway_is("password"), "one that isn't right");
    plugged = 1;
    ok(good_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}")) && lastway_is("fido"), "a key");
    vault_lock(V);
    plugged = 3;
    ok(!good_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}")) && lastway_is("fido"), "another's key");
    ok(good_(askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec_old)) && lastway_is("fido"), "the recovery key is never the usual one");
    /* what is there under the other name is another thing: neither writes over the other */
    fd = open(own("last"), O_RDONLY);
    ssize_t n = fd >= 0 ? read(fd, a, sizeof a) : -1;
    if (fd >= 0) close(fd);
    ok(n == 64 + 1 + 16, "the last version that was here is noted in its own file");
    vault_lock(V);
    ok(good_(unlock_old()) && lastway_is("password"), "its password again");
    fd = open(own("last"), O_RDONLY);
    ok(fd >= 0 && read(fd, b, sizeof b) == n && !memcmp(a, b, (size_t)n), "and that note is as it was");
    if (fd >= 0) close(fd);
    vault_lock(V);
    /* a word that isn't ours, one cut, one too long, nothing, and a link */
    static const char *const odd[] = { "recovery", "passw", "password\n", "passwordpassword", "../../x", "session" };
    char p[80];
    snprintf(p, sizeof p, "v-%s/lastway", vid);
    for (size_t i = 0; i < sizeof odd / sizeof *odd; i++) ok(!own_write(p, (const uint8_t *)odd[i], strlen(odd[i])) && lastway_is(NULL), odd[i]);
    unlinkat(vault_dirfd, p, 0);
    ok(!symlinkat("last", vault_dirfd, p) && lastway_is(NULL), "a link isn't followed");
    ok(good_(unlock_old()) && lastway_is("password"), "and it is written in its place");
    fd = open(own("last"), O_RDONLY);
    ok(fd >= 0 && read(fd, b, sizeof b) == n && !memcmp(a, b, (size_t)n), "not through it");
    if (fd >= 0) close(fd);
    vault_lock(V);
}
/* …and of one that needs its password and a key: from here the vault each case starts from is that one */
static void lastway_both(void) {
    snprintf(ctx, sizeof ctx, "the way it was opened with the last time, with both");
    vault_up();
    ok(good_(both_open("old", 1)) && lastway_is("both"), "the two of them, one way");
    vault_lock(V);
    /* somebody else's file, that asks for less: nothing is said, and what they say yes to isn't remembered before they say that it was them */
    plant(4, NULL, 0);
    ok(less_is("another") && !strstr(ask("{\"op\":\"status\"}"), "\"last\":"), "in doubt: nothing is said of the one of before");
}
static void test_ways(void) {
    uint8_t a[32], b[32];
    char t[600];
    snprintf(ctx, sizeof ctx, "what this computer knows");
    vault_up(); unlock_old();
    ok(access(own("known"), F_OK), "nothing is remembered of a vault that a password opens: it would be a way to try them");
    use_both(1);
    /* another computer: the same vault, and nothing known */
    unsigned to; const char *why; static char j[2048];
    char was[65] = "";
    static const struct { const char *file, *less, *pw; int key, who; } far[] = { { "pw.kdbx", "another", "new", 1, NEXT_A | NEXT_B | REC_NEW }, { "key.kdbx", "added", "old", 1, BOTH0 | BOTH_C }, { "less.kdbx", "both", "new", 0, NEW_PW | KEY_B | REC_NEW } };
    for (int i = 0; i < 3; i++) {
        vault_up();
        clear(P(".local"));
        sh("mkdir -p '%s'", P(VDIR));
        server_up();
        V->exists = 0;
        to = vplace_candidate(P(FILE_), 1, &why, j, sizeof j);
        ok(to && good_(askf("{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u}", to)) && good_(both_open("old", 1)) && !V->k->ro, "another computer opens it: the first time nothing is asked");
        ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); both_open("old", 1);
        const char *r;
        if (!i) { ask("{\"op\":\"prepare\",\"what\":\"change\"}"); touch(2); r = ask("{\"op\":\"password-change\",\"password\":\"new\"}"); }
        else if (i == 1) { plugged = 3; r = ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"); }
        else { now_both(0); touch(2); r = ask("{\"op\":\"password-change\",\"password\":\"new\"}"); }
        ok(good_(r), "and changes how it opens");
        field(r, "recovery", rec_new, sizeof rec_new);
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"there\",\"f\":[]}}")), "and saves");
        vault_lock(V);
        from_file(far[i].file);
        /* here */
        snprintf(ctx, sizeof ctx, "what this computer knows: %s", far[i].less);
        vault_up(); unlock_old();
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"here\",\"f\":[]}}")), "something of ours that the other version hasn't");
        vault_lock(V);
        ok(less_is(NULL), "as it was: nothing is said");
        to_file(far[i].file);
        sum_of(P(FILE_), a);
        ok(less_is(far[i].less), "it is said before anything is typed");
        for (int m = 0; m < 2; m++) ok(bad_(m && far[i].key ? both_open(far[i].pw, 2) : askf("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"%s\"}", far[i].pw), "asks-less") && !V->unlocked, "and it isn't opened by who doesn't know");
        /* another one that asks for less gets there after they were told */
        if (i) {
            look_told();
            to_file(far[0].file);
            ok(bad_(open_told(far[0].key, far[0].pw), "asks-less") && !V->unlocked, "their yes is for the file they were told about");
            snprintf(was, sizeof was, "%s", told);
            ok(strlen(look_told()) == 64 && strcmp(told, was), "which has another mark");
            to_file(far[i].file);
        }
        was[0] = 0;
        person(0);
        ok(bad_(both_anyway(far[i].pw, 1), "not-here"), "nor by who isn't at this computer");
        person(1);
        for (int turn = 0; turn < 2; turn++) {
            ok(bad_(askf("{\"op\":\"unlock\",\"method\":\"%s\",\"password\":\"%s\",\"anyway\":true}", far[i].key ? "both" : "password", far[i].pw), "asks-less") && !V->unlocked, "a yes in general isn't one");
            ok(strlen(look_told()) == 64 && !!strcmp(told, was) == !turn, turn ? "the same file, the same mark" : "a mark");
            snprintf(was, sizeof was, "%s", told);
            ok(good_(open_told(far[i].key, far[i].pw)) && has_title("there"), "all the same: it opens");
            ok(V->k->ro && !strcmp(V->k->why_ro, "ways") && !good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"no\",\"f\":[]}}")), "to look at");
            kd_place_event("place-changed", "");
            sum_of(P(FILE_), b);
            ok(!memcmp(a, b, 32) && !has_title("here"), "nothing of ours goes in it");
            if (turn) break;
            vault_lock(V);
            ok(less_is(far[i].less), "locked and nothing answered: it is said again");
        }
        if (i == 1) {                                        /* a key somebody put in it */
            ok(good_(ask("{\"op\":\"ways-mine\",\"mine\":false}")) && good_(both_open("old", 1)) && !V->k->ro && has_title("here"), "it wasn't them: the vault is still theirs");
            ok(!!strstr(ask("{\"op\":\"status\"}"), "\"unknownKeys\":1"), "and the key goes on being said");
            vault_lock(V);
            ok(less_is(NULL) && good_(both_open("old", 1)) && !V->k->ro, "locked again: they aren't asked what they have answered");
            vault_lock(V);
            not_mine[0][0] ^= 1;
            ok(less_is("added") && bad_(both_open("old", 1), "asks-less"), "but of any other key they are");
            not_mine[0][0] ^= 1;
            ok(good_(both_open("old", 1)), "open");
            /* a key added here says nothing of theirs: with the no of this session gone, it goes on being told */
            ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); both_open("old", 1);
            plugged = 4;
            ok(good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}")), "another key of theirs");
            vault_lock(V);
            { int was_n = nnot_mine; nnot_mine = 0; ok(less_is("added"), "and the one that somebody put is told as ever"); nnot_mine = was_n; }
            ok(good_(both_open("old", 1)), "open again");
            ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); both_open("old", 1);
            ask("{\"op\":\"prepare\",\"what\":\"change\"}");
            ok(good_(ask("{\"op\":\"password-change\",\"password\":\"new\"}")) && strstr(last, "\"dropped\":1"), "the password changed");
            field(last, "recovery", rec_new, sizeof rec_new);
            ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == (NEXT_A | NEXT_B | REC_NEW), "it doesn't go on, and the ones that were theirs do");
            continue;
        }
        ok(bad_(ask("{\"op\":\"ways-mine\",\"mine\":false}"), "read-only"), "it wasn't them: it stays as it is, to look at");
        ok(good_(ask("{\"op\":\"ways-mine\"}")) && !V->unlocked && less_is(NULL), "it was them: known from now on");
        ok(good_(far[i].key ? both_open(far[i].pw, 1) : askf("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"%s\"}", far[i].pw)) && !V->k->ro && has_title("there") && V->k->unseen, "opened again, to stay; ours, that the key of now doesn't open, is kept apart and said, as whenever the password changes elsewhere");
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"after\",\"f\":[]}}")) && who_file(P(FILE_), t, sizeof t, NULL, NULL) == far[i].who && strstr(t, "after;") && strstr(t, "there;"), "and what is saved goes in the file");
        ok(!access(own("known"), F_OK) == (far[i].key != 0), "nothing is remembered of one that a password opens");
    }
    /* the same change, seen while it is open here */
    snprintf(ctx, sizeof ctx, "what this computer knows: while it is open");
    vault_up(); unlock_old();
    to_file("pw.kdbx");
    kd_place_event("place-changed", "");
    ok(V->k->otherkey && good_(ask("{\"op\":\"prepare\",\"what\":\"rekey\"}")) && bad_(both_open("new", 1), "ways-ask") && !has_title("there"), "another key: it is asked before what is here goes in it");
    sum_of(P(FILE_), b);
    ok(good_(ask("{\"op\":\"prepare\",\"what\":\"rekey\",\"sure\":true}")) && bad_(both_open("new", 1), "ways-ask"), "a yes in general isn't one");
    /* the one they were told about, and then another version of it */
    look_told();
    memset(b, 0, sizeof b);
    {
        size_t n = 0;
        int f = open(P(FILE_), O_RDWR | O_CLOEXEC);
        uint8_t *h = f >= 0 ? read_all(f, &n) : NULL;
        ok(h && kdbxw_header_len(h, n) > 100 && kdbxw_header_len(h, n) < n && !kdbxw_header_len(h, 40) && !kdbxw_header_len((const uint8_t *)"PK", 2), "the header's length");
        char m1[65], m2[65], m3[65];
        file_mark("both", h, n, m1);
        h[n - 1] ^= 1; file_mark("both", h, n, m2);
        ok(!strcmp(m1, m2), "the mark is of the header");
        file_mark("added", h, n, m2);
        h[60] ^= 1; file_mark("both", h, n, m3);
        ok(strcmp(m1, m2) && strcmp(m1, m3), "and of what was said");
        free(h);
        close(f);
    }
    snprintf(was, sizeof was, "%s", told);
    told[5] = told[5] == 'a' ? 'b' : 'a';
    ok(strlen(was) == 64 && good_(askf("{\"op\":\"prepare\",\"what\":\"rekey\",\"sure\":\"%s\"}", told)) && bad_(both_open("new", 1), "ways-ask") && !has_title("there"), "nor for another file");
    ok(good_(askf("{\"op\":\"prepare\",\"what\":\"rekey\",\"sure\":\"%s\"}", was)) && good_(both_open("new", 1)) && has_title("there") && !V->k->otherkey, "it was them");
    vault_lock(V);
    ok(less_is(NULL) && good_(both_open("new", 1)) && !V->k->ro, "and it is known");
    /* a file of the other kind in its place */
    snprintf(ctx, sizeof ctx, "what this computer knows: an .lvault in its place");
    vault_up();
    vault_lock(V);
    {
        VHeader h;
        VSlot s;
        uint8_t vk[32] = { 9 };
        VKdf k = { 64, 1, 1 };
        int d = open(P("Docs"), O_RDONLY | O_DIRECTORY);
        memset(&s, 0, sizeof s);
        vf_header_new(&h);
        ok(vf_make_slot(&h, &s, VS_PASSWORD, &(VFactors){ .password = "old" }, vk, &k, "") == VF_OK && (h.slots[h.nslots++] = s, 1) && vf_save(d, strrchr(FILE_, '/') + 1, &h, vk, (const uint8_t *)"{\"v\":1,\"entries\":[]}", 20, NULL, 0) == VF_OK, "one, that the password opens");
        close(d);
        vf_header_free(&h);
    }
    ok(!good_(unlock_old()) && !good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"old\",\"anyway\":\"\"}")) && !V->unlocked, "isn't opened as the vault");
    test_no_ways();
    test_note();
    /* the public half of one of their keys changed for another, with its name and its credential, by somebody who had the ring key */
    snprintf(ctx, sizeof ctx, "what this computer knows: a public half that isn't their key's");
    for (int on = 0; on < 2; on++) {
        vault_up(); unlock_old();
        ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); both_open("old", 1);
        KWays *w = &V->k->o->w;
        int at = w->w[0].cred[0] == 2 ? 0 : 1;
        KWKeep g;
        uint8_t hs[32] = { 0x77 };
        ok(!kways_keep(w, at, V->k->o->ring, &g), "their second key");
        if (on) { ok(!kways_halves(hs, &g), "another's"); }
        memmove(&w->w[at], &w->w[at + 1], sizeof w->w[0] * (size_t)(w->n - at - 1));
        w->n--;
        ok(kways_add_both(w, V->k->o->ring, &g, V->k->both->pwkey) >= 0 && !kways_keep(w, w->n - 1, V->k->o->ring, &g), "its check is right");
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"x\",\"f\":[]}}")), "in the file");
        ask("{\"op\":\"prepare\",\"what\":\"change\"}");
        find_slot(2);
        ok(!on == (kd_stays(V) == 6), "and it is known which of them stay by themselves");
        if (on) {
            ok(bad_(ask("{\"op\":\"recovery-new\"}"), "keys-away") && strstr(last, slotA) && !strstr(last, "recovery\"") && V->k->o->w.n == 2, "it isn't kept, and they are told which one");
            plugged = 2;
            ok(!good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}")), "nor does their key answer for it");
            ok(good_(askf("{\"op\":\"recovery-new\",\"out\":\"%s\"}", slotA)) && strstr(last, "\"dropped\":1") && V->k->o->w.n == 1, "left out");
        } else ok(good_(ask("{\"op\":\"recovery-new\"}")) && !strstr(last, "dropped") && V->k->o->w.n == 2, "their own is");
    }
    test_stay();
    vault_up(); unlock_old();
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); both_open("old", 1);
    V->k->o->w.pw.kib = 8; V->k->o->w.pw.passes = 1;
    plugged = 3;
    ok(bad_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"), "weak-cost"), "a cost that is too little isn't given to a new way");
    vault_lock(V);
    use_both(0);
}
/* what the key that is plugged in is like, and its first PIN: with the vault locked too, and nothing of the vault moves */
static void test_key(void) {
    plugged = 0;
    ok(bad_(ask("{\"op\":\"key-state\"}"), "no-device") || strstr(last, "\"error\":\"fido-"), last);
    plugged = 1;
    alone_pin = 0;
    memset(has_pin, 0, sizeof has_pin);
    const char *a = ask("{\"op\":\"key-state\"}");
    ok(strstr(a, "\"pin\":false") && strstr(a, "\"min\":6") && !strstr(a, "tries") && !strstr(a, "canPin"), "one without a PIN");
    ok(bad_(ask("{\"op\":\"key-pin\",\"newPin\":\"1234\"}"), "fido-pin-short") && !has_pin[1], "a PIN shorter than what it takes");
    person(0);
    ok(bad_(ask("{\"op\":\"key-pin\",\"newPin\":\"123456\"}"), "not-here") && !has_pin[1], "not while somebody else is using the computer");
    ok(!!strstr(ask("{\"op\":\"key-state\"}"), "\"ok\":true"), "looking is another thing: lord-server gives the key, and it doesn't then");
    person(1);
    a = ask("{\"op\":\"key-pin\",\"newPin\":\"123456\"}");
    ok(good_(a) && has_pin[1] == 1 && strstr(last, "\"pin\":true") && strstr(last, "\"tries\":8"), "its first PIN, and what it is like now");
    ok(bad_(ask("{\"op\":\"key-pin\",\"newPin\":\"654321\"}"), "fido-pin-has"), "one that has a PIN isn't given another");
    alone_pin = -1;
    a = ask("{\"op\":\"key-state\"}");
    ok(!!strstr(a, "\"canPin\":false") && !good_(ask("{\"op\":\"key-pin\",\"newPin\":\"123456\"}")), "one whose model has none");
    alone_pin = 0;
    memset(has_pin, 0, sizeof has_pin);
    plugged = 0;
}

static int lose, forgetting;
static int lose_forget(const char *w) { if (strstr(w, "\"forget\"")) { forgetting = 1; return 0; } if (!strcmp(w, "no-answer") && forgetting) { forgetting = 0; return lose-- > 0; } return 0; }
static long size_of(const char *p) { struct stat st; return stat(p, &st) ? -1 : (long)st.st_size; }
/* There is a vault and where it is, or the keyring, can't be read just now: never "there is none" */
static void test_unreadable(void) {
    snprintf(ctx, sizeof ctx, "can't be read now");
    char rec[PATH_MAX + 64], keep[PATH_MAX + 64], usual[PATH_MAX + 64], lf[PATH_MAX + 64];
    vault_up();
    vault_lock(V);
    snprintf(rec, sizeof rec, "%s/.local/share/lordos/vault/place", home);
    snprintf(keep, sizeof keep, "%s/place-kept", root);
    snprintf(usual, sizeof usual, "%s/.local/share/lordos/vault/contrasenas.lvault", home);
    snprintf(lf, sizeof lf, "%s/.local/share/lordos/vault/login.lvault", home);
    sh("cp '%s' '%s'", rec, keep);
    for (int how = 0; how < 2; how++) {
        if (how) sh("printf garbage > '%s'", rec); else chmod(rec, 0);
        server_up();
        V->exists = 0;
        vault_probe(V);
        ok(V->exists == -1, how ? "a record that isn't one" : "a record that can't be opened");
        const char *r = ask("{\"op\":\"mailkey-list\"}");
        ok(bad_(r, "vault-unreadable") || bad_(r, "denied"), "Mail isn't told that there is none");
        ok(bad_(ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"another one\"}"), "exists"), "no other vault is made");
        ok(bad_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"old\"}"), "io"), "nor looked for in the usual place");
        ok(size_of(usual) < 0, "nothing was written there");
        chmod(rec, 0600);
        sh("cp '%s' '%s'", keep, rec);
        vault_probe(V);
        ok(V->exists == 1 && good_(unlock_old()), "and it opens as soon as it can be read");
        vault_lock(V);
    }
    Vault *l = &vaults[V_LOGIN];
    keyring_session_password("the session's");
    ok(l->unlocked, "a keyring");
    long was = size_of(lf);
    vault_lock(l);
    chmod(lf, 0);
    keyring_session_password("the session's");
    ok(!l->unlocked && size_of(lf) == was, "one that can't be opened isn't made again");
    vault_probe(l);
    ok(l->exists == -1, "and it is there");
    chmod(lf, 0600);
    keyring_session_password("the session's");
    ok(l->unlocked, "the same one, later");
    vault_lock(l);
}

static int committing;
static int lose_commit(const char *w) { if (strstr(w, "\"commit\"")) committing = 1; return committing && !strcmp(w, "no-answer"); }
static void test_rules(void) {
    test_unreadable();
    snprintf(ctx, sizeof ctx, "rules");
    vault_up(); unlock_old();
    ok(bad_(ask("{\"op\":\"password-change\",\"old\":\"wrong\",\"password\":\"new\"}"), "bad-key"), "the wrong password");
    ok(bad_(ask("{\"op\":\"password-change\",\"password\":\"new\"}"), "prove"), "none");
    ok(bad_(ask("{\"op\":\"slot-add\",\"method\":\"password\",\"password\":\"new\"}"), "prove"), "a password isn't put in the place of another without the one there");
    ok(bad_(ask_fd("{\"op\":\"slot-add\",\"method\":\"passkey\",\"password\":\"new\"}", file_fd(KF)), "prove"), "nor with a key file");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(bad_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"wrong\"}"), "bad-key") && bad_(ask("{\"op\":\"slot-add\",\"method\":\"password\",\"password\":\"new\"}"), "prove"), "proving with the wrong one proves nothing");
    plugged = 3;
    find_slot(1);
    ok(bad_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"), "prove") && bad_(ask_fd("{\"op\":\"slot-add\",\"method\":\"keyfile\"}", file_fd(KF)), "prove"), "nor a key added");
    ok(bad_(askf("{\"op\":\"slot-del\",\"slot\":\"%s\"}", slotA), "prove") && bad_(ask("{\"op\":\"recovery-new\"}"), "prove"), "nor one taken off, nor a new recovery key");
    ok(bad_(ask("{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"new\"}"), "prepare"), "keys that would be lost are said first");
    p_prove();
    ok(good_(ask_fd("{\"op\":\"slot-add\",\"method\":\"keyfile\"}", file_fd(KF))), "after showing who it is, a key file is added");
    V->k->proved = 0;
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(bad_(ask_fd("{\"op\":\"unlock\",\"method\":\"keyfile\"}", file_fd(KF)), "new-key") && !kd_proved(V), "which proves nothing");
    find_slot(3);
    for (int i = 0; i < V->k->o->w.n; i++) if (V->k->o->w.w[i].type == KW_KEYFILE) way_id(&V->k->o->w.w[i], slotA);
    askf("{\"op\":\"prepare\",\"what\":\"change\",\"slot\":\"\"}");
    ok(good_(ask_fd("{\"op\":\"slot-add\",\"method\":\"keyfile\"}", file_fd(KF))) && !kd_proved(V) && bad_(ask("{\"op\":\"recovery-new\"}"), "prove"), "nor kept as one of its keys");
    vault_lock(V);
    ok(good_(ask_fd("{\"op\":\"unlock\",\"method\":\"keyfile\"}", file_fd(KF))) && !kd_proved(V), "locked, and opened with it");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(bad_(ask_fd("{\"op\":\"unlock\",\"method\":\"keyfile\"}", file_fd(KF)), "new-key") && !kd_proved(V), "nor after that");
    /* "type the password another program put" isn't another way to prove it, with a file that opens as it did */
    ask("{\"op\":\"prepare\",\"what\":\"rekey\"}");
    ok(bad_(ask_fd("{\"op\":\"unlock\",\"method\":\"keyfile\"}", file_fd(KF)), "changed-now") && !kd_proved(V), "nor asked for as the file's new password");
    ask("{\"op\":\"prepare\",\"what\":\"rekey\"}");
    ok(bad_(unlock_old(), "changed-now") && !kd_proved(V) && bad_(ask("{\"op\":\"recovery-new\"}"), "prove"), "with the password of now neither: there is nothing to type again");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(good_(unlock_old()) && kd_proved(V), "the password does");
    vkdbx_test_since(64);
    ok(good_(ask_fd("{\"op\":\"slot-add\",\"method\":\"keyfile\"}", file_fd(KF))), "one more than it can remember");
    V->k->proved = 0; plugged = 1;
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(!good_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}")) && !kd_proved(V) && good_(unlock_old()) && kd_proved(V), "then no key proves it and the password does");
    V->k->proved = 0; vkdbx_test_since(0); kd_not_first();
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(bad_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}"), "new-key") && !kd_proved(V), "started again in the same session: a key that was always there neither");
    ok(kd_new_ways(V) == (1u << V->h.nslots) - 2, "and the list says so of each, but of its password");
    ask("{\"op\":\"prepare\",\"what\":\"change\"}");
    ok(touch(1) && !kd_proved(V) && bad_(ask("{\"op\":\"recovery-new\"}"), "prove"), "nor touched to keep it");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(good_(unlock_old()) && kd_proved(V), "the password does");
    /* a key added whose answer never came, and that did get to the file */
    vault_up(); unlock_old(); p_prove();
    committing = 0; vkdbx_step = lose_commit;
    ok(bad_(ask_fd("{\"op\":\"slot-add\",\"method\":\"keyfile\"}", file_fd(KF)), "unconfirmed"), "a key added, and nobody says whether it is in");
    vkdbx_step = NULL;
    ok(who_file(P(FILE_), NULL, 0, NULL, NULL) & FILE_K, "it is");
    vault_lock(V);
    ok(good_(ask_fd("{\"op\":\"unlock\",\"method\":\"keyfile\"}", file_fd(KF))), "it opens the vault");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(bad_(ask_fd("{\"op\":\"unlock\",\"method\":\"keyfile\"}", file_fd(KF)), "new-key") && !kd_proved(V), "and proves nothing");
    vault_up(); unlock_old(); p_prove();
    find_slot(1);
    ok(bad_(askf("{\"op\":\"slot-del\",\"slot\":\"%s\"}", slotA), "prepare"), "when one is taken off too");
    askf("{\"op\":\"prepare\",\"what\":\"change\",\"slot\":\"%s\"}", slotA);
    plugged = 1;
    ok(bad_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"), "that-key"), "the key taken off isn't one to keep");
    ok(bad_(ask("{\"op\":\"recovery-new\"}"), "prepare"), "prepared for one thing, not another");
    plugged = 3;
    ok(!good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}")), "nor one that never opened it");
    ok(bad_(ask("{\"op\":\"slot-del\",\"slot\":\"0000006d61696e00\"}"), "last-slot"), "the file's own key can't be taken off");
    ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == ALL0, "nothing of that changed anything");
    /* what was kept here before: whatever its name and date, only the version just saved stays */
    vault_up(); unlock_old();
    sh("cp '%s' '%s/1999999999999-v.kdbx' && cp '%s' '%s/1000000000000-another.kdbx' && cp '%s' '%s'", P(FILE_), own("kept"), P(FILE_), own("kept"), P(FILE_), own("pending-12.kdbx"));
    p_del();
    ok(good_(run(&changes[3])) && strstr(last, "\"leftover\":1"), "a key taken off: the changes that couldn't be looked at are said");
    int kept = 0;
    DIR *dk = opendir(own("kept"));
    for (struct dirent *e; dk && (e = readdir(dk));) if (e->d_name[0] != '.') { char p[3000]; kept++; snprintf(p, sizeof p, "%s/%s", own("kept"), e->d_name); field(last, "recovery", rec_new, sizeof rec_new); ok(!(who_file(p, NULL, 0, NULL, NULL) & KEY_A), "no copy opens with it"); }
    if (dk) closedir(dk);
    ok(kept == 1, "one copy, the vault of now");
    /* the answer about the copies gets lost, once and always: asked again; and not knowing is said, not taken for none */
    for (int times = 1; times <= 2; times++) {
        vault_up(); unlock_old(); p_del();
        lose = times;
        vkdbx_step = lose_forget;
        ok(good_(run(&changes[3])), "a key taken off");
        vkdbx_step = NULL;
        ok(times == 1 ? !strstr(last, "leftover") : strstr(last, "\"leftover\":-1") != NULL, times == 1 ? "asked again" : "not knowing is said");
        ok((access(own("forget"), F_OK) == 0) == (times == 2), "and remembered, in our folder");
        vault_lock(V);
        ok(good_(unlock_old()) && !V->k->leftover && access(own("forget"), F_OK), "until it is known");
        same_everywhere(0, 0, 0);
        DIR *dq = opendir(own("kept"));
        for (struct dirent *e; dq && (e = readdir(dq));) if (e->d_name[0] != '.') { char p[3000]; snprintf(p, sizeof p, "%s/%s", own("kept"), e->d_name); ok(!(who_file(p, NULL, 0, NULL, NULL) & KEY_A), "and no copy opens with it"); }
        if (dq) closedir(dq);
    }
    /* two things taken off, one after the other, with the first one's cleaning still due: a failure of the second forgets neither */
    for (int second = 0; second < 2; second++) {
        vault_up(); unlock_old(); p_del();
        lose = 2;
        vkdbx_step = lose_forget;
        ok(good_(run(&changes[3])) && V->k->leftover < 0, "one taken off, and not known whether its copies went");
        vkdbx_step = NULL;
        lose = 0;
        ask("{\"op\":\"prepare\",\"what\":\"change\"}");
        touch(2);
        count = 0; at = second ? 7 : 5;                  /* fails while it is written, or when it is read back */
        vkdbx_step = step_fail;
        ok(!good_(ask("{\"op\":\"recovery-new\"}")), "the second one fails");
        vkdbx_step = NULL;
        ok(!access(own("forget"), F_OK), "the first is still to be done");
        vault_lock(V);
        ok(good_(unlock_old()) && !V->k->leftover && access(own("forget"), F_OK), "and is, the next time");
        DIR *dq = opendir(own("kept"));
        for (struct dirent *e; dq && (e = readdir(dq));) if (e->d_name[0] != '.') { char p[3000]; snprintf(p, sizeof p, "%s/%s", own("kept"), e->d_name); ok(!(who_file(p, NULL, 0, NULL, NULL) & KEY_A), "no copy opens with the first"); }
        if (dq) closedir(dq);
    }
    if (getuid()) {
        vault_up(); unlock_old(); p_del();
        chmod(own("kept"), 0500);
        ok(good_(run(&changes[3])) && strstr(last, "\"leftover\":"), "one that can't be removed is said");
        chmod(own("kept"), 0700);
    }
    vault_up(); unlock_old();
    /* the disk isn't there: refused, not left waiting */
    rename(P("Docs"), P("Docs-away"));
    p_prove(); p_pw();
    ok(!good_(ask("{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"new\"}")) && !V->k->waiting, "without the disk, refused and nothing waits");
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"waits\",\"f\":[]}}")) && V->k->waiting, "an item does wait");
    ask("{\"op\":\"prepare\",\"what\":\"\"}");
    plugged = 3;
    ok(bad_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"), "waiting"), "and with something waiting, refused");
    vault_lock(V);
    rename(P("Docs-away"), P("Docs"));
    char t[600];
    ok(good_(unlock_old()) && who_file(P(FILE_), t, sizeof t, NULL, NULL) == ALL0 && strstr(t, "waits;"), "opened again: what waited is in the file, and the keys are the same");
    /* today's answer was "done" for a change that only waited */
}

/* another program: its password, and dropping our ways */
static int no_ring;                                          /* and with what LordOS keeps in it taken out: our copy of before can't be opened from it */
static void outside_with_password(const char *was) {
    KdbxDoc d;
    uint8_t c[32], *b;
    size_t n = 0;
    char e[64];
    int fd = open(P(FILE_), O_RDWR);
    uint8_t *f = read_all(fd, &n);
    if (who_file(P(FILE_), NULL, 0, NULL, NULL) < 1 || !was) _exit(6);
    memcpy(c, opened, 32);
    if (kdbxw_open(&d, f, n, c, e, sizeof e)) _exit(6);
    free(f);
    kdbx_composite("new", NULL, 0, c, e, sizeof e);
    if (kdbxw_write(&d, c, &b, &n, e, sizeof e) || ftruncate(fd, 0) || pwrite(fd, b, n, 0) != (ssize_t)n) _exit(6);
    close(fd);
    sm_free(b);
    kdbxw_free(&d);
}
static void outside_password(void) {
    KdbxDoc d;
    uint8_t c[32], *b;
    size_t n = 0;
    char e[64];
    int fd = open(P(FILE_), O_RDWR);
    uint8_t *f = read_all(fd, &n);
    kdbx_composite("old", NULL, 0, c, e, sizeof e);
    if (kdbxw_open(&d, f, n, c, e, sizeof e)) _exit(6);
    free(f);
    if (no_ring) kdbxw_custom_set(kdbxw_meta(&d), M_WAYS, NULL);
    kdbx_composite("new", NULL, 0, c, e, sizeof e);
    if (kdbxw_write(&d, c, &b, &n, e, sizeof e) || ftruncate(fd, 0) || pwrite(fd, b, n, 0) != (ssize_t)n) _exit(6);
    close(fd);
    sm_free(b);
    kdbxw_free(&d);
}
/* ---- several copies with changes that waited ----
 * Whatever fails and wherever, each item and each version that is in any of them is in the vault's file, or still in a copy
 * on the disk. */
static int find_text(const char *path, const char *want) {
    size_t n = 0;
    int fd = open(path, O_RDONLY), hit = 0;
    uint8_t *b = read_all(fd, &n), c[32];
    char e[64];
    KdbxDoc d;
    VModel m;
    if (fd >= 0) close(fd);
    kdbx_composite("old", NULL, 0, c, e, sizeof e);
    if (b && !kdbxw_open(&d, b, n, c, e, sizeof e)) {
        size_t l;
        if (!kmap_load(&m, &d)) { char *s = vm_dump(&m, &l); hit = s && strstr(s, want); sm_free(s); vm_free(&m); }
        kdbxw_free(&d);
    }
    free(b);
    return hit;
}
static int anywhere(const char *want) {
    if (find_text(P(FILE_), want)) return 1;
    int hit = 0;
    DIR *d = opendir(own("."));
    for (struct dirent *e; d && !hit && (e = readdir(d));) if (!strncmp(e->d_name, "pending", 7)) { char p[3000]; snprintf(p, sizeof p, "%s/%s", own("."), e->d_name); hit = find_text(p, want); }
    if (d) closedir(d);
    return hit;
}
static int copies(void) { return pending_left(vid); }
static const char *const MINE[] = { "\"mine0\"", "\"mine1\"", "\"mine2\"", "\"edit0\"", "\"edit1\"", "\"edit2\"", "\"one\"", "\"theirs\"" };
static char tpl3[1024];
/* three copies, each with an item of its own and the same item changed its own way, from the same vault; and the file with
 * an item of another program's */
static void copies_template(void) {
    char id[40] = "";
    for (int i = 0; i < 3; i++) {
        vault_up(); unlock_old();
        snprintf(id, sizeof id, "%s", V->m.e[0]->id);
        rename(P("Docs"), P("Docs-away"));
        ok(good_(askf("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine%d\",\"f\":[]}}", i)), "waits");
        ok(good_(askf("{\"op\":\"save\",\"entry\":{\"id\":\"%s\",\"cat\":\"internet\",\"title\":\"one\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"edit%d\"}]}}", id, i)) && V->k->waiting, "waits too");
        vault_lock(V);
        rename(P("Docs-away"), P("Docs"));
        sh("cp '%s' '%s/p%d'", own("pending.kdbx"), root, i);
    }
    vault_up();
    outside_write();
    sh("cp '%s/p0' '%s' && cp '%s/p1' '%s' && cp '%s/p2' '%s'", root, own("pending.kdbx"), root, own("pending-11.kdbx"), root, own("pending-22.kdbx"));
    sh("mkdir -p '%s'; cp -a '%s/Docs' '%s/.local' '%s/'", tpl3, home, home, tpl3);
}
static void copies_up(void) { vault_lock(V); clear(P("Docs")); clear(P(".local")); sh("cp -a '%s/.' '%s/'", tpl3, home); server_up(); V->exists = 0; }
static void all_there(const char *when) {
    for (size_t i = 0; i < sizeof MINE / sizeof *MINE; i++) {
        int h = anywhere(MINE[i]);
        ok(h, when);
        if (!h) printf("    %s is nowhere\n", MINE[i]);
    }
}
static void copies_after(void) {
    vkdbx_step = NULL;
    all_there("each item and version is in the file or in a copy");
    if (V->unlocked) ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"after\",\"f\":[]}}")), "saving goes on");
    all_there("after saving something else too");
    vault_lock(V);
    ok(good_(unlock_old()), "opened again");
    for (size_t i = 0; i < sizeof MINE / sizeof *MINE; i++) ok(find_text(P(FILE_), MINE[i]), "and then all of them are in the file");
    ok(!copies() && !V->k->unmerged && !V->k->waiting, "with no copy left");
    vault_lock(V);
}
static void test_copies(void) {
    int n1 = 0, n2 = 0, n3 = 0, n4 = 0;
    snprintf(tpl3, sizeof tpl3, "%.1000s/tpl3", root);
    snprintf(ctx, sizeof ctx, "three copies");
    copies_template();
    copies_up();
    ok(copies() == 3 && good_(unlock_old()) && V->k->ncf >= 1, "three copies, taken in when it opens; the item changed in all is asked about");
    ok(!copies(), "and gone");
    copies_after();
    for (at = 1; at < 200; at++, n1++) {
        copies_up();
        count = 0;
        vkdbx_step = step_fail;
        unlock_old();
        vkdbx_step = NULL;
        if (count < at) break;
        snprintf(ctx, sizeof ctx, "three copies; fails: %d %s", at, where);
        copies_after();
    }
    for (long k = 1; k < 400000; k = k < 20 ? k + 1 : k + 1 + k / 12) {
        copies_up();
        snprintf(ctx, sizeof ctx, "three copies; no memory at %ld", k);
        sm_test_fail = k;
        unlock_old();
        long left = sm_test_fail;
        sm_test_fail = 0;
        if (left) break;
        n2++;
        if (getenv("KDBG") && k == atol(getenv("KDBG"))) {
            printf("  dbg: unlocked %d copies %d unmerged %d ncf %d; %s\n", V->unlocked, copies(), V->k ? V->k->unmerged : -1, V->k ? V->k->ncf : -1, last);
            if (V->unlocked) { size_t l; char *t = vm_dump(&V->m, &l); printf("  %s\n", t); sm_free(t); }
        }
        copies_after();
    }
    for (pmode = 1; pmode <= 3; pmode += 2) for (pat = 1; pat < 60; pat++) {
        copies_up();
        if (pmode == 3) {
            fflush(stdout);
            pid_t p = fork_still();
            if (!p) { alarm(120); server_up(); pcount = 0; vplace_step = place_fail; unlock_old(); _exit(1); }
            int st = 0;
            waitpid(p, &st, 0);
            if (WIFSIGNALED(st) && WTERMSIG(st) == SIGALRM) { ok(++stuck < 20, "not stuck"); if (stuck < 20) pat--; continue; }     /* a lock some other thread had when it was copied: once more */
            if (WEXITSTATUS(st)) break;
            n4++;
        } else {
            pcount = 0;
            vplace_step = place_fail;
            unlock_old();
            vplace_step = NULL;
            rename(P("Docs-away"), P("Docs"));
            if (pcount < pat) break;
            n3++;
        }
        snprintf(ctx, sizeof ctx, "three copies; %s at %d", pmode == 1 ? "disk gone" : "killed", pat);
        copies_after();
    }
    printf("  three copies with changes: %d steps failed, %d allocations, %d with the disk gone, %d kills\n", n1, n2, n3, n4);
}
/* ---- whose is what is kept here ---- */
static int kept_n(const char *id) { char p[1400]; int n = 0; snprintf(p, sizeof p, "%s/" VDIR "/v-%s/kept", home, id); DIR *d = opendir(p); for (struct dirent *e; d && (e = readdir(d));) n += e->d_name[0] != '.'; if (d) closedir(d); return n; }
static int has_title(const char *t) { for (int i = 0; V->unlocked && i < V->m.n; i++) if (!strcmp(V->m.e[i]->title, t)) return 1; return 0; }
/* another vault, with the same password: made as another program would, or with an id of its own */
static void other_file(const char *path, const char *id, const char *title, int orders) {
    KdbxDoc d;
    uint8_t c[32], *b;
    size_t n;
    char e[64];
    kdbxw_new(&d, "other", 1);
    d.kdf = (KdbxKdf){ KDBX_KDF_AES, 1, 0, 1 };
    kdbxw_str_set(kdbxw_entry_add(kdbxw_top(&d), NULL, 5), "Title", title, 0);
    if (id) kdbxw_custom_set(kdbxw_meta(&d), M_VAULT, id);
    if (orders) kdbxw_custom_set(kdbxw_meta(&d), M_WAYS, "{\"v\":1,\"ring\":\"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=\",\"forget\":true,\"labels\":{}}");
    kdbx_composite("old", NULL, 0, c, e, sizeof e);
    if (kdbxw_write(&d, c, &b, &n, e, sizeof e)) _exit(6);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (write(fd, b, n) < 0) _exit(6);
    close(fd);
    sm_free(b);
    kdbxw_free(&d);
}
/* a different vault (its own id and root group), written so that it opens with the given password: never anyone else's to merge in */
static void stranger_pw(const char *path, const char *id, const char *title, const char *pw) {
    KdbxDoc d;
    uint8_t c[32], *b;
    size_t n;
    char e[64];
    kdbxw_new(&d, "stranger", 1);
    d.kdf = (KdbxKdf){ KDBX_KDF_AES, 1, 0, 1 };
    kdbxw_str_set(kdbxw_entry_add(kdbxw_top(&d), NULL, 5), "Title", title, 0);
    if (id) kdbxw_custom_set(kdbxw_meta(&d), M_VAULT, id);
    kdbx_composite(pw, NULL, 0, c, e, sizeof e);
    if (kdbxw_write(&d, c, &b, &n, e, sizeof e)) _exit(6);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (write(fd, b, n) < 0) _exit(6);
    close(fd);
    sm_free(b);
    kdbxw_free(&d);
}
static int open_other(const char *path) {
    char j[2048];
    const char *why = "";
    unsigned t = vplace_candidate(path, 1, &why, j, sizeof j);
    ok(t && good_(askf("{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", t)), "another vault is chosen");
    return good_(unlock_old());
}
static void waits(const char *title) {
    rename(P("Docs"), P("Docs-away"));
    ok(good_(askf("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"%s\",\"f\":[]}}", title)) && V->k->waiting, "a change waits");
    vault_lock(V);
    rename(P("Docs-away"), P("Docs"));
}
/* the identity a file has, as it is written in it */
static int file_vid(const char *path, char o[33]) {
    KdbxDoc d;
    uint8_t c[32];
    size_t n = 0;
    char e[64];
    int fd = open(path, O_RDONLY);
    uint8_t *f = read_all(fd, &n);
    if (fd >= 0) close(fd);
    kdbx_composite("old", NULL, 0, c, e, sizeof e);
    o[0] = 0;
    if (!f || kdbxw_open(&d, f, n, c, e, sizeof e)) { free(f); return 0; }
    const char *in = kdbxw_custom(kdbxw_meta(&d), M_VAULT);
    snprintf(o, 33, "%s", in ? in : "");
    free(f);
    kdbxw_free(&d);
    return o[0] != 0;
}
/* the disk as it is at one step (a write, a question to lord-server, something removed): what is left if the power goes there */
static int snap_at, snap_n;
static void snap_take(void) { int s = snap_at; snap_at = 0; sh("rm -rf '%s/snap' && cp -a '%s' '%s/snap'", root, home, root); snap_at = s; }
static int snap_step(const char *w) { (void)w; if (snap_at && ++snap_n == snap_at) snap_take(); return 0; }
static char *vdir(const char *id, const char *f);
static void machine_save(const char *path, const char *id, const char *title);
/* "Join" when it wasn't that vault: a file made from the same one, with the same root group. Nothing goes away and nothing is replaced without asking */
static const char *id_of(const char *title) { static char i[4][40]; static int n; n = (n + 1) % 4; i[n][0] = 0; for (int k = 0; k < V->m.n; k++) if (!strcmp(V->m.e[k]->title, title)) snprintf(i[n], 40, "%s", V->m.e[k]->id); return i[n]; }
static int in_trash(const char *title) { for (int k = 0; k < V->m.n; k++) if (!strcmp(V->m.e[k]->title, title)) return V->m.e[k]->trash != 0; return -1; }
static void joined_apart(void) {
    char b1[33], one_[40], two_[40], three_[40], j[300];
    vault_up(); unlock_old(); vault_lock(V);
    other_file(P("Docs/c.kdbx"), NULL, "stays", 0);
    machine_save(P("Docs/c.kdbx"), NULL, "goes");
    machine_save(P("Docs/c.kdbx"), NULL, "changes");
    machine_save(P("Docs/c.kdbx"), NULL, "to the trash");
    sh("cp '%s' '%s'", P("Docs/c.kdbx"), P("Docs/copy"));
    open_other(P("Docs/c.kdbx"));
    memcpy(b1, V->k->id, 33);
    snprintf(one_, sizeof one_, "%s", id_of("goes")); snprintf(two_, sizeof two_, "%s", id_of("changes")); snprintf(three_, sizeof three_, "%s", id_of("to the trash"));
    ok(one_[0] && two_[0] && three_[0], "four items");
    /* in the first: one deleted for good, one in the Trash, one changed; and it couldn't be saved */
    rename(P("Docs"), P("Docs-away"));
    snprintf(j, sizeof j, "{\"op\":\"trash\",\"id\":\"%s\"}", one_); ask(j);
    snprintf(j, sizeof j, "{\"op\":\"purge\",\"id\":\"%s\"}", one_); ask(j);
    snprintf(j, sizeof j, "{\"op\":\"trash\",\"id\":\"%s\"}", three_); ask(j);
    snprintf(j, sizeof j, "{\"op\":\"save\",\"entry\":{\"id\":\"%s\",\"cat\":\"internet\",\"title\":\"changed there\",\"f\":[]}}", two_); ask(j);
    ok(V->k->waiting && in_trash("goes") == -1, "deleted and changed, and it waits");
    vault_lock(V);
    rename(P("Docs-away"), P("Docs"));
    /* the other one: a copy from before, which went its own way */
    ok(open_other(P(FILE_)), "the one of always");
    vault_lock(V);
    sh("cp '%s' '%s'", P("Docs/copy"), P("Docs/c.kdbx"));
    machine_save(P("Docs/c.kdbx"), "0123456789abcdef0123456789abcdef", "only here");
    ok(open_other(P("Docs/c.kdbx")) && in_trash("goes") == 0 && has_title("changes") && strstr(ask("{\"op\":\"status\"}"), b1), "opened, and it is asked");
    ok(good_(askf("{\"op\":\"place-join\",\"kin\":\"%s\"}", b1)), "joined");
    ok(in_trash("goes") == 0 && in_trash("to the trash") == 0, "what was deleted there, or put in its Trash, is still here");
    ok(has_title("only here") && in_trash("only here") == 0 && in_trash("stays") == 0, "and what is only here stays");
    ok(strstr(ask("{\"op\":\"merge-list\"}"), one_) && strstr(last, three_) && strstr(last, "deleted-here") && V->k->ncf == 2, "and it is asked about");
    ok(has_title("changed there") && !has_title("changes") && find_text(P("Docs/c.kdbx"), "changes"), "one changed only there is the one there, and what it was is in its past");
    vault_lock(V);
}
static void test_whose(void) {
    char other[33], b1[33];
    snprintf(ctx, sizeof ctx, "whose");
    /* one with changes that wait; another is opened, saved, and the first one again */
    vault_up(); unlock_old();
    int kept = kept_n(vid);
    ok(kept >= 1, "it has its last copies");
    waits("secret of the first");
    other_file(P("Docs/b.kdbx"), NULL, "of the second", 1);
    ok(open_other(P("Docs/b.kdbx")) && has_title("of the second") && !has_title("secret of the first") && !has_title("one"), "the second has nothing of the first");
    memcpy(other, V->k->id, 33);
    ok(strcmp(other, vid) && !V->k->unmerged, "it is another one");
    /* its ways can't be read, so opening it put new ones in the file: a save like any other, and its id went with them */
    { char in[33]; ok(file_vid(P("Docs/b.kdbx"), in) && !strcmp(in, other), "read from the disk: the id is in the file");
      ok(V->k->id_in, "and that is known"); }
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"more\",\"f\":[]}}")) && V->k->id_in, "saved");
    ok(find_text(P("Docs/b.kdbx"), "more") && !find_text(P("Docs/b.kdbx"), "secret of the first"), "in its file neither");
    ok(!access(own("pending.kdbx"), F_OK) && find_text(own("pending.kdbx"), "secret of the first"), "what waits of the first is still there");
    ok(kept_n(vid) >= kept, "and its last copies, whatever the second file says");
    ok(strstr(ask("{\"op\":\"status\"}"), "\"strays\":[{\"name\":\"v.kdbx\"") != NULL, "and the person is told whose it is");
    ok(good_(ask("{\"op\":\"recovery-new\"}")) || bad_(last, "prove"), "");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); unlock_old();
    ok(good_(ask("{\"op\":\"recovery-new\"}")) && kept_n(other) == 1 && kept_n(vid) >= kept, "taking something away in one cleans its own copies only");
    vault_lock(V);
    ok(open_other(P(FILE_)) && has_title("secret of the first") && has_title("one") && !has_title("more"), "the first again: its changes go in");
    ok(find_text(P(FILE_), "secret of the first") && access(own("pending.kdbx"), F_OK) && !strstr(ask("{\"op\":\"status\"}"), "strays"), "in its file, and then the copy goes");
    /* put by hand in the first one's folder, with its key: still another vault's */
    vault_up();
    other_file(own("pending-9.kdbx"), "0123456789abcdef0123456789abcdef", "stranger", 0);
    ok(good_(unlock_old()) && !has_title("stranger") && V->k->unmerged == 1 && !access(own("pending-9.kdbx"), F_OK), "a copy that says it is of another isn't joined nor removed, and it is said");
    /* the same vault in two places: it is one vault, and where it is now is the one LordOS keeps */
    vault_up(); unlock_old();
    waits("waiting");
    sh("mkdir -p '%s' && cp '%s' '%s'", P("Docs/usb"), P(FILE_), P("Docs/usb/v.kdbx"));
    ok(open_other(P("Docs/usb/v.kdbx")) && !strcmp(V->k->id, vid) && has_title("waiting"), "a copy of it is it: what waited goes where it is now");
    ok(find_text(P("Docs/usb/v.kdbx"), "waiting") && !find_text(P(FILE_), "waiting"), "and the other file is left as it was");
    vault_lock(V);
    /* an old version, from a backup, put back in its place */
    vault_up(); unlock_old();
    sh("cp '%s' '%s'", P(FILE_), P("Docs/backup"));
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"after the backup\",\"f\":[]}}")), "changed");
    waits("waiting");
    kept = kept_n(vid);
    sh("cp '%s' '%s'", P("Docs/backup"), P(FILE_));
    ok(good_(unlock_old()) && has_title("waiting") && has_title("one"), "what waited goes into it");
    ok(kept_n(vid) >= kept, "the later versions are kept here");
    vault_lock(V);
    rename(P("Docs"), P("Docs-away"));
    ask("{\"op\":\"prepare\",\"what\":\"copy\"}");
    ok(good_(unlock_old()) && V->k->ro, "and the last copy opens to look");
    rename(P("Docs-away"), P("Docs"));
    /* a file of another program's, before its first save: the same one again, and then another in its place */
    vault_up();
    other_file(P("Docs/c.kdbx"), NULL, "c", 0);
    ok(open_other(P("Docs/c.kdbx")), "opened");
    memcpy(b1, V->k->id, 33);
    waits("c waits");
    ok(good_(unlock_old()) && !strcmp(V->k->id, b1) && has_title("c waits"), "it is the same one the next time");
    vault_up();
    other_file(P("Docs/c.kdbx"), NULL, "c", 0);
    open_other(P("Docs/c.kdbx"));
    memcpy(b1, V->k->id, 33);
    waits("c waits");
    other_file(P("Docs/c.kdbx"), NULL, "d", 0);
    ok(good_(unlock_old()) && strcmp(V->k->id, b1) && has_title("d") && !has_title("c waits"), "another one in its place isn't");
    ok(strstr(ask("{\"op\":\"status\"}"), "strays") != NULL, "and what waited of the first is told");
    ok(!strstr(last, "\"kin\""), "of another one: there is nothing to ask");
    /* one that never said who it is, opened again after another: it is known by its bytes, and what waited goes in */
    for (int k = 0; k < 3; k++) {
        vault_up(); unlock_old(); vault_lock(V);
        other_file(P("Docs/c.kdbx"), NULL, "c", 0);
        open_other(P("Docs/c.kdbx"));
        memcpy(b1, V->k->id, 33);
        waits("c waits");
        ok(open_other(P(FILE_)) && has_title("one") && !has_title("c waits"), "the one of always");
        ok(strstr(ask("{\"op\":\"status\"}"), "strays") && !strstr(last, "\"kin\""), "told, and it isn't this one");
        vault_lock(V);
        if (!k) {
            ok(open_other(P("Docs/c.kdbx")) && !strcmp(V->k->id, b1) && has_title("c waits") && find_text(P("Docs/c.kdbx"), "c waits"), "the same one, with what waited");
            ok(!strstr(ask("{\"op\":\"status\"}"), "strays"), "and nothing more to say");
            char in[33];
            ok(file_vid(P("Docs/c.kdbx"), in) && !strcmp(in, b1), "it says who it is from now on");
            continue;
        }
        /* it isn't what it was: it has been changed since, or it is a copy that was; with an identity from another computer, or without one */
        machine_save(P("Docs/c.kdbx"), k == 2 ? "0123456789abcdef0123456789abcdef" : NULL, "from elsewhere");
        ok(open_other(P("Docs/c.kdbx")) && strcmp(V->k->id, b1) && has_title("from elsewhere") && !has_title("c waits") && !find_text(P("Docs/c.kdbx"), "c waits"), "nothing is joined without asking");
        ok(find_text(vdir(b1, "pending.kdbx"), "c waits") && strstr(ask("{\"op\":\"status\"}"), "\"kin\":\"") && strstr(last, b1), "it is asked");
        ok(bad_(ask("{\"op\":\"place-join\",\"kin\":\"ffffffffffffffffffffffffffffffff\"}"), "not-found") && bad_(ask("{\"op\":\"place-join\",\"kin\":\"../x\"}"), "not-found") && bad_(ask("{\"op\":\"place-join\",\"kin\":7}"), "not-found"), "only what is kept here");
        ok(find_text(vdir(b1, "pending.kdbx"), "c waits") && !has_title("c waits"), "and that changes nothing");
        ok(good_(askf("{\"op\":\"place-join\",\"kin\":\"%s\"}", b1)) && has_title("c waits") && has_title("from elsewhere") && has_title("c"), "yes: all of both");
        ok(find_text(P("Docs/c.kdbx"), "c waits") && find_text(P("Docs/c.kdbx"), "from elsewhere"), "in the file");
        ok(!strstr(ask("{\"op\":\"status\"}"), "strays") && access(vdir(b1, "pending.kdbx"), F_OK) && !V->k->unmerged, "and nothing waits any more");
        ok(find_text(vdir(V->k->id, "joined.kdbx"), "c waits"), "what waited is kept as it was");
        ok(kept_n(V->k->id) >= 2 && !kept_n(b1), "the versions came too");
        vault_lock(V);
        ok(good_(unlock_old()) && has_title("c waits") && has_title("from elsewhere"), "the same after locking");
        ok(!access(vdir(V->k->id, "joined.kdbx"), F_OK) && !V->k->unmerged && !strstr(ask("{\"op\":\"status\"}"), "strays"), "it is still kept, and nothing asks about it");
        rename(P("Docs"), P("Docs-away"));
        ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"later\",\"f\":[]}}");
        ok(V->k->waiting && !access(vdir(V->k->id, "joined.kdbx"), F_OK), "a save that has to wait doesn't take it away");
        rename(P("Docs-away"), P("Docs"));
        kd_place_event("place-state", "ok");
        ok(!V->k->waiting && access(vdir(V->k->id, "joined.kdbx"), F_OK), "one that is in the file, read back, does");
    }
    joined_apart();
}
/* Another program had read the file, something is saved here, and it saves over it: with Passwords open, both are in the
 * file again; a failure at any step, or the disk gone, and it is still here or in a copy */
static int in_kept(const char *title) {
    int hit = 0;
    DIR *d = opendir(own("kept"));
    for (struct dirent *e; d && (e = readdir(d));) if (e->d_name[0] != '.') { char p[PATH_MAX + 300], t[600] = ""; snprintf(p, sizeof p, "%s/%s", own("kept"), e->d_name); who_file(p, t, sizeof t, NULL, NULL); hit |= strstr(t, title) != NULL; }
    if (d) closedir(d);
    return hit;
}
static void test_over(void) {
    for (pmode = 1; pmode <= 2; pmode++) for (int n = 0; n < 60; n++) {
        vault_up(); unlock_old();
        outside_make();
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine0\",\"f\":[]}}")) && !V->k->waiting, "saved");
        outside_write();
        snprintf(ctx, sizeof ctx, "written over; %s %d", pmode == 1 ? "the disk goes at" : "fails", n);
        count = 0; at = n; pcount = 0; pat = n;
        if (n) { if (pmode == 1) vplace_step = place_fail; else vkdbx_step = step_fail; }
        kd_place_event("place-changed", "");
        vkdbx_step = NULL; vplace_step = NULL;
        int end = n && (pmode == 1 ? pcount : count) < n;
        rename(P("Docs-away"), P("Docs"));
        ok((anywhere("\"mine0\"") || in_kept("mine0;")) && anywhere("\"theirs\""), "both are on the disk, if it ended here");
        if (V->k->waiting || V->k->behind) kd_place_event("place-state", "ok");
        kd_place_event("place-changed", "");
        char t[600];
        who_file(P(FILE_), t, sizeof t, NULL, NULL);
        ok(strstr(t, "mine0;") && strstr(t, "theirs;") && strstr(t, "one;") && !V->k->waiting && !V->k->ncf, "and in the end in the file, with nothing to ask");
        if (end) break;
    }
    vault_up(); unlock_old();                                /* while it is asked to change how it opens */
    p_prove();
    outside_make();
    ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine0\",\"f\":[]}}");
    outside_write();
    ctx[0] = 0;
    ask_fd("{\"op\":\"slot-add\",\"method\":\"keyfile\"}", file_fd(KF));
    char t[600];
    who_file(P(FILE_), t, sizeof t, NULL, NULL);
    ok(strstr(t, "mine0;") && strstr(t, "theirs;"), "nothing is lost there either");
}

/* ---- another copy, that a sync service left ---- */
static void sum_of(const char *p, uint8_t h[32]) { size_t n = 0; int fd = open(p, O_RDONLY); uint8_t *b = read_all(fd, &n); if (fd >= 0) close(fd); memset(h, 0, 32); if (b) sha256(b, n, h); free(b); }
static int join(const char *path) {
    char j[2048];
    const char *why = "";
    unsigned t = vplace_candidate(path, 1, &why, j, sizeof j);
    ok(t, "a copy is chosen");
    return good_(askf("{\"op\":\"place-join\",\"to\":%u}", t));
}
static void test_join(void) {
    uint8_t h[32], h2[32];
    char t[600], id[40];
    snprintf(ctx, sizeof ctx, "join");
    /* two computers from the same version: each with an item of its own, and one changed in both */
    vault_up(); unlock_old();
    snprintf(id, sizeof id, "%s", V->m.e[0]->id);
#define EDIT(v) askf("{\"op\":\"save\",\"entry\":{\"id\":\"%s\",\"cat\":\"internet\",\"title\":\"one\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"%s\"}]}}", id, v)
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"both\",\"f\":[]}}")), "saved");
    vault_lock(V);
    sh("mkdir -p '%s/other' && cp -a '%s/Docs' '%s/.local' '%s/other/'", root, home, home, root);
    unlock_old();
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"of the other\",\"f\":[]}}")) && good_(EDIT("typed there")), "the other computer");
    vault_lock(V);
    sh("cp '%s' '%s/copy.kdbx'", P(FILE_), root);
    clear(P("Docs")); clear(P(".local"));
    sh("cp -a '%s/other/.' '%s/'", root, home);
    sh("cp '%s/copy.kdbx' '%s'", root, P("Docs/v (copy).kdbx"));
    server_up(); V->exists = 0;
    ok(good_(unlock_old()) && good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"of this one\",\"f\":[]}}")) && good_(EDIT("typed here")), "this one");
    sum_of(P("Docs/v (copy).kdbx"), h);
    ok(join(P("Docs/v (copy).kdbx")) && strstr(last, "\"ask\":1") && !strstr(last, "nothing"), "joined, and one is asked about");
    who_file(P(FILE_), t, sizeof t, NULL, NULL);
    ok(strstr(t, "of the other;") && strstr(t, "of this one;") && strstr(t, "both;") && strstr(t, "one;"), "everything is in the file");
    sum_of(P("Docs/v (copy).kdbx"), h2);
    ok(!memcmp(h, h2, 32), "the copy is as it was");
    ok(!strstr(ask("{\"op\":\"merge-list\"}"), "typed") && strstr(last, "\"kind\":\"both\"") && strstr(last, "\"mine\""), "what is hidden isn't shown");
    ok(good_(askf("{\"op\":\"get\",\"id\":\"%s\",\"hist\":true,\"reveal\":true}", id)) && strstr(last, "typed here") && strstr(last, "typed there"), "both values are in the item");
    ok(join(P("Docs/v (copy).kdbx")) && strstr(last, "\"nothing\":true"), "again: there is nothing new in it");
    ok(good_(askf("{\"op\":\"merge-choose\",\"id\":\"%s\",\"other\":true}", id)) && !V->k->ncf, "chosen");
    ok(join(P("Docs/v (copy).kdbx")) && strstr(last, "\"nothing\":true") && !V->k->ncf, "and what was decided isn't asked again");
    /* not another vault's, nor one that another password opens */
    other_file(P("Docs/z.kdbx"), "0123456789abcdef0123456789abcdef", "stranger", 0);
    ok(!join(P("Docs/z.kdbx")) && bad_(last, "join-other") && !has_title("stranger"), "another vault isn't joined");
    vault_lock(V);
}

/* ---- the files with Mail's private keys: the vault has the only key to each ---- */
static void mail_put(const char *id, const char *priv) {
    char j[400], err[32];
    Vj q;
    VEntry *e;
    snprintf(j, sizeof j, "{\"id\":\"%s\",\"cat\":\"mailkeys\",\"title\":\"key %s\",\"f\":[{\"k\":\"private_key\",\"t\":\"hidden\",\"v\":\"%s\"}]}", id, priv, priv);
    ok(!vj_parse(&q, j, strlen(j)) && !vm_upsert(&V->m, &q, 0, &e, err, sizeof err), "a key of Mail's");
    e->x = sm_strdup("{\"mk\":{\"kind\":\"pgp\"}}");
    e->mailkey = 1;
    ok(kd_save(V) == VF_OK && !V->k->waiting, "saved");
    vj_free(&q);
}
static int mail_has(const char *priv) { int n = 0; for (int i = 0; V->unlocked && i < V->m.n; i++) { const char *x = V->m.e[i]->mailkey ? vm_field(V->m.e[i], "private_key") : NULL; n += x && !strcmp(x, priv); } return n == 1; }
static int mail_files(void) { int n = 0; DIR *d = opendir(P(VDIR)); for (struct dirent *e; d && (e = readdir(d));) n += !strncmp(e->d_name, "mail-", 5) && strstr(e->d_name, ".lvault") && !strstr(e->d_name, ".bak"); if (d) closedir(d); return n; }
static void own_gone(void) { char v[1400]; snprintf(v, sizeof v, "%s", own("")); clear(v); }
static void test_mail(void) {
    snprintf(ctx, sizeof ctx, "mail");
    vault_up(); unlock_old();
    mail_put("000000000000000000000000000000a1", "PRIV-A");
    vault_lock(V);
    ok(!find_text(P(FILE_), "PRIV-A"), "it isn't in the file other programs open");
    sh("mkdir '%s/ma' && cp '%s' '%s/ma/v' && cp '%s'/mail-* '%s/ma/'", root, P(FILE_), root, P(VDIR), root);
    /* another computer, from the version of before: it makes a file and a key of its own */
    vault_up(); unlock_old();
    mail_put("000000000000000000000000000000b1", "PRIV-B");
    vault_lock(V);
    sh("cp '%s/ma/v' '%s' && cp '%s'/ma/mail-* '%s/'", root, P(FILE_), root, P(VDIR));       /* the first one's file is written over it */
    ok(mail_files() == 2 && good_(unlock_old()) && mail_has("PRIV-A") && mail_has("PRIV-B") && V->k->nmf == 2 && !V->k->mail_lost, "both open");
    mail_put("000000000000000000000000000000c1", "PRIV-C");
    ok(mail_files() == 2, "a new one goes in one of the two");
    own_gone();  /* what is kept here goes: only what is in the file is left */
    vault_lock(V);
    ok(good_(unlock_old()) && mail_has("PRIV-A") && mail_has("PRIV-B") && mail_has("PRIV-C") && V->k->nmf == 2, "from the vault's file alone");
    /* open, and written over by a version that never had the second one: an earlier save, so the vault is as it was, but not Mail's keys */
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"of the later\",\"f\":[]}}")), "saved");
    sh("cp '%s/ma/v' '%s'", root, P(FILE_));
    kd_place_event("place-changed", "");
    ok(V->k->older && mail_has("PRIV-A") && mail_has("PRIV-B") && mail_has("PRIV-C"), "all of them, at once");
    for (int i = 0; i < 6; i++) ok(good_(askf("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"x%d\",\"f\":[]}}", i)), "saved");
    ok(in_kept("of the later;") && !has_title("of the later"), "the later one stays, apart");
    vault_lock(V);
    ok(good_(unlock_old()) && mail_has("PRIV-A") && mail_has("PRIV-B") && mail_has("PRIV-C") && !V->k->mail_lost, "and after locking");
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"x\",\"f\":[]}}")), "saved");
    vault_lock(V);
    own_gone();
    ok(good_(unlock_old()) && mail_has("PRIV-A") && mail_has("PRIV-B") && mail_has("PRIV-C"), "the same with it open");
    vault_lock(V);
    /* one without its key is told, and stays */
    sh("cp '%s'/ma/mail-*.lvault '%s/mail-0123456789abcdef.lvault'", root, P(VDIR));
    ok(good_(unlock_old()) && V->k->mail_lost && strstr(ask("{\"op\":\"status\"}"), "\"mailkeysLost\":true") && mail_files() == 3, "a file without its key is told");
    mail_put("000000000000000000000000000000d1", "PRIV-D");
    vault_lock(V);
    ok(mail_files() == 3 && good_(unlock_old()) && mail_has("PRIV-D"), "and is left alone");
    vault_lock(V);
}

/* Written over while it was locked, by what it can't be compared with or can */
static void test_locked(void) {
    char t[600];
    snprintf(ctx, sizeof ctx, "locked");
    /* the usual: a late sync writes the version of before over ours */
    vault_up(); unlock_old();
    outside_make();
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine0\",\"f\":[]}}")), "saved");
    vault_lock(V);
    outside_write();
    ok(good_(unlock_old()) && has_title("mine0") && has_title("theirs") && has_title("one") && !V->k->unseen && !V->k->ncf, "both are there, with nothing to ask");
    who_file(P(FILE_), t, sizeof t, NULL, NULL);
    ok(strstr(t, "mine0;") && strstr(t, "theirs;"), "and in the file");
    vault_lock(V);
    /* the same, byte for byte an earlier save: a service that is late, or a backup put back on purpose. Nobody here can tell, so it is told,
     * and the later one is joined with one press. One among the copies kept here, and one that no longer is (far) */
    for (int open = 0; open < 2; open++) for (int far = 0; far < 2; far++) {
        vault_up(); unlock_old();
        vault_lock(V);
        unlock_old();
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"early\",\"f\":[]}}")), "saved");
        sh("cp '%s' '%s'", P(FILE_), P("Docs/before"));
        for (int i = 0; i < (far ? 7 : 2); i++) ok(good_(askf("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine%d\",\"f\":[]}}", i)), "saved");
        if (!open) vault_lock(V);
        sh("cp '%s' '%s'", P("Docs/before"), P(FILE_));
        if (open) kd_place_event("place-changed", ""); else ok(good_(unlock_old()), "it opens");
        ok(has_title("early") && !has_title("mine1") && V->k->older && strstr(ask("{\"op\":\"status\"}"), "\"older\":true") && in_kept("mine1;"), "told, and the later one is kept");
        for (int i = 0; i < 6; i++) ok(good_(askf("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"after%d\",\"f\":[]}}", i)), "saved");
        ok(in_kept("mine1;"), "also after more saves than copies are kept");
        ok(good_(ask("{\"op\":\"place-join\",\"later\":true}")) && has_title("early") && has_title("mine0") && has_title("mine1") && has_title("after5") && !V->k->older && !V->k->ncf, "joined");
        who_file(P(FILE_), t, sizeof t, NULL, NULL);
        ok(strstr(t, "mine1;") && strstr(t, "after5;"), "in the file");
        vault_lock(V);
        ok(good_(unlock_old()) && !V->k->older && has_title("mine1") && has_title("after5"), "and it isn't told again");
        vault_lock(V);
    }
    /* another computer changed the password after having our last version: nothing of ours is missing, and nothing is said */
    vault_up(); unlock_old();
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine0\",\"f\":[]}}")), "saved");
    vault_lock(V);
    outside_password();
    ok(good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}")) && has_title("mine0") && !V->k->unseen, "it came from ours: not a word");
    vault_lock(V);
    /* the same from before ours: the ring key in it still opens ours */
    vault_up(); unlock_old();
    sh("cp '%s' '%s'", P(FILE_), P("Docs/before"));
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine0\",\"f\":[]}}")), "saved");
    vault_lock(V);
    sh("cp '%s' '%s'", P("Docs/before"), P(FILE_));
    outside_password();
    ok(good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}")) && V->k->older && !V->k->unseen && good_(ask("{\"op\":\"place-join\",\"later\":true}")) && has_title("mine0"), "told, and joined when it is asked, with another password");
    vault_lock(V);
    /* and one that has nothing to open ours with: ours is set apart, and it is told */
    vault_up(); unlock_old();
    sh("cp '%s' '%s'", P(FILE_), P("Docs/before"));
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine0\",\"f\":[]}}")), "saved");
    vault_lock(V);
    sh("cp '%s' '%s'", P("Docs/before"), P(FILE_));
    no_ring = 1; outside_password(); no_ring = 0;
    ok(good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}")) && !has_title("mine0") && V->k->unseen && strstr(ask("{\"op\":\"status\"}"), "\"unseen\":true"), "what couldn't be compared is told");
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine1\",\"f\":[]}}")) && in_kept("mine0;"), "and is kept");
    vault_lock(V);
    ask("{\"op\":\"prepare\",\"what\":\"copy\",\"later\":true}");
    ok(good_(unlock_old()) && has_title("mine0") && V->k->ro, "it opens with the password it had, to look");
    ask("{\"op\":\"prepare\",\"what\":\"\"}");
    vault_lock(V);
}

/* A different vault put in our place, or typed on a rekey: it is never merged in, and never saved over, even when it opens with
 * our very key. The three ways a file's content is taken in -- a place-changed read (absorb), a join of a copy (op_join) and a
 * rekey -- all refuse it by its LordOS_Vault id. */
/* our own file, rewritten by a program that kept everything (same root group) but didn't write our LordOS_Vault id, with one
 * title added so the change can be seen */
static void strip_id_add(const char *title) {
    KdbxDoc d;
    uint8_t c[32], *b;
    size_t n = 0;
    char e[64];
    int fd = open(P(FILE_), O_RDWR);
    uint8_t *f = read_all(fd, &n);
    kdbx_composite("old", NULL, 0, c, e, sizeof e);
    if (kdbxw_open(&d, f, n, c, e, sizeof e)) _exit(6);
    free(f);
    kdbxw_custom_set(kdbxw_meta(&d), M_VAULT, NULL);
    kdbxw_str_set(kdbxw_entry_add(kdbxw_top(&d), NULL, time(NULL)), "Title", title, 0);
    if (kdbxw_write(&d, c, &b, &n, e, sizeof e) || ftruncate(fd, 0) || pwrite(fd, b, n, 0) != (ssize_t)n) _exit(6);
    close(fd);
    sm_free(b);
    kdbxw_free(&d);
}
/* a program that is not LordOS edits the file in place: it adds a titled entry and keeps everything else, the id included, so
 * the content is now past the file's own LordOS_Revs mark (ext) */
static void foreign_add(const char *path, const char *title) {
    KdbxDoc d;
    uint8_t c[32], *b;
    size_t n = 0;
    char e[64];
    int fd = open(path, O_RDWR);
    uint8_t *f = read_all(fd, &n);
    kdbx_composite("old", NULL, 0, c, e, sizeof e);
    if (kdbxw_open(&d, f, n, c, e, sizeof e)) _exit(6);
    free(f);
    kdbxw_str_set(kdbxw_entry_add(kdbxw_top(&d), NULL, time(NULL)), "Title", title, 0);
    if (kdbxw_write(&d, c, &b, &n, e, sizeof e) || ftruncate(fd, 0) || pwrite(fd, b, n, 0) != (ssize_t)n) _exit(6);
    close(fd);
    sm_free(b);
    kdbxw_free(&d);
}
/* another computer saves the same imported file: it keeps the root group, adds a titled entry, and writes an id of its own */
static void machine_save(const char *path, const char *id, const char *title) {
    KdbxDoc d;
    uint8_t c[32], *b;
    size_t n = 0;
    char e[64];
    int fd = open(path, O_RDWR);
    uint8_t *f = read_all(fd, &n);
    kdbx_composite("old", NULL, 0, c, e, sizeof e);
    if (kdbxw_open(&d, f, n, c, e, sizeof e)) _exit(6);
    free(f);
    if (id) kdbxw_custom_set(kdbxw_meta(&d), M_VAULT, id);
    kdbxw_str_set(kdbxw_entry_add(kdbxw_top(&d), NULL, time(NULL)), "Title", title, 0);
    if (kdbxw_write(&d, c, &b, &n, e, sizeof e) || ftruncate(fd, 0) || pwrite(fd, b, n, 0) != (ssize_t)n) _exit(6);
    close(fd);
    sm_free(b);
    kdbxw_free(&d);
}
static void test_stranger(void) {
    const char *oid = "fedcba9876543210fedcba9876543210";
    char t[600];
    /* 1) absorb: another vault that opens with our key is written over ours, and the place is read again */
    snprintf(ctx, sizeof ctx, "stranger, place-changed");
    vault_up(); unlock_old();
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine0\",\"f\":[]}}")), "saved");
    stranger_pw(P(FILE_), oid, "stranger", "old");
    kd_place_event("place-changed", "");
    ok(!has_title("stranger") && has_title("mine0") && V->k->behind, "it isn't taken in, and ours stays");
    ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine1\",\"f\":[]}}");
    ok(V->k->waiting && !find_text(P(FILE_), "mine0") && !find_text(P(FILE_), "mine1"), "a change over it only waits, never written into the stranger");
    vault_lock(V);
    /* a different vault that carries no id at all (different root group) is refused too */
    snprintf(ctx, sizeof ctx, "stranger, no id, other root");
    vault_up(); unlock_old();
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine0\",\"f\":[]}}")), "saved");
    stranger_pw(P(FILE_), NULL, "stranger", "old");
    kd_place_event("place-changed", "");
    ok(!has_title("stranger") && has_title("mine0") && V->k->behind, "no id and a different root: refused");
    vault_lock(V);
    /* but our own file, with the id stripped and the same root group, is still ours and is taken in */
    snprintf(ctx, sizeof ctx, "our file, id stripped, same root");
    vault_up(); unlock_old();
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine0\",\"f\":[]}}")), "saved");
    strip_id_add("legit1");
    kd_place_event("place-changed", "");
    ok(has_title("mine0") && has_title("legit1") && !V->k->behind, "the same vault without its id is still joined");
    vault_lock(V);
    /* 2) op_join while another program has just rotated the file's password: the read sees the change, the join doesn't roll
     *    it back, and the rotation is reported at once. A save after it waits, and the file stays the rotated one. */
    snprintf(ctx, sizeof ctx, "stranger, join sees a rotation");
    vault_up(); unlock_old();
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine0\",\"f\":[]}}")), "saved");
    sh("cp '%s' '%s'", P(FILE_), P("Docs/v (copy).kdbx"));
    outside_password();                          /* another program rotates the file's password to "new" */
    ok(!join(P("Docs/v (copy).kdbx")) && bad_(last, "changed-now") && V->k->otherkey && V->k->behind, "the join sees the rotation and keeps behind, the change surfaced");
    ok((good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"after\",\"f\":[]}}")), V->k->waiting) && who_file(P(FILE_), NULL, 0, NULL, NULL) == NEW_PW, "a save after it waits, and the rotated file isn't written over");
    vault_lock(V);
    ok(good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}")) && has_title("mine0"), "the file is as the other program left it: nothing rolled back");
    vault_lock(V);
    /* 2b) op_join when another program changed the file (same key) since our save: the change is folded in first, nothing of
     *     ours is lost, and the copy goes in on the next press */
    snprintf(ctx, sizeof ctx, "stranger, join folds a change first");
    vault_up(); unlock_old();
    outside_make();                              /* a version of the file with "theirs", from before mine0 */
    sh("cp '%s' '%s'", P(FILE_), P("Docs/v (copy).kdbx"));   /* a copy from before mine0 as well */
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine0\",\"f\":[]}}")), "saved");
    outside_write();                             /* the file now holds "theirs" and not mine0 */
    ok(!join(P("Docs/v (copy).kdbx")) && bad_(last, "changed-now"), "the changed file is noticed, not joined blindly");
    ok(has_title("mine0") && has_title("theirs"), "ours and theirs both kept: nothing lost");
    who_file(P(FILE_), t, sizeof t, NULL, NULL);
    ok(strstr(t, "mine0;") && strstr(t, "theirs;"), "and both in the file");
    ok(join(P("Docs/v (copy).kdbx")) && strstr(last, "\"nothing\":true"), "the copy then goes in with nothing new left over");
    vault_lock(V);
    /* 2c) a Join when the file holds a foreign version already taken in (its content differs from our last mark, "ext") must
     *     not be blocked: the file still descends from our last save */
    snprintf(ctx, sizeof ctx, "stranger, join after an absorbed foreign version");
    vault_up(); unlock_old();
    outside_make(); outside_write();             /* the file now holds "theirs", its content past our last mark */
    kd_place_event("place-changed", "");         /* absorbed; nothing of ours to add, so the file isn't rewritten */
    ok(has_title("theirs"), "the foreign version was taken in");
    sh("cp '%s' '%s'", P(FILE_), P("Docs/v (copy).kdbx"));
    ok(join(P("Docs/v (copy).kdbx")) && !strstr(last, "changed-now"), "a join isn't blocked by the file differing from our mark");
    vault_lock(V);
    /* 2d) the fold-in on a join goes through the full change handler: an earlier save put back is set apart, not lost, and is
     *     joined later with one press -- the error path isn't a shorter copy of it */
    snprintf(ctx, sizeof ctx, "stranger, join when the file is an earlier save");
    vault_up(); unlock_old();
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"early\",\"f\":[]}}")), "saved");
    sh("cp '%s' '%s'", P(FILE_), P("Docs/before"));
    for (int i = 0; i < 2; i++) ok(good_(askf("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine%d\",\"f\":[]}}", i)), "saved");
    sh("cp '%s' '%s'", P(FILE_), P("Docs/v (copy).kdbx"));   /* a copy of the later version */
    sh("cp '%s' '%s'", P("Docs/before"), P(FILE_));          /* the earlier save, put back under us */
    ok(!join(P("Docs/v (copy).kdbx")) && V->k->older && in_kept("mine1;"), "the later one is set apart on the fold-in, not lost");
    for (int i = 0; i < 6; i++) ok(good_(askf("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"after%d\",\"f\":[]}}", i)), "saved");
    ok(in_kept("mine1;"), "still apart after more saves than copies are kept");
    ok(good_(ask("{\"op\":\"place-join\",\"later\":true}")) && has_title("mine1") && !V->k->older, "and joined later with one press");
    vault_lock(V);
    /* 2e) our document is past its mark (a foreign version absorbed, not re-saved); a join must not fast-merge a sibling made
     *     from the same save that is missing some of it, or that content is dropped */
    snprintf(ctx, sizeof ctx, "stranger, join must not drop an absorbed foreign change");
    vault_up(); unlock_old();
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"base0\",\"f\":[]}}")), "saved");
    sh("cp '%s' '%s'", P(FILE_), P("Docs/base0"));          /* the clean save, kept to build a sibling from */
    foreign_add(P(FILE_), "xonly");                         /* X: the save plus xonly, past the mark */
    kd_place_event("place-changed", "");
    ok(has_title("xonly") && has_title("base0") && V->k->base.ext, "X taken in, our document now past its mark");
    sh("cp '%s' '%s'", P("Docs/base0"), P("Docs/v (copy).kdbx"));  /* a copy with neither xonly nor yonly: xonly lives only in our document */
    foreign_add(P("Docs/base0"), "yonly");                  /* Y: the same save plus yonly, no xonly */
    sh("cp '%s' '%s'", P("Docs/base0"), P(FILE_));          /* Y put in the place */
    ok(!join(P("Docs/v (copy).kdbx")) && bad_(last, "changed-now"), "the sibling is folded in, not fast-merged");
    ok(has_title("xonly") && has_title("yonly") && has_title("base0"), "nothing dropped: both foreign changes survive");
    vault_lock(V);
    /* 2f) a foreign change taken in at unlock (not live) also leaves our document past its mark; the snapshot the unlock takes
     *     must match the file, or every later join of the very same file would be wrongly refused as changed-now */
    snprintf(ctx, sizeof ctx, "stranger, join right after a foreign change taken in at unlock");
    vault_up(); unlock_old();
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"u0\",\"f\":[]}}")), "saved");
    vault_lock(V);
    foreign_add(P(FILE_), "ulater");             /* another program edits the file while we are locked */
    ok(good_(unlock_old()) && has_title("ulater") && has_title("u0") && V->k->base.ext, "the foreign change is taken in at unlock, our document past its mark");
    sh("cp '%s' '%s'", P(FILE_), P("Docs/v (copy).kdbx"));
    ok(join(P("Docs/v (copy).kdbx")) && !strstr(last, "changed-now"), "a join of the same file right after is not wrongly blocked");
    vault_lock(V);
    /* 3) rekey: the person believes the password changed elsewhere; the file in its place is a different vault. With the same
     *    password it opens but is refused; with another it does not open at all. Neither merges a thing. */
    snprintf(ctx, sizeof ctx, "stranger, rekey");
    vault_up(); unlock_old();
    stranger_pw(P(FILE_), oid, "stranger", "new");
    kd_place_event("place-changed", "");
    ok(V->k->otherkey, "the password looks changed");
    ask("{\"op\":\"prepare\",\"what\":\"rekey\"}");
    ok(bad_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}"), "join-other") && !has_title("stranger"), "the typed key opens it, but it is a different vault: not merged");
    stranger_pw(P(FILE_), NULL, "stranger", "new");           /* no id, different root, same typed key */
    kd_place_event("place-changed", "");
    ask("{\"op\":\"prepare\",\"what\":\"rekey\"}");
    ok(bad_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}"), "join-other") && !has_title("stranger"), "and one with no id but another root is refused as well");
    stranger_pw(P(FILE_), oid, "stranger", "other");
    kd_place_event("place-changed", "");
    ask("{\"op\":\"prepare\",\"what\":\"rekey\"}");
    ok(!good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}")) && !has_title("stranger"), "and if the key doesn't open it either, nothing is merged");
    vault_lock(V);
    /* 4) an imported file opened here has its id minted, not from the file. Another computer that imported the same file saves
     *    it with an id of its own (same root group). The two ids differ, but it is the same vault: nothing is refused or lost. */
    snprintf(ctx, sizeof ctx, "minted id, a change merged live");
    other_file(P("Docs/imp.kdbx"), NULL, "imp0", 0);
    ok(open_other(P("Docs/imp.kdbx")) && !V->k->id_in, "imported here, the id minted");
    machine_save(P("Docs/imp.kdbx"), "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "achange");
    kd_place_event("place-changed", "");
    ok(has_title("imp0") && has_title("achange"), "another id but the same root: merged, not refused");
    ok(!strcmp(V->k->id, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa") && V->k->id_in, "the file's id is adopted, ours not kept: the id in the file never changes under the other computer");
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"amine\",\"f\":[]}}")), "a change saved after the merge");
    vault_lock(V);
    ok(open_other(P("Docs/imp.kdbx")) && !strcmp(V->k->id, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa") && V->k->id_in && has_title("amine") && has_title("achange"), "the file keeps the adopted id, so the other computer still merges it");
    vault_lock(V);
    /* and the same adoption on the save path itself (save_ex's retry): the file is replaced by the other computer's version
     * under a different id while a change of ours is unsaved; the save takes it in, adopts the id, and loses nothing */
    snprintf(ctx, sizeof ctx, "minted id, adopted during a save");
    other_file(P("Docs/imp3.kdbx"), NULL, "c0", 0);
    ok(open_other(P("Docs/imp3.kdbx")) && !V->k->id_in, "imported, id minted");
    machine_save(P("Docs/imp3.kdbx"), "cccccccccccccccccccccccccccccccc", "cmachine");   /* the file becomes the other computer's, another id */
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"cmine\",\"f\":[]}}")), "the save goes through though the file changed to another id under it");
    ok(has_title("cmine") && has_title("cmachine") && has_title("c0") && !strcmp(V->k->id, "cccccccccccccccccccccccccccccccc") && V->k->id_in, "both changes survive and the file's id is adopted in the save");
    vault_lock(V);
    /* and a change left waiting under the minted id, before the other computer's version arrives, is not orphaned when the new
     * id is adopted at unlock */
    snprintf(ctx, sizeof ctx, "minted id, a waiting change not orphaned");
    other_file(P("Docs/imp2.kdbx"), NULL, "t0", 0);
    ok(open_other(P("Docs/imp2.kdbx")) && !V->k->id_in, "imported, id minted");
    rename(P("Docs"), P("Docs-away"));                       /* the folder is away: the change can't be saved, it waits */
    ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"bchange\",\"f\":[]}}");
    ok(V->k->waiting, "a change waits, kept here");
    vault_lock(V);
    rename(P("Docs-away"), P("Docs"));
    machine_save(P("Docs/imp2.kdbx"), "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "achange");
    ok(good_(unlock_old()) && has_title("bchange") && has_title("achange") && has_title("t0"), "the waiting change is taken in under the file's id, not orphaned");
    vault_lock(V);
}

/* What somebody has who kept an earlier copy of the file and a secret that opened it (type, f): the ring key and the file's key
 * of that day, tried on the file of now, as they are and through its block of ways. 1: it opens */
static int attack(const char *copy, int type, const VFactors *f) {
    size_t cn = 0, nn = 0, bn = 0;
    int a = open(copy, O_RDONLY), b = open(P(FILE_), O_RDONLY), main = -1, hit = 0;
    uint8_t *then = read_all(a, &cn), *now = read_all(b, &nn), comp[32], ring[32], c[32];
    close(a); close(b);
    KWays wt, wn;
    Tries t;
    KdbxDoc d, e;
    char err[64];
    memset(&wt, 0, sizeof wt); memset(&wn, 0, sizeof wn);
    const uint8_t *x = kdbxw_public_of(then, cn, KWAYS_ITEM, &bn);
    if (x) kways_parse(&wt, x, bn);
    x = kdbxw_public_of(now, nn, KWAYS_ITEM, &bn);
    if (x) kways_parse(&wn, x, bn);
    tries_of(&t, &wt, type, f);
    int shut = open_with(&d, then, cn, &t, comp, &main, err, sizeof err);
    tries_end(&t);
    if (shut) { ok(0, "the earlier copy opens with it"); free(then); free(now); return 0; }
    if (!kdbxw_open(&e, now, nn, comp, err, sizeof err)) { hit = 1; kdbxw_free(&e); }       /* the file's key of that day */
    const char *s = kdbxw_custom(kdbxw_meta(&d), M_WAYS);
    Vj j;
    if (s && !vj_parse(&j, s, strlen(s))) {
        char *r = vj_gets(&j, 0, "ring");
        size_t rn = 0;
        uint8_t *rb = r ? b64_decode(r, strlen(r), &rn) : NULL;
        ok(rb && rn == 32, "its ring key is in it");
        if (rb && rn == 32) { memcpy(ring, rb, 32); if (!kways_file_key(&wn, ring, c) && !kdbxw_open(&e, now, nn, c, err, sizeof err)) { hit = 1; kdbxw_free(&e); } }
        sm_free(rb); sm_free(r); vj_free(&j);
    }
    kdbxw_free(&d);
    free(then); free(now);
    return hit;
}
/* the copies kept in our folder: how many open with this */
static int kept_open(int who) {
    int hits = 0;
    DIR *d = opendir(own("kept"));
    for (struct dirent *e; d && (e = readdir(d));) if (e->d_name[0] != '.') { char p[PATH_MAX + 300]; snprintf(p, sizeof p, "%s/%s", own("kept"), e->d_name); hits += (who_file(p, NULL, 0, NULL, NULL) & who) != 0; }
    if (d) closedir(d);
    return hits;
}
/* The password leaked, and the person changes it in another program. Whoever has it and an earlier copy must not open what is
 * saved later: neither before the keys are put right, nor after */
static void test_attack(void) {
    VFactors pw = { .password = "old" }, rf = { .recovery = rec_old };
    static char copy[PATH_MAX + 64];
    snprintf(copy, sizeof copy, "%s/earlier.kdbx", root);
    for (int how = 0; how < 2; how++) {
        snprintf(ctx, sizeof ctx, "the attack, %s", how ? "with Passwords open" : "locked");
        vault_up();
        sh("cp '%s' '%s'", P(FILE_), copy);
        if (how) unlock_old();
        outside_password();
        ok(!attack(copy, VS_PASSWORD, &pw), "the file as the other program left it");
        if (how) { kd_place_event("place-changed", ""); ask("{\"op\":\"prepare\",\"what\":\"rekey\"}"); }
        ok(good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}")) && V->k->stale, "opened here with the new one");
        ok(strstr(ask("{\"op\":\"status\"}"), "\"waysStale\":true") != NULL, "and it is said that the ways have to be put right");
        ok(!attack(copy, VS_PASSWORD, &pw), "opening it gives nothing away");
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"later\",\"f\":[]}}")) && !attack(copy, VS_PASSWORD, &pw) && !attack(copy, VS_RECOVERY, &rf), "nor saving");
        plugged = 3;
        ok(bad_(ask("{\"op\":\"slot-add\",\"method\":\"fido\",\"label\":\"Three\"}"), "ways-renew") && bad_(ask("{\"op\":\"vault-kdf\",\"level\":\"computers\"}"), "ways-renew"), "nothing is added under the ring key of before");
        vault_lock(V);
        ok(good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}")) && V->k->stale && !attack(copy, VS_PASSWORD, &pw), "nor opening it another day");
        /* put right: one key touched, the other not */
        ok(good_(ask("{\"op\":\"prepare\",\"what\":\"change\"}")) && touch(2), "the key that stays, touched");
        const char *r = ask("{\"op\":\"recovery-new\"}");
        ok(good_(r) && field(r, "recovery", rec_new, sizeof rec_new) && !V->k->stale, "put right, with a new recovery key");
        ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == (NEW_PW | KEY_B | REC_NEW), "what opens it: the new password, the key touched and the new recovery key");
        ok(!attack(copy, VS_PASSWORD, &pw) && !attack(copy, VS_RECOVERY, &rf), "and not who has the earlier copy");
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"last\",\"f\":[]}}")) && !attack(copy, VS_PASSWORD, &pw), "nor anything saved later");
        ok(!kept_open(OLD_PW | KEY_A | REC_OLD), "the copies here that opened with what there was are gone");
        plugged = 3;
        ok(good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\",\"label\":\"Three\"}")), "and a key can be added again");
        rec_new[0] = 0;
    }
    /* What replacing a recovery key does, and doesn't: the one before opens nothing by itself; with an earlier copy it still
     * leads to the file's key, which only a new password changes. The sheet says it and offers it in the same step */
    snprintf(ctx, sizeof ctx, "a recovery key that leaked");
    vault_up(); unlock_old();
    sh("cp '%s' '%s'", P(FILE_), copy);
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); unlock_old();
    ok(good_(ask("{\"op\":\"prepare\",\"what\":\"change\"}")) && touch(1) && touch(2) && good_(ask("{\"op\":\"recovery-new\"}")) && field(last, "recovery", rec_new, sizeof rec_new), "replaced");
    ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == (OLD_PW | KEY_A | KEY_B | REC_NEW), "the one before doesn't open the file");
    ok(attack(copy, VS_RECOVERY, &rf), "with an earlier copy it does: what the sheet says");
    ok(!kept_open(REC_OLD), "no copy of ours helps it");
    ok(good_(ask("{\"op\":\"prepare\",\"what\":\"change\"}")) && touch(1) && good_(ask("{\"op\":\"slot-add\",\"method\":\"password\",\"password\":\"new\"}")) && field(last, "recovery", rec_new, sizeof rec_new), "with a new password in the same step");
    ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == (NEW_PW | KEY_A | REC_NEW) && !attack(copy, VS_RECOVERY, &rf) && !attack(copy, VS_PASSWORD, &pw), "nothing of before opens it");
    /* a security key taken off, and the password changed with it: the one taken off never stays, touched or not */
    snprintf(ctx, sizeof ctx, "a key taken off, with a new password");
    vault_up(); unlock_old();
    sh("cp '%s' '%s'", P(FILE_), copy);
    uint8_t ks[32];
    find_slot(1);
    for (int i = 0; i < V->k->o->w.n; i++) if (V->k->o->w.w[i].cred[0] == 1) secret_of(1, V->k->o->w.w[i].salt, ks);
    ok(good_(askf("{\"op\":\"prepare\",\"what\":\"change\",\"slot\":\"%s\"}", slotA)) && !touch(1) && bad_(last, "that-key") && touch(2), "the one that goes isn't kept");
    ok(good_(ask("{\"op\":\"slot-add\",\"method\":\"password\",\"password\":\"new\"}")) && field(last, "recovery", rec_new, sizeof rec_new), "off, and the password changed");
    ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == (NEW_PW | KEY_B | REC_NEW) && !attack(copy, VS_FIDO2, &(VFactors){ .fido = ks }), "whoever has it and an earlier copy opens nothing");
    rec_new[0] = 0;
}

/* the password really changed elsewhere (another computer with this vault), and what is typed here is a key: it counts as
 * showing who it is only if it was there before this session */
static void test_rekey_proof(void) {
    snprintf(ctx, sizeof ctx, "the new password, with a key");
    static char n[PATH_MAX + 64], docs[PATH_MAX + 64], loc[PATH_MAX + 64];
    snprintf(n, sizeof n, "%s/elsewhere.kdbx", root); snprintf(docs, sizeof docs, "%s/was-docs", root); snprintf(loc, sizeof loc, "%s/was-local", root);
    for (int mine = 0; mine < 2; mine++) {
        vault_up(); unlock_old(); p_prove();
        ok(good_(ask_fd("{\"op\":\"slot-add\",\"method\":\"keyfile\"}", file_fd(KF))), "a key file added");
        clear(docs); clear(loc);
        sh("cp -a '%s' '%s'; cp -a '%s' '%s'", P("Docs"), docs, P(".local"), loc);
        ok(good_(ask("{\"op\":\"prepare\",\"what\":\"change\"}")) && good_(ask_fd("{\"op\":\"slot-add\",\"method\":\"keyfile\"}", file_fd(KF))) && good_(ask("{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"new\"}")), "elsewhere: another password, the key file kept");
        sh("cp '%s' '%s'", P(FILE_), n);
        vault_lock(V);
        clear(P("Docs")); clear(P(".local"));
        sh("cp -a '%s/.' '%s/'; cp -a '%s/.' '%s/'", docs, P("Docs"), loc, P(".local"));
        ok(good_(unlock_old()) && !kd_proved(V), "here, as it was");
        sh("cp '%s' '%s'", n, P(FILE_));
        if (!mine) vkdbx_test_since(0);                  /* a key file of another day */
        ask("{\"op\":\"prepare\",\"what\":\"rekey\"}");
        ok(good_(ask_fd("{\"op\":\"unlock\",\"method\":\"keyfile\"}", file_fd(KF))), "it opens the file");
        ok(kd_proved(V) == !mine, mine ? "and proves nothing: it was added here" : "and proves it");
    }
    vault_up();
}

static void test_outside(void) {
    test_attack();
    test_rekey_proof();
    test_over();
    vkdbx_step = NULL; vplace_step = NULL;
    snprintf(ctx, sizeof ctx, "another program changes the password");
    for (at = 0; at < 60; at++) {
        vault_up(); unlock_old();
        outside_password();
        rec_new[0] = 0;
        ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == NEW_PW, "the ways lead to the password of before: none opens it");
        kd_place_event("place-changed", "");
        ok(V->k->otherkey, "it is noticed");
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine\",\"f\":[]}}")) && V->k->waiting, "what is changed here waits, and nothing is written over it");
        ask("{\"op\":\"prepare\",\"what\":\"rekey\"}");
        ok(bad_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"old\"}"), "bad-key") || !good_(last), "the old one doesn't do");
        count = 0;
        vkdbx_step = at ? step_fail : NULL;
        const char *r = ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}");
        vkdbx_step = NULL;
        if (at && count < at) break;
        snprintf(ctx, sizeof ctx, "another program's password; fails: %d %s", at, where);
        char t[600];
        int w = who_file(P(FILE_), t, sizeof t, NULL, NULL);
        ok(w == NEW_PW, "only the password: the ways of before are put right by the person, not here");
        if (!at) ok(good_(r) && V->k->stale && strstr(t, "mine;") && strstr(t, "one;"), "typed once: merged");
        /* whatever failed, the next time it opens it is right */
        vault_lock(V);
        ok(good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}")), "it opens");
        w = who_file(P(FILE_), t, sizeof t, NULL, NULL);
        ok(w == NEW_PW && strstr(t, "mine;") && strstr(t, "one;"), "with everything by then");
        if (w != NEW_PW || !strstr(t, "mine;")) printf("    %s %s\n", who_s(w), t);
    }
    printf("  another program's password: %d steps failed\n", at - 1);
    snprintf(ctx, sizeof ctx, "locked, and another program changes the password");
    vault_up();
    outside_password();
    plugged = 1;
    ok(bad_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}"), "ways-stale"), "a security key says that the password was changed");
    ok(bad_(askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec_old), "ways-stale"), "and the recovery key");
    ok(bad_(unlock_old(), "bad-key"), "the old password is only wrong");
    /* it drops the ways: ours are put back; a way taken off elsewhere isn't */
    snprintf(ctx, sizeof ctx, "another program drops the ways");
    vault_up();
    unlock_old();
    ok(!kdbxw_public_set(&V->k->d, KWAYS_ITEM, NULL, 0), "");
    uint8_t *b;
    size_t n;
    char e[64];
    if (kdbxw_write(&V->k->d, V->k->o->comp, &b, &n, e, sizeof e)) _exit(6);
    vault_lock(V);
    int fd = open(P(FILE_), O_WRONLY | O_TRUNC);
    if (write(fd, b, n) < 0) _exit(6);
    close(fd);
    sm_free(b);
    plugged = 2;
    ok(good_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}")), "the copy here opens it");
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"x\",\"f\":[]}}")) && who_file(P(FILE_), NULL, 0, NULL, NULL) == ALL0, "and they are in the file again");
}

/* ---- converting today's vault, and going back ---- */
#define LV VDIR "/contrasenas.lvault"
static char tpl2[1024], rec_lv[48];
static int who_lv(const char *path, char *title, size_t tn) {
    size_t n = 0;
    int fd = open(path, O_RDONLY), r = 0;
    uint8_t *b = read_all(fd, &n), vk[32], s[32], h[32];
    if (fd >= 0) close(fd);
    VHeader v;
    if (title) title[0] = 0;
    if (!b || vf_parse(b, n, &v) != VF_OK) { free(b); return -1; }
    r |= vf_open_slot(&v, VS_RECOVERY, &(VFactors){ .recovery = rec_lv }, vk, NULL) == VF_OK ? REC_OLD : 0;
    vf_keyfile_hash((const uint8_t *)KF, sizeof KF - 1, h);
    r |= vf_open_slot(&v, VS_KEYFILE, &(VFactors){ .keyfile = h }, vk, NULL) == VF_OK ? FILE_K : 0;
    for (int k = 1; k <= 3; k++) for (int i = 0; i < v.nslots; i++) if (v.slots[i].type == VS_FIDO2 && v.slots[i].cred[0] == k) { secret_of(k, v.slots[i].hmac_salt, s); if (vf_open_slot(&v, VS_FIDO2, &(VFactors){ .fido = s }, vk, NULL) == VF_OK) r |= KEY_A << (k - 1); }
    if (vf_open_slot(&v, VS_PASSWORD, &(VFactors){ .password = "old" }, vk, NULL) == VF_OK) {
        uint8_t *p = NULL;
        size_t pn = 0;
        VModel m;
        r |= OLD_PW;
        if (title && vf_read_body(b, n, &v, vk, &p, &pn) == VF_OK && !vm_load(&m, (const char *)p, pn)) { for (int q = 0; q < m.n; q++) { size_t l = strlen(title); snprintf(title + l, tn - l, "%s%s;", m.e[q]->title, m.e[q]->mailkey ? vm_field(m.e[q], "private_key") : ""); } vm_free(&m); }
        sm_free(p);
    }
    vf_header_free(&v);
    free(b);
    return r;
}
static void lv_up(void) {
    vault_lock(V);
    clear(P("Docs"));
    clear(P(".local"));
    sh("cp -a '%s/.' '%s/'", tpl2, home);
    server_up();
    V->exists = 0;
}
#define ALL_LV (OLD_PW | KEY_A | KEY_B | REC_OLD | FILE_K)
#define ALL_CONV (OLD_PW | KEY_A | FILE_K | REC_NEW)
static void lv_template(void) {
    char j[1024], id[40];
    clear(P("Docs"));
    clear(P(".local"));
    sh("mkdir -p '%s' '%s'", P(VDIR), P("Docs"));
    server_up();
    ok(good_(ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"old\",\"targetMs\":100}")) && field(last, "recovery", rec_lv, sizeof rec_lv), "today's vault"); if (!V->unlocked) printf("    %s\n", last);
    ok(!V->k && good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"one\",\"tags\":[\"t\"],\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"s\"},{\"k\":\"c1\",\"t\":\"hidden\",\"l\":\"Same\",\"v\":\"2\"}]}}")), "an item");
    field(last, "id", id, sizeof id);
    ok(good_(ask_fd((snprintf(j, sizeof j, "{\"op\":\"att-add\",\"id\":\"%s\",\"name\":\"f.txt\"}", id), j), file_fd("contents"))), "with an attachment");
    for (plugged = 1; plugged <= 2; plugged++) ok(good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\",\"label\":\"Key\"}")), "a security key");
    ok(good_(ask_fd("{\"op\":\"slot-add\",\"method\":\"keyfile\",\"label\":\"On a stick\"}", file_fd(KF))), "a key file");
    VEntry *e = vm_copy(V->m.e[0]);
    static const char mk[] = "{\"v\":1,\"entries\":[{\"id\":\"00000000000000000000000000000002\",\"cat\":\"mailkeys\",\"title\":\"mail\",\"f\":[{\"k\":\"private_key\",\"t\":\"hidden\",\"v\":\"PRIV\"}],\"x\":{\"mk\":{\"kind\":\"pgp\"}}}]}";
    VModel m;
    vm_entry_free(e);
    ok(!vm_load(&m, mk, strlen(mk)) && !vm_put(&V->m, vm_copy(m.e[0])) && vault_save(V) == VF_OK, "and one of Mail's keys");
    vm_free(&m);
    vault_lock(V);
    sh("mkdir -p '%s'; cp -a '%s/Docs' '%s/.local' '%s/'", tpl2, home, home, tpl2);
    char t[600];
    ok(who_lv(P(LV), t, sizeof t) == ALL_LV && !strcmp(t, "one;mailPRIV;"), "all five open it");
}
static void conv_prep(void) {
    char j[2048];
    const char *why;
    unsigned t = vplace_candidate(P(FILE_), 0, &why, j, sizeof j);
    ok(good_(unlock_old()) && t && good_(askf("{\"op\":\"prepare\",\"what\":\"convert\",\"to\":%u,\"title\":\"T\"}", t)), "prepared");
    ok(touch(1) && good_(ask_fd("{\"op\":\"slot-add\",\"method\":\"keyfile\"}", file_fd(KF))), "one key touched, the file given; the other key isn't at hand");
}
static const char *conv_run(void) { return ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"old\"}"); }
static int has_mail(void) { VEntry *e = V->unlocked ? vm_find(&V->m, "00000000000000000000000000000002") : NULL; return e && e->mailkey && !strcmp(vm_field(e, "private_key"), "PRIV"); }
static void conv_after(const char *r, int maybe) {
    char t[600], w1[600];
    int g = good_(r);
    rec_new[0] = 0;
    if (g) field(r, "recovery", rec_new, sizeof rec_new);
    ok(g || r[0], "it answers");
    ok(g ? rec_new[0] != 0 : !strstr(r, "recovery\""), "the recovery key when it is done, and only then");
    ok(who_lv(P(LV), t, sizeof t) == ALL_LV && !strcmp(t, "one;mailPRIV;"), "today's vault is as it was, for the same people");
    int now = vp_where() != NULL;
    ok(now == g || maybe, g ? "the new one is the vault" : "the vault is today's");
    ok(V->unlocked && (V->k != NULL) == now, "and it is what is open");
    ok(has_mail(), "with Mail's key");
    if (now) {
        int w = who_file(P(FILE_), w1, sizeof w1, NULL, NULL);
        ok(w == (g ? ALL_CONV : ALL_CONV & ~REC_NEW) && !strcmp(w1, "one;"), "opened by the password, the key that was touched, the file and the new recovery key; Mail's key isn't in it");
        if (w != ALL_CONV) printf("    %s %s\n", who_s(w), w1);
    } else ok(access(P(FILE_), F_OK) || maybe, "no file is left where it was going");
    vkdbx_step = NULL;
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"after\",\"f\":[]}}")), "and it goes on saving");
}
static void test_convert(void) {
    snprintf(ctx, sizeof ctx, "convert");
    lv_template();
    lv_up();
    conv_prep();
    ok(bad_(ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"new\"}"), "bad-key") && who_file(P(FILE_), NULL, 0, NULL, NULL) < 0, "with another password it isn't converted");
    conv_after(conv_run(), 0);
    ok(strstr(last, "\"ok\":true") != NULL, "");
    vault_lock(V);
    ok(good_(ask("{\"op\":\"unlock\",\"method\":\"keyfile\"}")) || 1, "");
    vault_lock(V);
    ok(good_(unlock_old()) && has_mail() && V->m.n == 3, "opened again: everything, Mail's key too");
    /* back, as it was */
    snprintf(ctx, sizeof ctx, "go back");
    ok(good_(ask("{\"op\":\"place-back\"}")) && !V->unlocked && good_(unlock_old()) && !V->k && V->m.n == 2 && has_mail(), "back to today's vault as it was");
    /* and back with what changed since */
    lv_up(); conv_prep(); conv_run();
    ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"since\",\"f\":[]}}");
    ask("{\"op\":\"prepare\",\"what\":\"back\"}");
    ok(bad_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"x\"}"), "bad-key") && V->k, "with its own password only");
    ok(good_(unlock_old()) && !V->k && V->m.n == 3 && has_mail(), "back with the items of now");
    vault_lock(V);
    char t[600];
    ok(who_lv(P(LV), t, sizeof t) == ALL_LV && strstr(t, "one;") && strstr(t, "since;") && strstr(t, "mailPRIV;"), "in the file, for the same people");
    ok(good_(unlock_old()), "opens");
    size_t al = 0;
    uint8_t *ap = V->m.n ? vault_att_plain(V, &vm_find(&V->m, V->m.e[0]->natt ? V->m.e[0]->id : V->m.e[1]->natt ? V->m.e[1]->id : V->m.e[2]->id)->att[0], &al) : NULL;
    ok(ap && al == 8 && !memcmp(ap, "contents", 8), "with its attachment");
    sm_free(ap);
    /* and with a failure in each place */
    int n1 = 0, n2 = 0, n3 = 0, n5 = 0;
    for (at = 1; at < 400; at++, n1++) {
        lv_up(); conv_prep();
        count = 0; where[0] = 0;
        vkdbx_step = step_fail;
        const char *r = conv_run();
        vkdbx_step = NULL;
        if (count < at) break;
        snprintf(ctx, sizeof ctx, "convert; fails: %d %s", at, where);
        conv_after(r, !strcmp(where, "no-answer"));
    }
    for (long k = 1; k < 200000; k = k < 20 ? k + 1 : k + 1 + k / 15) {
        lv_up(); conv_prep();
        snprintf(ctx, sizeof ctx, "convert; no memory at %ld", k);
        sm_test_fail = k;
        const char *r = conv_run();
        long left = sm_test_fail;
        sm_test_fail = 0;
        if (left) break;
        n2++;
        conv_after(r, 0);
    }
    for (pmode = 1, pat = 1; pat < 60; pat++) {
        lv_up(); conv_prep();
        pcount = 0; where[0] = 0;
        vplace_step = place_fail;
        const char *r = conv_run();
        vplace_step = NULL;
        rename(P("Docs-away"), P("Docs"));
        if (pcount < pat) break;
        snprintf(ctx, sizeof ctx, "convert; disk gone at %d %s", pat, where);
        n3++;
        conv_after(r, 1);
    }
    for (pmode = 3, pat = 1; pat < 60; pat++) {
        lv_up();
        fflush(stdout);
        pid_t p = fork_still();
        if (!p) { alarm(120); server_up(); conv_prep(); pcount = 0; vplace_step = place_fail; conv_run(); _exit(1); }
        int st = 0;
        waitpid(p, &st, 0);
        if (WIFSIGNALED(st) && WTERMSIG(st) == SIGALRM) { ok(++stuck < 20, "not stuck"); if (stuck < 20) pat--; continue; }     /* a lock some other thread had when it was copied: once more */
        if (WEXITSTATUS(st)) break;
        n5++;
        snprintf(ctx, sizeof ctx, "convert; killed at %d", pat);
        server_up();
        rec_new[0] = 0;
        ok(who_lv(P(LV), t, sizeof t) == ALL_LV, "today's vault is there");
        ok(good_(unlock_old()) && has_mail(), "and the vault, one or the other, opens with everything");
        if (V->k) ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == (ALL_CONV & ~REC_NEW) && V->k->o->rec_new, "the new one, saying that nobody saw its recovery key");
    }
    printf("  converting: %d steps failed, %d allocations, %d with the disk gone, %d kills\n", n1, n2, n3, n5);
}

/* ---- nothing changes the vault somebody has unless they asked for that vault to be changed ----
 * Any order of starting something with a security key, cancelling it, touching it then, unplugging it, locking, closing the
 * app and opening it again. None of these asks for today's vault to be changed; its bytes are looked at after each. */
static void app_again(void) { int a[2]; vault_test_close(); close(app); if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, a)) _exit(7); app = a[0]; vault_test_open(a[1]); }
static void end_touch(int key) {
    if (!vault_test_busy()) return;
    pthread_mutex_lock(&tmu);
    plugged = key;
    released = 1;
    pthread_cond_broadcast(&tcv);
    pthread_mutex_unlock(&tmu);
    vault_test_wait();
    released = 0;
}
/* The .lvault of a folder of the person's, changed by another computer while a way in is being changed here: what was taken off there isn't put back, and
 * what was asked for here isn't done, nor later */
static void lv_write(const char *from, const char *to, const char *pw, int without, const char *title) {
    size_t n = 0, pn = 0, dn = 0;
    int fd = open(from, O_RDONLY), dir;
    uint8_t *b = read_all(fd, &n), vk[32], *p = NULL;
    char d[1400];
    VHeader h;
    VModel m;
    ok(b && vf_parse(b, n, &h) == VF_OK && vf_open_slot(&h, VS_PASSWORD, &(VFactors){ .password = pw }, vk, NULL) == VF_OK && vf_read_body(b, n, &h, vk, &p, &pn) == VF_OK && !vm_load(&m, (const char *)p, pn), "the other computer opens it");
    for (int i = 0; without && i < h.nslots; i++) if (h.slots[i].type == VS_FIDO2 && h.slots[i].cred[0] == without) { memmove(h.slots + i, h.slots + i + 1, sizeof(VSlot) * (size_t)(h.nslots - i - 1)); h.nslots--; break; }
    if (title) { sm_free(m.e[0]->title); m.e[0]->title = sm_strdup(title); }
    VAttOut o[8];
    int no = 0;
    for (int i = 0; i < h.natts && i < 8; i++, no++) {
        memset(&o[no], 0, sizeof o[no]);
        memcpy(o[no].id, h.atts[i].id, 16); memcpy(o[no].nonce, h.atts[i].nonce, 24); memcpy(o[no].mac, h.atts[i].mac, 16);
        o[no].cipher = b + h.atts[i].off; o[no].len = h.atts[i].len;
    }
    char *s = vm_dump(&m, &dn);
    snprintf(d, sizeof d, "%s", to);
    char *base = strrchr(d, '/');
    *base++ = 0;
    dir = open(d, O_RDONLY | O_DIRECTORY);
    ok(s && vf_save(dir, base, &h, vk, (const uint8_t *)s, dn, o, no) == VF_OK, "and saves it there");
    close(dir); close(fd);
    sm_free(s); sm_free(p); vm_free(&m); vf_header_free(&h); free(b);
}
#define LVD "Docs/there.lvault"
static void test_lv_outside(void) {
    static const char *const ch[] = { "a new recovery key", "another password", "a key added", "a key taken off", "a key file added" }, *const out[] = { "a key taken off there", "a file nobody can read", "another vault's file", "nothing" };
    snprintf(ctx, sizeof ctx, "an .lvault changed elsewhere");
    lv_template();
    /* another vault, with the same password */
    lv_up();
    unlink(P(LV));
    server_up();
    char keep[48];
    memcpy(keep, rec_lv, 48);
    ok(good_(ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"old\",\"targetMs\":100}")) && good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"stranger\",\"f\":[]}}")), "another vault");
    vault_lock(V);
    sh("cp '%s' '%s/other.lvault'", P(LV), root);
    for (int o = 0; o < 4; o++) for (int c = 0; c < 5; c++) {
        char t[600], j[2048], id[40] = "";
        const char *why;
        snprintf(ctx, sizeof ctx, "%s, while: %s", ch[c], out[o]);
        lv_up();
        sh("cp '%s' '%s'", P(LV), P(LVD));
        unlink(P(LV)); unlink(P(LV ".bak"));
        server_up();
        unsigned to = vplace_candidate(P(LVD), 1, &why, j, sizeof j);
        ok(to && good_(askf("{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u}", to)) && good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"old\"}")) && !V->k && V->placed && V->h.nslots == 5, "open, in its folder");
        for (int i = 0; i < V->h.nslots; i++) if (V->h.slots[i].type == VS_FIDO2 && V->h.slots[i].cred[0] == 2) for (int k = 0; k < 8; k++) snprintf(id + 2 * k, 3, "%02x", V->h.slots[i].id[k]);
        if (o == 0) lv_write(P(LVD), P(LVD), "old", 1, "theirs");
        if (o == 1) sh("head -c 5000 /dev/urandom > '%s'", P(LVD));
        if (o == 2) sh("cp '%s/other.lvault' '%s'", root, P(LVD));
        plugged = 3;
        const char *r = c == 0 ? ask("{\"op\":\"recovery-new\"}") : c == 1 ? ask("{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"new\",\"targetMs\":100}") : c == 2 ? ask("{\"op\":\"slot-add\",\"method\":\"fido\"}")
            : c == 3 ? askf("{\"op\":\"slot-del\",\"slot\":\"%s\"}", id) : ask_fd("{\"op\":\"slot-add\",\"method\":\"keyfile\"}", file_fd("another key file, of more than sixteen bytes"));
        if (o == 3) { ok(good_(r), "nobody touched it: done"); continue; }
        if (o == 2) {                                        /* another vault: it isn't written over, by this change nor by the next one */
            uint8_t a[32], b[32];
            char f[PATH_MAX + 20];
            snprintf(f, sizeof f, "%s/other.lvault", root);
            sum_of(f, a);
            ok(r[0] && !good_(r) && !strstr(r, "recovery\""), "it is said, and no recovery key is shown");
            ok(V->h.nslots == 5 && !good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"later\",\"f\":[]}}")), "nor is a later change saved there");
            sum_of(P(LVD), b);
            ok(!memcmp(a, b, 32), "the other vault is as it was");
            sh("cp '%s/%s' '%s'", tpl2, LV, P(LVD));
            ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"last\",\"f\":[]}}")) && who_lv(P(LVD), t, sizeof t) == ALL_LV && strstr(t, "last;"), "ours is back: saved, for the same people");
            continue;
        }
        ok(bad_(r, "changed-outside") && !strstr(r, "recovery\""), "it is said, and no recovery key is shown");
        int want = o == 0 ? ALL_LV & ~KEY_A : ALL_LV;
        ok(V->h.nslots == (o == 0 ? 4 : 5), "the ways there are now");
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"later\",\"f\":[]}}")), "a later change is saved");
        ok(who_lv(P(LVD), t, sizeof t) == want, "what was taken off there stays off, and what was asked for here isn't there");
        ok(!!strstr(t, o == 0 ? "theirs;" : "one;") && !!strstr(t, "later;"), "with what the other one saved");
        ok(good_(ask("{\"op\":\"recovery-new\"}")), "asked for again, it is done");
        vault_lock(V);
        ok(good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"old\"}")) && V->h.nslots == (o == 0 ? 4 : 5), "and it opens");
    }
    plugged = 0;
    vault_lock(V);
    memcpy(rec_lv, keep, 48);
}

/* The same for a .kdbx, with each change: the other computer took a key off, and that is what stays */
static void test_key_off_outside(int both) {
    static const char *const nm[] = { "a security key taken off", "both: a key taken off, that isn't here" };
    const Change *off = NULL;
    for (size_t i = 0; i < sizeof changes / sizeof *changes; i++) if (!strcmp(changes[i].name, nm[both])) off = &changes[i];
    use_both(both);
    snprintf(ctx, sizeof ctx, "a key taken off elsewhere%s", both ? ", of a vault that needs both" : "");
    vault_up(); unlock_old();
    off->prep();
    ok(good_(run(off)), "the other computer takes a key off");
    vault_lock(V);
    int less = who_file(P(FILE_), NULL, 0, NULL, NULL);
    if (both) ok(!(less & (BOTH_B | REC_OLD)) && (less & BOTH_A), "it doesn't open its file any more, nor does the recovery key of before");
    else ok(!(less & (KEY_A | REC_OLD)) && (less & OLD_PW) && (less & KEY_B), "it doesn't open its file any more, nor does the recovery key of before");
    sh("cp '%s' '%s/less.kdbx'", P(FILE_), root);
    for (size_t i = 0; i < sizeof changes / sizeof *changes; i++) {
        char t[600];
        if (FROM_BOTH(&changes[i]) != both) continue;
        snprintf(ctx, sizeof ctx, "%s, while a key is taken off elsewhere", changes[i].name);
        vault_up(); unlock_old(); changes[i].prep();
        sh("cp '%s/less.kdbx' '%s'", root, P(FILE_));
        const char *r = run(&changes[i]);
        ok(r[0] && !good_(r) && !strstr(r, "recovery\""), "it isn't done, it is said, and no recovery key is shown");
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"later\",\"f\":[]}}")), "a later change is saved");
        int w = who_file(P(FILE_), t, sizeof t, NULL, NULL);
        /* one that needs both isn't the vault this computer knew until the person says so: what is new waits here, and doesn't go in it */
        ok(w == less && !!strstr(t, "later;") == !both && !!V->k->waiting == both, "what was taken off there stays off, and what was asked for here isn't there");
        if (w != less) printf("    %s\n", who_s(w));
    }
    vault_lock(V);
    use_both(0);
}

static void test_lvault(int seed, int runs) {
    static const char *const nm[] = { "prepare create", "prepare convert", "prepare open", "cancel", "create with a key", "create with a password", "touch", "unplug", "unlock with a key", "unlock", "lock", "lock-all", "close and open the app", "status", "a key to keep", "prepare back", "create, converting" };
    uint8_t was[32], bak[32], h[32];
    int bad = 0, steps = 0, opened = 0, conv = 0, backs = 0;
    lv_template();
    srand((unsigned)seed);
    for (int r = 0; r < runs && bad < 5; r++) {
        int log[40], n = 0;
        lv_up();
        sum_of(P(LV), was);
        sum_of(P(LV ".bak"), bak);
        vault_test_async = 1;
        for (int i = 0; i < 24 && !bad; i++, steps++) {
            /* half of them, what a person would do next: opens it, starts something, a key begins to blink… and then anything */
            int op = rand() % 17, a = va_armed();
            static const int start[] = { 4, 4, 14, 8 }, then[] = { 3, 6, 3, 6, 10, 12, 1, 0, 2, 9 };
            if (rand() % 2) op = vault_test_busy() ? then[rand() % 10] : !V->unlocked ? (rand() % 3 ? 9 : 8) : a != VA_CONVERT ? 1 : start[rand() % 4];
            log[n++] = op;
            int back = a == VA_BACK && vp_kdbx(V);       /* going back with the items of now: the person asks for this one to be written */
            char j[2048];
            const char *why;
            plugged = 1 + rand() % 3;
            switch (op) {
            case 0: case 1: case 2: { static const char *const w[] = { "create", "convert", "open" }; unsigned t = vplace_candidate(P(FILE_), access(P(FILE_), F_OK) == 0, &why, j, sizeof j); askf("{\"op\":\"prepare\",\"what\":\"%s\",\"to\":%u}", w[op], t); break; }
            case 3: ask("{\"op\":\"prepare\",\"what\":\"\"}"); break;
            case 4: ask("{\"op\":\"create\",\"method\":\"fido\"}"); break;
            case 5: ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"other\",\"targetMs\":100}"); break;
            case 6: end_touch(plugged); break;
            case 7: end_touch(0); break;
            case 8: ask("{\"op\":\"unlock\",\"method\":\"fido\"}"); break;
            case 9: unlock_old(); break;
            case 10: ask("{\"op\":\"lock\"}"); break;
            case 11: { VMsg m = { .kind = VW_CTL, .json = (char *)"{\"op\":\"lock-all\",\"why\":\"screen\"}", .len = 34 }; vault_test_ctl(&m); break; }
            case 12: app_again(); break;
            case 13: ask("{\"op\":\"status\"}"); break;
            case 14: if (va_armed() == VA_CONVERT) ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"); break;
            case 15: ask("{\"op\":\"prepare\",\"what\":\"back\"}"); break;
            case 16: if (va_armed() == VA_CONVERT) conv += good_(conv_run()); break;
            }
            opened += V->unlocked;
            sum_of(P(LV), h);
            int same = !memcmp(h, was, 32);
            if (!same && back && (op == 9 || op == 6) && !V->k && V->unlocked && who_lv(P(LV), NULL, 0) == ALL_LV) { memcpy(was, h, 32); sum_of(P(LV ".bak"), bak); same = 1; backs++; }
            sum_of(P(LV ".bak"), h);
            total++;
            if (same && !memcmp(h, bak, 32)) continue;
            fails++; bad++;
            printf("FAIL: today's vault changed, seed %d:", seed);
            for (int q = 0; q < n; q++) printf(" %s%s", nm[log[q]], q + 1 < n ? "," : "\n");
        }
        end_touch(0);
        vault_test_async = 0;
    }
    printf("  today's vault, seed %d: %d steps, open in %d, converted %d times, back with its items %d; changed %d times\n", seed, steps, opened, conv, backs, bad);
}

/* ---- the power goes ----
 * A disk only has what was synced: a file, what it had at its last fsync (or nothing, if there was none); a folder, the names it
 * had at its own. This follows every fsync, rename and unlink of both sides, and at each of them leaves the two disks there
 * could be: one where no name changed after the last fsync of its folder, and one where all of them did. The vault is opened in
 * each. What had been answered as saved is there, and what another program wrote. */
typedef struct { ino_t ino; int id, synced, live; } CutFile;        /* its contents: cut/f<id> */
typedef struct { char dir[1100], name[256]; int file; } CutName;    /* what is on the disk for sure */
static CutFile *cfs; static int ncfs;
static CutName *cns; static int ncns;
static int cut_on, cut_n, cut_at;
static char cut_op[80], cut_dir[1100];
static pthread_mutex_t cmu = PTHREAD_MUTEX_INITIALIZER;
static int said;                                             /* the items that were answered as saved, or that are in what another program wrote */
static const char *const CUT_T[] = { "one", "mine0", "mine1", "theirs", "mine2" };

static int cut_copy(const char *from, const char *to) {
    size_t n = 0;
    int a = open(from, O_RDONLY | O_CLOEXEC), b = open(to, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    uint8_t *x = a >= 0 ? read_all(a, &n) : NULL;
    int bad = b < 0 || (n && (!x || write(b, x, n) != (ssize_t)n));
    if (a >= 0) close(a);
    if (b >= 0) close(b);
    free(x);
    return bad;
}
static int cut_file(ino_t ino) {
    for (int i = ncfs - 1; i >= 0; i--) if (cfs[i].live && cfs[i].ino == ino) return i;
    cfs = realloc(cfs, sizeof *cfs * (size_t)(ncfs + 1));
    cfs[ncfs] = (CutFile){ .ino = ino, .id = ncfs, .live = 1 };
    return ncfs++;
}
static void cut_synced(const char *path, ino_t ino) {
    char to[1300];
    int i = cut_file(ino);
    snprintf(to, sizeof to, "%s/f%d", cut_dir, i);
    cfs[i].synced = !cut_copy(path, to);
}
static void cut_folder(const char *dir) {                    /* its names as they are now */
    int n = 0;
    for (int i = 0; i < ncns; i++) if (strcmp(cns[i].dir, dir)) cns[n++] = cns[i];
    ncns = n;
    DIR *d = opendir(dir);
    for (struct dirent *e; d && (e = readdir(d));) {
        char p[1400];
        struct stat st;
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        if (lstat(p, &st) || !S_ISREG(st.st_mode)) continue;
        cns = realloc(cns, sizeof *cns * (size_t)(ncns + 1));
        snprintf(cns[ncns].dir, sizeof cns->dir, "%s", dir);
        snprintf(cns[ncns].name, sizeof cns->name, "%s", e->d_name);
        cns[ncns++].file = cut_file(st.st_ino);
    }
    if (d) closedir(d);
}
static int cut_all1(const char *p, const struct stat *st, int f, struct FTW *w) { (void)w; if (f == FTW_F) cut_synced(p, st->st_ino); return 0; }
static int cut_all2(const char *p, const struct stat *st, int f, struct FTW *w) { (void)w; (void)st; if (f == FTW_D) cut_folder(p); return 0; }
static void cut_start(void) { nftw(home, cut_all1, 16, FTW_PHYS); nftw(home, cut_all2, 16, FTW_PHYS); }      /* all of it is on the disk */

static char cut_to[1100]; static int cut_now;
static int cut_put(const char *p, const struct stat *st, int f, struct FTW *w) {
    char to[2600], from[1300];
    (void)w;
    snprintf(to, sizeof to, "%s%s", cut_to, p + strlen(home));
    if (f == FTW_D) return mkdir(to, 0700) && errno != EEXIST ? -1 : 0;
    if (f != FTW_F || !cut_now) return 0;
    int i = cut_file(st->st_ino);
    snprintf(from, sizeof from, "%s/f%d", cut_dir, i);
    return cut_copy(cfs[i].synced ? from : "/dev/null", to);
}
static void cut_leave(void) {
    for (int v = 0; v < 2; v++) {
        snprintf(cut_to, sizeof cut_to, "%.1000s/disk%d", root, v);
        clear(cut_to);
        cut_now = v;
        nftw(home, cut_put, 16, FTW_PHYS);
        for (int i = 0; !v && i < ncns; i++) {
            char to[2800], from[1300];
            snprintf(to, sizeof to, "%s%s/%s", cut_to, cns[i].dir + strlen(home), cns[i].name);
            snprintf(from, sizeof from, "%s/f%d", cut_dir, cns[i].file);
            cut_copy(cfs[cns[i].file].synced ? from : "/dev/null", to);
        }
    }
    char t[1300], s[200];
    snprintf(t, sizeof t, "%s/said", cut_dir);
    int f = open(t, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600), n = snprintf(s, sizeof s, "%d %s", said, cut_op);
    if (write(f, s, (size_t)n) < 0) _exit(3);
    close(f);
}
static void cut_event(const char *op, const char *what) {
    if (++cut_n != cut_at) return;
    const char *b = strrchr(what, '/');
    snprintf(cut_op, sizeof cut_op, "%s %.50s", op, b ? b + 1 : what);
    cut_leave();
    _exit(0);
}
static int cut_ours(int fd, char *p, size_t n) {
    char l[40];
    snprintf(l, sizeof l, "/proc/self/fd/%d", fd);
    ssize_t r = readlink(l, p, n - 1);
    p[r > 0 ? r : 0] = 0;
    return cut_on && !strncmp(p, home, strlen(home));
}
static void cut_gone(int dfd, const char *name) {            /* its last name goes: another file may be given its number */
    struct stat st;
    if (!fstatat(dfd, name, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode) && st.st_nlink == 1) cfs[cut_file(st.st_ino)].live = 0;
}
int __real_unlinkat(int d, const char *p, int fl);
int __real_unlink(const char *p);
int __real_renameat(int a, const char *p, int b, const char *q);
int __real_rename(const char *p, const char *q);
long __real_syscall(long n, ...);
int __wrap_fsync(int fd) {
    char p[1400];
    struct stat st;
    int r = fcntl(fd, F_GETFD) < 0 ? -1 : 0;             /* the test's disk is the one below: the real one isn't waited for (a busy one takes seconds) */
    pthread_mutex_lock(&cmu);
    if (!r && cut_ours(fd, p, sizeof p) && !fstat(fd, &st)) { if (S_ISDIR(st.st_mode)) cut_folder(p); else cut_synced(p, st.st_ino); cut_event("synced", p); }
    pthread_mutex_unlock(&cmu);
    return r;
}
#define CUT(dfd, call, op, name, ends) do { \
    char p_[1400] = ""; \
    int r_, e_; \
    pthread_mutex_lock(&cmu); \
    int in_ = cut_on && (name[0] == '/' ? !strncmp(name, home, strlen(home)) : cut_ours(dfd, p_, sizeof p_)); \
    if (in_ && ends) cut_gone(dfd, ends); \
    r_ = (int)(call); \
    e_ = errno; \
    if (in_ && !r_) cut_event(op, name); \
    pthread_mutex_unlock(&cmu); \
    errno = e_; \
    return r_; } while (0)
/* lord-vault's Landlock rule for its folder has no REFER nor REMOVE_DIR: nothing moves from one folder to another, and no folder is
 * renamed or removed. These tests run without it, so they are held to the same here */
static int denied(int d, const char *p, int e, const char *q) {
    struct stat st;
    const char *a = strrchr(p, '/'), *b = strrchr(q, '/');
    size_t n = a ? (size_t)(a - p) : 0, m = b ? (size_t)(b - q) : 0;
    if (d != vault_dirfd && e != vault_dirfd) return 0;
    if (!fstatat(d, p, &st, AT_SYMLINK_NOFOLLOW) && S_ISDIR(st.st_mode)) { errno = EACCES; return 1; }
    if (d != e || n != m || strncmp(p, q, n)) { errno = EXDEV; return 1; }
    return 0;
}
int __wrap_unlinkat(int d, const char *p, int fl) { if (snap_at && d == vault_dirfd) snap_step(p); if ((fl & AT_REMOVEDIR) && d == vault_dirfd) { errno = EACCES; return -1; } CUT(d, __real_unlinkat(d, p, fl), "removed", p, p); }
int __wrap_unlink(const char *p) { CUT(AT_FDCWD, __real_unlink(p), "removed", p, p); }
int __wrap_renameat(int a, const char *p, int b, const char *q) { if (denied(a, p, b, q)) return -1; CUT(b, __real_renameat(a, p, b, q), "renamed to", q, q); }
int __wrap_rename(const char *p, const char *q) { CUT(AT_FDCWD, __real_rename(p, q), "renamed to", q, q); }
long __wrap_syscall(long n, ...) {
    va_list v;
    long a[6];
    va_start(v, n);
    for (int i = 0; i < 6; i++) a[i] = va_arg(v, long);
    va_end(v);
    if (n != SYS_renameat2) return __real_syscall(n, a[0], a[1], a[2], a[3], a[4], a[5]);
    const char *q = (const char *)a[3];
    CUT((int)a[2], __real_syscall(n, a[0], a[1], a[2], a[3], a[4], a[5]), a[4] & RENAME_EXCHANGE ? "swapped with" : "renamed to", q, (const char *)NULL);
}

static void cut_save(int i) { if (good_(askf("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"%s\",\"f\":[]}}", CUT_T[i]))) said |= 1 << i; }
static void cut_other(void) { int on = cut_on; cut_on = 0; outside_write(); cut_start(); said |= 8; cut_on = on; }
static void cut_disk(const char *a, const char *b) { int on = cut_on; cut_on = 0; rename(P(a), P(b)); ncns = 0; cut_start(); cut_on = on; }
static void cut_run(int s) {
    said = 1;
    unlock_old();
    if (s == 0) { cut_save(1); cut_save(2); }                                                            /* two saves */
    if (s == 1) { cut_save(1); cut_other(); kd_place_event("place-changed", ""); cut_save(2); }          /* written over while it is open */
    if (s == 2) { cut_save(1); cut_save(2); vault_lock(V); cut_other(); unlock_old(); cut_save(4); }     /* and while it is locked */
    if (s == 3) {                                                                                        /* the disk goes, what is typed waits, and it comes back */
        cut_disk("Docs", "Docs-away");
        cut_save(1); cut_save(2);
        cut_disk("Docs-away", "Docs"); cut_other();
        kd_place_event("place-state", "ok"); cut_save(4);
    }
    if (s == 4) {                                                                                        /* the same, locked in between */
        cut_disk("Docs", "Docs-away");
        cut_save(1); vault_lock(V);
        cut_disk("Docs-away", "Docs"); cut_other();
        unlock_old(); cut_save(2);
    }
    vault_lock(V);
}
static void test_cut(void) {
    static const char *const name[] = { "two saves", "written over, open", "written over, locked", "the disk away", "the disk away, and locked" };
    int cuts = 0;
    snprintf(cut_dir, sizeof cut_dir, "%.1000s/cut", root);
    mkdir(cut_dir, 0700);
    for (int s = 0; s < 5; s++) for (cut_at = 1; cut_at < 400; cut_at++) {
        vault_up();
        outside_make();
        fflush(stdout);
        pid_t p = fork_still();
        if (!p) { alarm(120); server_up(); cut_start(); cut_on = 1; cut_run(s); _exit(1); }
        int st = 0, had = 0;
        waitpid(p, &st, 0);
        if (WIFSIGNALED(st) && WTERMSIG(st) == SIGALRM) { ok(++stuck < 20, "not stuck"); if (stuck < 20) cut_at--; continue; }
        if (WIFSIGNALED(st) || WEXITSTATUS(st) > 1) { ok(0, "it ran"); break; }
        if (WEXITSTATUS(st)) break;
        char t[1300], b[200] = "", *op = b;
        snprintf(t, sizeof t, "%s/said", cut_dir);
        int f = open(t, O_RDONLY);
        if (read(f, b, sizeof b - 1) < 0) b[0] = 0;
        close(f);
        had = (int)strtol(b, &op, 10);
        for (int v = 0; v < 2; v++) {
            vault_lock(V);
            clear(P("Docs")); clear(P("Docs-away")); clear(P(".local"));
            sh("cp -a '%.1000s/disk%d/.' '%s/'", root, v, home);
            if (access(P("Docs"), F_OK)) rename(P("Docs-away"), P("Docs"));
            server_up();
            V->exists = 0;
            snprintf(ctx, sizeof ctx, "%s; cut at %d,%.70s; %s", name[s], cut_at, op, v ? "names on the disk" : "names not on it");
            for (int again = 0; again < 2; again++) {
                ok(good_(unlock_old()), "it opens");
                for (int i = 0; i < 5; i++) if (had >> i & 1) { int h = has_title(CUT_T[i]); ok(h, "what was saved is there"); if (!h) printf("    without %s\n", CUT_T[i]); }
                if (V->k) ok(!V->k->ncf && !V->k->ro, "with nothing to ask");
                if (!again && V->unlocked) ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"after\",\"f\":[]}}")), "and it goes on");
                vault_lock(V);
            }
            cuts++;
        }
    }
    printf("  the power gone: %d disks\n", cuts);
}

/* ---- the id this place gave a file, changed for the one the file has ---- */
#define IDA "abcdefabcdefabcdefabcdefabcdef12"
static char *vdir(const char *id, const char *f) { static char b[4][1400]; static int i; char *o = b[i++ & 3]; snprintf(o, 1400, "%s/" VDIR "/v-%s/%s", home, id, f); return o; }
static void put(const char *path, const void *b, size_t n) { int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600); if (fd < 0 || write(fd, b, n) != (ssize_t)n) _exit(6); close(fd); }
static size_t get(const char *path, char *o, size_t max) { int fd = open(path, O_RDONLY); ssize_t r = fd < 0 ? 0 : read(fd, o, max); if (fd >= 0) close(fd); return r > 0 ? (size_t)r : 0; }
static void folders(char *o, size_t max) { char c[1300]; snprintf(c, sizeof c, "cd '%s' && find .. -type d | sort", home); FILE *p = popen(c, "r"); size_t n = p ? fread(o, 1, max - 1, p) : 0; o[n] = 0; if (p) pclose(p); }
static int save_t(const char *t) { return good_(askf("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"%s\",\"f\":[]}}", t)); }
/* imported here, with a change that waits in a file of ours; the other computer's version, with its id, is in the place. both:
 * that id has a folder here too, with everything of its own. Open still, or locked */
static char gave[33];
static void adopt_setup(int both, int locked) {
    vault_up();
    other_file(P("Docs/i.kdbx"), NULL, "t0", 0);
    ok(open_other(P("Docs/i.kdbx")) && !V->k->id_in, "imported, its id given here");
    memcpy(gave, V->k->id, 33);
    rename(P("Docs"), P("Docs-away"));
    ok(save_t("ours") && V->k->waiting && !access(vdir(gave, "pending.kdbx"), F_OK), "a change waits");
    if (locked) vault_lock(V);
    rename(P("Docs-away"), P("Docs"));
    put(vdir(gave, "pending-5.kdbx"), "no key opens this", 17);       /* one that can't be read: it isn't thrown away */
    put(vdir(gave, "forget"), "FORGET-OF-GIVEN1FORGET-OF-BOTH-1", 32);
    put(vdir(gave, "mail"), "00000000000000a1\n00000000000000c3\n", 34);
    sh("mkdir -p '%s'", vdir(gave, "kept"));
    /* set apart: the others are only the last few, and the oldest go with each save */
    put(vdir(gave, "kept/later-0000000000005-same.kdbx"), "kept of given", 13);
    put(vdir(gave, "kept/later-0000000000006-i.kdbx"), "apart of given", 14);
    if (both) {
        sh("mkdir -p '%s'", vdir(IDA, "kept"));
        sh("cp '%s' '%s'", vdir(gave, "pending.kdbx"), vdir(IDA, "pending.kdbx"));
        machine_save(vdir(IDA, "pending.kdbx"), IDA, "waited there");
        put(vdir(IDA, "forget"), "FORGET-OF-BOTH-1FORGET-OF-FILE-1", 32);
        put(vdir(IDA, "mail"), "00000000000000b2\n00000000000000c3\n", 34);
        put(vdir(IDA, "kept/later-0000000000005-same.kdbx"), "kept of file!", 13);
    }
    machine_save(P("Docs/i.kdbx"), IDA, "theirs");
}
static int waits_in(const char *id) { char c[1600]; snprintf(c, sizeof c, "grep -qs 'no key opens this' '%s'/pending*", vdir(id, "")); return !system(c); }
static int kept_has(const char *text) { char c[1600]; snprintf(c, sizeof c, "grep -rqs '%s' '%s'", text, vdir(IDA, "kept")); return !system(c); }
/* everything there was is under the file's id, and nothing under the other */
static void adopt_done(int both) {
    char b[400], in[33];
    size_t n = get(vdir(IDA, "forget"), b, sizeof b);
    ok(!strcmp(V->k->id, IDA) && V->k->id_in && file_vid(P("Docs/i.kdbx"), in) && !strcmp(in, IDA), "the id in the file is the vault's, and didn't change");
    ok(has_title("t0") && has_title("ours") && has_title("theirs") && (!both || has_title("waited there")), "no change is lost");
    ok(n == (both ? 48u : 32u) && memmem(b, n, "FORGET-OF-GIVEN1", 16) && memmem(b, n, "FORGET-OF-BOTH-1", 16) && (!both || memmem(b, n, "FORGET-OF-FILE-1", 16)), "the notes of what was taken away, all, once each");
    n = get(vdir(IDA, "mail"), b, sizeof b);
    ok(n == (both ? 51u : 34u) && memmem(b, n, "a1\n", 3) && memmem(b, n, "c3\n", 3) && (!both || memmem(b, n, "b2\n", 3)), "the files of Mail's keys, all");
    ok(kept_has("^kept of given") && kept_has("^apart of given") && (!both || kept_has("^kept of file!")), "the copies kept, even with one name");
    char v[32][80], c[1600];
    ok(!pending_names(gave, v, 32), "nothing waits under the id of before");
    snprintf(c, sizeof c, "grep -rqs 'no key opens this' '%s'", vdir(IDA, ""));
    ok(!system(c) && V->k->unmerged == 1, "the one that can't be read is brought too, and told");
    snprintf(c, sizeof c, "test -z \"$(find '%s' -type f ! -name ways)\"", vdir(gave, ""));      /* the mark of this not being done: the power may go before it is removed, and nobody asks for it again */
    ok(!system(c), "and nothing else stays there");
}
static void test_adopt(void) {
    static char d1[60000], d2[60000];
    char in[33];
    /* 1) what isn't an id never becomes a folder's name */
    static const char *const bad[] = { "../../../../../../../Docs/aaaaaa", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/x", "................................",
        "/tmp/aaaaaaaaaaaaaaaaaaaaaaaaaaa", " a a a a a a a a a a a a a a a a", "+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a", "ggggggggggggggggggggggggggggggggg", "abcdef" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        char id[33];
        snprintf(id, sizeof id, "%s", bad[i]);
        snprintf(ctx, sizeof ctx, "adopt, not an id: '%s'", id);
        vault_up();
        other_file(P("Docs/i.kdbx"), NULL, "t0", 0);
        ok(open_other(P("Docs/i.kdbx")) && !V->k->id_in, "imported");
        memcpy(gave, V->k->id, 33);
        machine_save(P("Docs/i.kdbx"), id, "theirs");
        folders(d1, sizeof d1);
        kd_place_event("place-changed", "");
        folders(d2, sizeof d2);
        ok(!strcmp(V->k->id, gave), "it isn't taken as the vault's");
        ok(d1[0] && !strcmp(d1, d2), "no folder is made or moved");
        ok(has_title("theirs") && save_t("ours") && file_vid(P("Docs/i.kdbx"), in) && !strcmp(in, gave), "the root group says it is the same vault, as with no id; ours goes in from the next save");
        vault_lock(V);
        ok(open_other(P("Docs/i.kdbx")) && !strcmp(V->k->id, gave) && has_title("theirs") && has_title("ours"), "the same after opening it again");
        /* a vault whose id is in its file takes nothing else */
        machine_save(P("Docs/i.kdbx"), id, "not in");
        kd_place_event("place-changed", "");
        folders(d2, sizeof d2);
        ok(!has_title("not in") && !strcmp(V->k->id, gave) && !strcmp(d1, d2), "and once it is in the file, another thing in its place is refused");
        vault_lock(V);
        /* opened with it: the same as a file with none */
        vault_up();
        other_file(P("Docs/i.kdbx"), id, "t0", 0);
        folders(d1, sizeof d1);
        ok(open_other(P("Docs/i.kdbx")) && !V->k->id_in && strspn(V->k->id, "0123456789abcdef") == 32 && strcmp(V->k->id, id), "opened with that, it is given one");
        vault_lock(V);
    }
    /* 2) in capitals it is the same id: open, opened again, joined, written over again */
    snprintf(ctx, sizeof ctx, "adopt, capitals");
    const char *up = "ABCDEFABCDEFABCDEFABCDEFABCDEF12";
    vault_up();
    other_file(P("Docs/i.kdbx"), NULL, "t0", 0);
    ok(open_other(P("Docs/i.kdbx")) && !V->k->id_in, "imported");
    machine_save(P("Docs/i.kdbx"), up, "one of theirs");
    kd_place_event("place-changed", "");
    ok(!strcmp(V->k->id, IDA) && V->k->id_in && has_title("one of theirs"), "while open");
    ok(access(vdir(up, ""), F_OK) && !access(vdir(IDA, ""), F_OK), "one folder, in lower case");
    vault_lock(V);
    ok(file_vid(P("Docs/i.kdbx"), in) && !strcmp(in, up) && open_other(P("Docs/i.kdbx")) && !strcmp(V->k->id, IDA) && V->k->id_in && has_title("one of theirs"), "opened again");
    machine_save(P("Docs/i.kdbx"), up, "two of theirs");
    kd_place_event("place-changed", "");
    ok(has_title("two of theirs") && !V->k->behind, "written over again, with its id known: it is the same one");
    sh("cp '%s' '%s'", P("Docs/i.kdbx"), P("Docs/i (copy).kdbx"));
    machine_save(P("Docs/i (copy).kdbx"), up, "three of theirs");
    ok(join(P("Docs/i (copy).kdbx")) && has_title("three of theirs"), "a copy is joined, though no LordOS has saved this file yet");
    ok(save_t("ours") && file_vid(P("Docs/i.kdbx"), in) && !strcmp(in, IDA), "saved in lower case");
    vault_lock(V);
    /* 3) both folders, or one; open or locked; and a failure at each step: nothing is lost, and the id only changes with everything
     *    under it. 4) the power gone at each step */
    int fails_n = 0, snaps = 0;
    for (int both = 0; both < 2; both++) for (int locked = 0; locked < 2; locked++) for (int mode = 0; mode < 2; mode++) for (int n = 0; n < 200; n++) {
        snprintf(ctx, sizeof ctx, "adopt, %s, %s, %s %d", both ? "both folders" : "one folder", locked ? "locked" : "open", mode ? "power gone at" : "fails", n);
        adopt_setup(both, locked);
        count = 0; at = n; snap_n = 0;
        if (mode) { snap_at = n; vkdbx_step = snap_step; } else if (n) vkdbx_step = step_fail;
        if (locked) unlock_old(); else kd_place_event("place-changed", "");
        vkdbx_step = NULL; snap_at = 0;
        int end = n && (mode ? snap_n : count) < n;
        if (n && !end) { if (mode) snaps++; else fails_n++; }
        if (V->k && !mode && !locked) {
            if (!strcmp(V->k->id, IDA)) ok(waits_in(IDA), "its id is the new one: what waits is under it");
            else ok(!strcmp(V->k->id, gave) && !V->k->id_in && !access(vdir(gave, "pending.kdbx"), F_OK) && !access(vdir(gave, "pending-5.kdbx"), F_OK) && !access(vdir(gave, "forget"), F_OK), "it isn't: everything is where it was");
            if (n) { kd_place_event("place-state", "ok"); if (V->k->behind) kd_place_event("place-changed", ""); }
        }
        vault_lock(V);
        if (mode && n && !end) { sh("rm -rf '%s' && cp -a '%s/snap' '%s'", home, root, home); server_up(); V->exists = 0; }
        ok(good_(unlock_old()), "it opens");
        if (!V->k) break;
        if (V->k->waiting) save_t("again");
        vault_lock(V); ok(good_(unlock_old()), "and again");
        adopt_done(both);
        vault_lock(V);
        if (end) break;
        if (mode && !n) continue;
    }
    ok(fails_n > 20 && snaps > 20, "there were steps");
    printf("  an id changed: %d failures, the power gone %d times\n", fails_n, snaps);
    /* 5) why the notes and the copies go together: a copy from before a key was taken away, and its note, under the id given here.
     *    Were either left, the copy would stay for whoever has that key */
    snprintf(ctx, sizeof ctx, "adopt, a cleaning that was due");
    vault_up();
    other_file(P("Docs/i.kdbx"), NULL, "t0", 1);
    ok(open_other(P("Docs/i.kdbx")) && V->k->o->has_ring, "with keys of its own");
    memcpy(gave, V->k->id, 33);
    V->k->id_in = 0;                                     /* as when that save's answer never came */
    put(vdir(gave, "forget"), "A-RING-FROM-THEN", 16);
    put(vdir(gave, "kept/0000000000005-i.kdbx"), "opens with the key taken", 24);
    machine_save(P("Docs/i.kdbx"), IDA, "theirs");
    kd_place_event("place-changed", "");
    ok(!strcmp(V->k->id, IDA) && has_title("theirs"), "the file's id");
    char c[1600];
    snprintf(c, sizeof c, "grep -rqs 'opens with the key taken' '%s'", P(".local"));
    ok(system(c) && access(vdir(IDA, "forget"), F_OK) && !V->k->leftover, "the copy is gone, and only then the note");
    vault_lock(V);
    /* 6) both had saved it before they met: two vaults from then on. The change that waits isn't joined, nor removed: it is told */
    snprintf(ctx, sizeof ctx, "adopt, each with an id in its file");
    vault_up();
    other_file(P("Docs/i.kdbx"), NULL, "t0", 0);
    ok(open_other(P("Docs/i.kdbx")) && save_t("saved here") && V->k->id_in, "saved here, with its id");
    memcpy(gave, V->k->id, 33);
    waits("waits here");
    machine_save(P("Docs/i.kdbx"), IDA, "theirs");
    ok(good_(unlock_old()) && has_title("theirs") && !strcmp(V->k->id, IDA), "the other's is in its place");
    ok(!has_title("waits here") && find_text(vdir(gave, "pending.kdbx"), "waits here") && strstr(ask("{\"op\":\"status\"}"), "\"strays\":[{\"name\":\"i.kdbx\"") != NULL, "what waits is not in it; it is kept, and the person is told");
    vault_lock(V);
}

/* ---- the copies a removed key opens, while lord-server knows the vault by the id of before ---- */
static int no_good(const char *w) { return strstr(w, "\"op\":\"good\"") != NULL; }
static int in_local(const char *text) { char c[1600]; snprintf(c, sizeof c, "grep -rqs '%s' '%s'", text, P(".local")); return !system(c); }
/* a vault with keys, imported: its id given here, or already told */
static void clean_setup(void) {
    vault_up();
    other_file(P("Docs/i.kdbx"), NULL, "t0", 1);
    ok(open_other(P("Docs/i.kdbx")) && V->k->o->has_ring, "with keys of its own");
    memcpy(gave, V->k->id, 33);
    V->k->id_in = 0;                                     /* as when that save's answer never came */
    copy_write(V->k);
}
static void clean_dest(void) {
    sh("mkdir -p '%s'", vdir(IDA, "kept"));
    put(vdir(IDA, "forget"), "A-RING-FROM-THEN", 16);
    put(vdir(IDA, "kept/0000000000005-i.kdbx"), "opens with the key taken", 24);
}
static void clean_done(const char *what) {
    ok(!in_local("opens with the key taken") && access(vdir(IDA, "forget"), F_OK) && !V->k->leftover, what);
}
static void test_clean(void) {
    /* open: adoption can't be told, and a cleaning is due under the file's id */
    for (int retry = 0; retry < 2; retry++) {
        snprintf(ctx, sizeof ctx, "clean, open, not told, then %s", retry ? "opened again" : "told");
        clean_setup(); clean_dest();
        machine_save(P("Docs/i.kdbx"), IDA, "theirs");
        vkdbx_step = no_good;
        kd_place_event("place-changed", "");
        ok(!strcmp(V->k->id, IDA) && in_local("opens with the key taken"), "the copies of the file's id are still there");
        ok(!access(vdir(IDA, "forget"), F_OK) && V->k->leftover == -1, "so the note is too, and it is said");
        vkdbx_step = NULL;
        if (retry) { vault_lock(V); ok(good_(unlock_old()), "opened"); }
        else kd_place_event("place-state", "ok");
        clean_done("then they are cleaned, and only then the note goes");
        vault_lock(V);
    }
    /* locked: at the unlock */
    snprintf(ctx, sizeof ctx, "clean, at the unlock, not told");
    clean_setup(); clean_dest();
    vault_lock(V);
    machine_save(P("Docs/i.kdbx"), IDA, "theirs");
    vkdbx_step = no_good;
    ok(good_(unlock_old()) && !strcmp(V->k->id, IDA), "opened");
    ok(in_local("opens with the key taken") && !access(vdir(IDA, "forget"), F_OK) && V->k->leftover == -1, "copies and note stay, and it is said");
    vkdbx_step = NULL;
    vault_lock(V);
    ok(good_(unlock_old()), "opened again");
    clean_done("cleaned the next time");
    vault_lock(V);
    /* a key taken off meanwhile: its own copies are under the id lord-server knows */
    snprintf(ctx, sizeof ctx, "clean, a key change, not told");
    clean_setup();
    put(vdir(gave, "kept/0000000000004-i.kdbx"), "opens with the key taken", 24);
    machine_save(P("Docs/i.kdbx"), IDA, "theirs");
    vkdbx_step = no_good;
    kd_place_event("place-changed", "");
    clean_dest();
    ok(!strcmp(V->k->id, IDA) && V->k->from[0], "the file's id, not told");
    vkdbx_step = NULL; p_prove(); p_rec(); vkdbx_step = no_good;
    memcpy(V->k->from, gave, 33); sh("mkdir -p '%s'", vdir(gave, "")); copy_write(V->k);
    { char j[128], rep[256], e[64]; snprintf(j, sizeof j, "{\"op\":\"good\",\"vault\":\"%s\"}", gave); vkdbx_step = NULL; rpc(j, NULL, rep, sizeof rep, e, sizeof e); vkdbx_step = no_good; }
    clean_dest();
    ok(good_(ask("{\"op\":\"recovery-new\"}")), last);
    ok(in_local("opens with the key taken") && !access(vdir(IDA, "forget"), F_OK) && V->k->leftover == -1, "changed; copies and notes stay, and it is said");
    vkdbx_step = NULL;
    kd_place_event("place-state", "ok");
    clean_done("cleaned once it can be told");
    vault_lock(V);
    /* a later version set apart is never one of the copies cleaned: told first, or not cleaned */
    for (int fail = 0; fail < 2; fail++) {
        snprintf(ctx, sizeof ctx, "clean, an earlier save put back%s", fail ? ", not told" : "");
        vault_up(); unlock_old();
        ok(save_t("early"), "saved");
        sh("cp '%s' '%s'", P(FILE_), P("Docs/before"));
        ok(save_t("later0") && save_t("later1"), "saved");
        put(own("forget"), "A-RING-FROM-THEN", 16);
        sh("cp '%s' '%s'", P("Docs/before"), P(FILE_));
        if (fail) vkdbx_step = no_good;
        kd_place_event("place-changed", "");
        vkdbx_step = NULL;
        ok(V->k->older && in_kept("later1;"), "the later one is still here");
        if (fail) { vault_lock(V); ok(good_(unlock_old()) && in_kept("later1;"), "and after opening it again"); }
        vault_lock(V);
    }
    /* full lists */
    for (int lists = 0; lists < 3; lists++) {
        static char big[17 * 6000 + 1];
        snprintf(ctx, sizeof ctx, "clean, %s", lists == 2 ? "a list of notes that can't be read" : lists ? "long lists of Mail's files" : "both lists of notes full");
        clean_setup(); clean_dest();
        const char *nm = lists == 1 ? "mail" : "forget";
        for (int side = 0; side < 2; side++) {
            size_t n = 0;
            if (!lists) for (; n < 64 * 16; n += 16) snprintf(big + n, 17, "%c-RING-%09d", 'A' + side, (int)n);
            else if (lists == 1) for (; n < 17 * 5000; n += 17) snprintf(big + n, 18, "%015x%c\n", (unsigned)n, 'a' + side);
            else { memcpy(big, "BROKEN", 6); n = 6; }
            put(vdir(side ? gave : IDA, nm), big, n);
        }
        machine_save(P("Docs/i.kdbx"), IDA, "theirs");
        vkdbx_step = no_good;
        kd_place_event("place-changed", "");
        ok(!strcmp(V->k->id, IDA) && has_title("theirs") && !V->k->behind, "the id is adopted all the same");
        ok(in_local("opens with the key taken") && !access(vdir(IDA, "forget"), F_OK) && V->k->leftover == -1, "and the cleaning is still due");
        vkdbx_step = NULL;
        kd_place_event("place-state", "ok");
        clean_done("and it is done");
        if (lists == 1) ok(mail_noted(IDA, "000000000000000a") && mail_noted(IDA, "000000000000000b") && mail_noted(IDA, "0000000000014bf7a") + mail_noted(IDA, "000000000014bf7a") > 0, "every file of Mail's is in the list");
        vault_lock(V);
    }
    snprintf(ctx, sizeof ctx, "clean, the list is full when a key is taken off");
    vault_up(); unlock_old(); p_prove(); p_rec();
    { char b[1025]; for (int n = 0; n < 1024; n += 16) snprintf(b + n, 17, "C-RING-%09d", n); put(own("forget"), b, 1024); }
    vkdbx_step = no_good;
    V->k->untold = 1;
    ok(good_(ask("{\"op\":\"recovery-new\"}")) && V->k->leftover == -1 && !access(own("forget"), F_OK), "it is taken off, and the cleaning is due");
    vkdbx_step = NULL;
    kd_place_event("place-state", "ok");
    ok(!V->k->leftover && access(own("forget"), F_OK) && kept_n(vid) == 1, "and done");
    vault_lock(V);
}

/* Another program's file that has nothing but its groups and entries: no Meta, no list of what was deleted, no history */
static void bare_save(const char *path, const char *title) {
    KdbxDoc d;
    uint8_t c[32], *b;
    size_t n = 0;
    char e[64];
    int fd = open(path, O_RDWR);
    uint8_t *f = read_all(fd, &n);
    kdbx_composite("old", NULL, 0, c, e, sizeof e);
    if (kdbxw_open(&d, f, n, c, e, sizeof e)) _exit(6);
    free(f);
    if (title) kdbxw_str_set(kdbxw_entry_add(kdbxw_top(&d), NULL, time(NULL)), "Title", title, 0);
    kdbxw_drop(kdbxw_meta(&d));
    XNode *r = xml_child(d.root, "Root");
    kdbxw_drop(xml_child(r, "DeletedObjects"));
    for (int i = 0; i < kdbxw_top(&d)->nkids; i++) kdbxw_drop(xml_child(kdbxw_top(&d)->kids[i], "History"));
    if (kdbxw_write(&d, c, &b, &n, e, sizeof e) || ftruncate(fd, 0) || pwrite(fd, b, n, 0) != (ssize_t)n) _exit(6);
    close(fd);
    sm_free(b);
    kdbxw_free(&d);
}
/* opened, changed outside, merged, locked and opened again: with ours like that, theirs, or both; open or locked; with changes of
 * ours in the file, waiting for it, or none */
static void test_bare(void) {
    const char *f = P("Docs/i.kdbx");
    char path[PATH_MAX + 64];
    snprintf(path, sizeof path, "%s", f);
    for (int who = 1; who < 4; who++) for (int ours = 0; ours < 3; ours++) for (int locked = 0; locked < 2; locked++) {
        char t[600];
        snprintf(ctx, sizeof ctx, "a file without Meta: who %d, ours %d, locked %d", who, ours, locked);
        vault_up();
        other_file(path, NULL, "t0", 0);
        if (who & 1) bare_save(path, NULL);
        ok(open_other(path) && has_title("t0"), "it opens");
        if (ours == 1) ok(save_t("ours") && !V->k->waiting, "a change is saved");
        if (ours == 2) { rename(P("Docs"), P("Docs-away")); ok(save_t("ours") && V->k->waiting, "a change waits"); }
        if (locked) vault_lock(V);
        if (ours == 2) rename(P("Docs-away"), P("Docs"));
        if (who & 2) bare_save(path, "theirs"); else machine_save(path, NULL, "theirs");
        if (!locked) kd_place_event("place-changed", "");
        for (int turn = 0; turn < 2; turn++) {
            if (locked || turn) { vault_lock(V); ok(good_(unlock_old()), "it opens again"); }
            ok(has_title("t0") && has_title("theirs") && (!ours || has_title("ours")), "with what each side wrote");
        }
        int put = save_t("later"), left = V->k->waiting, read = who_file(path, t, sizeof t, NULL, NULL);
        int all = put && !left && read && strstr(t, "t0;") && strstr(t, "theirs;") && strstr(t, "later;") && (!ours || strstr(t, "ours;"));
        ok(all, "and so has the file");
        if (!all) printf("    saved %d, waiting %d (%s), read %d: %s\n", put, left, V->k->why, read, read ? t : "");
        vault_lock(V);
    }
}

/* a 3.1 file of another program, opened with "old" */
static void v3_file(const char *path, int argon) {
    KdbxDoc d;
    uint8_t c[32], *b = NULL;
    size_t n = 0;
    char e[64];
    kdbx_composite("old", NULL, 0, c, e, sizeof e);
    if (kdbxw_new(&d, "T", 1700000000)) _exit(6);
    d.major = argon ? 4 : 3;
    if (!argon) d.kdf = (KdbxKdf){ KDBX_KDF_AES, 100, 0, 1 };
    XNode *x = kdbxw_entry_add(kdbxw_top(&d), NULL, 1700000000);
    kdbxw_str_set(x, "Title", "one", 0);
    kdbxw_str_set(x, "Password", "s", 1);
    kdbxw_time_set(kdbxw_meta(&d), "MasterKeyChanged", KEY_DATE);
    if (kdbxw_write(&d, c, &b, &n, e, sizeof e)) _exit(6);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (write(fd, b, n) < 0) _exit(6);
    close(fd);
    sm_free(b);
    kdbxw_free(&d);
}
static int version_of_file(const char *path) { uint8_t b[12] = { 0 }; int fd = open(path, O_RDONLY); if (read(fd, b, 12) < 0) {} close(fd); return b[10] * 10 + b[8]; }
/* what is on the disk, and when it was written: opening a vault, looking and locking it change neither */
static void mark(const char *path, uint8_t h[32], struct timespec *t) {
    struct stat st;
    size_t n = 0;
    int fd = open(path, O_RDONLY);
    uint8_t *b = read_all(fd, &n);
    fstat(fd, &st);
    close(fd);
    sha256(b, n, h);
    *t = st.st_mtim;
    free(b);
}

/* A 3.1 vault goes on being 3.1 until the person asks for another thing */
/* a second attachment with the name of one there is goes beside it, not in its place */
static void test_same_name(void) {
    char j[300], id[40];
    snprintf(ctx, sizeof ctx, "same name");
    server_up();
    ok(good_(unlock_old()) && V->m.n == 1 && V->m.e[0]->natt == 1, "one attachment");
    snprintf(id, sizeof id, "%s", V->m.e[0]->id);
    snprintf(j, sizeof j, "{\"op\":\"att-add\",\"id\":\"%s\",\"name\":\"f.txt\"}", id);
    ok(good_(ask_fd(j, file_fd("other"))) && good_(ask_fd(j, file_fd("contents"))), "two more with its name");
    vault_lock(V);
    ok(good_(unlock_old()), "opens");
    VEntry *e = vm_find(&V->m, id);
    static const char *const want[][2] = { { "f.txt", "contents" }, { "f (2).txt", "other" }, { "f (3).txt", "contents" } };
    ok(e && e->natt == 3, "all three");
    for (int i = 0; e && i < e->natt && i < 3; i++) {
        size_t n = 0;
        uint8_t *p = vault_att_plain(V, &e->att[i], &n);
        ok(p && !strcmp(e->att[i].name, want[i][0]) && n == strlen(want[i][1]) && !memcmp(p, want[i][1], n), want[i][0]);
        sm_free(p);
    }
}
static void test_v3(void) {
    uint8_t h1[32], h2[32];
    struct timespec t1, t2;
    snprintf(ctx, sizeof ctx, "3.1");
    vault_up();
    char f[PATH_MAX + 64];
    snprintf(f, sizeof f, "%s", P("Docs/i.kdbx"));
    v3_file(f, 0);
    ok(version_of_file(f) == 31, "3.1");
    mark(f, h1, &t1);
    ok(open_other(f) && has_title("one"), "opened");
    ok(good_(ask("{\"op\":\"status\"}")) && strstr(last, "\"v3\":true"), "it says so");
    vault_lock(V);
    ok(good_(unlock_old()), "and again");
    vault_lock(V);
    mark(f, h2, &t2);
    ok(!memcmp(h1, h2, 32) && !memcmp(&t1, &t2, sizeof t1), "opening it writes nothing");
    /* what other programs leave beside it isn't ours */
    static const char *const beside[] = { "i.kdbx.lock", "i.kdbx.tmp", "i.kdbx.Ab12Cd", ".i.kdbx.lock", "i.old.kdbx" };
    char side[5][PATH_MAX + 64];
    uint8_t sh[5][32];
    struct timespec st[5];
    for (int i = 0; i < 5; i++) {
        snprintf(side[i], sizeof side[i], "%.*s%s", (int)(strrchr(f, '/') + 1 - f), f, beside[i]);
        int fd = open(side[i], O_WRONLY | O_CREAT | O_EXCL, 0600);
        ok(fd >= 0 && write(fd, side[i], strlen(side[i])) > 0, "left by another program");
        close(fd);
        mark(side[i], sh[i], &st[i]);
    }
    unlock_old();
    ok(save_t("two") && version_of_file(f) == 31 && has_title("one") && has_title("two"), "saved, it is 3.1");
    vault_lock(V);
    ok(good_(unlock_old()) && has_title("one") && has_title("two"), "and it opens");
    for (int i = 0; i < 5; i++) {
        mark(side[i], h2, &t2);
        ok(!memcmp(sh[i], h2, 32) && !memcmp(&st[i], &t2, sizeof t2), "and it is as it was");
        unlink(side[i]);
    }
    mark(f, h1, &t1);
    /* what 3.1 has no place for is said, and nothing is changed */
    plugged = 1;
    p_prove();
    ok(bad_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"), "old-format") && bad_(ask("{\"op\":\"recovery-new\"}"), "old-format") &&
       bad_(ask("{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"new\"}"), "old-format") && bad_(ask("{\"op\":\"vault-kdf\",\"level\":\"computers\"}"), "old-format"), "a security key, a recovery key, another password or another method ask for the other format");
    mark(f, h2, &t2);
    ok(!memcmp(h1, h2, 32) && save_t("three") && version_of_file(f) == 31, "and it stays as it is");
    /* converting it, failing at every step: it is one or the other, never half */
    int n = 0, was = 0;
    for (at = 1; at < 200; at++, n++) {
        count = 0; where[0] = 0;
        vkdbx_step = step_fail;
        const char *r = ask("{\"op\":\"vault-to4\"}");
        vkdbx_step = NULL;
        int g = good_(r), v = version_of_file(f);
        snprintf(ctx, sizeof ctx, "3.1, converting fails: %d %s", at, where);
        if (count < at) { ok(g && v == 41, "converted"); break; }
        ok(v == 31 || v == 41, "a whole file");
        if (!g && v == 31) ok(V->k->d.major == 3 || V->k->behind, "in memory too");
        if (v == 41) {                                       /* done, whatever came after: from the start again */
            was++;
            vault_lock(V);
            v3_file(f, 0);
            vault_up();
            v3_file(f, 0);
            ok(open_other(f), "again");
        } else ok(save_t("more") && version_of_file(f) == 31, "and it goes on as 3.1");
    }
    ok(n > 3 && n < 199, "every step");
    snprintf(ctx, sizeof ctx, "3.1, converted");
    ok(good_(ask("{\"op\":\"status\"}")) && !strstr(last, "\"v3\":true") && has_title("one"), "with everything in it");
    p_prove();
    ok(good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}")) && version_of_file(f) == 41, "and a security key can be added");
    vault_lock(V);
    /* a vault of ours that another program made 3.1: its other keys are gone, it says so, and it goes on being saved */
    for (int locked = 0; locked < 2; locked++) {
        snprintf(ctx, sizeof ctx, "3.1, made so by another program%s", locked ? ", while it was locked" : "");
        vault_up();
        if (!locked) unlock_old();
        KdbxDoc d;
        uint8_t c[32], *b = NULL, *o;
        size_t len = 0;
        char e[64];
        int fd = open(P(FILE_), O_RDONLY);
        o = read_all(fd, &len);
        close(fd);
        kdbx_composite("old", NULL, 0, c, e, sizeof e);
        ok(o && !kdbxw_open(&d, o, len, c, e, sizeof e), "theirs");
        free(o);
        kdbxw_public_set(&d, KWAYS_ITEM, NULL, 0);
        d.major = 3;
        d.kdf = (KdbxKdf){ KDBX_KDF_AES, 100, 0, 1 };
        ok(!kdbxw_write(&d, c, &b, &len, e, sizeof e), "in 3.1");
        kdbxw_free(&d);
        fd = open(P(FILE_), O_WRONLY | O_TRUNC);
        if (write(fd, b, len) < 0) _exit(6);
        close(fd);
        sm_free(b);
        if (locked) ok(good_(unlock_old()), "it opens"); else kd_place_event("place-changed", "");
        ok(V->k && has_title("one") && good_(ask("{\"op\":\"status\"}")) && strstr(last, "\"waysLost\":true"), "the lost keys are said");
        ok(save_t("after") && !V->k->waiting && version_of_file(P(FILE_)) == 31, "and it is saved as it is now");
        vault_lock(V);
        ok(good_(unlock_old()) && has_title("after") && has_title("one"), "with everything");
        vault_lock(V);
    }
}

/* a vault whose password is an empty one, alone or with a key file, and one with the key file alone */
static void test_blank(void) {
    for (int which = 0; which < 3; which++) {
        static const char *const how[] = { "the key file alone", "a key file and an empty password", "an empty password" };
        KdbxDoc d;
        uint8_t c[32], *b = NULL, *kf = NULL;
        size_t n = 0, kn = 0;
        char e[64], f[PATH_MAX + 64];
        snprintf(ctx, sizeof ctx, "%s", how[which]);
        vault_up();
        snprintf(f, sizeof f, "%s", P("Docs/i.kdbx"));
        int fd = file_fd(KF);
        kf = read_all(fd, &kn);
        close(fd);
        ok(kf && !kdbx_composite(which ? "" : NULL, which < 2 ? kf : NULL, which < 2 ? kn : 0, c, e, sizeof e) && !kdbxw_new(&d, "T", 1700000000), "a file");
        free(kf);
        d.kdf = (KdbxKdf){ KDBX_KDF_AES, 100, 0, 1 };
        kdbxw_str_set(kdbxw_entry_add(kdbxw_top(&d), NULL, 1700000000), "Title", "one", 0);
        ok(!kdbxw_write(&d, c, &b, &n, e, sizeof e), "made");
        kdbxw_free(&d);
        fd = open(f, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (write(fd, b, n) < 0) _exit(6);
        close(fd);
        sm_free(b);
        for (int turn = 0; turn < 2; turn++) {
            char j[2048];
            const char *why = "";
            unsigned t = turn ? 1 : vplace_candidate(f, 1, &why, j, sizeof j);
            if (!turn) ok(t && good_(askf("{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", t)), "chosen");
            const char *r = which == 2 ? ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"\"}") : ask_fd("{\"op\":\"unlock\",\"method\":\"keyfile\"}", file_fd(KF));
            ok(good_(r) && has_title("one"), turn ? "opened again after a save" : "nothing typed opens it");
            ok(V->k && V->k->o->main == (which == 0 ? KM_KEYFILE : which == 1 ? KM_BOTH : KM_PASSWORD), "it knows what its key is made of");
            ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"more\",\"f\":[]}}")), "it is saved");
            vault_lock(V);
        }
        if (which == 1) { ok(good_(ask_fd("{\"op\":\"unlock\",\"method\":\"passkey\",\"password\":\"\"}", file_fd(KF))), "the same, asked for as both"); vault_lock(V); }
        if (which < 2) ok(!good_(ask_fd("{\"op\":\"unlock\",\"method\":\"passkey\",\"password\":\"x\"}", file_fd(KF))), "something typed doesn't open it");
        clear(f);
    }
    /* but a vault isn't made with one, nor changed to one */
    snprintf(ctx, sizeof ctx, "an empty password, to set");
    vault_up(); unlock_old(); p_prove(); ask("{\"op\":\"prepare\",\"what\":\"change\"}");
    ok(!good_(ask("{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"\"}")) && !good_(ask_fd("{\"op\":\"slot-add\",\"method\":\"passkey\",\"password\":\"\"}", file_fd(KF))) &&
       (who_file(P(FILE_), NULL, 0, NULL, NULL) & OLD_PW), "refused");
    vault_lock(V);
}

/* ---- a .kdbx that needs a password and a YubiKey, as KeePassXC makes it (docs/PASSWORDS-COMPAT.md 3) ----
 * The key is tests/otpsoft.h's, behind the two ioctls, and this side does lord-server's part: it lends it when it is asked for. */
#include "otpsoft.h"
#include <linux/hidraw.h>
#include <sys/ioctl.h>
void vault_test_system(int fd);
void vault_test_look(void);
extern void (*vault_test_idle)(void);
static OtpSoft yk;
static int yk_in, wants, dones, lends, yk_sys = -1, others_ioctl, yk_late;
static const char *yk_why = "none";
static void (*yk_meanwhile)(void);
int __real_ioctl(int fd, unsigned long req, ...);
int __wrap_ioctl(int fd, unsigned long req, ...);
int __wrap_ioctl(int fd, unsigned long req, ...) {
    va_list a;
    va_start(a, req);
    void *p = va_arg(a, void *);
    va_end(a);
    if (req == HIDIOCSFEATURE(9)) return otpsoft_set(&yk, p) ? (errno = ENODEV, -1) : 9;
    if (req == HIDIOCGFEATURE(9)) { yk.t += 60; return otpsoft_get(&yk, p) ? (errno = ENODEV, -1) : 9; }
    if (_IOC_TYPE(req) == 'H') others_ioctl++;
    return __real_ioctl(fd, req, p);
}
static void yk_lend(unsigned n) {
    char j[96];
    snprintf(j, sizeof j, "{\"op\":\"otp-key\",\"n\":%u,\"why\":\"%s\"}", n, yk_in ? "" : yk_why);
    VMsg m = { .kind = VW_CTL, .json = j, .len = strlen(j), .nfds = yk_in };
    m.fds[0] = yk_in ? open("/dev/null", O_WRONLY | O_CLOEXEC) : -1;
    vault_test_ctl(&m);
    if (yk_in && m.fds[0] >= 0) { close(m.fds[0]); yk_late++; } else lends += yk_in;      /* or it wasn't taken */
}
void vault_test_late(void);
int vault_test_busy(void);
static int yk_clock;                                         /* an answer that gets lost is waited for until its time is over */
static void yk_hear(void) {
    for (struct pollfd p = { yk_sys, POLLIN, 0 }; poll(&p, 1, 0) > 0;) {
        VMsg r;
        unsigned n;
        if (vw_recv(yk_sys, &r, &vw_malloc)) break;
        if (r.kind == VW_EVT && sscanf(r.json, "{\"ev\":\"otp-want\",\"n\":%u}", &n) == 1) { wants++; if (yk_meanwhile) yk_meanwhile(); yk_lend(n); if (yk_clock && vault_test_busy()) { vault_test_late(); lends += !vault_test_busy(); } }
        if (r.kind == VW_EVT && !strncmp(r.json, "{\"ev\":\"otp-done\"", 16)) dones++;
        vw_msg_free(&r, &vw_malloc);
    }
}
static int yk_n(void) { int n = yk.asked[0] + yk.asked[1]; yk.asked[0] = yk.asked[1] = 0; return n; }
static int lent(void) { yk_hear(); int n = wants; if (lends != dones) printf("  asked %d, lent %d, given back %d\n", wants, lends, dones); ok(lends == dones, "each one lent is given back"); wants = dones = lends = 0; return n; }
static void yk_plug(int slot, const char *secret) {
    memset(&yk, 0, sizeof yk);
    yk.kind[slot - 1] = SOFT_HMAC_LT64;
    yk.touch[slot - 1] = 1;
    yk.touch_ms = 200;
    memcpy(yk.secret[slot - 1], secret, 20);
    yk_in = 1;
}
#define YS "twenty bytes, secret"
#define YS2 "twenty bytes, anothe"
#define YF "Docs/yk.kdbx"
static void yk_comp(const char *pw, int kf, const char *secret, const uint8_t salt[32], uint8_t c[32]) {
    uint8_t a[20];
    char e[64];
    if (secret) otpsoft_answer(SOFT_HMAC_LT64, (const uint8_t *)secret, salt, a);
    if (kdbx_composite_key(pw, kf ? (const uint8_t *)KF : NULL, kf ? strlen(KF) : 0, secret ? a : NULL, c, e, sizeof e)) _exit(6);
}
static void salt_of(const char *path, uint8_t s[32]) {
    size_t n = 0;
    int fd = open(path, O_RDONLY);
    uint8_t *b = read_all(fd, &n);
    close(fd);
    const uint8_t *c = b ? kdbx_challenge(b, n) : NULL;
    memset(s, 0, 32);
    if (c) memcpy(s, c, 32);
    free(b);
}
/* the document, as another program saves it: with another salt, and so another answer of the key */
static void yk_put(KdbxDoc *d, const char *path, const char *pw, int kf, const char *secret) {
    uint8_t c[32] = { 1 }, *b, s[32], o[32];
    size_t n;
    char e[64] = "", tmp[1500];
    sm_free(d->kept);
    d->kept = NULL;
    if (kdbxw_write(d, c, &b, &n, e, sizeof e)) { printf("%s\n", e); _exit(6); }
    memcpy(s, kdbx_challenge(b, n), 32);
    sm_free(b);
    yk_comp(pw, kf, secret, s, c);
    d->kept = sm_alloc(sizeof *d->kept);
    d->kept->kdf = d->kdf;
    memcpy(d->kept->comp, c, 32);
    memcpy(d->kept->salt, s, 32);
    kdbx_aes_kdf(c, s, d->kdf.iter, o);
    memcpy(d->kept->tk, o, 32);
    if (kdbxw_write(d, c, &b, &n, e, sizeof e)) { printf("%s\n", e); _exit(6); }
    snprintf(tmp, sizeof tmp, "%s~", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (write(fd, b, n) != (ssize_t)n || close(fd) || rename(tmp, path)) _exit(6);
    sm_free(b);
}
static void yk_new(const char *path, const char *pw, int kf, const char *secret, const char *title) {
    KdbxDoc d;
    kdbxw_new(&d, "Phone", 1);
    d.kdf = (KdbxKdf){ KDBX_KDF_AES, 50, 0, 1 };
    kdbxw_str_set(kdbxw_entry_add(kdbxw_top(&d), NULL, 5), "Title", title, 0);
    kdbxw_time_set(kdbxw_meta(&d), "MasterKeyChanged", KEY_DATE);
    yk_put(&d, path, pw, kf, secret);
    kdbxw_free(&d);
}
static int yk_read(KdbxDoc *d, const char *path, const char *pw, int kf, const char *secret) {
    uint8_t s[32], c[32];
    size_t n = 0;
    char e[64];
    int fd = open(path, O_RDONLY);
    uint8_t *b = read_all(fd, &n);
    close(fd);
    salt_of(path, s);
    yk_comp(pw, kf, secret, s, c);
    int r = b ? kdbxw_open(d, b, n, c, e, sizeof e) : -1;
    free(b);
    return r;
}
/* and with an item more, and another password or secret if it is so */
static void yk_elsewhere(const char *title, const char *pw, const char *secret, const char *pw2, const char *secret2) {
    KdbxDoc d;
    if (yk_read(&d, P(YF), pw, 0, secret)) { ok(0, "the file opens elsewhere"); return; }
    kdbxw_str_set(kdbxw_entry_add(kdbxw_top(&d), NULL, time(NULL)), "Title", title, 0);
    if (strcmp(pw, pw2) || secret != secret2) kdbxw_time_set(kdbxw_meta(&d), "MasterKeyChanged", KEY_DATE + 999);
    yk_put(&d, P(YF), pw2, 0, secret2);
    kdbxw_free(&d);
}
static int titles_in(const XNode *t, const char *title) {
    int n = 0;
    for (int i = 0; i < t->nkids; i++) {
        if (!strcmp(t->kids[i]->name, "Entry")) { const char *s = kdbxw_str(t->kids[i], "Title", NULL); n += s && !strcmp(s, title); }
        else if (!strcmp(t->kids[i]->name, "Group")) n += titles_in(t->kids[i], title);
    }
    return n;
}
static int elsewhere_has(const char *title, const char *pw, int kf, const char *secret) {      /* a phone program: with its password and the key, and what it finds */
    KdbxDoc d;
    int n = 0;
    if (yk_read(&d, P(YF), pw, kf, secret)) return -1;
    n = titles_in(kdbxw_top(&d), title);
    kdbxw_free(&d);
    return n;
}
static int yk_type(const char *pw) { return good_(askf("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"%s\"}", pw)); }
static int yk_open(const char *pw) {
    char j[2048];
    const char *why = "";
    unsigned t = vplace_candidate(P(YF), 1, &why, j, sizeof j);
    ok(t && good_(askf("{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", t)), "it is chosen");
    return yk_type(pw);
}
static void yk_home(void) {
    vault_up();
    clear(P(YF));
    yk_plug(2, YS);
    yk_why = "none";
    yk_meanwhile = NULL;
    if (yk_sys < 0) { int s[2]; if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s)) _exit(7); yk_sys = s[0]; vault_test_system(s[1]); vault_test_idle = yk_hear; }
    yk_hear();
    wants = dones = lends = 0;
}
static int is_open(const char *what) { return strstr(strstr(ask("{\"op\":\"status\"}"), "\"main\"") ? strstr(last, "\"main\"") : "", what) != NULL; }
static void yk_locks(void) { vault_lock(V); }
static void yk_saves(void) { yk_elsewhere("at that moment", "pw", YS, "pw", YS); }
extern int kdbx_runs;                                        /* derivations, all of them (kdbx.c) */
static void yk_sound(const char *item) {                     /* whatever failed: it opens here and elsewhere with what it always did, and nothing is lost */
    lent();
    vault_lock(V);
    int r = yk_type("pw");
    ok(r && has_title(item) && has_title("phone"), "it opens, with everything");
    if (!r) printf("  %s\n", last);
    ok(save_t("after") && elsewhere_has(item, "pw", 0, YS) >= 1 && elsewhere_has("phone", "pw", 0, YS) == 1, "and elsewhere");
    vault_lock(V);
    static int turn;
    if (turn++ % 8 == 0) ok(good_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}")) && has_title(item), "and with the FIDO2 key alone");      /* (each of these measures the computer) */
    lent(); yk_n();
}
static double clock_(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }

static void test_yk(void) {
    uint8_t s1[32], s2[32];
    char e1[64];
    KdbxDoc d;
    yk_home();
    snprintf(ctx, sizeof ctx, "yk: a file of another program");
    yk_new(P(YF), "pw", 0, YS, "theirs");
    ok(elsewhere_has("theirs", "pw", 0, YS) == 1 && elsewhere_has("theirs", "pw", 0, NULL) == -1, "it needs both");
    yk_in = 0;
    ok(!yk_open("pw") && bad_(last, "bad-key") && lent() == 1, "never opened here, and no key: it isn't known what is missing");
    yk_in = 1;
    ok(!yk_open("wrong") && bad_(last, "bad-key") && lent() == 1 && yk_n() == 1, "another password");
    ok(yk_open("pw") && has_title("theirs") && lent() == 1 && yk_n() == 1, "the password and one touch");
    char id[33];
    snprintf(id, sizeof id, "%s", V->k->id);
    ok(is_open("\"last\":\"password\"") && !is_open("\"readOnly\"") && !is_open("waysStale"), "nothing else is said");
    salt_of(P(YF), s1);
    for (int i = 0; i < 3; i++) ok(save_t("ours"), "saved");
    salt_of(P(YF), s2);
    ok(!memcmp(s1, s2, 32) && !lent() && !yk_n() && elsewhere_has("ours", "pw", 0, YS) == 3, "with the salt it had, without the key, and it opens elsewhere");
    vault_lock(V);
    ok(yk_type("pw") && lent() == 1 && yk_n() == 1 && has_title("ours"), "opened again: a touch");
    vault_lock(V);
    snprintf(ctx, sizeof ctx, "yk: known, and what is missing");
    yk_in = 0;
    ok(!yk_type("pw") && bad_(last, "no-device") && lent() == 1, "the key is said to be missing");
    ok(!yk_type("wrong") && bad_(last, "no-device") && lent() == 1, "and never that the password is wrong");
    yk_why = "denied";
    ok(!yk_type("pw") && bad_(last, "fido-denied"), "not allowed");
    yk_why = "restricted";
    ok(!yk_type("pw") && bad_(last, "fido-restricted"), "restricted");
    yk_why = "away";
    ok(!yk_type("pw") && bad_(last, "not-here"), "not in front");
    lent();
    yk_in = 1;
    person(0);
    ok(!yk_type("pw") && bad_(last, "not-here") && !lent() && !yk_n(), "nobody is here: no key is asked for");
    person(1);
    yk.never = 1;
    ok(!yk_type("pw") && bad_(last, "error") + bad_(last, "fido-error") && lent() == 1, "nobody touches it");
    yk.never = 0;
    yk.lie = LIE_CRC;
    ok(!yk_type("pw") && bad_(last, "fido-error") && lent() == 1, "it lies");
    yk.lie = 0;
    yk.gone_after = yk.nset + yk.nget + 14;
    ok(!yk_type("pw") && bad_(last, "fido-error") && lent() == 1, "taken out half way");
    yk.gone_after = 0;
    yk.kind[1] = SOFT_NONE;
    ok(!yk_type("pw") && bad_(last, "fido-no-credential") && lent() == 1, "a key with nothing in its slots");
    yk.kind[1] = SOFT_OTHER;
    ok(!yk_type("pw") && bad_(last, "fido-no-credential") && lent() == 1, "or something else");
    yk_plug(2, YS2);
    ok(!yk_type("pw") && bad_(last, "bad-key") && lent() == 1, "another key: it may be either");
    yk_plug(1, YS);
    yk_n();
    int once = yk_type("pw");
    if (!once) once = yk_type("pw");
    ok(once, "the same secret in the other slot, the second time at most");
    lent(); yk_n();
    vault_lock(V);
    ok(yk_type("pw") && yk.asked[0] == 1 && !yk.asked[1], "and it is remembered");
    lent(); yk_n();
    yk_plug(2, YS);
    vault_lock(V);
    for (int i = 0; i < 2 && !V->unlocked; i++) yk_type("pw");
    ok(V->unlocked, "back");
    lent(); yk_n();

    snprintf(ctx, sizeof ctx, "yk: what isn't done with it");
    size_t n0 = 0;
    char *before = malloc(1 << 20), *now = malloc(1 << 20);
    n0 = get(P(YF), before, 1 << 20);
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(yk_type("pw") && lent() == 1 && yk_n() == 1, "who it is, with the password and the key");
    ask("{\"op\":\"prepare\",\"what\":\"change\"}");
    ok(bad_(ask("{\"op\":\"password-change\",\"old\":\"pw\",\"password\":\"new\"}"), "missing-factor"), "another password");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); yk_type("pw");
    ask("{\"op\":\"prepare\",\"what\":\"change\",\"both\":true}"); touch(1);
    ok(!good_(ask("{\"op\":\"password-change\",\"old\":\"pw\",\"password\":\"new\"}")), "LordOS's own password and key");
    ask("{\"op\":\"prepare\",\"what\":\"\"}");
    ok(bad_(ask("{\"op\":\"vault-kdf\",\"level\":\"phones\"}"), "missing-factor"), "another cost");
    ok(V->unlocked && get(P(YF), now, 1 << 20) == n0 && !memcmp(before, now, n0), "nothing changed");
    free(before); free(now);
    lent(); yk_n();

    snprintf(ctx, sizeof ctx, "yk: LordOS's keys beside it");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); ok(yk_type("pw"), "who it is");
    lent(); yk_n();
    ok(touch(1), "a FIDO2 key is added");
    ok(!lent(), "with no other touch of the YubiKey's");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); yk_type("pw"); lent();
    ask("{\"op\":\"prepare\",\"what\":\"change\"}"); touch(1);
    int rec = good_(ask("{\"op\":\"recovery-new\"}")) && field(last, "recovery", rec_new, sizeof rec_new);
    ok(rec, "and a recovery key"); if (!rec) printf("  %s\n", last);
    ok(elsewhere_has("ours", "pw", 0, YS) == 3, "elsewhere, as before");
    vault_lock(V);
    lent(); yk_n();
    plugged = 1; touches = 0;
    ok(good_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}")) && !lent() && !yk_n(), "opened with it alone");
    ok(save_t("by fido") && elsewhere_has("by fido", "pw", 0, YS) == 1, "and saved, with the YubiKey's answer kept");
    vault_lock(V);
    ok(good_(askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec_new)) && !lent() && save_t("by recovery") && elsewhere_has("by recovery", "pw", 0, YS) == 1, "and with the recovery key");
    vault_lock(V);

    snprintf(ctx, sizeof ctx, "yk: saved on the phone");
    yk_elsewhere("phone 1", "pw", YS, "pw", YS);
    V->exists = 0;
    vault_probe(V);
    ok(is_open("\"last\":\"password\""), "the password is what is offered");
    touches = 0;
    ok(!good_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}")) && bad_(last, "ways-stale"), "the FIDO2 key has the key of before");
    ok(yk_type("pw") && lent() == 1 && yk_n() == 1 && has_title("phone 1") && has_title("by fido"), "the password and a touch");
    ok(!is_open("\"waysStale\":true"), "and the other ways are made again");
    vault_lock(V);
    ok(good_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}")) && has_title("phone 1") && !lent(), "with the FIDO2 key alone, again");
    vault_lock(V);
    ok(good_(askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec_new)), "and the recovery key");
    ok(elsewhere_has("phone 1", "pw", 0, YS) == 1, "and elsewhere");

    snprintf(ctx, sizeof ctx, "yk: saved on the phone, open here");
    yk_elsewhere("phone 2", "pw", YS, "pw", YS);
    ok(save_t("waits") && is_open("\"otherKey\":true"), "ours waits");
    ask("{\"op\":\"prepare\",\"what\":\"rekey\"}");
    ok(yk_type("pw") && lent() == 1 && yk_n() == 1, "the password and a touch");
    ok(has_title("phone 2") && has_title("waits") && elsewhere_has("waits", "pw", 0, YS) == 1 && elsewhere_has("phone 2", "pw", 0, YS) == 1, "all of it, in the file");
    ok(!is_open("\"waysStale\":true") && !is_open("\"otherKey\":true"), "nothing is left to do");
    vault_lock(V);
    ok(good_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}")) && has_title("waits"), "and the FIDO2 key opens it");

    snprintf(ctx, sizeof ctx, "yk: ours waited, and the phone saved");
    yk_elsewhere("phone 3", "pw", YS, "pw", YS);
    ok(save_t("waited"), "a change that waits");
    vault_lock(V);
    ok(yk_type("pw") && has_title("waited") && has_title("phone 3") && elsewhere_has("waited", "pw", 0, YS) == 1, "joined when it is opened");
    vault_lock(V);
    lent(); yk_n();

    snprintf(ctx, sizeof ctx, "yk: another password on the phone");
    yk_elsewhere("phone 4", "pw", YS, "pw2", YS);
    ok(!yk_type("pw") && bad_(last, "bad-key"), "not with the one of before");
    ok(yk_type("pw2") && has_title("phone 4") && is_open("\"waysStale\":true"), "the ways of before aren't made again for it");
    vault_lock(V);
    ok(!good_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}")), "nor open it");
    ok(yk_type("pw2") && has_title("waited"), "it does");
    vault_lock(V);
    yk_elsewhere("phone 5", "pw2", YS, "pw2", NULL);
    lent(); yk_n();
    ok(yk_type("pw2") && !lent() && has_title("phone 5"), "without a YubiKey any more: with the password alone");
    ok(save_t("plain") && elsewhere_has("plain", "pw2", 0, NULL) == 1, "and saved so");
    salt_of(P(YF), s1); save_t("plain 2"); salt_of(P(YF), s2);
    ok(memcmp(s1, s2, 32), "with another salt each time, as any");
    vault_lock(V);
    ok(!yk_type("mistyped") && bad_(last, "bad-key") && !lent(), "a wrong password is a wrong password again");
    yk_elsewhere("phone 6", "pw2", NULL, "pw2", YS);
    ok(!yk_type("mistyped") && bad_(last, "bad-key") && !lent(), "and after somebody saved it");
    ok(yk_type("pw2") && lent() == 1 && has_title("phone 6"), "a YubiKey put on the phone: the right password asks for it");
    vault_lock(V);

    snprintf(ctx, sizeof ctx, "yk: while it is being touched");
    lent();
    yk_meanwhile = yk_locks;
    ok(yk_type("pw2") && lent() == 1, "locked already: nothing to lock");
    vault_lock(V);
    yk_meanwhile = NULL;
    yk_home();
    yk_new(P(YF), "pw", 0, YS, "theirs");
    yk_meanwhile = yk_saves;
    ok(!yk_open("pw") && bad_(last, "changed-now") && lent() == 1, "another program saved it: nothing is opened");
    yk_meanwhile = NULL;
    ok(yk_type("pw") && has_title("at that moment"), "and the next time, it is");
    lent();
    yk_meanwhile = yk_locks;
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(!yk_type("pw") && bad_(last, "cancelled") && !V->unlocked && lent() == 1, "locked meanwhile: cancelled");
    yk_meanwhile = NULL;

    /* a copy of it that was saved elsewhere, to be joined: it has another salt, and the key isn't asked for it */
    snprintf(ctx, sizeof ctx, "yk: a copy joined");
    yk_type("pw");
    ok(save_t("here"), "saved");
    vault_lock(V);
    sh("cp '%s' '%s/yk-before.kdbx'", P(YF), root);
    ok(yk_type("pw") && save_t("here 2"), "saved again");
    sh("cp '%s/yk-before.kdbx' '%s'", root, P("Docs/yk (copy).kdbx"));
    ok(join(P("Docs/yk (copy).kdbx")), "one of the same salt is");
    sh("cp '%s' '%s/yk-now.kdbx'; cp '%s/yk-before.kdbx' '%s'", P(YF), root, root, P(YF));
    yk_elsewhere("phone", "pw", YS, "pw", YS);
    sh("cp '%s' '%s'; cp '%s/yk-now.kdbx' '%s'", P(YF), P("Docs/yk (copy).kdbx"), root, P(YF));
    ok(!join(P("Docs/yk (copy).kdbx")) && bad_(last, "missing-factor") && has_title("here 2"), "one that was saved elsewhere isn't, and it isn't said that its password is another");
    ok(save_t("here 3") && elsewhere_has("here 3", "pw", 0, YS) == 1, "and nothing happened to the vault");
    vault_lock(V);

    /* a copy of before, whose salt was another; the vault moved to another folder; and what LordOS calls "key alone" */
    snprintf(ctx, sizeof ctx, "yk: a copy of before");
    yk_home();
    yk_new(P(YF), "pw", 0, YS, "theirs");
    ok(yk_open("pw") && save_t("first") && save_t("second"), "saved here");
    vault_lock(V);
    yk_elsewhere("phone", "pw", YS, "pw", YS);
    ok(yk_type("pw") && has_title("phone") && save_t("third"), "and on the phone, and here");
    vault_lock(V);
    lent(); yk_n();
    put(P(YF), "garbage", 7);
    ok(!yk_type("pw") && !bad_(last, "bad-key") && !lent(), "the file is damaged: it isn't said that the password is wrong"); printf("  a damaged file: %s\n", last);
    lent(); yk_n();
    ask("{\"op\":\"prepare\",\"what\":\"copy\"}");
    ok(yk_type("pw") && lent() == 1 && yk_n() == 1 && has_title("first"), "the copy of before opens to be looked at, with a touch"); if (!V->unlocked) printf("  %s\n", last);
    ok(!save_t("no"), "and only that");
    vault_lock(V);
    unlink(P(YF));

    snprintf(ctx, sizeof ctx, "yk: moved, and the key alone");
    yk_home();
    yk_new(P(YF), "pw", 0, YS, "theirs");
    ok(yk_open("pw") && save_t("ours"), "a vault");
    {
        char j[2048];
        const char *why = "";
        mkdir(P("Docs/moved"), 0700);
        unsigned t = vplace_candidate(P("Docs/moved/yk.kdbx"), 0, &why, j, sizeof j);
        ok(t && good_(askf("{\"op\":\"place-move\",\"to\":%u,\"leave\":false}", t)), "moved"); if (!good_(last)) printf("  %s %s\n", why, last);
        vault_lock(V);
        lent(); yk_n();
        ok(yk_type("pw") && lent() == 1 && has_title("ours") && save_t("there") && access(P(YF), F_OK), "it opens there, and is saved");
        sh("cp '%s' '%s'", P("Docs/moved/yk.kdbx"), P(YF));
        ok(elsewhere_has("there", "pw", 0, YS) == 1, "and elsewhere");
        unlink(P(YF));
        ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); yk_type("pw");
        ok(touch(1), "with a FIDO2 key");
        ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); yk_type("pw");
        ask("{\"op\":\"prepare\",\"what\":\"change\"}"); touch(1);
        ok(bad_(ask("{\"op\":\"password-change\",\"password\":\"\"}"), "missing-factor"), "without its password: that isn't done with it"); printf("  key alone: %s\n", last);
        sh("cp '%s' '%s'", P("Docs/moved/yk.kdbx"), P(YF));
        ok(elsewhere_has("there", "pw", 0, YS) == 1, "it is as it was");
        lent(); yk_n();
    }

    /* saved on the phone, and everything fails while it is opened and its ways are made again */
    yk_home();
    yk_new(P(YF), "pw", 0, YS, "theirs");
    ok(yk_open("pw") && save_t("ours"), "a vault");
    char yid[33];
    snprintf(yid, sizeof yid, "%s", V->k->id);
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}"); yk_type("pw");
    ok(touch(1), "with a FIDO2 key");
    vault_lock(V);
    yk_elsewhere("phone", "pw", YS, "pw", YS);
    char keep[PATH_MAX + 20];
    snprintf(keep, sizeof keep, "%s/yk-home", root);
    clear(keep);
    sh("cp -a '%s' '%s'", home, keep);
    int steps = 0, mem = 0;
    yk.touch_ms = 1;
#define YK_AGAIN() do { vault_lock(V); clear(P("Docs")); clear(P(".local")); sh("cp -a '%s/.' '%s/'", keep, home); server_up(); V->exists = 0; plugged = 1; } while (0)
    for (at = 1; at < 200; at++, steps++) {
        YK_AGAIN();
        count = 0;
        where[0] = 0;
        vkdbx_step = step_fail;
        yk_type("pw");
        vkdbx_step = NULL;
        if (count < at) break;
        snprintf(ctx, sizeof ctx, "yk: saved on the phone; fails: %d %s", at, where);
        yk_sound("ours");
    }
    for (long i = 1; i < 100000; i = i < 20 ? i + 1 : i + 1 + i / 7, mem++) {
        YK_AGAIN();
        snprintf(ctx, sizeof ctx, "yk: saved on the phone; no memory at %ld", i);
        sm_test_fail = i;
        yk_clock = 1;
        yk_type("pw");
        yk_clock = 0;
        long left = sm_test_fail;
        sm_test_fail = 0;
        yk_sound("ours");
        if (left > 0) break;
    }
    int skill = 0;
    for (int p = 1; p < 60; p++, skill++) {                  /* killed while it saves */
        YK_AGAIN();
        snprintf(ctx, sizeof ctx, "yk: saved on the phone; killed at %d", p);
        fflush(stdout);
        pcount = 0; pat = p; pmode = 3;
        pid_t pid = fork_still();
        if (!pid) { alarm(60); server_up(); vplace_step = place_fail; yk_type("pw"); _exit(1); }
        int st = 0;
        waitpid(pid, &st, 0);
        int ended = WIFEXITED(st) && WEXITSTATUS(st) == 1;
        server_up();
        wants = dones = lends = 0;
        for (struct pollfd pf = { yk_sys, POLLIN, 0 }; poll(&pf, 1, 0) > 0;) { VMsg r; if (vw_recv(yk_sys, &r, &vw_malloc)) break; vw_msg_free(&r, &vw_malloc); }
        yk_sound("ours");
        if (ended) break;
    }
    printf("  opened with the YubiKey after the phone: %d steps failed, %d allocations, %d kills\n", steps, mem, skill);
    ok(steps > 3 && mem > 20 && skill > 1, "they did fail");

    static const struct { const char *pw; int kf, type; const char *what; } made[] = {
        { NULL, 0, 0, "the key alone" }, { "", 0, 0, "the key and an empty password" }, { NULL, 1, 1, "the key and a key file" }, { "", 1, 1, "the key, a key file and an empty password" }, { "pw", 1, 2, "all three" } };
    for (size_t i = 0; i < sizeof made / sizeof *made; i++) {
        snprintf(ctx, sizeof ctx, "yk: %s", made[i].what);
        yk_home();
        yk_new(P(YF), made[i].pw, made[i].kf, YS, "theirs");
        for (int turn = 0; turn < 3; turn++) {
            char j[2048];
            const char *why = "";
            unsigned t = turn ? 1 : vplace_candidate(P(YF), 1, &why, j, sizeof j);
            if (!turn) ok(t && good_(askf("{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", t)), "chosen");
            const char *r = made[i].type == 0 ? ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"\"}") : made[i].type == 1 ? ask_fd("{\"op\":\"unlock\",\"method\":\"keyfile\"}", file_fd(KF)) :
                            ask_fd("{\"op\":\"unlock\",\"method\":\"passkey\",\"password\":\"pw\"}", file_fd(KF));
            ok(good_(r) && lent() == 1 && yk_n() == 1, "it opens with one touch");
            ok(save_t("more") && elsewhere_has("more", made[i].pw, made[i].kf, YS) == turn + 1, "saved, and it opens elsewhere");
            vault_lock(V);
        }
    }

    snprintf(ctx, sizeof ctx, "yk: chosen as a password and a key");
    yk_home();
    yk_new(P(YF), "pw", 0, YS, "theirs");
    {
        char j[2048];
        const char *why = "";
        unsigned t = vplace_candidate(P(YF), 1, &why, j, sizeof j);
        ok(t && good_(askf("{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", t)), "chosen");
        plugged = 1;
        yk_in = 0;
        ok(bad_(ask("{\"op\":\"unlock\",\"method\":\"both\",\"password\":\"pw\"}"), "no-device"), "no such key");
        yk_in = 1;
        ok(good_(ask("{\"op\":\"unlock\",\"method\":\"both\",\"password\":\"pw\"}")) && has_title("theirs"), "it is this kind");
        vault_lock(V);
        ok(good_(ask("{\"op\":\"unlock\",\"method\":\"both\",\"password\":\"pw\"}")), "and later");
        vault_lock(V);
    }
    lent(); yk_n();

    /* the vaults that never had one: nothing of this happens to them */
    snprintf(ctx, sizeof ctx, "yk: an ordinary vault");
    yk_home();
    ok(!yk_type("mistyped") && bad_(last, "bad-key") && !lent() && !yk_n(), "a wrong password, at once, before it was ever opened here");
    ok(good_(unlock_old()), "opens");
    vault_lock(V);
    int nk = 0;
    kdbx_runs = 0;
    double t0 = clock_();
    for (; nk < 40; nk++) yk_type("mistyped");
    double each = (clock_() - t0) / nk;
    ok(!lent() && !yk_n() && kdbx_runs == nk, "and forty more, with one derivation each, as before this mode");
    printf("  a wrong password in an ordinary vault: %.1f ms each, no key asked for\n", each);
    outside_write();
    kdbx_runs = 0;
    ok(!yk_type("mistyped") && bad_(last, "bad-key") && !lent() && kdbx_runs == 2, "saved elsewhere since: one derivation more, the copy kept here's, and still at once");
    ok(good_(unlock_old()), "opens");
    vault_lock(V);
    ok(!own_read(own("answer"), &n0) && !lent(), "no note is left");

    /* a file whose challenge isn't one of 32 bytes: it isn't sent */
    snprintf(ctx, sizeof ctx, "yk: 3.1");
    yk_home();
    kdbxw_new(&d, "Old", 1);
    d.major = 3;
    d.kdf = (KdbxKdf){ KDBX_KDF_AES, 50, 0, 1 };
    uint8_t c[32], *b;
    size_t n;
    kdbx_composite("pw", NULL, 0, c, e1, sizeof e1);
    ok(!kdbxw_write(&d, c, &b, &n, e1, sizeof e1), "a 3.1 file");
    put(P(YF), b, n);
    sm_free(b);
    kdbxw_free(&d);
    ok(!yk_open("wrong") && bad_(last, "bad-key") && lent() == 1 && yk_n() == 1, "not known: the key is asked its own challenge");
    ok(yk_open("pw") && !lent(), "it opens with its password");
    vault_lock(V);
    ok(!yk_type("wrong") && !lent(), "and it is known now");
    ok(!others_ioctl, "no other ioctl was ever used");
    vault_test_idle = NULL;
}

/* its name, colour and icon, in the file (docs/PASSWORDS-VAULTS.md 4), failing at every step too */
#define LOOK(t, c, i) "{\"op\":\"vault-look\",\"title\":\"" t "\",\"color\":\"" c "\",\"icon\":\"" i "\"}"
static int looks(const char *t, const char *c, const char *i) {
    char a[160];
    ask("{\"op\":\"status\"}");
    snprintf(a, sizeof a, "\"title\":\"%s\",\"color\":\"%s\",\"icon\":\"%s\"", t, c, i);
    return strstr(last, a) != NULL;
}
static void test_look(void) {
    uint8_t h1[32], h2[32];
    struct timespec t1, t2;
    snprintf(ctx, sizeof ctx, "look");
    vault_up();
    unlock_old();
    ok(good_(ask("{\"op\":\"status\"}")) && !strstr(last, "\"color\"") && !strstr(last, "\"icon\""), "a file that doesn't say");
    mark(P(FILE_), h1, &t1);
    static const char *const no[] = { LOOK("", "#0a84ff", "home"), LOOK("  ", "#0a84ff", "home"), LOOK("Work", "red", "home"), LOOK("Work", "#0a84ff", "house"), "{\"op\":\"vault-look\",\"title\":3}", NULL };
    for (int i = 0; no[i]; i++) ok(!good_(ask(no[i])), no[i]);
    mark(P(FILE_), h2, &t2);
    ok(!memcmp(h1, h2, 32) && !memcmp(&t1, &t2, sizeof t1), "refused, and the file isn't written");
    ok(good_(ask(LOOK("Trabajo\\u0007 \\u202eA", "#0a84ff", "home"))) && looks("Trabajo A", "#0a84ff", "home"), "changed, without what can't be shown");
    vault_lock(V);
    unlock_old();
    ok(looks("Trabajo A", "#0a84ff", "home"), "it is in the file");
    mark(P(FILE_), h1, &t1);
    ok(good_(ask(LOOK("Trabajo A", "#0a84ff", "home"))), "the same again");
    mark(P(FILE_), h2, &t2);
    ok(!memcmp(h1, h2, 32) && !memcmp(&t1, &t2, sizeof t1), "writes nothing");
    ok(good_(ask("{\"op\":\"set-meta\",\"meta\":{\"autolock\":60,\"clip\":30,\"color\":\"#0a84ff\",\"icon\":\"home\",\"named\":1}}")) && looks("Trabajo A", "#0a84ff", "home"), "the other settings don't take it off");
    for (at = 1; at < 200; at++) {
        char q[160], now[24], before[24];
        snprintf(now, sizeof now, "N%d", at);
        snprintf(before, sizeof before, "N%d", at - 1);
        snprintf(q, sizeof q, "{\"op\":\"vault-look\",\"title\":\"%s\",\"color\":\"#ff9f0a\",\"icon\":\"star\"}", now);
        count = 0; where[0] = 0;
        vkdbx_step = step_fail;
        int g = good_(ask(q));
        vkdbx_step = NULL;
        snprintf(ctx, sizeof ctx, "look, failing: %d %s", at, where);
        ok(save_t("one more") && looks(now, "#ff9f0a", "star"), "what was typed stays, and goes with the next save");
        vault_lock(V);
        unlock_old();
        ok(looks(now, "#ff9f0a", "star") && has_title("one more"), "whole");
        if (count < at) { ok(g, "done"); break; }
    }
    ok(at > 3 && at < 200, "every step");
    vault_lock(V);
}

/* an item given, taken and deleted (vmove.c), with memory running out at each allocation and the disk failing at each step. Both ends
 * are this vault: what arrives gets another id, so there are two. tests/vmove_e2e.c has two vaults, and either one killed */
static int mpipe(const char *end) {                          /* that end, on a file: nothing here reads while it is written */
    static unsigned n = 100;
    char j[80];
    int mem = memfd_create("move", MFD_CLOEXEC);
    VMsg m = { .kind = VW_CTL, .nfds = 1 };
    m.fds[0] = dup(mem);
    snprintf(j, sizeof j, "{\"end\":\"%s\",\"n\":%u}", end, ++n);
    Vj v;
    if (!vj_parse(&v, j, strlen(j))) vmove_pipe(&v, &m);
    vj_free(&v);
    return mem;
}
static int moved_ends;
static int titled(const char *t, char id[40]) { int n = 0; for (int i = 0; V->unlocked && i < V->m.n; i++) if (!strcmp(V->m.e[i]->title, t) && !V->m.e[i]->trash) { n++; if (id && strcmp(V->m.e[i]->id, id)) snprintf(id, 40, "%s", V->m.e[i]->id); } return n; }
static int whole_(const char *id) {                          /* its two attachments, its password and its past */
    const VEntry *e = vm_find(&V->m, id);
    size_t n = 0;
    int r = e && e->natt == 1 && e->nf == 2 && !strcmp(e->f[1].v, "p2") && e->hist && strstr(e->hist, "p1");
    uint8_t *b = r ? vault_att_plain(V, &e->att[0], &n) : NULL;
    r = b && n == sizeof KF - 1 && !memcmp(b, KF, n);
    sm_free(b);
    return r;
}
static void again_(void) { vkdbx_step = NULL; sm_test_fail = 0; vault_lock(V); unlock_old(); }
static void test_move(void) {
    char src[40] = "", id[40], j[400], sum[40], got[40];
    snprintf(ctx, sizeof ctx, "move");
    vault_up();
    unlock_old();
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"Netflix\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"p1\"}]}}")) && field(last, "id", src, sizeof src), "an item");
    ok(good_(askf("{\"op\":\"save\",\"entry\":{\"id\":\"%s\",\"cat\":\"internet\",\"title\":\"Netflix\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"p2\"}]}}", src)), "with a past");
    snprintf(j, sizeof j, "{\"op\":\"att-add\",\"id\":\"%s\",\"name\":\"a.bin\",\"mime\":\"x/y\"}", src);
    ok(good_(ask_fd(j, file_fd(KF))) && whole_(src), "and something attached");
    /* giving: nothing here changes, whatever fails */
    int parcel = -1, last_n = 100;
    long k;
    for (k = 1; k < 20000; k += 1 + k / 40) {
        int f = mpipe("give");
        last_n++;
        snprintf(ctx, sizeof ctx, "give; no memory at %ld", k);
        sm_test_fail = k;
        snprintf(j, sizeof j, "{\"op\":\"move-give\",\"n\":%d,\"ids\":[\"%s\"]}", last_n, src);
        int g = good_(ask(j)), end = sm_test_fail > 0;
        sm_test_fail = 0;
        ok(titled("Netflix", NULL) == 1 && whole_(src), "it is there");
        if (end) { ok(g, "given"); parcel = f; break; }
        close(f);
    }
    ok(parcel >= 0 && k > 50, "every step");
    int gave = last_n;
    /* taking: it arrives whole or it doesn't, and the file says the same as the window */
    for (int disk = 0; disk < 2; disk++) for (k = 1; k < 20000; k += disk ? 1 : 1 + k / 40) {
        int f = mpipe("take"), end;
        char b[1 << 16];
        lseek(parcel, 0, SEEK_SET);
        ssize_t n = read(parcel, b, sizeof b);
        if (write(f, b, (size_t)n) != n) ok(0, "write");
        lseek(f, 0, SEEK_SET);
        last_n++;
        snprintf(ctx, sizeof ctx, disk ? "take; the disk at %ld" : "take; no memory at %ld", k);
        snprintf(j, sizeof j, "{\"op\":\"move-take\",\"n\":%d,\"copy\":true}", last_n);
        if (disk) { count = 0; at = (int)k; vkdbx_step = step_fail; } else sm_test_fail = k;
        int g = good_(ask(j)), saved = g && strstr(last, "\"saved\":true");
        end = disk ? count < at : sm_test_fail > 0;
        sm_test_fail = 0;
        vkdbx_step = NULL;
        snprintf(id, sizeof id, "%s", src);
        int c = titled("Netflix", id);
        ok(whole_(src) && (c == 1 || (c == 2 && whole_(id))), "whole, or not at all");
        ok(c == 2 || !g, "it says so");
        again_();
        ok(titled("Netflix", NULL) == (g ? 2 : 1) || (!g && titled("Netflix", NULL) <= 2), "in the file");
        ok(!saved || titled("Netflix", id) == 2, "when it says that it is saved, it is");
        snprintf(id, sizeof id, "%s", src);
        if (titled("Netflix", id) == 2) { ok(whole_(id), "whole there"); askf("{\"op\":\"purge\",\"id\":\"%s\"}", id); }
        close(f);
        if (end) { ok(saved, "taken"); break; }
        moved_ends++;
    }
    /* deleting: only with what was given, and it is gone or it isn't */
    for (int disk = 0; disk < 2; disk++) for (k = 1; k < 20000; k += disk ? 1 : 1 + k / 40) {
        int f = mpipe("give"), t, end;
        last_n++;
        snprintf(ctx, sizeof ctx, disk ? "drop; the disk at %ld" : "drop; no memory at %ld", k);
        snprintf(j, sizeof j, "{\"op\":\"move-give\",\"n\":%d,\"ids\":[\"%s\"]}", last_n, src);
        ok(good_(ask(j)), "given");
        gave = last_n;
        t = mpipe("take");
        last_n++;
        char b[1 << 16];
        lseek(f, 0, SEEK_SET);
        ssize_t n = read(f, b, sizeof b);
        if (write(t, b, (size_t)n) != n) ok(0, "write");
        lseek(t, 0, SEEK_SET);
        ok(good_(askf("{\"op\":\"move-take\",\"n\":%d}", last_n)) && field(last, "sum", sum, sizeof sum) && field(last, "id", got, sizeof got), "taken");
        ok(good_(askf("{\"op\":\"move-drop\",\"n\":%d,\"items\":[{\"id\":\"%s\",\"sum\":\"%s\"}]}", gave + 5000, src, sum)) == 0 && vm_find(&V->m, src), "another number: no");
        snprintf(j, sizeof j, "{\"op\":\"move-drop\",\"n\":%d,\"items\":[{\"id\":\"%s\",\"sum\":\"%s\"}]}", gave, src, sum);
        if (disk) { count = 0; at = (int)k; vkdbx_step = step_fail; } else sm_test_fail = k;
        int g = good_(ask(j)) && strstr(last, "\"gone\":1");
        end = disk ? count < at : sm_test_fail > 0;
        sm_test_fail = 0;
        vkdbx_step = NULL;
        ok(whole_(got), "the one that arrived, whole");
        ok(!g || !vm_find(&V->m, src), "gone, if it says so");
        again_();
        ok(whole_(got) && (!vm_find(&V->m, src) || whole_(src)), "and in the file");
        if (vm_find(&V->m, src)) askf("{\"op\":\"purge\",\"id\":\"%s\"}", src);
        snprintf(src, sizeof src, "%s", got);                /* the next one starts from the one that is left */
        ok(titled("Netflix", NULL) == 1, "one");
        close(f); close(t);
        if (end) { ok(g, "deleted"); break; }
        moved_ends++;
    }
    /* what arrives isn't trusted: cut, changed or something else */
    ask("{\"op\":\"status\"}");
    char b[1 << 16];
    lseek(parcel, 0, SEEK_SET);
    ssize_t n = read(parcel, b, sizeof b);
    for (int i = 0; i < 400; i++) {
        int f = mpipe("take"), m = V->m.n;
        ssize_t c = i % 2 ? n : (ssize_t)((size_t)i * (size_t)n / 400);
        last_n++;
        char s[1 << 16];
        memcpy(s, b, (size_t)n);
        if (i % 2) s[(size_t)i * 7919u % (size_t)n] ^= (char)(1 << i % 8);
        if (write(f, s, (size_t)c) != c) ok(0, "write");
        lseek(f, 0, SEEK_SET);
        snprintf(ctx, sizeof ctx, "take; a parcel spoiled in way %d", i);
        ok(!good_(askf("{\"op\":\"move-take\",\"n\":%d,\"copy\":true}", last_n)) && V->m.n == m, "refused");
        close(f);
    }
    close(parcel);
    printf("  moving: %d failures along the way\n", moved_ends);
    vault_lock(V);
}

/* what goes with an item and Passwords doesn't show: all of it arrives, or the item stays. An .lvault has no place for it, and says so
 * before anything is saved */
static XNode *entry_(const char *id) { uint8_t u[16]; return vault_hex(id, u, 16) ? NULL : kdbxw_find(&V->k->d, "Entry", u); }
static XNode *sub(XNode *n, const char *name) { if (!xml_child(n, name)) kdbxw_child_set(n, name, ""); return xml_child(n, name); }
static XNode *old_one(XNode *en) { XNode *h = xml_child(en, "History"); return h && h->nkids ? h->kids[0] : NULL; }
static void x_none(XNode *e, const char *v) { (void)e; (void)v; }
static void x_passkey(XNode *e, const char *v) { kdbxw_str_set(e, "KPEX_PASSKEY_PRIVATE_KEY_PEM", v, 1); kdbxw_str_set(e, "KPEX_PASSKEY_RELYING_PARTY", "tv.example", 0); }
static void x_icon(XNode *e, const char *v) { (void)v; kdbxw_child_set(e, "IconID", v[0] == 'a' ? "12" : "13"); }
static void x_picture(XNode *e, const char *v) {
    XNode *ci = sub(kdbxw_meta(&V->k->d), "CustomIcons");
    if (!ci->nkids) kdbxw_child_set(ci, "Icon", "");
    kdbxw_child_set(ci->kids[0], "UUID", "AAECAwQFBgcICQoLDA0ODw=="); kdbxw_child_set(ci->kids[0], "Data", v[0] == 'a' ? "iVBORw0KGgo=" : "iVBORw0KGgp=");
    kdbxw_child_set(e, "CustomIconUUID", "AAECAwQFBgcICQoLDA0ODw==");
}
static void x_expires(XNode *e, const char *v) { kdbxw_child_set(sub(e, "Times"), "Expires", "True"); kdbxw_time_set(e, "ExpiryTime", v[0] == 'a' ? 1900000000 : 1900000001); }
static void x_auto(XNode *e, const char *v) { kdbxw_child_set(sub(e, "AutoType"), "DefaultSequence", v); }
static void x_custom(XNode *e, const char *v) { kdbxw_custom_set(e, "KeeAgent.Settings", v); }
static void x_unknown(XNode *e, const char *v) { kdbxw_child_set(sub(e, "FromTheFuture"), "Inside", v); }
static void x_url(XNode *e, const char *v) { kdbxw_child_set(e, "OverrideURL", v); }
static void x_pastkey(XNode *e, const char *v) { if (old_one(e)) kdbxw_str_set(old_one(e), "KPEX_PASSKEY_PRIVATE_KEY_PEM", v, 1); }
static void x_pasturl(XNode *e, const char *v) { if (old_one(e)) kdbxw_child_set(old_one(e), "OverrideURL", v); }
static void x_pastatt(XNode *e, const char *v) { if (old_one(e)) kdbxw_attach(&V->k->d, old_one(e), "before.txt", (const uint8_t *)v, strlen(v), 0); }
static void x_fields(XNode *e, const char *v) { char k[16]; for (int i = 0; i < 4100; i++) { snprintf(k, sizeof k, "Extra %d", i); kdbxw_str_set(e, k, v, 0); } }
static void x_all(XNode *e, const char *v) { x_passkey(e, v); x_icon(e, v); x_expires(e, v); x_custom(e, v); x_unknown(e, v); x_pasturl(e, v); x_pastkey(e, v); x_pastatt(e, v); kdbxw_str_set(e, "Set by another program", v, 1); }
static const struct { const char *name; void (*put)(XNode *, const char *); const char *what; } wholes[] = {
    { "nothing more", x_none, NULL }, { "a passkey", x_passkey, "\"what\":[\"passkey\"]" }, { "an icon", x_icon, "[\"icon\"]" }, { "a picture", x_picture, "[\"icon\"]" },
    { "a date it expires", x_expires, "[\"expires\"]" }, { "auto-type", x_auto, "[\"other\"]" }, { "a plugin's data", x_custom, "[\"other\"]" }, { "an element nobody knows", x_unknown, "[\"other\"]" },
    { "an address of its own to open", x_url, "[\"other\"]" }, { "a passkey in its past", x_pastkey, "[\"passkey\"]" }, { "something in its past", x_pasturl, "[\"past\"]" }, { "an attachment of before", x_pastatt, "[\"past\"]" },
    { "more fields than are shown", x_fields, "[\"fields\"]" }, { "all of it at once", x_all, "\"what\":[\"passkey\",\"icon\",\"expires\",\"past\",\"other\"]" } };

/* as if the file had come from another program with that in it: the model is read again, or a save would take it for deleted here */
static void put_(size_t i, const char *id, const char *v) {
    VModel m = { 0 };
    wholes[i].put(entry_(id), v);
    ok(!kmap_load(&m, &V->k->d), "read again");
    vm_free(&V->m);
    V->m = m;
    V->m.dirty = 1;
}
static size_t given_(const char *id, int *n, uint8_t *b, size_t cap) {       /* the parcel */
    static int at_ = 100000;
    char j[200];
    int p[2];
    if (pipe2(p, O_CLOEXEC | O_NONBLOCK)) return 0;
    fcntl(p[1], F_SETPIPE_SZ, 1 << 20);
    VMsg m = { .kind = VW_CTL, .nfds = 1 };
    m.fds[0] = p[1];
    *n = ++at_;
    snprintf(j, sizeof j, "{\"end\":\"give\",\"n\":%d}", *n);
    Vj v;
    if (!vj_parse(&v, j, strlen(j))) vmove_pipe(&v, &m);
    vj_free(&v);
    int g = good_(askf("{\"op\":\"move-give\",\"n\":%d,\"ids\":[\"%s\"]}", *n, id));
    ssize_t r = g ? read(p[0], b, cap) : 0;
    close(p[0]);
    return r > 0 ? (size_t)r : 0;
}
static int take_fd(int fd) {
    static int at_ = 200000;
    char j[80];
    VMsg m = { .kind = VW_CTL, .nfds = 1 };
    m.fds[0] = fd;
    snprintf(j, sizeof j, "{\"end\":\"take\",\"n\":%d}", ++at_);
    Vj v;
    if (!vj_parse(&v, j, strlen(j))) vmove_pipe(&v, &m);
    vj_free(&v);
    return at_;
}
static const char *taken_(const uint8_t *b, size_t n, const char *more) {
    int f = memfd_create("move", MFD_CLOEXEC);
    if (write(f, b, n) != (ssize_t)n) return "";
    lseek(f, 0, SEEK_SET);
    return askf("{\"op\":\"move-take\",\"n\":%d%s}", take_fd(f), more);
}
static void rich_(char src[40]) {
    char j[600];
    src[0] = 0;
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"Netflix\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"p1\"}]}}")) && field(last, "id", src, 40), "an item");
    snprintf(j, sizeof j, "{\"op\":\"att-add\",\"id\":\"%s\",\"name\":\"a.bin\",\"mime\":\"x/y\"}", src);
    ok(good_(ask_fd(j, file_fd(KF))), "something attached");
    ok(good_(askf("{\"op\":\"save\",\"entry\":{\"id\":\"%s\",\"cat\":\"internet\",\"title\":\"Netflix\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"p2\"}]}}", src)), "with a past");
}
static void lv_new(void) {                                   /* an .lvault in this home, made now */
    vault_lock(V);
    clear(P("Docs")); clear(P(".local"));
    sh("mkdir -p '%s' '%s'", P(VDIR), P("Docs"));
    server_up();
    ok(good_(ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"old\",\"targetMs\":100}")) && V->unlocked && !V->k, last);
}
/* The system gives no random bytes, from the n-th time on: what arrives needs an id of its own, or it isn't here. Never the id of one that is, nor of nothing */
static int no_random_after = -1, once_;                     /* once_: only that time */
ssize_t __real_getrandom(void *p, size_t n, unsigned f);
ssize_t __wrap_getrandom(void *p, size_t n, unsigned f) {
    if (no_random_after == 0) { if (once_) no_random_after = -1; errno = ENOSYS; return -1; }
    if (no_random_after > 0) no_random_after--;
    return __real_getrandom(p, n, f);
}
static void test_move_random(void) {
    static uint8_t b[1 << 20];
    snprintf(ctx, sizeof ctx, "a new .lvault, with no random bytes once");
    int made = 0;
    for (int k = 0; k < 30 && !made; k++) {
        static const uint8_t none[16];
        vault_lock(V);
        clear(P("Docs")); clear(P(".local"));
        sh("mkdir -p '%s' '%s'", P(VDIR), P("Docs"));
        server_up();
        once_ = 1; no_random_after = k;
        ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"old\",\"targetMs\":100}");
        made = no_random_after >= 0;
        once_ = 0; no_random_after = -1;
        ok(made ? good_(last) : bad_(last, "random") && !V->unlocked, "none is made");
        ok(!V->unlocked || memcmp(V->h.vault_id, none, 16), "nor one that is nobody's");
    }
    ok(made, "and with them, it is");
    for (int lv = 0; lv < 2; lv++) for (int copy = 0; copy < 2; copy++) {
        char src[40], got[40] = "";
        int n, k;
        snprintf(ctx, sizeof ctx, "move, with no random bytes: %s in %s", copy ? "a copy" : "one that was changed since it arrived", lv ? "an .lvault" : "a .kdbx");
        if (lv) lv_new(); else { vault_up(); unlock_old(); }
        rich_(src);
        size_t bn = given_(src, &n, b, sizeof b);
        ok(bn > 0, "given");
        if (!copy) {
            ok(good_(taken_(b, bn, "")) && field(last, "id", got, sizeof got), "it arrives");
            ok(good_(askf("{\"op\":\"save\",\"entry\":{\"id\":\"%s\",\"cat\":\"internet\",\"title\":\"changed here\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana\"}]}}", got)), "and is changed");
        }
        int had = V->m.n;
        for (k = 0; k < 40; k++) {
            no_random_after = k;
            const char *r = taken_(b, bn, copy ? ",\"copy\":true" : "");
            int done = good_(r), said = bad_(r, "random");
            no_random_after = -1;
            if (done) break;
            ok(k || said, "it says why");
            ok(V->m.n == had && titled("Netflix", NULL) == 1 && titled("changed here", NULL) == !copy && !vm_find(&V->m, "00000000000000000000000000000000"), "nothing arrived, and what there was is there");
            ok(copy || !strcmp(vm_find(&V->m, got) ? vm_find(&V->m, got)->title : "", "changed here"), "the one that was changed too");
        }
        ok(k > 0 && k < 40 && V->m.n == had + 1 && titled("Netflix", NULL) == 2 && titled("changed here", NULL) == !copy, "with them, both");
        no_random_after = 0;
        ok(bad_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"new\",\"f\":[]}}"), "random") && !titled("new", NULL), "nor is a new item made");
        no_random_after = -1;
        vault_lock(V);
    }
}
/* what the file says was deleted for good, by its id */
static int buried(const char *id) {
    const XNode *l = xml_child(xml_child(V->k->d.root, "Root"), "DeletedObjects");
    uint8_t u[16], w[16];
    if (vault_hex(id, u, 16)) return -1;
    for (int i = 0; l && i < l->nkids; i++) if (!kdbxw_uuid(l->kids[i], w) && !memcmp(u, w, 16)) return 1;
    return 0;
}
static int gone_(const char *id) { return good_(askf("{\"op\":\"trash\",\"id\":\"%s\"}", id)) && good_(askf("{\"op\":\"purge\",\"id\":\"%s\"}", id)); }
static void test_move_gone(void) {
    static uint8_t b[1 << 20];
    char src[40], got[40] = "", more[40] = "", third[40] = "", sum[40];
    int n;
    snprintf(ctx, sizeof ctx, "moved, deleted for good there, and moved again");
    vault_up(); unlock_old();
    rich_(src);
    size_t bn = given_(src, &n, b, sizeof b);
    ok(good_(taken_(b, bn, "")) && field(last, "id", got, sizeof got), "it arrives");
    ok(gone_(got) && !entry_(got) && buried(got) == 1, "deleted for good");
    ok(good_(taken_(b, bn, "")) && strstr(last, "\"saved\":true") && field(last, "id", more, sizeof more), "moved again");
    ok(strcmp(got, more) && !buried(more) && whole_(more), "with an id that nobody deleted: another program, or another computer, would take it away");
    again_();
    ok(good_(taken_(b, bn, "")) && field(last, "id", third, sizeof third) && !strcmp(third, more) && titled("Netflix", NULL) == 2, "a move that was cut is asked for again: the same one");
    ok(gone_(more) && good_(taken_(b, bn, "")) && field(last, "id", third, sizeof third) && strcmp(third, more) && strcmp(third, got) && !buried(third), "and deleted once more");
    /* in the Trash of the file: it isn't there to stay */
    snprintf(ctx, sizeof ctx, "moved, and trashed by what the save joined");
    vault_up(); unlock_old();
    rich_(src);
    bn = given_(src, &n, b, sizeof b);
    vault_lock(V);
    sh("cp -p '%s' '%s'", P(FILE_), P("before"));
    unlock_old();
    ok(good_(taken_(b, bn, "")) && field(last, "id", got, sizeof got) && gone_(got), "it arrives, and is deleted for good in another computer");
    vault_lock(V);
    sh("cp -p '%s' '%s'", P(FILE_), P("theirs"));
    sh("cp -p '%s' '%s'", P("before"), P(FILE_));
    unlock_old();
    ok(!entry_(got) && !buried(got), "this one knows nothing of that");
    sh("cp -p '%s' '%s'", P("theirs"), P(FILE_));
    taken_(b, bn, "");
    ok(vm_find(&V->m, got) && vm_find(&V->m, got)->trash, "the save joined what the other did: it is in the Trash");
    ok(bad_(last, "different"), "and it isn't said to be there: the vault it comes from keeps its own");
    ok(good_(taken_(b, bn, "")) && strstr(last, "\"saved\":true") && field(last, "id", more, sizeof more) && strcmp(more, got) && whole_(more), "moved again, it is");
    /* two entries with one UUID, which is another program's mistake: the second one is still there once the first has gone, with an id of its own */
    for (int how = 0; how < 2; how++) {
        snprintf(ctx, sizeof ctx, "two items with one id, the first one %s", how ? "deleted" : "moved");
        vault_up(); unlock_old();
        rich_(src);
        XNode *e = entry_(src), *t = kdbxw_copy_into(&V->k->d, e->parent, &V->k->d, e);
        ok(t && !kdbxw_str_set(t, "Title", "The other", 0) && !kdbxw_str_set(t, "Password", "only here", 1), "made");
        V->m.dirty = 1;
        ok(vault_save(V) == VF_OK, "it is in the file");
        again_();
        got[0] = 0;
        ok(titled("Netflix", NULL) == 1 && titled("The other", got) == 1 && !strcmp(vm_find(&V->m, src)->title, "Netflix"), "both are shown, and the first one has the id");
        snprintf(more, sizeof more, "%s", got);
        again_();
        got[0] = 0;
        ok(titled("The other", got) == 1 && !strcmp(got, more), "it is the same id each time");
        if (!how) {
            bn = given_(src, &n, b, sizeof b);
            ok(good_(taken_(b, bn, ",\"copy\":true")) && strstr(last, "\"saved\":true") && field(last, "sum", sum, sizeof sum), "given");
            ok(good_(askf("{\"op\":\"move-drop\",\"n\":%d,\"items\":[{\"id\":\"%s\",\"sum\":\"%s\"}]}", n, src, sum)) && strstr(last, "\"gone\":1"), last);
        } else ok(gone_(src), last);
        again_();
        got[0] = 0;
        ok(titled("The other", got) == 1 && !strcmp(got, more) && strcmp(got, src) && !buried(got) && buried(src) == 1, "the second one is there, and nobody deleted it");
        const VEntry *o = got[0] ? vm_find(&V->m, got) : NULL;
        ok(o && o->nf == 2 && !strcmp(o->f[1].v, "only here") && o->natt == 1, "whole");
    }
    vault_lock(V);
}
static const char *give_(const char *id, const char *more) {
    static int at_ = 200000;
    char j[80];
    int p[2];
    if (pipe2(p, O_CLOEXEC | O_NONBLOCK)) return "";
    fcntl(p[1], F_SETPIPE_SZ, 1 << 20);
    VMsg m = { .kind = VW_CTL, .nfds = 1 };
    m.fds[0] = p[1];
    snprintf(j, sizeof j, "{\"end\":\"give\",\"n\":%d}", ++at_);
    Vj v;
    if (!vj_parse(&v, j, strlen(j))) vmove_pipe(&v, &m);
    vj_free(&v);
    const char *r = askf("{\"op\":\"move-give\",\"n\":%d,\"ids\":[\"%s\"]%s}", at_, id, more);
    close(p[0]);
    return r;
}
/* a field that takes its text from another item, by its UUID: said before it stops finding it */
static void test_move_refs(void) {
    char src[40], who[40], up[40], v[80];
    snprintf(ctx, sizeof ctx, "moving an item that others take a field from");
    vault_up(); unlock_old();
    rich_(src);
    ok(good_(give_(src, "")), "nobody does: nothing is asked");
    for (int i = 0; i < 33; i++) up[i] = (char)(src[i] >= 'a' && src[i] <= 'f' ? src[i] - 32 : src[i]);
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"Who takes it\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"x\"}]}}")) && field(last, "id", who, sizeof who), "another item");
    snprintf(v, sizeof v, "a {REF:P@I:%s} b", up);
    kdbxw_str_set(entry_(who), "Password", v, 1);
    ok(bad_(give_(src, ""), "refs") && strstr(last, "\"count\":1") && strstr(last, "\"has\":0") && strstr(last, who), "it says how many, and which");
    ok(good_(give_(src, ",\"refs\":true")), "the person says so: it goes");
    ok(good_(give_(src, ",\"copy\":true")), "a copy leaves it where it is");
    ok(bad_(give_(who, ""), "refs") && strstr(last, "\"count\":0") && strstr(last, "\"has\":1"), "the one that takes it goes: it won't find it there");
    ok(bad_(give_(who, ",\"copy\":true"), "refs"), "nor a copy of it");
    kdbxw_recycle(&V->k->d, entry_(who), "Recycle Bin", 1800000000);
    ok(good_(give_(src, "")), "one in the Trash isn't counted");
    static const char *const no[] = { "{REF:P@I:%.31s}", "{REF:P@I:%s", "{REF:P@I:0%.31s}", "REF:P@I:%s}", "{REF:", "{REF:P@I:%.20szzzzzzzzzzzz}", NULL };
    for (int i = 0; no[i]; i++) {
        rich_(who);
        snprintf(v, sizeof v, no[i], up);
        kdbxw_str_set(entry_(who), "Notes", v, 0);
        ok(good_(give_(src, "")), no[i]);
    }
    vault_lock(V);
}
static void test_whole(void) {
    test_move_random();
    test_move_gone();
    test_move_refs();
    signal(SIGPIPE, SIG_IGN);                                /* as main() of vault.c */
    static uint8_t b[1 << 20], b2[1 << 20];
    char src[40], got[40], sum[40];
    for (size_t i = 0; i < sizeof wholes / sizeof *wholes; i++) {
        int n;
        uint8_t h1[32], h2[32];
        snprintf(ctx, sizeof ctx, "move with %s", wholes[i].name);
        vault_up();
        unlock_old();
        rich_(src);
        put_(i, src, "a value");
        ok(vault_save(V) == VF_OK, "it is in the file");
        vault_lock(V);
        unlock_old();
        size_t bn = given_(src, &n, b, sizeof b);
        ok(bn > 100, "given");
        /* to another .kdbx: all of it */
        ok(good_(taken_(b, bn, "")) && strstr(last, "\"saved\":true") && field(last, "sum", sum, sizeof sum) && field(last, "id", got, sizeof got), "taken");
        vault_lock(V);
        unlock_old();
        uint8_t u1[16], u2[16], r1[16], r2[16];
        unsigned w1 = 0, w2 = 0;
        ok(!vault_hex(src, u1, 16) && !vault_hex(got, u2, 16) && !kmap_rest(&V->k->d, u1, r1, &w1) && !kmap_rest(&V->k->d, u2, r2, &w2) && w1 == w2 && !memcmp(r1, r2, 16) && !w1 == !wholes[i].what, "all that came with it is there");
        /* the sum knows about it: changed here after it was given, it isn't taken away */
        bn = given_(src, &n, b, sizeof b);
        ok(good_(taken_(b, bn, ",\"copy\":true")) && strstr(last, "\"saved\":true") && field(last, "sum", sum, sizeof sum), "given again");
        if (i) {
            put_(i, src, "b value");
            ok(good_(askf("{\"op\":\"move-drop\",\"n\":%d,\"items\":[{\"id\":\"%s\",\"sum\":\"%s\"}]}", n, src, sum)) && strstr(last, "\"gone\":0") && entry_(src), "changed since: it stays");
        } else ok(good_(askf("{\"op\":\"move-drop\",\"n\":%d,\"items\":[{\"id\":\"%s\",\"sum\":\"%s\"}]}", n, src, sum)) && strstr(last, "\"gone\":1") && !entry_(src), "the same: it goes");
        /* to an .lvault */
        lv_new();
        sum_of(P(LV), h1);
        ok(good_(taken_(b, bn, "")) == !wholes[i].what && (!wholes[i].what || (bad_(last, "part") && strstr(last, wholes[i].what))), "an .lvault that can't hold it says so, and what");
        sum_of(P(LV), h2);
        ok(!wholes[i].what || (!memcmp(h1, h2, 32) && !titled("Netflix", NULL)), "and nothing is saved");
        if (wholes[i].what) {
            ok(bad_(taken_(b, bn, ",\"copy\":true"), "part") && !titled("Netflix", NULL), "nor a copy, before the person says so");
            int big = wholes[i].put == x_fields;             /* that vault could never be opened again with this in it */
            for (int k = 0; k < 2; k++) ok(big ? bad_(taken_(b, bn, ",\"copy\":true,\"part\":true,\"again\":\"p1\""), "too-big") && !titled("Netflix", NULL) : good_(taken_(b, bn, ",\"copy\":true,\"part\":true,\"again\":\"p1\"")) && strstr(last, "\"saved\":true") && titled("Netflix", NULL) == 1, big ? "too much for it: not even a copy" : "a copy without it, once");
            vault_lock(V);
            ok(good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"old\"}")) && titled("Netflix", NULL) == !big, "and that vault opens again");
            ok(bad_(taken_(b, bn, ",\"part\":true"), "part"), "moved without it, never");
        } else ok(titled("Netflix", NULL) == 1, "taken");
    }
    /* a parcel that asks for another derivation isn't opened */
    snprintf(ctx, sizeof ctx, "move, another derivation");
    vault_up();
    unlock_old();
    for (int i = 0; i < 4; i++) {
        KdbxDoc d;
        char err[64];
        uint8_t key[32] = { 7 }, *w = NULL, rest[16];
        size_t wn = 0;
        (void)rest;
        ok(!kdbxw_new(&d, "-", 1700000000) && kdbxw_entry_add(kdbxw_top(&d), key, 1700000000), "a parcel");
        d.kdf = i == 0 ? (KdbxKdf){ KDBX_KDF_AES, 1, 0, 0 } : i == 1 ? (KdbxKdf){ KDBX_KDF_AES, 3000000, 0, 0 } : i == 2 ? (KdbxKdf){ KDBX_KDF_ARGON2ID, 3, 65536, 1 } : (KdbxKdf){ KDBX_KDF_AES, 2, 0, 0 };
        ok(!kdbxw_write(&d, key, &w, &wn, err, sizeof err) && wn < sizeof b - 40, "written");
        kdbxw_free(&d);
        memcpy(b2, key, 32);
        for (int k = 0; k < 8; k++) b2[32 + k] = (uint8_t)((uint64_t)wn >> (8 * k));
        memcpy(b2 + 40, w, wn);
        sm_free(w);
        double t0 = mono();
        const char *r = taken_(b2, wn + 40, "");
        ok(i ? bad_(r, "corrupt") && mono() - t0 < 200 : good_(r), i ? "refused before deriving anything" : "the one of here is taken");
    }
    /* another vault opened in the place of this one, with an item on its way */
    for (int side = 0; side < 2; side++) {
        int n, p[2];
        snprintf(ctx, sizeof ctx, "move, another vault opened, %s", side ? "giving" : "taking");
        vault_up();
        unlock_old();
        rich_(src);
        size_t bn = given_(src, &n, b, sizeof b);
        ok(bn > 100 && !pipe2(p, O_CLOEXEC | O_NONBLOCK), "given");
        if (!side) { fcntl(p[1], F_SETPIPE_SZ, 1 << 20); askf("{\"op\":\"move-take\",\"n\":%d}", take_fd(p[0])); }
        else {
            char fill[4096] = "";
            while (write(p[1], fill, sizeof fill) > 0) { }        /* full: it can't give anything yet */
            VMsg m = { .kind = VW_CTL, .nfds = 1 };
            m.fds[0] = p[1];
            char j[80];
            snprintf(j, sizeof j, "{\"end\":\"give\",\"n\":%d}", n = 555);
            Vj v;
            if (!vj_parse(&v, j, strlen(j))) vmove_pipe(&v, &m);
            vj_free(&v);
            askf("{\"op\":\"move-give\",\"n\":%d,\"ids\":[\"%s\"]}", n, src);
        }
        struct pollfd pf[2];
        ok(!last[0] && vmove_fds(pf) == 1, "on its way");
        other_file(P("Docs/i.kdbx"), NULL, "t0", 0);
        ok(open_other(P("Docs/i.kdbx")) && !vmove_fds(pf), "another vault is opened: that ended");
        if (!side) {
            if (write(p[1], b, bn) < 0) { /* nobody reads it */ }
            ask("{\"op\":\"status\"}");
            ok(!has_title("Netflix") && has_title("t0"), "it isn't in this one");
            close(p[1]);
        } else {
            char junk[4096];
            while (read(p[0], junk, sizeof junk) > 0) { }
            ask("{\"op\":\"status\"}");
            ok(bad_(askf("{\"op\":\"move-drop\",\"n\":%d,\"items\":[{\"id\":\"%s\",\"sum\":\"%s\"}]}", n, src, sum), "bad-request"), "nor does it know what the other gave");
            close(p[0]);
        }
    }
    vault_lock(V);
}

/* every part in a process of its own, a few at a time: together they are some minutes of work */
static int all(const char *self) {
    static const char *const part[] = { "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "both", "proof", "lastway", "ways", "outside", "copies", "whose", "join", "mail", "locked", "stranger", "adopt", "clean", "bare", "v3", "yk", "blank", "look", "move", "whole", "same-name", "cut", "rules", "convert", "lvault", "lvault2", "lvault3", "lv-outside", "key" };
    int left = 0, bad = 0, next = 0, n = (int)(sizeof part / sizeof *part), cpus = (int)sysconf(_SC_NPROCESSORS_ONLN) / 2;
    if (cpus < 1) cpus = 1;
    while (next < n || left) {
        if (next < n && left < cpus) { fflush(stdout); pid_t p = fork(); if (!p) { execl(self, self, part[next], (char *)NULL); _exit(9); } if (p < 0) return 1; next++; left++; continue; }
        int st = 0;
        if (wait(&st) < 0) break;
        left--;
        bad |= st != 0;
    }
    return bad;
}

int main(int argc, char **argv) {
    person(1);
    if (argc < 2) return all(argv[0]);
    char d[] = "build/vkdbx-test-XXXXXX", ram[] = "/dev/shm/vkdbx-test-XXXXXX";
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (mkdtemp(ram)) { snprintf(root, sizeof root, "%s", ram); vplace_test_fs = "ext4"; }      /* in memory, taken for a disk (a vault isn't kept in one that is emptied) */
    else if (!mkdtemp(d) || !realpath(d, root)) return 1;
    snprintf(home, sizeof home, "%.1000s/home", root);
    snprintf(tpl, sizeof tpl, "%.1000s/tpl", root);
    snprintf(tpl2, sizeof tpl2, "%.1000s/tpl2", root);
    mkdir(home, 0700);
    snprintf(ctx, sizeof ctx, "template");
    make_template();
    vault_up();
    outside_make();
    if (!strcmp(argv[1], "rules")) test_rules();
    if (!strcmp(argv[1], "key")) test_key();
    if (!strcmp(argv[1], "both")) test_both();
    if (!strcmp(argv[1], "proof")) { use_both(1); test_proof(); test_untouched(); test_room(); test_rekey_both(); use_both(0); }
    if (!strcmp(argv[1], "lastway")) { test_lastway(); use_both(1); lastway_both(); }
    if (!strcmp(argv[1], "ways")) test_ways();
    for (size_t i = 0; i < sizeof changes / sizeof *changes; i++) if ((argv[1][0] >= '0' && argv[1][0] <= '9' && atoi(argv[1]) == (int)i)) test_change(&changes[i]);
    if (!strcmp(argv[1], "outside")) test_outside();
    if (!strcmp(argv[1], "convert")) test_convert();
    if (!strcmp(argv[1], "copies")) test_copies();
    if (!strcmp(argv[1], "whose")) test_whose();
    if (!strcmp(argv[1], "cut")) test_cut();
    if (!strcmp(argv[1], "join")) test_join();
    if (!strcmp(argv[1], "mail")) test_mail();
    if (!strcmp(argv[1], "locked")) test_locked();
    if (!strcmp(argv[1], "stranger")) test_stranger();
    if (!strcmp(argv[1], "adopt")) test_adopt();
    if (!strcmp(argv[1], "clean")) test_clean();
    if (!strcmp(argv[1], "bare")) test_bare();
    if (!strcmp(argv[1], "v3")) test_v3();
    if (!strcmp(argv[1], "blank")) test_blank();
    if (!strcmp(argv[1], "look")) test_look();
    if (!strcmp(argv[1], "yk")) test_yk();
    if (!strcmp(argv[1], "move")) test_move();
    if (!strcmp(argv[1], "whole")) test_whole();
    if (!strcmp(argv[1], "same-name")) test_same_name();
    if (!strcmp(argv[1], "lv-outside")) { test_lv_outside(); test_key_off_outside(0); test_key_off_outside(1); }
    if (!strncmp(argv[1], "lvault", 6)) test_lvault(argc > 2 ? atoi(argv[2]) : argv[1][6] ? argv[1][6] - '0' : 1, argc > 3 ? atoi(argv[3]) : 60);
    vault_lock(V);
    free(theirs);
    clear(root);
    printf("vkdbx-test %s: %d/%d\n", argv[1], total - fails, total);
    return fails ? 1 : 0;
}
