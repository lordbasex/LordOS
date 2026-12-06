/* js_secsrc.h — where a native's password comes from (docs/TEXT-INPUT-SECRET.md "A native's password: its source").
 * The natives that took a password as a string take a SOURCE in its place, so the password needs never be in
 * JavaScript:
 *   "text"                           the text, as before (an ordinary field: nobody at this computer's keyboard…)
 *   handle (a number > 0)            a secret field's: consumed here, once (secret/secfield.h)
 *   { k: token }                     a kept password of this native's family, kept FOR where this native is sending it
 *                                    (secret/seckeep.h: the target is the native's own to say, from its real destination)
 *   { saved: { service, account } }  the keyring item the desktop saved for it, read here (secret/secvault.h); the
 *                                    owner is the native's own, never JavaScript's to say
 *   undefined, null, 0, ""           none
 * Everything but text is the person's doing: refused while an AI agent's input is the last input (reading the keyring
 * for JavaScript was already the person's only: vault.request). */
#ifndef LORD_UI_JS_SECSRC_H
#define LORD_UI_JS_SECSRC_H

#include "quickjs.h"
#include <stddef.h>

#define SECSRC_MAX 1024         /* a password's bytes with its NUL: a field's 512, or what a keyring item may hold for these */
enum { SECSRC_BAD = -1, SECSRC_REFUSED = -2, SECSRC_LOCKED = -3, SECSRC_NONE = -4 };

/* The password of source v into out (cap bytes, NUL-terminated; the caller wipes it): its length (0: none), or
 * SECSRC_*. tag: the keep family a token must be of (NULL: this native takes no token) and target: what the token must
 * have been kept for (the server or favourite the password is going to, as this native knows it); owner: the keyring owner a
 * saved one is read from (NULL: it takes none). A line end or a NUL in it is SECSRC_BAD. A field named is spent
 * whatever is returned. */
int js_secsrc(JSContext *c, JSValueConst v, const char *tag, const char *target, const char *owner, char *out, size_t cap);
/* the error a failed source throws: hands.refused, keyring.locked, keyring.notFound or sys.badArgument */
JSValue js_secsrc_throw(JSContext *c, int r);
/* 1 when v is a source that is not text (a handle, a token, a saved one) */
int js_secsrc_is(JSContext *c, JSValueConst v);

#endif
