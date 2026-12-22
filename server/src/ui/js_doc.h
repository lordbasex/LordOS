/* js_doc.h — lord.doc: PDF, archives, fonts and images through the lord-doc helper (see js_doc.c). */
#ifndef LORD_JS_DOC_H
#define LORD_JS_DOC_H

#include "quickjs.h"

void js_doc_register(JSContext *c, JSValue lord);
/* The context goes away (js_shutdown): its lord-doc helpers end with it (doc_close_all; the next context starts its own). */
void js_doc_shutdown(void);

#endif
