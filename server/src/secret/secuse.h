/* secuse.h — what a secret field's text becomes on its way to the code that uses it (docs/TEXT-INPUT-SECRET.md): the
 * requests that JavaScript used to build with the password inside, built here from the field's buffer instead. Pure:
 * no I/O, no state (tests/secuse_test.c). Each writes into the caller's buffer, which the caller wipes; none adds a
 * NUL. Each returns the request's length, or -1: it does not fit, or a part is not what the request allows. What the
 * request means is checked where it always was (the root helper's action, lord-vault). */
#ifndef LORD_SECRET_SECUSE_H
#define LORD_SECRET_SECUSE_H

#include <stddef.h>

#define SECUSE_MAX 2048         /* enough for every request here: three lines of at most PKF_MAX bytes and a name */

/* user-passwd's argument: name \n new password \n current password (the current one may be empty: an administrator
 * changing another account's). A part with a line end or a NUL is refused, and an empty name or new password. */
int secuse_user_passwd(char *out, size_t cap, const char *name, const char *pass, size_t pass_n, const char *cur, size_t cur_n);
/* user-add's argument: name \n full name \n password \n admin (0|1) */
int secuse_user_add(char *out, size_t cap, const char *name, const char *full, const char *pass, size_t pass_n, int admin);
/* the vault's request to open the login keyring: {"op":"unlock","v":"login","method":"session","password":"…"} with
 * the password as a JSON string (", \ and control characters escaped; the bytes above 0x7f as they are: UTF-8) */
int secuse_keyring_unlock(char *out, size_t cap, const char *pass, size_t pass_n);

#endif
