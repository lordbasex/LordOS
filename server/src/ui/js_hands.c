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
 *   lord.hands.confirm(on, other, claude, alma)  (step 3, hands/handsgrant.h) Settings → AI → Hands: the person asks for
 *                                  Hands on or off for good and the ceiling of each kind of agent ('readonly', 'safe',
 *                                  'approve', 'full'). Nothing changes yet: the shell locks the screen and the change is
 *                                  applied when lord-sessiond says the password was verified there. 0 waiting, -1 a bad
 *                                  level, -2 no login screen to confirm on, -3 nothing would change. The person's only
 *                                  (hands_native_guard "hands.confirm", and refused here under an agent's input)
 *   lord.hands.confirmCancel()     forgets the change that waits
 *   status().persist               {on, lockable, levels: {other, claude, alma}, pending: null | {on, levels, left}}
 *   lord.hands.serve(true) is refused where a login screen can confirm and the grant is off: there Hands is turned on
 *   only by a confirmed change. serve(false) pauses it for this session (as the panic key does); the grant stays.
 *   lord.hands.approve(id, yes)    the approval prompt's answer (level approve): the person's only, refused like resume
 *   lord.hands.log()               the action log's last lines (hands/handslog.h), oldest first: the person's only
 *   (the audit trail, hands/handsaudit.h, docs/HANDS.md "The audit trail"; all the person's only: refused to an agent's
 *   input by hands_native_guard and here while it is delivered. Read by the Logs app's "Alma - Hands" source and by
 *   Settings → AI → Hands, both handsDeny 'never'. No path, no file name: closed arguments, bounded pages)
 *   lord.hands.auditRead(stream, seg, off, from, to, after)  one page (at most HANDSAUDIT_PAGE bytes) of a stream
 *                                  ('actions', 'reads' or 'control'): {text, seg, off, done}; text is whole JSON lines
 *                                  whose time is within [from, to] ms (0 open) and whose seq is above `after`
 *   lord.hands.auditInfo()         {ready, schema, session, lastSeq, bytes: {actions, reads, control}, seg0: {…} (the
 *                                  current segments' sizes, for a reader that follows them), dropped, inputs, days, mb,
 *                                  limits: {daysMin, daysMax, mbMin, mbMax}}
 *   lord.hands.auditSet(inputs, days, mb)  "Record what agents type", how many days and MiB are kept: true when set;
 *                                  each change leaves a record in the control stream
 *   lord.hands.auditClear()        deletes every action and read record (the control stream stays, with a record of
 *                                  this clearing): how many files went, -1 failed
 *   lord.hands.auditExported(n, format, system)  the person exported n records ('jsonl' or 'csv', with the system's log
 *                                  lines or not): a record in the control stream
 *   lord.hands.auditSentence(result, refusal)  what a failed call told the agent (hands_error_text), for the reader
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
 *   (Alma as a Hands client, approved 2026-12-03; hands/hands.h "Alma", docs/HANDS.md "Alma as a client". The desktop's
 *   own context only; in hands_native_guard and refused here while an agent's input is delivered. No other native
 *   reaches Hands' gate.)
 *   lord.hands.almaAsk(model, order, turns, context)  one question to the model for the person's order (llm/agent.h: the
 *                                  order at most 1,000 characters; turns at most four of { said, data } or { said, got };
 *                                  the system text, the fence around data and the answer's schema are C's; context
 *                                  (2026-12-04) the job's: { lang, apps: [{ id, name }], guide: [line], examples: [four
 *                                  lines], fresh, look }, each checked in C, or the ask is refused). A new order
 *                                  starts Alma's client, only right after the person's own click or key; the same order
 *                                  again goes on. → { ok: true, id } (the job: lord.sentinela.take(id)) or
 *                                  { ok: false, kind } (Hands' closed word, or 'failed' with error: an llm.* code)
 *   lord.hands.almaStep(tool, args, why, order)  one step of that order: tool one of the eight words, args exactly that
 *                                  tool's (strings), why the model's reason (required for click, type, set_value,
 *                                  open_app). order (2026-12-04): given with a look only, it opens the order with that
 *                                  look, under almaAsk's own conditions and with no question counted (hands_alma_begin).
 *                                  Checked again in C and queued: → { ok: true, id }, its answer later in
 *                                  status().alma.result; or { ok: false, kind, word } at once. A write step without the
 *                                  person's mark answers kind 'approval' and status().alma.card says what lord-server
 *                                  would act on
 *   lord.hands.almaApprove(card, yes)  the person's press on that card: true marks it once for the next almaStep with
 *                                  the same tool, arguments and reason; false drops it. The person's only: refused
 *                                  unless their own click or key came last. → true when taken
 *   status().alma                  { use, level, order, steps, max, step, result: null | { id, ok, kind, word, out }, card }
 *
 * lord-server calls the shell back through __lordHands(op, json) (the tree, refs, windows, opening; sdk/hands.jsx) and
 * tells it of changes through __lordHandsEvent(json). */
#include "../wl/droidlayers.h"
#include "js_hands.h"
#include "js_theme.h"
#include "../hands/hands.h"
#include "../hands/handscur.h"
#include "../hands/handsmark.h"
#include "../hands/handslog.h"
#include "../hands/handsaudit.h"
#include "../hands/handsapp.h"
#include "../hands/handsgrant.h"
#include "../admin.h"
#include "../secret/secfield.h"
#include "../fsops.h"
#include "../llm/engine.h"
#include "../sec/json.h"

#include <errno.h>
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

/* a small RGB picture of lord-server's own as { width, height, seq, data: RGBA }, or null */
static JSValue picture_obj(JSContext *c, const uint8_t *rgb, int w, int h, unsigned seq) {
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

static JSValue f_turn_picture(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    int w = 0, h = 0;
    unsigned seq = 0;
    const uint8_t *rgb = hands_turn_picture(&w, &h, &seq);
    return picture_obj(c, rgb, w, h, seq);
}

static JSValue levels_obj(JSContext *c, const HandsGrant *g) {
    JSValue l = JS_NewObject(c);
    JS_SetPropertyStr(c, l, "other", JS_NewString(c, hands_level_word(g->level[HANDS_K_OTHER])));
    JS_SetPropertyStr(c, l, "claude", JS_NewString(c, hands_level_word(g->level[HANDS_K_CLAUDE])));
    JS_SetPropertyStr(c, l, "alma", JS_NewString(c, hands_level_word(g->level[HANDS_K_ALMA])));
    return l;
}

/* "Use Android apps" of a grant: { other, claude } */
static JSValue android_obj(JSContext *c, const HandsGrant *g) {
    JSValue a = JS_NewObject(c);
    JS_SetPropertyStr(c, a, "other", JS_NewBool(c, g->android[HANDS_K_OTHER]));
    JS_SetPropertyStr(c, a, "claude", JS_NewBool(c, g->android[HANDS_K_CLAUDE]));
    return a;
}

/* status().alma.result.out: the answer text of Alma's last step (hands_alma_out), kept out of the events' status */
static void alma_out(JSContext *c, JSValueConst st) {
    JSValue a = JS_GetPropertyStr(c, st, "alma");
    JSValue r = JS_IsObject(a) ? JS_GetPropertyStr(c, a, "result") : JS_UNDEFINED;
    if (JS_IsObject(r)) {
        JSValue idv = JS_GetPropertyStr(c, r, "id");
        int32_t id = 0;
        JS_ToInt32(c, &id, idv);
        JS_FreeValue(c, idv);
        char *o = hands_alma_out(id);
        if (o) { JS_SetPropertyStr(c, r, "out", JS_NewString(c, o)); free(o); }
    }
    JS_FreeValue(c, r);
    JS_FreeValue(c, a);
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
    if (JS_IsObject(v)) alma_out(c, v);
    if (JS_IsObject(v) && !hands_qa_mode()) {
        JSValue p = JS_NewObject(c);
        JS_SetPropertyStr(c, p, "on", JS_NewBool(c, g->on && handsgrant_lockable()));
        /* the account has no password: the grant on disk isn't in force; the page may still turn it off (stored) */
        JS_SetPropertyStr(c, p, "nopassword", JS_NewBool(c, js_hands_no_password()));
        JS_SetPropertyStr(c, p, "stored", JS_NewBool(c, g->on));
        JS_SetPropertyStr(c, p, "lockable", JS_NewBool(c, handsgrant_lockable()));
        JS_SetPropertyStr(c, p, "levels", levels_obj(c, g));
        JS_SetPropertyStr(c, p, "almaUse", JS_NewBool(c, g->alma));
        JS_SetPropertyStr(c, p, "android", android_obj(c, g));
        JSValue l = JS_NewArray(c);
        for (int i = 0; i < g->napps; i++) {
            JSValue a = JS_NewObject(c);
            JS_SetPropertyStr(c, a, "agent", JS_NewString(c, hands_kind_word(g->app[i].kind)));
            JS_SetPropertyStr(c, a, "pkg", JS_NewString(c, g->app[i].pkg));
            JS_SetPropertyStr(c, a, "ask", JS_NewBool(c, g->app[i].ask));
            JS_SetPropertyUint32(c, l, (uint32_t)i, a);
        }
        JS_SetPropertyStr(c, p, "androidApps", l);
        /* the image told which app draws each layer (wl/droidlayers.h): without it no agent acts there, and Settings
         * doesn't offer the switch */
        JS_SetPropertyStr(c, p, "androidTold", JS_NewBool(c, droidlayers_spoken()));
        HandsGrant w;
        int left = 0;
        if (handsgrant_pending(&w, &left)) {
            JSValue q = JS_NewObject(c);
            JS_SetPropertyStr(c, q, "on", JS_NewBool(c, w.on));
            JS_SetPropertyStr(c, q, "levels", levels_obj(c, &w));
            JS_SetPropertyStr(c, q, "almaUse", JS_NewBool(c, w.alma));
            JS_SetPropertyStr(c, q, "android", android_obj(c, &w));
            JS_SetPropertyStr(c, q, "left", JS_NewInt32(c, left));
            JS_SetPropertyStr(c, p, "pending", q);
        } else JS_SetPropertyStr(c, p, "pending", JS_NULL);
        JS_SetPropertyStr(c, v, "persist", p);
    }
    return v;
}

/* lord.hands.refuseInput(word): what the agent's event being delivered set off was refused by the shell (a person-only
 * app a launcher's tile, the Dock or an icon would open: sdk/windows.js agentLaunchRefused), so the agent's call answers
 * that refusal and its reason, as open_app's does. Closed words: "person-only" or "hidden-from-agent". Only refuses (and
 * only during the agent's own delivery, hands.c): any code calling it can't open or allow anything. */
static JSValue f_refuse_input(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *w = argc >= 1 && JS_IsString(argv[0]) ? JS_ToCString(c, argv[0]) : NULL;
    int why = !w ? HANDS_WHY_DENIED_NODE : !strcmp(w, "person-only") ? HANDS_WHY_NEVER : HANDS_WHY_DENIED_NODE;
    if (w) JS_FreeCString(c, w);
    hands_refuse_delivery(why);
    return JS_UNDEFINED;
}

static JSValue f_injecting(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)c; (void)t; (void)argc; (void)argv;
    return JS_NewBool(c, hands_injecting());
}

/* lord.hands.textField(id): the box of the text field that has the keys now, 0 for none (sdk/components.jsx setFocus,
 * at every change of the text focus). The one thing here that gives (handsmark.h hands_popup_why): so a call with a
 * community theme's code on the stack (its takeTextFocus through the SDK) only ever clears, and is never refused. */
static JSValue f_text_field(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t id = 0;
    const Node *n = argc > 0 && JS_IsNumber(argv[0]) && !JS_ToInt32(c, &id, argv[0]) && id > 0 ? node_get(id) : NULL;
    /* only what a field's box can be: a plain box that takes the pointer, inside a surface. Never the root, a layer or
     * a surface itself (a child of a layer), nor a text or a picture: anything else clears, as 0 does */
    if (n && !hands_field_node_ok(n, ui.root)) n = NULL;
    hands_field_set(jst_on_stack(c) ? NULL : n);
    return JS_UNDEFINED;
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
    /* (2026-12-03) the fifth argument is "Let Alma use this computer"; without it the switch stays as it is */
    HandsGrant w;
    memset(&w, 0, sizeof w);
    w.on = JS_ToBool(c, argv[0]) > 0;
    w.alma = argc > 4 ? JS_ToBool(c, argv[4]) > 0 : handsgrant_get()->alma;
    /* (2026-12-25) the sixth and the seventh: "Use Android apps" for other programs and for Claude Code */
    w.android[HANDS_K_OTHER] = argc > 6 ? JS_ToBool(c, argv[5]) > 0 : handsgrant_get()->android[HANDS_K_OTHER];
    w.android[HANDS_K_CLAUDE] = argc > 6 ? JS_ToBool(c, argv[6]) > 0 : handsgrant_get()->android[HANDS_K_CLAUDE];
    static const int at[3] = { HANDS_K_OTHER, HANDS_K_CLAUDE, HANDS_K_ALMA };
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

/* lord.hands.approveApp(id, 'no' | 'open' | 'always', ask): the person's answer to "Let <agent> use <app>?" */
static JSValue f_approve_app(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t id = 0;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    if (argc < 3 || JS_ToInt32(c, &id, argv[0]) || !JS_IsString(argv[1])) return JS_FALSE;
    const char *h = JS_ToCString(c, argv[1]);
    int how = !h ? -1 : !strcmp(h, "no") ? HANDS_DA_NO : !strcmp(h, "open") ? HANDS_DA_OPEN : !strcmp(h, "always") ? HANDS_DA_ALWAYS : -1;
    if (h) JS_FreeCString(c, h);
    /* anything but an exact false asks before each click */
    return JS_NewBool(c, how >= 0 && hands_approve_app(id, how, !(JS_IsBool(argv[2]) && JS_ToBool(c, argv[2]) == 0)) == 0);
}
/* lord.hands.androidForget('claude' | 'other', package): an "Always for this app" taken back */
static JSValue f_android_forget(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    if (argc < 2 || !JS_IsString(argv[0]) || !JS_IsString(argv[1])) return JS_FALSE;
    const char *k = JS_ToCString(c, argv[0]), *p = JS_ToCString(c, argv[1]);
    int kind = !k ? -1 : !strcmp(k, "claude") ? HANDS_K_CLAUDE : !strcmp(k, "other") ? HANDS_K_OTHER : -1;
    int r = kind >= 0 && p ? handsgrant_app_drop(kind, p) : -1;
    if (k) JS_FreeCString(c, k);
    if (p) JS_FreeCString(c, p);
    return JS_NewBool(c, r == 0);
}
static JSValue f_approve_picture(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    int w = 0, h = 0;
    unsigned seq = 0;
    const uint8_t *rgb = hands_approve_picture(&w, &h, &seq);
    return picture_obj(c, rgb, w, h, seq);
}

/* ---- Alma as a Hands client (hands/hands.h "Alma") ---- */

static int alma_job;                /* the model job of the order being served, 0 none */
int js_hands_alma_busy(void) { return alma_job > 0 && llm_running(alma_job); }
void js_hands_alma_took(int id, const char *json) {
    if (id <= 0 || id != alma_job || !json) return;
    JDoc d;
    if (json_parse(json, strlen(json), &d, NULL, 0)) return;
    const char *content = json_bool(d.root, "ok", 0) ? json_str(d.root, "content") : NULL;
    if (content && llm_agent_asks(content)) hands_alma_asked();
    json_free(&d);
}

static JSValue alma_no(JSContext *c, int rc, int why, const char *error) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "ok", JS_FALSE);
    JS_SetPropertyStr(c, o, "kind", JS_NewString(c, rc ? hands_refusal_kind(rc, why) : "failed"));
    JS_SetPropertyStr(c, o, "word", JS_NewString(c, rc == HANDS_E_REFUSED ? hands_why_word(why) : rc ? hands_result_word(rc) : "failed"));
    if (error) JS_SetPropertyStr(c, o, "error", JS_NewString(c, error));
    return o;
}
static JSValue alma_yes(JSContext *c, int id) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "ok", JS_TRUE);
    JS_SetPropertyStr(c, o, "id", JS_NewInt32(c, id));
    return o;
}
/* a primitive string of at most max bytes with no NUL inside (malloc'd), or NULL */
static char *alma_str(JSContext *c, JSValueConst v, size_t max) {
    if (!JS_IsString(v)) return NULL;
    size_t n = 0;
    const char *s = JS_ToCStringLen(c, &n, v);
    char *o = s && n <= max && strlen(s) == n ? strdup(s) : NULL;
    if (s) JS_FreeCString(c, s);
    return o;
}

