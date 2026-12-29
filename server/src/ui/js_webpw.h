/* js_webpw.h — lord.webpw: LordOS's own prompts for the browser connector of Passwords (webpw/webpw.h). */
#ifndef LORD_JS_WEBPW_H
#define LORD_JS_WEBPW_H

#include "quickjs.h"

void js_webpw_register(JSContext *c, JSValue lord);     /* the session's own shell only, never an isolated app */
int  js_webpw_start(void);                              /* the socket, with its hooks. 0, or -1: no connector */

#endif
