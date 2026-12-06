/* console_fmt_test.c — console.error of src/ui/js_prelude.h never prints an empty value.
 *
 * 2026-12-06: the desktop went black and shell.log said only "react (error): ". What React had caught was either
 * undefined or QuickJS's "no value" (a native function that returns JS_EXCEPTION without throwing anything: the
 * catch then gets a value whose typeof is 'unknown' and JSON.stringify gives undefined); the prelude's formatter
 * printed both as nothing. This runs the real prelude in QuickJS with such a native and checks what each value
 * prints, and runtime/rootguard.js's describeThrown on the same values (node can't make the "no value"). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "quickjs.h"
#include "ui/js_prelude.h"

static char last[4096];
static int fails;

static JSValue f_log(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    const char *s = argc > 0 ? JS_ToCString(c, argv[0]) : NULL;
    snprintf(last, sizeof last, "%s", s ? s : "(null)");
    if (s) JS_FreeCString(c, s);
    return JS_UNDEFINED;
}
static JSValue f_now(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return JS_NewFloat64(c, 0);
}
/* the bug the log hid: an exception returned, none thrown */
static JSValue f_silent(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)c; (void)this_val; (void)argc; (void)argv;
    return JS_EXCEPTION;
}

static void run(JSContext *c, const char *src) {
    JSValue r = JS_Eval(c, src, strlen(src), "<test>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(r)) {
        JSValue e = JS_GetException(c);
        const char *m = JS_ToCString(c, e);
        fprintf(stderr, "eval failed: %s\n  in: %s\n", m ? m : "?", src);
        if (m) JS_FreeCString(c, m);
        JS_FreeValue(c, e);
        fails++;
    }
    JS_FreeValue(c, r);
}

static void expect(JSContext *c, const char *what, const char *src, const char *want) {
    last[0] = 0;
    run(c, src);
    if (!strstr(last, want)) { printf("FAIL %s: got \"%s\", wanted it to contain \"%s\"\n", what, last, want); fails++; }
    else printf("ok   %s: %s\n", what, last);
}

int main(void) {
    JSRuntime *rt = JS_NewRuntime();
    JSContext *c = JS_NewContext(rt);
    JSValue g = JS_GetGlobalObject(c), lord = JS_NewObject(c);
    JS_SetPropertyStr(c, lord, "log", JS_NewCFunction(c, f_log, "log", 1));
    JS_SetPropertyStr(c, lord, "now", JS_NewCFunction(c, f_now, "now", 0));
    JS_SetPropertyStr(c, g, "lord", lord);
    JS_SetPropertyStr(c, g, "silent", JS_NewCFunction(c, f_silent, "silent", 0));
    JS_FreeValue(c, g);
    run(c, prelude);

    expect(c, "undefined", "try { throw undefined; } catch (e) { console.error('react (error):', e); }", "react (error): undefined");
    expect(c, "no value", "try { silent(); } catch (e) { console.error('react (error):', e); }", "react (error): <unknown>");
    expect(c, "empty Error", "console.error('x', new Error(''))", "x Error");
    expect(c, "TypeError", "console.error('x', new TypeError('bad'))", "x bad");
    expect(c, "function", "function boom() {} console.error('x', boom)", "x <function boom>");
    expect(c, "string", "console.error('x', 'y')", "x y");
    expect(c, "object", "console.error('x', { a: 1 })", "x {\"a\":1}");
    expect(c, "null", "console.error('x', null)", "x null");
    expect(c, "cycle", "const o = {}; o.o = o; console.error('x', o)", "x [object Object]");

    /* runtime/rootguard.js, as plain script (its exports made globals): the words for the same values */
    FILE *f = fopen("../runtime/rootguard.js", "r");
    if (!f) { printf("FAIL cannot read ../runtime/rootguard.js (run from server/)\n"); fails++; }
    else {
        static char src[65536];
        size_t n = fread(src, 1, sizeof src - 1, f);
        fclose(f);
        src[n] = 0;
        for (char *p = src; (p = strstr(p, "export ")); ) memset(p, ' ', 7);
        run(c, src);
        expect(c, "describe no value", "try { silent(); } catch (e) { lord.log(describeThrown(e)); }", "native lord.* call failed without an exception");
        expect(c, "describe undefined", "lord.log(describeThrown(undefined))", "undefined was thrown");
        expect(c, "describe empty Error", "lord.log(describeThrown(new Error('')))", "Error: (no message)");
    }

    printf("console-fmt: %s\n", fails ? "FAILED" : "all passed");
    JS_FreeContext(c);
    JS_FreeRuntime(rt);
    return fails ? 1 : 0;
}