static JSValue f_alma_ask(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (hands_delivering()) return js_throw_code(c, "hands.refused", NULL);
    if (argc < 3 || !JS_IsArray(c, argv[2])) return alma_no(c, HANDS_E_ARGS, 0, NULL);
    char *model = alma_str(c, argv[0], 48), *order = alma_str(c, argv[1], LLM_AGENT_ORDER_BYTES);
    char *said[LLM_AGENT_TURNS] = { 0 }, *got[LLM_AGENT_TURNS] = { 0 }, *data[LLM_AGENT_TURNS] = { 0 };
    LlmTurn turns[LLM_AGENT_TURNS];
    int n = 0, bad = !model || !order;
    JSValue lv = JS_GetPropertyStr(c, argv[2], "length");
    int32_t len = 0;
    JS_ToInt32(c, &len, lv);
    JS_FreeValue(c, lv);
    if (len < 0 || len > LLM_AGENT_TURNS) bad = 1;
    for (; !bad && n < len; n++) {
        JSValue e = JS_GetPropertyUint32(c, argv[2], (uint32_t)n);
        JSValue vs = JS_GetPropertyStr(c, e, "said"), vg = JS_GetPropertyStr(c, e, "got"), vd = JS_GetPropertyStr(c, e, "data");
        said[n] = alma_str(c, vs, LLM_AGENT_SAID_MAX);
        if (JS_IsString(vd)) data[n] = alma_str(c, vd, LLM_AGENT_DATA_BYTES);
        else got[n] = alma_str(c, vg, 64);
        if (!said[n] || (!data[n] && !got[n])) bad = 1;
        turns[n].said = said[n]; turns[n].got = got[n]; turns[n].data = data[n];
        JS_FreeValue(c, vs); JS_FreeValue(c, vg); JS_FreeValue(c, vd); JS_FreeValue(c, e);
        if (bad) { n++; break; }
    }
    /* (2026-12-04) the fourth argument, the job's context (llm/agent.h LlmAgentCtx): { lang, apps: [{ id, name }],
     * guide: [line], fresh, look, examples: [four lines] }. Every value is a plain string checked again by llm_agent_body; anything else refuses the ask. */
    static char *aid[LLM_AGENT_APPS], *aname[LLM_AGENT_APPS], *gline[LLM_AGENT_GUIDE], *exs[LLM_AGENT_EX];
    LlmAgentApp apps[LLM_AGENT_APPS];
    char *lang = NULL;
    LlmAgentCtx ctx = { 0 };
    int with = argc > 3 && JS_IsObject(argv[3]);
    if (with && !bad) {
        JSValue vl = JS_GetPropertyStr(c, argv[3], "lang"), va = JS_GetPropertyStr(c, argv[3], "apps"), vg = JS_GetPropertyStr(c, argv[3], "guide");
        if (JS_IsString(vl)) { lang = alma_str(c, vl, 12); if (!lang) bad = 1; }
        for (int pass = 0; pass < 2 && !bad; pass++) {
            JSValueConst arr = pass ? vg : va;
            if (JS_IsUndefined(arr) || JS_IsNull(arr)) continue;
            int32_t k = 0, max = pass ? LLM_AGENT_GUIDE : LLM_AGENT_APPS;
            JSValue kl = JS_IsArray(c, arr) ? JS_GetPropertyStr(c, arr, "length") : JS_UNDEFINED;
            if (JS_IsUndefined(kl) || JS_ToInt32(c, &k, kl) || k < 0 || k > max) bad = 1;
            JS_FreeValue(c, kl);
            for (int32_t i = 0; !bad && i < k; i++) {
                JSValue e = JS_GetPropertyUint32(c, arr, (uint32_t)i);
                if (pass) { gline[i] = alma_str(c, e, LLM_AGENT_GUIDE_LINE); if (!gline[i]) bad = 1; else ctx.nguide = i + 1; }
                else {
                    JSValue vi = JS_GetPropertyStr(c, e, "id"), vn = JS_GetPropertyStr(c, e, "name");
                    aid[i] = alma_str(c, vi, 64);
                    aname[i] = alma_str(c, vn, LLM_AGENT_APP_NAME);
                    JS_FreeValue(c, vi); JS_FreeValue(c, vn);
                    if (!aid[i] || !aname[i]) bad = 1; else { apps[i].id = aid[i]; apps[i].name = aname[i]; ctx.napps = i + 1; }
                }
                JS_FreeValue(c, e);
            }
        }
        JS_FreeValue(c, vl); JS_FreeValue(c, va); JS_FreeValue(c, vg);
        JSValue ve = JS_GetPropertyStr(c, argv[3], "examples");
        if (JS_IsArray(c, ve)) {
            for (int i = 0; i < LLM_AGENT_EX && !bad; i++) {
                JSValue e = JS_GetPropertyUint32(c, ve, (uint32_t)i);
                if (JS_IsString(e)) { exs[i] = alma_str(c, e, LLM_AGENT_EX_LINE); if (!exs[i]) bad = 1; else ctx.ex[i] = exs[i]; }
                else if (!JS_IsUndefined(e) && !JS_IsNull(e)) bad = 1;
                JS_FreeValue(c, e);
            }
        } else if (!JS_IsUndefined(ve) && !JS_IsNull(ve)) bad = 1;
        JS_FreeValue(c, ve);
        JSValue vf = JS_GetPropertyStr(c, argv[3], "fresh");
        ctx.fresh = JS_IsBool(vf) && JS_ToBool(c, vf) > 0;
        JS_FreeValue(c, vf);
        vf = JS_GetPropertyStr(c, argv[3], "look");
        ctx.look = JS_IsBool(vf) && JS_ToBool(c, vf) > 0;
        JS_FreeValue(c, vf);
        ctx.lang = lang; ctx.apps = apps; ctx.guide = (const char *const *)gline;
    }
    JSValue out;
    int why = 0, rc = bad ? HANDS_E_ARGS : hands_alma_order(order, strlen(order), &why);
    if (rc) out = alma_no(c, rc, why, NULL);
    else {
        /* the acting tools are offered to the model only when Alma's level lets it act at all */
        int lvl = hands_level_ceiling(HANDS_K_ALMA);
        int id = llm_submit_agent(model, order, turns, n, lvl >= HANDS_L_SAFE, with ? &ctx : NULL);
        if (id < 0) out = alma_no(c, 0, 0, errno == EBUSY ? "llm.busy" : "sys.badArgument");
        else { alma_job = id; out = alma_yes(c, id); }
    }
    for (int i = 0; i < LLM_AGENT_TURNS; i++) { free(said[i]); free(got[i]); free(data[i]); }
    for (int i = 0; i < LLM_AGENT_APPS; i++) { free(aid[i]); free(aname[i]); aid[i] = aname[i] = NULL; }
    for (int i = 0; i < LLM_AGENT_GUIDE; i++) { free(gline[i]); gline[i] = NULL; }
    for (int i = 0; i < LLM_AGENT_EX; i++) { free(exs[i]); exs[i] = NULL; }
    free(lang);
    free(model);
    free(order);
    return out;
}

