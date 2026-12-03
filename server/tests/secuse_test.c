/* secuse_test.c — the requests built in C from a secret field's text (src/secret/secuse.c): the same bytes JavaScript
 * built before, nothing that could end a line or the argument, nothing cut. Synthetic passwords only. */
#include "../src/secret/secuse.h"
#include "../src/secret/seccheck.h"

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
    /* ---- stage 1 ---- */
    /* lines: what [a, b, c].join('\n') gave (ssh-root, ssh-root-key, ssh-root-password, admin-rescue) */
    {
        const char *p1[] = { "clave ñ" };                                          /* admin-rescue: the password alone */
        size_t l1[] = { 8 };
        n = secuse_lines(b, sizeof b, p1, l1, 1);
        CHECK(is(b, n, "clave ñ"));
        const char *p2[] = { "password", "mi clave" };                             /* ssh-root */
        size_t l2[] = { 8, 8 };
        n = secuse_lines(b, sizeof b, p2, l2, 2);
        CHECK(is(b, n, "password\nmi clave"));
        const char *p3[] = { "add", "mi clave", "ssh-ed25519 AAAA ana@pc" };        /* ssh-root-key */
        size_t l3[] = { 3, 8, 23 };
        n = secuse_lines(b, sizeof b, p3, l3, 3);
        CHECK(is(b, n, "add\nmi clave\nssh-ed25519 AAAA ana@pc"));
        const char *p4[] = { "abcdef", "uvwxyz" };                                 /* only the bytes counted are read */
        size_t l4[] = { 3, 2 };
        n = secuse_lines(b, sizeof b, p4, l4, 2);
        CHECK(is(b, n, "abc\nuv"));
        size_t l5[] = { 3, 0 };                                                    /* an empty part is an empty line */
        n = secuse_lines(b, sizeof b, p4, l5, 2);
        CHECK(is(b, n, "abc\n"));
        const char *bad1[] = { "off", "cla\nve" }, *bad2[] = { "off", "cla\rve" }, *bad3[] = { "of\nf", "clave" }, *bad4[] = { "off", "cla\0ve" };
        size_t lb[] = { 3, 6 }, lb3[] = { 4, 5 };
        CHECK(secuse_lines(b, sizeof b, bad1, lb, 2) == -1 && secuse_lines(b, sizeof b, bad2, lb, 2) == -1);    /* a line end would shift every part */
        CHECK(secuse_lines(b, sizeof b, bad3, lb3, 2) == -1 && secuse_lines(b, sizeof b, bad4, lb, 2) == -1);   /* nor a NUL */
        CHECK(secuse_lines(b, 16, p2, l2, 2) == -1 && secuse_lines(b, 17, p2, l2, 2) == 17);                   /* never cut */
        CHECK(secuse_lines(b, sizeof b, p2, l2, 0) == -1 && secuse_lines(b, sizeof b, p2, l2, SECUSE_PARTS + 1) == -1);
        CHECK(secuse_lines(NULL, 64, p2, l2, 2) == -1 && secuse_lines(b, sizeof b, NULL, l2, 2) == -1);
        const char *nul[] = { "off", NULL };
        CHECK(secuse_lines(b, sizeof b, nul, lb, 2) == -1);
    }

    /* remote-ice: the lines JavaScript built, then the password's line */
    n = secuse_ice(b, sizeof b, "turn=turn:t.example:3478\nturn_transport=udp\nturn_fp=\nturn_user=ana", "s3 cr=et", 8);
    CHECK(is(b, n, "turn=turn:t.example:3478\nturn_transport=udp\nturn_fp=\nturn_user=ana\nturn_pass=s3 cr=et"));
    n = secuse_ice(b, sizeof b, "turn=x\nturn_user=ana\n", "p", 1);                  /* a line end after the last line: one, not two */
    CHECK(is(b, n, "turn=x\nturn_user=ana\nturn_pass=p"));
    CHECK(secuse_ice(b, sizeof b, "turn=x\nturn_pass=mine\nturn_user=ana", "p", 1) == -1);     /* the password's line is the field's alone */
    CHECK(secuse_ice(b, sizeof b, "turn_pass=mine", "p", 1) == -1 && secuse_ice(b, sizeof b, "turn=x", "", 0) == -1);
    CHECK(secuse_ice(b, sizeof b, "turn=x", "p\nturn=evil", 11) == -1 && secuse_ice(b, sizeof b, "turn=x", "p\0q", 3) == -1);
    CHECK(secuse_ice(b, sizeof b, "turn=x\r\nturn_user=a", "p", 1) == -1 && secuse_ice(b, sizeof b, "", "p", 1) == -1 && secuse_ice(b, sizeof b, "\n", "p", 1) == -1);
    CHECK(secuse_ice(b, 17, "turn=x", "p", 1) == -1 && secuse_ice(b, 18, "turn=x", "p", 1) == 18);

    /* the login screen's request: what JSON.stringify({ t: 'login', user, pass }) gave */
    n = secuse_greeter_login(b, sizeof b, "ana", "clave ñ€😀", 15);
    CHECK(is(b, n, "{\"t\":\"login\",\"user\":\"ana\",\"pass\":\"clave ñ€😀\"}"));
    n = secuse_greeter_login(b, sizeof b, "ana", NULL, 0);                           /* an account without a password */
    CHECK(is(b, n, "{\"t\":\"login\",\"user\":\"ana\",\"pass\":\"\"}"));
    n = secuse_greeter_login(b, sizeof b, "ana", "a\"b\\c", 5);                      /* lord-sessiond reads \" and \\ */
    CHECK(is(b, n, "{\"t\":\"login\",\"user\":\"ana\",\"pass\":\"a\\\"b\\\\c\"}"));
    n = secuse_greeter_login(b, sizeof b, "ana", "\",\"user\":\"root", 14);          /* nothing typed can close the string */
    CHECK(is(b, n, "{\"t\":\"login\",\"user\":\"ana\",\"pass\":\"\\\",\\\"user\\\":\\\"root\"}"));
    n = secuse_greeter_login(b, sizeof b, "a\"na", "x", 1);
    CHECK(is(b, n, "{\"t\":\"login\",\"user\":\"a\\\"na\",\"pass\":\"x\"}"));
    CHECK(secuse_greeter_login(b, sizeof b, "ana", "a\tb", 3) == -1 && secuse_greeter_login(b, sizeof b, "ana", "a\nb", 3) == -1);  /* its reader knows no \u */
    CHECK(secuse_greeter_login(b, sizeof b, "ana", "a\0b", 3) == -1 && secuse_greeter_login(b, sizeof b, "ana", "a\x7f", 2) == -1);
    CHECK(secuse_greeter_login(b, sizeof b, "", "x", 1) == -1 && secuse_greeter_login(b, sizeof b, NULL, "x", 1) == -1 && secuse_greeter_login(b, sizeof b, "an\na", "x", 1) == -1);
    CHECK(secuse_greeter_login(b, sizeof b, "ana", NULL, 2) == -1);
    CHECK(secuse_greeter_login(b, 36, "ana", "x", 1) == -1 && secuse_greeter_login(b, 37, "ana", "x", 1) == 37);
    memset(big, '"', sizeof big);                                                    /* the longest field fits */
    CHECK(secuse_greeter_login(b, sizeof b, "ana", big, 511) == 36 + 2 * 511);

    /* the installer's job with the password as its member */
    {
        const char *job = "{\"mode\":\"erase\",\"disk\":\"/dev/vda\",\"user\":\"ana\",\"swap\":2}";
        n = secuse_install_job(b, sizeof b, job, strlen(job), "clave", 5);
        CHECK(is(b, n, "{\"password\":\"clave\",\"mode\":\"erase\",\"disk\":\"/dev/vda\",\"user\":\"ana\",\"swap\":2}"));
        n = secuse_install_job(b, sizeof b, job, strlen(job), "a\"b\\c\tñ", 8);       /* a JSON string: the root side reads every escape */
        CHECK(is(b, n, "{\"password\":\"a\\\"b\\\\c\\u0009ñ\",\"mode\":\"erase\",\"disk\":\"/dev/vda\",\"user\":\"ana\",\"swap\":2}"));
        n = secuse_install_job(b, sizeof b, "{}", 2, "x", 1);
        CHECK(is(b, n, "{\"password\":\"x\"}"));
        n = secuse_install_job(b, sizeof b, " { } \n", 6, "x", 1);
        CHECK(is(b, n, "{\"password\":\"x\" }"));
        n = secuse_install_job(b, sizeof b, "{\"user\":\"ana\"}xx", 14, "x", 1);        /* only the bytes counted are read */
        CHECK(is(b, n, "{\"password\":\"x\",\"user\":\"ana\"}"));
        /* a job with a password of its own: the root side would take the last one */
        const char *own = "{\"user\":\"ana\",\"password\":\"mine\"}", *own2 = "{\"password\":\"mine\"}", *own3 = "{ \"user\":\"a\" , \"password\" : \"m\" }";
        CHECK(secuse_install_job(b, sizeof b, own, strlen(own), "x", 1) == -1 && secuse_install_job(b, sizeof b, own2, strlen(own2), "x", 1) == -1);
        CHECK(secuse_install_job(b, sizeof b, own3, strlen(own3), "x", 1) == -1);
        const char *esc = "{\"pass\\u0077ord\":\"mine\"}", *esc2 = "{\"us\\\"er\":\"a\"}";          /* a name with an escape could spell it */
        CHECK(secuse_install_job(b, sizeof b, esc, strlen(esc), "x", 1) == -1 && secuse_install_job(b, sizeof b, esc2, strlen(esc2), "x", 1) == -1);
        /* the word elsewhere is nobody's member: a value, a nested object's name, a longer name */
        const char *val = "{\"user\":\"password\",\"o\":{\"password\":\"n\"},\"passwordHash\":\"h\",\"a\":[\"password\",{\"password\":1}]}";
        n = secuse_install_job(b, sizeof b, val, strlen(val), "x", 1);
        CHECK(n == (int)strlen(val) + 15 && !memcmp(b, "{\"password\":\"x\",\"user\":\"password\"", 33));
        const char *q = "{\"user\":\"a\\\"b\",\"host\":\"p\\\\\"}";                              /* escapes inside values are walked over */
        n = secuse_install_job(b, sizeof b, q, strlen(q), "x", 1);
        CHECK(n == (int)strlen(q) + 15);
        /* not one object */
        const char *no[] = { "", "{", "}", "[]", "\"x\"", "{\"a\":1}{\"password\":\"m\"}", "{\"a\":1},{}", "{\"a\":\"b}", "{\"a\":[1}", "{\"a\":1}}", "x{}", "{\"a\":\"b\\" };
        for (size_t i = 0; i < sizeof no / sizeof no[0]; i++) CHECK(secuse_install_job(b, sizeof b, no[i], strlen(no[i]), "x", 1) == -1);
        CHECK(secuse_install_job(b, sizeof b, "{\"a\":1}\0{}", 10, "x", 1) == -1);                 /* nor with a NUL inside */
        CHECK(secuse_install_job(b, sizeof b, job, strlen(job), "", 0) == -1 && secuse_install_job(b, sizeof b, NULL, 0, "x", 1) == -1);
        CHECK(secuse_install_job(b, 16, "{}", 2, "x", 1) == 16 && secuse_install_job(b, 15, "{}", 2, "x", 1) == -1);   /* never cut */
    }

    /* Terminal's Files mode as root */
    n = secuse_sftp_root(b, sizeof b, 7, "clave \"1\"", 9);
    CHECK(is(b, n, "{\"op\":\"open\",\"sid\":7,\"root\":true,\"password\":\"clave \\\"1\\\"\"}"));
    CHECK(secuse_sftp_root(b, sizeof b, 7, "", 0) == -1 && secuse_sftp_root(b, sizeof b, -1, "x", 1) == -1 && secuse_sftp_root(b, 40, 7, "x", 1) == -1);
    CHECK(secuse_sftp_root(b, sizeof b, 2147483647, big, 511) > 0);

    /* ---- seccheck: the closed rules a form may ask of a field (lord.secret.check) ---- */
    {
        const char *k = "00112233445566778899aabbccddeeff00112233445566778899AABBCCDDEEFF";
        const char *g = "00112233-44556677-8899aabb-ccddeeff 00112233-44556677-8899AABB-CCDDEEFF";
        CHECK(seccheck_hex64(k, 64) == 1 && seccheck_hex64(g, strlen(g)) == 1);
        CHECK(seccheck_hex64(k, 63) == 0 && seccheck_hex64(k, 0) == 0 && seccheck_hex64(NULL, 0) == 0);
        char more[80];
        snprintf(more, sizeof more, "%sa", k);
        CHECK(seccheck_hex64(more, 65) == 0);                                    /* 65 digits */
        snprintf(more, sizeof more, "%s", k);
        more[10] = 'g';
        CHECK(seccheck_hex64(more, 64) == 0);
        more[10] = '\n';
        CHECK(seccheck_hex64(more, 64) == 0);                                    /* only spaces and dashes are skipped */
        CHECK(seccheck_rule("hex64") == seccheck_hex64 && !seccheck_rule("hex") && !seccheck_rule("") && !seccheck_rule(NULL) && !seccheck_rule("HEX64"));
    }
    printf("secuse-test: %d checks, %d failed\n", run, bad);
    return bad ? 1 : 0;
}
