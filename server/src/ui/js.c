/* js.c — embedded QuickJS. Exposes the global `lord` object (create/modify nodes) and
 * provides setTimeout, requestAnimationFrame, console and performance, which React needs. */
#include "../app/apphost_bc.h"
#include <unistd.h>
#include "js.h"
#include "../ime.h"
#include "../wl/wl.h"
#include "../wl/wl_input.h"
#include "../keyboard.h"
#include "js_sys.h"
#include "ticket.h"
#include "js_term.h"
#include "js_pkg.h"
#include "../apps.h"
#include "js_sound.h"
#include "wave.h"
#include "js_monitor.h"
#include "js_sec.h"
#include "js_doc.h"
#include "js_print.h"
#include "js_vault.h"
#include "js_mail.h"
#include "js_sql.h"
#include "js_weather.h"
#include "js_sentinela.h"
#include "js_hands.h"
#include "js_secfield.h"
#include "js_brokersecret.h"
#include "js_brokersafe.h"
#include "js_safe.h"
#include "../safe/safe.h"
#include "../secret/secfield.h"
#include "../secret/seckeep.h"
#include "../droid/droidagent.h"
#include "../hands/hands.h"
#include "../term/term.h"
#include "js_err.h"
#include "js_studio.h"
#include "js_webapps.h"
#include "js_sftp.h"
#include "js_termconf.h"
#include "js_input.h"
#include "js_fw.h"
#include "js_backup.h"
#include "js_cloud.h"
#include "js_clean.h"
#include "js_lan.h"
#include "js_fileshare.h"
#include "js_rdesk.h"
#include "js_vm.h"
#include "js_guestwin.h"
#include "js_vmcli.h"
#include "js_broker.h"
#include "js_wasm.h"
#include "js_theme.h"
#include "logclean.h"
#include "js_err.h"
#include "themestore.h"
#include "../cube/aquacomm.h"
#include "../media/svgicon.h"
#include "../media/droidicon.h"
#include "js_net.h"
#include "js_media.h"
#include "js_wm.h"
#include "js_disk.h"
#include "../fsasync.h"
#include "../fsops.h"
#include "../fswatch.h"
#include "js_login.h"
#include "js_imager.h"
#include "js_logs.h"
#include "js_flatpak.h"
#include "js_android.h"
#include "js_androidstore.h"
#include "js_droidsys.h"
#include "js_droidcam.h"
#include "js_help.h"
#include "js_voice.h"
#include "js_spell.h"
#include "js_hw.h"
#include "portal.h"
#include "../wl/keygrab.h"
#include "../media/media.h"
#include "../sec/codesig.h"
#include "../wdog.h"
#include "stoporigin.h"
#include "ui.h"
#include "../term/term.h"
#include "lord_version.h"           /* build/gen: version, channel and build (Makefile) */

#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <sys/stat.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "quickjs.h"

static JSRuntime *rt;
static JSContext *ctx;
static void set_screen_displays(JSValue screen);

#include "js_cube.h"
#include "../cube/input.h"
#include "../cube/trigger.h"
#ifdef LORD_TEST_HOOKS
#include "../media/media_int.h"
#include <sys/socket.h>
#endif
#include "js_prelude.h"         /* the polyfills: console, timers, animation frames */

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

/* The last exception, kept short (its message and the first lines of its stack) for js_init_error() */
static char last_error[1024];

/* (security scan 0.8.9.6.2, F8) In a community session a theme's text reaches the log only cleaned and prefixed:
 * its lord.log and console lines, and an exception's message and stack (whatever realm threw: a theme's Error can
 * travel through LordOS's code), every line on its own with control characters neutralised (logclean.h), so no
 * line it writes can pass for another subsystem's. With the theme's code on the stack or in its realm the prefix
 * is "js: theme <id>: ". */
static char community_id[32];
static void log_prefix(JSContext *c, char *out, size_t n) {
    if (jst_active() && community_id[0] && (c == jst_realm() || jst_on_stack(c))) snprintf(out, n, "js: theme %s: ", community_id);
    else snprintf(out, n, "js: ");
}

static void dump_exception(JSContext *c) {
    JSValue e = JS_GetException(c);
    const char *msg = JS_ToCString(c, e);
    char pre[64];
    log_prefix(c, pre, sizeof pre);
    int clean = jst_active();
    if (clean) logclean_print(stderr, pre, msg ? msg : "(exception)");
    else fprintf(stderr, "js: %s\n", msg ? msg : "(exception)");
    snprintf(last_error, sizeof last_error, "%s", msg ? msg : "(exception)");
    if (msg) JS_FreeCString(c, msg);
    if (JS_IsObject(e)) {
        JSValue st = JS_GetPropertyStr(c, e, "stack");
        const char *s = JS_IsUndefined(st) ? NULL : JS_ToCString(c, st);
        if (s) {
            if (clean) logclean_print(stderr, pre, s);
            else fprintf(stderr, "%s\n", s);
            size_t used = strlen(last_error), lines = 0;
            for (const char *p = s; *p && lines < 6 && used + 2 < sizeof last_error; lines++) {
                size_t l = strcspn(p, "\n");
                int w = snprintf(last_error + used, sizeof last_error - used, "\n%.*s", (int)l, p);
                if (w < 0) break;
                used = strlen(last_error);
                p += l + (p[l] == '\n');
            }
            JS_FreeCString(c, s);
        }
        JS_FreeValue(c, st);
    }
    JS_FreeValue(c, e);
}

/* ---- the main-thread stall detector (docs/MAIN-THREAD.md) ----
 * Everything the desktop draws waits for the main thread, the pointer too: a JavaScript task that runs for 200 ms
 * stops the pointer for 200 ms. Every entry from C into JavaScript (an event, a timer tick, a frame, a reply, the
 * promise jobs after it) is timed with two clock reads; one that ran longer than STALL_MS is logged with what it
 * was, whose window it was for (__lordStallWho, runtime/events.js) and where the JavaScript was when it passed
 * STALL_MS (a stack sample taken from QuickJS's interrupt handler, every 10000 bytecode steps). Native lord.<ns>.*
 * calls are timed too (js_prof_wrap) and logged by name past SLOW_CALL_MS; layout and paint report through
 * js_stall_note (main.c). At most STALL_LINES lines per STALL_WINDOW_MS; the rest are counted. The counts are in
 * lord.stats() (stalls, stallWorstMs, slowCalls). LORD_STALL_MS overrides the threshold (tests). */
/* How long the desktop took to come (#500), for lord.stats(): the last theme's load (the session's start or a switch)
 * and its compile, and how long after lord-server started its first frame was on the display. */
static struct { double load_ms, compile_ms, shown_ms; } startup = { -1, -1, -1 };

#define STALL_MS 50
#define SLOW_CALL_MS 20
#define STALL_LINES 30
#define STALL_WINDOW_MS 10000

static struct {
    double limit;                        /* STALL_MS, or LORD_STALL_MS */
    int count, slow_calls, lines, dropped;
    double busy_js, busy_layout, busy_paint, max_run;   /* totals for lord.stats(true) (the perf driver) */
    double worst, window_at;
    int depth;                           /* nesting of timed entries: only the outermost one is timed */
    double t0;
    int sampled;
    char sample[384];                    /* where the JS was when it passed the limit */
} stall;

static double stall_limit(void) {
    if (stall.limit <= 0) {
        const char *e = getenv("LORD_STALL_MS");
        double v = e ? atof(e) : 0;
        stall.limit = v > 0 ? v : STALL_MS;
    }
    return stall.limit;
}

/* one line, rate-limited; kind: "js" "call" "layout" "paint" */
static void stall_line(const char *kind, const char *what, const char *who, const char *where, double ms) {
    double now = now_ms();
    if (now - stall.window_at > STALL_WINDOW_MS) {
        if (stall.dropped) fprintf(stderr, "lord-server: stall: %d more not logged\n", stall.dropped);
        stall.window_at = now;
        stall.lines = stall.dropped = 0;
    }
    if (stall.lines >= STALL_LINES) { stall.dropped++; return; }
    stall.lines++;
    fprintf(stderr, "lord-server: stall: %.1f ms %s %s%s%s%s%s\n", ms, kind, what ? what : "?",
            who && who[0] ? " [" : "", who && who[0] ? who : "", who && who[0] ? "]" : "",
            where && where[0] ? where : "");
}

void js_stall_note(const char *kind, const char *what, double ms) {
    if (kind[0] == 'l') stall.busy_layout += ms;
    else stall.busy_paint += ms;
    if (ms <= stall_limit()) return;
    stall.count++;
    if (ms > stall.worst) stall.worst = ms;
    stall_line(kind, what, NULL, NULL, ms);
}

/* QuickJS's interrupt handler: the first time a timed entry passes the limit, the JS stack (its innermost frames,
 * file names cut to their base name). Read straight from QuickJS's frames (JS_GetStackText, a LordOS patch): the
 * handler runs at any point of the interpreter (a loop's back edge, the entry of a call, inside a regex), and it
 * used to evaluate "new Error().stack" there, which compiled and ran JavaScript and made objects mid-instruction
 * once a second in a session with slow ticks. */
static void stall_sample(void) {
    if (!stall.depth || stall.sampled || !ctx || JS_HasException(ctx)) return;
    if (now_ms() - stall.t0 <= stall_limit()) return;
    stall.sampled = 1;
    JS_GetStackText(ctx, stall.sample, (int)sizeof stall.sample, 5);
}

/* A call from C (call_global_atom) and the promise jobs right after it (drain_jobs) are one run: React's
 * synchronous render after a click is a job. The call leaves the run open with its name; drain_jobs closes it, or
 * the next run does (a call with no jobs after it). */
static struct { int open; double t_end; JSAtom name; JSValue detail; } run;

/* Where the run in progress came from (hands.h HANDS_ORIGIN_*), for the security-state natives (prof_call): the agent's
 * when its input or a shell call made for it runs; the shell's for the main loop's timers and frames (each callback then
 * runs as what set it: the prelude's lord.__originSet) and a theme's start; other for any other call from C. Back to
 * other when the run ends, so a callback nobody classified (a JS_Call of another module) takes the sticky check. */
static int run_origin = HANDS_ORIGIN_OTHER;
/* the run's origin for a native that decides by it itself (hands_capture_on_refused): the agent's while its input is
 * delivered, as lord.__origin says */
int js_run_origin(void) { return hands_delivering() ? HANDS_ORIGIN_AGENT : run_origin; }
static int next_origin = -1;           /* what the next run that starts is (call_hot, eval), -1 by the rule above */
static int hot_call;                   /* inside __lordTick or __lordFrame: lord.__originSet is taken */
static int hot_worst;                  /* the most refused origin a callback of that call ran as: its promise jobs' */

static void js_run_finish(void);

static void js_run_begin(void) {
    if (stall.depth == 0 && run.open) js_run_finish();
    if (stall.depth++ == 0) {
        stall.t0 = now_ms(); stall.sampled = 0; stall.sample[0] = 0;
        run_origin = hands_delivering() ? HANDS_ORIGIN_AGENT : next_origin >= 0 ? next_origin : HANDS_ORIGIN_OTHER;
    }
    next_origin = -1;
}

/* the outermost call returned: the run stays open for its jobs (name and first argument kept) */
static void js_run_called(JSAtom name, int argc, JSValueConst *argv) {
    if (--stall.depth > 0) return;
    run.open = 1;
    run.t_end = now_ms();
    run.name = JS_DupAtom(ctx, name);
    /* what it was: its first argument when that is a name (__lordEvent's "up"), else the second (__lordWayland and
     * __lordTerm take a window or session id first, then the event: "title", "map", "output") */
    run.detail = argc > 0 && JS_IsString(argv[0]) ? JS_DupValue(ctx, argv[0])
               : argc > 1 && JS_IsNumber(argv[0]) && JS_IsString(argv[1]) ? JS_DupValue(ctx, argv[1]) : JS_UNDEFINED;
}

/* where: what the JS was doing when it passed the limit (the sample); who: __lordStallWho(what) */
static void stall_report(const char *what, const char *detail, double ms) {
    stall.count++;
    if (ms > stall.worst) stall.worst = ms;
    char who[160] = "", name[128];
    snprintf(name, sizeof name, "%s%s%s", what, detail ? " " : "", detail ? detail : "");
    /* whose it was: runtime/events.js knows the window under the last event and the timers that just ran */
    stall.depth++;                        /* this call is not a run of its own */
    JSValue g = JS_GetGlobalObject(ctx), f = JS_GetPropertyStr(ctx, g, "__lordStallWho");
    if (JS_IsFunction(ctx, f)) {
        JSValue arg = JS_NewString(ctx, what), r = JS_Call(ctx, f, g, 1, &arg);
        const char *s = JS_IsString(r) ? JS_ToCString(ctx, r) : NULL;
        if (s) { snprintf(who, sizeof who, "%s", s); JS_FreeCString(ctx, s); }
        if (JS_IsException(r)) JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, r);
        JS_FreeValue(ctx, arg);
    }
    JS_FreeValue(ctx, f);
    JS_FreeValue(ctx, g);
    stall.depth--;
    stall_line("js", name, who, stall.sample, ms);
}

static void js_run_finish(void) {
    if (!run.open) return;
    run.open = 0;
    run_origin = HANDS_ORIGIN_OTHER;
    double ms = run.t_end - stall.t0;
    stall.busy_js += ms;
    if (ms > stall.max_run) stall.max_run = ms;
    if (ms > stall_limit()) {
        const char *n = JS_AtomToCString(ctx, run.name);
        const char *d = JS_IsString(run.detail) ? JS_ToCString(ctx, run.detail) : NULL;
        stall_report(n ? n : "?", d, ms);
        if (d) JS_FreeCString(ctx, d);
        if (n) JS_FreeCString(ctx, n);
    }
    JS_FreeAtom(ctx, run.name);
    JS_FreeValue(ctx, run.detail);
    run.detail = JS_UNDEFINED;
}

/* a run that isn't a call_global_atom (js_wm_end, jobs with no call before them) */
static void js_run_end(const char *what, const char *detail) {
    if (--stall.depth > 0) return;
    run_origin = HANDS_ORIGIN_OTHER;
    double ms = now_ms() - stall.t0;
    stall.busy_js += ms;
    if (ms > stall.max_run) stall.max_run = ms;
    if (ms > stall_limit()) stall_report(what, detail, ms);
}

void js_stall_begin(void) { js_run_begin(); }
void js_stall_end(const char *what) { js_run_end(what, NULL); }

/* lord.<ns>.<fn>(): the native call, timed; data[0] the real function, data[1] its name ("pkg.apps"), data[2] its
 * policy for a community theme (js_theme.c): with the theme's code on the stack, a call its policy refuses throws */
/* ---- Hands (hands/hands.h): security-state natives refuse what an AI agent's input set off ----
 * While the agent's input is delivered or was the last input (hands_agent_recent), these never run: the vault, filling a
 * password into a terminal, the firewall's changes, permissions, administrator actions, Sentinela's blocklist, theme
 * trust and removal, signing keys, screen-sharing answers, Hands' own switch, power. A surface that misses its handsDeny
 * can't reopen them. lord.clipboard.get answers "" then while the clipboard holds a secret. Closed list, by name. */
