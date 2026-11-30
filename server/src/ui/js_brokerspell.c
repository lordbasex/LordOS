/* js_brokerspell.c — lord.spell and lord.writing inside an isolated system app (`lord-server --app <id>`, 0.8.9.6.4).
 * The same shapes as the desktop's own (js_spell.c, js_sentinela.c's lord.writing), so sdk/spell.js and sdk/writing.jsx
 * work unchanged, but every call goes over the broker (BOP_SPELL, BOP_WRITING; sec/brokerspell.c) and lord-server
 * checks it: only a system app's connection is served, each one takes only its own jobs, the languages and the model
 * are the shell's.
 *
 *   lord.spell    installed() state() defaults(locale) words() check(words) → id  suggest(word) → id
 *                 take(id) → result once | null   addWord(w) removeWord(w)   (no setLanguages: the shell's)
 *   lord.writing  status() → { state, model }   ready() → the model | null   start(model, action, target, text) → id
 *                 (the model argument is ignored: lord-server's choice)   peek(id) take(id) → result | null   cancel(id)
 *                 appMode true */
#include "js_broker.h"
#include "js_err.h"
#include "../sec/broker.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* one request "verb\0a\0b…" (n args, the last may hold any bytes but NUL); 0 with *st and *out (malloc'd, NUL-terminated
 * by the broker client, may be NULL), -1 when it couldn't be asked */
static int ask(int op, const char *verb, const char *const *arg, const size_t *alen, int n, int *st, char **out, uint32_t *ol) {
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
    int r = js_broker_rpc(op, p, (uint32_t)len, st, out, ol);
    memset(p, 0, len);                           /* a text for Writing is the person's */
    free(p);
    return r;
}

static JSValue json_or(JSContext *c, int r, int st, char *out, uint32_t ol, JSValue def) {
    JSValue v = def;
    if (!r && st == BST_OK && out && ol) {
        JSValue j = JS_ParseJSON(c, out, ol, "<broker>");
        if (JS_IsException(j)) JS_FreeValue(c, JS_GetException(c));
        else { JS_FreeValue(c, v); v = j; }
    }
    free(out);
    return v;
}

static JSValue simple(JSContext *c, int op, const char *verb, JSValue def) {
    int st;
    char *out;
    uint32_t ol;
    int r = ask(op, verb, NULL, NULL, 0, &st, &out, &ol);
    return json_or(c, r, st, out, ol, def);
}

/* an id reply ("123") */
static JSValue id_reply(JSContext *c, int r, int st, char *out, uint32_t ol, const char *err_default) {
    if (r || st != BST_OK || !out || !ol) {
        char code[48];
        snprintf(code, sizeof code, "%s", !r && out && ol && ol < sizeof code ? out : err_default);
        free(out);
        if (!err_default) return JS_NewInt32(c, 0);
        return js_throw_code(c, code, NULL);
    }
    int id = atoi(out);
    free(out);
    return JS_NewInt32(c, id > 0 ? id : 0);
}

static int str_arg(JSContext *c, JSValueConst v, const char **s, size_t *n) {
    *s = JS_IsString(v) ? JS_ToCStringLen(c, n, v) : NULL;
    if (*s && strlen(*s) != *n) { JS_FreeCString(c, *s); *s = NULL; }
    return *s ? 0 : -1;
}

/* ---- lord.spell ---- */

static JSValue sp_installed(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return simple(c, BOP_SPELL, "installed", JS_NewArray(c)); }
static JSValue sp_state(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return simple(c, BOP_SPELL, "state", JS_NULL); }
static JSValue sp_words(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return simple(c, BOP_SPELL, "words", JS_NewArray(c)); }

static JSValue sp_defaults(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *s;
    size_t n;
    if (argc < 1 || str_arg(c, argv[0], &s, &n)) return JS_NewArray(c);
    int st;
    char *out;
    uint32_t ol;
    int r = n <= 64 ? ask(BOP_SPELL, "defaults", &s, &n, 1, &st, &out, &ol) : -1;
    JS_FreeCString(c, s);
    if (r) return JS_NewArray(c);
    return json_or(c, r, st, out, ol, JS_NewArray(c));
}

static JSValue sp_check(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 1 || !JS_IsArray(c, argv[0])) return js_throw_code(c, "sys.badArgument", NULL);
    JSValue j = JS_JSONStringify(c, argv[0], JS_UNDEFINED, JS_UNDEFINED);
    size_t n;
    const char *s = JS_IsString(j) ? JS_ToCStringLen(c, &n, j) : NULL;
    JS_FreeValue(c, j);
    if (!s) return js_throw_code(c, "sys.badArgument", NULL);
    int st;
    char *out;
    uint32_t ol;
    int r = ask(BOP_SPELL, "check", &s, &n, 1, &st, &out, &ol);
    JS_FreeCString(c, s);
    return id_reply(c, r, st, out, ol, NULL);
}

static JSValue sp_suggest(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *s;
    size_t n;
    if (argc < 1 || str_arg(c, argv[0], &s, &n)) return js_throw_code(c, "sys.badArgument", NULL);
    int st;
    char *out;
    uint32_t ol;
    int r = ask(BOP_SPELL, "suggest", &s, &n, 1, &st, &out, &ol);
    JS_FreeCString(c, s);
    return id_reply(c, r, st, out, ol, NULL);
}

