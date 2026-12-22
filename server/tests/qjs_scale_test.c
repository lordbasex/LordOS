/* qjs_scale_test.c — LordOS's QuickJS patches for big functions (third_party/quickjs/quickjs.c, GitHub #500):
 * find_var's index of a function's variables by name (vars_htab) and the frame's table of closure references
 * (var_ref_tab). A theme bundle is one esbuild IIFE whose top-level function holds tens of thousands of variables,
 * most of them captured by closures: without the patches its compile and its run were quadratic in that count (3.2 s
 * of a 4.4 s theme load headless, 0.8.10.2).
 *
 * Every check runs the same JavaScript in a small function (below both thresholds: the code paths of upstream QuickJS)
 * and in one padded with 300 more variables (the patched paths) and wants the same answer: closures sharing a
 * variable, a per-iteration `let` captured in a loop and closed at each iteration, a captured parameter and the
 * sloppy-mode arguments object mapped to it, `var` and function redeclarations, closures that outlive the frame, an
 * exception out of the frame, recursion, generators and async functions (no table), direct eval. Then the scale:
 * 40000 variables each captured by its own closure compile and run well under a second (seconds before). */
#include "quickjs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int fails;

/* processor time, not the wall clock: the suite runs beside other suites and builds */
static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

/* the script's result as a string (or "throw: …"), into out */
static void eval_str(JSContext *c, const char *src, char *out, size_t n) {
    JSValue v = JS_Eval(c, src, strlen(src), "<test>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(v)) {
        JSValue e = JS_GetException(c);
        const char *s = JS_ToCString(c, e);
        snprintf(out, n, "throw: %s", s ? s : "?");
        JS_FreeCString(c, s);
        JS_FreeValue(c, e);
        return;
    }
    JSContext *jc;
    while (JS_ExecutePendingJob(JS_GetRuntime(c), &jc) > 0) {}
    if (JS_IsObject(v)) {             /* a promise's result was kept in globalThis.out */
        JS_FreeValue(c, v);
        v = JS_Eval(c, "String(globalThis.out)", 22, "<out>", JS_EVAL_TYPE_GLOBAL);
    }
    const char *s = JS_ToCString(c, v);
    snprintf(out, n, "%s", s ? s : "?");
    JS_FreeCString(c, s);
    JS_FreeValue(c, v);
}

/* body: the function's code, run as (function (p, q) { <pad> body })(1, 2) */
static void check(const char *what, const char *body, const char *want) {
    char pad[300 * 24 + 1] = "", res[2][512];
    for (int i = 0; i < 300; i++) {
        char d[24];
        snprintf(d, sizeof d, "var pad%d = %d;", i, i);
        strcat(pad, d);
    }
    for (int big = 0; big < 2; big++) {
        size_t n = strlen(body) + strlen(pad) + 256;
        char *src = malloc(n);
        snprintf(src, n, "(function (p, q) { %s %s })(1, 2)", big ? pad : "", body);
        JSRuntime *rt = JS_NewRuntime();
        JSContext *c = JS_NewContext(rt);
        eval_str(c, src, res[big], sizeof res[big]);
        JS_FreeContext(c);
        JS_FreeRuntime(rt);
        free(src);
    }
    if (strcmp(res[0], want) || strcmp(res[1], want)) {
        printf("FAIL %s: small %s, big %s, want %s\n", what, res[0], res[1], want);
        fails++;
    }
}

static double scale(int n) {
    /* (function () { var v0 = 0; …; var fs = [function () { return v0++; }, …]; return …; })() */
    size_t cap = (size_t)n * 64 + 256;
    char *src = malloc(cap);
    size_t len = (size_t)snprintf(src, cap, "(function () {");
    for (int i = 0; i < n; i++) len += (size_t)snprintf(src + len, cap - len, "var v%d = %d;", i, i);
    len += (size_t)snprintf(src + len, cap - len, "var fs = [");
    for (int i = 0; i < n; i++) len += (size_t)snprintf(src + len, cap - len, "function () { return v%d++; },", i);
    len += (size_t)snprintf(src + len, cap - len, "]; var s = 0; for (var f of fs) s += f() + f(); return s; })()");
    JSRuntime *rt = JS_NewRuntime();
    JS_SetMaxStackSize(rt, 0);
    JSContext *c = JS_NewContext(rt);
    char res[128];
    double t0 = now_ms();
    eval_str(c, src, res, sizeof res);
    double ms = now_ms() - t0;
    /* sum over i of (i + i + 1) */
    char want[64];
    snprintf(want, sizeof want, "%.0f", (double)n * n);
    if (strcmp(res, want)) { printf("FAIL scale %d: %s, want %s\n", n, res, want); fails++; }
    printf("scale: %d variables captured: compiled and ran in %.1f ms of processor time\n", n, ms);
    JS_FreeContext(c);
    JS_FreeRuntime(rt);
    free(src);
    return ms;
}