#define hands_guard_of hands_native_guard        /* the closed list is hands.c's (tested by hands-test) */
static JSValue prof_call(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *data) {
    (void)magic;
    {
        int32_t hg = HANDS_G_NONE;
        JS_ToInt32(c, &hg, data[3]);
        /* a secret on the clipboard is nobody's to read while an agent is connected; the rest refuses when the agent's
         * input set it off */
        if (hg == HANDS_G_CLIP && hands_active() && term_clipboard_sensitive()) return JS_NewString(c, "");
        if (hg == HANDS_G_REFUSE && hands_origin_refused(run_origin)) {
            const char *n = JS_ToCString(c, data[1]);
            int admin = n && !strcmp(n, "admin.request");
            if (n) JS_FreeCString(c, n);
            /* lord.admin.request: only the closed catalog-wallpaper actions (hands.c hands_admin_allowed, maintainer-
             * approved 2026-11-26). Both values must already be strings: a primitive string can't change between this
             * check and f_admin_request reading it (an object's toString could) */
            if (admin) {
                int ok = 0;
                char act[48] = "";
                if (argc >= 2 && JS_IsString(argv[0]) && JS_IsString(argv[1])) {
                    size_t len = 0;
                    const char *a = JS_ToCString(c, argv[0]), *arg = JS_ToCStringLen(c, &len, argv[1]);
                    if (a) snprintf(act, sizeof act, "%s", a);
                    /* (levels) and they are `danger`: only a connection at level `full` (hands_admin_level_ok) */
                    ok = a && arg && hands_admin_allowed(a, arg, len) && hands_admin_level_ok();
                    if (a) JS_FreeCString(c, a);
                    if (arg) JS_FreeCString(c, arg);
                }
                /* one line, in the Hands log (shell.log): the action's name when it has an action's shape, and where the
                 * run came from (a native callback after the agent's input is "callback", not the agent's own run) */
                hands_admin_log(act, ok, hands_delivering() ? HANDS_ORIGIN_AGENT : run_origin);
                if (!ok) return js_throw_code(c, "hands.refused", NULL);
            } else {
                const char *n = JS_ToCString(c, data[1]);
                fprintf(stderr, "js: hands: lord.%s refused (an AI agent's input)\n", n ? n : "?");
                if (n) JS_FreeCString(c, n);
                return js_throw_code(c, "hands.refused", NULL);
            }
        }
    }
    if (jst_active()) {
        int32_t pol = JST_DENY;
        JS_ToInt32(c, &pol, data[2]);
        if (pol == JST_NODE_PROP && jst_prop_guard(c, argc, argv)) return JS_EXCEPTION;
        if (pol != JST_ALLOW && jst_on_stack(c)) {
            const char *n = JS_ToCString(c, data[1]);
            int r = jst_check(c, pol, n ? n : "?", argc, argv);
            if (n) JS_FreeCString(c, n);
            if (r) return JS_EXCEPTION;
        }
    }
    double t0 = now_ms();
    int was = droidagent_late(js_run_origin() >= HANDS_ORIGIN_AGENT);   /* what it sends to Android is as this run is */
    JSValue r = JS_Call(c, data[0], this_val, argc, argv);
    droidagent_back(was);
    double ms = now_ms() - t0;
    if (ms > SLOW_CALL_MS) {
        stall.slow_calls++;
        const char *n = JS_ToCString(c, data[1]);
        /* past the stall limit, also who called it (its caller's frames; the native's own frame is "native"), so a
         * slow call at session start names the module that made it (QA 0.8.9.6.2: fs.recent, vm.list, pkg.available) */
        char where[384] = "";
        if (ms > stall_limit()) JS_GetStackText(c, where, (int)sizeof where, 5);
        stall_line("call", n ? n : "?", NULL, where, ms);
        if (n) JS_FreeCString(c, n);
    }
    return r;
}

/* Every function of every lord.<ns> object (and one level below: lord.settings.x, lord.fs.trash.y) is replaced by a
 * timed one with the same length. Done once the native API is complete, before any JavaScript runs. In a community
 * theme's session (js_theme.c) the functions of lord itself (setStyle, createNode…) are wrapped too, for the guard. */
static void prof_wrap_obj(JSContext *c, JSValueConst obj, const char *prefix, int level) {
    JSPropertyEnum *props = NULL;
    uint32_t n = 0;
    if (JS_GetOwnPropertyNames(c, &props, &n, obj, JS_GPN_STRING_MASK)) return;
    for (uint32_t i = 0; i < n; i++) {
        JSPropertyDescriptor d;
        int has = JS_GetOwnProperty(c, &d, obj, props[i].atom);
        if (has <= 0) continue;
        int data_prop = !(d.flags & JS_PROP_GETSET);
        const char *key = JS_AtomToCString(c, props[i].atom);
        char name[96];
        snprintf(name, sizeof name, "%s%s%s", prefix, prefix[0] ? "." : "", key ? key : "?");
        if (data_prop && JS_IsFunction(c, d.value) && (level > 0 || jst_active())) {
            int len = 0;
            JSValue l = JS_GetPropertyStr(c, d.value, "length");
            JS_ToInt32(c, &len, l);
            JS_FreeValue(c, l);
            JSValue data[4] = { d.value, JS_NewString(c, name), JS_NewInt32(c, jst_policy(name)), JS_NewInt32(c, hands_guard_of(name)) };
            JSValue w = JS_NewCFunctionData(c, prof_call, len, 0, 4, data);
            JS_FreeValue(c, data[1]);
            JS_DefinePropertyValue(c, obj, props[i].atom, w, d.flags & (JS_PROP_WRITABLE | JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE));
        } else if (data_prop && JS_IsObject(d.value) && !JS_IsFunction(c, d.value) && !JS_IsArray(c, d.value) && level < 2) {
            prof_wrap_obj(c, d.value, name, level + 1);
        }
        if (key) JS_FreeCString(c, key);
        JS_FreeValue(c, d.value);
        JS_FreeValue(c, d.getter);
        JS_FreeValue(c, d.setter);
    }
    for (uint32_t i = 0; i < n; i++) JS_FreeAtom(c, props[i].atom);
    js_free(c, props);
}

int js_stall_count(void) { return stall.count; }
void js_busy_totals(double *js, double *layout, double *paint) { *js = stall.busy_js; *layout = stall.busy_layout; *paint = stall.busy_paint; }

const char *js_init_error(void) { return last_error; }

/* >0 while promise jobs run (drain_jobs, js_wm.c): a job queued before a person's click, or an await after it, is not that
 * click's own run (js_androidstore.c js_androidstore_person_now) */
static int jobs_depth;
int js_in_jobs(void) { return jobs_depth > 0; }
void js_jobs_mark(int on) { jobs_depth += on ? 1 : (jobs_depth > 0 ? -1 : 0); }

static void drain_jobs(void) {
    JSContext *c;
    int r;
    if (!JS_IsJobPending(rt)) { if (stall.depth == 0) js_run_finish(); return; }
    int cont = stall.depth == 0 && run.open;          /* the jobs of the call that just returned: the same run */
    if (cont) stall.depth++;
    else js_run_begin();
    jobs_depth++;
    while ((r = JS_ExecutePendingJob(rt, &c)) != 0)
        if (r < 0) dump_exception(c);
    jobs_depth--;
    if (cont) { stall.depth--; run.t_end = now_ms(); js_run_finish(); }
    else js_run_end("jobs", NULL);
}

static Node *arg_node(JSContext *c, JSValueConst v) {
    int32_t id;
    if (JS_ToInt32(c, &id, v)) return NULL;
    return node_get(id);
}

/* ---- native functions: lord.* ---- */

static JSValue f_create_node(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc;
    const char *t = JS_ToCString(c, argv[0]);
    if (!t) return JS_EXCEPTION;
    int type = !strcmp(t, "text") ? NODE_TEXT : !strcmp(t, "image") ? NODE_IMAGE
             : !strcmp(t, "raw") ? NODE_RAW : !strcmp(t, "terminal") ? NODE_TERM
             : !strcmp(t, "surface") ? NODE_SURFACE : !strcmp(t, "media") ? NODE_MEDIA
             : !strcmp(t, "wave") ? NODE_WAVE : NODE_VIEW;
    JS_FreeCString(c, t);
    Node *n = node_new(type);
    if (n && type == NODE_WAVE && !(n->wave = wave_conf_new())) { node_destroy(n); n = NULL; }
    return n ? JS_NewInt32(c, n->id) : JS_ThrowOutOfMemory(c);
}

static JSValue f_set_text(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc;
    Node *n = arg_node(c, argv[0]);
    const char *s = JS_ToCString(c, argv[1]);
    if (n && s) node_set_text(n, s);
    if (s) JS_FreeCString(c, s);
    return JS_UNDEFINED;
}

/* "js: unsupported style '<key>'" is logged once per key: a style sent every frame (an animation) would otherwise
 * write a line per frame. The first STYLE_WARN_MAX keys are remembered (compared on their first
 * STYLE_WARN_KEY - 1 bytes); the next new one is logged with a note that further unknown keys are not, and
 * nothing after it. Main thread only (setStyle runs there). */
#define STYLE_WARN_MAX 64
#define STYLE_WARN_KEY 48

static void style_warn(const char *key) {
    static char seen[STYLE_WARN_MAX][STYLE_WARN_KEY];
    static int nseen;                   /* STYLE_WARN_MAX + 1 once the last line was written */
    for (int i = 0; i < nseen && i < STYLE_WARN_MAX; i++)
        if (!strncmp(seen[i], key, STYLE_WARN_KEY - 1)) return;
    if (nseen > STYLE_WARN_MAX) return;
    if (nseen == STYLE_WARN_MAX) {
        fprintf(stderr, "js: unsupported style '%s' (further unknown style keys are not logged)\n", key);
        nseen++;
        return;
    }
    snprintf(seen[nseen++], STYLE_WARN_KEY, "%s", key);
    fprintf(stderr, "js: unsupported style '%s'\n", key);
}

/* Reading a JS value can run the caller's code (a getter, a Proxy trap, valueOf), and that code can lord.destroy() the
 * node. So every value that may be an object is read before the node is looked up, and the node pointer is never held
 * across such a read (Claude Security, 0.8.9: setProp 'wave' and setStyle 'gradient'). */
static JSValue f_set_style(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc;
    const char *key = JS_ToCString(c, argv[1]);
    JSValueConst v = argv[2];
    double grad[3] = {180, 0, 0};
    int grad_on = 0;
    if (key && !strcmp(key, "gradient") && JS_IsArray(c, v)) {
        grad_on = 1;
        for (int i = 0; i < 3; i++) {
            JSValue e = JS_GetPropertyUint32(c, v, (uint32_t)i);
            if (JS_IsNumber(e)) JS_ToFloat64(c, &grad[i], e);
            JS_FreeValue(c, e);
        }
    }
    Node *n = arg_node(c, argv[0]);
    if (!n || !key) { if (key) JS_FreeCString(c, key); return JS_UNDEFINED; }
    int err = 0;
    Style before = n->s;
    StyleExt ext_before;
    if (n->s.ext) memcpy(&ext_before, n->s.ext, STYLE_EXT_VALUES);
    if (!strcmp(key, "gradient")) {
        if (grad_on) {
            n->s.has_gradient = 1;
            n->s.grad_angle = (float)grad[0];
            n->s.grad_from = (uint32_t)(int64_t)grad[1];
            n->s.grad_to = (uint32_t)(int64_t)grad[2];
        } else n->s.has_gradient = 0;
    } else if (JS_IsUndefined(v) || JS_IsNull(v)) {
        err = style_reset(&n->s, key);
    } else if (JS_IsNumber(v)) {
        double d;
        JS_ToFloat64(c, &d, v);
        err = style_set_number(&n->s, key, d);
    } else if (JS_IsString(v)) {
        const char *s = JS_ToCString(c, v);
        err = s ? style_set_string(&n->s, key, s) : -1;
        if (s) JS_FreeCString(c, s);
    }
    if (err) style_warn(key);
    JS_FreeCString(c, key);
    node_restyled(n, &before, before.ext ? &ext_before : NULL);     /* node.c (engine-test does the same) */
    return JS_UNDEFINED;
}

/* A picture on another computer's file system, whole (image_far_read, on the thumbnails' worker): the image cache decodes it from
 * memory. An Android app's exported icon isn't one, by any path (media/droidicon.h) */
#define FAR_PICTURE_MAX (128u << 20)
typedef struct { unsigned char *b; size_t len; char path[]; } FarPicture;
static void far_picture_read(void *arg) {
    FarPicture *f = arg;
    struct stat st;
    int fd = open(f->path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= FAR_PICTURE_MAX && !droidicon_fd_refused(fd) &&
        (f->b = malloc((size_t)st.st_size))) {
        ssize_t r;
        while (f->len < (size_t)st.st_size && ((r = read(fd, f->b + f->len, (size_t)st.st_size - f->len)) > 0 || (r < 0 && errno == EINTR))) if (r > 0) f->len += (size_t)r;
    }
    close(fd);
}
static void far_picture_free(void *arg) { FarPicture *f = arg; free(f->b); free(f); }
static unsigned char *far_picture(const char *path, size_t *len, int *away) {
    FarPicture *f = calloc(1, sizeof *f + strlen(path) + 1);
    if (!f) return NULL;
    strcpy(f->path, path);
    if (fsfar_call(path, far_picture_read, f, far_picture_free)) { *away = 1; return NULL; }
    unsigned char *b = f->b;
    *len = f->len;
    free(f);
    return b;
}

