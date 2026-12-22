/* js_fileshare.h — lord.fileshare (Settings → Sharing, folder sharing; see js_fileshare.c). */
#ifndef LORD_JS_FILESHARE_H
#define LORD_JS_FILESHARE_H

#include "quickjs.h"

void js_fileshare_register(JSContext *c, JSValue lord);

#endif
