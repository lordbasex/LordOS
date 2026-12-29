/* js_brokersecret.c — lord.secret inside an isolated SYSTEM app (docs/TEXT-INPUT-SECRET.md "Isolated apps"): the same
 * natives as the desktop's (js_secfield.c) except `open` (an app never gets the field that wipes every other and takes
 * the keyboard at once), each one a request to the session through the broker (BOP_SECRET, sec/brokersecret.c). The
 * field is the session's: this process has a handle, hears a closed word and a count (the "secret" event →
 * __lordSecret(handle, what, chars), as in the desktop), and never the text.
 *
 *   lord.secret.add() / focus(h) / close(h) / chars(h) / same(a, b) / paste(h) / caps() / usable()    as the desktop's
 *   lord.secret.check(h, rule)       'hex64' → true | false; 'strength' → { score, bits, common } | null
 *   lord.secret.use(verb, fields, json)   the one use of the fields named ("name=handle,…"), a verb of the session's
 *                                    closed table for this app (secret/secuse_app.c: Mail's "mail.auth", "mail.reauth")
 *                                    → the answer's text; 'mismatch' when a repeat differs; an error code is thrown
 *   lord.vault.requestSecret(verb, fields, json, { fds })   (Passwords, js_vault.c) the vault verbs: → the request's id;
 *                                    lord-vault's answer comes on the app's own channel (lord.vault.poll), as any other */
#include "js_brokersecret.h"
#include "js_broker.h"
#include "js_secfield.h"
#include "js_err.h"
#include "../sec/broker.h"
#include "../sec/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int caps_now;

/* "verb\0a\0b…": n parts; the answer's text in out (cap bytes, NUL-terminated). → the broker's status, -1 no answer */
static int ask(char *out, size_t cap, const int *fds, int nfds, int n, const char *const *part) {
    char p[4096];
    size_t o = 0;
    for (int i = 0; i < n; i++) {
        size_t l = strlen(part[i]);
        if (o + l + 1 > sizeof p) return -1;
        memcpy(p + o, part[i], l);
        o += l;
        if (i + 1 < n) p[o++] = 0;
    }
    int st = BST_ERROR;
    char *rep = NULL;
    uint32_t rl = 0;
    if (js_broker_rpc_fds(BOP_SECRET, p, (uint32_t)o, fds, nfds, &st, &rep, &rl)) { free(rep); return -1; }
    snprintf(out, cap, "%.*s", (int)rl, rep ? rep : "");
    free(rep);
    return st;
}
static long ask_n(int n, const char *const *part) {
    char r[64];
    return ask(r, sizeof r, NULL, 0, n, part) == BST_OK ? strtol(r, NULL, 10) : 0;
}
static const char *num(char *buf, size_t n, JSContext *c, JSValueConst v) {
    int32_t h = 0;
    if (JS_ToInt32(c, &h, v) || h < 0) h = 0;
    snprintf(buf, n, "%d", h);
    return buf;
}

static JSValue f_add(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    const char *p[] = { "add" };
    return JS_NewInt32(c, (int32_t)ask_n(1, p));
}
static JSValue f_focus(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    char h[16], r[64];
    const char *p[] = { "focus", argc > 0 ? num(h, sizeof h, c, argv[0]) : "0" };
    int st = ask(r, sizeof r, NULL, 0, 2, p);
    if (st == BST_ERROR && !strcmp(r, "hands.refused")) return js_throw_code(c, "hands.refused", NULL);
    return JS_NewBool(c, st == BST_OK && r[0] == '1');
}
static JSValue one(JSContext *c, const char *verb, int argc, JSValueConst *argv, int as_bool) {
    char h[16];
    const char *p[] = { verb, argc > 0 ? num(h, sizeof h, c, argv[0]) : "0" };
    long v = ask_n(2, p);
    return as_bool ? JS_NewBool(c, v == 1) : JS_NewInt32(c, (int32_t)(v > 0 ? v : 0));
}
static JSValue f_close(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return one(c, "close", argc, argv, 1); }
static JSValue f_chars(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return one(c, "chars", argc, argv, 0); }
static JSValue f_paste(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return one(c, "paste", argc, argv, 1); }
static JSValue f_same(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    char a[16], b[16];
    if (argc < 2) return JS_FALSE;
    const char *p[] = { "same", num(a, sizeof a, c, argv[0]), num(b, sizeof b, c, argv[1]) };
    return JS_NewBool(c, ask_n(3, p) == 1);
}
static JSValue f_check(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    char h[16], r[64];
    if (argc < 2 || !JS_IsString(argv[1])) return JS_FALSE;
    const char *rule = JS_ToCString(c, argv[1]);
    if (!rule) return JS_EXCEPTION;
    int strength = !strcmp(rule, "strength");
    const char *p[] = { "check", num(h, sizeof h, c, argv[0]), strength ? "strength" : !strcmp(rule, "hex64") ? "hex64" : "" };
    int st = ask(r, sizeof r, NULL, 0, 3, p);
    JS_FreeCString(c, rule);
    if (!strength) return JS_NewBool(c, st == BST_OK && r[0] == '1' && !r[1]);
    int score = -1, bits = 0, common = 0;
    if (st != BST_OK || sscanf(r, "%d %d %d", &score, &bits, &common) != 3 || score < 0) return JS_NULL;
    JSValue o = JS_NewObject(c);                        /* numbers only */
    JS_SetPropertyStr(c, o, "score", JS_NewInt32(c, score > 4 ? 4 : score));
    JS_SetPropertyStr(c, o, "bits", JS_NewInt32(c, bits < 0 ? 0 : bits));
    JS_SetPropertyStr(c, o, "common", JS_NewBool(c, common));
    return o;
}
static JSValue f_caps(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return JS_NewBool(c, caps_now); }
static JSValue f_usable(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    const char *p[] = { "usable" };
    return JS_NewBool(c, ask_n(1, p) == 1);
}