static JSValue f_set_prop(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc;
    const char *key = JS_ToCString(c, argv[1]);         /* before the node: see f_set_style */
    Node *n = arg_node(c, argv[0]);
    if (n && key && !strcmp(key, "src")) {
        image_release(n->img);
        n->img = NULL;
        const char *src = JS_IsString(argv[2]) ? JS_ToCString(c, argv[2]) : NULL;
        if (src) {
            char path[2048];
            /* "thumb:<px>[:<stamp>]:<absolute path | asset:path>": a picture shown small (Files, the file dialog), decoded off this thread to
             * fit px x px (image.c): a folder of photos never holds full-size pictures or waits on a slow disk */
            const char *num = !strncmp(src, "thumb:", 6) ? src + 6 : NULL;
            size_t nl = num ? strspn(num, "0123456789") : 0;
            /* "svg:<px>:<rrggbb|->:<absolute path>" (sdk/iconsrc.js) and any .svg file: drawn by lord-media, never
             * parsed here (media/svgicon.c); empty until it answers */
            int svg = !num && !strncmp(src, "svg:", 4);
            size_t sl = strlen(src);
            if (svg) {
                /* "svg:<px>:<hex>:asset:<path>": an icon of LordOS's own assets, tinted like a symbolic one (Machines'
                 * sidebar and toolbar glyphs); never "..", never outside the assets folder */
                const char *as = strstr(src, ":asset:");
                char spec[2300];
                if (as && !strstr(as, "..") && (size_t)(as - src) < 40 &&
                    snprintf(spec, sizeof spec, "%.*s:%s/%s", (int)(as - src), src, js_sys_assets(), as + 7) < (int)sizeof spec)
                    n->img = svgicon_get_spec(spec);
                else n->img = svgicon_get_spec(src);
            }
            else if (num) {
                /* an optional ":<stamp>" after the size, the file's "<mtime>.<size>" (sdk/filekinds.js thumbSrc): a
                 * picture replaced under the same name gets its own thumbnail (GitHub #180). The path starts with '/'. */
                const char *rest = nl && nl <= 5 && num[nl] == ':' ? num + nl + 1 : NULL;
                char stamp[IMG_STAMP_MAX + 1] = "";
                size_t vl = rest && rest[0] != '/' ? strspn(rest, "0123456789.") : 0;
                if (vl && vl <= IMG_STAMP_MAX && rest[vl] == ':' && rest[vl + 1] == '/') {
                    memcpy(stamp, rest, vl);
                    stamp[vl] = 0;
                    rest += vl + 1;
                }
                /* the path may also be an "asset:" one (0.8.9: Workspaces' wallpaper slideshow decodes the next picture
                 * off this thread, sdk/slideshow.jsx) */
                if (rest && rest[0] == '/') n->img = fsfar_mount(rest, NULL, 0) ? image_get_far(rest, atoi(num), stamp)
                                                      : droidicon_path_refused(rest) ? NULL : image_get_thumb(rest, atoi(num), stamp);
                else if (rest && !strncmp(rest, "asset:", 6) && !strstr(rest, "..")) {
                    snprintf(path, sizeof path, "%s/%s", js_sys_assets(), rest + 6);
                    n->img = image_get_thumb(path, atoi(num), stamp);
                }
            } else if (src[0] == '/') snprintf(path, sizeof path, "%s", src);
            else if (!strncmp(src, "asset:", 6) && !strstr(src, "..")) snprintf(path, sizeof path, "%s/%s", js_sys_assets(), src + 6);
            else snprintf(path, sizeof path, "%s/%s", ui.theme_dir, src);
            /* "android:<package>": an Android app's icon, re-encoded by lord-media (media/droidicon.c); the exported
             * file itself is never a picture here, by any path */
            int droid = !num && !svg && !strncmp(src, "android:", 8);
            if (droid) n->img = droidicon_get_spec(src);
            else if (!num && !svg && fsfar_mount(path, NULL, 0))        /* the same check, once a worker has it open (far_picture) */
                n->img = sl > 4 && !strcmp(src + sl - 4, ".svg") ? NULL : image_get_far(path, 0, NULL);
            else if (!num && !svg && !droidicon_path_refused(path))
                n->img = sl > 4 && !strcmp(src + sl - 4, ".svg") ? svgicon_get(path, SVGICON_DEFAULT_SIDE, -1) : image_get(path);
            JS_FreeCString(c, src);
        }
        node_invalidate(n);
    } else if (n && key && !strcmp(key, "pixels") && n->type == NODE_IMAGE) {
        /* { width, height, data: ArrayBuffer | Uint8Array | Uint8ClampedArray (RGBA) } */
        int32_t w = 0, h = 0;
        JSValue wv = JS_GetPropertyStr(c, argv[2], "width"), hv = JS_GetPropertyStr(c, argv[2], "height");
        JSValue dv = JS_GetPropertyStr(c, argv[2], "data");
        JS_ToInt32(c, &w, wv);
        JS_ToInt32(c, &h, hv);
        size_t len = 0, off = 0, el = 0;
        uint8_t *data = JS_GetArrayBuffer(c, &len, dv);
        if (!data) {
            JS_FreeValue(c, JS_GetException(c));
            JSValue ab = JS_GetTypedArrayBuffer(c, dv, &off, &len, &el);
            if (JS_IsException(ab)) JS_FreeValue(c, JS_GetException(c));
            else {
                size_t abl = 0;
                uint8_t *base = JS_GetArrayBuffer(c, &abl, ab);
                if (base && off + len <= abl) data = base + off;
                JS_FreeValue(c, ab);
            }
        }
        if (data && w > 0 && h > 0 && w <= 4096 && h <= 4096 && len >= (size_t)w * h * 4) {
            Image *img = image_pixels(n->img, w, h, data);
            n->img = img;
        } else if (!JS_IsUndefined(argv[2]) && !JS_IsNull(argv[2])) fprintf(stderr, "js: invalid pixels (%dx%d, %zu bytes)\n", w, h, len);
        JS_FreeValue(c, wv);
        JS_FreeValue(c, hv);
        JS_FreeValue(c, dv);
        node_invalidate(n);
    } else if (n && key && !strcmp(key, "session") && n->type == NODE_TERM) {
        int32_t id = 0;
        if (JS_IsNumber(argv[2])) JS_ToInt32(c, &id, argv[2]);
        n->term = id;
        Session *s = term_get(id);
        if (s) s->node = n->id;
        node_invalidate(n);
    } else if (n && key && !strcmp(key, "crop") && n->type == NODE_MEDIA) {
        /* [x, y, w, h] in the source picture's pixels: the node shows that part (Machines' apps mode); null: all of it */
        double v[4];
        int ok = JS_IsArray(c, argv[2]);
        for (int i = 0; i < 4 && ok; i++) {
            JSValue e = JS_GetPropertyUint32(c, argv[2], (uint32_t)i);
            ok = JS_IsNumber(e) && !JS_ToFloat64(c, &v[i], e) && v[i] == v[i] && v[i] > -65536 && v[i] < 65536;
            JS_FreeValue(c, e);
        }
        n = arg_node(c, argv[0]);               /* the reads above can run getters (see f_set_style) */
        if (n && n->type == NODE_MEDIA) {
            if (ok && v[2] >= 1 && v[3] >= 1) {
                if (!n->crop) n->crop = malloc(4 * sizeof(float));
                if (n->crop) for (int i = 0; i < 4; i++) n->crop[i] = (float)v[i];
            } else { free(n->crop); n->crop = NULL; }
            node_invalidate(n);
        }
    } else if (n && key && !strcmp(key, "media") && n->type == NODE_MEDIA) {
        int32_t id = 0;                     /* lord.media source (video, photo, screenshot, camera) */
        if (JS_IsNumber(argv[2])) JS_ToInt32(c, &id, argv[2]);
        js_media_node(n, id);
        node_invalidate(n);
    } else if (n && key && !strcmp(key, "wave") && n->type == NODE_WAVE && n->wave && JS_IsObject(argv[2])) {
        /* the look of <SoundWave>: { lines, colors: [0xRRGGBB × 3], gain, hideIdle } (sdk/deskwidgets.jsx). The
         * property reads can run the caller's getters, which may destroy the node: read everything first, then
         * look the node up again by its id (see f_set_style). */
        int nid = n->id;
        uint64_t serial = n->serial;           /* ids are reused; the serial never is */
        double d, lines = -1, gain = -1, col[3] = { -1, -1, -1 };
        int hide = -1;
        JSValue v = JS_GetPropertyStr(c, argv[2], "lines");
        if (JS_IsNumber(v) && !JS_ToFloat64(c, &d, v) && d >= 2 && d <= 24) lines = d;
        JS_FreeValue(c, v);
        v = JS_GetPropertyStr(c, argv[2], "gain");
        if (JS_IsNumber(v) && !JS_ToFloat64(c, &d, v) && d >= 0.25 && d <= 3) gain = d;
        JS_FreeValue(c, v);
        v = JS_GetPropertyStr(c, argv[2], "hideIdle");
        if (JS_IsBool(v)) hide = JS_ToBool(c, v);
        JS_FreeValue(c, v);
        v = JS_GetPropertyStr(c, argv[2], "colors");
        for (uint32_t i = 0; i < 3 && JS_IsArray(c, v); i++) {
            JSValue e = JS_GetPropertyUint32(c, v, i);
            if (JS_IsNumber(e) && !JS_ToFloat64(c, &d, e) && d >= 0 && d <= 0xffffff) col[i] = d;
            JS_FreeValue(c, e);
        }
        JS_FreeValue(c, v);
        n = node_ref(nid, serial);
        if (n && n->type == NODE_WAVE && n->wave) {
            WaveConf *w = n->wave;
            if (lines >= 0) w->lines = (int)lines;
            if (gain >= 0) w->gain = (float)gain;
            if (hide >= 0) w->hide_idle = hide;
            for (int i = 0; i < 3; i++) if (col[i] >= 0) w->col[i] = (uint32_t)col[i];
            wave_conf_changed(w);
            node_invalidate(n);
        }
    } else if (n && key && !strcmp(key, "protected")) {
        n->protect = JS_ToBool(c, argv[2]) ? 1 : 0;     /* protected window (wm.setProtected) */
        node_invalidate(n);
    } else if (n && key && !strcmp(key, "handsDeny")) {
        /* out of an AI agent's reach (hands/hands.h): 'person' a person-only surface the person may lend for one window
         * (2); any other true value never (1) */
        /* 'never' (3): what no Hands level opens (Hands' own page and prompts, the Passwords app, permission sheets) */
        int lend = 0, never = 0;
        if (JS_IsString(argv[2])) {
            const char *v = JS_ToCString(c, argv[2]);
            lend = v && !strcmp(v, "person");
            never = v && !strcmp(v, "never");
            if (v) JS_FreeCString(c, v);
            n = arg_node(c, argv[0]);
        }
        if (n) n->hands_deny = never ? 3 : lend ? 2 : JS_ToBool(c, argv[2]) ? 1 : 0;
    } else if (n && key && !strcmp(key, "handsFinal")) {
        /* the final step's control (Restore, Delete…): never an agent's click or key; 'auto' only in a person-only surface */
        int aut = 0;
        if (JS_IsString(argv[2])) {
            const char *v = JS_ToCString(c, argv[2]);
            aut = v && !strcmp(v, "auto");
            if (v) JS_FreeCString(c, v);
            n = arg_node(c, argv[0]);
        }
        if (n) n->hands_final = aut ? 2 : JS_ToBool(c, argv[2]) ? 1 : 0;
    } else if (n && key && !strcmp(key, "handsFinalWhy")) {
        /* only the reason said for a final control: never makes anything final or less final */
        int w = 0;
        if (JS_IsString(argv[2])) {
            const char *v = JS_ToCString(c, argv[2]);
            w = v && !strcmp(v, "person-only") ? 1 : v && !strcmp(v, "hidden-from-agent") ? 2 : 0;
            if (v) JS_FreeCString(c, v);
            n = arg_node(c, argv[0]);
        }
        if (n) n->hands_final_why = (uint8_t)w;
    } else if (n && key && !strcmp(key, "handsPopup")) {
        /* a menu or list drawn in place that takes the keys while it shows (handsmark.h hands_popup_why) */
        /* 'panel': a surface of LordOS's own that is no menu (a status item's panel, the app switcher): classified, asked
         * for its marks as any surface, its final controls at their press (2) */
        int panel = 0;
        if (JS_IsString(argv[2])) {
            const char *v = JS_ToCString(c, argv[2]);
            panel = v && !strcmp(v, "panel");
            if (v) JS_FreeCString(c, v);
            n = arg_node(c, argv[0]);
        }
        /* never a community theme's own node: 'panel' is LordOS's word for its own surfaces; a theme's stays what it
         * was without it, unclassified (it may say handsPopup true: a menu, asked for its rows) */
        if (n && panel && n->theme_own) n->hands_popup = 0;
        else if (n) n->hands_popup = panel ? 2 : JS_ToBool(c, argv[2]) ? 1 : 0;
    } else if (n && key && !strcmp(key, "handsSelected")) {
        /* the row a search surface's Enter runs (handsmark.h hands_popup_enter_why) */
        n->hands_selected = JS_ToBool(c, argv[2]) ? 1 : 0;
    } else if (n && key && !strcmp(key, "cubeTrigger")) {
        /* the shell's own control that opens the cube (cube/trigger.h): a community theme can set it only on its own
         * nodes (js_theme.c, setProp) */
        int key = 0;
        if (JS_IsString(argv[2])) {         /* 'key': the keyboard's highlighted menu row (Enter or Space chooses it) */
            const char *v = JS_ToCString(c, argv[2]);
            key = v && !strcmp(v, "key");
            if (v) JS_FreeCString(c, v);
            n = arg_node(c, argv[0]);       /* (the string's conversion may have run code: look the node up again) */
        }
        if (n) n->cube_trigger = key ? CUBE_TRIGGER_KEY : JS_ToBool(c, argv[2]) ? CUBE_TRIGGER_PRESS : 0;
    } else if (n && key && !strcmp(key, "surface") && n->type == NODE_SURFACE) {
        int32_t id = 0;                     /* window of a Wayland app (wl/wl.c) */
        if (JS_IsNumber(argv[2])) JS_ToInt32(c, &id, argv[2]);
        n->term = id;
        node_invalidate(n);
    } else if (n && key && !strcmp(key, "preview") && n->type == NODE_SURFACE) {
        n->surface_preview = (uint8_t)JS_ToBool(c, argv[2]);
    }
    if (key) JS_FreeCString(c, key);
    return JS_UNDEFINED;
}

static JSValue f_append(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc;
    Node *p = arg_node(c, argv[0]), *ch = arg_node(c, argv[1]);
    if (p && ch) node_append(p, ch);
    return JS_UNDEFINED;
}

static JSValue f_insert_before(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc;
    Node *p = arg_node(c, argv[0]), *ch = arg_node(c, argv[1]), *b = arg_node(c, argv[2]);
    if (p && ch) node_insert_before(p, ch, b);
    return JS_UNDEFINED;
}

static JSValue f_remove(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc;
    Node *ch = arg_node(c, argv[1]);
    if (ch) node_detach(ch);
    return JS_UNDEFINED;
}

static JSValue f_destroy(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc;
    Node *n = arg_node(c, argv[0]);
    if (n) node_destroy(n);
    return JS_UNDEFINED;
}

static JSValue f_set_root(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc;
    ui.root = arg_node(c, argv[0]);
    ui.dirty = 1;
    return JS_UNDEFINED;
}

static JSValue f_get_layout(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc;
    Node *n = arg_node(c, argv[0]);
    JSValue a = JS_NewArray(c);
    if (n) {
        JS_SetPropertyUint32(c, a, 0, JS_NewFloat64(c, n->ax));
        JS_SetPropertyUint32(c, a, 1, JS_NewFloat64(c, n->ay));
        JS_SetPropertyUint32(c, a, 2, JS_NewFloat64(c, n->w));
        JS_SetPropertyUint32(c, a, 3, JS_NewFloat64(c, n->h));
    }
    return a;
}

static JSValue f_now(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return JS_NewFloat64(c, now_ms());
}

static JSValue f_log(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc;
    const char *s = JS_ToCString(c, argv[0]);
    if (!s) return JS_UNDEFINED;
    if (jst_active()) {                  /* a community session: line by line, cleaned, the theme's prefixed (F8) */
        char pre[64];
        log_prefix(c, pre, sizeof pre);
        logclean_print(stderr, pre, s);
    } else fprintf(stderr, "js: %s\n", s);
    JS_FreeCString(c, s);
    return JS_UNDEFINED;
}

