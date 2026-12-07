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
 *   - Up to SECFIELD_MAX fields, one of them with the keys. secfield_open() is the field of a prompt: it wipes and
 *     closes every other and has the keys at once (Hands' prompt). secfield_add() is a field of a form: it stays
 *     beside the others (a current password, a new one and its repeat) and has the keys only while the shell gives
 *     them to it (secfield_focus), so the form's other controls keep working; and while it has them, the keys that
 *     can never type stay the shell's (a shortcut's Ctrl, left Alt or logo key and the keys pressed with it, the
 *     function keys, the media keys), so the window switcher and the volume keys work with the caret in a password
 *     field. Shift, AltGr, Caps Lock and every key that types are never passed on. A handle is a number that is never
 *     reused in a session.
 *   - Wiped (explicit_bzero) and closed: when it is consumed, on Escape, on close (the shell's Cancel, its unmount),
 *     SECFIELD_MAX_MS after it was opened, when the screen locks or Hands is stopped (secfield_wipe_all: every field),
 *     when the shell's JavaScript goes away, and when a prompt's field is opened.
 *   - Consumed exactly once, in C, by the code that asked for it (secfield_take, secfield_take_all for the fields of
 *     one request): Hands' lord.hands.confirmPassword hands it to the root helper's user-verify; the other consumers
 *     are listed in docs/TEXT-INPUT-SECRET.md. After that the handle is dead.
 *   - Two fields can be compared (secfield_same: a password and its repeat). The answer is yes or no.
 *   - Keys: text as the layout types it, with dead keys and Compose applied (keyboard.c, xkbcommon) and AltGr levels;
 *     Backspace removes one whole character; Enter and Escape are told to the shell; keys with Ctrl, Alt or the logo
 *     key, and everything else, do nothing. Tab and Shift+Tab are told to the shell (it moves the focus). No
 *     selection, copy, cut, drag or primary selection exists, since there is nothing in JavaScript or on a surface to
 *     select. Paste (Ctrl+V, Shift+Insert, the shell's menu through secfield_paste) takes the clipboard's text from
 *     lord-server's own copy, in C: one line, whole or not at all, never through the shell. An input method
 *     (IBus-style composition) is not offered to it, as to no password field.
 *   - Only this computer's keyboards type into it: keys from a remote-desktop viewer, the screen-sharing API, the test
 *     hooks and an AI agent are dropped while a field has the keys (secfield_blocks_injected), as for the
 *     authentication prompt. They never reach a field's buffer whether it has the keys or not.
 *
 * Generic on purpose. A password field moves here only with a native consumer for its secret (a C path from the buffer
 * to where the string went before); the ones that have not moved are listed in docs/TEXT-INPUT-SECRET.md. */
#ifndef LORD_SECRET_SECFIELD_H
#define LORD_SECRET_SECFIELD_H

#include <stddef.h>

#define SECFIELD_MAX_MS (5 * 60 * 1000)     /* a field left open is wiped and closed after this long */
#define SECFIELD_MAX 16                     /* fields open at once: a form's (current, new, repeat), another window's, a prompt's, an isolated app's */
#define SECFIELD_APP_MAX 6                  /* of them, one isolated app's (an owner other than the shell) */

typedef struct {
    /* the shell is told: what is "change" (chars typed now; also Caps Lock changed), "submit" (Enter), "tab" and
     * "backtab" (Tab, Shift+Tab), "cancel" (Escape: wiped and closed) or "closed" (wiped and closed by the time limit,
     * the lock or a stop). Never any text. May be NULL. */
    void (*event)(int handle, const char *what, size_t chars);
    double (*now)(void);                    /* ms, monotonic */
    /* the clipboard's text as lord-server holds it (NUL-terminated), or NULL: nothing to paste, or not now. May be NULL. */
    const char *(*paste)(void);
    /* an isolated app's field (owner: its process, never 0): the same words for that app alone (sec/brokersecret.c
     * sends them down its broker connection); the shell is told nothing of it. May be NULL: such events are dropped. */
    void (*owner_event)(int owner, int handle, const char *what, size_t chars);
} SecFieldHost;

void secfield_init(const SecFieldHost *h);
/* a prompt's field: its handle (> 0), or -1 (no locked page to be had). Every other open field is wiped and closed
 * first, and this one has the keys at once. */
int  secfield_open(void);
/* a form's field, beside the ones already open: its handle (> 0), or -1 (SECFIELD_MAX are open, or no locked page).
 * It has the keys only once secfield_focus gives them to it. */
int  secfield_add(void);
/* the field that takes this computer's keys from now on; 0: none (the keyboard is everyone's again, the fields stay
 * open with what they hold). 0 ok, -1 not an open field */
int  secfield_focus(int handle);
/* wipes and closes it (0), or -1 not an open one */
int  secfield_close(int handle);
int  secfield_active(void);                 /* the handle of the field with the keys, 0 none */
int  secfield_count(void);                  /* fields open */
size_t secfield_chars(int handle);          /* characters typed, 0 when it isn't an open one */
int  secfield_caps(void);                   /* Caps Lock as the last key a field took said (the shell's hint) */
/* the clipboard's text added to the field (the shell's menu; Ctrl+V and Shift+Insert do it in secfield_key): 0 added
 * and the shell told "change", -1 nothing to paste, not one line of plain text, or it does not fit */
int  secfield_paste(int handle);
/* do two open fields hold the same text (a password and its repeat)? 1 yes, 0 no or not two open fields */
int  secfield_same(int a, int b);
/* ---- an isolated system app's fields (stage 2, docs/TEXT-INPUT-SECRET.md "Isolated apps") ----
 * A field belongs to who added it: the shell (owner 0: every function above, which never reach another owner's field)
 * or an isolated app (owner: its process id, > 0; sec/brokersecret.c). The buffer and the keys are lord-server's all
 * the same; an owner only names its own handles, and is told only of them. */
int  secfield_owner(int handle);                        /* 0 the shell's, > 0 that app's, -1 not an open field */
/* a form's field for `owner` (> 0): its handle, or -1 (SECFIELD_APP_MAX of its own are open, SECFIELD_MAX in all, no page) */
int  secfield_add_for(int owner);
/* 1 when `handle` is an open field of `owner` (0: the shell) */
int  secfield_is(int owner, int handle);
/* every field of `owner` wiped and closed, nobody told (its connection is gone) */
void secfield_owner_gone(int owner);
int  secfield_count_of(int owner);
/* the functions above for an app's own fields: a handle of the shell's or of another app's is not an open field to it.
 * -1 for owner <= 0. focus_as(owner, 0) gives the keys back only when a field of that owner has them */
int  secfield_focus_as(int owner, int handle);
int  secfield_close_as(int owner, int handle);
int  secfield_chars_as(int owner, int handle);
int  secfield_paste_as(int owner, int handle);
int  secfield_same_as(int owner, int a, int b);
int  secfield_check_as(int owner, int handle, int (*rule)(const char *text, size_t bytes));
int  secfield_take_all_as(int owner, const int *handles, int n, void (*use)(const char *const *text, const size_t *bytes, void *ctx), void *ctx);
/* the owner of the field with the keys (0: the shell's, or no field has them; see secfield_active) */
int  secfield_active_owner(void);
/* A field's text put there by lord-server itself (a password read from lord-vault for it: lord.secret.fill), in place
 * of what it held: one line, no control characters, whole or not at all. Its owner is told "change". 0 set, -1 not an
 * open field, or text it can't hold (then the field is as it was) */
int  secfield_set(int handle, const char *text, size_t bytes);
/* a closed rule's answer about what a field holds now (secret/seccheck.h: a word or a number, never text). Nothing is
 * consumed: the field stays open with what it holds. -1 not an open field or no rule */
int  secfield_check(int handle, int (*rule)(const char *text, size_t bytes));
/* a key of this computer's keyboards, before anything else sees it (main.c on_input): 1 taken (never passed on) */
int  secfield_key(int code, int value);
/* the keys held are no longer known (the session left the monitor: they are released where lord-server can't see) */
void secfield_keys_reset(void);
/* a key from anywhere else while a field has the keys: 1 to drop it (presses only: a release is its owner's) */
int  secfield_blocks_injected(int value);
/* the one use of what was typed: use(text, bytes) is called once with the buffer (not NUL-terminated beyond bytes; it
 * must not keep the pointer), then the field is wiped and closed whatever use did. 0 used, -1 not the open field or
 * nothing typed (an empty field is closed too) */
int  secfield_take(int handle, void (*use)(const char *text, size_t bytes, void *ctx), void *ctx);
/* the fields of one request (a new password and the current one), used together and once: use(text, bytes) gets n
 * buffers in the order given (bytes[i] 0 for a field with nothing typed: whether that is allowed is the caller's to
 * say), then every one is wiped and closed. 0 used; -1 a handle that is not an open field or is given twice (use is
 * not called, and the open ones among them are wiped and closed all the same). n at most SECFIELD_MAX. */
int  secfield_take_all(const int *handles, int n, void (*use)(const char *const *text, const size_t *bytes, void *ctx), void *ctx);
/* the lock, a stop, the shell's JavaScript going away: every open field wiped and closed, the shell told "closed" */
void secfield_wipe_all(void);
void secfield_tick(void);                   /* the time limit (main.c's loop) */
double secfield_timeout(void);              /* ms until it, -1 none */
/* tests: the bytes held now in every open field (0 when none), and whether every page is all zeros */
size_t secfield_test_bytes(void);
int  secfield_test_clean(void);

#endif
