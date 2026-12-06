/* secstrength.h — the "strength" check of a secret field (docs/TEXT-INPUT-SECRET.md "Checks"): how strong is what is
 * typed? The estimate is lord-vault's own (its "strength" request, the one Passwords always used), asked here from the
 * field's buffer by lord-server's own channel; only three numbers come back, never text. The field is not consumed.
 *   score 0…4, bits (rounded), common 1 when it is one of the common passwords.
 * 0 ok, -1: not an open field of that owner, nothing typed, or lord-vault did not answer in time. */
#ifndef LORD_SECRET_SECSTRENGTH_H
#define LORD_SECRET_SECSTRENGTH_H

int secstrength(int handle, int *score, int *bits, int *common);                    /* the shell's field */
int secstrength_as(int owner, int handle, int *score, int *bits, int *common);      /* an isolated app's */

#endif
