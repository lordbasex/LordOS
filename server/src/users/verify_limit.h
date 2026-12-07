/* verify_limit.h — the limit on guessing for the user-verify action (users_admin.c; approved by the maintainer on
 * 2026-12-02 for Hands' persistent grant, docs/HANDS.md "Staying on").
 *
 * user-verify answers one question, as root: is this the session user's own login password? Nothing else. To keep it
 * from being a way to guess a password, root keeps, per uid, how many wrong answers came in a row and until when no
 * more are taken (a file of root's under /run/lordos, gone at a restart of the computer):
 *
 *   - one attempt at a time per uid (a lock held while it is checked and through its delay);
 *   - every wrong answer costs VERIFY_FAIL_DELAY seconds before the reply;
 *   - after VERIFY_MAX_FAILS wrong answers in a row no attempt is taken for VERIFY_LOCKOUT seconds: the reply is
 *     "locked" without the password being looked at, so waiting is the only way on;
 *   - a right answer forgets the count.
 *
 * Pure, so it is tested without root (tests/verify_limit_test.c). */
#ifndef LORD_USERS_VERIFY_LIMIT_H
#define LORD_USERS_VERIFY_LIMIT_H

#include <stddef.h>

#define VERIFY_FAIL_DELAY 2             /* seconds before a wrong answer's reply */
#define VERIFY_MAX_FAILS  5             /* wrong answers in a row before the lockout */
#define VERIFY_LOCKOUT    300           /* seconds no attempt is taken after them */

typedef struct {
    int fails;                          /* wrong answers in a row */
    long long until;                    /* no attempt before this time (seconds, CLOCK_BOOTTIME), 0 none */
} VerifyLimit;

/* seconds left of a lockout at `now` (0: an attempt may be made) */
long long verify_wait(const VerifyLimit *l, long long now);
/* an attempt was made at `now`: right forgets the count; the VERIFY_MAX_FAILS-th wrong one in a row starts the lockout */
void verify_note(VerifyLimit *l, int right, long long now);
/* the state as the file holds it, "<fails> <until>\n": 0, or -1 not that (read as no state: nothing is unlocked by a
 * damaged file, because only root writes it and a missing one is the state after a restart) */
int  verify_parse(const char *text, VerifyLimit *l);
size_t verify_format(const VerifyLimit *l, char *out, size_t n);

#endif
