/* js_secfield.c — lord.secret: a password field whose text never exists in JavaScript (secret/secfield.h,
 * docs/TEXT-INPUT-SECRET.md). Only in the desktop's own JS context: never an isolated app's broker, never a community
 * theme's restricted lord.
 *
 *   lord.secret.open()        a new field: its handle (> 0), or 0. From then on lord-server takes this computer's keys
 *                             itself; the shell is told through __lordSecret(handle, what, chars): 'change' (the number
 *                             of characters, for the dots), 'submit' (Enter), 'cancel' (Escape: wiped and closed),
 *                             'closed' (wiped and closed by the time limit, the lock, a stop).
 *   lord.secret.close(handle) wipes and closes it (the shell's Cancel, its unmount)
 *   lord.secret.chars(handle) the number of characters typed
 *
 * There is no native that returns the text. What was typed is consumed once, in C, by the native the field was opened
 * for (lord.hands.confirmPassword(handle)). Opening a field is the person's doing: refused while an AI agent's input is
 * the last input (hands_native_guard "secret.", and here), so an agent can't raise a field that swallows the keyboard. */
#include "js_secfield.h"
#include "js_err.h"
#include "../secret/secfield.h"
#include "../hands/hands.h"

static JSValue f_open(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    int h = secfield_open();
    return JS_NewInt32(c, h > 0 ? h : 0);
}

static JSValue f_close(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t h = 0;
    if (argc < 1 || JS_ToInt32(c, &h, argv[0])) return JS_FALSE;
    return JS_NewBool(c, secfield_close(h) == 0);     /* closing wipes: never refused */
}

static JSValue f_chars(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t h = 0;
    if (argc < 1 || JS_ToInt32(c, &h, argv[0])) return JS_NewInt32(c, 0);
    return JS_NewInt32(c, (int)secfield_chars(h));
}

static const JSCFunctionListEntry funcs[] = {
    JS_CFUNC_DEF("open", 0, f_open),
    JS_CFUNC_DEF("close", 1, f_close),
    JS_CFUNC_DEF("chars", 1, f_chars),
};

void js_secfield_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_SetPropertyStr(c, lord, "secret", o);
}
