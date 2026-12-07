/* webrelease_check.c — WebKit's memory release of a web process whose pages are all out of sight (LordOS's WebKit patch
 * lordos-hidden-memory-release.patch, +4.4; docs/WEBAPPS.md "Out of sight: memory"), on the real engine, headless
 * (WPEPlatform), with WebKit's sandbox on and lord-web's memory pressure settings (webengine.c's web_context_new).
 *
 *   build/webrelease-check plain [--expect-release]
 *       a page with 40 decoded 1000×1000 pictures, some garbage, and a Notification every 2 s; visible 15 s, then out of
 *       sight (the view unmapped, as lord-web does) for 230 s, then shown. The web process's PSS just before the 120 s
 *       mark (at 105 s), after it (140 s) and later (225 s). With --expect-release: the PSS falls by at least 15 %
 *       across the mark and by no more than 5 % more afterwards (one release, not one per poll), the notifications go
 *       on while it is hidden (at least 80 % of the expected ones), and shown again the page paints and answers.
 *       Without it: the numbers are only printed (an engine without the patch).
 *   build/webrelease-check capture [--expect-release]
 *       the same page also holding WebKit's mock microphone (getUserMedia): no release across the mark (the PSS falls by
 *       less than 8 %), as the patch keeps a page that captures.
 *   build/webrelease-check audio [--expect-release]
 *       the same page playing a WebAudio tone: no release across the mark. Skipped ("skipped: no audio output") when
 *       WebKit never says it plays audio (no sound server, e.g. a build chroot).
 *
 * --quick runs a tenth of the times, to check the test itself (no release can come then). The page is served over HTTP
 * on the loopback, in a throwaway persistent session (an ephemeral one keeps Notification at "default").
 * Prints one line per step and "webrelease-check <mode>: ok" or "FAILED"; exit 0 when the mode's checks pass. */
#define _XOPEN_SOURCE 700
#include <wpe/webkit.h>
#include <wpe/headless/wpe-headless.h>
#include <dirent.h>
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#define HIDE_AT 15
#define MARK1 105
#define MARK2 140
#define MARK3 225
#define SHOW_AT 230

static GMainLoop *loop;
static WebKitWebView *view;
static WPEView *wview;
static int mode_capture, mode_audio, expect, quick, notes_all, ready, notes_hidden, hidden, audio_seen, painted_after_show, answered, ok = 1;
static gint64 t0, shown_at;
static long long pss[4];

static const char PAGE[] = "<!doctype html><title>start</title><body><script>"
    "const imgs = [];"
    "for (let i = 0; i < 40; i++) { const c = document.createElement('canvas'); c.width = c.height = 1000;"
    "  const g = c.getContext('2d'); const d = g.createImageData(1000, 1000);"
    "  for (let k = 0; k < d.data.length; k += 4) { d.data[k] = (k * 7 + i) & 255; d.data[k + 1] = (k * 13) & 255; d.data[k + 2] = i * 5; d.data[k + 3] = 255; }"
    "  g.putImageData(d, 0, 0); const im = new Image(); im.width = 100; im.height = 100; im.src = c.toDataURL('image/png'); document.body.appendChild(im); imgs.push(im); }"
    "let junk = []; for (let i = 0; i < 300000; i++) junk.push({ i, s: 'x' + i }); junk = null;"
    "let n = 0; setInterval(() => { n++; try { new Notification('t', { body: 'n=' + n }); } catch (e) {} }, 2000);"
    "window.__n = () => n; Notification.requestPermission();"
    "Promise.all(imgs.map((im) => im.decode())).then(() => { document.title = 'ready'; });"
    "</script>";

/* the page over HTTP on the loopback (a secure context with an origin of its own, for Notification); each connection
 * in a thread of its own: WebKit opens connections ahead of its requests, and one waiting must not stop the rest */
static gboolean on_http(GThreadedSocketService *svc, GSocketConnection *c, GObject *src, gpointer d) {
    (void)svc; (void)src; (void)d;
    GInputStream *in = g_io_stream_get_input_stream(G_IO_STREAM(c));
    char req[2048];
    gssize rn = g_input_stream_read(in, req, sizeof req - 1, NULL, NULL);
    req[rn > 0 ? rn : 0] = 0;
    if (getenv("WEBRELEASE_DEBUG")) fprintf(stderr, "http: %.60s\n", req);
    char *head = g_strdup_printf("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", strlen(PAGE));
    GOutputStream *out = g_io_stream_get_output_stream(G_IO_STREAM(c));
    g_output_stream_write_all(out, head, strlen(head), NULL, NULL, NULL);
    g_output_stream_write_all(out, PAGE, strlen(PAGE), NULL, NULL, NULL);
    g_io_stream_close(G_IO_STREAM(c), NULL, NULL);
    g_free(head);
    return TRUE;
}

