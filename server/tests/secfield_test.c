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
static int ctrl, alt, altgr, meta, shift, caps_on, dead_acute;
void kb_key(int code, int value, KeyInfo *k) {
    memset(k, 0, sizeof *k);
    if (code == KEY_LEFTCTRL) ctrl = value != 0;
    if (code == KEY_LEFTALT) alt = value != 0;
    if (code == KEY_RIGHTALT) altgr = value != 0;
    if (code == KEY_LEFTMETA) meta = value != 0;
    if (code == KEY_LEFTSHIFT) shift = value != 0;
    if (code == KEY_CAPSLOCK && value == 1) caps_on = !caps_on;
    k->ctrl = ctrl; k->alt = alt || altgr; k->altgr = altgr; k->meta = meta; k->shift = shift; k->caps = caps_on;
    if (!value) return;
    const char *chr = "";
    switch (code) {
    case KEY_A: chr = shift ? "A" : "a"; break;
    case KEY_B: chr = "b"; break;
    case KEY_V: chr = ctrl ? "" : "v"; break;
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
static const char *clip;
static const char *paste(void) { return clip; }
/* an isolated app's fields: what its owner alone is told */
static char own_log[512];
static int own_n, own_last;
static void on_owner(int owner, int handle, const char *what, size_t chars) {
    own_n++; own_last = owner;
    size_t l = strlen(own_log);
    snprintf(own_log + l, sizeof own_log - l, "%d/%d:%s:%zu ", owner, handle, what, chars);
}
static const SecFieldHost host = { on_event, now, paste, on_owner };

static void tap(int code) { secfield_key(code, 1); secfield_key(code, 0); }
static char got[600];
static size_t got_n;
static int uses;
static void use(const char *text, size_t bytes, void *ctx) { (void)ctx; uses++; got_n = bytes < sizeof got ? bytes : 0; memcpy(got, text, got_n); got[got_n] = 0; }
static char all[3][64];
static int all_uses, all_n;
static void use_all(const char *const *text, const size_t *bytes, void *ctx) {
    all_uses++; all_n = *(int *)ctx;
    for (int i = 0; i < all_n && i < 3; i++) { size_t n = bytes[i] < 63 ? bytes[i] : 63; memcpy(all[i], text[i], n); all[i][n] = 0; }
}

static size_t check_bytes;
static int count_a(const char *text, size_t bytes) { int n = 0; check_bytes = bytes; for (size_t i = 0; i < bytes; i++) n += text[i] == 'a'; return n; }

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
    tap(KEY_F5); tap(KEY_LEFT);
    CHECK(secfield_chars(h) == 7 && !ev_log[0]);
    /* Tab and Shift+Tab type nothing: the shell is told, so it can move the focus */
    tap(KEY_TAB);
    secfield_key(KEY_LEFTSHIFT, 1); tap(KEY_TAB); secfield_key(KEY_LEFTSHIFT, 0);
    secfield_key(KEY_LEFTCTRL, 1); tap(KEY_TAB); secfield_key(KEY_LEFTCTRL, 0);
    CHECK(secfield_chars(h) == 7 && !strcmp(ev_log, "tab:7 backtab:7 "));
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

    /* ---- a form: several fields, one with the keys ---- */
    CHECK(secfield_count() == 0);
    int a = secfield_add(), b = secfield_add(), c = secfield_add();
    CHECK(a > h9 && b > a && c > b && secfield_count() == 3 && secfield_active() == 0);
    /* open, but none has the keys: the keyboard is everyone's, and injected keys are not dropped */
    CHECK(secfield_key(KEY_A, 1) == 0 && secfield_key(KEY_A, 0) == 0 && !secfield_blocks_injected(1) && secfield_test_bytes() == 0);
    CHECK(secfield_focus(a + 100) == -1 && secfield_active() == 0);
    CHECK(secfield_focus(a) == 0 && secfield_active() == a && secfield_blocks_injected(1));
    tap(KEY_A); tap(KEY_B);
    /* a key that went down in a field and comes up after the keys left it is still the field's */
    secfield_key(KEY_N, 1);
    CHECK(secfield_focus(b) == 0);
    CHECK(secfield_key(KEY_N, 0) == 1);
    tap(KEY_A); tap(KEY_B);
    CHECK(secfield_chars(a) == 3 && secfield_chars(b) == 2 && secfield_chars(c) == 0);
    CHECK(!secfield_same(a, b) && !secfield_same(a, a) && !secfield_same(a, 0) && !secfield_same(b, c));
    tap(KEY_N);
    CHECK(secfield_same(a, b) && secfield_same(b, a));  /* both hold "abñ" now */
    CHECK(secfield_focus(c) == 0);
    tap(KEY_A); tap(KEY_B); tap(KEY_N);
    CHECK(secfield_same(a, c) && secfield_same(c, a) && secfield_same(a, b) == secfield_same(b, a));
    tap(KEY_BACKSPACE);
    CHECK(!secfield_same(a, c));                        /* a prefix is not the same */
    /* the keys given back: the fields keep what they hold */
    CHECK(secfield_focus(0) == 0 && secfield_key(KEY_A, 1) == 0 && secfield_chars(a) == 3 && secfield_chars(c) == 2);
    secfield_key(KEY_A, 0);
    /* Escape wipes only the field with the keys */
    secfield_focus(c);
    ev_log[0] = 0;
    tap(KEY_ESC);
    CHECK(!strcmp(ev_log, "cancel:0 ") && ev_handle == c && secfield_count() == 2 && secfield_active() == 0 && secfield_chars(a) == 3);
    /* the fields of one request, used together and once, in the order asked */
    int n2 = 2;
    CHECK(secfield_take_all((int[]){ b, a }, 2, use_all, &n2) == 0 && all_uses == 1 && !strcmp(all[0], "abñ") && !strcmp(all[1], "abñ"));
    CHECK(secfield_count() == 0 && secfield_test_clean() && secfield_take_all((int[]){ b, a }, 2, use_all, &n2) == -1 && all_uses == 1);
    /* a dead handle or one given twice: nothing is used, and the open ones named are wiped all the same */
    a = secfield_add(); b = secfield_add();
    secfield_focus(a); tap(KEY_A);
    CHECK(secfield_take_all((int[]){ a, a }, 2, use_all, &n2) == -1 && all_uses == 1 && secfield_count() == 1 && secfield_test_clean());
    CHECK(secfield_take_all((int[]){ b, a }, 2, use_all, &n2) == -1 && all_uses == 1 && secfield_count() == 0);
    CHECK(secfield_take_all((int[]){ 1, 2, 3, 4, 5 }, 5, use_all, &n2) == -1 && secfield_take_all(NULL, 0, use_all, &n2) == -1);
    /* a field with nothing typed is given as empty: its user decides (the current password of another user's account) */
    a = secfield_add(); b = secfield_add();
    secfield_focus(a); tap(KEY_B);
    CHECK(secfield_take_all((int[]){ a, b }, 2, use_all, &n2) == 0 && all_uses == 2 && !strcmp(all[0], "b") && !all[1][0]);
    /* no more than SECFIELD_MAX; a prompt's field wipes them all */
    int f[SECFIELD_MAX + 1];
    for (int i = 0; i <= SECFIELD_MAX; i++) f[i] = secfield_add();
    CHECK(f[SECFIELD_MAX - 1] > 0 && f[SECFIELD_MAX] == -1 && secfield_count() == SECFIELD_MAX);
    secfield_focus(f[1]); tap(KEY_A);
    ev_n = 0;
    int p = secfield_open();
    CHECK(p > f[SECFIELD_MAX - 1] && ev_n == SECFIELD_MAX && secfield_count() == 1 && secfield_active() == p && secfield_test_bytes() == 0);
    /* the time limit is each field's own */
    int q = secfield_add();
    clock_ms += SECFIELD_MAX_MS / 2;
    int r = secfield_add();
    clock_ms += SECFIELD_MAX_MS / 2;
    secfield_tick();
    CHECK(secfield_count() == 1 && secfield_chars(r) == 0 && secfield_close(q) == -1 && secfield_close(p) == -1);
    CHECK(secfield_timeout() == SECFIELD_MAX_MS / 2);
    secfield_wipe_all();

    /* ---- a form's field leaves the shell its shortcuts and the keys that never type; a prompt's field takes them all ---- */
    a = secfield_add();
    secfield_focus(a);
    ev_log[0] = 0;
    CHECK(secfield_key(KEY_LEFTALT, 1) == 0 && secfield_key(KEY_TAB, 1) == 0 && secfield_key(KEY_TAB, 0) == 0 && secfield_key(KEY_LEFTALT, 0) == 0);
    CHECK(secfield_key(KEY_LEFTMETA, 1) == 0 && secfield_key(KEY_A, 1) == 0 && secfield_key(KEY_A, 0) == 0 && secfield_key(KEY_LEFTMETA, 0) == 0);
    CHECK(secfield_key(KEY_LEFTCTRL, 1) == 0 && secfield_key(KEY_A, 1) == 0 && secfield_key(KEY_A, 0) == 0 && secfield_key(KEY_LEFTCTRL, 0) == 0);
    CHECK(secfield_key(KEY_VOLUMEUP, 1) == 0 && secfield_key(KEY_VOLUMEUP, 0) == 0 && secfield_key(KEY_F5, 1) == 0 && secfield_key(KEY_BRIGHTNESSUP, 1) == 0);
    CHECK(secfield_chars(a) == 0 && !ev_log[0]);
    /* what types is never passed on: letters, Shift and AltGr with them, Caps Lock, the keys that edit */
    CHECK(secfield_key(KEY_LEFTSHIFT, 1) == 1 && secfield_key(KEY_A, 1) == 1 && secfield_key(KEY_A, 0) == 1 && secfield_key(KEY_LEFTSHIFT, 0) == 1);
    CHECK(secfield_key(KEY_RIGHTALT, 1) == 1 && secfield_key(KEY_E, 1) == 1 && secfield_key(KEY_E, 0) == 1 && secfield_key(KEY_RIGHTALT, 0) == 1);
    CHECK(secfield_key(KEY_BACKSPACE, 1) == 1 && secfield_key(KEY_BACKSPACE, 0) == 1 && secfield_key(KEY_LEFT, 1) == 1 && secfield_key(KEY_DELETE, 1) == 1);
    CHECK(secfield_key(KEY_KPLEFTPAREN, 1) == 1 && secfield_chars(a) == 1);
    secfield_key(KEY_LEFT, 0); secfield_key(KEY_DELETE, 0); secfield_key(KEY_KPLEFTPAREN, 0);
    /* a shortcut begun before the field had the keys is still a shortcut */
    secfield_focus(0);
    CHECK(secfield_key(KEY_LEFTCTRL, 1) == 0);
    secfield_focus(a);
    CHECK(secfield_key(KEY_A, 1) == 0 && secfield_key(KEY_A, 0) == 0 && secfield_key(KEY_LEFTCTRL, 0) == 0 && secfield_chars(a) == 1);
    /* the session left the monitor with Ctrl down (its release is never seen): forgotten, so the field types again */
    CHECK(secfield_key(KEY_LEFTCTRL, 1) == 0 && secfield_key(KEY_A, 1) == 0);
    secfield_keys_reset();
    CHECK(secfield_key(KEY_A, 1) == 1 && secfield_key(KEY_A, 0) == 1 && secfield_chars(a) == 2);
    /* a prompt's field: every key is taken */
    p = secfield_open();
    CHECK(secfield_key(KEY_LEFTALT, 1) == 1 && secfield_key(KEY_TAB, 1) == 1 && secfield_key(KEY_TAB, 0) == 1 && secfield_key(KEY_LEFTALT, 0) == 1);
    CHECK(secfield_key(KEY_VOLUMEUP, 1) == 1 && secfield_key(KEY_VOLUMEUP, 0) == 1 && secfield_key(KEY_F5, 1) == 1 && secfield_key(KEY_F5, 0) == 1);
    secfield_wipe_all();

    /* ---- paste: the clipboard's text, from lord-server's own copy; one line, whole or not at all ---- */
    a = secfield_add();
    secfield_focus(a);
    clip = NULL;
    CHECK(secfield_paste(a) == -1 && secfield_chars(a) == 0);
    clip = "pásword 1\n";                              /* a line end after it is not part of it */
    ev_log[0] = 0;
    CHECK(secfield_paste(a) == 0 && secfield_chars(a) == 9 && !strcmp(ev_log, "change:9 "));
    secfield_key(KEY_LEFTCTRL, 1); tap(KEY_V); secfield_key(KEY_LEFTCTRL, 0);              /* Ctrl+V */
    CHECK(secfield_chars(a) == 18);
    secfield_key(KEY_LEFTSHIFT, 1); tap(KEY_INSERT); secfield_key(KEY_LEFTSHIFT, 0);       /* Shift+Insert */
    CHECK(secfield_chars(a) == 27);
    tap(KEY_INSERT);                                    /* Insert alone pastes nothing */
    CHECK(secfield_chars(a) == 27);
    clip = "two\nlines";
    CHECK(secfield_paste(a) == -1 && secfield_chars(a) == 27);
    clip = "tab\there";
    CHECK(secfield_paste(a) == -1);
    clip = "bad \xff utf8";
    CHECK(secfield_paste(a) == -1 && secfield_chars(a) == 27);
    clip = "";
    CHECK(secfield_paste(a) == -1);
    static char big[PKF_MAX + 8];
    memset(big, 'x', PKF_MAX - 1);                      /* does not fit: nothing of it is added */
    clip = big;
    CHECK(secfield_paste(a) == -1 && secfield_chars(a) == 27);
    CHECK(secfield_paste(a + 1) == -1);
    b = secfield_add();
    clip = "pásword 1";
    CHECK(secfield_paste(b) == 0 && !secfield_same(a, b));    /* a field without the keys can be pasted into (the menu) */
    secfield_wipe_all();
    CHECK(secfield_test_clean());

    /* ---- Caps Lock: the shell is told when it changes (its hint), and nothing is typed ---- */
    a = secfield_add();
    secfield_focus(a);
    ev_log[0] = 0;
    CHECK(!secfield_caps());
    tap(KEY_CAPSLOCK);
    CHECK(secfield_caps() && !strcmp(ev_log, "change:0 "));
    tap(KEY_CAPSLOCK);
    CHECK(!secfield_caps() && secfield_chars(a) == 0);
    secfield_wipe_all();

    /* ---- a check (secret/seccheck.h's rules): an answer about the text, nothing consumed, nothing told ---- */
    a = secfield_add();
    secfield_focus(a);
    tap(KEY_A); tap(KEY_B);
    ev_log[0] = 0; uses = 0;
    CHECK(secfield_check(a, count_a) == 1 && secfield_check(a, count_a) == 1);      /* asked twice: still there */
    CHECK(secfield_chars(a) == 2 && secfield_active() == a && !ev_log[0] && check_bytes == 2);
    CHECK(secfield_check(a, NULL) == -1 && secfield_check(a + 1, count_a) == -1 && secfield_check(0, count_a) == -1);
    CHECK(secfield_take(a, use, NULL) == 0 && uses == 1 && !strcmp(got, "ab"));     /* and it is used as ever afterwards */
    CHECK(secfield_check(a, count_a) == -1 && secfield_test_clean());              /* a consumed field answers nothing */
    b = secfield_add();
    CHECK(secfield_check(b, count_a) == 0 && check_bytes == 0);                     /* an empty one: the rule's to say */
    secfield_wipe_all();
    /* ---- an isolated app's fields (stage 2): a field is its owner's alone ---- */
    {
        enum { A = 4001, B = 4002 };
        CHECK(secfield_count() == 0 && secfield_add_for(0) == -1 && secfield_add_for(-3) == -1);
        int s1 = secfield_add();                        /* the shell's */
        int a1 = secfield_add_for(A), a2 = secfield_add_for(A), b1 = secfield_add_for(B);
        CHECK(s1 > 0 && a1 > s1 && a2 > a1 && b1 > a2 && secfield_count() == 4 && secfield_count_of(A) == 2 && secfield_count_of(B) == 1 && secfield_count_of(0) == 1);
        CHECK(secfield_owner(s1) == 0 && secfield_owner(a1) == A && secfield_owner(b1) == B && secfield_owner(999) == -1);
        CHECK(secfield_is(A, a1) && !secfield_is(B, a1) && !secfield_is(0, a1) && secfield_is(0, s1) && !secfield_is(A, s1) && !secfield_is(A, 0));
        /* the shell's natives never reach an app's field: to them the handle is not an open one */
        CHECK(secfield_focus(a1) == -1 && secfield_close(a1) == -1 && secfield_chars(a1) == 0 && secfield_paste(a1) == -1 && secfield_check(a1, count_a) == -1);
        CHECK(secfield_same(a1, a2) == 0 && secfield_take(a1, use, NULL) == -1 && secfield_count_of(A) == 2);
        { int hs[2] = { s1, a1 }, n = 2; all_uses = 0; CHECK(secfield_take_all(hs, 2, use_all, &n) == -1 && all_uses == 0 && secfield_is(A, a1)); }
        s1 = secfield_add();                            /* (the set named a shell field too: that one was spent) */
        /* nor an app the shell's, or another app's */
        CHECK(secfield_focus_as(A, s1) == -1 && secfield_focus_as(A, b1) == -1 && secfield_close_as(A, b1) == -1 && secfield_close_as(B, s1) == -1);
        CHECK(secfield_chars_as(A, b1) == 0 && secfield_paste_as(A, b1) == -1 && secfield_same_as(A, a1, b1) == 0 && secfield_check_as(B, a1, count_a) == -1);
        CHECK(secfield_focus_as(0, a1) == -1 && secfield_close_as(0, s1) == -1 && secfield_chars_as(-1, a1) == -1);
        /* its own: the keys, and only its owner is told */
        ev_log[0] = 0; own_log[0] = 0; ev_n = own_n = 0;
        CHECK(secfield_focus_as(A, a1) == 0 && secfield_active() == a1 && secfield_active_owner() == A);
        tap(KEY_A); tap(KEY_B);
        CHECK(secfield_chars_as(A, a1) == 2 && ev_n == 0 && own_n == 2 && own_last == A);
        { char want[64]; snprintf(want, sizeof want, "%d/%d:change:1 %d/%d:change:2 ", A, a1, A, a1); CHECK(!strcmp(own_log, want)); }
        tap(KEY_ENTER);
        CHECK(strstr(own_log, ":submit:2 ") && ev_n == 0);
        /* giving the keys back: only by who has them */
        CHECK(secfield_focus_as(B, 0) == 0 && secfield_active() == a1);
        CHECK(secfield_focus(0) == 0 && secfield_active() == a1);
        CHECK(secfield_focus_as(A, 0) == 0 && secfield_active() == 0 && secfield_active_owner() == 0);
        CHECK(secfield_focus(s1) == 0 && secfield_focus_as(A, 0) == 0 && secfield_active() == s1 && secfield_focus(0) == 0);
        /* a rule and the repeat, of its own fields */
        secfield_focus_as(A, a2); tap(KEY_A); tap(KEY_B);
        CHECK(secfield_same_as(A, a1, a2) == 1 && secfield_same_as(B, a1, a2) == 0 && secfield_check_as(A, a2, count_a) == 1);
        /* used once, by its owner */
        { int hs[2] = { a1, a2 }, n = 2; all_uses = 0;
          CHECK(secfield_take_all_as(B, hs, 2, use_all, &n) == -1 && all_uses == 0 && secfield_count_of(A) == 2);
          CHECK(secfield_take_all_as(A, hs, 2, use_all, &n) == 0 && all_uses == 1 && !strcmp(all[0], "ab") && !strcmp(all[1], "ab") && secfield_count_of(A) == 0); }
        /* no more than SECFIELD_APP_MAX for one app, whatever is free */
        int h[SECFIELD_APP_MAX + 1];
        for (int i = 0; i <= SECFIELD_APP_MAX; i++) h[i] = secfield_add_for(A);
        CHECK(h[SECFIELD_APP_MAX - 1] > 0 && h[SECFIELD_APP_MAX] == -1 && secfield_count_of(A) == SECFIELD_APP_MAX && secfield_add_for(B) > 0);
        /* its connection is gone: every field of it wiped and closed, nobody told, the others as they were */
        secfield_focus_as(A, h[0]); tap(KEY_A);
        own_n = 0; ev_n = 0;
        secfield_owner_gone(A);
        CHECK(secfield_count_of(A) == 0 && secfield_active() == 0 && own_n == 0 && ev_n == 0 && secfield_count_of(B) == 2 && secfield_is(0, s1));
        CHECK(secfield_key(KEY_A, 1) == 0 && secfield_key(KEY_A, 0) == 0);      /* the keyboard is everyone's again */
        /* the lock: every owner's fields, each told its own */
        own_log[0] = 0; ev_log[0] = 0;
        secfield_wipe_all();
        { char want[64]; snprintf(want, sizeof want, "%d/%d:closed:0 ", B, b1); CHECK(strstr(own_log, want) && !strcmp(ev_log, "closed:0 ") && secfield_count() == 0 && secfield_test_clean()); }
        /* a prompt's field (the shell's) wipes an app's too, and the time limit closes an app's and tells it */
        b1 = secfield_add_for(B);
        own_log[0] = 0;
        int p2 = secfield_open();
        CHECK(p2 > 0 && secfield_count() == 1 && strstr(own_log, ":closed:0 "));
        secfield_close(p2);
        b1 = secfield_add_for(B);
        own_log[0] = 0;
        clock_ms += SECFIELD_MAX_MS + 1;
        secfield_tick();
        CHECK(secfield_count() == 0 && strstr(own_log, ":closed:0 "));
        (void)b1;
    }
    printf("secfield-test: %d checks, %d failed\n", run, bad);
    return bad ? 1 : 0;
}
