/* js_webpw.c — see js_webpw.h.
 *   lord.webpw.sheet()                                → the question on the screen (webpw/webpw.h), or null
 *   lord.webpw.answer(n, what, { id, rev, always, cat, no })   → true; false: that question is over, it had just appeared, or it isn't
 *                                                       the person's own click or key on this computer
 *   __lordWebpw({ ev: 'sheet' | 'open' | 'agent', … })  the question changed; open Passwords; nothing was given because of an agent
 * An agent's input never answers (hands_native_guard, HANDS_GUARD), and a yes counts only inside the run of a real press on
 * this computer (js_androidstore_person_now: no timer, promise or remote viewer). */
#include "js_webpw.h"
#include "js.h"
#include "js_hands.h"
#include "js_androidstore.h"
#include "../sec/broker.h"
#include "../webpw/webpw.h"
#include "../webpw/wpext.h"
#include "../sec/brokervaults.h"

#include <string.h>

static JSValue f_sheet(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    const char *s = webpw_sheet();
    return s[0] ? JS_ParseJSON(c, s, strlen(s), "<webpw>") : JS_NULL;
}

static JSValue f_answer(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    HANDS_GUARD(c);
    if (js_run_origin() >= HANDS_ORIGIN_AGENT) return js_throw_code(c, "hands.refused", NULL);
    uint32_t n = 0;
    if (argc < 2 || JS_ToUint32(c, &n, argv[0])) return JS_FALSE;
    const char *what = JS_ToCString(c, argv[1]);
    if (!what) return JS_EXCEPTION;
    JSValue vi = argc > 2 ? JS_GetPropertyStr(c, argv[2], "id") : JS_UNDEFINED, vr = argc > 2 ? JS_GetPropertyStr(c, argv[2], "rev") : JS_UNDEFINED;
    JSValue va = argc > 2 ? JS_GetPropertyStr(c, argv[2], "always") : JS_UNDEFINED, vc = argc > 2 ? JS_GetPropertyStr(c, argv[2], "cat") : JS_UNDEFINED;
    const char *id = JS_IsString(vi) ? JS_ToCString(c, vi) : NULL, *rev = JS_IsString(vr) ? JS_ToCString(c, vr) : NULL, *cat = JS_IsString(vc) ? JS_ToCString(c, vc) : NULL;
    JSValue vn = argc > 2 ? JS_GetPropertyStr(c, argv[2], "no") : JS_UNDEFINED;
    int32_t no = -1;
    if (JS_IsNumber(vn)) JS_ToInt32(c, &no, vn);
    int yes = !strcmp(what, "pick") || !strcmp(what, "save") || !strcmp(what, "vault");
    int r = yes && !js_androidstore_person_now() ? -1 : webpw_answer(n, what, id ? id : "", rev ? rev : "", JS_ToBool(c, va) == 1, cat ? cat : "", no);
    JS_FreeCString(c, what);
    if (id) JS_FreeCString(c, id);
    if (rev) JS_FreeCString(c, rev);
    if (cat) JS_FreeCString(c, cat);
    JS_FreeValue(c, vi);
    JS_FreeValue(c, vr);
    JS_FreeValue(c, va);
    JS_FreeValue(c, vc);
    JS_FreeValue(c, vn);
    return JS_NewBool(c, r == 0);
}

static const JSCFunctionListEntry fns[] = {
    JS_CFUNC_DEF("sheet", 0, f_sheet),
    JS_CFUNC_DEF("answer", 3, f_answer),
};

void js_webpw_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, fns, sizeof fns / sizeof fns[0]);
    JS_SetPropertyStr(c, lord, "webpw", o);
}

static int agent(void) { return hands_agent_owns_input() || hands_delivering(); }
static int lately(void) {
    double age = hands_agent_age();
    return agent() || (age >= 0 && age < WEBPW_AGENT_S);
}

static int pressed(void) { double age = hands_press_age(); return age >= 0 && age < 5; }

static int installed(const char *browser) {
#ifdef LORD_TEST_HOOKS                      /* build/lord-server-test only: nothing is put in a browser (tests/webpw_hands_e2e.py) */
    if (getenv("LORD_TEST_WEBPW")) return 1;
#endif
    return wpext_on(browser);
}

int js_webpw_start(void) {
    static const WebpwHooks h = { agent, lately, pressed, js_webpw_event, brokersrv_copy_secret, installed, brokervaults_links };
    return webpw_start(&h);
}
