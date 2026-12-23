/* js_brokersafe.c — the two calls of lord.safe the Passwords app has (sdk/safenative.js APP_CALLS), through the broker (BOP_SAFE):
 *   rows()            → the JSON list the desktop last published
 *   ask(kind, path)   → bool: the desktop was asked for that sheet
 * lord-server checks who asks (sec/brokersafe.c); no other app's `lord` has them at all. */
#include "js_brokersafe.h"
#include "js_broker.h"
#include "../sec/broker.h"

#include <stdlib.h>
#include <string.h>

static JSValue f_rows(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    int st = BST_ERROR;
    char *out = NULL;
    uint32_t n = 0;
    int r = js_broker_rpc(BOP_SAFE, "rows", 4, &st, &out, &n);
    JSValue v = !r && st == BST_OK && out ? JS_NewStringLen(c, out, n) : JS_NewString(c, "[]");
    free(out);
    return v;
}

static JSValue f_ask(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    size_t kn = 0, pn = 0;
    const char *k = argc > 0 && JS_IsString(argv[0]) ? JS_ToCStringLen(c, &kn, argv[0]) : NULL;
    const char *p = argc > 1 && JS_IsString(argv[1]) ? JS_ToCStringLen(c, &pn, argv[1]) : NULL;
    char *m = k && kn < 12 && pn < 4096 ? malloc(kn + pn + 8) : NULL, *out = NULL;
    int st = BST_ERROR, yes = 0;
    uint32_t n = 0;
    if (m) {
        memcpy(m, "ask", 4);
        memcpy(m + 4, k, kn);
        m[4 + kn] = 0;
        if (p) memcpy(m + 5 + kn, p, pn);
        yes = !js_broker_rpc(BOP_SAFE, m, (uint32_t)(5 + kn + pn), &st, &out, &n) && st == BST_OK && out && n == 1 && out[0] == '1';
    }
    free(m);
    free(out);
    if (k) JS_FreeCString(c, k);
    if (p) JS_FreeCString(c, p);
    return JS_NewBool(c, yes);
}

static const JSCFunctionListEntry funcs[] = { JS_CFUNC_DEF("rows", 0, f_rows), JS_CFUNC_DEF("ask", 2, f_ask) };

void js_brokersafe_register(JSContext *c, JSValue lord, const char *app_id) {
    if (!app_id || strcmp(app_id, "passwords")) return;
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_SetPropertyStr(c, lord, "safe", o);
}