static JSValue f_alma_step(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (hands_delivering()) return js_throw_code(c, "hands.refused", NULL);
    if (argc < 2 || !JS_IsString(argv[0])) return alma_no(c, HANDS_E_ARGS, 0, NULL);
    char *tool = alma_str(c, argv[0], 16), *why = argc > 2 && JS_IsString(argv[2]) ? alma_str(c, argv[2], HANDS_WHY_TEXT_MAX) : NULL;
    char *keys[3] = { 0 }, *vals[3] = { 0 };
    int n = 0, bad = !tool || (argc > 2 && JS_IsString(argv[2]) && !why);
    /* the arguments: an object's own keys, each a string; one too many, or anything that is not a string, is refused */
    if (JS_IsObject(argv[1]) && !JS_IsArray(c, argv[1])) {
        JSPropertyEnum *tab = NULL;
        uint32_t cnt = 0;
        if (JS_GetOwnPropertyNames(c, &tab, &cnt, argv[1], JS_GPN_STRING_MASK | JS_GPN_SYMBOL_MASK)) bad = 1;
        else {
            if (cnt > 2) bad = 1;
            for (uint32_t i = 0; !bad && i < cnt; i++) {
                JSValue kv = JS_AtomToString(c, tab[i].atom), vv = JS_GetProperty(c, argv[1], tab[i].atom);
                keys[n] = alma_str(c, kv, 16);
                vals[n] = alma_str(c, vv, HANDS_ALMA_LINE);
                if (!keys[n] || !vals[n]) bad = 1;
                n++;
                JS_FreeValue(c, kv);
                JS_FreeValue(c, vv);
            }
            for (uint32_t i = 0; i < cnt; i++) JS_FreeAtom(c, tab[i].atom);
            js_free(c, tab);
        }
    } else if (!JS_IsUndefined(argv[1]) && !JS_IsNull(argv[1])) bad = 1;
    /* (2026-12-04) the fourth argument, the order's text: given with a look, it opens the order (hands_alma_begin: the
     * person's own fresh input, as almaAsk's) so the loop can look before it asks the model anything. Never with an act. */
    char *order = argc > 3 && JS_IsString(argv[3]) ? alma_str(c, argv[3], LLM_AGENT_ORDER_BYTES) : NULL;
    if (argc > 3 && !JS_IsUndefined(argv[3]) && !JS_IsNull(argv[3]) && !order) bad = 1;
    HandsAlmaStep s;
    JSValue out;
    if (bad || hands_alma_parse(tool, (const char *const *)keys, (const char *const *)vals, n, why, &s)) out = alma_no(c, HANDS_E_ARGS, 0, NULL);
    else {
        int id = 0, w = 0, rc = HANDS_OK;
        if (order) rc = hands_call_risk(hands_alma_tool_call(s.tool)) == HANDS_R_READ ? hands_alma_begin(order, strlen(order), &w) : HANDS_E_ARGS;
        if (!rc) rc = hands_alma_step(&s, &id, &w);
        out = rc ? alma_no(c, rc, w, NULL) : alma_yes(c, id);
    }
    for (int i = 0; i < 3; i++) { free(keys[i]); free(vals[i]); }
    free(tool);
    free(why);
    free(order);
    return out;
}