int js_brokersecret_use(const char *verb, const char *fields, unsigned rid, unsigned vault, const char *json, const int *fds, int nfds, char *out, size_t cap) {
    char r[32];
    if (vault) snprintf(r, sizeof r, "%u@%u", rid, vault); else snprintf(r, sizeof r, "%u", rid);
    const char *p[] = { "use", verb, fields, r, json };
    return ask(out, cap, fds, nfds, 5, p);
}

static JSValue f_use(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 3 || !JS_IsString(argv[0]) || !JS_IsString(argv[1]) || !JS_IsString(argv[2])) return js_throw_code(c, "sys.badArgument", NULL);
    const char *verb = JS_ToCString(c, argv[0]), *fields = JS_ToCString(c, argv[1]), *json = JS_ToCString(c, argv[2]);
    static char out[8192];
    int st = verb && fields && json ? js_brokersecret_use(verb, fields, 0, 0, json, NULL, 0, out, sizeof out) : -1;
    if (verb) JS_FreeCString(c, verb);
    if (fields) JS_FreeCString(c, fields);
    if (json) JS_FreeCString(c, json);
    if (st == BST_OK) return JS_NewString(c, out);
    if (st == BST_DENIED && !out[0]) return js_throw_code(c, "keyring.notShared", NULL);
    return js_throw_line(c, st >= 0 && lerr_is(out) ? out : "vault.unavailable");
}

/* the session's "secret" event {"h","what","chars","caps"}: told to JS as the desktop tells it */
void js_brokersecret_event(const char *json, size_t len) {
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) return;
    double h = json_num(d.root, "h", 0), chars = json_num(d.root, "chars", 0);
    const char *what = json_str(d.root, "what");
    static const char *const words[] = { "change", "submit", "cancel", "closed", "tab", "backtab" };
    const char *word = NULL;
    for (size_t i = 0; what && i < sizeof words / sizeof words[0]; i++) if (!strcmp(what, words[i])) word = words[i];
    caps_now = json_num(d.root, "caps", 0) != 0;
    json_free(&d);
    if (word && h >= 1 && h <= 0x3fffffff) js_secfield_event((int)h, word, chars > 0 && chars <= 1024 ? (size_t)chars : 0);
}

static const JSCFunctionListEntry funcs[] = {
    JS_CFUNC_DEF("add", 0, f_add),
    JS_CFUNC_DEF("focus", 1, f_focus),
    JS_CFUNC_DEF("close", 1, f_close),
    JS_CFUNC_DEF("chars", 1, f_chars),
    JS_CFUNC_DEF("same", 2, f_same),
    JS_CFUNC_DEF("check", 2, f_check),
    JS_CFUNC_DEF("paste", 1, f_paste),
    JS_CFUNC_DEF("caps", 0, f_caps),
    JS_CFUNC_DEF("usable", 0, f_usable),
    JS_CFUNC_DEF("use", 3, f_use),
};

void js_brokersecret_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_SetPropertyStr(c, lord, "secret", o);
}
