/* js_brokersafe.h — lord.safe inside the isolated Passwords app (sec/brokersafe.h). */
#ifndef LORD_UI_JS_BROKERSAFE_H
#define LORD_UI_JS_BROKERSAFE_H

#include "quickjs.h"

#include <stddef.h>

void js_brokersafe_register(JSContext *c, JSValue lord, const char *app_id);
void js_brokersafe_rows(const char *json, size_t n);         /* js.c: globalThis.__lordSafeRows */

#endif