static JSValue f_alma_approve(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t id = 0;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    if (argc < 1 || JS_ToInt32(c, &id, argv[0])) return JS_FALSE;
    return JS_NewBool(c, hands_alma_approve(id, argc < 2 || JS_ToBool(c, argv[1]) > 0) == 0);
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

/* ---- the audit trail (hands/handsaudit.h) ---- */

void js_hands_audit_ready(void) {
    handslog_ensure(fsops_home());
    fsops_protect_hands(handslog_dir_real());
    if (handsaudit_ready() || !handslog_dir_real()[0]) return;
    handsaudit_open(handslog_dir_real(), NULL);
    hands_audit_inputs(handsaudit_conf()->inputs);
    static int at_exit;
    if (!at_exit) { at_exit = 1; atexit(handsaudit_flush); }
}

static int audit_stream(JSContext *c, JSValueConst v) {
    const char *s = JS_IsString(v) ? JS_ToCString(c, v) : NULL;
    int r = !s ? -1 : !strcmp(s, "actions") ? HANDSAUDIT_ACTS : !strcmp(s, "reads") ? HANDSAUDIT_READS : !strcmp(s, "control") ? HANDSAUDIT_CONTROL : -1;
    if (s) JS_FreeCString(c, s);
    return r;
}
static long long audit_num(JSContext *c, JSValueConst v) {
    double d = 0;
    if (JS_ToFloat64(c, &d, v) || !(d >= 0) || d > 9e15) return 0;
    return (long long)d;
}

static JSValue f_audit_read(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (hands_delivering()) return js_throw_code(c, "hands.refused", NULL);
    js_hands_audit_ready();
    int st = argc > 0 ? audit_stream(c, argv[0]) : -1;
    if (st < 0) return JS_NULL;
    long long seg = argc > 1 ? audit_num(c, argv[1]) : 0, off = argc > 2 ? audit_num(c, argv[2]) : 0;
    long long from = argc > 3 ? audit_num(c, argv[3]) : 0, to = argc > 4 ? audit_num(c, argv[4]) : 0, after = argc > 5 ? audit_num(c, argv[5]) : 0;
    if (seg > 1024) return JS_NULL;
    int nseg = 0, done = 1;
    long long noff = 0;
    char *txt = handsaudit_read(st, (int)seg, off, from, to, (unsigned long long)after, &nseg, &noff, &done);
    if (!txt) return JS_NULL;
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "text", JS_NewString(c, txt));
    JS_SetPropertyStr(c, o, "seg", JS_NewInt32(c, nseg));
    JS_SetPropertyStr(c, o, "off", JS_NewFloat64(c, (double)noff));
    JS_SetPropertyStr(c, o, "done", JS_NewBool(c, done));
    free(txt);
    return o;
}