/* Metrics for the theme (e.g. the "About" window). */
static JSValue f_stats(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    long pages = 0, rss = 0;
    FILE *f = fopen("/proc/self/statm", "r");
    if (f) { if (fscanf(f, "%ld %ld", &pages, &rss) != 2) rss = 0; fclose(f); }
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "rssKB", JS_NewInt64(c, rss * 4));
    JS_SetPropertyStr(c, o, "jsKB", JS_NewInt64(c, (int64_t)(JS_GetMallocSize(rt) / 1024)));
    JS_SetPropertyStr(c, o, "nodes", JS_NewInt32(c, node_count()));
    JS_SetPropertyStr(c, o, "layoutMs", JS_NewFloat64(c, ui.layout_ms));
    JS_SetPropertyStr(c, o, "paintMs", JS_NewFloat64(c, ui.paint_ms));
    JS_SetPropertyStr(c, o, "stalls", JS_NewInt32(c, stall.count));             /* main-thread pauses past STALL_MS */
    JS_SetPropertyStr(c, o, "stallWorstMs", JS_NewFloat64(c, stall.worst));
    JS_SetPropertyStr(c, o, "slowCalls", JS_NewInt32(c, stall.slow_calls));
    /* #500: how long the desktop took to come; null when not known (no display yet, headless) */
    JSValue st = JS_NewObject(c);
    JS_SetPropertyStr(c, st, "themeLoadMs", startup.load_ms >= 0 ? JS_NewFloat64(c, startup.load_ms) : JS_NULL);
    JS_SetPropertyStr(c, st, "themeCompileMs", startup.compile_ms >= 0 ? JS_NewFloat64(c, startup.compile_ms) : JS_NULL);
    JS_SetPropertyStr(c, st, "shownMs", startup.shown_ms >= 0 ? JS_NewFloat64(c, startup.shown_ms) : JS_NULL);
    JS_SetPropertyStr(c, o, "startup", st);
    int32_t more = 0;
    if (argc > 0) JS_ToInt32(c, &more, argv[0]);
    if (more >= 1) {                    /* lord.stats(1): the main thread's busy totals and longest run since the last such call */
        JS_SetPropertyStr(c, o, "busyJsMs", JS_NewFloat64(c, stall.busy_js));
        JS_SetPropertyStr(c, o, "busyLayoutMs", JS_NewFloat64(c, stall.busy_layout));
        JS_SetPropertyStr(c, o, "busyPaintMs", JS_NewFloat64(c, stall.busy_paint));
        JS_SetPropertyStr(c, o, "maxRunMs", JS_NewFloat64(c, stall.max_run));
        stall.max_run = 0;
    }
    if (more >= 2) {                    /* lord.stats(2): the heap after a full collection (takes a while) */
        JS_RunGC(rt);
        JSMemoryUsage u;
        JS_ComputeMemoryUsage(rt, &u);
        JS_SetPropertyStr(c, o, "jsUsedKB", JS_NewInt64(c, (int64_t)(u.memory_used_size >> 10)));
        JS_SetPropertyStr(c, o, "jsObjects", JS_NewInt64(c, (int64_t)u.obj_count));
        JS_SetPropertyStr(c, o, "jsMallocKB", JS_NewInt64(c, (int64_t)(u.malloc_size >> 10)));
    }
    return o;
}

/* lord.__origin() and lord.__originSet(o): the prelude's timers and animation frames keep the origin of the run that set
 * them and run as it (hands.h HANDS_ORIGIN_*). The prelude takes both and deletes them from lord before any bundle runs.
 * __originSet is taken only inside the main loop's __lordTick or __lordFrame, never lowers what the agent's delivered
 * input is, and can't name anything but the three origins. */
static JSValue f_origin(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return JS_NewInt32(c, hands_delivering() ? HANDS_ORIGIN_AGENT : run_origin);
}
static JSValue f_origin_set(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    int32_t o = HANDS_ORIGIN_OTHER;
    if (!hot_call || argc < 1 || JS_ToInt32(c, &o, argv[0])) return JS_UNDEFINED;
    if (o < HANDS_ORIGIN_SHELL || o > HANDS_ORIGIN_AGENT) o = HANDS_ORIGIN_OTHER;
    if (hands_delivering()) o = HANDS_ORIGIN_AGENT;
    run_origin = o;
    if (o > hot_worst) hot_worst = o;
    return JS_UNDEFINED;
}

#ifdef LORD_TEST_HOOKS
/* lord.__testCamera(app): an open camera source with nobody behind it (a socket whose other end only keeps what it is
 * sent), so lord.media.cameraRecord runs whole without a camera (tests/mic_source_scene; build/lord-server-test only) */
static JSValue f_test_camera(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    const char *app = argc > 0 ? JS_ToCString(c, argv[0]) : NULL;
    MediaSrc *s = app ? media_src_new(SK_CAMERA, app) : NULL;
    static int far_[2];
    if (app) JS_FreeCString(c, app);
    if (!s || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, far_)) return JS_NULL;
    s->sock = far_[0];
    return JS_NewInt32(c, s->id);
}
#endif

static const JSCFunctionListEntry lord_funcs[] = {
    JS_CFUNC_DEF("createNode", 1, f_create_node),
    JS_CFUNC_DEF("setText", 2, f_set_text),
    JS_CFUNC_DEF("setStyle", 3, f_set_style),
    JS_CFUNC_DEF("setProp", 3, f_set_prop),
    JS_CFUNC_DEF("appendChild", 2, f_append),
    JS_CFUNC_DEF("insertBefore", 3, f_insert_before),
    JS_CFUNC_DEF("removeChild", 2, f_remove),
    JS_CFUNC_DEF("destroy", 1, f_destroy),
    JS_CFUNC_DEF("setRoot", 1, f_set_root),
    JS_CFUNC_DEF("getLayout", 1, f_get_layout),
    JS_CFUNC_DEF("now", 0, f_now),
    JS_CFUNC_DEF("log", 1, f_log),
    JS_CFUNC_DEF("stats", 0, f_stats),
    JS_CFUNC_DEF("__origin", 0, f_origin),
    JS_CFUNC_DEF("__originSet", 1, f_origin_set),
#ifdef LORD_TEST_HOOKS
    JS_CFUNC_DEF("__testOrigin", 0, f_origin),              /* tests/fs_export_scene: only in build/lord-server-test */
    JS_CFUNC_DEF("__testOriginSet", 1, f_origin_set),
    JS_CFUNC_DEF("__testCamera", 1, f_test_camera),
#endif
};

/* Runs JS code. Only used with the internal prelude and with the theme bundle that
 * is passed on the command line (trusted local file); never with external data. */
static double eval_compile_ms;          /* the last eval's compile (the rest of its time ran the code) */


