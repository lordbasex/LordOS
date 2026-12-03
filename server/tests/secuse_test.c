/* secuse_test.c — the requests built in C from a secret field's text (src/secret/secuse.c): the same bytes JavaScript
 * built before, nothing that could end a line or the argument, nothing cut. Synthetic passwords only. */
#include "../src/secret/secuse.h"

#include <stdio.h>
#include <string.h>

static int run, bad;
#define CHECK(c) do { run++; if (!(c)) { bad++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)
static int is(const char *buf, int n, const char *want) { return n == (int)strlen(want) && !memcmp(buf, want, (size_t)n); }

int main(void) {
    char b[SECUSE_MAX];
    int n;
    /* user-passwd: name, new, current: what [name, pass, old].join('\n') gave */
    n = secuse_user_passwd(b, sizeof b, "ana", "nueva ñ", 8, "vieja", 5);
    CHECK(is(b, n, "ana\nnueva ñ\nvieja"));
    n = secuse_user_passwd(b, sizeof b, "ana", "nueva", 5, NULL, 0);      /* another account's: no current password */
    CHECK(is(b, n, "ana\nnueva\n"));
    n = secuse_user_passwd(b, sizeof b, "ana", "nueva", 5, "", 0);
    CHECK(is(b, n, "ana\nnueva\n"));
    CHECK(secuse_user_passwd(b, sizeof b, "", "x", 1, NULL, 0) == -1 && secuse_user_passwd(b, sizeof b, "ana", "", 0, "v", 1) == -1);
    CHECK(secuse_user_passwd(b, sizeof b, "an\na", "x", 1, NULL, 0) == -1);      /* a line end would shift every part */
    CHECK(secuse_user_passwd(b, sizeof b, "ana", "x\ny", 3, NULL, 0) == -1 && secuse_user_passwd(b, sizeof b, "ana", "x", 1, "a\rb", 3) == -1);
    CHECK(secuse_user_passwd(b, sizeof b, "ana", "x\0y", 3, NULL, 0) == -1 && secuse_user_passwd(b, sizeof b, "ana", "x", 1, NULL, 3) == -1);
    CHECK(secuse_user_passwd(b, 8, "ana", "nueva", 5, NULL, 0) == -1 && secuse_user_passwd(b, 10, "ana", "nueva", 5, NULL, 0) == 10);  /* never cut */
    CHECK(secuse_user_passwd(NULL, 64, "ana", "x", 1, NULL, 0) == -1);
    /* only the bytes counted are read: the buffer is not a C string */
    n = secuse_user_passwd(b, sizeof b, "ana", "abcdef", 3, "uvwxyz", 2);
    CHECK(is(b, n, "ana\nabc\nuv"));

    /* user-add: name, full name, password, admin */
    n = secuse_user_add(b, sizeof b, "ana", "Ana Pérez", "clave 1", 7, 1);
    CHECK(is(b, n, "ana\nAna Pérez\nclave 1\n1"));
    n = secuse_user_add(b, sizeof b, "ana", "", "clave", 5, 0);
    CHECK(is(b, n, "ana\n\nclave\n0"));
    CHECK(secuse_user_add(b, sizeof b, "ana", "A\nB", "c", 1, 0) == -1 && secuse_user_add(b, sizeof b, "ana", "A", "c\n1", 3, 0) == -1);
    CHECK(secuse_user_add(b, sizeof b, "", "A", "c", 1, 0) == -1 && secuse_user_add(b, sizeof b, "ana", "A", "", 0, 0) == -1 && secuse_user_add(b, 6, "ana", "A", "c", 1, 0) == -1);

    /* the keyring's unlock: the password as a JSON string */
    n = secuse_keyring_unlock(b, sizeof b, "abc", 3);
    CHECK(is(b, n, "{\"op\":\"unlock\",\"v\":\"login\",\"method\":\"session\",\"password\":\"abc\"}"));
    n = secuse_keyring_unlock(b, sizeof b, "a\"b\\c ñ€😀", 15);
    CHECK(is(b, n, "{\"op\":\"unlock\",\"v\":\"login\",\"method\":\"session\",\"password\":\"a\\\"b\\\\c ñ€😀\"}"));
    n = secuse_keyring_unlock(b, sizeof b, "\"}, \"op\":\"x", 11);            /* nothing typed can close the string */
    CHECK(is(b, n, "{\"op\":\"unlock\",\"v\":\"login\",\"method\":\"session\",\"password\":\"\\\"}, \\\"op\\\":\\\"x\"}"));
    n = secuse_keyring_unlock(b, sizeof b, "a\tb\x01\x7f", 5);
    CHECK(is(b, n, "{\"op\":\"unlock\",\"v\":\"login\",\"method\":\"session\",\"password\":\"a\\u0009b\\u0001\\u007f\"}"));
    CHECK(secuse_keyring_unlock(b, sizeof b, "", 0) == -1 && secuse_keyring_unlock(b, 40, "abc", 3) == -1 && secuse_keyring_unlock(b, 62, "abc", 3) == -1);
    CHECK(secuse_keyring_unlock(b, 63, "abc", 3) == 63);
    /* the longest field fits, whatever it holds */
    char big[512];
    memset(big, '"', sizeof big);
    CHECK(secuse_keyring_unlock(b, sizeof b, big, 511) == 60 + 2 * 511);
    printf("secuse-test: %d checks, %d failed\n", run, bad);
    return bad ? 1 : 0;
}
