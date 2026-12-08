/* js_androidstore.h — lord.android.store: the Store's Android section (js_androidstore.c). */
#ifndef LORD_JS_ANDROIDSTORE_H
#define LORD_JS_ANDROIDSTORE_H
#include "quickjs.h"

/* lord.android.store, added to the one lord.android object (get-or-create, shared with js_android.c and js_droidsys.c) */
void js_androidstore_register(JSContext *c, JSValue lord);

/* main.c: set around the dispatch of this computer's own key or click (on_input), never around the remote desktop's,
 * an agent's or a test hook's input; install, update and remove are refused outside it (android.notPerson) */
void js_androidstore_person(int on);
/* 1 while a real person's input is being dispatched and the JavaScript run is the shell's own */
int  js_androidstore_person_now(void);

/* main.c's loop: the descriptor to poll (-1 none) and the work after it (sends the admin requests the jobs asked for) */
int  js_androidstore_pollfd(void);
void js_androidstore_poll(void);
/* js.c js_admin_event: 1 when the answer was the Store's own (it never reaches __lordAdmin) */
int  js_androidstore_admin_reply(int id, const char *kind, const char *text);

#endif