/* ms since this process started (its start time in /proc/self/stat against CLOCK_BOOTTIME), -1 if unknown */
static double process_age_ms(void) {
    char b[1024];
    FILE *f = fopen("/proc/self/stat", "r");
    size_t n = f ? fread(b, 1, sizeof b - 1, f) : 0;
    if (f) fclose(f);
    b[n] = 0;
    char *p = strrchr(b, ')');           /* the command name may hold spaces and parentheses */
    unsigned long long start = 0;
    /* after ") ": state, then fields 4..21; field 22 is starttime */
    if (!p || sscanf(p + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %*u %*u %*d %*d %*d %*d %*d %*d %llu", &start) != 1)
        return -1;
    long hz = sysconf(_SC_CLK_TCK);
    struct timespec ts;
    if (hz <= 0 || clock_gettime(CLOCK_BOOTTIME, &ts)) return -1;
    double age = ts.tv_sec * 1e3 + ts.tv_nsec / 1e6 - (double)start * 1000.0 / (double)hz;
    return age >= 0 ? age : -1;
}

void js_session_shown(void) {
    if (startup.shown_ms < 0) startup.shown_ms = process_age_ms();
}

static int eval(const char *src, size_t len, const char *name) {
    /* a theme's start (and the prelude) is the shell's own: what it sets runs as the shell's, even after a switch the
     * agent clicked (its start's refreshes were refused before, BUG-10) */
    run_origin = hands_delivering() ? HANDS_ORIGIN_AGENT : HANDS_ORIGIN_SHELL;
    /* compiled, then run: the same as JS_Eval, with the compile timed apart for the theme's load line (#500) */
    double t0 = now_ms();
    JSValue r = JS_Eval(ctx, src, len, name, JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    eval_compile_ms = now_ms() - t0;
    if (!JS_IsException(r)) r = JS_EvalFunction(ctx, r);
    int ok = !JS_IsException(r);
    if (!ok) dump_exception(ctx);
    JS_FreeValue(ctx, r);
    next_origin = run_origin;
    drain_jobs();
    run_origin = HANDS_ORIGIN_OTHER;
    return ok ? 0 : -1;
}

static JSValue call_global_atom(JSAtom name, int argc, JSValueConst *argv) {
    JSValue g = JS_GetGlobalObject(ctx), f = JS_GetProperty(ctx, g, name), r = JS_UNDEFINED;
    if (JS_IsFunction(ctx, f)) {
        js_run_begin();
        r = JS_Call(ctx, f, g, argc, argv);
        if (JS_IsException(r)) { dump_exception(ctx); r = JS_UNDEFINED; }
        js_run_called(name, argc, argv);
    }
    JS_FreeValue(ctx, f);
    JS_FreeValue(ctx, g);
    return r;
}

static JSValue call_global(const char *name, int argc, JSValueConst *argv) {
    /* input (a pointer, a key, a gesture, the input method): the person's own unless the agent's is being delivered
     * (js_run_begin makes that the agent's), so what it sets runs as the shell's; never a continuation of anything */
    if (stall.depth == 0 && (!strcmp(name, "__lordEvent") || !strcmp(name, "__lordKey") || !strcmp(name, "__lordGesture")
                             || !strcmp(name, "__lordIme")))
        next_origin = HANDS_ORIGIN_SHELL;
    JSAtom a = JS_NewAtom(ctx, name);
    JSValue r = call_global_atom(a, argc, argv);
    next_origin = -1;
    JS_FreeAtom(ctx, a);
    return r;
}

/* The globals called on every pass of the main loop: their atoms are made once per runtime (the
 * function is still looked up on each call, so the recovery screen's replacements are the ones run) */
enum { HOT_TICK, HOT_WANTS_FRAME, HOT_FRAME, HOT_N };
static const char *const hot_name[HOT_N] = { "__lordTick", "__lordWantsFrame", "__lordFrame" };
static JSAtom hot_atom[HOT_N];
static JSRuntime *hot_rt;

static JSValue call_hot(int which, int argc, JSValueConst *argv) {
    if (hot_rt != rt) {
        for (int i = 0; i < HOT_N; i++) hot_atom[i] = JS_NewAtom(ctx, hot_name[i]);
        hot_rt = rt;
    }
    /* the main loop's own call: the shell's, each timer or frame callback then as what set it (lord.__originSet), and
     * the promise jobs after them as the most refused of those (they can't be told apart once queued) */
    int top = stall.depth == 0 && which != HOT_WANTS_FRAME;
    if (top) { next_origin = HANDS_ORIGIN_SHELL; hot_call = 1; hot_worst = HANDS_ORIGIN_SHELL; }
    JSValue r = call_global_atom(hot_atom[which], argc, argv);
    if (top) { hot_call = 0; run_origin = hands_delivering() ? HANDS_ORIGIN_AGENT : hot_worst; next_origin = -1; }
    return r;
}

/* Reads a bundle of LordOS's own code through the verified-code check (sec/codesig.c): the bytes
 * returned are exactly the ones that were hashed. NULL (and *refused = 1) if it was refused. */
static char *load_code(const char *path, size_t *len, int *refused) {
    codesig_init(js_sys_assets());
    char why[160];
    int before = codesig_refused_count();
    char *src = codesig_load(path, CODE_FILE_MAX, len, why, sizeof why);
    if (!src) {
        *refused = codesig_refused_count() > before || codesig_state() == CODE_INVALID;
        fprintf(stderr, "js: %s not loaded: %s\n", path, why);
    }
    return src;
}

static int stop_pending;                /* the watchdog stopped a task: after_stop runs at the next tick */
static int stop_origin = HANDS_ORIGIN_SHELL;   /* the most refused origin of the stopped runs (stoporigin.h) */

/* QuickJS asks every 10000 bytecode steps whether to go on (wdog.h): only while the compositor's main loop
 * has stalled does the watchdog answer anything else. 1: the JS stack is logged (an error made here and
 * dropped, an exception in flight left alone) and the task goes on; 2: the task is stopped with an
 * uncatchable "interrupted" error, which the caller logs with its stack. */
static int on_interrupt(JSRuntime *r, void *opaque) {
    (void)r;
    (void)opaque;
    stall_sample();
    int w = wdog_js_poll();
    if (w == 1 && ctx) {
        /* read from QuickJS's frames, no JavaScript run here (stall_sample) */
        char st[1024];
        int n = JS_GetStackText(ctx, st, (int)sizeof st, 16);
        fprintf(stderr, "lord-server: watchdog: the JavaScript stack:%s\n", n ? st : " (none)");
        return 0;
    }
    if (w == 2) fprintf(stderr, "lord-server: watchdog: the JavaScript task stopped (its stack follows)\n");
    if (w == 2) jst_note_stop();        /* a community theme then goes back to the one before (main.c community_watch) */
    if (w == 2) {                       /* what it left halfway is put back in order at the next tick (after_stop), */
        stop_pending = 1;               /* never with more trust than the stopped run had (stoporigin.h) */
        stop_origin = stop_origin_note(stop_origin, run_origin, hot_call, hot_worst, hands_delivering());
    }
    return w == 2;
}

/* The watchdog stopped a task (on_interrupt). QuickJS's "interrupted" can't be caught, so no catch and no finally of the
 * stopped code ran, and what it was in the middle of stayed halfway: React's scheduler kept "a task is running" and never
 * ran another, so the shell answered input but drew nothing new until the session restarted (2026-12-06, a memory
 * stall of the VM: the clock stood still). At the main loop's next tick, outside any JavaScript, the shell puts it back
 * in order (runtime/index.js __lordStopped: the scheduler and React reset, the desktop mounted again when a commit was
 * cut), with the watchdog's grace for it (wdog_js_grace). A context without the hook (the recovery screen) has only the
 * prelude's timers and frames, which a stop never leaves stuck (js_prelude.h). */
static void after_stop(void) {
    if (!stop_pending || stall.depth || !ctx) return;
    stop_pending = 0;
    int origin = stop_origin_recovery(stop_origin);
    stop_origin = HANDS_ORIGIN_SHELL;
    wdog_js_grace();
    JSValue g = JS_GetGlobalObject(ctx), f = JS_GetPropertyStr(ctx, g, "__lordStopped");
    int has = JS_IsFunction(ctx, f);
    JS_FreeValue(ctx, f);
    JS_FreeValue(ctx, g);
    if (!has) return;
    fprintf(stderr, "lord-server: watchdog: what the stopped task left halfway is put back in order (as %s)\n",
            origin == HANDS_ORIGIN_AGENT ? "the agent's" : "a callback's");
    /* never the shell's own: the work it schedules again may be an agent's (stoporigin.h); what it sets keeps it */
    next_origin = origin;
    JSAtom a = JS_NewAtom(ctx, "__lordStopped");
    JS_FreeValue(ctx, call_global_atom(a, 0, NULL));
    JS_FreeAtom(ctx, a);
    next_origin = -1;
    drain_jobs();
}

/* (memory report) what the session's QuickJS runtime holds, in KB: JS_ComputeMemoryUsage walks every object, a few ms */
void js_mem_line(char *b, size_t n) {
    if (!rt) { snprintf(b, n, "js none"); return; }
    JSMemoryUsage u;
    JS_ComputeMemoryUsage(rt, &u);
    snprintf(b, n, "js malloc=%lldK used=%lldK objs=%lld/%lldK funcs=%lld/%lldK(code %lldK pc2line %lldK) strs=%lld/%lldK "
             "atoms=%lld/%lldK shapes=%lld/%lldK props=%lldK arrays=%lld bin=%lldK",
             (long long)u.malloc_size >> 10, (long long)u.memory_used_size >> 10, (long long)u.obj_count,
             (long long)u.obj_size >> 10, (long long)u.js_func_count, (long long)u.js_func_size >> 10,
             (long long)u.js_func_code_size >> 10, (long long)u.js_func_pc2line_size >> 10, (long long)u.str_count,
             (long long)u.str_size >> 10, (long long)u.atom_count, (long long)u.atom_size >> 10,
             (long long)u.shape_count, (long long)u.shape_size >> 10, (long long)u.prop_size >> 10,
             (long long)u.array_count, (long long)u.binary_object_size >> 10);
}

/* A new context with the whole `lord` object of a session (or of the login screen). */
static void session_context(void) {
    rt = JS_NewRuntime();
    JS_SetMemoryLimit(rt, 256u << 20);
    JS_SetMaxStackSize(rt, 4u << 20);
    JS_SetInterruptHandler(rt, on_interrupt, NULL);
    ctx = JS_NewContext(rt);

    JSValue g = JS_GetGlobalObject(ctx);
    JSValue lord = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, lord, lord_funcs, sizeof lord_funcs / sizeof lord_funcs[0]);
    JSValue screen = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, screen, "width", JS_NewFloat64(ctx, ui.width));
    JS_SetPropertyStr(ctx, screen, "height", JS_NewFloat64(ctx, ui.height));
    set_screen_displays(screen);
    JS_SetPropertyStr(ctx, lord, "screen", screen);
    JS_SetPropertyStr(ctx, lord, "version", JS_NewString(ctx, LORD_VERSION));
    js_sys_init();
    image_far_read = far_picture;
    js_sys_register(ctx, lord);
    js_login_register(ctx, lord);      /* lord.login: what starts with the session starts once (loginonce.h) */
    js_term_register(ctx, lord);
    js_pkg_register(ctx, lord);
    js_pkg_set_app_file(apps_system_file);
    js_sound_register(ctx, lord);
    js_wasm_register(ctx, g);           /* the WebAssembly global (our own interpreter, src/wasm) */
    js_net_register(ctx, lord);
    js_monitor_register(ctx, lord, js_sys_assets());   /* lord.monitor (app Monitor) */
    js_sec_register(ctx, lord);        /* lord.perms, lord.sign and lord.code (privacy, signing, verified code) */
    js_media_register(ctx, lord);      /* lord.media (video, photos, screenshots, camera, recorder) */
    js_doc_register(ctx, lord);        /* lord.doc: PDF, archives and fonts through the lord-doc helper */
    js_print_register(ctx, lord);      /* lord.print: CUPS over IPP and eSCL scanners */
    js_vault_register(ctx, lord);      /* lord.vault: Passwords and the keyring through the lord-vault helper */
    js_mail_register(ctx, lord);       /* lord.mail: Mail, Calendar, Contacts, Reminders via lord-maild (docs/MAIL.md) */
    js_sftp_register(ctx, lord);       /* lord.sftp: the Terminal's Files mode via lord-sftp (docs/TERMINAL.md) */
    js_sql_register(ctx, lord);        /* lord.sql: Databases (MySQL / MariaDB) via lord-sql (docs/DATABASES.md) */
    js_weather_register(ctx, lord);    /* lord.weather: the weather widget's forecasts via lord-fetch (docs/WORKSPACES.md) */
    js_studio_register(ctx, lord);     /* lord.studio: LordOS Studio's effects (media/mstudio.c, docs/CAMERA-STUDIO-PLAN.md) */
    js_webapps_register(ctx, lord);    /* lord.webapps: web apps and their profiles via lord-web (docs/WEBAPPS.md) */
    js_termconf_register(ctx, lord);   /* lord.termconf: the Terminal's configuration file (docs/TERMINAL.md) */
    js_wm_register(ctx, lord);         /* lord.wm: moving and resizing windows in C (grab.c) */
    js_input_register(ctx, lord);      /* lord.input: touchpads and touchscreens (tp/) */
    js_fw_register(ctx, lord);         /* lord.fw: per-app network permissions (lord-netperm, docs/FIREWALL.md) */
    js_disk_register(ctx, lord);       /* lord.disks: disks and partitions (Disks app) */
    js_imager_register(ctx, lord);     /* lord.imager: LordOS Imager (docs/IMAGER.md) */
    js_backup_register(ctx, lord);     /* lord.backup: Backups (backup/) */
    js_cloud_register(ctx, lord);      /* lord.cloud: Cloud (cloud/, docs/CLOUD.md) */
    js_rdesk_register(ctx, lord);      /* lord.rdesk: the RDP and VNC apps */
    js_vm_register(ctx, lord);         /* lord.vm: Machines (vm/, docs/VIRTUALIZATION.md) */
    js_guestwin_register(ctx, lord);   /* lord.guestwin: apps mode's guest side, inside a Machines guest (vmagent.h) */
    js_vmcli_register(ctx, lord);      /* lord.vmcli: the machines command's session channel (vm/vmcli.h) */
    js_lan_register(ctx, lord);        /* lord.lan: Files → Network (lan/, docs/FILES.md) */
    js_fileshare_register(ctx, lord);  /* lord.fileshare: folders shared on the local network (share/, docs/FOLDER-SHARING.md) */
    js_clean_register(ctx, lord);      /* lord.clean: Cleaner (clean/, docs/CLEANER-ARCHITECTURE.md) */
    js_logs_register(ctx, lord);       /* lord.logs: journal and LordOS logs (Logs app) */
    js_flatpak_register(ctx, lord);    /* lord.flatpak: the Store's Flathub commands (docs/FLATPAK.md, E3) */
    js_android_register(ctx, lord);    /* lord.android: Files' "Share with an Android app" (droid/droidshare.h, S4/S6) */
    js_androidstore_register(ctx, lord);   /* lord.android.store.*: the Store's Android section (js_androidstore.c) */
    js_droidsys_register(ctx, lord);   /* lord.android.state(): the person's Android (droid/droid_admin.h, AGENTS.md "Android") */
    js_droidcam_register(ctx, lord);     /* lord.android.camera: the camera for Android apps (media/mdroidcam.c) */
    js_help_register(ctx, lord);       /* lord.help (Help) and lord.time.zoneOffset (Clock, tzif.c) */
    js_hw_register(ctx, lord);         /* lord.display/power/bt/mime/timedate (Settings, src/hw) */
    js_voice_register(ctx, lord);      /* lord.voice: reading text aloud through lord-say (tts/speak.c, docs/VOICE.md) */
    js_sentinela_register(ctx, lord);  /* lord.sentinela: Sentinela's local model engine (llm/engine.c, docs/SENTINELA.md) */
    js_secfield_register(ctx, lord);     /* lord.secret: a password field typed outside JavaScript (secret/secfield.h) */
    js_hands_register(ctx, lord);      /* lord.hands: an AI agent using the desktop (hands/hands.h, docs/HANDS.md) */
    js_cube_register(ctx, lord);       /* lord.cube: the desktops cube, official themes only (cube/, docs/CUBE.md) */
    js_spell_register(ctx, lord);      /* lord.spell: the spell checker through lord-spell (spell/spellsvc.c, docs/SPELLING.md) */
    if (jst_active()) jst_register_main(ctx, lord);    /* a community theme's session: its host's natives (js_theme.c) */
    prof_wrap_obj(ctx, lord, "", 0);   /* every lord.<ns>.* call timed (the stall detector) and guarded (js_theme.c) */
    JS_SetPropertyStr(ctx, g, "lord", lord);
    JS_FreeValue(ctx, g);
}

/* The running theme's bytes, as the verified-code check passed them when it was loaded: a theme switch whose new
 * theme throws at its start comes back to exactly this code (js_init_previous), never to the file on disk, which a
 * package update may have replaced meanwhile (and the manifest that would verify it may not be in use). And the
 * bytes of the theme lord.themes.use asked for, verified when it was asked (js_theme_prepare): a refused theme is
 * known before the running one is discarded, and what runs is what was checked. */
/* A community theme (js_theme.c): the theme host's bytes (LordOS's own code, through the verified-code check) run in
 * the session's realm, and the theme's own code, read from the per-user folder and checked against the SHA-256 its
 * install record keeps, runs in a second realm with a restricted `lord`. */
typedef struct { char *code; size_t len; unsigned caps; char id[32]; } Community;
static struct { char *src; size_t len; char path[1024]; Community cm; } theme_run, theme_next;

static void community_free(Community *cm) { free(cm->code); memset(cm, 0, sizeof *cm); }

static void host_path(char *b, size_t n) { snprintf(b, n, "%s/theme-host.bundle.js", js_sys_assets()); }

/* the bytes to run for bundle_path: a bundle of LordOS's own code, or for a community theme the host's (and cm) */
static char *load_theme(const char *bundle_path, size_t *len, int *refused, Community *cm) {
    char id[32], why[256];
    memset(cm, 0, sizeof *cm);
    if (!jst_is_user_bundle(bundle_path, id, sizeof id)) return load_code(bundle_path, len, refused);
    *refused = 0;
    cm->code = jst_load_code(id, &cm->len, &cm->caps, why, sizeof why);
    if (!cm->code) {
        fprintf(stderr, "js: community theme %s not loaded: %s\n", id, why);
        snprintf(last_error, sizeof last_error, "%s", why);
        return NULL;
    }
    char hp[1024];
    codesig_init(js_sys_assets());
    host_path(hp, sizeof hp);
    char *src = load_code(hp, len, refused);
    if (!src) { community_free(cm); return NULL; }
    snprintf(cm->id, sizeof cm->id, "%s", id);
    return src;
}

/* the theme's realm: a restricted lord, the globals the host made for it and its SDK; then its code */
static int start_community(const Community *cm) {
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue host = JS_GetPropertyStr(ctx, g, "__lordThemeHost");
    JSValue prep = JS_GetPropertyStr(ctx, host, "prepare");
    JSValue caps = JS_NewArray(ctx);
    uint32_t k = 0;
    for (unsigned b = 1; b <= (1u << 15); b <<= 1) {
        if ((cm->caps & b) && ts_cap_name(b)) JS_SetPropertyUint32(ctx, caps, k++, JS_NewString(ctx, ts_cap_name(b)));
    }
    JSValue args[2] = { JS_NewString(ctx, cm->id), caps };
    JSValue made = JS_IsFunction(ctx, prep) ? JS_Call(ctx, prep, host, 2, args) : js_throw_code(ctx, "theme.noHost", NULL);
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    JS_FreeValue(ctx, prep);
    int r = -1;
    if (JS_IsException(made)) { dump_exception(ctx); goto out; }
    JSContext *t = JS_NewContext(rt);
    if (!t) goto out;
    JSValue tg = JS_GetGlobalObject(t);
    /* the theme's own lord: natives of its realm that always apply its policy (js_theme.c jst_theme_lord) */
    JSValue lord = JS_GetPropertyStr(ctx, g, "lord");
    JSValue rl = jst_theme_lord(t, ctx, lord);
    JS_SetPropertyStr(t, rl, "version", JS_NewString(t, LORD_VERSION));
    JS_FreeValue(ctx, lord);
    JS_SetPropertyStr(t, tg, "lord", rl);
    /* the host's globals for it (console, timers, animation frames: its own wrappers) and its SDK */
    JSValue glob = JS_GetPropertyStr(ctx, made, "globals");
    JSPropertyEnum *pe = NULL;
    uint32_t pn = 0;
    if (JS_IsObject(glob) && !JS_GetOwnPropertyNames(ctx, &pe, &pn, glob, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY)) {
        for (uint32_t i = 0; i < pn; i++) {
            JS_SetProperty(t, tg, pe[i].atom, JS_GetProperty(ctx, glob, pe[i].atom));
            JS_FreeAtom(ctx, pe[i].atom);
        }
        js_free(ctx, pe);
    }
    JS_FreeValue(ctx, glob);
    JS_SetPropertyStr(t, tg, "__lordThemeSdk", JS_GetPropertyStr(ctx, made, "sdk"));
    JS_FreeValue(t, tg);
    /* from here LordOS's realm is locked down (its built-ins frozen, no code from text): sdk/themeapi.js */
    JSValue lock = JS_GetPropertyStr(ctx, host, "lockdown");
    JSValue lr = JS_IsFunction(ctx, lock) ? JS_Call(ctx, lock, host, 0, NULL) : js_throw_code(ctx, "theme.noHost", NULL);
    JS_FreeValue(ctx, lock);
    if (JS_IsException(lr)) { dump_exception(ctx); JS_FreeContext(t); goto out; }
    JS_FreeValue(ctx, lr);
    jst_set_realm(t);
    char name[64];
    snprintf(name, sizeof name, "<theme:%s>", cm->id);
    snprintf(community_id, sizeof community_id, "%s", cm->id);
    JSValue v = JS_Eval(t, cm->code, cm->len, name, JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_STRICT);
    r = JS_IsException(v) ? -1 : 0;
    if (r) dump_exception(t);
    JS_FreeValue(t, v);
    drain_jobs();
    if (!r) {                           /* the shell, started by LordOS's code with the element the theme gave */
        JSValue run = JS_GetPropertyStr(ctx, host, "run");
        JSValue ran = JS_IsFunction(ctx, run) ? JS_Call(ctx, run, host, 0, NULL) : js_throw_code(ctx, "theme.noHost", NULL);
        JS_FreeValue(ctx, run);
        if (JS_IsException(ran)) { dump_exception(ctx); r = -1; }
        else if (!JS_ToBool(ctx, ran)) { snprintf(last_error, sizeof last_error, "the theme never called startShell()"); r = -1; }
        JS_FreeValue(ctx, ran);
        drain_jobs();
    }
    if (!r) fprintf(stderr, "js: community theme %s started (capabilities %#x)\n", cm->id, cm->caps);
out:
    JS_FreeValue(ctx, made);
    JS_FreeValue(ctx, host);
    JS_FreeValue(ctx, g);
    return r;
}

static void set_theme_dir(const char *bundle_path) {
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", bundle_path);
    snprintf(ui.theme_dir, sizeof ui.theme_dir, "%s", dirname(dir));
}

/* A new session context running src (not freed here): 0 if it started. */
static int run_theme(const char *bundle_path, const char *src, size_t len, const Community *cm) {
    set_theme_dir(bundle_path);
    last_error[0] = 0;
    int community = cm && cm->code;
    if (community) jst_begin(cm->caps);
    /* the aquarium's models: a community theme that supports the cube may ship its own, read only through lord-model
     * (cube/aquacomm.h); LordOS's own themes use the signed ones */
    aquacomm_set_theme(community ? jst_root() : NULL, community ? cm->id : NULL);
    session_context();
    double t0 = now_ms();
    char hp[1024];
    host_path(hp, sizeof hp);
    int r = eval(prelude, sizeof prelude - 1, "<prelude>");
    if (!r) r = eval(src, len, community ? hp : bundle_path);
    double compile_ms = eval_compile_ms;
    if (!r && community) r = start_community(cm);
    double ms = now_ms() - t0;
    if (!r && startup.load_ms < 0) { startup.load_ms = ms; startup.compile_ms = compile_ms; }   /* the login's, not a later switch's */
    fprintf(stderr, "js: theme %s loaded in %.1f ms (%zu KB; compiled in %.1f ms)\n", bundle_path, ms, len / 1024, compile_ms);
    return r;
}

/* src (owned) started: it is the running theme's code from now on */
static void keep_running(const char *bundle_path, char *src, size_t len, Community *cm) {
    if (theme_run.src != src) free(theme_run.src);
    if (theme_run.cm.code != cm->code) community_free(&theme_run.cm);
    theme_run.src = src;
    theme_run.len = len;
    theme_run.cm = *cm;
    snprintf(theme_run.path, sizeof theme_run.path, "%s", bundle_path);
}

int js_init(const char *bundle_path) {
    set_theme_dir(bundle_path);
    size_t len = 0;
    int refused = 0;
    last_error[0] = 0;
    Community cm;
    char *src = load_theme(bundle_path, &len, &refused, &cm);
    if (!src) return refused ? JS_REFUSED : -1;
    int r = run_theme(bundle_path, src, len, &cm);
    if (r) { free(src); community_free(&cm); }
    else keep_running(bundle_path, src, len, &cm);
    return r;
}

int js_theme_prepare(const char *bundle_path) {
    free(theme_next.src);
    community_free(&theme_next.cm);
    theme_next.src = NULL;
    theme_next.path[0] = 0;
    size_t len = 0;
    int refused = 0;
    Community cm;
    char *src = load_theme(bundle_path, &len, &refused, &cm);
    if (!src) return refused ? JS_REFUSED : -1;
    theme_next.src = src;
    theme_next.len = len;
    theme_next.cm = cm;
    snprintf(theme_next.path, sizeof theme_next.path, "%s", bundle_path);
    return 0;
}

int js_init_prepared(const char *bundle_path) {
    if (!theme_next.src || strcmp(theme_next.path, bundle_path)) return js_init(bundle_path);
    char *src = theme_next.src;
    size_t len = theme_next.len;
    Community cm = theme_next.cm;
    memset(&theme_next.cm, 0, sizeof theme_next.cm);
    theme_next.src = NULL;
    theme_next.path[0] = 0;
    int r = run_theme(bundle_path, src, len, &cm);
    if (r) { free(src); community_free(&cm); }
    else keep_running(bundle_path, src, len, &cm);
    return r;
}

int js_init_previous(const char *bundle_path) {
    if (!theme_run.src || strcmp(theme_run.path, bundle_path)) return js_init(bundle_path);
    return run_theme(bundle_path, theme_run.src, theme_run.len, &theme_run.cm);
}

int js_community_theme(void) { return jst_active(); }

/* ---- the recovery screen ----
 * When the theme (or the login screen, or an isolated app's code) was refused, lord-server shows
 * this instead of a blank screen. It is compiled into the binary, so it is as trusted as
 * lord-server itself. Texts: the "shell" catalog (code.recovery.*) when it can be read, English
 * otherwise. */
static const char recovery_js[] =
    "(function(){\n"
    "const R = globalThis.__lordRecovery || {};\n"
    "const EN = {\n"
    "  'code.recovery.title': 'This LordOS component was modified and was not loaded',\n"
    "  'code.recovery.session': 'LordOS checks its own code before running it. A part of the desktop no longer matches the signed copy, so it was not started. Your files were not touched.',\n"
    "  'code.recovery.greeter': 'LordOS checks its own code before running it. The login screen no longer matches the signed copy, so it was not started. Your files were not touched.',\n"
    "  'code.recovery.app': 'LordOS checks its own code before running it. This app no longer matches the signed copy, so it was not started.',\n"
    "  'code.recovery.fix': 'To repair it, reinstall LordOS: sudo apt install --reinstall lordos',\n"
    "  'code.recovery.details': 'Not loaded:',\n"
    "  'code.recovery.logout': 'Log Out',\n"
    "};\n"
    "let cat = {};\n"
    "let lang = R.lang || 'en';\n"
    "try { const s = lord.settings && lord.settings.load && lord.settings.load(); const o = typeof s === 'string' ? JSON.parse(s) : s;\n"
    "  if (o && typeof o.language === 'string' && /^[a-z]{2,3}(-[A-Za-z0-9]+)?$/.test(o.language)) lang = o.language; } catch (e) { /* no settings */ }\n"
    "try { const l = String(lang); const txt = lord.locale && lord.locale.catalog && (lord.locale.catalog(l, 'shell') || lord.locale.catalog(l.split('-')[0], 'shell'));\n"
    "  if (txt) cat = JSON.parse(txt); } catch (e) { cat = {}; }\n"
    "const t = k => (typeof cat[k] === 'string' && cat[k]) || EN[k];\n"
    "const W = (lord.screen && lord.screen.width) || 800, H = (lord.screen && lord.screen.height) || 600;\n"
    "/* colors are ARGB numbers, as runtime/style.js sends them */\n"
    "const view = (style, parent) => { const id = lord.createNode('view'); for (const k in style) lord.setStyle(id, k, style[k]); if (parent) lord.appendChild(parent, id); return id; };\n"
    "let lastRaw = 0;\n"
    "const text = (s, style, parent) => { const id = lord.createNode('text'); for (const k in style) lord.setStyle(id, k, style[k]);\n"
    "  const raw = lord.createNode('raw'); lord.setText(raw, s); lord.appendChild(id, raw); lastRaw = raw; lord.appendChild(parent, id); return id; };\n"
    "const ds = (lord.screen && lord.screen.displays) || [];\n"
    "const d = ds.find(x => x && x.main) || ds[0] || { x: 0, y: 0, w: W, h: H };\n"
    "const app = R.kind === 'app';   /* an app window: fill it; a session: the main display */\n"
    "const root = view(app ? { flex: 1, backgroundColor: 0xff1c1c1e } : { width: W, height: H, backgroundColor: 0xff1c1c1e });\n"
    "const area = view(app ? { flex: 1, alignItems: 'stretch', justifyContent: 'center', paddingLeft: 16, paddingRight: 16 }\n"
    "  : { position: 'absolute', left: d.x, top: d.y, width: d.w, height: d.h, alignItems: 'center', justifyContent: 'center' }, root);\n"
    "const card = view({ ...(app ? {} : { width: Math.min(560, d.w - 40) }), paddingTop: 28, paddingBottom: 28, paddingLeft: 32, paddingRight: 32, borderRadius: 14,\n"
    "  backgroundColor: 0xff2c2c2e, gap: 12 }, area);\n"
    "const mark = view({ width: 44, height: 44, borderRadius: 22, backgroundColor: 0xffff9f0a, alignItems: 'center', justifyContent: 'center' }, card);\n"
    "text('!', { color: 0xffffffff, fontSize: 26, fontWeight: 700 }, mark);\n"
    "text(t('code.recovery.title'), { color: 0xffffffff, fontSize: 18, fontWeight: 600, textAlign: 'start' }, card);\n"
    "text(t('code.recovery.' + (R.kind || 'session')), { color: 0xffd1d1d6, fontSize: 14, lineHeight: 20, textAlign: 'start' }, card);\n"
    "const list = (R.refused || []).slice(0, 6);\n"
    "if (list.length) { text(t('code.recovery.details'), { color: 0xff98989d, fontSize: 12, textAlign: 'start' }, card);\n"
    "  for (const p of list) text(p, { color: 0xff98989d, fontSize: 12, fontFamily: 'monospace', direction: 'ltr', textAlign: 'start' }, card); }\n"
    "text(t('code.recovery.fix'), { color: 0xffd1d1d6, fontSize: 13, lineHeight: 19, textAlign: 'start' }, card);\n"
    "let btn = 0; const hits = new Set();\n"
    "if (R.kind === 'session' && typeof lord.quit === 'function') {\n"
    "  btn = view({ alignSelf: 'flex-end', paddingTop: 6, paddingBottom: 6, paddingLeft: 16, paddingRight: 16, borderRadius: 7, backgroundColor: 0xff0a84ff, cursor: 'pointer' }, card);\n"
    "  hits.add(btn); hits.add(text(t('code.recovery.logout'), { color: 0xffffffff, fontSize: 13, fontWeight: 600 }, btn)); hits.add(lastRaw);\n"
    "}\n"
    "globalThis.__lordEvent = (type, id) => { if (type === 'up' && hits.has(id)) lord.quit(); };\n"
    "globalThis.__lordKey = () => {};\n"
    "lord.setRoot(root);\n"
    "})();\n";

/* Fills __lordRecovery = { kind, lang, refused: [paths] } and runs the recovery screen: in a fresh
 * context (with the prelude), or in place over a running one (an isolated app whose own code was
 * refused after its host started), where the old timers and frames are stopped first. */
static int run_recovery(const char *kind, int inplace) {
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue o = JS_NewObject(ctx), arr = JS_NewArray(ctx);
    for (int i = 0; i < codesig_refused_count(); i++) JS_SetPropertyUint32(ctx, arr, (uint32_t)i, JS_NewString(ctx, codesig_refused(i)->path));
    const char *lang = getenv("LANGUAGE");
    if (!lang || !lang[0]) lang = getenv("LANG");
    if (text_language()[0]) lang = text_language();     /* what the SDK showed until now (an app) */
    char l[16] = "en";
    if (lang && lang[0]) { snprintf(l, sizeof l, "%s", lang); l[strcspn(l, "_.:@")] = 0; }
    JS_SetPropertyStr(ctx, o, "kind", JS_NewString(ctx, kind));
    JS_SetPropertyStr(ctx, o, "lang", JS_NewString(ctx, l));
    JS_SetPropertyStr(ctx, o, "refused", arr);
    JS_SetPropertyStr(ctx, g, "__lordRecovery", o);
    JS_FreeValue(ctx, g);
    static const char stop[] = "globalThis.__lordTick = () => -1; globalThis.__lordWantsFrame = () => false; globalThis.__lordFrame = () => {};";
    int r = inplace ? eval(stop, sizeof stop - 1, "<recovery>") : eval(prelude, sizeof prelude - 1, "<prelude>");
    if (!r) r = eval(recovery_js, sizeof recovery_js - 1, "<recovery>");
    fprintf(stderr, "js: recovery screen (%s): %d component(s) refused\n", kind, codesig_refused_count());
    return r;
}

int js_init_recovery(int greeter) {
    session_context();
    return run_recovery(greeter ? "greeter" : "session", 0);
}

/* "App mode" (lord-server --app <id>): the same JS engine, but the `lord` object only has the
 * drawing primitives (local) plus the broker (fs/clipboard/perms through lord-server, which checks
 * the permissions). Loads the "app host" (React + SDK + the app), see app/appclient.c. */
static void app_context(const char *app_id) {
    rt = JS_NewRuntime();
    JS_SetMemoryLimit(rt, 256u << 20);
    JS_SetMaxStackSize(rt, 4u << 20);
    ctx = JS_NewContext(rt);
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue lord = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, lord, lord_funcs, sizeof lord_funcs / sizeof lord_funcs[0]);
    JSValue screen = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, screen, "width", JS_NewFloat64(ctx, ui.width));
    JS_SetPropertyStr(ctx, screen, "height", JS_NewFloat64(ctx, ui.height));
    JS_SetPropertyStr(ctx, lord, "screen", screen);
    JS_SetPropertyStr(ctx, lord, "version", JS_NewString(ctx, LORD_VERSION));
    js_broker_register(ctx, lord, app_id);         /* fs/clipboard/perms through the broker + appId */
    js_vault_register_app(ctx, lord);              /* Passwords only: its own channel to lord-vault */
    js_brokersafe_register(ctx, lord, app_id);     /* lord.safe's two calls for Passwords, through the broker (no other app has them) */
    js_brokersecret_register(ctx, lord);           /* lord.secret through the broker (the session refuses all but the system apps) */
    js_sys_register_app(ctx, lord);                /* lord.text (language, direction) and lord.image */
    js_wasm_register(ctx, g);                      /* WebAssembly for the app's loadWasm */
    JS_SetPropertyStr(ctx, g, "lord", lord);
    JS_FreeValue(ctx, g);
}

