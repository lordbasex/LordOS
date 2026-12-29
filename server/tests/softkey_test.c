/* softkey_test.c — our FIDO2 client (src/vault/ctap2.c) and the software security key of the tests, over a socket: no root, no device.
 * What a real key of CTAP 2.1 does and every way in counts on: two secrets for each credential, by whether the key verified the person; a PIN
 * that is set afterwards; whether a key is what asks for it, or only we are; one that always asks for its PIN; its PIN changed, and wrong ones counted. */
#include "vault/ctap2.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

int softfido_pair(const char *pin, const char *seed, pid_t pid[2]);
extern const char *softfido_how;

static int fails, total;
#define check(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
#define SEED "5555555555555555555555555555555555555555555555555555555555555555"
#define RP "io.systemd.cryptsetup"
static const uint8_t SALT[32] = { 7, 7, 7 };

static int plug(const char *pin, const char *how) { pid_t p[2]; softfido_how = how; int fd = softfido_pair(pin, SEED, p); softfido_how = ""; return fd; }
static int make(int fd, const char *pin, uint8_t *cred, size_t *n) { return fido_make_credential(fd, RP, pin, cred, n, 5000, NULL, NULL); }
static int ask(int fd, const char *pin, const uint8_t *cred, size_t n, uint8_t out[32], int *uv) { return fido_hmac_secret_uv(fd, RP, pin, cred, n, SALT, out, 5000, NULL, NULL, uv); }

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    signal(SIGCHLD, SIG_IGN);
    uint8_t cred[FIDO_CRED_MAX], a[32], b[32], c[32];
    size_t n = 0;
    int uv = 9;
    FidoInfo fi;

    /* made with a touch; its PIN set afterwards: the touch gives the same as before, and the PIN another */
    int k = plug(NULL, "");
    check(!fido_get_info(k, &fi) && fi.hmac_secret && fi.client_pin == 0 && !fi.always_uv && fi.pin_min == 4 && strstr(fi.versions, "FIDO_2_1"), "%s", fi.versions);
    check(!make(k, NULL, cred, &n) && n == 72 && !ask(k, NULL, cred, n, a, &uv) && uv == 0, "without a PIN");
    check(fido_set_pin(k, "12") == FIDO_ERR_PIN_POLICY, "too short");
    check(!fido_set_pin(k, "first-pin") && !fido_get_info(k, &fi) && fi.client_pin == 1 && fi.pin_retries == 8 && !fi.replug, "its PIN is set");
    check(!ask(k, NULL, cred, n, b, &uv) && uv == 0 && !memcmp(a, b, 32), "a touch alone still answers, and the same");
    check(!ask(k, "first-pin", cred, n, c, &uv) && uv == 1 && memcmp(a, c, 32), "with the PIN, another answer");
    check(fido_set_pin(k, "another") == FIDO_ERR_DENIED, "it has one: it is changed, not set");
    check(make(k, NULL, b, &n) == FIDO_ERR_PIN_REQUIRED, "a new credential needs it now");
    /* changed: both answers stay */
    check(fido_change_pin(k, "wrong-pin", "second-pin") == FIDO_ERR_PIN_INVALID && !fido_get_info(k, &fi) && fi.pin_retries == 7, "a wrong old one costs a try");
    check(!fido_change_pin(k, "first-pin", "second-pin") && !fido_get_info(k, &fi) && fi.pin_retries == 8, "changed");
    n = 72;
    check(ask(k, "first-pin", cred, n, b, &uv) == FIDO_ERR_PIN_INVALID, "the old one is no longer good");
    check(!ask(k, "second-pin", cred, n, b, &uv) && !memcmp(b, c, 32) && !ask(k, NULL, cred, n, b, &uv) && !memcmp(b, a, 32), "and the answers are the ones there were");
    check(fido_change_pin(k, "second-pin", "123") == FIDO_ERR_PIN_POLICY && !fido_get_info(k, &fi) && fi.pin_retries == 8, "a new one too short costs nothing");
    /* three in a row, and nothing more until it is plugged in again */
    for (int i = 0; i < 3; i++) check(fido_change_pin(k, "wrong-pin", "x-second") == (i == 2 ? FIDO_ERR_PIN_REPLUG : FIDO_ERR_PIN_INVALID), "wrong one %d", i + 1);
    check(fido_change_pin(k, "second-pin", "x-second") == FIDO_ERR_PIN_REPLUG && !fido_get_info(k, &fi) && fi.pin_retries == 5 && fi.replug, "the right one isn't taken either: %d left", fi.pin_retries);
    check(!ask(k, NULL, cred, n, b, &uv) && !memcmp(b, a, 32), "a touch alone goes on");
    close(k);

    /* does the key itself ask for the PIN? One with two secrets does; one with a single secret answers the same without it; and what can't be known isn't yes */
    #define KEPT(ms) fido_pin_kept(k, RP, cred, n, SALT, c, ms, NULL, NULL)
    k = plug("first-pin", "");
    check(!make(k, "first-pin", cred, &n) && !ask(k, "first-pin", cred, n, c, &uv) && KEPT(5000) == FIDO_PIN_KEPT, "two secrets");
    check(!fido_get_info(k, &fi) && fi.pin_retries == 8, "asking without it isn't a wrong one");
    close(k);
    k = plug("first-pin", "--one-secret");
    check(!ask(k, "first-pin", cred, n, c, &uv) && KEPT(5000) == FIDO_PIN_NOT_KEPT, "a single one");
    close(k);
    k = plug("first-pin", "--always-uv --one-secret"); check(KEPT(5000) == FIDO_PIN_KEPT, "it refuses a touch alone"); close(k);
    k = plug(NULL, "--always-uv --bio"); check(KEPT(5000) == FIDO_PIN_KEPT, "a finger is no touch"); close(k);
    k = plug("first-pin", "--touches 1000000"); check(KEPT(400) == FIDO_ERR_TIMEOUT, "nobody touches it: not known"); close(k);
    k = plug("first-pin", ""); close(k); check(KEPT(400) < 0, "taken out: not known");
    /* credProtect level 3, which isn't asked for: the right key would say that the credential isn't its own */
    k = plug("first-pin", "--one-secret --protect");
    check(!ask(k, "first-pin", cred, n, b, &uv) && !memcmp(b, c, 32) && KEPT(5000) == FIDO_PIN_KEPT && !fido_has_credential(k, RP, cred, n), "why level 3 isn't used");
    close(k);
    n = 0;
    k = plug("first-pin", "");
    check(!make(k, "first-pin", cred, &n) && !ask(k, NULL, cred, n, a, &uv) && !ask(k, "first-pin", cred, n, c, &uv), "made with its PIN");
    close(k);

    /* whose credential it is, with nobody touching it and nothing asked: also for one that always asks for its PIN */
    k = plug("first-pin", "--touches 1000000");
    b[0] = 0;
    check(fido_has_credential(k, RP, cred, n) == 1 && !fido_has_credential(k, "another.rp", cred, n), "it is this key's");
    cred[60] ^= 1; check(!fido_has_credential(k, RP, cred, n), "it isn't"); cred[60] ^= 1;
    check(!fido_get_info(k, &fi) && fi.pin_retries == 8, "no try of the PIN");
    close(k);
    k = plug("first-pin", "--always-uv"); check(fido_has_credential(k, RP, cred, n) == 1, "nor its PIN"); close(k);
    k = plug("first-pin", "--no-silent"); check(fido_has_credential(k, RP, cred, n) < 0, "one that doesn't say"); close(k);

    /* set to always ask for its PIN: the answer to a touch can't be had any more, and no try of the PIN is used up finding out */
    k = plug("first-pin", "--always-uv");
    check(!fido_get_info(k, &fi) && fi.always_uv && fi.client_pin == 1, "it says so");
    check(ask(k, NULL, cred, n, b, &uv) == FIDO_ERR_PIN_REQUIRED && !fido_get_info(k, &fi) && fi.pin_retries == 8, "without a PIN it is refused");
    check(!ask(k, "first-pin", cred, n, b, &uv) && uv == 1 && !memcmp(b, c, 32) && memcmp(b, a, 32), "with it, the other answer");
    close(k);
    k = plug(NULL, "--always-uv");
    check(make(k, NULL, b, &n) == FIDO_ERR_PIN_REQUIRED, "one with no PIN yet, which always wants one");
    close(k);
    n = 72;
    /* one that verifies by itself (a finger): the answer says so, so that it isn't taken for a touch's */
    k = plug(NULL, "--always-uv --bio");
    check(!fido_get_info(k, &fi) && fi.uv && !ask(k, NULL, cred, n, b, &uv) && uv == 1 && !memcmp(b, c, 32), "verified by the key itself");
    close(k);
    /* an older one, with one secret for both */
    k = plug("first-pin", "--one-secret");
    check(!ask(k, NULL, cred, n, b, &uv) && !uv && !ask(k, "first-pin", cred, n, c, &uv) && uv && !memcmp(b, c, 32), "one secret");
    close(k);
    k = plug("first-pin", "--retries 0");
    check(ask(k, "first-pin", cred, n, b, &uv) == FIDO_ERR_PIN_BLOCKED && fido_change_pin(k, "first-pin", "second-pin") == FIDO_ERR_PIN_BLOCKED, "locked for good");
    close(k);
    /* the longest credential a key may give us */
    k = plug(NULL, "--cred-len 255");
    check(!make(k, NULL, cred, &n) && n == 255 && !ask(k, NULL, cred, n, a, &uv) && !ask(k, NULL, cred, n, b, &uv) && !memcmp(a, b, 32), "a credential of 255 bytes");
    close(k);
    printf("softkey-test: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
