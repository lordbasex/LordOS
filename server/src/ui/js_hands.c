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
 *   lord.hands.confirm(on, other, claude, lumo)  (step 3, hands/handsgrant.h) Settings → AI → Hands: the person asks for
 *                                  Hands on or off for good and the ceiling of each kind of agent ('readonly', 'safe',
 *                                  'approve', 'full'). Nothing changes yet: the shell locks the screen and the change is
 *                                  applied when lord-sessiond says the password was verified there. 0 waiting, -1 a bad
 *                                  level, -2 no login screen to confirm on, -3 nothing would change. The person's only
 *                                  (hands_native_guard "hands.confirm", and refused here under an agent's input)
 *   lord.hands.confirmCancel()     forgets the change that waits
 *   status().persist               {on, lockable, levels: {other, claude, lumo}, pending: null | {on, levels, left}}
 *   lord.hands.serve(true) is refused where a login screen can confirm and the grant is off: there Hands is turned on
 *   only by a confirmed change. serve(false) pauses it for this session (as the panic key does); the grant stays.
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
#include "../hands/handsgrant.h"
#include "../admin.h"
#include "../secret/secfield.h"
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
    /* (step 3) where the login screen can confirm a change, serving follows the person's grant: never on without it */
    if (on && !hands_qa_mode() && handsgrant_lockable() && !handsgrant_get()->on) return js_throw_code(c, "hands.refused", NULL);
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

static JSValue levels_obj(JSContext *c, const HandsGrant *g) {
    JSValue l = JS_NewObject(c);
    JS_SetPropertyStr(c, l, "other", JS_NewString(c, hands_level_word(g->level[HANDS_K_OTHER])));
    JS_SetPropertyStr(c, l, "claude", JS_NewString(c, hands_level_word(g->level[HANDS_K_CLAUDE])));
    JS_SetPropertyStr(c, l, "lumo", JS_NewString(c, hands_level_word(g->level[HANDS_K_LUMO])));
    return l;
}

static JSValue f_status(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    /* the shell asks this at every start: the folder of the action log, the grant and the token is closed to lord.fs
     * from then on, wherever it really is (a link on its way out of the home) */
    handslog_ensure(fsops_home());
    fsops_protect_hands(handslog_dir_real());
    const HandsGrant *g = handsgrant_get();     /* loads it (and tells hands.c its ceilings) before the status is built */
    char *j = hands_status_json();
    JSValue v = j ? JS_ParseJSON(c, j, strlen(j), "<hands>") : JS_NULL;
    free(j);
    if (JS_IsObject(v) && !hands_qa_mode()) {
        JSValue p = JS_NewObject(c);
        JS_SetPropertyStr(c, p, "on", JS_NewBool(c, g->on && handsgrant_lockable()));
        /* the account has no password: the grant on disk isn't in force; the page may still turn it off (stored) */
        JS_SetPropertyStr(c, p, "nopassword", JS_NewBool(c, js_hands_no_password()));
        JS_SetPropertyStr(c, p, "stored", JS_NewBool(c, g->on));
        JS_SetPropertyStr(c, p, "lockable", JS_NewBool(c, handsgrant_lockable()));
        JS_SetPropertyStr(c, p, "levels", levels_obj(c, g));
        HandsGrant w;
        int left = 0;
        if (handsgrant_pending(&w, &left)) {
            JSValue q = JS_NewObject(c);
            JS_SetPropertyStr(c, q, "on", JS_NewBool(c, w.on));
            JS_SetPropertyStr(c, q, "levels", levels_obj(c, &w));
            JS_SetPropertyStr(c, q, "left", JS_NewInt32(c, left));
            JS_SetPropertyStr(c, p, "pending", q);
        } else JS_SetPropertyStr(c, p, "pending", JS_NULL);
        JS_SetPropertyStr(c, v, "persist", p);
    }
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

/* (step 3) the person asks for a change of the grant; lord-sessiond's verified password applies it (handsgrant.h) */
/* (step 3, the maintainer's option B of 2026-12-02) the in-place password prompt's answer. The person typed their login
 * password in LordOS's own prompt (system band, protected, handsDeny 'never'); it goes straight to the root helper's
 * closed action user-verify (admin.c: the socket's argument, never argv or the environment; only yes or no comes back;
 * the limit on guessing is root's). The password never exists in JavaScript: it is typed into a secret field
 * (secret/secfield.h), a locked page of lord-server's own, and wiped there once it is on its way. One attempt at a time, and a yes applies only the change it was typed for: while an answer is awaited
 * no other change can be asked for or the waiting one forgotten (verify_gen: the change's number, given back to
 * handsgrant_verified). */
static int verify_id, probe_id, probed, no_password;
static unsigned verify_gen;
int js_hands_no_password(void) { return no_password; }

/* is there a password to confirm with? user-verify with no argument: never a yes, no attempt counted (users_admin.c) */
void js_hands_probe_password(void) {
    if (probed || hands_qa_mode() || admin_fd() < 0) return;
    probed = 1;
    int id = admin_send("user-verify", "", 0);
    if (id > 0) probe_id = id;
}

static JSValue f_confirm(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    if (hands_qa_mode() || argc < 4) return JS_NewInt32(c, -2);
    if (verify_id > 0) return JS_NewInt32(c, -5);       /* a password is being checked for the change shown: not now */
    HandsGrant w = { JS_ToBool(c, argv[0]) > 0, { 0, 0, 0 } };
    static const int at[3] = { HANDS_K_OTHER, HANDS_K_CLAUDE, HANDS_K_LUMO };
    for (int i = 0; i < 3; i++) {
        const char *s = JS_IsString(argv[1 + i]) ? JS_ToCString(c, argv[1 + i]) : NULL;
        w.level[at[i]] = s ? hands_level_of(s) : 0;
        if (s) JS_FreeCString(c, s);
    }
    /* an account with no password has nothing to confirm with: the stored grant may only be turned off or lowered
     * there, at once (handsgrant_lower refuses a raise or turning it on). 1 applied */
    if (no_password) { int r = handsgrant_lower(&w); return JS_NewInt32(c, r == 1 ? 1 : r == 0 ? -3 : -2); }
    return JS_NewInt32(c, handsgrant_ask(&w));
}

/* lord.hands.confirmPassword(handle): the handle of the secret field the person typed their password into
 * (lord.secret.open, secret/secfield.h): its text never was in JavaScript. It is consumed here, once: handed to the
 * root helper's user-verify and wiped, whatever the helper answers; the handle is dead afterwards. */
static void verify_send(const char *text, size_t bytes, void *ctx) {
    int *id = ctx;
    *id = bytes > 0 && bytes <= 256 && !memchr(text, 0, bytes) ? admin_send("user-verify", text, bytes) : -1;
}
static JSValue f_confirm_password(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    int32_t h = 0;
    if (argc < 1 || JS_ToInt32(c, &h, argv[0]) || h <= 0) return JS_FALSE;
    if (hands_qa_mode() || verify_id > 0 || !handsgrant_gen()) { secfield_close(h); return JS_FALSE; }  /* nothing to confirm: wiped all the same */
    int id = -1;
    secfield_take(h, verify_send, &id);         /* the field is wiped and closed when this returns */
    if (id > 0) { verify_id = id; verify_gen = handsgrant_gen(); }
    return JS_NewBool(c, id > 0);
}

int js_hands_admin_reply(int id, const char *kind, const char *text) {
    if (probe_id > 0 && id == probe_id) {
        if (!strcmp(kind, "LOG")) return 1;
        probe_id = 0;
        /* the account has no password (removed or locked since the grant was turned on, or never set): the grant on disk
         * is not in force in this session, and nothing can be confirmed */
        if (!strcmp(kind, "ERR") && !strncmp(text, "users.noPassword", 16) && !no_password) {
            no_password = 1;
            handsgrant_cancel();
            handsgrant_refresh();
            js_hands_event("{\"t\":\"grant\",\"on\":false}");
        }
        return 1;
    }
    if (verify_id <= 0 || id != verify_id) return 0;
    if (!strcmp(kind, "LOG")) return 1;
    verify_id = 0;
    unsigned gen = verify_gen;
    verify_gen = 0;
    const char *word = "failed";
    long secs = 0;
    if (!strcmp(kind, "OK")) word = handsgrant_verified(gen) == 1 ? "ok" : "failed";
    else if (!strncmp(text, "users.wrongPassword", 19)) word = "wrong";
    else if (!strncmp(text, "users.verifyLocked", 18)) {
        word = "locked";
        const char *s = strstr(text, "seconds=");
        if (s) secs = strtol(s + 8, NULL, 10);
        if (secs < 0 || secs > 3600) secs = 0;
    } else if (!strncmp(text, "users.noPassword", 16)) {
        /* nothing to confirm with: the change is forgotten and this session's Hands is the session's alone */
        word = "nopassword";
        no_password = 1;
        handsgrant_cancel();
        handsgrant_refresh();
    } else if (!strncmp(text, "users.rescueBusy", 16)) word = "busy";
    char j[96];
    snprintf(j, sizeof j, "{\"t\":\"confirm\",\"result\":\"%s\",\"seconds\":%ld}", word, secs);
    js_hands_event(j);
    return 1;
}

/* (step 3) "Turn back on" after a Stop: the token is taken again. The person's only */
static JSValue f_unhold(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    return JS_NewBool(c, hands_unhold() == 0);
}

static JSValue f_confirm_cancel(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)c; (void)t; (void)argc; (void)argv;
    /* while a password is being checked, the change it was typed for neither goes away nor is replaced: the answer
     * comes within seconds, and Cancel works again then */
    if (verify_id > 0) return JS_FALSE;
    handsgrant_cancel();
    return JS_TRUE;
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
    JS_CFUNC_DEF("confirm", 4, f_confirm),
    JS_CFUNC_DEF("confirmCancel", 0, f_confirm_cancel),
    JS_CFUNC_DEF("confirmPassword", 1, f_confirm_password),
    JS_CFUNC_DEF("unhold", 0, f_unhold),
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
