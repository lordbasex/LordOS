/* webrest.h — what a web app gives back while its window is out of sight (docs/WEBAPPS.md, "Out of sight: memory").
 * Pure rules, no I/O (tests/webrest_test.c); web/webidle.c follows them.
 *
 * The signal is the one the CPU throttling already uses: WebKit's view is visible only while the window is mapped,
 * configured and not suspended (webpage_view_visible; lord-server sends xdg_toplevel's "suspended" for a window that is
 * minimized, on a hidden desktop or wholly covered by an opaque one), and not at all once the window was closed into
 * the background. By how long the page has been out of sight:
 *
 *   WEBREST_SHOWN    visible: nothing held back.
 *   WEBREST_HIDDEN   out of sight: WebKit stops painting, its requestAnimationFrame and CSS animations, runs its timers
 *                    at most once a second, and 10 s later its compositor lets go of the frame buffers it no longer
 *                    uses. The page's JavaScript, its network (a chat's WebSocket) and its notifications go on, and
 *                    shown again it paints at once, never reloaded. (With WPE WebKit +4.4's
 *                    lordos-hidden-memory-release.patch, approved by the maintainer on 2026-12-06, WebKit's web process
 *                    also releases memory as under critical pressure two minutes after its last page became hidden;
 *                    and lord-server asks lord-sessiond for a reclaim of a scope out of sight 15 minutes when swap is
 *                    fast: docs/WEBAPPS.md.)
 *   WEBREST_DISCARD  only when the person turned on "Free memory when hidden" for the app (the registry's
 *                    "discardHidden", off by default), out of sight for WEBREST_DISCARD_MS, not playing audio, not
 *                    capturing a camera, microphone or screen, not on another site (a sign-in) and not busy (a
 *                    download, a menu): the page's web process is ended, its memory all given back; the page no
 *                    longer runs, so no messages or notifications arrive until it is opened again, when the app's page
 *                    loads again.
 *
 * Coming back is always at once: any tier goes straight to WEBREST_SHOWN when the view is visible. */
#ifndef LORD_WEB_WEBREST_H
#define LORD_WEB_WEBREST_H

enum { WEBREST_SHOWN, WEBREST_HIDDEN, WEBREST_DISCARD };

#define WEBREST_DISCARD_MS (15.0 * 60 * 1000)

typedef struct {
    int visible;            /* webpage_view_visible() */
    double hidden_since;    /* monotonic ms the view stopped being visible (meaningless while visible) */
    int audio;              /* webkit_web_view_is_playing_audio */
    int capture;            /* a camera, microphone or screen capture is on (or muted, which keeps it) */
    int discard;            /* the app's "Free memory when hidden" (registry "discardHidden") */
    int outside;            /* the page is outside the app's scope (a sign-in on another site) */
    int busy;               /* a download runs, or a menu of lord-web's waits for the person */
    double discard_ms;      /* out of sight this long before discarding; 0: WEBREST_DISCARD_MS (tests use less) */
} WebRestIn;

/* the tier the page should be in at now (monotonic ms) */
int webrest_tier(const WebRestIn *in, double now);
/* when (monotonic ms) the answer can next change by time alone, or -1 when only a change of in can change it */
double webrest_next(const WebRestIn *in, double now);
/* the tier's name for lord-web's log ("shown", "hidden", "discarded") */
const char *webrest_name(int tier);

#endif