static int rm_one(const char *p, const struct stat *st, int flag, struct FTW *f) { (void)st; (void)flag; (void)f; return remove(p); }

static double now_s(void) { return (g_get_monotonic_time() - t0) / 1e6 * (quick ? 10 : 1); }

/* the PSS of this process's WebKit web processes */
static long long web_pss(void) {
    long long sum = 0;
    DIR *d = opendir("/proc");
    struct dirent *e;
    pid_t me = getpid();
    while (d && (e = readdir(d))) {
        int pid = atoi(e->d_name);
        if (pid <= 0) continue;
        char p[64], comm[64] = "";
        snprintf(p, sizeof p, "/proc/%d/comm", pid);
        FILE *f = fopen(p, "r");
        if (!f) continue;
        if (!fgets(comm, sizeof comm, f)) comm[0] = 0;
        fclose(f);
        if (!strstr(comm, "WebProcess")) continue;
        /* one of ours: an ancestor is this process */
        int a = pid, mine = 0;
        for (int k = 0; k < 8 && a > 1 && !mine; k++) {
            char sp[64], buf[512];
            snprintf(sp, sizeof sp, "/proc/%d/stat", a);
            FILE *s = fopen(sp, "r");
            if (!s) break;
            size_t r = fread(buf, 1, sizeof buf - 1, s);
            fclose(s);
            buf[r] = 0;
            char *rp = strrchr(buf, ')');
            int pp = 0;
            if (!rp || sscanf(rp + 2, "%*c %d", &pp) != 1) break;
            if (pp == me) mine = 1;
            a = pp;
        }
        if (!mine) continue;
        snprintf(p, sizeof p, "/proc/%d/smaps_rollup", pid);
        f = fopen(p, "r");
        char line[256];
        while (f && fgets(line, sizeof line, f)) if (!strncmp(line, "Pss:", 4)) sum += atoll(line + 4);
        if (f) fclose(f);
    }
    if (d) closedir(d);
    return sum;
}

static gboolean on_notification(WebKitWebView *v, WebKitNotification *n, gpointer d) {
    (void)v; (void)n; (void)d;
    notes_all++;
    if (hidden) notes_hidden++;
    return TRUE;
}
static gboolean on_permission(WebKitWebView *v, WebKitPermissionRequest *r, gpointer d) {
    (void)v; (void)d;
    webkit_permission_request_allow(r);
    return TRUE;
}
static void on_audio(GObject *o, GParamSpec *ps, gpointer d) {
    (void)ps; (void)d;
    if (webkit_web_view_is_playing_audio(WEBKIT_WEB_VIEW(o))) audio_seen = 1;
}
static void frame_shown(WebKitWebView *v, gpointer d) {
    (void)v; (void)d;
    if (shown_at && !painted_after_show) {
        painted_after_show = 1;
        printf("shown again: first frame after %.0f ms\n", (g_get_monotonic_time() - shown_at) / 1000.0);
        fflush(stdout);
    }
}

static void finish(void) {
    double drop = pss[0] > 0 ? 1.0 - (double)pss[1] / (double)pss[0] : 0, later = pss[1] > 0 ? 1.0 - (double)pss[2] / (double)pss[1] : 0;
    int want_notes = (MARK3 - HIDE_AT) / 2 * 8 / 10;
    printf("web process PSS: %lld MB at %d s, %lld MB at %d s (%.0f %% less), %lld MB at %d s (%.0f %% less again)\n",
           pss[0] >> 10, MARK1, pss[1] >> 10, MARK2, drop * 100, pss[2] >> 10, MARK3, later * 100);
    if (quick) want_notes /= 10;
    if (mode_audio) printf("playing audio: %s\n", audio_seen ? "yes" : "no (no sound output)");
    printf("notifications: %d in all, %d while hidden (at least %d expected)\n", notes_all, notes_hidden, want_notes);
    if (!expect) { printf("(no --expect-release: numbers only)\n"); }
    else if (mode_audio && !audio_seen) { printf("webrelease-check audio: skipped: no audio output\n"); g_main_loop_quit(loop); return; }
    else if (mode_capture || mode_audio) {
        if (drop >= 0.08) { ok = 0; printf("FAIL: released while %s\n", mode_capture ? "capturing" : "playing audio"); }
    } else {
        if (drop < 0.15) { ok = 0; printf("FAIL: no release across the mark\n"); }
        if (later > 0.05) { ok = 0; printf("FAIL: released again later\n"); }
    }
    if (notes_hidden < want_notes) { ok = 0; printf("FAIL: notifications stopped while hidden\n"); }
    /* a frame after showing is reported where the display hands one back (not on every headless setup), the answer is
     * required */
    if (!painted_after_show) printf("shown again: no frame reported by this display\n");
    if (!answered) { ok = 0; printf("FAIL: shown again, the page didn't answer\n"); }
    g_main_loop_quit(loop);
}