static JSValue f_audit_info(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    if (hands_delivering()) return js_throw_code(c, "hands.refused", NULL);
    js_hands_audit_ready();
    HandsAuditInfo i;
    handsaudit_info(&i);
    const HandsAuditConf *cf = handsaudit_conf();
    JSValue o = JS_NewObject(c), b = JS_NewObject(c), l = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "ready", JS_NewBool(c, handsaudit_ready()));
    JS_SetPropertyStr(c, o, "schema", JS_NewInt32(c, HANDSAUDIT_SCHEMA));
    JS_SetPropertyStr(c, o, "session", JS_NewString(c, i.session));
    JS_SetPropertyStr(c, o, "lastSeq", JS_NewFloat64(c, (double)i.last_seq));
    JS_SetPropertyStr(c, b, "actions", JS_NewFloat64(c, (double)i.bytes[HANDSAUDIT_ACTS]));
    JS_SetPropertyStr(c, b, "reads", JS_NewFloat64(c, (double)i.bytes[HANDSAUDIT_READS]));
    JS_SetPropertyStr(c, b, "control", JS_NewFloat64(c, (double)i.bytes[HANDSAUDIT_CONTROL]));
    JS_SetPropertyStr(c, o, "bytes", b);
    {
        JSValue z = JS_NewObject(c);
        JS_SetPropertyStr(c, z, "actions", JS_NewFloat64(c, (double)i.seg0[HANDSAUDIT_ACTS]));
        JS_SetPropertyStr(c, z, "reads", JS_NewFloat64(c, (double)i.seg0[HANDSAUDIT_READS]));
        JS_SetPropertyStr(c, z, "control", JS_NewFloat64(c, (double)i.seg0[HANDSAUDIT_CONTROL]));
        JS_SetPropertyStr(c, o, "seg0", z);
    }
    JS_SetPropertyStr(c, o, "dropped", JS_NewFloat64(c, (double)i.dropped));
    JS_SetPropertyStr(c, o, "inputs", JS_NewBool(c, cf->inputs));
    JS_SetPropertyStr(c, o, "days", JS_NewInt32(c, cf->days));
    JS_SetPropertyStr(c, o, "mb", JS_NewInt32(c, cf->mb));
    JS_SetPropertyStr(c, l, "daysMin", JS_NewInt32(c, HANDSAUDIT_DAYS_MIN));
    JS_SetPropertyStr(c, l, "daysMax", JS_NewInt32(c, HANDSAUDIT_DAYS_MAX));
    JS_SetPropertyStr(c, l, "mbMin", JS_NewInt32(c, HANDSAUDIT_MB_MIN));
    JS_SetPropertyStr(c, l, "mbMax", JS_NewInt32(c, HANDSAUDIT_MB_MAX));
    JS_SetPropertyStr(c, o, "limits", l);
    return o;
}

