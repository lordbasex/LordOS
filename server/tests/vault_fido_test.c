/* vault_fido_test.c — a vault made with a security key, and a touch that comes late (src/vault/vault.c fido_done,
 * vault_create). lord-vault's own code, with a simulated key: no device, no lord-server. */
#define main vault_main_
#include "../src/vault/vault.c"
#undef main
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>

static int fails, total;
#define ok(c, w) do { total++; if (!(c)) { fails++; printf("FAIL: %s\n", w); } } while (0)

static pthread_mutex_t tmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t tcv = PTHREAD_COND_INITIALIZER;
static int finger;                      /* it was touched */
static uint8_t made[32];
/* the key: a PIN of its own (or none), its tries, and whether it wants the PIN even to say whose a credential is */
static const char *key_pin;
static int tries = 8, always, asked;
static void wait_finger(void) { pthread_mutex_lock(&tmu); while (!finger) pthread_cond_wait(&tcv, &tmu); pthread_mutex_unlock(&tmu); }
int fido_hmac_secret(int fd, const char *rp, const char *pin, const uint8_t *cred, size_t cl, const uint8_t salt[32], uint8_t out[32], int ms, FidoStatusCb cb, void *ud) {
    (void)fd; (void)ms; (void)cb; (void)ud;
    if (pin && (!key_pin || strcmp(pin, key_pin))) { tries--; return FIDO_ERR_PIN_INVALID; }      /* before it looks whose the credential is, as a key does */
    if (strcmp(rp, FIDO_RP_ID) || cl != sizeof made || memcmp(cred, made, cl)) return FIDO_ERR_NO_CREDENTIAL;      /* Passwords' own, never a safe's */
    wait_finger();
    crypto_blake2b_keyed(out, 32, made, 32, salt, 32);
    return FIDO_OK;
}
static int keeps = FIDO_PIN_KEPT, kept_asked;             /* does it want the PIN by itself? (ctap2.h) */
int fido_pin_kept(int fd, const char *rp, const uint8_t *cred, size_t cl, const uint8_t salt[32], const uint8_t with[32], int ms, FidoStatusCb cb, void *ud) {
    (void)fd; (void)rp; (void)ms; (void)cb; (void)ud;
    uint8_t h[32];
    crypto_blake2b_keyed(h, 32, made, 32, salt, 32);
    kept_asked += cl == sizeof made && !memcmp(cred, made, cl) && !memcmp(h, with, 32);      /* of the credential just made, and against its answer */
    return keeps;
}
int fido_has_credential(int fd, const char *rp, const uint8_t *cred, size_t cl) {
    (void)fd;
    asked++;
    return always ? FIDO_ERR_PIN_REQUIRED : !strcmp(rp, FIDO_RP_ID) && cl == sizeof made && !memcmp(cred, made, cl);
}
int fido_make_credential(int fd, const char *rp, const char *pin, uint8_t *cred, size_t *cl, int ms, FidoStatusCb cb, void *ud) {
    (void)fd; (void)pin; (void)ms; (void)cb; (void)ud;
    if (strcmp(rp, FIDO_RP_ID)) return FIDO_ERR_IO;
    wait_finger();
    vc_random(made, sizeof made);
    memcpy(cred, made, sizeof made);
    *cl = sizeof made;
    return FIDO_OK;
}
static int info_ok;
int fido_set_pin(int fd, const char *pin) { (void)fd; (void)pin; return FIDO_ERR_IO; }
int fido_get_info(int fd, FidoInfo *info) { (void)fd; memset(info, 0, sizeof *info); info->hmac_secret = 1; info->pin_retries = -1; return info_ok ? FIDO_OK : FIDO_ERR_IO; }
void fido_cancel(int fd) { (void)fd; }
const char *fido_strerror(int e) { return e == FIDO_ERR_NO_CREDENTIAL ? "no-credential" : e == FIDO_ERR_PIN_INVALID ? "pin-invalid" : "error"; }

static int peer;
static char last[8192], events[2048];
static void start(const char *json) { VMsg m = { .kind = VW_REQ, .id = 1, .json = (char *)json, .len = strlen(json) }; handle_request(&chans[0], &m, 0); }
static const char *answer(void) {
    last[0] = events[0] = 0;
    for (struct pollfd p = { peer, POLLIN, 0 }; poll(&p, 1, 0) > 0;) { VMsg r; if (vw_recv(peer, &r, &vw_malloc)) break; if (r.kind == VW_REP) snprintf(last, sizeof last, "%s", r.json); if (r.kind == VW_EVT) snprintf(events + strlen(events), sizeof events - strlen(events), "%s;", r.json); vw_msg_free(&r, &vw_malloc); }
    return last;
}
static const char *ask(const char *json) { start(json); return answer(); }
static const char *touch(void) {
    char b;
    pthread_mutex_lock(&tmu); finger = 1; pthread_cond_broadcast(&tcv); pthread_mutex_unlock(&tmu);
    while (fj.busy) if (read(fpipe[0], &b, 1) == 1 && b == 'd') fido_done();
    finger = 0;
    return answer();
}
static int good(const char *r) { return strstr(r, "\"ok\":true") != NULL; }

