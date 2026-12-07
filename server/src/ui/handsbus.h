/* handsbus.h — org.lordos.Hands1 on the session bus (docs/HANDS.md "The bus"), served by lord-server on portal.c's
 * connection for /usr/bin/lordos-mcp. Approved by the maintainer on 2026-11-26 (AGENTS.md).
 *
 *   Hello(s client) → (s state)                       "granted" | "asking" (the system layer's prompt is up)
 *   Hello2(s client, s token) → (s state)             (step 3) the same with the token of the person's grant
 *                                                     (hands/handsgrant.h), "" none: the right one, from the installed
 *                                                     lordos-mcp, is "granted" with no prompt; any other is as Hello
 *   Status() → (s json)                               the displays, the allowlist and this client's state
 *   Windows() → (s json)                              windows_context
 *   ReadWindow(s window, s filter, u depth) → (s)     read_window: the UI tree as text with ref_N ids
 *   Find(s window, s query) → (s)                     find
 *   Pointer(s action, s ref, i x, i y, i x2, i y2) → (s json)   left_click, right_click, middle_click, double_click,
 *                                                     triple_click, hover, left_click_drag; at ref or (x, y)
 *   Scroll(s ref, i x, i y, s direction, u amount)    up, down, left, right; 1..30 steps
 *   Key(s chords, u repeat)                           "ctrl+s", "Return", "ctrl+a Delete" (hands.h hands_chord)
 *   Type(s text)                                      at most HANDS_TEXT_MAX bytes
 *   SetValue(s ref, s value)                          a text field, a checkbox, a switch, a list or a pop-up
 *   Screenshot(s target, i x, i y, i w, i h, u maxdim) → (ay png, s json)   "display[:id]", "window:<id>", "region"
 *   OpenApp(s app) → (s json)  OpenPath(s path) → (s json)  CloseWindow(s window) → (s json)
 *   AppLog(s app, s pattern, u max) → (s)
 *
 * Only for the user lord-server runs as: the bus says each caller's uid (GetConnectionUnixUser) before its first call is
 * served (GetConnectionCredentials: UnixUserID), and another uid gets AccessDenied (as org.lordos.Writing1, writebus.c).
 * The same answer's ProcessFD, a pidfd of the process that opened the connection, is kept only so the grant ends when
 * that process exits (each call checks it); the program path read through it is shown in the prompt as reported, never
 * as an identity: same-user programs are one trust boundary (docs/HANDS.md "Threat model"). A grant is the
 * connection's alone (hands.c): a new connection asks again, whatever name it gives. Every argument is checked here
 * (handsbus_parse) before hands.c's policy sees it; a call with any other signature is InvalidArgs. */
#ifndef LORD_UI_HANDSBUS_H
#define LORD_UI_HANDSBUS_H

#include "../hands/hands.h"
#include "../vault/dbus.h"

#define HANDSBUS_CALLERS 8

/* a call on HANDS_BUS_PATH */
void handsbus_call(DConn *c, const DMsg *m);
/* 1 if m answered one of our uid questions */
int  handsbus_reply(DConn *c, const DMsg *m);
/* that connection left the bus */
void handsbus_gone(const char *name);
/* the bus went away */
void handsbus_lost(void);

/* the program path of the process a pidfd holds, for the prompt only (reported, not verified): 0, or -1 unknown */
int  handsbus_exe_of_pidfd(int pidfd, char *out, size_t n);

/* a Flatpak app or its D-Bus proxy (/.flatpak-info, an app-flatpak-* cgroup, xdg-dbus-proxy): 1, or unknowable */
int  handsbus_sandboxed(long pid);
/* tests: the path taken as lord-server's own when checking that a token comes from the lordos-mcp next to it */
void handsbus_test_self(const char *path, const char *proc);

/* ---- pure, for tests (tests/hands_test.c and its fuzz) ---- */
/* The method's arguments into r (strings borrowed from m): 0, or -1 a wrong signature, method or value. */
int  handsbus_parse(const DMsg *m, HandsReq *r);

#endif
