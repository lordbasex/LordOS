/* secfield.h — a password field whose text never exists in JavaScript (docs/TEXT-INPUT-SECRET.md; approved by the
 * maintainer on 2026-12-02 for Hands' password prompt, docs/HANDS.md "Staying on").
 *
 * The desktop's text fields live in JavaScript: every key reaches the shell as an event, and a field's value is a
 * string, which can't be wiped (the engine may copy it, and it lives until the collector frees it). For a login
 * password that is too much. A secret field is the other way round, as the authentication agent's has always been
 * (hw/pkagent.c, whose locked page this reuses: hw/pkfield.c): while one is open, lord-server itself takes the keys of
 * this computer's keyboards, before JavaScript, an input method or a Wayland client, into a buffer of its own. The shell
 * only draws: it learns the number of characters (for the dots) and that Enter or Escape was pressed. No native gives
 * the text back.
 *
 *   - The buffer: one page, PKF_MAX bytes used, locked in memory (never swapped), out of core dumps (MADV_DONTDUMP),
 *     not inherited by a child (MADV_DONTFORK). It is not "encrypted": a key kept in the same process would protect
 *     nothing, and saying otherwise would be theatre. What protects it is that it is short-lived, wiped, and that
 *     lord-server is not dumpable or traceable by the session's programs (it drops from root; docs say so).
 *   - One field at a time. Opening one wipes any other. Its handle is a number that is never reused in a session.
 *   - Wiped (explicit_bzero) and closed: when it is consumed, on Escape, on close (the shell's Cancel, its unmount),
 *     after SECFIELD_MAX_MS, when the screen locks or Hands is stopped (secfield_wipe_all), when the shell's JavaScript
 *     goes away, and when another is opened.
 *   - Consumed exactly once, in C, by the code that asked for it (secfield_take): Hands' lord.hands.confirmPassword
 *     hands it to the root helper's user-verify. After that the handle is dead.
 *   - Keys: text as the layout types it, with dead keys and Compose applied (keyboard.c, xkbcommon) and AltGr levels;
 *     Backspace removes one whole character; Enter and Escape are told to the shell; keys with Ctrl, Alt or the logo
 *     key, and everything else, do nothing. No selection, copy, cut, drag or primary selection exists, since there is
 *     nothing in JavaScript or on a surface to select. Paste is off: the clipboard's text would have to pass through
 *     the shell. An input method (IBus-style composition) is not offered to it, as to no password field.
 *   - Only this computer's keyboards type into it: keys from a remote-desktop viewer, the screen-sharing API, the test
 *     hooks and an AI agent are dropped while it is open (secfield_blocks_injected), as for the authentication prompt.
 *
 * Generic on purpose: Hands' prompt is the first user. Other password fields (Wi-Fi, the vault's unlock, Mail's
 * account, Users) still use TextInput's `secure`; each needs a native consumer for its secret before it can move here. */
#ifndef LORD_SECRET_SECFIELD_H
#define LORD_SECRET_SECFIELD_H

#include <stddef.h>

#define SECFIELD_MAX_MS (5 * 60 * 1000)     /* a field left open is wiped and closed after this long */

typedef struct {
    /* the shell is told: what is "change" (chars typed now), "submit" (Enter), "cancel" (Escape: wiped and closed) or
     * "closed" (wiped and closed by the time limit, the lock or a stop). Never any text. May be NULL. */
    void (*event)(int handle, const char *what, size_t chars);
    double (*now)(void);                    /* ms, monotonic */
} SecFieldHost;

void secfield_init(const SecFieldHost *h);
/* a new field: its handle (> 0), or -1 (no locked page to be had). Any other open field is wiped and closed first. */
int  secfield_open(void);
/* wipes and closes it (0), or -1 not the open one */
int  secfield_close(int handle);
int  secfield_active(void);                 /* the open field's handle, 0 none */
size_t secfield_chars(int handle);          /* characters typed, 0 when it isn't the open one */
/* a key of this computer's keyboards, before anything else sees it (main.c on_input): 1 taken (never passed on) */
int  secfield_key(int code, int value);
/* a key from anywhere else while a field is open: 1 to drop it (presses only: a release is its owner's) */
int  secfield_blocks_injected(int value);
/* the one use of what was typed: use(text, bytes) is called once with the buffer (not NUL-terminated beyond bytes; it
 * must not keep the pointer), then the field is wiped and closed whatever use did. 0 used, -1 not the open field or
 * nothing typed (an empty field is closed too) */
int  secfield_take(int handle, void (*use)(const char *text, size_t bytes, void *ctx), void *ctx);
/* the lock, a stop, the shell's JavaScript going away: the open field wiped and closed, the shell told "closed" */
void secfield_wipe_all(void);
void secfield_tick(void);                   /* the time limit (main.c's loop) */
double secfield_timeout(void);              /* ms until it, -1 none */
/* tests: the bytes held now (0 when none or closed), and whether the page is all zeros */
size_t secfield_test_bytes(void);
int  secfield_test_clean(void);

#endif