static JSValue f_audit_set(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    js_hands_audit_ready();
    if (argc < 3 || !handsaudit_ready()) return JS_FALSE;
    HandsAuditConf was = *handsaudit_conf(), n = was;
    int32_t days = 0, mb = 0;
    if (JS_ToInt32(c, &days, argv[1]) || JS_ToInt32(c, &mb, argv[2])) return JS_FALSE;
    n.inputs = JS_ToBool(c, argv[0]) > 0;
    n.days = days;
    n.mb = mb;
    if (n.inputs == was.inputs && n.days == was.days && n.mb == was.mb) return JS_TRUE;
    /* turning the recording of typed text on is written before it takes effect, turning it off after: the record of
     * the change is in the trail either way, and it never holds a text itself */
    if (handsaudit_set(&n)) return JS_FALSE;
    hands_audit_inputs(n.inputs);
    char d[64];
    if (n.inputs != was.inputs) hands_audit_trail("record-input", n.inputs ? "on" : "off");
    if (n.days != was.days) { snprintf(d, sizeof d, "days=%d was=%d", n.days, was.days); hands_audit_trail("retention", d); }
    if (n.mb != was.mb) { snprintf(d, sizeof d, "mb=%d was=%d", n.mb, was.mb); hands_audit_trail("size", d); }
    return JS_TRUE;
}

