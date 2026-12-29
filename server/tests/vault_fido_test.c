/* vault_fido_test.c — a vault made with a security key, and a touch that comes late (src/vault/vault.c fido_done,
 * vault_create). lord-vault's own code, with a simulated key: no device, no lord-server. */
#define main vault_main_
#include "../src/vault/vault.c"
#undef main
#include <limits.h>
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
int fido_get_info(int fd, FidoInfo *info) { (void)fd; (void)info; return FIDO_ERR_IO; }      /* (these two: only safevault.c) */
void fido_cancel(int fd) { (void)fd; }
const char *fido_strerror(int e) { return e == FIDO_ERR_NO_CREDENTIAL ? "no-credential" : e == FIDO_ERR_PIN_INVALID ? "pin-invalid" : "error"; }

static int peer;
static char last[8192];
static void start(const char *json) { VMsg m = { .kind = VW_REQ, .id = 1, .json = (char *)json, .len = strlen(json) }; handle_request(&chans[0], &m, 0); }
static const char *answer(void) {
    last[0] = 0;
    for (struct pollfd p = { peer, POLLIN, 0 }; poll(&p, 1, 0) > 0;) { VMsg r; if (vw_recv(peer, &r, &vw_malloc)) break; if (r.kind == VW_REP) snprintf(last, sizeof last, "%s", r.json); vw_msg_free(&r, &vw_malloc); }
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

int main(void) {
    char d[] = "build/vault-fido-XXXXXX";
    int s[2];
    if (!mkdtemp(d) || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s) || pipe2(fpipe, O_CLOEXEC)) return 1;
    vault_no_place = 1; vault_dirfd = open(d, O_RDONLY | O_DIRECTORY);
    chans[0].fd = s[0]; chans[0].role = ROLE_APP; chans[0].serial = next_serial++; nchans = 1; peer = s[1]; fido_fd = 0;
    /* a vault with only a key */
    start("{\"op\":\"create\",\"method\":\"fido\"}");
    ok(good(touch()), "a vault made with a security key");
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
    rmdir(d);
    printf("vault-fido-test: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
