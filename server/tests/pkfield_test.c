/* pkfield_test.c — the agent's pure parts (hw/pkfield.c). The field's contents here are made-up text. */
#include "../src/hw/pkfield.h"
#include "../src/hw/pkexecargs.h"

#include <stdio.h>
#include <string.h>

static int pass, fail;
#define CK(c) do { if (c) pass++; else { fail++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

int main(void) {
    PkField f = { 0 };
    CK(pkf_open(&f) == 0);
    CK(pkf_add(&f, "a") && pkf_add(&f, "ñ") && pkf_add(&f, "€") && pkf_add(&f, "😀"));
    CK(f.len == 10 && pkf_chars(&f) == 4);
    pkf_back(&f); CK(f.len == 6 && pkf_chars(&f) == 3);
    pkf_back(&f); CK(f.len == 3);
    pkf_back(&f); CK(f.len == 1);
    pkf_back(&f); CK(f.len == 0);
    pkf_back(&f); CK(f.len == 0);
    CK(!pkf_add(&f, "\n") && !pkf_add(&f, "a\rb") && !pkf_add(&f, "\x7f") && !pkf_add(&f, "") && f.len == 0);
    CK(!pkf_add(&f, "\xc3") && !pkf_add(&f, "\xc0\x80") && !pkf_add(&f, "\xed\xa0\x80") && !pkf_add(&f, "\xf4\x90\x80\x80"));
    int n = 0;
    while (pkf_add(&f, "x")) n++;
    CK(n == PKF_MAX - 1 && f.len == PKF_MAX - 1);       /* room for the newline */
    pkf_wipe(&f);
    CK(f.len == 0);
    int zero = 1;
    for (int i = 0; i < PKF_MAX; i++) if (f.buf[i]) zero = 0;
    CK(zero);

    CK(pk_line_kind("PAM_PROMPT_ECHO_OFF Password: ") == PKL_ASK_HIDDEN);
    CK(pk_line_kind("PAM_PROMPT_ECHO_ON login:") == PKL_ASK_SHOWN);
    CK(pk_line_kind("PAM_ERROR_MSG x") == PKL_ERROR && pk_line_kind("PAM_TEXT_INFO x") == PKL_INFO);
    CK(pk_line_kind("SUCCESS") == PKL_SUCCESS && pk_line_kind("FAILURE") == PKL_FAILURE);
    CK(pk_line_kind("") == PKL_OTHER && pk_line_kind("SUCCES") == PKL_OTHER);

    char o[32];
    pk_clean(o, sizeof o, "run\n\ttool"); CK(!strcmp(o, "runtool"));
    pk_clean(o, sizeof o, "a\xe2\x80\xae" "b\xe2\x80\x8b" "c\xe2\x81\xa6" "d"); CK(!strcmp(o, "abcd"));    /* RLO, ZWSP, LRI */
    pk_clean(o, sizeof o, "a\xff" "b\xc3"); CK(!strcmp(o, "ab"));
    pk_clean(o, sizeof o, NULL); CK(!strcmp(o, ""));
    pk_clean(o, 5, "abcñ€"); CK(!strcmp(o, "abc"));          /* never half a character */
    pk_clean(o, 6, "abcñ€"); CK(!strcmp(o, "abcñ"));

    CK(pk_stat_start("12 (a b) c) S 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 987654 0 0") == 987654);
    CK(pk_stat_start("12 (x) S 1 2 3") == 0);
    CK(pk_stat_start("nothing") == 0);

    /* lord-pkexec: pkexec's options as pkexec reads them (issue #293) */
    {
        char *a1[] = { "pkexec", "--disable-internal-agent", "/usr/bin/id", NULL };
        char *a2[] = { "pkexec", "/usr/bin/id", "--disable-internal-agent", NULL };       /* the program's own */
        char *a3[] = { "pkexec", "--user", "--disable-internal-agent", "/usr/bin/id", NULL };  /* a user's name */
        char *a4[] = { "pkexec", "-u", "root", "--keep-cwd", "--disable-internal-agent", "id", NULL };
        char *a5[] = { "pkexec", NULL };
        char *a6[] = { NULL };
        char *a7[] = { "pkexec", "--", "--disable-internal-agent", NULL };   /* "--" is the program for pkexec */
        char *a8[] = { "pkexec", "--disable-internal-agentx", "id", NULL };
        char *a9[] = { "pkexec", "--user", NULL };
        CK(pkx_internal_disabled(3, a1) == 1);
        CK(pkx_internal_disabled(3, a2) == 0);
        CK(pkx_internal_disabled(4, a3) == 0);
        CK(pkx_internal_disabled(6, a4) == 1);
        CK(pkx_internal_disabled(1, a5) == 0);
        CK(pkx_internal_disabled(0, a6) == 0 && pkx_internal_disabled(0, NULL) == 0);
        CK(pkx_internal_disabled(3, a7) == 0);
        CK(pkx_internal_disabled(3, a8) == 0);
        CK(pkx_internal_disabled(2, a9) == 0);
        CK(pkx_internal_disabled(5, a1) == 1);          /* argc past the end: argv's NULL still ends it */
        CK(pkx_use_agent(0, 0) == 1 && pkx_use_agent(0, 1) == 1);
        CK(pkx_use_agent(1, 0) == 0 && pkx_use_agent(1, 1) == 1);
    }

    /* what the agent's socket accepts */
    {
        unsigned pid = 0;
        int keep = -1;
        CK(pk_parse_ask("1234", &pid, &keep) == 0 && pid == 1234 && keep == 0);
        CK(pk_parse_ask("keep 42", &pid, &keep) == 0 && pid == 42 && keep == 1);
        CK(pk_parse_ask("", &pid, &keep) != 0 && pk_parse_ask("0", &pid, &keep) != 0);
        CK(pk_parse_ask("-1", &pid, &keep) != 0 && pk_parse_ask("+5", &pid, &keep) != 0);
        CK(pk_parse_ask(" 5", &pid, &keep) != 0 && pk_parse_ask("5 ", &pid, &keep) != 0 && pk_parse_ask("5\n", &pid, &keep) != 0);
        CK(pk_parse_ask("keep", &pid, &keep) != 0 && pk_parse_ask("keep ", &pid, &keep) != 0 && pk_parse_ask("Keep 5", &pid, &keep) != 0);
        CK(pk_parse_ask("99999999999", &pid, &keep) != 0 && pk_parse_ask("2147483648", &pid, &keep) != 0);
        CK(pk_parse_ask("2147483647", &pid, &keep) == 0 && pid == 2147483647u);
        CK(pk_parse_ask(NULL, &pid, &keep) != 0);

        /* me 1000: the peer, the process, the relation and the session */
        CK(pk_ask_ok(1000, 1000, 1000, 50, 50, 10, 1, 1) == 1);     /* the launcher's child, for itself */
        CK(pk_ask_ok(1000, 1000, 1000, 10, 50, 10, 0, 1) == 1);     /* lord-pkexec, for its parent */
        CK(pk_ask_ok(1000, 1000, 1000, 10, 50, 10, 1, 1) == 0);     /* "keep" is only ever for oneself */
        CK(pk_ask_ok(1000, 1001, 1000, 50, 50, 10, 1, 1) == 0);     /* another user asks */
        CK(pk_ask_ok(1000, 1000, 1001, 10, 50, 10, 0, 1) == 0);     /* for another user's process */
        CK(pk_ask_ok(1000, 1000, 0, 10, 50, 10, 0, 1) == 0);        /* for root's */
        CK(pk_ask_ok(1000, 1000, 1000, 77, 50, 10, 0, 1) == 0);     /* for an unrelated process */
        CK(pk_ask_ok(1000, 1000, 1000, 50, 50, 10, 1, 0) == 0);     /* not of this desktop session (ssh, a console) */
        CK(pk_ask_ok(1000, 1000, 1000, 0, 0, 0, 0, 1) == 0);

        PkReg r[3] = { { 10, 500, 0, 1, 0 }, { 20, 600, 1, 0, 0 }, { 10, 700, 1, 0, 0 } };
        CK(pk_reg_find(r, 3, 10, 500) == 0 && pk_reg_find(r, 3, 20, 600) == 1 && pk_reg_find(r, 3, 10, 700) == 2);
        CK(pk_reg_find(r, 3, 20, 601) == -1);           /* the pid reused by another process */
        CK(pk_reg_find(r, 3, 20, 0) == -1 && pk_reg_find(r, 3, 0, 500) == -1);    /* gone, or no subject */
        CK(pk_reg_find(r, 0, 10, 500) == -1 && pk_reg_find(NULL, 3, 10, 500) == -1);
    }

    printf("pkfield-test: %d ok, %d failed\n", pass, fail);
    return fail != 0;
}
