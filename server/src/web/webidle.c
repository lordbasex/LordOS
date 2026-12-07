/* webidle.c — lord-web follows webrest.h's tiers while its window is out of sight (docs/WEBAPPS.md, "Out of sight:
 * memory").
 *
 * webwin.c says when WebKit's view stops or starts being visible (web_idle_visible); the view's audio and capture
 * states and one timer say the rest. Only for an app whose person turned on "Free memory when hidden" (the registry's
 * discardHidden, read again at the moment it would act) does anything happen here: after WEBREST_DISCARD_MS out of
 * sight the page's web process is ended (webkit_web_view_terminate_web_process). web-process-terminated then comes
 * "terminated by the API" and web_idle_take says it was ours, so lord-web neither quits nor reloads; the page loads
 * again when the window is shown (the window keeps its last frame on lord-server meanwhile). Nothing here reaches the
 * page: no script, no message. Each step is one line in the app's log. */
#include "web.h"
#include "webrest.h"
#include "webwin.h"

#include <stdio.h>

static WebRestIn in = { .visible = 1 };
static guint timer;
static int ours;                    /* the web process is being ended here: the next termination is ours */
static int discarded;               /* the page's web process was ended while hidden: loaded again when shown */
static double refreshed = -1e12;    /* when the registry was last read again here (monotonic ms) */

static void apply(Web *w);

static gboolean tick(gpointer d) {
    timer = 0;
    apply(d);
    return G_SOURCE_REMOVE;
}

static void schedule(Web *w, double now) {
    if (timer) { g_source_remove(timer); timer = 0; }
    double at = webrest_next(&in, now);
    /* held by audio, a capture, another site, a download or a menu: looked at again in a minute, as those end without
     * telling this file (the audio and capture states do, the rest not) */
    if (at < 0 && !in.visible && in.discard && !discarded) at = now + 60000;
    if (at < 0) return;
    double wait = at - now;
    guint ms = wait <= 0 ? 0 : wait > 3600e3 ? 3600000u : (guint)(wait + 0.5);
    timer = g_timeout_add(ms + 50, tick, w);   /* a little past the mark: the tier is reached when it fires */
}

static int capturing(WebKitWebView *v) {
    return webkit_web_view_get_camera_capture_state(v) != WEBKIT_MEDIA_CAPTURE_STATE_NONE
        || webkit_web_view_get_microphone_capture_state(v) != WEBKIT_MEDIA_CAPTURE_STATE_NONE
        || webkit_web_view_get_display_capture_state(v) != WEBKIT_MEDIA_CAPTURE_STATE_NONE;
}

static void apply(Web *w) {
    if (!w->view || w->quitting) return;
    double now = web_now_ms();
    if (discarded) {
        if (!in.visible) return;
        /* shown again: the app's page in a new web process (web_reload: the address it was on, or the one that failed) */
        discarded = 0;
        web_note("shown again after %.0f min out of sight: the page loads again", (now - in.hidden_since) / 60000.0);
        w->offline_retrying = 0;
        web_reload(w);
        schedule(w, now);
        return;
    }
    /* the switch as it is now, not as it was when the app started: read again when the window goes out of sight (at
     * most once a minute) and right before discarding */
    if (!in.visible && (now - refreshed >= 60000 || (w->app.discard_hidden && webrest_tier(&in, now) == WEBREST_DISCARD))) {
        web_registry_refresh(w);
        refreshed = now;
    }
    in.audio = webkit_web_view_is_playing_audio(w->view);
    in.capture = capturing(w->view);
    in.discard = w->app.discard_hidden;
    in.outside = w->outside;
    in.busy = w->menu_open || w->downloads > 0;
    if (webrest_tier(&in, now) == WEBREST_DISCARD) {
        ours = 1;
        discarded = 1;
        web_note("out of sight %.0f min: the page's web process ended to give its memory back (\"Free memory when hidden\"); "
                 "it loads again when shown", (now - in.hidden_since) / 60000.0);
        webkit_web_view_terminate_web_process(w->view);
        return;
    }
    schedule(w, now);
}

static void on_state(GObject *o, GParamSpec *ps, gpointer d) {
    (void)o; (void)ps;
    apply(d);
}

void web_idle_init(Web *w) {
    g_signal_connect(w->view, "notify::is-playing-audio", G_CALLBACK(on_state), w);
    g_signal_connect(w->view, "notify::camera-capture-state", G_CALLBACK(on_state), w);
    g_signal_connect(w->view, "notify::microphone-capture-state", G_CALLBACK(on_state), w);
    g_signal_connect(w->view, "notify::display-capture-state", G_CALLBACK(on_state), w);
}

void web_idle_visible(Web *w, int visible) {
    if (!w || !w->view) return;
    visible = !!visible;
    if (visible == in.visible) return;
    in.visible = visible;
    if (!visible) in.hidden_since = web_now_ms();
    apply(w);
}

void web_idle_changed(Web *w) {
    if (w && w->view) apply(w);
}

int web_idle_take(Web *w) {
    (void)w;
    int r = ours;
    ours = 0;
    return r;
}

int web_idle_discarded(void) { return discarded; }

void web_idle_set_discard_ms(double ms) { in.discard_ms = ms; }
