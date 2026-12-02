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
 *   lord.hands.levels(other, claude, lumo)  Settings → AI → Hands: the person's ceiling for each kind of agent
 *                                  ('readonly', 'safe', 'approve', 'full'). Under an agent's input only a change that
 *                                  raises none (hands_native_guard "hands.levels" refuses it before, by name, too)
 *   lord.hands.approve(id, yes)    the approval prompt's answer (level approve): the person's only, refused like resume
 *   lord.hands.log()               the action log's last lines (hands/handslog.h), oldest first: the person's only
 *   lord.hands.agentOpen()         the agent whose input came last is at level `full` (sdk/focus.js)
 *   lord.hands.appEvent(app, kind, detail)  something that happened in one of the desktop's own apps, for Hands' events bus
 *                                  (hands/handsapp.h): only an app, a kind and a detail of the closed table (numbers and
 *                                  closed words); 0 recorded, 1 Hands isn't recording, -1 refused, -2 too many. Not
 *                                  refused to an agent's input: it gives nothing and changes nothing
 *   lord.hands.event(kind, detail, app, win)  one of the desktop's events for the agents' Events call (step 4; hands.h
 *                                  "events"): kind a word of the desktop's closed vocabulary, detail closed words and
 *                                  numbers, app and win ids. Never a title or any text: the alphabets refuse it.
 *                                  0 recorded, 1 Hands is off, -1 refused
 *
 * lord-server calls the shell back through __lordHands(op, json) (the tree, refs, windows, opening; sdk/hands.jsx) and
 * tells it of changes through __lordHandsEvent(json). */
#include "js_hands.h"
#include "../hands/hands.h"
#include "../hands/handscur.h"
#include "../hands/handslog.h"
#include "../hands/handsapp.h"
#include "../fsops.h"

#include <stdlib.h>
#include <time.h>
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

static JSValue f_levels(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int v[3] = { 0, 0, 0 };
    for (int i = 0; i < 3 && i < argc; i++) {
        const char *s = JS_IsString(argv[i]) ? JS_ToCString(c, argv[i]) : NULL;
        v[i] = s ? hands_level_of(s) : 0;
        if (s) JS_FreeCString(c, s);
        if (!v[i]) v[i] = HANDS_L_APPROVE;
    }
    /* a raise is the person's own (the page is out of every agent's reach): under an agent's input only lower or the same */
    if (hands_delivering() || hands_agent_owns_input())
        for (int i = 0; i < 3; i++) if (v[i] > hands_level_ceiling(i)) return js_throw_code(c, "hands.refused", NULL);
    /* the shell calls this at every start: the action log's folder is closed to lord.fs from then on, wherever it really is */
    handslog_ensure(fsops_home());
    fsops_protect_hands(handslog_dir_real());
    hands_levels(v[HANDS_K_OTHER], v[HANDS_K_CLAUDE], v[HANDS_K_LUMO]);
    return JS_UNDEFINED;
}

static JSValue f_approve(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t id = 0;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    if (argc < 2 || JS_ToInt32(c, &id, argv[0])) return JS_FALSE;
    return JS_NewBool(c, hands_approve_answer(id, JS_ToBool(c, argv[1]) > 0) == 0);
}

static JSValue f_log(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    JSValue a = JS_NewArray(c);
    handslog_ensure(fsops_home());
    fsops_protect_hands(handslog_dir_real());
    char *txt = handslog_tail(400, 96 * 1024);
    uint32_t n = 0;
    for (char *s = txt; s && *s;) {
        char *e = strchr(s, '\n');
        size_t len = e ? (size_t)(e - s) : strlen(s);
        if (len) JS_SetPropertyUint32(c, a, n++, JS_NewStringLen(c, s, len));
        if (!e) break;
        s = e + 1;
    }
    free(txt);
    return a;
}

static JSValue f_event(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *v[4] = { NULL, NULL, NULL, NULL };
    for (int i = 0; i < 4 && i < argc; i++) if (JS_IsString(argv[i])) v[i] = JS_ToCString(c, argv[i]);
    int r = v[0] ? hands_desktop_event(v[0], v[1], v[2], v[3]) : -1;
    for (int i = 0; i < 4; i++) if (v[i]) JS_FreeCString(c, v[i]);
    return JS_NewInt32(c, r);
}

static JSValue f_agent_open(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewBool(c, hands_agent_open());
}

static JSValue f_app_event(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *v[3] = { NULL, NULL, NULL };
    for (int i = 0; i < 3 && i < argc; i++) if (JS_IsString(argv[i])) v[i] = JS_ToCString(c, argv[i]);
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    int r = v[0] && v[1] ? handsapp_emit(HANDSAPP_SHELL, v[0], v[1], v[2], hands_delivering() || hands_agent_owns_input(), (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6) : HANDSAPP_REFUSED;
    for (int i = 0; i < 3; i++) if (v[i]) JS_FreeCString(c, v[i]);
    return JS_NewInt32(c, r);
}

static const JSCFunctionListEntry funcs[] = {
    JS_CFUNC_DEF("levels", 3, f_levels),
    JS_CFUNC_DEF("approve", 2, f_approve),
    JS_CFUNC_DEF("log", 0, f_log),
    JS_CFUNC_DEF("agentOpen", 0, f_agent_open),
    JS_CFUNC_DEF("event", 4, f_event),
    JS_CFUNC_DEF("motion", 2, f_motion),
    JS_CFUNC_DEF("cursor", 2, f_cursor),
    JS_CFUNC_DEF("appEvent", 3, f_app_event),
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
