/* droidclip_x11own.c — an X11 (Xwayland) client that owns the CLIPBOARD selection, so lord-server's window manager
 * (src/wl/xwm.c) imports it. With "secret" it advertises x-kde-passwordManagerHint among its TARGETS, the KDE/GNOME
 * convention a password manager uses; lord-server must then mark the clipboard secret and never offer it to Android
 * (the observer is build/droidclip-client x11secret / x11plain). Without an argument it advertises a plain text
 * clipboard. It serves TARGETS and UTF8_STRING until killed or a timeout. Modelled on tests/moddrag_x11.c.
 *
 *   build/droidclip-x11own [secret]      (DISPLAY and XAUTHORITY from tests/droidclip_headless.sh)
 */
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <xcb/xcb.h>

static xcb_connection_t *X;
static xcb_atom_t intern(const char *name) {
    xcb_intern_atom_cookie_t c = xcb_intern_atom(X, 0, (uint16_t)strlen(name), name);
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(X, c, NULL);
    xcb_atom_t a = r ? r->atom : 0;
    free(r);
    return a;
}

int main(int argc, char **argv) {
    int secret = argc > 1 && !strcmp(argv[1], "secret");
    X = xcb_connect(NULL, NULL);
    if (!X || xcb_connection_has_error(X)) { fprintf(stderr, "droidclip-x11own: no X display\n"); return 2; }
    xcb_screen_t *scr = xcb_setup_roots_iterator(xcb_get_setup(X)).data;
    xcb_window_t win = xcb_generate_id(X);
    uint32_t vals[1] = { XCB_EVENT_MASK_PROPERTY_CHANGE };
    xcb_create_window(X, XCB_COPY_FROM_PARENT, win, scr->root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                      scr->root_visual, XCB_CW_EVENT_MASK, vals);

    xcb_atom_t CLIPBOARD = intern("CLIPBOARD"), TARGETS = intern("TARGETS"), UTF8 = intern("UTF8_STRING"),
               HINT = intern("x-kde-passwordManagerHint");
    const char *text = secret ? "x11-secret-text" : "x11-plain-text";

    xcb_set_selection_owner(X, win, CLIPBOARD, XCB_CURRENT_TIME);
    xcb_flush(X);
    /* confirm we own it, so the headless script knows the clipboard is in place before it runs the observer */
    xcb_get_selection_owner_reply_t *o = xcb_get_selection_owner_reply(X, xcb_get_selection_owner(X, CLIPBOARD), NULL);
    if (!o || o->owner != win) { fprintf(stderr, "droidclip-x11own: did not get the CLIPBOARD\n"); free(o); return 1; }
    free(o);
    printf("owned\n"); fflush(stdout);

    struct timespec t0; clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        struct pollfd p = { xcb_get_file_descriptor(X), POLLIN, 0 };
        poll(&p, 1, 200);
        struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
        if (t.tv_sec - t0.tv_sec > 30) break;                  /* safety: never hang the suite */
        if (xcb_connection_has_error(X)) break;
        xcb_generic_event_t *e;
        while ((e = xcb_poll_for_event(X))) {
            if ((e->response_type & 0x7f) == XCB_SELECTION_REQUEST) {
                xcb_selection_request_event_t *rq = (void *)e;
                xcb_atom_t prop = rq->property ? rq->property : rq->target;
                if (rq->target == TARGETS) {
                    xcb_atom_t targets[3]; int n = 0;
                    targets[n++] = TARGETS;
                    targets[n++] = UTF8;
                    if (secret) targets[n++] = HINT;
                    xcb_change_property(X, XCB_PROP_MODE_REPLACE, rq->requestor, prop, XCB_ATOM_ATOM, 32, (uint32_t)n, targets);
                } else if (rq->target == UTF8) {
                    xcb_change_property(X, XCB_PROP_MODE_REPLACE, rq->requestor, prop, UTF8, 8, (uint32_t)strlen(text), text);
                } else {
                    prop = 0;                                   /* refuse any other target */
                }
                xcb_selection_notify_event_t ev = { .response_type = XCB_SELECTION_NOTIFY, .requestor = rq->requestor,
                    .selection = rq->selection, .target = rq->target, .property = prop, .time = rq->time };
                xcb_send_event(X, 0, rq->requestor, 0, (const char *)&ev);
                xcb_flush(X);
            } else if ((e->response_type & 0x7f) == XCB_SELECTION_CLEAR) {
                free(e); xcb_disconnect(X); return 0;           /* someone else took the clipboard: done */
            }
            free(e);
        }
    }
    xcb_disconnect(X);
    return 0;
}