static JSValue take_like(JSContext *c, int op, const char *verb, int argc, JSValueConst *argv) {
    int id;
    if (argc < 1 || JS_ToInt32(c, &id, argv[0]) || id <= 0) return JS_NULL;
    char b[16];
    snprintf(b, sizeof b, "%d", id);
    const char *a = b;
    size_t n = strlen(b);
    int st;
    char *out;
    uint32_t ol;
    int r = ask(op, verb, &a, &n, 1, &st, &out, &ol);
    if (!r && st == BST_DENIED) { free(out); return JS_NULL; }    /* not this app's job (or gone) */
    JSValue v = json_or(c, r, st, out, ol, JS_NULL);
    return v;
}
static JSValue sp_take(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return take_like(c, BOP_SPELL, "take", argc, argv); }

static JSValue word_op(JSContext *c, int argc, JSValueConst *argv, const char *verb) {
    const char *s;
    size_t n;
    if (argc < 1 || str_arg(c, argv[0], &s, &n)) return js_throw_code(c, "sys.badArgument", NULL);
    int st;
    char *out;
    uint32_t ol;
    int r = ask(BOP_SPELL, verb, &s, &n, 1, &st, &out, &ol);
    JS_FreeCString(c, s);
    if (!r && st == BST_OK) { free(out); return JS_TRUE; }
    char code[48];
    snprintf(code, sizeof code, "%s", !r && st == BST_DENIED ? "hands.refused" : !r && out && ol && ol < sizeof code ? out : "sys.writeFailed");
    free(out);
    return js_throw_code(c, code, NULL);
}
static JSValue sp_add(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return word_op(c, argc, argv, "add"); }
static JSValue sp_remove(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return word_op(c, argc, argv, "remove"); }

static const JSCFunctionListEntry spell_funcs[] = {
    JS_CFUNC_DEF("installed", 0, sp_installed), JS_CFUNC_DEF("state", 0, sp_state), JS_CFUNC_DEF("defaults", 1, sp_defaults),
    JS_CFUNC_DEF("words", 0, sp_words), JS_CFUNC_DEF("check", 1, sp_check), JS_CFUNC_DEF("suggest", 1, sp_suggest),
    JS_CFUNC_DEF("take", 1, sp_take), JS_CFUNC_DEF("addWord", 1, sp_add), JS_CFUNC_DEF("removeWord", 1, sp_remove),
};

/* ---- lord.writing ---- */

static JSValue wr_status(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return simple(c, BOP_WRITING, "status", JS_NULL); }

static JSValue wr_ready(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    JSValue s = wr_status(c, t, argc, argv);
    JSValue v = JS_NULL;
    if (JS_IsObject(s)) {
        JSValue st = JS_GetPropertyStr(c, s, "state"), m = JS_GetPropertyStr(c, s, "model");
        const char *ss = JS_IsString(st) ? JS_ToCString(c, st) : NULL;
        if (ss && !strcmp(ss, "ready") && JS_IsString(m)) v = JS_DupValue(c, m);
        if (ss) JS_FreeCString(c, ss);
        JS_FreeValue(c, st);
        JS_FreeValue(c, m);
    }
    JS_FreeValue(c, s);
    return v;
}

static JSValue wr_start(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *a[3] = { NULL, NULL, NULL };
    size_t n[3] = { 0, 0, 0 };
    int bad = argc < 4 || str_arg(c, argv[1], &a[0], &n[0]) || str_arg(c, argv[3], &a[2], &n[2]);
    if (!bad && JS_IsString(argv[2])) bad = str_arg(c, argv[2], &a[1], &n[1]);
    const char *empty = "";
    int st = BST_ERROR, r = -1;
    char *out = NULL;
    uint32_t ol = 0;
    if (!bad) {
        const char *parts[3] = { a[0], a[1] ? a[1] : empty, a[2] };
        size_t lens[3] = { n[0], a[1] ? n[1] : 0, n[2] };
        r = ask(BOP_WRITING, "start", parts, lens, 3, &st, &out, &ol);
    }
    for (int i = 0; i < 3; i++) if (a[i]) JS_FreeCString(c, a[i]);
    if (bad) return js_throw_code(c, "sys.badArgument", NULL);
    return id_reply(c, r, st, out, ol, "llm.failed");
}
static JSValue wr_peek(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return take_like(c, BOP_WRITING, "peek", argc, argv); }
static JSValue wr_take(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return take_like(c, BOP_WRITING, "take", argc, argv); }
static JSValue wr_cancel(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    JSValue v = take_like(c, BOP_WRITING, "cancel", argc, argv);
    JS_FreeValue(c, v);
    return JS_UNDEFINED;
}

static const JSCFunctionListEntry writing_funcs[] = {
    JS_CFUNC_DEF("status", 0, wr_status), JS_CFUNC_DEF("ready", 0, wr_ready), JS_CFUNC_DEF("start", 4, wr_start),
    JS_CFUNC_DEF("peek", 1, wr_peek), JS_CFUNC_DEF("take", 1, wr_take), JS_CFUNC_DEF("cancel", 1, wr_cancel),
};

void js_brokerspell_register(JSContext *c, JSValue lord, int system) {
    if (!system) return;                         /* a third-party app: lord-server would refuse it anyway */
    JSValue s = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, s, spell_funcs, sizeof spell_funcs / sizeof spell_funcs[0]);
    JS_SetPropertyStr(c, s, "appMode", JS_TRUE);
    JS_SetPropertyStr(c, lord, "spell", s);
    JSValue w = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, w, writing_funcs, sizeof writing_funcs / sizeof writing_funcs[0]);
    JS_SetPropertyStr(c, w, "appMode", JS_TRUE);
    JS_SetPropertyStr(c, lord, "writing", w);
}