int js_init_app(const char *host_bundle, const char *app_id) {
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", host_bundle);
    snprintf(ui.theme_dir, sizeof ui.theme_dir, "%s", dirname(dir));
    /* the app host as bytecode lord-server compiled for this session (app/apphost_bc.c) */
    const char *bcs = getenv(APPHOST_BC_ENV);
    int bcfd = bcs ? atoi(bcs) : -1, bcok = 0, how = -1;
    unsetenv(APPHOST_BC_ENV);
    size_t len = 0;
    int refused = 0;
    char *src = load_code(host_bundle, &len, &refused);   /* verified (sec/codesig.c) */
    if (!src) {
        if (bcfd > 2) close(bcfd);
        if (!refused) return -1;
        app_context(app_id);                       /* the window shows why instead of closing */
        run_recovery("app", 0);
        return JS_REFUSED;
    }
    app_context(app_id);
    double t0 = now_ms();
    int r = eval(prelude, sizeof prelude - 1, "<prelude>");
    /* the bytecode runs only if it was compiled from exactly the bytes just verified; else the source */
    if (!r && bcfd > 2) {
        how = apphost_bc_eval(ctx, src, len, bcfd, &bcok);
        if (how == 1) { dump_exception(ctx); r = -1; }
        drain_jobs();
    }
    if (bcfd > 2) close(bcfd);
    if (!r && how < 0) r = eval(src, len, host_bundle);
    fprintf(stderr, "js: app %s loaded in %.1f ms%s\n", app_id, now_ms() - t0, how == 0 ? " (bytecode)" : "");
    free(src);
    return r;
}

/* The app's own code was refused after the host loaded (assets/sysapps/<id>/app.js): the same
 * recovery screen in the app's window, drawn over the running context (freeing it from here would
 * leave the broker's and the windows' references dangling). */
int js_app_recovery(void) {
    if (!ctx) return -1;
    return run_recovery("app", 1);
}

static int exiting;                         /* js_exit: the process ends right after, the heap is not freed */

void js_shutdown(void) {
    secfield_wipe_all(); seckeep_wipe_all();                /* a secret field's shell is going away: what was typed is wiped */
    media_shutdown();                   /* the lord-media helpers belong to this context */
    js_doc_shutdown();                  /* and its lord-doc helpers (a PDF window's, Files' utilities): RC1-09 */
    if (ctx) js_wasm_shutdown(ctx);
    js_sys_fswatch_reset(ctx);          /* lord.fs.watch's watches end with the context that made them */
    if (ctx && run.open) { run.open = 0; JS_FreeAtom(ctx, run.name); JS_FreeValue(ctx, run.detail); run.detail = JS_UNDEFINED; }
    stall.depth = 0;
    stop_pending = 0;                   /* a stop in the context that goes is no business of the next one */
    stop_origin = HANDS_ORIGIN_SHELL;
    if (ctx && hot_rt == rt) for (int i = 0; i < HOT_N; i++) JS_FreeAtom(ctx, hot_atom[i]);
    hot_rt = NULL;
    JSContext *realm = jst_realm();
    jst_set_realm(NULL);
    if (!exiting) {
        if (realm) JS_FreeContext(realm);
        if (ctx) JS_FreeContext(ctx);
        if (rt) JS_FreeRuntime(rt);
    }
    ctx = NULL;
    rt = NULL;
}

/* The end of the process (a log out, a shutdown, an isolated app closed): everything js_shutdown does, except giving the
 * JavaScript heap back object by object, which the kernel does at once when the process ends. The desktop's heap took 80
 * to 200 ms, and a shutdown waits for lord-server (#500). No JS object's end has an effect outside the heap: the only
 * class with a finalizer is WebAssembly's, and js_wasm_shutdown has run. AddressSanitizer builds free it, so that a real
 * leak still shows. */
void js_exit(void) {
#if !defined(__SANITIZE_ADDRESS__)
    exiting = 1;
#endif
    js_shutdown();
}

double js_tick(double now) {
    if (!ctx) return -1;                    /* no JavaScript (js_shutdown, a failed theme switch): nothing to run */
    after_stop();                           /* a task stopped since the last tick (an input's, a frame's) */
    JSValue arg = JS_NewFloat64(ctx, now);
    JSValue r = call_hot(HOT_TICK, 1, &arg);
    double next = -1;
    JS_ToFloat64(ctx, &next, r);
    JS_FreeValue(ctx, r);
    drain_jobs();
    if (stop_pending) {                     /* stopped in this tick: the timers it didn't reach are due, tick again */
        after_stop();
        return 0;
    }
    /* never NaN (a tick that threw) or Infinity: (int)ceil() of either is undefined, and on x86 a poll() without end */
    if (!isfinite(next)) next = -1;
    else if (next > 86400000.0) next = 86400000.0;
    return next;
}

int js_wants_frame(void) {
    if (!ctx) return 0;
    JSValue r = call_hot(HOT_WANTS_FRAME, 0, NULL);
    int w = JS_ToBool(ctx, r);
    JS_FreeValue(ctx, r);
    return w;
}