static JSValue f_audit_clear(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    js_hands_audit_ready();
    HandsAuditInfo i;
    handsaudit_info(&i);
    int n = handsaudit_clear();
    char d[96];
    snprintf(d, sizeof d, "files=%d bytes=%llu", n, i.bytes[HANDSAUDIT_ACTS] + i.bytes[HANDSAUDIT_READS]);
    if (n >= 0) hands_audit_trail("clear", d);
    return JS_NewInt32(c, n);
}

static JSValue f_audit_exported(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    js_hands_audit_ready();
    long long n = argc > 0 ? audit_num(c, argv[0]) : 0;
    const char *f = argc > 1 && JS_IsString(argv[1]) ? JS_ToCString(c, argv[1]) : NULL;
    char d[96];
    snprintf(d, sizeof d, "records=%lld format=%s system=%d typed=%d", n, f && !strcmp(f, "csv") ? "csv" : "jsonl",
             argc > 2 && JS_ToBool(c, argv[2]) > 0, handsaudit_conf()->inputs);
    if (f) JS_FreeCString(c, f);
    hands_audit_trail("export", d);
    return JS_UNDEFINED;
}

static JSValue f_audit_sentence(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *res = argc > 0 && JS_IsString(argv[0]) ? JS_ToCString(c, argv[0]) : NULL;
    const char *why = argc > 1 && JS_IsString(argv[1]) ? JS_ToCString(c, argv[1]) : NULL;
    char buf[1200] = "";
    int rc = 0;
    /* the result's word back to its code (hands_result_word), then the sentence lordos-mcp says for it */
    for (int r = HANDS_E_TURN; res && r < 0; r++) if (r != HANDS_E_PENDING && !strcmp(res, hands_result_word(r))) rc = r;
    if (rc) hands_error_text(hands_err_name(rc), why && hands_why_of(why) ? why : "", buf, sizeof buf);
    if (res) JS_FreeCString(c, res);
    if (why) JS_FreeCString(c, why);
    return JS_NewString(c, buf);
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
    JS_CFUNC_DEF("approveApp", 3, f_approve_app),
    JS_CFUNC_DEF("approvePicture", 0, f_approve_picture),
    JS_CFUNC_DEF("androidForget", 2, f_android_forget),
    JS_CFUNC_DEF("almaAsk", 4, f_alma_ask),
    JS_CFUNC_DEF("almaStep", 4, f_alma_step),
    JS_CFUNC_DEF("almaApprove", 2, f_alma_approve),
    JS_CFUNC_DEF("log", 0, f_log),
    JS_CFUNC_DEF("auditRead", 6, f_audit_read),
    JS_CFUNC_DEF("auditInfo", 0, f_audit_info),
    JS_CFUNC_DEF("auditSet", 3, f_audit_set),
    JS_CFUNC_DEF("auditClear", 0, f_audit_clear),
    JS_CFUNC_DEF("auditExported", 3, f_audit_exported),
    JS_CFUNC_DEF("auditSentence", 2, f_audit_sentence),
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
    JS_CFUNC_DEF("refuseInput", 1, f_refuse_input),
    JS_CFUNC_DEF("textField", 1, f_text_field),
};

void js_hands_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_SetPropertyStr(c, lord, "hands", o);
}
