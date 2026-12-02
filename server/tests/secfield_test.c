/* secfield_test.c — a password field whose text never reaches JavaScript (src/secret/secfield.c): only the number of
 * characters and Enter/Escape are told; bounds; one use; wiped on every path. The keyboard here is a stand-in for
 * keyboard.c (xkbcommon): what a key types, with a dead key's composition and an AltGr level, as kb_key reports them. */
#include "../src/secret/secfield.h"
#include "../src/hw/pkfield.h"
#include "../src/keyboard.h"

#include <linux/input-event-codes.h>
#include <stdio.h>
#include <string.h>

static int run, bad;
#define CHECK(c) do { run++; if (!(c)) { bad++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

/* ---- the stand-in keyboard ---- */
static int ctrl, alt, altgr, meta, shift, dead_acute;
void kb_key(int code, int value, KeyInfo *k) {
    memset(k, 0, sizeof *k);
    if (code == KEY_LEFTCTRL) ctrl = value != 0;
    if (code == KEY_LEFTALT) alt = value != 0;
    if (code == KEY_RIGHTALT) altgr = value != 0;
    if (code == KEY_LEFTMETA) meta = value != 0;
    if (code == KEY_LEFTSHIFT) shift = value != 0;
    k->ctrl = ctrl; k->alt = alt || altgr; k->altgr = altgr; k->meta = meta; k->shift = shift;
    if (!value) return;
    const char *chr = "";
    switch (code) {
    case KEY_A: chr = shift ? "A" : "a"; break;
    case KEY_B: chr = "b"; break;
    case KEY_E: chr = dead_acute ? "é" : altgr ? "€" : "e"; dead_acute = 0; break;
    case KEY_N: chr = "ñ"; break;
    case KEY_SPACE: chr = " "; break;
    case KEY_APOSTROPHE: dead_acute = 1; k->dead = 1; break;        /* a dead key types nothing by itself */
    case KEY_G: chr = "😀"; break;                                  /* four bytes */
    case KEY_TAB: chr = "\t"; break;                                /* a control character: refused */
    default: break;
    }
    snprintf(k->chr, sizeof k->chr, "%s", chr);
}

/* ---- the shell: all it is ever told ---- */
static char ev_log[512];
static int ev_n, ev_handle;
static size_t ev_chars;
static void on_event(int handle, const char *what, size_t chars) {
    ev_n++; ev_handle = handle; ev_chars = chars;
    size_t l = strlen(ev_log);
    snprintf(ev_log + l, sizeof ev_log - l, "%s:%zu ", what, chars);
}
static double clock_ms = 1000;
static double now(void) { return clock_ms; }
static const SecFieldHost host = { on_event, now };

static void tap(int code) { secfield_key(code, 1); secfield_key(code, 0); }
static char got[600];
static size_t got_n;
static int uses;
static void use(const char *text, size_t bytes, void *ctx) { (void)ctx; uses++; got_n = bytes < sizeof got ? bytes : 0; memcpy(got, text, got_n); got[got_n] = 0; }

