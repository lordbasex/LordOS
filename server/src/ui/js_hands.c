/* js_hands.c — lord.hands: the shell's side of Hands (hands/hands.h, sdk/hands.jsx, docs/HANDS.md). Only in the desktop's
 * own JS context (never an isolated app's broker, never a community theme's restricted lord):
 *
 *   lord.hands.serve(on, allow)    Settings → AI → Hands: on for this session, the allowlist (app ids, at most 16)
 *   lord.hands.answer(bus, yes)    the system layer's prompt: "This session" (true) or "Deny" (false) for one connection
 *   lord.hands.stop()              the banner's Stop: every client stopped, every grant forgotten
 *   lord.hands.resume()            the banner's "Done, continue" while it is the person's turn (Handoff): the turn ends
 *                                  as done. Refused to an agent's input (hands_native_guard "hands.resume", js.c
 *                                  prof_call) and here again while the agent's input is being delivered
 *   lord.hands.grant()             the Your turn card's "Let Claude prepare this window" (Handoff2 asking to lend it): the
 *                                  window lent to that agent and the turn ended as granted; 0 ok, -1 no such turn, -2 the
 *                                  window can't be lent. Refused like resume (hands_native_guard "hands.grant").
 *                                  grant(windowId): a turn with app, the window the card opened for it at the person's
 *                                  press (only that app's, or that Settings page's)
 *   lord.hands.renew()             the lent window's "+15 min" (person-only, refused like resume)
 *   lord.hands.hideCursor()        the banner's eye: the agent's idle cursor fades out until its next action shows it
 *                                  again (person-only, refused like resume: hands_native_guard "hands.hideCursor")
 *   lord.hands.revoke()            the lent window's "Take back" (ending it is never refused)
 *   lord.hands.turnPicture()       the turn's picture {width, height, data: RGBA ArrayBuffer, seq} or null: lord-server's own
 *                                  capture of the window (the agent's view of it) with the marker drawn on it
 *   lord.hands.status()            {on, qa, allow, clients: [{bus, name, exe, kind, state, actions}], events, turn, grant}
 *   lord.hands.injecting()         the input being handled now is the agent's (it is counted in status().events)
 *   lord.hands.motion(mode, reduce) Settings → AI → Hands → Agent motion ('human' or 'machine') and reduce motion
 *   lord.hands.cursor(root, ring)  the agent cursor's nodes (sdk/handscursor.js), built once by the shell: lord-server
 *                                  moves them (hands/handscur.h); refused unless they are where the cursor's layer must be
 *
 * lord-server calls the shell back through __lordHands(op, json) (the tree, refs, windows, opening; sdk/hands.jsx) and
 * tells it of changes through __lordHandsEvent(json). */
#include "js_hands.h"
#include "../hands/hands.h"
#include "../hands/handscur.h"

#include <stdlib.h>
#include <string.h>

static JSValue f_serve(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 1) return JS_UNDEFINED;
    int on = JS_ToBool(c, argv[0]) > 0;
    char ids[HANDS_ALLOW_MAX][HANDS_ID_MAX + 1];
    const char *ptr[HANDS_ALLOW_MAX];
    int n = 0;
    if (argc > 1 && JS_IsArray(c, argv[1])) {
        for (uint32_t i = 0; i < 64 && n < HANDS_ALLOW_MAX; i++) {
            JSValue v = JS_GetPropertyUint32(c, argv[1], i);
            if (JS_IsUndefined(v)) { JS_FreeValue(c, v); break; }
            const char *s = JS_IsString(v) ? JS_ToCString(c, v) : NULL;
            if (s && hands_id_ok(s)) { memcpy(ids[n], s, strlen(s) + 1); ptr[n] = ids[n]; n++; }
            if (s) JS_FreeCString(c, s);
            JS_FreeValue(c, v);
        }
    }
    hands_serve(on, ptr, n);
    return JS_UNDEFINED;
}

static JSValue f_answer(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 2) return JS_UNDEFINED;
    const char *bus = JS_ToCString(c, argv[0]);
    if (bus && bus[0] == ':' && strlen(bus) < 64) hands_answer(bus, JS_ToBool(c, argv[1]) > 0);
    if (bus) JS_FreeCString(c, bus);
    return JS_UNDEFINED;
}

static JSValue f_stop(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)c; (void)t; (void)argc; (void)argv;
    hands_stop("stop");
    return JS_UNDEFINED;
}

static JSValue f_resume(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    if (hands_delivering()) return js_throw_code(c, "hands.refused", NULL);
    return JS_NewBool(c, hands_resume() == 0);
}

