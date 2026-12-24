/* js_login.c — lord.login: what starts with the session starts once (loginonce.h; sdk/loginonce.js). The session's own
 * JavaScript only: the broker has no lord.login and a community theme is refused it (jst_policy has no rule for it).
 *
 *   lord.login.begin(kind, [id, …])   → true the first time in this session: the list to start is this one; false when the
 *                                       session already had one (a theme switch, the interface started again)
 *   lord.login.next(kind)             → the next id to start, taken off the list, or null
 * kind: 'apps', 'machines' or 'kvm' (which has no ids). It starts nothing. */
#include "js_login.h"
#include "../loginonce.h"

#include <stdlib.h>
#include <string.h>

static JSValue f_begin(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 1 || !JS_IsString(argv[0])) return JS_FALSE;
    char *ids[LOGIN_ITEMS_MAX];
    int n = 0;
    if (argc > 1 && JS_IsArray(c, argv[1])) {
        JSValue lv = JS_GetPropertyStr(c, argv[1], "length");
        int32_t len = 0;
        JS_ToInt32(c, &len, lv);
        JS_FreeValue(c, lv);
        for (int32_t i = 0; i < len && n < LOGIN_ITEMS_MAX; i++) {
            JSValue v = JS_GetPropertyUint32(c, argv[1], (uint32_t)i);
            size_t sl = 0;
            const char *s = JS_IsString(v) ? JS_ToCStringLen(c, &sl, v) : NULL;
            JS_FreeValue(c, v);
            if (s && !memchr(s, 0, sl) && (ids[n] = strdup(s))) n++;
            if (s) JS_FreeCString(c, s);
        }
    }
    const char *kind = JS_ToCString(c, argv[0]);
    int first = kind && login_begin(kind, (const char *const *)ids, n);
    if (kind) JS_FreeCString(c, kind);
    for (int i = 0; i < n; i++) free(ids[i]);
    return JS_NewBool(c, first);
}

static JSValue f_next(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *kind = argc > 0 && JS_IsString(argv[0]) ? JS_ToCString(c, argv[0]) : NULL;
    char id[LOGIN_ID_MAX];
    int got = kind && login_next(kind, id);
    if (kind) JS_FreeCString(c, kind);
    return got ? JS_NewString(c, id) : JS_NULL;
}

static const JSCFunctionListEntry funcs[] = {
    JS_CFUNC_DEF("begin", 2, f_begin),
    JS_CFUNC_DEF("next", 1, f_next),
};

void js_login_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_SetPropertyStr(c, lord, "login", o);
}