void js_frame(double now) {
    if (!ctx) return;
    JSValue arg = JS_NewFloat64(ctx, now);
    JS_FreeValue(ctx, call_hot(HOT_FRAME, 1, &arg));
    drain_jobs();
}

void js_pointer(const char *type, int target, float x, float y, int button) {
    if (!ctx) return;
    JSValueConst args[5] = {
        JS_NewString(ctx, type), JS_NewInt32(ctx, target),
        JS_NewFloat64(ctx, x), JS_NewFloat64(ctx, y), JS_NewInt32(ctx, button),
    };
    int middle = button == 1 && !strcmp(type, "down");     /* the press that pastes the primary selection */
    if (middle) js_primary_gesture(1);
    JS_FreeValue(ctx, call_global("__lordEvent", 5, args));
    if (middle) js_primary_gesture(0);
    JS_FreeValue(ctx, args[0]);
    drain_jobs();
}

int js_pointer_modgrab(int target, float x, float y, int button) {
    if (!ctx) return 0;
    JSValueConst args[5] = {
        JS_NewString(ctx, "modgrab"), JS_NewInt32(ctx, target),
        JS_NewFloat64(ctx, x), JS_NewFloat64(ctx, y), JS_NewInt32(ctx, button),
    };
    JSValue r = call_global("__lordEvent", 5, args);
    int took = JS_IsBool(r) && JS_ToBool(ctx, r) > 0;
    JS_FreeValue(ctx, r);
    JS_FreeValue(ctx, args[0]);
    drain_jobs();
    return took;
}

void js_gesture(const char *kind, const char *phase, int target, float x, float y, double a, double b, double c, double d) {
    /* the cube holds the touchpad while it shows: a swipe turns it, nothing reaches JS (docs/CUBE.md) */
    if (cube_core_is_open()) {
        if (!strcmp(kind, "swipe")) {
            int ph = !strcmp(phase, "begin") ? 0 : !strcmp(phase, "update") ? 1 : 2;
            if (strcmp(phase, "momentum")) cube_core_swipe(ph, (float)a, (float)b, 1600, 1000, now_ms());
        }
        return;
    }
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst args[9] = {
        JS_NewString(ctx, kind), JS_NewString(ctx, phase), JS_NewInt32(ctx, target), JS_NewFloat64(ctx, x), JS_NewFloat64(ctx, y),
        JS_NewFloat64(ctx, a), JS_NewFloat64(ctx, b), JS_NewFloat64(ctx, c), JS_NewFloat64(ctx, d),
    };
    JS_FreeValue(ctx, call_global("__lordGesture", 9, args));
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    drain_jobs();
}

/* Input method state → __lordIme({engine, preedit, candidates, selected, converting}). */
static void ime_event(void) {
    const ImeState *st = ime_state();
    JSValue o = JS_NewObject(ctx), list = JS_NewArray(ctx);
    for (int i = 0; i < st->ncand; i++) JS_SetPropertyUint32(ctx, list, (uint32_t)i, JS_NewString(ctx, st->cand[i]));
    JS_SetPropertyStr(ctx, o, "engine", JS_NewString(ctx, ime_current()));
    JS_SetPropertyStr(ctx, o, "preedit", JS_NewString(ctx, st->preedit));
    JS_SetPropertyStr(ctx, o, "candidates", list);
    JS_SetPropertyStr(ctx, o, "selected", JS_NewInt32(ctx, st->sel));
    JS_SetPropertyStr(ctx, o, "converting", JS_NewBool(ctx, st->converting));
    /* Japanese: [before, focused segment, after] to highlight it */
    int b = st->focus_begin, e = st->focus_end, len = (int)strlen(st->preedit);
    if (e > b && e <= len) {
        JSValue parts = JS_NewArray(ctx);
        JS_SetPropertyUint32(ctx, parts, 0, JS_NewStringLen(ctx, st->preedit, (size_t)b));
        JS_SetPropertyUint32(ctx, parts, 1, JS_NewStringLen(ctx, st->preedit + b, (size_t)(e - b)));
        JS_SetPropertyUint32(ctx, parts, 2, JS_NewString(ctx, st->preedit + e));
        JS_SetPropertyStr(ctx, o, "segments", parts);
    }
    JS_FreeValue(ctx, call_global("__lordIme", 1, (JSValueConst *)&o));
    JS_FreeValue(ctx, o);
}

/* Text committed by the input method: arrives as a key that types that text. */
static void ime_commit(const char *text) {
    JSValueConst args[6] = { JS_NewInt32(ctx, 0), JS_NewInt32(ctx, 1), JS_NewString(ctx, text),
                             JS_NewString(ctx, text), JS_NewString(ctx, ""), JS_NewInt32(ctx, 0) };
    JS_FreeValue(ctx, call_global("__lordKey", 6, args));
    for (int i = 2; i < 5; i++) JS_FreeValue(ctx, args[i]);
}

int js_text_input_app(void) { return wl_has_key_focus() && wl_textinput_composing(); }

int js_commit_text(const char *text) {
    if (!ctx) return 0;
    if (!ctx || !text || !text[0]) return 0;
    if (wl_has_key_focus()) {
        if (!wl_textinput_composing()) return 0;            /* an app without text input (X11, a terminal) takes only keys */
        /* a commit holds 511 bytes at most (wl_textinput.c): longer text goes in pieces, cut at a code point */
        for (size_t n = strlen(text); n;) {
            size_t k = n < 511 ? n : 511;
            while (k < n && k && ((unsigned char)text[k] & 0xc0) == 0x80) k--;
            if (!k) break;
            char piece[512];
            memcpy(piece, text, k);
            piece[k] = 0;
            wl_textinput_send("", 0, 0, piece);
            text += k;
            n -= k;
        }
        return 1;
    }
    ime_commit(text);
    drain_jobs();
    return 1;
}

/* The key goes through the input method; one an AI agent typed teaches it no words (imelearn.h). */
static int ime_typed(const KeyInfo *k, char *commit, size_t size) {
    if (hands_injecting()) ime_agent_key();
    return ime_key(k, commit, size);
}

/* A Linux app's field composes (zwp_text_input_v3, wl/wl_textinput.c): the key goes through the input
 * method before the app. The composition and the finished text go to the app, the candidates to the
 * shell's window. 1 if the input method used the key: the app never sees it, nor its release. */
static unsigned char ime_took[0x300];
static int ime_to_app(int code, int value, const KeyInfo *k) {
    if (code >= 0 && code < (int)sizeof ime_took && ime_took[code]) {
        if (!value) ime_took[code] = 0;
        return 1;
    }
    if (!value || !wl_textinput_composing()) return 0;
    char commit[512];
    int used = ime_typed(k, commit, sizeof commit);
    if (ime_changed()) {
        const ImeState *st = ime_state();
        wl_textinput_send(st->preedit, st->focus_begin, st->focus_end, commit);
        ime_event();
    } else if (commit[0]) wl_textinput_send("", 0, 0, commit);
    if (used && code >= 0 && code < (int)sizeof ime_took) ime_took[code] = 1;
    return used;
}

/* Key → __lordKey(code, value, key, text, base, flags). With libxkbcommon (keyboard.c)
 * C does the translation; if no layout is loaded, only code and value. A Linux app's global shortcut
 * (portal.c) goes to that app before anything else, and then to nothing else. If there is an
 * active input method (ime.c) and a focused text field, the key goes through it first. */
void js_key(int code, int value) {
    if (!ctx) return;
    KeyInfo k;
    kb_key(code, value, &k);
    unsigned mods = (k.shift ? KG_SHIFT : 0u) | (k.ctrl ? KG_CTRL : 0u) | (k.alt ? KG_ALT : 0u) | (k.meta ? KG_META : 0u);
    char letter = keygrab_letter(code, k.base);
    /* a window holding the shortcuts (a VM, a remote desktop) gets the press first; a held one's release still ends it */
    if ((value != 1 || !wl_key_to_inhibitor(code, letter, mods)) && portal_shortcut_key(code, value, letter, mods)) { drain_jobs(); return; }
    if (!kb_ready()) {
        JSValueConst args[2] = { JS_NewInt32(ctx, code), JS_NewInt32(ctx, value) };
        JS_FreeValue(ctx, call_global("__lordKey", 2, args));
        drain_jobs();
        return;
    }
    if (ime_to_app(code, value, &k)) { drain_jobs(); return; }
    int composed = value && wl_textinput_composing();           /* already through the input method */
    int to_app = wl_key(code, value, &k);                       /* the focused Wayland app */
    if (to_app == 1) { drain_jobs(); return; }
    if (value && !to_app && !composed) {
        char commit[512];
        int used = ime_typed(&k, commit, sizeof commit);
        /* The finished syllable goes first, and React renders it (the microtasks of that key) before the key that
         * ended it (Space, Enter, punctuation, an arrow) reaches the field: a field that read its value from its last
         * render applied the Space over the old value and lost the syllable (가 + Space gave " "; ws170 QA BUG-20). */
        if (commit[0]) ime_commit(commit);
        if (ime_changed()) ime_event();
        if (used || commit[0]) drain_jobs();
        if (used) return;
    }
    int flags = k.shift | k.ctrl << 1 | k.alt << 2 | k.altgr << 3 | k.meta << 4 | k.caps << 5 | k.dead << 6 | (to_app == 2) << 7;
    JSValueConst args[6] = { JS_NewInt32(ctx, code), JS_NewInt32(ctx, value), JS_NewString(ctx, k.key),
                             JS_NewString(ctx, k.chr), JS_NewString(ctx, k.base), JS_NewInt32(ctx, flags) };
    JS_FreeValue(ctx, call_global("__lordKey", 6, args));
    for (int i = 2; i < 5; i++) JS_FreeValue(ctx, args[i]);
    drain_jobs();
}

/* A keyboard was plugged in, removed, or typed for the first time → __lordKeyboards(present). */
void js_keyboards_event(int present) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst arg = JS_NewBool(ctx, present);
    JS_FreeValue(ctx, call_global("__lordKeyboards", 1, &arg));
    drain_jobs();
}

/* Media (media/) → __lordMedia(id, type, JSON data). */
void js_media_event(int id, const char *type, const char *json) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst args[3] = { JS_NewInt32(ctx, id), JS_NewString(ctx, type), JS_ParseJSON(ctx, json, strlen(json), "<media>") };
    JS_FreeValue(ctx, call_global("__lordMedia", 3, args));
    JS_FreeValue(ctx, args[1]);
    JS_FreeValue(ctx, args[2]);
    drain_jobs();
}

/* The main loop ended (logout, or a signal): the session's last word (sdk/sessionrestore.jsx). */
void js_before_exit(void) {
    if (!ctx) return;
    if (!ctx) return;
    JS_FreeValue(ctx, call_global("__lordBeforeExit", 0, NULL));
    drain_jobs();
}

/* Wayland app windows (wl/wl.c) → __lordWayland(id, type, JSON data). */
void js_wl_event(int id, const char *type, const char *json) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst args[3] = { JS_NewInt32(ctx, id), JS_NewString(ctx, type), JS_ParseJSON(ctx, json, strlen(json), "<wayland>") };
    JS_FreeValue(ctx, call_global("__lordWayland", 3, args));
    JS_FreeValue(ctx, args[1]);
    JS_FreeValue(ctx, args[2]);
    drain_jobs();
}

/* Sound (sound/snd.c): "state" with the full state, "peak" with the meter → __lordSound(type, data). */
void js_sound_event(const char *type, const char *json) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst args[2] = { JS_NewString(ctx, type), JS_ParseJSON(ctx, json, strlen(json), "<sound>") };
    JS_FreeValue(ctx, call_global("__lordSound", 2, args));
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    drain_jobs();
}

/* Backups (backup/backup.c): the status changed → __lordBackup(status). */
void js_backup_event(const char *json) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst arg = JS_ParseJSON(ctx, json, strlen(json), "<backup>");
    JS_FreeValue(ctx, call_global("__lordBackup", 1, &arg));
    JS_FreeValue(ctx, arg);
    drain_jobs();
}

/* Cloud (cloud/cloud.c): the state changed → __lordCloud(state); a link answer → __lordCloudReply(req, result). */
void js_cloud_event(const char *json) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst arg = JS_ParseJSON(ctx, json, strlen(json), "<cloud>");
    JS_FreeValue(ctx, call_global("__lordCloud", 1, &arg));
    JS_FreeValue(ctx, arg);
    drain_jobs();
}

void js_cloud_reply(int req, const char *json) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst args[2] = { JS_NewInt32(ctx, req), JS_ParseJSON(ctx, json, strlen(json), "<cloud>") };
    JS_FreeValue(ctx, call_global("__lordCloudReply", 2, args));
    JS_FreeValue(ctx, args[1]);
    drain_jobs();
}

/* lord.fs.*Async (fsasync.c): a finished request → __lordFsReply(req, answer). */
static void fs_reply(void *ud, int req, const char *json) {
    (void)ud;
    if (!ctx) return;
    JSValueConst args[2] = { JS_NewInt32(ctx, req), JS_ParseJSON(ctx, json, strlen(json), "<fs>") };
    if (JS_IsException(args[1])) {
        static const char bad[] = "{\"error\":\"sys.badArgument\"}";
        JS_FreeValue(ctx, JS_GetException(ctx));
        args[1] = JS_ParseJSON(ctx, bad, sizeof bad - 1, "<fs>");
    }
    JS_FreeValue(ctx, call_global("__lordFsReply", 2, args));
    JS_FreeValue(ctx, args[1]);
}

/* the answer that carries a file (ticket.h) or what was read, which goes in it as it is and not as JSON. ud: the ticket's kind. It is
 * the agent's run when the agent asked, whatever the person did since: said here, never the other way round (a request of the person's
 * answers as any callback does). Its promise jobs run now, so no other answer's origin becomes theirs. */
void js_fs_end(void *ud, FsaResult *r) {
    if (!ctx) return;
    JSValue a = JS_ParseJSON(ctx, r->json, strlen(r->json), "<fs>");
    if (JS_IsException(a)) { JS_FreeValue(ctx, JS_GetException(ctx)); a = JS_NewObject(ctx); JS_SetPropertyStr(ctx, a, "error", JS_NewString(ctx, "sys.badArgument")); }
    if (r->data) JS_SetPropertyStr(ctx, a, "data", r->as == FSR_BINARY ? JS_NewArrayBufferCopy(ctx, (const uint8_t *)r->data, r->len) : JS_NewStringLen(ctx, r->data, r->len));
    if (r->made && (intptr_t)ud) JS_SetPropertyStr(ctx, a, "file", JS_NewInt32(ctx, ticket_open(r->made, (int)(intptr_t)ud)));
    JSValueConst args[2] = { JS_NewInt32(ctx, r->req), a };
    next_origin = r->origin >= HANDS_ORIGIN_AGENT ? HANDS_ORIGIN_AGENT : -1;
    JS_FreeValue(ctx, call_global("__lordFsReply", 2, args));
    next_origin = -1;
    ticket_close();
    JS_FreeValue(ctx, a);
    drain_jobs();
}

void js_fs_dispatch(void) {
    if (!ctx) return;
    if (fsasync_dispatch(fs_reply, NULL)) drain_jobs();
}

