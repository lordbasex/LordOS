/* wmbench — one WPE WebKit 2.54 page on WPEPlatform's headless display, driven through the visibility states lord-web
 * uses, with the PSS of its process tree sampled. Settings mirror lord-web's webengine.c.
 *
 *   wmbench URL LABEL PLAN [--limit-mb N --poll S] [--sample S]
 *   PLAN: comma list of action@seconds: hide (unmap), leave (view out of its toplevel), enter, show (enter + map; after
 *         a discard, the page loads again), discard (the web process ended, as "Free memory when hidden" does), trim
 *         (a malloc_trim of this process), quit.
 * Output lines (stdout): "pss t=<s> label=<l> state=<s> self=<kB> web=<kB> net=<kB> other=<kB> total=<kB> swap=<kB>"
 * (self: this process, WebKit's UI process, as lord-web), "notify t=<s> label=<l> state=<s> latency_ms=<ms>" (a
 * Notification whose body carries "t=<send time in ms>", as tools/bench/webmem/chat.html makes them), "restore t=<s>
 * label=<l> first_frame_ms=<ms>", "loaded t=<s> label=<l> after_show_ms=<ms>" (after a discard). Notifications are
 * allowed for http://127.0.0.1:8765 (server.mjs) only. Part of docs/WEBAPPS.md "Out of sight: memory"; run.sh. */
#include <wpe/webkit.h>
#include <wpe/headless/wpe-headless.h>
#include <dirent.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

static WebKitWebView *view;
static WPEView *wview;
static WPEToplevel *top;
static const char *label;
static gint64 t0;
static char state[32] = "visible";
static gint64 show_at;
static int sample_s = 10;
static int discarded;
static gint64 reload_at;
static void on_load(WebKitWebView *v, WebKitLoadEvent e, gpointer d) { (void)v; (void)d; if (e == WEBKIT_LOAD_FINISHED && reload_at) { printf("loaded t=%.0f label=%s after_show_ms=%.0f\n", (g_get_monotonic_time() - t0) / 1e6, label, (g_get_monotonic_time() - reload_at) / 1000.0); fflush(stdout); reload_at = 0; } }

static double now_s(void) { return (g_get_monotonic_time() - t0) / 1e6; }
static long long wall_ms(void) { struct timeval tv; gettimeofday(&tv, NULL); return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000; }

static long long field(const char *path, const char *key) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[256];
    long long v = -1;
    size_t kl = strlen(key);
    while (fgets(line, sizeof line, f)) if (!strncmp(line, key, kl)) { v = atoll(line + kl); break; }
    fclose(f);
    return v;
}
static int ppid_of(int pid, char *comm, size_t n) {
    char p[64], buf[512];
    snprintf(p, sizeof p, "/proc/%d/stat", pid);
    FILE *f = fopen(p, "r");
    if (!f) return -1;
    size_t r = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[r] = 0;
    char *l = strchr(buf, '('), *e = strrchr(buf, ')');
    if (!l || !e) return -1;
    snprintf(comm, n, "%.*s", (int)(e - l - 1), l + 1);
    int pp = -1;
    sscanf(e + 2, "%*c %d", &pp);
    return pp;
}

static void sample(void) {
    int pids[4096], pp[4096];
    char comms[4096][32];
    int n = 0;
    DIR *d = opendir("/proc");
    struct dirent *e;
    while (d && (e = readdir(d)) && n < 4096) {
        int pid = atoi(e->d_name);
        if (pid <= 0) continue;
        int p = ppid_of(pid, comms[n], sizeof comms[n]);
        if (p < 0) continue;
        pids[n] = pid; pp[n] = p; n++;
    }
    if (d) closedir(d);
    int self = getpid();
    char in[4096] = {0};
    for (int i = 0; i < n; i++) if (pids[i] == self) in[i] = 1;
    for (int changed = 1; changed;) {
        changed = 0;
        for (int i = 0; i < n; i++) if (!in[i]) for (int j = 0; j < n; j++) if (in[j] && pp[i] == pids[j]) { in[i] = 1; changed = 1; break; }
    }
    long long selfk = 0, web = 0, net = 0, other = 0, swap = 0;
    for (int i = 0; i < n; i++) {
        if (!in[i]) continue;
        char p[64];
        snprintf(p, sizeof p, "/proc/%d/smaps_rollup", pids[i]);
        long long pss = field(p, "Pss:"), sw = field(p, "SwapPss:");
        if (pss < 0) continue;
        if (sw > 0) swap += sw;
        if (pids[i] == self) selfk += pss;
        else if (strstr(comms[i], "WebProcess") || strstr(comms[i], "WPEWebProcess")) web += pss;
        else if (strstr(comms[i], "NetworkProcess") || strstr(comms[i], "Network")) net += pss;
        else other += pss;
    }
    printf("pss t=%.0f label=%s state=%s self=%lld web=%lld net=%lld other=%lld total=%lld swap=%lld\n", now_s(), label, state, selfk, web, net, other,
           selfk + web + net + other, swap);
    fflush(stdout);
}
static gboolean sample_tick(gpointer d) { (void)d; sample(); return G_SOURCE_CONTINUE; }