/* ---- a change of the ways in that can't be saved is as if it hadn't been asked for ---- */
static Vault *const V = &vaults[V_MAIN];
static const char *askf(const char *f, ...) { char j[512]; va_list a; va_start(a, f); vsnprintf(j, sizeof j, f, a); va_end(a); return ask(j); }
static const char *ask_file(const char *json) {
    VMsg m = { .kind = VW_REQ, .id = 1, .json = (char *)json, .len = strlen(json), .nfds = 1 };
    m.fds[0] = memfd_create("key", 0);
    handle_request(&chans[0], &m, 0);
    if (m.fds[0] >= 0) close(m.fds[0]);
    return answer();
}
static void sid(int i, char out[17]) { for (int k = 0; k < 8; k++) snprintf(out + 2 * k, 3, "%02x", V->h.slots[i].id[k]); }
static int way(int type) { for (int i = 0; i < V->h.nslots; i++) if (V->h.slots[i].type == type) return i; return -1; }
static int opens(const char *how, const char *with) { vault_lock(V); return good(askf("{\"op\":\"unlock\",\"method\":\"%s\",\"%s\":\"%s\"}", how, how, with)); }
static void recovery_of(char rec[48]) { const char *r = strstr(last, "\"recovery\":\""); rec[0] = 0; if (r) snprintf(rec, 48, "%.47s", r + 12); }
static void test_not_saved(const char *d) {
    char rec[48], now[48], id[17], w[160];
    ok(good(ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"one\",\"targetMs\":100}")), "a vault");
    recovery_of(rec);
    start("{\"op\":\"slot-add\",\"method\":\"fido\"}");
    ok(good(touch()) && V->h.nslots == 3, "with a password, a recovery key and a security key");
    ok(good(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"one\",\"f\":[]}}")), "and an item");
    static const char *const change[] = { "a new recovery key", "another password", "a security key added", "one taken off", "a key file added" };
    signal(SIGXFSZ, SIG_IGN);
    for (int full = 0; full < 2; full++) for (int c = 0; c < 5; c++) {
        if (!full && !geteuid()) continue;                       /* root writes in a read-only folder */
        struct rlimit was, none = { 100, RLIM_INFINITY };
        getrlimit(RLIMIT_FSIZE, &was);
        none.rlim_max = was.rlim_max;
        if (full) setrlimit(RLIMIT_FSIZE, &none); else chmod(d, 0500);
        sid(way(VS_FIDO2), id);
        const char *r = c == 0 ? ask("{\"op\":\"recovery-new\"}") : c == 1 ? ask("{\"op\":\"password-change\",\"old\":\"one\",\"password\":\"two\",\"targetMs\":100}")
            : c == 2 ? (start("{\"op\":\"slot-add\",\"method\":\"fido\"}"), touch()) : c == 3 ? askf("{\"op\":\"slot-del\",\"slot\":\"%s\"}", id)
            : ask_file("{\"op\":\"slot-add\",\"method\":\"keyfile\",\"newkey\":true}");
        int said = !good(r) && strstr(r, "\"error\"") && !strstr(r, "recovery");
        if (full) setrlimit(RLIMIT_FSIZE, &was); else chmod(d, 0700);
        snprintf(w, sizeof w, "%s, %s: it is said", change[c], full ? "a full disk" : "a folder that is read only");
        ok(said, w);
        ok(good(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"later\",\"f\":[]}}")), "what comes later is saved");
        snprintf(w, sizeof w, "%s, %s: and the later save doesn't write it", change[c], full ? "a full disk" : "a folder that is read only");
        ok(V->h.nslots == 3 && way(VS_RECOVERY) >= 0 && way(VS_PASSWORD) >= 0 && way(VS_FIDO2) >= 0, w);
        ok(!opens("password", "two"), "the password that couldn't be put doesn't open it");
        ok(opens("recovery", rec), "today's recovery key opens it");
        ok(opens("password", "one") && V->h.nslots == 3, "and today's password");
    }
    /* full: sixteen ways. A new recovery key takes the place of today's; with none there is no room, and nothing is written past the end */
    while (V->h.nslots < VF_MAX_SLOTS && good(ask_file("{\"op\":\"slot-add\",\"method\":\"keyfile\",\"newkey\":true}"))) { }
    ok(V->h.nslots == VF_MAX_SLOTS && !good(ask_file("{\"op\":\"slot-add\",\"method\":\"keyfile\",\"newkey\":true}")), "sixteen ways, and not one more");
    ok(good(ask("{\"op\":\"recovery-new\"}")) && V->h.nslots == VF_MAX_SLOTS, "a new recovery key in the place of today's");
    recovery_of(now);
    ok(!opens("recovery", rec) && opens("recovery", now), "the new one opens it, and the one of before doesn't");
    sid(way(VS_RECOVERY), id);
    ok(good(askf("{\"op\":\"slot-del\",\"slot\":\"%s\"}", id)) && good(ask_file("{\"op\":\"slot-add\",\"method\":\"keyfile\",\"newkey\":true}")) && V->h.nslots == VF_MAX_SLOTS && way(VS_RECOVERY) < 0, "sixteen, and none is a recovery key");
    ok(strstr(ask("{\"op\":\"recovery-new\"}"), "too-many") && V->h.nslots == VF_MAX_SLOTS && way(VS_RECOVERY) < 0, "there is no room for one: said, and nothing changes");
    ok(opens("password", "one") && V->h.nslots == VF_MAX_SLOTS, "and it opens as before");
    vault_lock(V);
    unlinkat(vault_dirfd, "contrasenas.lvault", 0);
    unlinkat(vault_dirfd, "contrasenas.lvault.bak", 0);
}

