/* handsdroid.h — Hands in Android apps (docs/HANDS.md "Android apps"; asked for by the maintainer on 2026-12-25).
 *
 * The pure part: what a package is to an agent, the windows the person let an agent use while they stay open, and the
 * comparison of the picture they approved with the window as it is when the click goes out. hands.c decides with it.
 *
 * What lord-server knows of an Android window is little, and it is all here: that its client came in through the
 * security context of lord-droid's own socket (engine "lordos.android": wl.c, never an app id alone) and the package its
 * composer names for the window, which is the package that OWNS THE TASK. Android draws in that same window whatever the
 * task shows: another app's screen opened inside it (a permission question, the share sheet, a sign-in), a crash or
 * overlay dialog, the soft keyboard. None of that is visible here, so a package's class can't stop it: the person is
 * told so, and "Ask before each click" is on until they turn it off. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define HDR_PKG_MAX   200                   /* droid/droidshare.h DSH_PKG_MAX */
#define HDR_TILE_ALL   32            /* hdr_same_picture: no tile may change by more than half (pixels a side), */
#define HDR_TILE_POINT 16            /* the whole picture and the part around a point, */
#define HDR_PART_ALL   200           /* and in all at most one pixel in so many */
#define HDR_PART_POINT 50
#define HDR_ALWAYS    24                    /* "Always for this app" kept at most (handsgrant.h) */
#define HDR_OPEN      16                    /* windows allowed while they stay open, at most */
#define HDR_REFUSED_MS 600000.0             /* "Not now" holds for that window and connection this long */

/* an Android window, as lord-server verified it (HandsHost.droid_at) */
typedef struct {
    int is;                                 /* 1 an app's window; -1 Android's, but no app's (its whole UI, a system layer) */
    char pkg[HDR_PKG_MAX + 1];
    int win;                                /* its surface's number: never given to another window in the session */
    int front;                              /* it is the window with the keyboard */
    int node;                               /* its surface's node and its box on the desktop */
    double x, y, w, h;
} HandsDroid;

/* HDR_APP: an app. HDR_CODE: what is typed or tapped there runs as commands (Termux, a remote shell, an automation
 * tool). HDR_INSTALL: it installs apps (a store, a file manager). Both ask for every single action. HDR_PERSON:
 * Android's own screens (Settings, permissions, the installer, the share sheet, credentials, Google's or microG's
 * sign-in, the system UI, the phone): the person's at every level. Lists, so an unknown app is HDR_APP. */
enum { HDR_APP = 0, HDR_CODE, HDR_INSTALL, HDR_PERSON };
int  hdr_class(const char *pkg);
int  hdr_pkg_ok(const char *pkg);           /* an Android package name: [A-Za-z][A-Za-z0-9_]* joined by dots, two parts at least */

/* the windows the person let an agent use while they stay open: a connection, a package and a window, all three */
typedef struct { int on, no, ask, win; unsigned conn; double until; char pkg[HDR_PKG_MAX + 1]; } HdrOpen;
typedef struct { HdrOpen o[HDR_OPEN]; } HdrTable;
void hdr_clear(HdrTable *t);                                    /* Stop, the panic key, the lock, Hands off */
void hdr_drop_conn(HdrTable *t, unsigned conn);                 /* that agent left */
/* the person's answer for that window: yes 1 (ask: before each click) or 0 ("Not now", until now + HDR_REFUSED_MS) */
int  hdr_put(HdrTable *t, unsigned conn, const char *pkg, int win, int yes, int ask, double now);
/* 1 allowed (*ask filled), 0 nothing said yet, -1 "Not now" */
int  hdr_find(const HdrTable *t, unsigned conn, const char *pkg, int win, int *ask, double now);

/* the window's picture when the person was asked against the one now, both w x h RGB: 1 the same around (cx, cy) (a
 * square of 2 r pixels; r <= 0 the whole picture), 0 changed: a sheet or a dialog came up under the click */
int  hdr_same_picture(const uint8_t *a, const uint8_t *b, int w, int h, double cx, double cy, double r);
