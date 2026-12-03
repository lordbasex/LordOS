/* js_secfield.h — lord.secret (see js_secfield.c). */
#ifndef LORD_UI_JS_SECFIELD_H
#define LORD_UI_JS_SECFIELD_H

#include "quickjs.h"
#include <stddef.h>

void js_secfield_register(JSContext *c, JSValue lord);
/* the field tells the shell (js.c): __lordSecret(handle, what, chars) */
void js_secfield_event(int handle, const char *what, size_t chars);
/* an asynchronous read's answer: __lordSecretAsync(id, word, token) (js.c) */
void js_secret_async_event(int id, const char *word, int token);
/* the next id for such a read (> 0; shared by the natives that start one) */
int  js_secret_async_id(void);
/* lord.secret.usable(): main.c's answer (a keyboard of this computer, no remote viewer, no share through the API) */
void js_secfield_set_usable(int (*fn)(void));

#endif
