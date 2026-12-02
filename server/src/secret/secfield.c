/* secfield.c — a password field whose text never exists in JavaScript (see secfield.h). */
#include "secfield.h"
#include "../hw/pkfield.h"
#include "../keyboard.h"

#include <linux/input-event-codes.h>
#include <string.h>

static const SecFieldHost *H;
static PkField field;                   /* the locked page (pkfield.c), taken once and kept */
static int have_page, cur, last;        /* cur: the open field's handle (0 none); last: the last handle given */
static double opened_at;
static unsigned char held[(KEY_MAX + 8) / 8];

static int is_held(int c) { return c >= 0 && c <= KEY_MAX && (held[c / 8] >> (c % 8) & 1); }
static void set_held(int c, int v) {
    if (c < 0 || c > KEY_MAX) return;
    if (v) held[c / 8] |= (unsigned char)(1u << (c % 8)); else held[c / 8] &= (unsigned char)~(1u << (c % 8));
}
static double now(void) { return H && H->now ? H->now() : 0; }
static void tell(int handle, const char *what, size_t chars) { if (H && H->event) H->event(handle, what, chars); }

void secfield_init(const SecFieldHost *h) { H = h; }
int  secfield_active(void) { return cur; }

/* wiped and closed; the shell is told what (NULL: not told, it asked for it itself) */
static void drop(const char *what) {
    int h = cur;
    if (have_page) pkf_wipe(&field);
    cur = 0;
    if (h && what) tell(h, what, 0);
}

int secfield_open(void) {
    if (cur) drop("closed");
    if (!have_page) {
        if (pkf_open(&field)) return -1;
        have_page = 1;
    }
    pkf_wipe(&field);
    if (last >= 0x3fffffff) return -1;      /* never reused in a session */
    cur = ++last;
    opened_at = now();
    return cur;
}

int secfield_close(int handle) {
    if (!cur || handle != cur) return -1;
    drop(NULL);
    return 0;
}

size_t secfield_chars(int handle) { return cur && handle == cur ? pkf_chars(&field) : 0; }

int secfield_blocks_injected(int value) { return cur && value != 0; }

int secfield_key(int code, int value) {
    if (value == 0) {
        if (!is_held(code)) return 0;       /* went down before the field opened: its owner needs the release */
        set_held(code, 0);
        KeyInfo k;
        kb_key(code, 0, &k);                /* keeps the modifiers right */
        return 1;
    }
    if (!cur) return 0;
    if (value == 1) set_held(code, 1);
    KeyInfo k;
    kb_key(code, value, &k);
    int chord = k.ctrl || k.meta || (k.alt && !k.altgr);
    if (code == KEY_ESC) { if (value == 1 && !chord) drop("cancel"); return 1; }
    if (code == KEY_ENTER || code == KEY_KPENTER) { if (value == 1 && !chord) tell(cur, "submit", pkf_chars(&field)); return 1; }
    if (code == KEY_BACKSPACE) { if (!chord) { pkf_back(&field); tell(cur, "change", pkf_chars(&field)); } return 1; }
    if (chord || !k.chr[0]) return 1;
    if (pkf_add(&field, k.chr)) tell(cur, "change", pkf_chars(&field));
    return 1;
}

int secfield_take(int handle, void (*use)(const char *text, size_t bytes, void *ctx), void *ctx) {
    if (!cur || handle != cur) return -1;
    int r = -1;
    if (field.len && use) { use(field.buf, field.len, ctx); r = 0; }
    drop(NULL);
    return r;
}

void secfield_wipe_all(void) { if (cur) drop("closed"); }

void secfield_tick(void) { if (cur && now() - opened_at >= SECFIELD_MAX_MS) drop("closed"); }

double secfield_timeout(void) {
    if (!cur) return -1;
    double left = SECFIELD_MAX_MS - (now() - opened_at);
    return left > 0 ? left : 0;
}

size_t secfield_test_bytes(void) { return cur ? field.len : 0; }
int secfield_test_clean(void) {
    if (!have_page) return 1;
    for (size_t i = 0; i < PKF_MAX; i++) if (field.buf[i]) return 0;
    return 1;
}