static void frame_shown(WebKitWebView *v, gpointer d) {
    (void)v; (void)d;
    if (show_at) {
        printf("restore t=%.0f label=%s first_frame_ms=%.1f\n", now_s(), label, (g_get_monotonic_time() - show_at) / 1000.0);
        fflush(stdout);
        show_at = 0;
    }
}

static gboolean on_notify(WebKitWebView *v, WebKitNotification *n, gpointer d) {
    (void)v; (void)d;
    const char *body = webkit_notification_get_body(n);
    const char *t = body ? strstr(body, "t=") : NULL;
    if (t) printf("notify t=%.0f label=%s state=%s latency_ms=%lld\n", now_s(), label, state, wall_ms() - atoll(t + 2));
    else printf("notify t=%.0f label=%s state=%s body=%s\n", now_s(), label, state, body ? body : "");
    fflush(stdout);
    return TRUE;
}
static gboolean on_perm(WebKitWebView *v, WebKitPermissionRequest *r, gpointer d) {
    (void)v; (void)d;
    if (WEBKIT_IS_NOTIFICATION_PERMISSION_REQUEST(r)) { webkit_permission_request_allow(r); return TRUE; }
    webkit_permission_request_deny(r);
    return TRUE;
}

typedef struct { char act[16]; int at; } Step;
static void act(const char *a) {
    if (!strcmp(a, "hide")) { wpe_view_unmap(wview); snprintf(state, sizeof state, "hidden"); }
    else if (!strcmp(a, "leave")) { wpe_view_set_toplevel(wview, NULL); snprintf(state, sizeof state, "left"); }
    else if (!strcmp(a, "enter")) { wpe_view_set_toplevel(wview, top); }
    else if (!strcmp(a, "show")) {
        show_at = g_get_monotonic_time();
        if (!wpe_view_get_toplevel(wview)) wpe_view_set_toplevel(wview, top);
        if (discarded) { discarded = 0; reload_at = g_get_monotonic_time(); webkit_web_view_reload(view); }
        wpe_view_set_visible(wview, TRUE);
        wpe_view_map(wview);
        snprintf(state, sizeof state, "visible");
    }
    else if (!strcmp(a, "trim")) malloc_trim(0);
    else if (!strcmp(a, "discard")) { discarded = 1; webkit_web_view_terminate_web_process(view); snprintf(state, sizeof state, "discarded"); }
    else if (!strcmp(a, "quit")) { sample(); exit(0); }
    printf("act t=%.0f label=%s %s\n", now_s(), label, a);
    fflush(stdout);
    sample();
}
static gboolean step_cb(gpointer d) { act(((Step *)d)->act); return G_SOURCE_REMOVE; }

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: wmbench URL LABEL PLAN [--limit-mb N] [--poll S] [--sample S]\n"); return 2; }
    const char *url = argv[1];
    label = argv[2];
    char *plan = g_strdup(argv[3]);
    int limit_mb = 0, poll = 30;
    for (int i = 4; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--limit-mb")) limit_mb = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--poll")) poll = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--sample")) sample_s = atoi(argv[i + 1]);
    }
    t0 = g_get_monotonic_time();

    /* lord-web's settings (webengine.c): limit = RAM up to 3 GB, 0.33 / 0.5, poll 30 s, document browser model */
    WebKitMemoryPressureSettings *mp = webkit_memory_pressure_settings_new();
    webkit_memory_pressure_settings_set_memory_limit(mp, limit_mb ? (guint)limit_mb : 3072);
    webkit_memory_pressure_settings_set_conservative_threshold(mp, 0.33);
    webkit_memory_pressure_settings_set_strict_threshold(mp, 0.5);
    webkit_memory_pressure_settings_set_poll_interval(mp, poll);
    webkit_network_session_set_memory_pressure_settings(mp);
    webkit_web_context_set_cache_model(NULL, WEBKIT_CACHE_MODEL_DOCUMENT_BROWSER);
    WebKitWebContext *ctx = g_object_new(WEBKIT_TYPE_WEB_CONTEXT, "memory-pressure-settings", mp, NULL);
    webkit_memory_pressure_settings_free(mp);
    webkit_web_context_set_cache_model(ctx, WEBKIT_CACHE_MODEL_DOCUMENT_BROWSER);

    char *base = g_strdup_printf("%s/profile-%s", g_get_tmp_dir(), label);
    char *data = g_build_filename(base, "data", NULL), *cache = g_build_filename(base, "cache", NULL);
    WebKitNetworkSession *ns = webkit_network_session_new(data, cache);

    WebKitSecurityOrigin *o = webkit_security_origin_new_for_uri("http://127.0.0.1:8765/");
    GList *allowed = g_list_append(NULL, o);
    webkit_web_context_initialize_notification_permissions(ctx, allowed, NULL);

    WebKitSettings *st = webkit_settings_new_with_settings("enable-page-cache", FALSE, "enable-media-stream", TRUE, "enable-webrtc", TRUE,
                                                           "enable-mediasource", TRUE, "enable-html5-local-storage", TRUE, NULL);
    static const char *const on[] = { "HiddenPageDOMTimerThrottling", "HiddenPageCSSAnimationSuspension" };
    WebKitFeatureList *all = webkit_settings_get_all_features();
    for (gsize i = 0; all && i < webkit_feature_list_get_length(all); i++) {
        WebKitFeature *f = webkit_feature_list_get(all, i);
        for (size_t k = 0; k < G_N_ELEMENTS(on); k++)
            if (!g_strcmp0(webkit_feature_get_identifier(f), on[k])) webkit_settings_set_feature_enabled(st, f, TRUE);
    }
    webkit_settings_set_user_agent(st, "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/142.0.0.0 Safari/537.36");

    WPEDisplay *disp = wpe_display_headless_new();
    view = g_object_new(WEBKIT_TYPE_WEB_VIEW, "display", disp, "web-context", ctx, "network-session", ns, "settings", st, NULL);
    wview = webkit_web_view_get_wpe_view(view);
    top = wpe_view_get_toplevel(wview);
    if (top) { g_object_ref(top); wpe_toplevel_resize(top, 1600, 1000); }
    wpe_view_map(wview);
    g_signal_connect(view, "show-notification", G_CALLBACK(on_notify), NULL);
    g_signal_connect(view, "permission-request", G_CALLBACK(on_perm), NULL);
    g_signal_connect(view, "load-changed", G_CALLBACK(on_load), NULL);
    webkit_web_view_add_frame_displayed_callback(view, (WebKitFrameDisplayedCallback)frame_shown, NULL, NULL);
    webkit_web_view_load_uri(view, url);

    for (char *tok = strtok(plan, ","); tok; tok = strtok(NULL, ",")) {
        Step *s = g_new0(Step, 1);
        char *at = strchr(tok, '@');
        if (!at) continue;
        snprintf(s->act, sizeof s->act, "%.*s", (int)(at - tok), tok);
        s->at = atoi(at + 1);
        g_timeout_add_seconds(s->at, step_cb, s);
    }
    g_timeout_add_seconds(sample_s, sample_tick, NULL);
    printf("start label=%s url=%s toplevel=%s\n", label, url, top ? "yes" : "no");
    fflush(stdout);
    g_main_loop_run(g_main_loop_new(NULL, FALSE));
    return 0;
}
