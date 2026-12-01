/* js_brokervoice.c — lord.voice inside an isolated system app (`lord-server --app <id>`, 0.8.9.6.4): reading aloud with
 * the same shapes as the desktop's own (js_voice.c), so sdk/voice.js works unchanged, plus dictation. Every call goes
 * over the broker (BOP_VOICE; sec/brokervoice.c) and lord-server checks it: only a system app is served, it controls
 * only the reading and the dictation it started, and it never gets audio, only text.
 *
 *   lord.voice  available() → bool   speak(text, lang?) → bool   stop()   pause(on) → bool   replay() → bool
 *               state() → { speaking, paused, saving, exit }   levels() → [16] | null
 *               dictateAvailable() → bool   dictateStart(lang) → true, or throws its code (media.denied.microphone,
 *               hands.refused, voice.dictateNoModel, voice.dictateBusy, rec.noMicrophone…)   dictateStop() → bool
 *               dictateCancel()   dictateState() → { state, seconds, max, level, ready, working, error }   dictateTake() → { text, lang, final } | null
 *               appMode true */
#include "js_broker.h"
#include "js_err.h"
#include "../sec/broker.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ask(const char *verb, const char *const *arg, const size_t *alen, int n, int *st, char **out, uint32_t *ol) {
    size_t len = strlen(verb);
    for (int i = 0; i < n; i++) len += 1 + alen[i];
    if (len > BROKER_MAX_MSG) return -1;
    char *p = malloc(len + 1);
    if (!p) return -1;
    size_t k = strlen(verb);
    memcpy(p, verb, k);
    for (int i = 0; i < n; i++) { p[k++] = 0; memcpy(p + k, arg[i], alen[i]); k += alen[i]; }
    *st = BST_ERROR;
    *out = NULL;
    *ol = 0;
    int r = js_broker_rpc(BOP_VOICE, p, (uint32_t)len, st, out, ol);
    memset(p, 0, len);                           /* a mail being read is the person's */
    free(p);
    return r;
}

static JSValue json_reply(JSContext *c, const char *verb, JSValue def) {
    int st;
    char *out;
    uint32_t ol;
    int r = ask(verb, NULL, NULL, 0, &st, &out, &ol);
    JSValue v = def;
    if (!r && st == BST_OK && out && ol) {
        JSValue j = JS_ParseJSON(c, out, ol, "<broker>");
        if (JS_IsException(j)) JS_FreeValue(c, JS_GetException(c));
        else { JS_FreeValue(c, v); v = j; }
    }
    if (out) { memset(out, 0, ol); free(out); }
    return v;
}

static int ok_reply(const char *verb, const char *const *arg, const size_t *alen, int n) {
    int st;
    char *out;
    uint32_t ol;
    int r = ask(verb, arg, alen, n, &st, &out, &ol);
    free(out);
    return !r && st == BST_OK;
}

static int avail(JSContext *c, const char *key) {
    JSValue v = json_reply(c, "available", JS_NULL);
    int on = 0;
    if (JS_IsObject(v)) { JSValue b = JS_GetPropertyStr(c, v, key); on = JS_ToBool(c, b) > 0; JS_FreeValue(c, b); }
    JS_FreeValue(c, v);
    return on;
}

static JSValue f_available(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return JS_NewBool(c, avail(c, "speak")); }
static JSValue f_dictate_available(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return JS_NewBool(c, avail(c, "dictate")); }

static JSValue f_speak(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    size_t n = 0, ln = 0;
    const char *text = argc > 0 && JS_IsString(argv[0]) ? JS_ToCStringLen(c, &n, argv[0]) : NULL;
    const char *lang = argc > 1 && JS_IsString(argv[1]) ? JS_ToCStringLen(c, &ln, argv[1]) : NULL;
    int ok = 0;
    if (text && n && strlen(text) == n && (!lang || (ln <= 3 && strlen(lang) == ln))) {
        const char *a[2] = { lang ? lang : "", text };
        size_t l[2] = { lang ? ln : 0, n };
        ok = ok_reply("speak", a, l, 2);
    }
    if (text) JS_FreeCString(c, text);
    if (lang) JS_FreeCString(c, lang);
    return JS_NewBool(c, ok);
}

