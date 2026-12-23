/* js_safe.h — lord.safe: safes, for the desktop's own context (safe/safe.h, sdk/safenative.js). */
#ifndef LORD_UI_JS_SAFE_H
#define LORD_UI_JS_SAFE_H

#include "quickjs.h"

void js_safe_register(JSContext *c, JSValue lord);           /* the session's desktop; nothing where there can be no safes */
void js_safe_event(int id, const char *what, const char *json);      /* js.c: globalThis.__lordSafe */
void js_safe_ask(const char *kind, const char *path);        /* js.c: globalThis.__lordSafeAsk, what the Passwords app asked for */

#endif