static void on_answer(GObject *o, GAsyncResult *r, gpointer d) {
    (void)d;
    GError *e = NULL;
    JSCValue *v = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(o), r, &e);
    if (v) { answered = jsc_value_to_int32(v) > 0; g_object_unref(v); }
    if (e) g_error_free(e);
    finish();
}

static gboolean tick(gpointer d) {
    (void)d;
    if (!ready) {
        if ((g_get_monotonic_time() - t0) / 1e6 > 120) { printf("FAIL: the page never got ready\n"); ok = 0; g_main_loop_quit(loop); return G_SOURCE_REMOVE; }
        return G_SOURCE_CONTINUE;
    }
    static double ready_at = -1;
    static int step;
    if (ready_at < 0) ready_at = now_s();
    double t = now_s() - ready_at;
    if (step == 0 && t >= HIDE_AT) { step = 1; hidden = 1; wpe_view_unmap(wview); printf("hidden at %.0f s (web process %lld MB)\n", t, web_pss() >> 10); fflush(stdout); }
    else if (step == 1 && t >= HIDE_AT + MARK1) { step = 2; pss[0] = web_pss(); }
    else if (step == 2 && t >= HIDE_AT + MARK2) { step = 3; pss[1] = web_pss(); }
    else if (step == 3 && t >= HIDE_AT + MARK3) { step = 4; pss[2] = web_pss(); }
    else if (step == 4 && t >= HIDE_AT + SHOW_AT) {
        step = 5; hidden = 0; shown_at = g_get_monotonic_time();
        wpe_view_set_visible(wview, TRUE);
        wpe_view_map(wview);
        /* something to paint (a page that didn't change while hidden may show its last frame without a new one) */
        webkit_web_view_evaluate_javascript(view, "document.body.style.background = 'rgb(1,2,3)'", -1, NULL, NULL, NULL, NULL, NULL);
    } else if (step == 5 && t >= HIDE_AT + SHOW_AT + 3) {
        step = 6;
        webkit_web_view_evaluate_javascript(view, "window.__n()", -1, NULL, NULL, NULL, on_answer, NULL);
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static void on_perm_state(GObject *o, GAsyncResult *r, gpointer d) {
    (void)d;
    JSCValue *v = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(o), r, NULL);
    char *t = v ? jsc_value_to_string(v) : NULL;
    printf("Notification.permission: %s\n", t ? t : "?");
    g_free(t);
    if (v) g_object_unref(v);
}

static gboolean on_failed(WebKitWebView *v, WebKitLoadEvent e, char *uri, GError *err, gpointer d) {
    (void)v; (void)e; (void)d;
    printf("FAIL: the page didn't load (%s: %s)\n", uri, err ? err->message : "?");
    ok = 0;
    g_main_loop_quit(loop);
    return TRUE;
}

static void on_title(GObject *o, GParamSpec *ps, gpointer d) {
    (void)ps; (void)d;
    const char *t = webkit_web_view_get_title(WEBKIT_WEB_VIEW(o));
    if (getenv("WEBRELEASE_DEBUG")) fprintf(stderr, "title: %s\n", t ? t : "");
    if (t && !strcmp(t, "ready") && !ready) {
        ready = 1;
        printf("ready at %.0f s (web process %lld MB)\n", now_s(), web_pss() >> 10);
        webkit_web_view_evaluate_javascript(view, "Notification.permission", -1, NULL, NULL, NULL, on_perm_state, NULL);
        fflush(stdout);
        if (mode_capture)
            webkit_web_view_evaluate_javascript(view, "navigator.mediaDevices.getUserMedia({ audio: true }).then((s) => { window.__s = s; document.title = 'capturing'; })",
                                                -1, NULL, NULL, NULL, NULL, NULL);
        if (mode_audio)
            webkit_web_view_evaluate_javascript(view, "const a = new AudioContext(); const o = a.createOscillator(); const g = a.createGain(); g.gain.value = 0.05;"
                                                "o.connect(g).connect(a.destination); o.start(); a.resume();", -1, NULL, NULL, NULL, NULL, NULL);
    }
    if (t && !strcmp(t, "capturing")) { printf("capturing the mock microphone\n"); fflush(stdout); }
}

int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "";
    mode_capture = !strcmp(mode, "capture");
    mode_audio = !strcmp(mode, "audio");
    if (!mode_capture && !mode_audio && strcmp(mode, "plain")) { fprintf(stderr, "usage: webrelease-check plain|capture|audio [--expect-release]\n"); return 2; }
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--expect-release")) expect = 1;
        else if (!strcmp(argv[i], "--quick")) quick = 1;     /* a tenth of the times, to check the test itself: no release then */
    }
    if (getenv("WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS")) { fprintf(stderr, "WebKit's sandbox stays on\n"); return 2; }
    setvbuf(stdout, NULL, _IOLBF, 0);
    t0 = g_get_monotonic_time();
    /* lord-web's memory pressure settings (webengine.c) */
    WebKitMemoryPressureSettings *mp = webkit_memory_pressure_settings_new();
    webkit_memory_pressure_settings_set_memory_limit(mp, 3072);
    webkit_memory_pressure_settings_set_conservative_threshold(mp, 0.33);
    webkit_memory_pressure_settings_set_strict_threshold(mp, 0.5);
    webkit_memory_pressure_settings_set_poll_interval(mp, 30);
    webkit_web_context_set_cache_model(NULL, WEBKIT_CACHE_MODEL_DOCUMENT_BROWSER);
    WebKitWebContext *ctx = g_object_new(WEBKIT_TYPE_WEB_CONTEXT, "memory-pressure-settings", mp, NULL);
    webkit_memory_pressure_settings_free(mp);
    GSocketService *svc = g_threaded_socket_service_new(4);
    GInetAddress *lo = g_inet_address_new_loopback(G_SOCKET_FAMILY_IPV4);
    GSocketAddress *sa = g_inet_socket_address_new(lo, 0), *eff = NULL;
    if (!g_socket_listener_add_address(G_SOCKET_LISTENER(svc), sa, G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_TCP, NULL, &eff, NULL)) { fprintf(stderr, "no loopback port\n"); return 2; }
    g_signal_connect(svc, "run", G_CALLBACK(on_http), NULL);
    g_socket_service_start(svc);
    char url[64];
    snprintf(url, sizeof url, "http://127.0.0.1:%u/", g_inet_socket_address_get_port(G_INET_SOCKET_ADDRESS(eff)));
    WebKitSecurityOrigin *o = webkit_security_origin_new_for_uri(url);
    GList *allowed = g_list_append(NULL, o);
    webkit_web_context_initialize_notification_permissions(ctx, allowed, NULL);
    WebKitSettings *st = webkit_settings_new_with_settings("enable-media-stream", TRUE, "enable-page-cache", FALSE, NULL);
    if (mode_capture) webkit_settings_set_enable_mock_capture_devices(st, TRUE);
    /* a session with folders of its own (a throwaway one): an ephemeral session keeps Notification at "default" */
    char tmpl[] = "/tmp/webrelease-XXXXXX";
    char *base = g_mkdtemp(tmpl);
    char *dd = base ? g_build_filename(base, "data", NULL) : NULL, *cd = base ? g_build_filename(base, "cache", NULL) : NULL;
    WebKitNetworkSession *session = base ? webkit_network_session_new(dd, cd) : webkit_network_session_new_ephemeral();
    WPEDisplay *disp = wpe_display_headless_new();
    view = g_object_new(WEBKIT_TYPE_WEB_VIEW, "display", disp, "web-context", ctx, "network-session", session, "settings", st, NULL);
    wview = webkit_web_view_get_wpe_view(view);
    WPEToplevel *top = wpe_view_get_toplevel(wview);
    if (top) wpe_toplevel_resize(top, 1200, 900);
    wpe_view_map(wview);
    g_signal_connect(view, "show-notification", G_CALLBACK(on_notification), NULL);
    g_signal_connect(view, "permission-request", G_CALLBACK(on_permission), NULL);
    g_signal_connect(view, "notify::title", G_CALLBACK(on_title), NULL);
    g_signal_connect(view, "load-failed", G_CALLBACK(on_failed), NULL);
    g_signal_connect(view, "notify::is-playing-audio", G_CALLBACK(on_audio), NULL);
    webkit_web_view_add_frame_displayed_callback(view, (WebKitFrameDisplayedCallback)frame_shown, NULL, NULL);
    printf("engine: WPE WebKit %u.%u.%u, mode %s%s\n", webkit_get_major_version(), webkit_get_minor_version(), webkit_get_micro_version(), mode,
           expect ? ", release expected" : "");
    webkit_web_view_load_uri(view, url);
    g_timeout_add(500, tick, NULL);
    loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(loop);
    if (base) nftw(base, rm_one, 16, FTW_DEPTH | FTW_PHYS);
    if (mode_audio && expect && !audio_seen) return 0;
    printf("webrelease-check %s: %s\n", mode, ok ? "ok" : "FAILED");
    return ok ? 0 : 1;
}