int main(void) {
    secfield_init(&host);
    /* closed: keys pass, nothing is held */
    CHECK(secfield_active() == 0 && secfield_key(KEY_A, 1) == 0 && secfield_key(KEY_A, 0) == 0 && !secfield_blocks_injected(1));
    CHECK(secfield_chars(1) == 0 && secfield_close(1) == -1 && secfield_take(1, use, NULL) == -1 && uses == 0 && secfield_timeout() < 0);

    int h = secfield_open();
    if (h <= 0) { printf("secfield-test: skipped: needs a lockable page (RLIMIT_MEMLOCK)\n"); return 0; }
    CHECK(secfield_active() == h && secfield_chars(h) == 0 && secfield_blocks_injected(1) && !secfield_blocks_injected(0));
    /* typing: every key is taken, and the shell learns a count */
    ev_log[0] = 0;
    CHECK(secfield_key(KEY_A, 1) == 1 && secfield_key(KEY_A, 0) == 1);
    tap(KEY_N);                                         /* two bytes, one character */
    tap(KEY_APOSTROPHE); tap(KEY_E);                    /* a dead key and the letter: é */
    secfield_key(KEY_RIGHTALT, 1); tap(KEY_E); secfield_key(KEY_RIGHTALT, 0);   /* AltGr's level: € */
    tap(KEY_G);                                         /* four bytes */
    secfield_key(KEY_LEFTSHIFT, 1); tap(KEY_A); secfield_key(KEY_LEFTSHIFT, 0);
    secfield_key(KEY_B, 2);                             /* a key that repeats types again */
    CHECK(secfield_chars(h) == 7 && secfield_test_bytes() == 1 + 2 + 2 + 3 + 4 + 1 + 1);
    CHECK(!strcmp(ev_log, "change:1 change:2 change:3 change:4 change:5 change:6 change:7 "));
    /* what types nothing or isn't text changes nothing: a chord, a control character, an unknown key, Tab */
    ev_log[0] = 0;
    secfield_key(KEY_LEFTCTRL, 1); tap(KEY_A); secfield_key(KEY_LEFTCTRL, 0);
    secfield_key(KEY_LEFTMETA, 1); tap(KEY_A); secfield_key(KEY_LEFTMETA, 0);
    secfield_key(KEY_LEFTALT, 1); tap(KEY_A); secfield_key(KEY_LEFTALT, 0);
    tap(KEY_TAB); tap(KEY_F5); tap(KEY_LEFT);
    CHECK(secfield_chars(h) == 7 && !ev_log[0]);
    /* Backspace: one whole character at a time */
    tap(KEY_BACKSPACE);
    CHECK(secfield_chars(h) == 6 && secfield_test_bytes() == 13);
    tap(KEY_BACKSPACE); tap(KEY_BACKSPACE);             /* "A", then the four-byte one */
    CHECK(secfield_chars(h) == 4 && secfield_test_bytes() == 8 && ev_chars == 4);
    /* Enter tells the shell and wipes nothing; the field is consumed by its one user */
    ev_log[0] = 0;
    tap(KEY_ENTER);
    CHECK(!strcmp(ev_log, "submit:4 ") && secfield_active() == h && secfield_test_bytes() == 8);
    CHECK(secfield_take(h + 1, use, NULL) == -1 && uses == 0 && secfield_active() == h);      /* another handle: nothing */
    CHECK(secfield_take(h, use, NULL) == 0 && uses == 1 && got_n == 8 && !strcmp(got, "añé€"));
    CHECK(secfield_active() == 0 && secfield_test_clean() && secfield_chars(h) == 0);
    CHECK(secfield_take(h, use, NULL) == -1 && uses == 1);                                    /* exactly once */
    CHECK(secfield_key(KEY_A, 1) == 0);                 /* closed: the keyboard is everyone's again */
    secfield_key(KEY_A, 0);

    /* Escape: wiped, closed, told */
    int h2 = secfield_open();
    CHECK(h2 > h);
    tap(KEY_A); tap(KEY_B);
    ev_log[0] = 0;
    secfield_key(KEY_ESC, 1);
    CHECK(!strcmp(ev_log, "cancel:0 ") && secfield_active() == 0 && secfield_test_clean());
    CHECK(secfield_key(KEY_ESC, 0) == 1);               /* its release is still ours: it went down in the field */
    CHECK(secfield_take(h2, use, NULL) == -1 && uses == 1);

    /* the shell's close (Cancel, unmount): wiped, not told (it asked) */
    int h3 = secfield_open();
    tap(KEY_A);
    ev_log[0] = 0;
    CHECK(secfield_close(h2) == -1 && secfield_active() == h3);         /* a dead handle closes nothing */
    CHECK(secfield_close(h3) == 0 && secfield_test_clean() && !ev_log[0] && secfield_active() == 0);

    /* one at a time: opening another wipes the first and tells its owner */
    int h4 = secfield_open();
    tap(KEY_A); tap(KEY_A);
    ev_log[0] = 0;
    int h5 = secfield_open();
    CHECK(h5 > h4 && !strcmp(ev_log, "closed:0 ") && ev_handle == h4 && secfield_chars(h5) == 0 && secfield_test_bytes() == 0 && secfield_test_clean());
    CHECK(secfield_take(h4, use, NULL) == -1 && secfield_chars(h4) == 0);

    /* the lock, a stop, the shell going away */
    tap(KEY_N);
    ev_log[0] = 0;
    secfield_wipe_all();
    CHECK(!strcmp(ev_log, "closed:0 ") && secfield_active() == 0 && secfield_test_clean());
    secfield_wipe_all();
    CHECK(!strcmp(ev_log, "closed:0 "));                /* nothing open: nothing told */

    /* the time limit */
    int h6 = secfield_open();
    tap(KEY_A);
    clock_ms += SECFIELD_MAX_MS - 1;
    secfield_tick();
    CHECK(secfield_active() == h6 && secfield_timeout() == 1);
    clock_ms += 1;
    ev_log[0] = 0;
    secfield_tick();
    CHECK(secfield_active() == 0 && !strcmp(ev_log, "closed:0 ") && secfield_test_clean() && secfield_timeout() < 0);

    /* an empty field is nobody's password: taking it uses nothing and closes it */
    int h7 = secfield_open();
    CHECK(secfield_take(h7, use, NULL) == -1 && uses == 1 && secfield_active() == 0);

    /* bounds: more than the buffer holds is refused, never cut in the middle of a character */
    int h8 = secfield_open();
    for (int i = 0; i < 2000; i++) tap(KEY_N);
    CHECK(secfield_test_bytes() < PKF_MAX && secfield_test_bytes() % 2 == 0 && secfield_chars(h8) == secfield_test_bytes() / 2);
    size_t full = secfield_test_bytes();
    tap(KEY_G);
    CHECK(secfield_test_bytes() == full);               /* four more bytes don't fit: not added */
    for (int i = 0; i < 3000; i++) tap(KEY_BACKSPACE);  /* past empty: nothing below the buffer is touched */
    CHECK(secfield_chars(h8) == 0 && secfield_test_bytes() == 0 && secfield_test_clean());
    CHECK(secfield_close(h8) == 0);

    /* a key that went down before the field opened: its release is its owner's */
    CHECK(secfield_key(KEY_B, 1) == 0);
    int h9 = secfield_open();
    CHECK(secfield_key(KEY_B, 0) == 0 && secfield_chars(h9) == 0);
    secfield_close(h9);
    printf("secfield-test: %d checks, %d failed\n", run, bad);
    return bad ? 1 : 0;
}
