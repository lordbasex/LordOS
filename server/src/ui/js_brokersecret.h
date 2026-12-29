/* js_brokersecret.h — lord.secret inside an isolated system app (js_brokersecret.c). */
#ifndef LORD_UI_JS_BROKERSECRET_H
#define LORD_UI_JS_BROKERSECRET_H

#include "quickjs.h"
#include <stddef.h>

void js_brokersecret_register(JSContext *c, JSValue lord);
/* the session's "secret" event for this app (js_broker.c dispatch_event) */
void js_brokersecret_event(const char *json, size_t len);
/* BOP_SECRET "use": → the broker's status (sec/broker.h BrokerStatus), -1 no answer; the answer's text in out */
int  js_brokersecret_use(const char *verb, const char *fields, unsigned rid, unsigned vault, const char *json, const int *fds, int nfds, char *out, size_t cap);

#endif
