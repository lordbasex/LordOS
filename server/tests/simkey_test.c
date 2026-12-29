/* simkey_test.c — the simulated security key itself (../tests/fido-soft/softfido.c), and what our client (src/vault/ctap2.c) makes of it over a socket: no root,
 * no device. What it keeps when it is pulled out, one that is slow, one that answers wrongly, and one that leaves at a given moment. */
#include "vault/ctap2.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

int softfido_pair(const char *pin, const char *seed, pid_t pid[2]);
extern const char *softfido_how;

static int fails, total;
#define check(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
#define SEED "5555555555555555555555555555555555555555555555555555555555555555"
#define SEED2 "6666666666666666666666666666666666666666666666666666666666666666"
#define RP "io.systemd.cryptsetup"
static const uint8_t SALT[32] = { 7, 7, 7 };

static int plug_as(const char *pin, const char *seed, const char *how) { pid_t p[2]; softfido_how = how; int fd = softfido_pair(pin, seed, p); softfido_how = ""; return fd; }
static int plug(const char *pin, const char *how) { return plug_as(pin, SEED, how); }
static int make(int fd, const char *pin, uint8_t *cred, size_t *n, int ms) { return fido_make_credential(fd, RP, pin, cred, n, ms, NULL, NULL); }
static int ask(int fd, const char *pin, const uint8_t *cred, size_t n, uint8_t out[32], int ms) { int uv; return fido_hmac_secret_uv(fd, RP, pin, cred, n, SALT, out, ms, NULL, NULL, &uv); }
static long long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000; }

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    signal(SIGCHLD, SIG_IGN);
    char dir[] = "/tmp/simkey-XXXXXX", file[64], how[128];
    if (!mkdtemp(dir)) return 1;
    snprintf(file, sizeof file, "%s/key", dir);
    snprintf(how, sizeof how, "--state %s", file);
    uint8_t cred[FIDO_CRED_MAX], got[FIDO_CRED_MAX], a[32], b[32], c[32];
    size_t n = 0, m = 0;
    FidoInfo fi;
    struct stat st;

    /* pulled out and plugged in again: the same key, with its PIN and the tries that were left; the three in a row begin again */
    int k = plug(NULL, how);
    check(!make(k, NULL, cred, &n, 5000) && !ask(k, NULL, cred, n, a, 5000) && !stat(file, &st) && (st.st_mode & 0777) == 0600, "a new one keeps itself, for its owner only");
    check(!fido_set_pin(k, "first-pin"), "its PIN is set");
    close(k); k = plug(NULL, how);
    check(!fido_get_info(k, &fi) && fi.client_pin == 1 && fi.pin_retries == 8 && !ask(k, NULL, cred, n, b, 5000) && !memcmp(a, b, 32), "it is the same, with that PIN");
    check(!ask(k, "first-pin", cred, n, c, 5000) && memcmp(a, c, 32), "which is good");
    for (int i = 0; i < 3; i++) check(ask(k, "wrong-pin", cred, n, b, 5000) == (i == 2 ? FIDO_ERR_PIN_REPLUG : FIDO_ERR_PIN_INVALID), "wrong one %d", i + 1);
    check(ask(k, "first-pin", cred, n, b, 5000) == FIDO_ERR_PIN_REPLUG, "and not even the right one");
    close(k); k = plug("another", how);
    check(!fido_get_info(k, &fi) && fi.pin_retries == 5 && !fi.replug, "plugged in again: %d left", fi.pin_retries);
    check(ask(k, "another", cred, n, b, 5000) == FIDO_ERR_PIN_INVALID && !ask(k, "first-pin", cred, n, b, 5000) && !memcmp(b, c, 32), "its PIN is its own, not the one it is started with");
    check(!fido_get_info(k, &fi) && fi.pin_retries == 8 && !fido_change_pin(k, "first-pin", "second-pin"), "the right one gives the tries back");
    for (int i = 0; i < 8; i++) {
        if (i % 2 == 0) { close(k); k = plug(NULL, how); }
        check(ask(k, "first-pin", cred, n, b, 5000) == (i == 7 ? FIDO_ERR_PIN_BLOCKED : FIDO_ERR_PIN_INVALID), "the old one, %d", i + 1);
    }
    close(k); k = plug(NULL, how);
    check(!fido_get_info(k, &fi) && fi.pin_retries == 0 && ask(k, "second-pin", cred, n, b, 5000) == FIDO_ERR_PIN_BLOCKED, "locked, and plugging it in again changes nothing");
    check(!ask(k, NULL, cred, n, b, 5000) && !memcmp(a, b, 32), "a touch alone goes on");
    close(k);

    /* two at once, each with its own */
    k = plug("first-pin", "");
    int k2 = plug_as("other-pin", SEED2, "");
    check(!make(k2, "other-pin", got, &m, 5000) && !fido_has_credential(k, RP, got, m) && fido_has_credential(k2, RP, got, m) == 1 &&
          !fido_has_credential(k2, RP, cred, n) && fido_has_credential(k, RP, cred, n) == 1, "each knows its own");
    check(ask(k2, "other-pin", cred, n, b, 5000) == FIDO_ERR_NO_CREDENTIAL && !ask(k, "first-pin", cred, n, b, 5000) && !memcmp(b, c, 32), "and answers for its own");
    close(k2); close(k);

    /* slow: whoever waits long enough has it, and who doesn't is told */
    long long t = ms();
    k = plug(NULL, "--slow 700 --drip 20");
    check(!ask(k, NULL, cred, n, b, 20000) && !memcmp(a, b, 32) && ms() - t >= 700, "slow: %lld ms", ms() - t);
    close(k);
    k = plug(NULL, "--slow 60000");
    t = ms();
    check(ask(k, NULL, cred, n, b, 1500) != FIDO_OK && ms() - t < 40000, "too slow: %lld ms", ms() - t);
    close(k);

    /* wrong answers: never taken for good ones, nor waited for for ever */
    static const struct { const char *how; int want; } W[] = {
        { "cut", FIDO_ERR_PROTOCOL }, { "junk", FIDO_ERR_PROTOCOL }, { "empty", FIDO_ERR_PROTOCOL }, { "error", 0 }, { "silent", 0 }, { "channel", 0 }, { "short", 0 },
    };
    for (size_t i = 0; i < sizeof W / sizeof *W; i++) {
        snprintf(how, sizeof how, "--bad %s:get", W[i].how);
        k = plug(NULL, how); t = ms();
        int r = ask(k, NULL, cred, n, b, 1500);
        check(r != FIDO_OK && (!W[i].want || r == W[i].want) && ms() - t < 15000, "--bad %s when it is asked: %d, %lld ms", W[i].how, r, ms() - t);
        close(k);
        snprintf(how, sizeof how, "--bad %s:make", W[i].how);
        k = plug(NULL, how); t = ms(); m = 0;
        r = make(k, NULL, got, &m, 1500);
        check(r != FIDO_OK && (!W[i].want || r == W[i].want) && ms() - t < 15000, "--bad %s when it makes one: %d, %lld ms", W[i].how, r, ms() - t);
        close(k);
        snprintf(how, sizeof how, "--bad %s:pin", W[i].how);
        k = plug("first-pin", how); t = ms();
        r = ask(k, "first-pin", cred, n, b, 1500);
        check(r != FIDO_OK && ms() - t < 15000, "--bad %s with the PIN: %d, %lld ms", W[i].how, r, ms() - t);
        close(k);
        snprintf(how, sizeof how, "--bad %s:look", W[i].how);
        k = plug(NULL, how); t = ms();
        r = fido_has_credential(k, RP, cred, n);
        /* the answer is its first byte, the status ("it is mine"): what follows isn't used, so it can't be wrong */
        check((W[i].want ? r == 1 : r < 0) && ms() - t < 40000, "--bad %s when it is looked for: %d, %lld ms", W[i].how, r, ms() - t);
        close(k);
    }
    k = plug(NULL, "--bad secret:get:2");
    check(!ask(k, NULL, cred, n, b, 5000) && !memcmp(a, b, 32) && !ask(k, NULL, cred, n, b, 5000) && memcmp(a, b, 32) && !ask(k, NULL, cred, n, b, 5000) && !memcmp(a, b, 32), "another secret, only the second time");
    close(k);
    for (int i = 0; i < 60; i++) {
        k = plug(NULL, i % 2 ? "--bad flip:get" : "--bad flip:info");
        t = ms();
        ask(k, NULL, cred, n, b, 1500); fido_get_info(k, &fi);
        check(ms() - t < 15000, "a bit changed: %lld ms", ms() - t);
        close(k);
    }

    /* it leaves by itself */
    static const char *const WHEN[] = { "before", "touch", "after" };
    for (int i = 0; i < 3; i++) {
        snprintf(how, sizeof how, "--gone %s:get:2", WHEN[i]);
        k = plug(NULL, how); t = ms();
        check(!ask(k, NULL, cred, n, b, 5000) && ask(k, NULL, cred, n, b, 5000) == FIDO_ERR_IO && fido_get_info(k, &fi) != FIDO_OK && ms() - t < 5000, "gone %s, the second time: %lld ms", WHEN[i], ms() - t);
        close(k);
        snprintf(how, sizeof how, "--gone %s:make", WHEN[i]);
        k = plug(NULL, how); m = 0;
        check(make(k, NULL, got, &m, 5000) == FIDO_ERR_IO, "gone %s, as it makes one", WHEN[i]);
        close(k);
    }
    /* what is wrong with its options is refused, not guessed */
    static const char *const NO[] = { "--bad", "--bad nothing", "--bad cut:nobody", "--bad cut:get:0", "--gone later", "--gone touch:get:x" };
    for (size_t i = 0; i < sizeof NO / sizeof *NO; i++) { k = plug(NULL, NO[i]); check(fido_get_info(k, &fi) == FIDO_ERR_IO, "%s", NO[i]); close(k); }

    unlink(file);
    check(!rmdir(dir), "nothing is left behind");
    printf("simkey-test: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
