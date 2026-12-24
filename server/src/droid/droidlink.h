/* droidlink.h — Android's Settings → "Connected devices" opens LordOS's Settings → Bluetooth (approved by the maintainer on
 * 2026-12-24; docs/ANDROID-BLUETOOTH.md, part 1). Android's composer asks over the Wayland connection it already has: an
 * xdg_activation_v1 token with the fixed app id DLNK_APP, naming Settings' window and the serial of the click. This decides;
 * wl.c gives it the facts, all of them lord-server's own: which client, which window, and the clicks it sent there itself.
 *
 *   - only a client behind the security context "lordos.android", for a mapped window of com.android.settings that has the
 *     keyboard;
 *   - only a click (a button or a finger let go) the person made in that window at most DLNK_CLICK_MS before; never an
 *     agent's; a click counts once, whatever the answer was;
 *   - at most one opening every DLNK_GAP_MS and DLNK_MAX in DLNK_WINDOW_MS.
 *
 * There is no argument, no other page and no answer: Android can't tell a refusal from a page that opened. Header-only and
 * free of Wayland, for build/droidlink-test. */
#ifndef LORD_DROIDLINK_H
#define LORD_DROIDLINK_H

#include <stdint.h>
#include <string.h>

#define DLNK_APP "org.lordos.open.bluetooth"
#define DLNK_PKG "com.android.settings"
#define DLNK_CLICK_MS 3000
#define DLNK_GAP_MS 3000
#define DLNK_WINDOW_MS 60000
#define DLNK_MAX 5
#define DLNK_CLICKS 8                   /* serials kept: one click has one for each wl_pointer the composer made */

typedef struct { uint32_t serial; int surf; double at; } DlnkClick;      /* surf: the window's id, 0 none */
typedef struct {
    DlnkClick click[DLNK_CLICKS];
    int next;
    double opened[DLNK_MAX];            /* when the last ones opened, 0 none */
    int nopened;
} DroidLink;

/* what lord-server knows about the request */
typedef struct {
    int settings;                       /* the surface named is in a mapped window of DLNK_PKG */
    int focused;                        /* that window has the keyboard */
    int agent;                          /* an agent's input is being delivered now */
    int has_serial;
    uint32_t serial;
    int surf;                           /* that window's id */
} DlnkAsk;

enum { DLNK_OPEN = 0, DLNK_E_PROBE, DLNK_E_WINDOW, DLNK_E_FOCUS, DLNK_E_AGENT, DLNK_E_CLICK, DLNK_E_RATE };

static inline const char *dlnk_word(int r) {
    static const char *const w[] = { "opened", "asked with no click", "not Settings' window", "the window has no keyboard",
        "an agent's input", "no click of the person there just before", "too often" };
    return r >= 0 && r < (int)(sizeof w / sizeof *w) ? w[r] : "?";
}

/* a click of the person reached that window (a release; never one an agent made: the caller leaves those out) */
static inline void dlnk_click(DroidLink *l, uint32_t serial, int surf, double now) {
    if (surf <= 0) return;
    l->click[l->next] = (DlnkClick){ serial, surf, now };
    l->next = (l->next + 1) % DLNK_CLICKS;
}

/* DLNK_OPEN once for a request that may open the page, else why not. A request without a serial or a window is how the
 * composer asks whether this LordOS knows the link at all: it uses nothing up. */
static inline int dlnk_ask(DroidLink *l, const DlnkAsk *q, double now) {
    if (!q->has_serial && q->surf <= 0) return DLNK_E_PROBE;
    if (!q->settings || q->surf <= 0) return DLNK_E_WINDOW;
    int ok = 0;
    for (int i = 0; q->has_serial && i < DLNK_CLICKS; i++) {
        const DlnkClick *c = &l->click[i];
        if (c->surf == q->surf && c->serial == q->serial && now >= c->at && now - c->at <= DLNK_CLICK_MS) ok = 1;
    }
    if (ok) memset(l->click, 0, sizeof l->click);      /* used, whatever comes next; and its twins with it */
    if (q->agent) return DLNK_E_AGENT;
    if (!q->focused) return DLNK_E_FOCUS;
    if (!ok) return DLNK_E_CLICK;
    int recent = 0;
    for (int i = 0; i < l->nopened; i++) {
        double ago = now - l->opened[i];
        if (ago < DLNK_GAP_MS) return DLNK_E_RATE;
        if (ago < DLNK_WINDOW_MS) recent++;
    }
    if (recent >= DLNK_MAX) return DLNK_E_RATE;
    if (l->nopened < DLNK_MAX) l->opened[l->nopened++] = now;
    else {
        memmove(l->opened, l->opened + 1, (DLNK_MAX - 1) * sizeof *l->opened);
        l->opened[DLNK_MAX - 1] = now;
    }
    return DLNK_OPEN;
}

#endif
