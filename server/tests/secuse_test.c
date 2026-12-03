/* secuse_test.c — the requests built in C from a secret field's text (src/secret/secuse.c): the same bytes JavaScript
 * built before, nothing that could end a line or the argument, nothing cut. Synthetic passwords only. */
#include "../src/secret/secuse.h"
#include "../src/secret/seccheck.h"
#include "../src/secret/secuse_app.h"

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
    /* ---- stage 2: the closed table of what an isolated app's fields may be used for (secuse_app.c) ---- */
    {
        /* the verbs, each for its one app; nothing else is there */
        static const char *const pw[] = { "vault.unlock", "vault.create", "vault.password-change", "vault.slot-add", "vault.import", "vault.import-vault", "vault.mailkey-backup", "vault.mailkey-import" };
        CHECK(sua_count() == 10);
        for (size_t i = 0; i < sizeof pw / sizeof pw[0]; i++) CHECK(sua_find(pw[i], "passwords") && sua_find(pw[i], "passwords")->dest == SUA_VAULT && !sua_find(pw[i], "mail") && !sua_find(pw[i], "game"));
        CHECK(sua_find("mail.auth", "mail") && sua_find("mail.reauth", "mail") && !sua_find("mail.auth", "passwords") && !sua_find("mail.auth", "calendar"));
        CHECK(!sua_find("vault.reveal", "passwords") && !sua_find("vault.save", "passwords") && !sua_find("vault.unlock ", "passwords") && !sua_find("", "passwords") && !sua_find(NULL, "mail") && !sua_find("mail.auth", NULL));
        for (int i = 0; i < sua_count(); i++) {             /* no verb lets a plain member carry what a field carries */
            const SuaVerb *v = sua_at(i);
            for (int k = 0; k < SUA_FIELDS && v->secret[k].name; k++)
                for (int q = 0; q < SUA_PLAIN && v->plain[q].name; q++) CHECK(strcmp(v->secret[k].name, v->plain[q].name));
        }
        const SuaVerb *un = sua_find("vault.unlock", "passwords"), *cr = sua_find("vault.create", "passwords"), *ch = sua_find("vault.password-change", "passwords");
        const SuaVerb *sl = sua_find("vault.slot-add", "passwords"), *iv = sua_find("vault.import-vault", "passwords"), *ma = sua_find("mail.auth", "mail");
        int h[SUA_FIELDS];
        /* the fields named */
        CHECK(!sua_handles(cr, "password=12,repeat=13,pin=7", h) && h[0] == 12 && h[1] == 13 && h[2] == 7 && h[3] == 0);
        CHECK(!sua_handles(cr, "pin=7", h) && h[0] == 0 && h[2] == 7 && !sua_handles(cr, "", h) && h[0] == 0);
        CHECK(!sua_handles(ch, "repeat=3,old=1,password=2", h) && h[0] == 1 && h[1] == 2 && h[2] == 3);          /* any order */
        CHECK(sua_handles(cr, "password=12,password=13", h) == -1 && sua_handles(cr, "password=12,repeat=12", h) == -1);    /* a name twice, a handle twice */
        CHECK(sua_handles(cr, "old=12", h) == -1 && sua_handles(un, "repeat=1", h) == -1 && sua_handles(cr, "Password=1", h) == -1);  /* a name that is not the verb's */
        CHECK(sua_handles(cr, "password=0", h) == -1 && sua_handles(cr, "password=-1", h) == -1 && sua_handles(cr, "password=1x", h) == -1 && sua_handles(cr, "password=", h) == -1);
        CHECK(sua_handles(cr, "password=1,", h) == -1 && sua_handles(cr, ",password=1", h) == -1 && sua_handles(cr, "password", h) == -1 && sua_handles(cr, "=1", h) == -1);
        CHECK(sua_handles(cr, "password=99999999999", h) == -1 && sua_handles(cr, "password= 1", h) == -1 && sua_handles(NULL, "", h) == -1 && sua_handles(cr, NULL, h) == -1);
        /* the plain members */
        SuaArgs a;
        #define ARGS(v, j) sua_args(v, j, strlen(j), &a)
        CHECK(!ARGS(sl, "{\"method\":\"passkey\",\"label\":\"Llave de Ana ñ\",\"newkey\":true}") && a.n == 3 && !strcmp(sua_arg(&a, "method"), "passkey") && !strcmp(sua_arg(&a, "label"), "Llave de Ana ñ"));
        CHECK(!ARGS(un, "{}") && a.n == 0 && !sua_arg(&a, "method") && !ARGS(un, " { \"method\" : \"password\" } "));
        CHECK(ARGS(un, "{\"method\":\"password\",\"extra\":1}") == -1 && a.n == 0);                              /* a member the verb does not have */
        CHECK(ARGS(un, "{\"method\":\"password\",\"password\":\"mine\"}") == -1 && ARGS(un, "{\"recovery\":\"x\"}") == -1 && ARGS(cr, "{\"repeat\":\"x\"}") == -1);   /* a field's member, plain */
        CHECK(ARGS(un, "{\"method\":\"password\",\"method\":\"fido\"}") == -1);                                    /* twice */
        CHECK(ARGS(un, "{\"method\":\"Pass word\"}") == -1 && ARGS(un, "{\"method\":\"\"}") == -1 && ARGS(un, "{\"method\":7}") == -1 && ARGS(un, "{\"method\":null}") == -1);
        CHECK(ARGS(sl, "{\"newkey\":\"true\"}") == -1 && ARGS(sl, "{\"newkey\":1}") == -1 && ARGS(sl, "{\"label\":\"a\\nb\"}") == -1 && ARGS(sl, "{\"label\":[\"a\"]}") == -1);
        CHECK(ARGS(un, "[]") == -1 && ARGS(un, "\"x\"") == -1 && ARGS(un, "") == -1 && ARGS(un, "{\"method\":\"password\"} x") == -1 && ARGS(un, "{\"method\":{\"a\":1}}") == -1);
        { char lab[512]; int o = snprintf(lab, sizeof lab, "{\"label\":\""); memset(lab + o, 'x', 128); snprintf(lab + o + 128, 8, "\"}"); CHECK(!ARGS(sl, lab));
          memset(lab + o, 'x', 129); snprintf(lab + o + 129, 8, "\"}"); CHECK(ARGS(sl, lab) == -1); }                                        /* a size */
        { static char big[SUA_ARGS_MAX + 64]; memset(big, ' ', sizeof big); memcpy(big, "{\"method\":\"password\"}", 21); CHECK(sua_args(un, big, SUA_ARGS_MAX, &a) == 0 && sua_args(un, big, SUA_ARGS_MAX + 1, &a) == -1); }
        CHECK(ARGS(ma, "{\"acct\":\"ana-example\",\"user\":\"ana@example.org\",\"label\":\"Mail — ana\",\"strip\":\"spaces\",\"alsoAcct\":\"ana-dav\",\"alsoUser\":\"ana\",\"alsoLabel\":\"x\"}") == 0 && a.n == 7);
        CHECK(ARGS(ma, "{\"acct\":\"Ana Example\"}") == -1 && ARGS(ma, "{\"acct\":\"a/b\"}") == -1 && ARGS(ma, "{\"acct\":\"a\",\"method\":\"x\"}") == -1);
        /* the request for lord-vault: the plain members, each field given as its member, never a repeat */
        static char rq[SUA_REQ_MAX], ctl[2 * SUA_REQ_MAX + 128];
        ARGS(cr, "{\"method\":\"passkey\",\"newkey\":true}");
        { const char *t[SUA_FIELDS] = { "cl\"a\\ve ñ", "cl\"a\\ve ñ", "1234" }; size_t bt[SUA_FIELDS] = { 10, 10, 4 };
          n = sua_vault_request(cr, &a, t, bt, rq, sizeof rq);
          CHECK(is(rq, n, "{\"op\":\"create\",\"method\":\"passkey\",\"newkey\":true,\"password\":\"cl\\\"a\\\\ve ñ\",\"pin\":\"1234\"}"));
          CHECK(sua_vault_request(cr, &a, t, bt, rq, (size_t)n) == n && sua_vault_request(cr, &a, t, bt, rq, (size_t)n - 1) == -1);     /* never cut */
          int c = sua_vault_ctl(ctl, sizeof ctl, 9, 1234, rq, (size_t)n);
          CHECK(c > 0 && !memcmp(ctl, "{\"op\":\"app-req\",\"tag\":9,\"rid\":1234,\"req\":\"{\\\"op\\\":\\\"create\\\",", 60) && !memcmp(ctl + c - 3, "}\"}", 3));
          CHECK(!memmem(ctl, (size_t)c, "\"password\":\"", 12));       /* the request is one string of the control message: none of its members is one of the message's */
          CHECK(sua_vault_ctl(ctl, sizeof ctl, 0, 5, rq, (size_t)n) == -1 && sua_vault_ctl(ctl, sizeof ctl, 9, 0, rq, (size_t)n) == -1 && sua_vault_ctl(ctl, 40, 9, 5, rq, (size_t)n) == -1); }
        { const char *t[SUA_FIELDS] = { "ab" }; size_t bt[SUA_FIELDS] = { 2 };
          ARGS(iv, "{}");
          n = sua_vault_request(iv, &a, t, bt, rq, sizeof rq);
          CHECK(is(rq, n, "{\"op\":\"import-vault\",\"password\":\"ab\",\"recovery\":\"\"}"));
          const char *none[SUA_FIELDS] = { 0 }; size_t zero[SUA_FIELDS] = { 0 };
          CHECK(sua_vault_request(iv, &a, none, zero, rq, sizeof rq) == -1);                 /* a use with nothing typed is no use */
          const char *nul[SUA_FIELDS] = { "a\0b" }; size_t three[SUA_FIELDS] = { 3 };
          CHECK(sua_vault_request(iv, &a, nul, three, rq, sizeof rq) == -1 && sua_vault_request(ma, &a, t, bt, rq, sizeof rq) == -1); }
        /* only the old one and the new one are members of a change; the repeat was compared, not sent */
        { const char *t[SUA_FIELDS] = { "vieja", "nueva", "nueva" }; size_t bt[SUA_FIELDS] = { 5, 5, 5 };
          ARGS(ch, "{}");
          n = sua_vault_request(ch, &a, t, bt, rq, sizeof rq);
          CHECK(is(rq, n, "{\"op\":\"password-change\",\"old\":\"vieja\",\"password\":\"nueva\"}")); }
        /* Mail: lord-maild's sign-in, and a password shown in groups */
        n = sua_mail_auth(rq, sizeof rq, "ana-example", "cl\"ave", 6);
        CHECK(is(rq, n, "{\"op\":\"auth\",\"acct\":\"ana-example\",\"password\":\"cl\\\"ave\"}"));
        CHECK(sua_mail_auth(rq, sizeof rq, "Ana", "x", 1) == -1 && sua_mail_auth(rq, sizeof rq, "a\",\"op\":\"x", "x", 1) == -1 && sua_mail_auth(rq, sizeof rq, "ana", "", 0) == -1 && sua_mail_auth(rq, 20, "ana", "x", 1) == -1);
        { char out[32]; n = sua_strip_spaces(out, sizeof out, "abcd efgh  ijkl mnop ", 21); CHECK(n == 16 && !memcmp(out, "abcdefghijklmnop", 16));
          CHECK(sua_strip_spaces(out, 3, "ab cd", 5) == -1 && sua_strip_spaces(out, 4, "ab cd", 5) == 4 && sua_strip_spaces(out, sizeof out, "   ", 3) == 0); }
        /* the strength request (secret/secstrength.c) */
        n = secuse_strength(b, sizeof b, "a\"b", 3);
        CHECK(is(b, n, "{\"op\":\"strength\",\"password\":\"a\\\"b\"}") && secuse_strength(b, sizeof b, "", 0) == -1 && secuse_strength(b, 20, "abc", 3) == -1);
        #undef ARGS
    }
    printf("secuse-test: %d checks, %d failed\n", run, bad);
    return bad ? 1 : 0;
}