static JSValue f_stop(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)c; (void)t; (void)argc; (void)argv; ok_reply("stop", NULL, NULL, 0); return JS_UNDEFINED; }
static JSValue f_replay(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return JS_NewBool(c, ok_reply("replay", NULL, NULL, 0)); }
static JSValue f_pause(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *a = argc > 0 && JS_ToBool(c, argv[0]) > 0 ? "1" : "0";
    size_t l = 1;
    return JS_NewBool(c, ok_reply("pause", &a, &l, 1));
}
static JSValue f_state(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return json_reply(c, "state", JS_NULL); }
static JSValue f_levels(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return json_reply(c, "levels", JS_NULL); }

static JSValue f_dictate_start(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    size_t ln = 0;
    const char *lang = argc > 0 && JS_IsString(argv[0]) ? JS_ToCStringLen(c, &ln, argv[0]) : NULL;
    if (!lang || !ln || ln > 7 || strlen(lang) != ln) { if (lang) JS_FreeCString(c, lang); return js_throw_code(c, "sys.badArgument", NULL); }
    int st;
    char *out;
    uint32_t ol;
    int r = ask("dictate-start", &lang, &ln, 1, &st, &out, &ol);
    JS_FreeCString(c, lang);
    if (!r && st == BST_OK) { free(out); return JS_TRUE; }
    char code[48];
    /* lord-server's code ([a-zA-Z.]); anything else is a plain failure */
    int good = !r && out && ol && ol < sizeof code && strspn(out, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.") == ol;
    snprintf(code, sizeof code, "%s", good ? out : "voice.dictateFailed");
    free(out);
    return js_throw_code(c, code, NULL);
}
static JSValue f_dictate_stop(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return JS_NewBool(c, ok_reply("dictate-stop", NULL, NULL, 0)); }
static JSValue f_dictate_cancel(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)c; (void)t; (void)argc; (void)argv; ok_reply("dictate-cancel", NULL, NULL, 0); return JS_UNDEFINED; }
static JSValue f_dictate_state(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return json_reply(c, "dictate-state", JS_NULL); }
static JSValue f_dictate_take(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return json_reply(c, "dictate-take", JS_NULL); }

static const JSCFunctionListEntry voice_funcs[] = {
    JS_CFUNC_DEF("available", 0, f_available), JS_CFUNC_DEF("speak", 3, f_speak), JS_CFUNC_DEF("stop", 0, f_stop),
    JS_CFUNC_DEF("pause", 1, f_pause), JS_CFUNC_DEF("replay", 0, f_replay), JS_CFUNC_DEF("state", 0, f_state),
    JS_CFUNC_DEF("levels", 0, f_levels),
    JS_CFUNC_DEF("dictateAvailable", 0, f_dictate_available), JS_CFUNC_DEF("dictateStart", 1, f_dictate_start),
    JS_CFUNC_DEF("dictateStop", 0, f_dictate_stop), JS_CFUNC_DEF("dictateCancel", 0, f_dictate_cancel),
    JS_CFUNC_DEF("dictateState", 0, f_dictate_state), JS_CFUNC_DEF("dictateTake", 0, f_dictate_take),
};

void js_brokervoice_register(JSContext *c, JSValue lord, int system) {
    if (!system) return;                         /* a third-party app: lord-server would refuse it anyway */
    JSValue v = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, v, voice_funcs, sizeof voice_funcs / sizeof voice_funcs[0]);
    JS_SetPropertyStr(c, v, "appMode", JS_TRUE);
    JS_SetPropertyStr(c, lord, "voice", v);
}
