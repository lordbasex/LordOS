/* js_secfield.c — lord.secret: a password field whose text never exists in JavaScript (secret/secfield.h,
 * docs/TEXT-INPUT-SECRET.md). Only in the desktop's own JS context: never an isolated app's broker, never a community
 * theme's restricted lord.
 *
 *   lord.secret.open()        a prompt's field: its handle (> 0), or 0. Every other field is wiped and closed, and from
 *                             then on lord-server takes this computer's keys itself; the shell is told through
 *                             __lordSecret(handle, what, chars): 'change' (the number of characters, for the dots; also
 *                             when Caps Lock changed), 'submit' (Enter), 'tab' and 'backtab' (Tab, Shift+Tab), 'cancel'
 *                             (Escape: wiped and closed), 'closed' (wiped and closed by the time limit, the lock, a stop).
 *   lord.secret.add()         a form's field, beside the ones open (at most SECFIELD_MAX): its handle, or 0. It takes
 *                             no key until it is given the keys
 *   lord.secret.focus(handle) that field takes this computer's keys from now on (true), 0: none does, the fields stay
 *   lord.secret.close(handle) wipes and closes it (the shell's Cancel, its unmount)
 *   lord.secret.chars(handle) the number of characters typed
 *   lord.secret.same(a, b)    do two open fields hold the same text (a password and its repeat)? true or false
 *   lord.secret.check(handle, rule)  a closed rule's answer about what the field holds (secret/seccheck.h), never text,
 *                             and the field stays as it is: 'hex64' → true or false (a machine's recovery key);
 *                             'strength' → { score, bits, common } (numbers from lord-vault's estimate, secstrength.h) or null
 *   lord.secret.paste(handle) the clipboard's text added to the field, from lord-server's own copy (the field's menu;
 *                             Ctrl+V and Shift+Insert do it without the shell): true when added
 *   lord.secret.caps()        Caps Lock as the last key a field took said (the "Caps Lock is on" hint)
 *   lord.secret.usable()      can a secret field be typed into now? Only this computer's keyboards type into one, so:
 *                             false without one, while a remote-desktop viewer is connected or the screen is shared
 *                             through the API. The SDK's password field is an ordinary one then (sdk/passwordfield.jsx)
 *
 * There is no native that returns the text. What was typed is consumed once, in C, by the native the field was opened
 * for, which is given the handle (lord.hands.confirmPassword(handle); the others are in docs/TEXT-INPUT-SECRET.md).
 * Taking the keyboard and pasting are the person's doing: open, focus (of a field) and paste are refused while an AI
 * agent's input is the last input (hands_native_guard "secret.", and here), so an agent can't raise a field that
 * swallows the keyboard, or put the clipboard into one. */
#include "js_secfield.h"
#include "js_err.h"
#include "../secret/secfield.h"
#include "../secret/seccheck.h"
#include "../secret/secstrength.h"
#include "../hands/hands.h"

static JSValue f_open(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    int h = secfield_open();
    return JS_NewInt32(c, h > 0 ? h : 0);
}

static JSValue f_add(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    int h = secfield_add();
    return JS_NewInt32(c, h > 0 ? h : 0);
}

static JSValue f_focus(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t h = 0;
    if (argc < 1 || JS_ToInt32(c, &h, argv[0]) || h < 0) return JS_FALSE;
    if (h == 0) { secfield_focus(0); return JS_TRUE; }       /* giving the keyboard back is never refused */
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    return JS_NewBool(c, secfield_focus(h) == 0);
}

static JSValue f_same(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t a = 0, b = 0;
    if (argc < 2 || JS_ToInt32(c, &a, argv[0]) || JS_ToInt32(c, &b, argv[1])) return JS_FALSE;
    return JS_NewBool(c, secfield_same(a, b));
}

static JSValue f_check(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t h = 0;
    if (argc < 2 || JS_ToInt32(c, &h, argv[0]) || !JS_IsString(argv[1])) return JS_FALSE;
    const char *name = JS_ToCString(c, argv[1]);
    SecCheck rule = seccheck_rule(name);
    int strength = name && !strcmp(name, "strength");
    if (name) JS_FreeCString(c, name);
    if (strength) {                                     /* three numbers from lord-vault's estimate, or null */
        int score = 0, bits = 0, common = 0;
        if (secstrength(h, &score, &bits, &common)) return JS_NULL;
        JSValue o = JS_NewObject(c);
        JS_SetPropertyStr(c, o, "score", JS_NewInt32(c, score));
        JS_SetPropertyStr(c, o, "bits", JS_NewInt32(c, bits));
        JS_SetPropertyStr(c, o, "common", JS_NewBool(c, common));
        return o;
    }
    return JS_NewBool(c, rule && secfield_check(h, rule) == 1);
}

static JSValue f_paste(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    int32_t h = 0;
    if (argc < 1 || JS_ToInt32(c, &h, argv[0])) return JS_FALSE;
    return JS_NewBool(c, secfield_paste(h) == 0);
}

static JSValue f_caps(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewBool(c, secfield_caps());
}

static int (*usable_fn)(void);
void js_secfield_set_usable(int (*fn)(void)) { usable_fn = fn; }
static JSValue f_usable(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewBool(c, usable_fn && usable_fn());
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
    JS_CFUNC_DEF("add", 0, f_add),
    JS_CFUNC_DEF("focus", 1, f_focus),
    JS_CFUNC_DEF("same", 2, f_same),
    JS_CFUNC_DEF("check", 2, f_check),
    JS_CFUNC_DEF("paste", 1, f_paste),
    JS_CFUNC_DEF("caps", 0, f_caps),
    JS_CFUNC_DEF("usable", 0, f_usable),
};

void js_secfield_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_SetPropertyStr(c, lord, "secret", o);
}