int main(void) {
    check("closures share a variable",
          "var x = 1; var inc = function () { x++; }; var get = function () { return x; }; inc(); inc(); return get() + ',' + x;",
          "3,3");
    check("a per-iteration let in a loop",
          "var fs = []; for (let i = 0; i < 5; i++) fs.push(function () { return i; }); return fs.map(function (f) { return f(); }).join('');",
          "01234");
    check("a let in a block of a loop, captured twice",
          "var fs = []; for (var i = 0; i < 3; i++) { let j = i * 10; fs.push(function () { return j; }); fs.push(function () { return ++j; }); }"
          " return fs.map(function (f) { return f(); }).join(',');",
          "0,1,10,11,20,21");
    check("a let closed at each iteration, then the variable again",
          "var out = []; for (let k = 0; k < 3; k++) { var g = function () { return k; }; out.push(g()); k += 0; } return out.join('');",
          "012");
    check("a captured parameter and the arguments object",
          "var get = function () { return p; }; arguments[0] = 7; var a = get(); p = 9; return a + ',' + arguments[0] + ',' + get() + ',' + q;",
          "7,9,9,2");
    check("var and function redeclarations",
          "var r = []; var y = 1; var y; r.push(y); function f() { return 'a'; } function f() { return 'b'; } r.push(f()); var y = 3; r.push((function () { return y; })()); return r.join('');",
          "1b3");
    check("closures outlive the frame",
          "var mk = function () { var c = 0; return [function () { return ++c; }, function () { return c; }]; }; var a = mk(), b = mk();"
          " a[0](); a[0](); b[0](); return a[1]() + ',' + b[1]();",
          "2,1");
    check("an exception out of a frame with closures",
          "var keep; try { (function () { var z = 5; keep = function () { return z; }; throw new Error('x'); })(); } catch (e) {} return keep();",
          "5");
    check("recursion: each frame its own variables",
          "var fs = []; var rec = function (n) { var m = n; fs.push(function () { return m; }); if (n < 4) rec(n + 1); m = m * 2; }; rec(0);"
          " return fs.map(function (f) { return f(); }).join(',');",
          "0,2,4,6,8");
    check("a generator's captured variables",
          "var g = function* () { var w = 1; var f = function () { return w; }; yield f(); w = 2; yield f(); }; var it = g();"
          " return it.next().value + ',' + it.next().value;",
          "1,2");
    check("an async function's captured variables",
          "var a = async function () { var w = 1; var f = function () { return w; }; await null; w = 3; return f(); };"
          " return a().then(function (v) { globalThis.out = v; });",
          "3");
    check("direct eval reads and writes the frame's variables",
          "var e1 = 4; var f = function () { return e1; }; eval('e1 = e1 + 1'); return f() + ',' + eval('e1');",
          "5,5");
    check("a closure made before and after a block variable closes",
          "var fs = []; { let b = 1; fs.push(function () { return b; }); b = 2; } { let b = 3; fs.push(function () { return b; }); } return fs[0]() + fs[1]();",
          "5");
      /* 4 times the variables: about 4 times the time when linear, 16 when quadratic (13.5 s at 40,000 before #500) */
    double t1 = scale(10000), t4 = scale(40000);
    if (t4 > 8 * t1 + 100 || t4 > 5000) { printf("FAIL scale: %.1f ms for 10,000, %.1f ms for 40,000 (quadratic again?)\n", t1, t4); fails++; }
    if (fails) { printf("qjs-scale-test: %d failed\n", fails); return 1; }
    printf("qjs-scale-test: all passed\n");
    return 0;
}