static JSValue f_hide_cursor(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    if (hands_delivering()) return js_throw_code(c, "hands.refused", NULL);
    return JS_NewBool(c, hands_cursor_hide() == 0);
}

static JSValue f_grant(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (hands_delivering()) return js_throw_code(c, "hands.refused", NULL);
    if (argc < 1 || JS_IsUndefined(argv[0])) return JS_NewInt32(c, hands_grant_accept());
    /* grant(windowId): the window the card opened for a turn with app (hands_grant_accept_window checks it is that one) */
    const char *w = JS_ToCString(c, argv[0]);
    if (!w) return JS_EXCEPTION;
    int r = hands_grant_accept_window(w);
    JS_FreeCString(c, w);
    return JS_NewInt32(c, r);
}

static JSValue f_renew(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    if (hands_delivering()) return js_throw_code(c, "hands.refused", NULL);
    return JS_NewBool(c, hands_grant_renew() == 0);
}

static JSValue f_revoke(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)c; (void)t; (void)argc; (void)argv;
    hands_grant_revoke();
    return JS_UNDEFINED;
}

static JSValue f_turn_picture(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    int w = 0, h = 0;
    unsigned seq = 0;
    const uint8_t *rgb = hands_turn_picture(&w, &h, &seq);
    if (!rgb || w < 1 || h < 1 || w > 4096 || h > 4096) return JS_NULL;
    size_t n = (size_t)w * (size_t)h;
    uint8_t *rgba = malloc(n * 4);
    if (!rgba) return JS_NULL;
    for (size_t i = 0; i < n; i++) { rgba[4 * i] = rgb[3 * i]; rgba[4 * i + 1] = rgb[3 * i + 1]; rgba[4 * i + 2] = rgb[3 * i + 2]; rgba[4 * i + 3] = 255; }
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "width", JS_NewInt32(c, w));
    JS_SetPropertyStr(c, o, "height", JS_NewInt32(c, h));
    JS_SetPropertyStr(c, o, "seq", JS_NewUint32(c, seq));
    JS_SetPropertyStr(c, o, "data", JS_NewArrayBufferCopy(c, rgba, n * 4));
    free(rgba);
    return o;
}

static JSValue f_status(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    char *j = hands_status_json();
    JSValue v = j ? JS_ParseJSON(c, j, strlen(j), "<hands>") : JS_NULL;
    free(j);
    return v;
}

static JSValue f_injecting(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)c; (void)t; (void)argc; (void)argv;
    return JS_NewBool(c, hands_injecting());
}

static JSValue f_motion(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *m = argc > 0 && JS_IsString(argv[0]) ? JS_ToCString(c, argv[0]) : NULL;
    int mode = m ? hands_mode_of(m) : -1;
    if (m) JS_FreeCString(c, m);
    int reduce = argc > 1 && JS_ToBool(c, argv[1]) > 0;
    /* a change is the person's (Settings → AI is handsDeny): under the agent's input only the same values again */
    if (!hands_motion_allowed(mode, reduce, hands_agent_owns_input())) return js_throw_code(c, "hands.refused", NULL);
    hands_motion(mode == HANDS_MODE_MACHINE ? HANDS_MODE_MACHINE : HANDS_MODE_HUMAN, reduce);
    return JS_UNDEFINED;
}

static JSValue f_cursor(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t root = 0, ring = 0;
    if (argc < 2 || JS_ToInt32(c, &root, argv[0]) || JS_ToInt32(c, &ring, argv[1])) return JS_FALSE;
    return JS_NewBool(c, handscur_set(root, ring) == 0);
}

static const JSCFunctionListEntry funcs[] = {
    JS_CFUNC_DEF("motion", 2, f_motion),
    JS_CFUNC_DEF("cursor", 2, f_cursor),
    JS_CFUNC_DEF("serve", 2, f_serve),
    JS_CFUNC_DEF("answer", 2, f_answer),
    JS_CFUNC_DEF("stop", 0, f_stop),
    JS_CFUNC_DEF("resume", 0, f_resume),
    JS_CFUNC_DEF("grant", 0, f_grant),
    JS_CFUNC_DEF("renew", 0, f_renew),
    JS_CFUNC_DEF("hideCursor", 0, f_hide_cursor),
    JS_CFUNC_DEF("revoke", 0, f_revoke),
    JS_CFUNC_DEF("turnPicture", 0, f_turn_picture),
    JS_CFUNC_DEF("status", 0, f_status),
    JS_CFUNC_DEF("injecting", 0, f_injecting),
};

void js_hands_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_SetPropertyStr(c, lord, "hands", o);
}
