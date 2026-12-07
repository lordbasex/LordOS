/* cachecrypt_test.c — Mail's cache at rest (cachecrypt.c): sealing and opening, the path bound in, tampering, a wrong
 * key, the locked state (nothing sealed or opened), and att/ left alone. */
#include "../src/mail/maild.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* what cachecrypt.c uses of lord-maild (its background pass), not exercised here */
int cache_fd = -1;
pthread_mutex_t G = PTHREAD_MUTEX_INITIALIZER;
char *fs_read(const char *rel, size_t *len, size_t max) { (void)rel; (void)max; *len = 0; return NULL; }
int fs_open_dir(const char *rel) { (void)rel; return -1; }
void dbg(const char *fmt, ...) { (void)fmt; }

static int fails, checks;
#define CHECK(c, m) do { checks++; if (!(c)) { fails++; printf("FAIL %s\n", m); } } while (0)

int main(void) {
    uint8_t k[32], k2[32];
    for (int i = 0; i < 32; i++) { k[i] = (uint8_t)i; k2[i] = (uint8_t)(i + 1); }
    const char *msg = "From: a@b\r\nSubject: secret\r\n\r\nbody";
    size_t n = strlen(msg), sl, pl;
    cc_init(CC_LOCKED, NULL);
    CHECK(!cc_seal("acct/f/x/index", msg, n, &sl), "locked: no seal");
    CHECK(!strcmp(cc_state(), "locked"), "state locked");
    cc_init(CC_KEY, k);
    char *s = cc_seal("acct/f/x/index", msg, n, &sl);
    CHECK(s && sl == n + CC_OVERHEAD && cc_is_sealed(s, sl) && !memmem(s, sl, "secret", 6), "sealed, no plain text");
    char *c = malloc(sl + 1);
    memcpy(c, s, sl);
    CHECK(!cc_open("acct/f/x/index", c, sl, &pl) && pl == n && !memcmp(c, msg, n), "opens under its own name");
    memcpy(c, s, sl);
    CHECK(cc_open("acct/f/y/index", c, sl, &pl), "refused under another name");
    memcpy(c, s, sl);
    c[20] ^= 1;
    CHECK(cc_open("acct/f/x/index", c, sl, &pl), "refused when changed");
    memcpy(c, s, sl);
    c[sl - 1] ^= 1;
    CHECK(cc_open("acct/f/x/index", c, sl, &pl), "refused with a bad tag");
    cc_init(CC_KEY, k2);
    memcpy(c, s, sl);
    CHECK(cc_open("acct/f/x/index", c, sl, &pl), "refused with another key");
    cc_init(CC_LOCKED, NULL);
    memcpy(c, s, sl);
    CHECK(cc_open("acct/f/x/index", c, sl, &pl), "locked: nothing opens");
    CHECK(cc_excluded("att/a/1-2/x.pdf") && !cc_excluded("acct/att/x"), "att/ only");
    CHECK(!cc_is_sealed("LMC1", 4), "too short to be sealed");
    /* two seals of the same text differ (random nonce) */
    cc_init(CC_KEY, k);
    char *s2 = cc_seal("acct/f/x/index", msg, n, &sl);
    CHECK(s2 && memcmp(s, s2, sl), "fresh nonce");
    free(c);
    /* the key that comes late (MQ_CACHEKEY): only out of "locked", and then what an earlier session sealed opens */
    CHECK(cc_unlock(CC_KEY, k2) && cc_unlock(CC_PLAIN, NULL), "a late key changes nothing once there is a key");
    cc_init(CC_PLAIN, NULL);
    CHECK(cc_unlock(CC_KEY, k) && !strcmp(cc_state(), "plain"), "nor a plain cache");
    cc_init(CC_LOCKED, NULL);
    CHECK(cc_unlock(CC_KEY, NULL) && cc_unlock(CC_LOCKED, NULL) && !strcmp(cc_state(), "locked"), "locked: no key, no unlock");
    CHECK(!cc_unlock(CC_KEY, k) && !strcmp(cc_state(), "encrypted"), "locked: the late key unlocks");
    c = malloc(sl + 1);
    memcpy(c, s, sl);
    CHECK(!cc_open("acct/f/x/index", c, sl, &pl) && pl == n && !memcmp(c, msg, n), "and opens what was sealed before");
    cc_init(CC_LOCKED, NULL);
    CHECK(!cc_unlock(CC_PLAIN, NULL) && !strcmp(cc_state(), "plain"), "locked: \"no keyring\" makes it plain");
    free(s); free(s2); free(c);
    printf("cachecrypt-test: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
