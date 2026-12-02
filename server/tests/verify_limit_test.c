/* verify_limit_test.c — the limit on guessing a password through user-verify (src/users/verify_limit.c). */
#include "../src/users/verify_limit.h"

#include <stdio.h>
#include <string.h>

static int run, bad;
#define CHECK(c) do { run++; if (!(c)) { bad++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

int main(void) {
    VerifyLimit l = { 0, 0 };
    long long now = 1000;
    CHECK(verify_wait(&l, now) == 0);
    /* four wrong answers: still taken; the fifth in a row locks for five minutes */
    for (int i = 0; i < VERIFY_MAX_FAILS - 1; i++) { verify_note(&l, 0, now + i); CHECK(verify_wait(&l, now + i) == 0); }
    CHECK(l.fails == VERIFY_MAX_FAILS - 1);
    verify_note(&l, 0, now + 10);
    CHECK(verify_wait(&l, now + 10) == VERIFY_LOCKOUT);
    CHECK(verify_wait(&l, now + 10 + VERIFY_LOCKOUT - 1) == 1);
    CHECK(verify_wait(&l, now + 10 + VERIFY_LOCKOUT) == 0);
    CHECK(l.fails == 0);                                /* after the lockout the count starts again */
    /* a right answer forgets the count */
    VerifyLimit m = { 0, 0 };
    verify_note(&m, 0, now); verify_note(&m, 0, now); verify_note(&m, 1, now);
    CHECK(m.fails == 0 && m.until == 0);
    for (int i = 0; i < VERIFY_MAX_FAILS - 1; i++) verify_note(&m, 0, now);
    CHECK(verify_wait(&m, now) == 0);                   /* four more, not locked: the two before didn't count */
    /* at most VERIFY_MAX_FAILS guesses per lockout, whatever the pace: 100 wrong answers as fast as allowed */
    VerifyLimit g = { 0, 0 };
    long long t = 0;
    int taken = 0;
    for (int i = 0; i < 100000 && t < 3600; i++) {
        long long w = verify_wait(&g, t);
        if (w) { t += w; continue; }
        verify_note(&g, 0, t);
        taken++;
        t += VERIFY_FAIL_DELAY;
    }
    CHECK(taken <= (3600 / VERIFY_LOCKOUT + 1) * VERIFY_MAX_FAILS);     /* about 60 guesses an hour at most */
    /* a time left from another boot (the clock started again) never locks for longer than one lockout */
    VerifyLimit old = { 0, 99999999 };
    CHECK(verify_wait(&old, 5) == VERIFY_LOCKOUT);
    /* the file */
    char buf[64];
    VerifyLimit w = { 3, 12345 }, r;
    CHECK(verify_format(&w, buf, sizeof buf) > 0 && !strcmp(buf, "3 12345\n"));
    CHECK(verify_parse(buf, &r) == 0 && r.fails == 3 && r.until == 12345);
    CHECK(verify_parse("", &r) == -1 && r.fails == 0 && r.until == 0);
    CHECK(verify_parse("3 12345\nx", &r) == -1 && verify_parse("-1 0\n", &r) == -1 && verify_parse("9 0\n", &r) == -1 && verify_parse("1 -5\n", &r) == -1 &&
          verify_parse("abc\n", &r) == -1 && verify_parse(NULL, &r) == -1);
    CHECK(verify_format(&w, buf, 4) == 0);
    printf("verify-limit-test: %d checks, %d failed\n", run, bad);
    return bad ? 1 : 0;
}