/* what a key is called when it is added, and which rows of the list are the key's that is plugged in */
static int named(const char *l) { int n = 0; for (int i = 0; i < V->h.nslots; i++) n += !strcmp(V->h.slots[i].label, l); return n; }
static const char *whose(void) { start("{\"op\":\"key-state\",\"whose\":true}"); return touch(); }
static void test_names(void) {
    char id[17], w[64];
    static const char add[] = "{\"op\":\"slot-add\",\"method\":\"fido\"}";
    snprintf(fido_name, sizeof fido_name, "Model K");
    ok(good(ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"one\",\"targetMs\":100}")), "a vault");
    for (int i = 0; i < 3; i++) { vc_random(made, sizeof made); start(add); ok(good(touch()), "a key"); }
    ok(named("Model K") == 1 && named("Model K (2)") == 1 && named("Model K (3)") == 1, "three of one model: each has a name of its own");
    for (int i = 0; i < V->h.nslots; i++) if (!strcmp(V->h.slots[i].label, "Model K (2)")) sid(i, id);
    ok(good(askf("{\"op\":\"slot-del\",\"slot\":\"%s\"}", id)), "one is taken off");
    vc_random(made, sizeof made); start(add);
    ok(good(touch()) && named("Model K (2)") == 1 && named("Model K (3)") == 1, "its name is free again");
    memset(fido_name, 'x', 90); fido_name[90] = 0; memcpy(fido_name + 56, "\xc3\xb1", 2);
    for (int i = 0; i < 2; i++) { vc_random(made, sizeof made); start(add); ok(good(touch()), "a long name"); }
    char l[64]; snprintf(l, sizeof l, "%.56s", fido_name);
    int a = named(l); snprintf(l, sizeof l, "%.56s (2)", fido_name);
    ok(a == 1 && named(l) == 1, "cut between letters, with room for its number");
    info_ok = 1; asked = 0; tries = 8;
    sid(V->h.nslots - 1, id); snprintf(w, sizeof w, "\"mine\":[\"%s\"]", id);
    ok(strstr(whose(), w) && asked && tries == 8, "the row of the key that is here, with no PIN");
    vc_random(made, sizeof made);
    ok(strstr(whose(), "\"mine\":[]"), "another key: none");
    always = 1; asked = 0;
    ok(strstr(whose(), "\"mine\":[]") && good(last) && asked == 1, "one that doesn't say it: none, and it is asked once");
    always = 0;
    start("{\"op\":\"key-state\"}");
    ok(good(touch()) && !strstr(last, "mine"), "not when it isn't asked for");
    vault_lock(V);
    ok(good(whose()) && !strstr(last, "mine"), "nor for a vault that isn't open");
    info_ok = 0; fido_name[0] = 0;
    unlinkat(vault_dirfd, "contrasenas.lvault", 0);
    unlinkat(vault_dirfd, "contrasenas.lvault.bak", 0);
}

