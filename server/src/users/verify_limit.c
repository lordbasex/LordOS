/* verify_limit.c — the limit on guessing for user-verify (see verify_limit.h). */
#include "verify_limit.h"

#include <stdio.h>

long long verify_wait(const VerifyLimit *l, long long now) {
    if (!l || l->until <= now) return 0;
    long long left = l->until - now;
    return left > VERIFY_LOCKOUT ? VERIFY_LOCKOUT : left;   /* a time from another boot never locks for longer */
}

void verify_note(VerifyLimit *l, int right, long long now) {
    if (right) { l->fails = 0; l->until = 0; return; }
    if (l->fails < 0) l->fails = 0;
    l->fails++;
    if (l->fails >= VERIFY_MAX_FAILS) { l->fails = 0; l->until = now + VERIFY_LOCKOUT; }
}

int verify_parse(const char *text, VerifyLimit *l) {
    int fails = 0, used = 0;
    long long until = 0;
    l->fails = 0;
    l->until = 0;
    if (!text || sscanf(text, "%d %lld\n%n", &fails, &until, &used) != 2 || used <= 0 || text[used]) return -1;
    if (fails < 0 || fails >= VERIFY_MAX_FAILS || until < 0) return -1;
    l->fails = fails;
    l->until = until;
    return 0;
}

size_t verify_format(const VerifyLimit *l, char *out, size_t n) {
    int w = snprintf(out, n, "%d %lld\n", l->fails, l->until);
    return w < 0 || (size_t)w >= n ? 0 : (size_t)w;
}
