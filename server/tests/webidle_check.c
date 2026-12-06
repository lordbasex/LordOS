/* webidle_check.c — "Free memory when hidden" (src/web/webidle.c, webrest.h) on the real engine, headless
 * (WPEPlatform), with a 2 s mark instead of 15 min. Run from server/ (tests/run_suites.sh runs both):
 *
 *   build/webidle-check off    the switch off: a page out of sight for 3 marks keeps its web process (it still
 *                              answers a script) and nothing is reloaded
 *   build/webidle-check on     the switch on: past the mark the web process is ended, web-process-terminated says it
 *                              was webidle.c's (web_idle_take) and nothing loads while hidden; shown again, the page
 *                              loads again in a new web process and answers
 *
 * With WebKit's sandbox on and an ephemeral session. lord-web's own pieces webidle.c calls (the registry, its log, the
 * reload) are stand-ins here. Prints one line per step; exit 0 when the mode's checks pass. */
#include "../src/web/web.h"

#include <wpe/headless/wpe-headless.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static GMainLoop *loop;
static Web web;
static int ok, terminated, ours, reloads, loads, mode_on;
static WPEView *wview;

static const char PAGE[] = "<!doctype html><title>start</title><script>"
    "let n = 0; setInterval(() => { n++; }, 200); document.title = 'ready';</script>";

/* lord-web's pieces (webengine.c, webmain.c, webwin.c) */
double web_now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}
void web_registry_refresh(Web *w) { (void)w; }
void web_note(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    printf("lord-web: ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
    fflush(stdout);
}
/* lord-web reloads the app's address; a page given as HTML has none, so it is given again */
void web_reload(Web *w) { reloads++; webkit_web_view_load_html(w->view, PAGE, "https://lordos.invalid/"); }

static void on_crash(WebKitWebView *v, WebKitWebProcessTerminationReason why, gpointer d) {
    (void)v; (void)d;
    terminated++;
    ours = web_idle_take(&web);
    printf("web process ended: %s, %s\n", why == WEBKIT_WEB_PROCESS_TERMINATED_BY_API ? "by the API" : "otherwise", ours ? "webidle's" : "not webidle's");
    fflush(stdout);
}

static void on_load(WebKitWebView *v, WebKitLoadEvent e, gpointer d) {
    (void)v; (void)d;
    if (e == WEBKIT_LOAD_FINISHED) loads++;
}

static void answered(GObject *o, GAsyncResult *r, gpointer d) {
    GError *e = NULL;
    JSCValue *v = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(o), r, &e);
    int n = v ? jsc_value_to_int32(v) : -1;
    if (v) g_object_unref(v);
    const char *what = d;
    if (e) { printf("%s: the page does not answer (%s)\n", what, e->message); g_error_free(e); }
    else printf("%s: the page answers (%d timer ticks; %d loads)\n", what, n, loads);
    fflush(stdout);
    if (!strcmp(what, "off")) ok = n > 0 && !terminated && !reloads && loads == 1;
    else ok = n >= 0 && terminated == 1 && ours && reloads == 1 && loads == 2 && !web_idle_discarded();
    g_main_loop_quit(loop);
}

static gboolean finish_off(gpointer d) {
    (void)d;
    webkit_web_view_evaluate_javascript(web.view, "n", -1, NULL, NULL, NULL, answered, "off");
    return G_SOURCE_REMOVE;
}

static gboolean check_answer(gpointer d) {
    (void)d;
    webkit_web_view_evaluate_javascript(web.view, "n", -1, NULL, NULL, NULL, answered, "on");
    return G_SOURCE_REMOVE;
}

static gboolean show(gpointer d) {
    (void)d;
    printf("hidden for 4 s: %d ended, %d reloads, %s\n", terminated, reloads, web_idle_discarded() ? "discarded" : "not discarded");
    fflush(stdout);
    if (terminated != 1 || !ours || reloads || !web_idle_discarded()) { g_main_loop_quit(loop); return G_SOURCE_REMOVE; }
    wpe_view_map(wview);
    web_idle_visible(&web, 1);
    g_timeout_add(2500, check_answer, NULL);
    return G_SOURCE_REMOVE;
}

static gboolean hide(gpointer d) {
    (void)d;
    printf("the page loaded; hidden now\n");
    fflush(stdout);
    wpe_view_unmap(wview);
    web_idle_visible(&web, 0);
    if (mode_on) g_timeout_add(4000, show, NULL);
    else g_timeout_add(6000, finish_off, NULL);
    return G_SOURCE_REMOVE;
}

static gboolean on_timeout(gpointer d) {
    (void)d;
    printf("timed out\n");
    g_main_loop_quit(loop);
    return G_SOURCE_REMOVE;
}

int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "";
    mode_on = !strcmp(mode, "on");
    if (!mode_on && strcmp(mode, "off")) { fprintf(stderr, "usage: webidle-check off|on\n"); return 2; }
    if (getenv("WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS")) { fprintf(stderr, "WebKit's sandbox stays on\n"); return 2; }
    web_idle_set_discard_ms(2000);
    web.app.discard_hidden = mode_on;
    WebKitWebContext *ctx = webkit_web_context_new();
    WebKitNetworkSession *session = webkit_network_session_new_ephemeral();
    WPEDisplay *disp = wpe_display_headless_new();
    web.view = g_object_new(WEBKIT_TYPE_WEB_VIEW, "display", disp, "web-context", ctx, "network-session", session, NULL);
    wview = webkit_web_view_get_wpe_view(web.view);
    wpe_view_map(wview);
    g_signal_connect(web.view, "web-process-terminated", G_CALLBACK(on_crash), NULL);
    g_signal_connect(web.view, "load-changed", G_CALLBACK(on_load), NULL);
    web_idle_init(&web);
    printf("engine: WPE WebKit %u.%u.%u, switch %s\n", webkit_get_major_version(), webkit_get_minor_version(), webkit_get_micro_version(), mode);
    webkit_web_view_load_html(web.view, PAGE, "https://lordos.invalid/");
    loop = g_main_loop_new(NULL, FALSE);
    g_timeout_add(1500, hide, NULL);
    g_timeout_add_seconds(20, on_timeout, NULL);
    g_main_loop_run(loop);
    printf("webidle-check %s: %s\n", mode, ok ? "ok" : "FAILED");
    return ok ? 0 : 1;
}