/* lord.fs.watch (fswatch.c): a watched folder changed → its fn({ changed: true, overflow, gone }), no file names. */
static void fswatch_call(void *ud, int id, int overflow, int gone) {
    (void)ud;
    JSValue fn = js_sys_fswatch_fn(ctx, id);
    if (!JS_IsFunction(ctx, fn)) { JS_FreeValue(ctx, fn); return; }
    JSValue ev = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, ev, "changed", JS_TRUE);
    JS_SetPropertyStr(ctx, ev, "overflow", JS_NewBool(ctx, overflow));
    JS_SetPropertyStr(ctx, ev, "gone", JS_NewBool(ctx, gone));
    js_run_begin();
    JSValue r = JS_Call(ctx, fn, JS_UNDEFINED, 1, (JSValueConst *)&ev);
    if (JS_IsException(r)) dump_exception(ctx);
    JSAtom name = JS_NewAtom(ctx, "lord.fs.watch");
    js_run_called(name, 0, NULL);
    JS_FreeAtom(ctx, name);
    JS_FreeValue(ctx, r);
    JS_FreeValue(ctx, ev);
    JS_FreeValue(ctx, fn);
}

void js_fswatch_dispatch(double now) {
    if (!ctx) return;
    if (fswatch_dispatch(now, fswatch_call, NULL)) drain_jobs();
}

/* Network (net/state.c): something changed in links, addresses or routes → __lordNet("link"|"addr"|"route"). */
/* Disks (disk/disk.c): something was mounted, unmounted, plugged in or changed → __lordDisks(what). */
/* Machines (ui/js_vm.c "the machines' state for the shell"): __lordVm('library') when the library changed,
 * __lordVm('state', json) when what runs or what is in apps mode changed */
void js_vm_library_event(void) {
    if (!ctx) return;
    JSValue arg = JS_NewString(ctx, "library");
    JS_FreeValue(ctx, call_global("__lordVm", 1, &arg));
    JS_FreeValue(ctx, arg);
    drain_jobs();
}

void js_vm_state_event(const char *json) {
    if (!ctx || !json) return;
    JSValue args[2] = { JS_NewString(ctx, "state"), JS_NewString(ctx, json) };
    JS_FreeValue(ctx, call_global("__lordVm", 2, args));
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    drain_jobs();
}

void js_disk_event(const char *what) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst arg = JS_NewString(ctx, what);
    JS_FreeValue(ctx, call_global("__lordDisks", 1, &arg));
    JS_FreeValue(ctx, arg);
    drain_jobs();
}

/* safes (safe/safe.h): globalThis.__lordSafe(id, what, json), and what the Passwords app asked the desktop for */
void js_safe_event(int id, const char *what, const char *json) {
    if (!ctx) return;
    JSValueConst args[3] = { JS_NewInt32(ctx, id), JS_NewString(ctx, what), json ? JS_NewString(ctx, json) : JS_UNDEFINED };
    JS_FreeValue(ctx, call_global("__lordSafe", 3, args));
    JS_FreeValue(ctx, args[1]);
    JS_FreeValue(ctx, args[2]);
    drain_jobs();
}
void js_safe_ask(const char *kind, const char *path) {
    if (!ctx) return;
    JSValueConst args[2] = { JS_NewString(ctx, kind), JS_NewString(ctx, path) };
    JS_FreeValue(ctx, call_global("__lordSafeAsk", 2, args));
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    drain_jobs();
}
/* in the Passwords app: globalThis.__lordSafeRows(json) */
void js_brokersafe_rows(const char *json, size_t n) {
    if (!ctx) return;
    JSValueConst arg = JS_NewStringLen(ctx, json, n);
    JS_FreeValue(ctx, call_global("__lordSafeRows", 1, &arg));
    JS_FreeValue(ctx, arg);
    drain_jobs();
}

void js_net_event(const char *what) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst arg = JS_NewString(ctx, what);
    JS_FreeValue(ctx, call_global("__lordNet", 1, &arg));
    JS_FreeValue(ctx, arg);
    drain_jobs();
}

/* Terminal events (title, directory, bell, exit...) → __lordTerm(id, type, data). */
/* Logs (js_logs.c): "result" (id of a finished query), "journal" or "file" (name)
 * → __lordLogs(type, id, name). */
void js_logs_event(const char *kind, int id, const char *name) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst args[3] = { JS_NewString(ctx, kind), JS_NewInt32(ctx, id), JS_NewString(ctx, name) };
    JS_FreeValue(ctx, call_global("__lordLogs", 3, args));
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[2]);
    drain_jobs();
}

/* The cube (cube/input.c): "open", "face", "closed" → __lordCube(type, data) */
void js_cube_event(const char *type, const char *json) {
    if (!ctx) return;
    JSValueConst args[2] = { JS_NewString(ctx, type), JS_ParseJSON(ctx, json, strlen(json), "<cube>") };
    if (JS_IsException(args[1])) { JS_FreeValue(ctx, JS_GetException(ctx)); args[1] = JS_NULL; }
    JS_FreeValue(ctx, call_global("__lordCube", 2, args));
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    drain_jobs();
}

/* Settings' hardware modules (src/hw): "display", "idle", "power", "bt", "bt-prompt", "bt-result",
 * "ppd", "ppd-result", "timedate" → __lordHw(kind, data). */
void js_hw_event(const char *kind, const char *json) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst args[2] = { JS_NewString(ctx, kind), JS_ParseJSON(ctx, json, strlen(json), "<hw>") };
    if (JS_IsException(args[1])) { JS_FreeValue(ctx, JS_GetException(ctx)); args[1] = JS_NULL; }
    JS_FreeValue(ctx, call_global("__lordHw", 2, args));
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    drain_jobs();
}

/* Privileged helper responses: kind = LOG | OK | ERR. The promise jobs they leave (React's render of what a line
 * changed) run once for all the lines of a read, at js_admin_events_done: a job's progress lines arrive several a
 * second, and dpkg's output many more while it unpacks. Until 0.8.10.3 each line ran them, so the Store drew itself
 * again for every line from inside admin_dispatch (#498: a 0.8.9 guest's desktop froze there while it updated to
 * 0.8.10.1, until the watchdog stopped the render halfway). */
void js_admin_event(int id, const char *kind, const char *text) {
    if (js_vm_admin_reply(id, kind, text)) return;
    if (js_hands_admin_reply(id, kind, text)) return;   /* user-verify's answer: Hands' grant (js_hands.c), never JS's */      /* Machines' vm-usb-allow: its descriptor is lord-vm's, not JS's */
    if (safe_admin_reply(id, kind, text)) return;       /* safe-open and safe-close: the safe's own request (safe/safe.c) */
    if (js_androidstore_admin_reply(id, kind, text)) return;   /* android-app-install/-remove: the Store's job finishes in C */
    if (!ctx) return;
    JSValueConst args[3] = { JS_NewInt32(ctx, id), JS_NewString(ctx, kind), JS_NewString(ctx, text) };
    JS_FreeValue(ctx, call_global("__lordAdmin", 3, args));
    JS_FreeValue(ctx, args[1]);
    JS_FreeValue(ctx, args[2]);
}

/* after admin_dispatch(js_admin_event): the jobs its lines left, once (above) */
void js_admin_events_done(void) {
    if (ctx) drain_jobs();
}

/* The clipboard changed (copy in the terminal, in a field, in a Linux app): notifies JS
 * (history). Called on every loop iteration; it only compares two numbers. */
void js_clipboard_poll(void) {
    if (!ctx) return;
    static unsigned seen_text, seen_img;
    unsigned g = term_clipboard_gen(), gi = wl_clip_image_gen();
    if (!ctx || (g == seen_text && gi == seen_img)) return;
    seen_text = g;
    seen_img = gi;
    JS_FreeValue(ctx, call_global("__lordClipboard", 0, NULL));
    drain_jobs();
}

/* Remote desktop: who is watching this session from the network (JSON [{ip, user}]). */
void js_remote_event(const char *json) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst args[1] = { JS_NewString(ctx, json) };
    JS_FreeValue(ctx, call_global("__lordRemote", 1, args));
    JS_FreeValue(ctx, args[0]);
    drain_jobs();
}

/* Hands (hands/hands.h): an agent's call answered by the shell → __lordHands(op, json), sdk/hands.jsx; its answer is
 * JSON text (malloc'd), NULL when the shell has none. */
char *js_hands_call(const char *op, const char *json) {
    if (!ctx || !op || !json) return NULL;
    JSValueConst args[2] = { JS_NewString(ctx, op), JS_NewString(ctx, json) };
    JSValue r = call_global("__lordHands", 2, args);
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    char *out = NULL;
    if (JS_IsString(r)) {
        size_t n = 0;
        const char *s = JS_ToCStringLen(ctx, &n, r);
        if (s) { out = malloc(n + 1); if (out) { memcpy(out, s, n); out[n] = 0; } JS_FreeCString(ctx, s); }
    }
    JS_FreeValue(ctx, r);
    drain_jobs();
    return out;
}

/* Hands in an isolated system app's process (app/appclient.c hands_ask): the session's question about this app's own
 * windows → __lordHandsApp(json), runtime/app-host.js; its answer is JSON text (malloc'd), NULL when the host has none */
char *js_hands_app_call(const char *json) {
    if (!ctx || !json) return NULL;
    JSValueConst args[1] = { JS_NewString(ctx, json) };
    JSValue r = call_global("__lordHandsApp", 1, args);
    JS_FreeValue(ctx, args[0]);
    char *out = NULL;
    if (JS_IsString(r)) {
        size_t n = 0;
        const char *s = JS_ToCStringLen(ctx, &n, r);
        if (s) { out = malloc(n + 1); if (out) { memcpy(out, s, n); out[n] = 0; } JS_FreeCString(ctx, s); }
    }
    JS_FreeValue(ctx, r);
    drain_jobs();
    return out;
}

/* A secret field (secret/secfield.h): "change" with the number of characters, "submit", "cancel", "closed" →
 * __lordSecret(handle, what, chars). Never any text. */
/* a read of lord-vault that lord-server did not wait for has its answer (lord.secret.keepSaved, lord.mail.authKept):
 * __lordSecretAsync(id, word, token). A closed word and a number; never text. */
void js_secret_async_event(int id, const char *word, int token) {
    if (!ctx || !word) return;
    JSValueConst args[3] = { JS_NewInt32(ctx, id), JS_NewString(ctx, word), JS_NewInt32(ctx, token) };
    JS_FreeValue(ctx, call_global("__lordSecretAsync", 3, args));
    JS_FreeValue(ctx, args[1]);
    drain_jobs();
}

void js_secfield_event(int handle, const char *what, size_t chars) {
    if (!ctx || !what) return;
    JSValueConst args[3] = { JS_NewInt32(ctx, handle), JS_NewString(ctx, what), JS_NewInt32(ctx, chars > 1024 ? 1024 : (int)chars) };
    JS_FreeValue(ctx, call_global("__lordSecret", 3, args));
    JS_FreeValue(ctx, args[1]);
    drain_jobs();
}

/* Hands: the clients changed, a prompt, Stop, a log line → __lordHandsEvent(json) */
void js_hands_event(const char *json) {
    if (!ctx || !json) return;
    JSValueConst args[1] = { JS_NewString(ctx, json) };
    JS_FreeValue(ctx, call_global("__lordHandsEvent", 1, args));
    JS_FreeValue(ctx, args[0]);
    drain_jobs();
}

/* The screen-sharing API (remote/share.c): its prompt and indicator → __lordShare(json), sdk/share.js. */
void js_share_event(const char *json) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst args[1] = { JS_NewString(ctx, json) };
    JS_FreeValue(ctx, call_global("__lordShare", 1, args));
    JS_FreeValue(ctx, args[0]);
    drain_jobs();
}

/* Remote desktop: lord-sessiond's notice for the user on the monitor (RP_NOTICE, e.g. a source blocked
 * after failed logins) → __lordRemoteNotice(object). sdk/remote.js shows it as a notification. */
void js_remote_notice(const char *json) {
    if (!ctx) return;
    if (!ctx) return;
    JSValue v = JS_ParseJSON(ctx, json, strlen(json), "<remote-notice>");
    if (JS_IsException(v)) { JS_FreeValue(ctx, JS_GetException(ctx)); return; }
    JSValueConst args[1] = { v };
    JS_FreeValue(ctx, call_global("__lordRemoteNotice", 1, args));
    JS_FreeValue(ctx, v);
    drain_jobs();
}

/* Broker of isolated .lpk apps: "prompt" (ask for a permission) or "device" (indicator) →
 * __lordBroker(kind, json). The theme handles it in sdk/privacy.js. */
void js_broker_event(const char *kind, const char *json) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst args[2] = { JS_NewString(ctx, kind), JS_ParseJSON(ctx, json, strlen(json), "<broker>") };
    JS_FreeValue(ctx, call_global("__lordBroker", 2, args));
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    drain_jobs();
}

/* Process of an isolated app: events lord-server sends through the broker (theme, language…) →
 * __lordBrokerEvent(type, data). See runtime/app-host.js. */
void js_broker_app_event(const char *kind, const char *json, size_t len) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst args[2] = { JS_NewString(ctx, kind), JS_ParseJSON(ctx, json, len, "<broker>") };
    if (JS_IsException(args[1])) { JS_FreeValue(ctx, JS_GetException(ctx)); args[1] = JS_NULL; }
    JS_FreeValue(ctx, call_global("__lordBrokerEvent", 2, args));
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    drain_jobs();
}

/* Login screen (greeter theme): notices and responses from lord-sessiond. */
void js_greeter_event(const char *json) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst args[1] = { JS_NewString(ctx, json) };
    JS_FreeValue(ctx, call_global("__lordGreeter", 1, args));
    JS_FreeValue(ctx, args[0]);
    drain_jobs();
}

/* The screen changed size: lord.screen is updated and the theme is notified (__lordScreen). */
/* The displays (docs/DISPLAYS.md): main.c keeps the JSON; lord.screen.displays and .mirror. */
static char displays_json[4096] = "{\"mirror\":false,\"displays\":[]}";
void js_set_displays(const char *json) { snprintf(displays_json, sizeof displays_json, "%s", json); }
static void set_screen_displays(JSValue screen) {
    JSValue d = JS_ParseJSON(ctx, displays_json, strlen(displays_json), "<displays>");
    if (JS_IsException(d)) { JS_FreeValue(ctx, JS_GetException(ctx)); return; }
    JS_SetPropertyStr(ctx, screen, "displays", JS_GetPropertyStr(ctx, d, "displays"));
    JS_SetPropertyStr(ctx, screen, "mirror", JS_GetPropertyStr(ctx, d, "mirror"));
    JS_FreeValue(ctx, d);
}

void js_screen_resized(void) {
    if (!ctx) return;
    if (!ctx) return;
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue lord = JS_GetPropertyStr(ctx, g, "lord");
    JSValue screen = JS_GetPropertyStr(ctx, lord, "screen");
    if (JS_IsObject(screen)) {
        JS_SetPropertyStr(ctx, screen, "width", JS_NewFloat64(ctx, ui.width));
        JS_SetPropertyStr(ctx, screen, "height", JS_NewFloat64(ctx, ui.height));
        set_screen_displays(screen);
    }
    JS_FreeValue(ctx, screen);
    JS_FreeValue(ctx, lord);
    JS_FreeValue(ctx, g);
    JS_FreeValue(ctx, call_global("__lordScreen", 0, NULL));
    drain_jobs();
}

void js_term_event(int id, const char *type, const char *data) {
    if (!ctx) return;
    if (!ctx) return;
    JSValueConst args[3] = { JS_NewInt32(ctx, id), JS_NewString(ctx, type), JS_NewString(ctx, data) };
    JS_FreeValue(ctx, call_global("__lordTerm", 3, args));
    JS_FreeValue(ctx, args[1]);
    JS_FreeValue(ctx, args[2]);
    drain_jobs();
}
