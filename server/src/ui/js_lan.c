/* js_lan.c — lord.lan: Files → Network (lan/lan.h, docs/FILES.md, "Network"). JS names no address,
 * port or socket: it only starts a bounded pass, stops it and reads what is known.
 *
 *   start(asked)   true if a pass started. Opening the page keeps a pass under 5 minutes old; asked
 *                  (the button) only waits 30 s between passes
 *   stop()    cancels the pass and ends the helper
 *   poll()    JSON text: { state, running, probed, total, hosts: [...] }
 *   listShares(addr, domain, user, password)  true if it started; only an address on a local subnet is reached
 *   listPoll()  JSON text: { state, shares: [...] } */
#include "js_lan.h"
#include "js_secsrc.h"
#include "js_err.h"
#include "../admin.h"
#include "../hands/hands.h"
#include "../secret/secuse.h"
#include "../lan/lan.h"
#include "../lan/rconnect.h"

#include <stdlib.h>

static JSValue f_start(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    return JS_NewBool(c, lan_start(argc > 0 && JS_ToBool(c, argv[0]) > 0));
}

static JSValue f_stop(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)c; (void)t; (void)argc; (void)argv;
    lan_stop();
    return JS_UNDEFINED;
}

static JSValue f_poll(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    char *s = lan_poll();
    if (!s) return JS_ThrowOutOfMemory(c);
    JSValue v = JS_NewString(c, s);
    free(s);
    return v;
}

/* the password's source, with the server it is going to (its address or host: the target a kept one must be for) */
static int lan_source(JSContext *c, JSValueConst src, JSValueConst server, char *pw, size_t cap) {
    const char *to = JS_IsString(server) ? JS_ToCString(c, server) : NULL;
    int n = js_secsrc(c, src, "lan", to, "files", pw, cap);
    if (to) JS_FreeCString(c, to);
    return n;
}

/* The password of these three is a SOURCE (js_secsrc.h, docs/TEXT-INPUT-SECRET.md): its text as before, a secret
 * field's handle, a kept password of the family "lan" ({ k }: typed once, used to list the shares and then to mount
 * one), or the saved one ({ saved: { service, account } }: the keyring item Files kept, owner "files", read here). */
static JSValue f_list(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 4) return JS_FALSE;
    char pw[SECSRC_MAX];
    int n = lan_source(c, argv[3], argv[0], pw, sizeof pw);     /* a kept one: for this server's address only */
    if (n < 0) return js_secsrc_throw(c, n);
    const char *v[3] = { 0 };
    int ok = 1;
    for (int i = 0; i < 3; i++) { v[i] = JS_ToCString(c, argv[i]); if (!v[i]) ok = 0; }
    int r = ok ? lan_list_start(v[0], v[1], v[2], pw) : 0;
    explicit_bzero(pw, sizeof pw);
    for (int i = 0; i < 3; i++) if (v[i]) JS_FreeCString(c, v[i]);
    return JS_NewBool(c, r);
}

/* mount(kind, addr, share, user, domain, source) → the request's id (0 not sent): the closed share-mount action with
 * the argument sdk/lan.js built, "kind \n addr \n share \n user \n domain \n password", put together here. The
 * person's doing only, as lord.admin.request */
static JSValue f_mount(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 6) return JS_NewInt32(c, 0);
    char pw[SECSRC_MAX];
    int n = lan_source(c, argv[5], argv[1], pw, sizeof pw);
    if (hands_delivering() || hands_agent_owns_input()) { explicit_bzero(pw, sizeof pw); return js_throw_code(c, "hands.refused", NULL); }
    if (n < 0) return js_secsrc_throw(c, n);
    const char *part[6] = { 0 };
    size_t len[6] = { 0 };
    int ok = admin_fd() >= 0;
    for (int i = 0; i < 5; i++) { part[i] = JS_IsString(argv[i]) ? JS_ToCString(c, argv[i]) : NULL; if (!part[i]) ok = 0; else len[i] = strlen(part[i]); }
    part[5] = pw; len[5] = (size_t)n;
    char arg[SECUSE_MAX * 2];
    int an = ok ? secuse_lines(arg, sizeof arg, part, len, 6) : -1;
    int id = an > 0 ? admin_send("share-mount", arg, (size_t)an) : 0;
    explicit_bzero(arg, sizeof arg);
    explicit_bzero(pw, sizeof pw);
    for (int i = 0; i < 5; i++) if (part[i]) JS_FreeCString(c, part[i]);
    return JS_NewInt32(c, id > 0 ? id : 0);
}

static JSValue f_list_poll(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    char *s = lan_list_poll();
    if (!s) return JS_ThrowOutOfMemory(c);
    JSValue v = JS_NewString(c, s);
    free(s);
    return v;
}

/* connect(kind, host, port, user, domain, password, path) · connectPoll() · disconnect(path) */
static JSValue f_connect(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 7) return JS_FALSE;
    char pw[SECSRC_MAX];
    int n = lan_source(c, argv[5], argv[1], pw, sizeof pw);
    if (n < 0) return js_secsrc_throw(c, n);
    const char *k = JS_ToCString(c, argv[0]), *h = JS_ToCString(c, argv[1]), *u = JS_ToCString(c, argv[3]), *d = JS_ToCString(c, argv[4]),
               *w = JS_ToCString(c, argv[6]);
    int port = 0, r = 0;
    JS_ToInt32(c, &port, argv[2]);
    if (k && h && u && d && w) r = rconnect_start(k, h, port, u, d, pw, w);
    explicit_bzero(pw, sizeof pw);
    const char *all[] = { k, h, u, d, w };
    for (int i = 0; i < 5; i++) if (all[i]) JS_FreeCString(c, all[i]);
    return JS_NewBool(c, r);
}

static JSValue f_connect_poll(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    char *s = rconnect_poll();
    if (!s) return JS_ThrowOutOfMemory(c);
    JSValue v = JS_NewString(c, s);
    free(s);
    return v;
}

static JSValue f_trust(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *p = argc > 1 ? JS_ToCString(c, argv[0]) : NULL;
    if (p) { rconnect_trust(p, JS_ToBool(c, argv[1]) > 0); JS_FreeCString(c, p); }
    return JS_UNDEFINED;
}

static JSValue f_disconnect(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *p = argc ? JS_ToCString(c, argv[0]) : NULL;
    int r = p ? rconnect_unmount(p) : -1;
    if (p) JS_FreeCString(c, p);
    return JS_NewBool(c, r == 0);
}

static const JSCFunctionListEntry funcs[] = {
    JS_CFUNC_DEF("start", 1, f_start),
    JS_CFUNC_DEF("stop", 0, f_stop),
    JS_CFUNC_DEF("poll", 0, f_poll),
    JS_CFUNC_DEF("listShares", 4, f_list),
    JS_CFUNC_DEF("mount", 6, f_mount),
    JS_CFUNC_DEF("listPoll", 0, f_list_poll),
    JS_CFUNC_DEF("connect", 7, f_connect),
    JS_CFUNC_DEF("connectPoll", 0, f_connect_poll),
    JS_CFUNC_DEF("disconnect", 1, f_disconnect),
    JS_CFUNC_DEF("connectTrust", 2, f_trust),
};

void js_lan_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_SetPropertyStr(c, lord, "lan", o);
}