int main(void) {
    char d[] = "build/vault-fido-XXXXXX";
    int s[2];
    if (!mkdtemp(d) || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s) || pipe2(fpipe, O_CLOEXEC)) return 1;
    vault_no_place = 1; vault_dirfd = open(d, O_RDONLY | O_DIRECTORY);
    elsewhere = 0;                                       /* the person is at this computer (op "here") */
    chans[0].fd = s[0]; chans[0].role = ROLE_APP; chans[0].serial = next_serial++; nchans = 1; peer = s[1]; fido_fd = 0;
    /* a vault with only a key */
    start("{\"op\":\"create\",\"method\":\"fido\"}");
    ok(good(touch()) && !kept_asked && !strstr(events, "key-pin-kept"), "a vault made with a security key: with no PIN, nothing to ask of it");
    ok(good(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"one\",\"f\":[]}}")), "an item");
    vault_lock(&vaults[V_MAIN]);
    start("{\"op\":\"unlock\",\"method\":\"fido\"}");
    ok(good(touch()), "opens with that key");
    vault_lock(&vaults[V_MAIN]);
    unlinkat(vault_dirfd, "contrasenas.lvault", 0);
    unlinkat(vault_dirfd, "contrasenas.lvault.bak", 0);
    /* a vault whose key has a PIN: another key that is plugged in isn't given it, and keeps its tries */
    key_pin = "4821";
    start("{\"op\":\"create\",\"method\":\"fido\",\"pin\":\"4821\"}");
    ok(good(touch()), "a vault made with a key and its PIN");
    ok(kept_asked == 1 && strstr(events, "{\"ev\":\"key-pin-kept\",\"kept\":\"yes\"}"), "and it is asked whether it wants its PIN by itself");
    vault_lock(&vaults[V_MAIN]);
    uint8_t mine[32];
    memcpy(mine, made, 32);
    for (int i = 0; i < 9; i++) {
        vc_random(made, 32); key_pin = "7777";
        start("{\"op\":\"unlock\",\"method\":\"fido\",\"pin\":\"4821\"}");
        ok(strstr(touch(), "no-credential") && tries == 8, "another key: it isn't this vault's, and it loses no try");
    }
    memcpy(made, mine, 32); key_pin = "4821"; asked = 0;
    start("{\"op\":\"unlock\",\"method\":\"fido\",\"pin\":\"1111\"}");
    ok(strstr(touch(), "pin-invalid") && tries == 7 && asked == 1, "this one, with a wrong PIN: said, and one try");
    start("{\"op\":\"unlock\",\"method\":\"fido\",\"pin\":\"4821\"}");
    ok(good(touch()) && tries == 7, "with its PIN it opens");
    vault_lock(&vaults[V_MAIN]);
    always = 1;
    start("{\"op\":\"unlock\",\"method\":\"fido\",\"pin\":\"4821\"}");
    ok(good(touch()), "one that always wants its PIN opens too");
    always = 0; key_pin = NULL;
    vault_lock(&vaults[V_MAIN]);
    unlinkat(vault_dirfd, "contrasenas.lvault", 0);
    unlinkat(vault_dirfd, "contrasenas.lvault.bak", 0);
    /* one that answers the same without its PIN, and one that can't be asked: said, and never a reason to stop */
    key_pin = "4821";
    for (int i = 0; i < 3; i++) {
        static const struct { int k; const char *say; } is[] = { { FIDO_PIN_NOT_KEPT, "\"kept\":\"no\"" }, { FIDO_ERR_TIMEOUT, "\"kept\":\"unknown\"" }, { FIDO_PIN_KEPT, "\"kept\":\"yes\"" } };
        keeps = is[i].k;
        start("{\"op\":\"create\",\"method\":\"fido\",\"pin\":\"4821\"}");
        ok(good(touch()) && strstr(events, is[i].say), "the vault is made, and what its key does is said");
        vault_lock(&vaults[V_MAIN]);
        kept_asked = 0;
        start("{\"op\":\"unlock\",\"method\":\"fido\",\"pin\":\"4821\"}");
        ok(good(touch()) && !kept_asked && !strstr(events, "key-pin-kept"), "and it isn't asked again when it opens");
        vault_lock(&vaults[V_MAIN]);
        unlinkat(vault_dirfd, "contrasenas.lvault", 0);
        unlinkat(vault_dirfd, "contrasenas.lvault.bak", 0);
    }
    key_pin = NULL;
    /* started with a key, given up, made with a password; and then the key is touched */
    start("{\"op\":\"create\",\"method\":\"fido\"}");
    ok(good(ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"mine\",\"targetMs\":100}")), "made with a password meanwhile");
    ok(good(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine\",\"f\":[]}}")), "with an item");
    ok(strstr(touch(), "\"error\"") != NULL, "the late touch makes nothing");
    vault_lock(&vaults[V_MAIN]);
    ok(good(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"mine\"}")) && vaults[V_MAIN].m.n == 1, "the vault is the one with the password, and its item");
    vault_lock(&vaults[V_MAIN]);
    unlinkat(vault_dirfd, "contrasenas.lvault", 0);
    unlinkat(vault_dirfd, "contrasenas.lvault.bak", 0);
    test_names();
    test_not_saved(d);
    rmdir(d);
    printf("vault-fido-test: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
