/* secfield.c — password fields whose text never exists in JavaScript (see secfield.h). */
#include "secfield.h"
#include "../hw/pkfield.h"
#include "../keyboard.h"

#include <linux/input-event-codes.h>
#include <string.h>

typedef struct {
    PkField f;                          /* the locked page (pkfield.c), taken once and kept */
    int have_page;
    int handle;                         /* 0: free */
    int form;                           /* a form's field (secfield_add): shortcuts and keys that type nothing pass on */
    int owner;                          /* 0: the shell's; > 0: that isolated app's process (secfield_add_for) */
    double opened_at;
} Slot;

static const SecFieldHost *H;
static Slot slots[SECFIELD_MAX];
static int focus, last;                 /* focus: the handle of the field with the keys (0 none); last: the last handle given */
static int caps;                        /* Caps Lock as the last key taken said */
static unsigned char held[(KEY_MAX + 8) / 8];

static int is_held(int c) { return c >= 0 && c <= KEY_MAX && (held[c / 8] >> (c % 8) & 1); }
static void set_held(int c, int v) {
    if (c < 0 || c > KEY_MAX) return;
    if (v) held[c / 8] |= (unsigned char)(1u << (c % 8)); else held[c / 8] &= (unsigned char)~(1u << (c % 8));
}
static double now(void) { return H && H->now ? H->now() : 0; }
static Slot *slot_any(int handle) {
    if (handle <= 0) return NULL;
    for (int i = 0; i < SECFIELD_MAX; i++) if (slots[i].handle == handle) return &slots[i];
    return NULL;
}
/* a field's owner hears of it, and nobody else: the shell of its own, an isolated app of its own */
static void tell_owner(int owner, int handle, const char *what, size_t chars) {
    if (!H) return;
    if (owner) { if (H->owner_event) H->owner_event(owner, handle, what, chars); }
    else if (H->event) H->event(handle, what, chars);
}
static void tell(int handle, const char *what, size_t chars) { Slot *s = slot_any(handle); tell_owner(s ? s->owner : 0, handle, what, chars); }
/* The field of that handle for who is asking: the shell (acting 0: every function below as the shell's natives call
 * it), or an isolated app through the *_as functions. Another owner's field is not there: a handle is only a number,
 * and a number guessed names nothing. */
static int acting;
static Slot *slot_of(int handle) { Slot *s = slot_any(handle); return s && s->owner == acting ? s : NULL; }

void secfield_init(const SecFieldHost *h) { H = h; }
int  secfield_active(void) { return focus; }
int  secfield_count(void) {
    int n = 0;
    for (int i = 0; i < SECFIELD_MAX; i++) if (slots[i].handle) n++;
    return n;
}

/* wiped and closed; the shell is told what (NULL: not told, it asked for it itself) */
static void drop(Slot *s, const char *what) {
    int h = s->handle, owner = s->owner;
    if (s->have_page) pkf_wipe(&s->f);
    s->handle = 0;
    s->owner = 0;
    if (focus == h) focus = 0;
    if (h && what) tell_owner(owner, h, what, 0);
}

static int open_in(Slot *s, int form) {
    s->owner = 0;
    if (!s->have_page) {
        if (pkf_open(&s->f)) return -1;
        s->have_page = 1;
    }
    pkf_wipe(&s->f);
    if (last >= 0x3fffffff) return -1;      /* never reused in a session */
    s->handle = ++last;
    s->form = form;
    s->opened_at = now();
    return s->handle;
}

int secfield_owner(int handle) { Slot *s = slot_any(handle); return s ? s->owner : -1; }
int secfield_is(int owner, int handle) { Slot *s = slot_any(handle); return s && s->owner == owner; }
int secfield_count_of(int owner) {
    int n = 0;
    for (int i = 0; i < SECFIELD_MAX; i++) if (slots[i].handle && slots[i].owner == owner) n++;
    return n;
}
int secfield_add_for(int owner) {
    if (owner <= 0 || secfield_count_of(owner) >= SECFIELD_APP_MAX) return -1;
    for (int i = 0; i < SECFIELD_MAX; i++) {
        if (slots[i].handle) continue;
        int h = open_in(&slots[i], 1);
        if (h > 0) slots[i].owner = owner;
        return h;
    }
    return -1;
}
void secfield_owner_gone(int owner) {
    if (owner <= 0) return;
    for (int i = 0; i < SECFIELD_MAX; i++) if (slots[i].handle && slots[i].owner == owner) drop(&slots[i], NULL);
}

int secfield_open(void) {
    secfield_wipe_all();
    int h = open_in(&slots[0], 0);
    if (h > 0) focus = h;
    return h;
}

int secfield_add(void) {
    for (int i = 0; i < SECFIELD_MAX; i++) if (!slots[i].handle) return open_in(&slots[i], 1);
    return -1;
}

int secfield_focus(int handle) {
    if (!handle) { Slot *f = slot_any(focus); if (!f || f->owner == acting) focus = 0; return 0; }    /* only its own keys are given back */
    if (!slot_of(handle)) return -1;
    focus = handle;
    return 0;
}

int secfield_close(int handle) {
    Slot *s = slot_of(handle);
    if (!s) return -1;
    drop(s, NULL);
    return 0;
}

size_t secfield_chars(int handle) { Slot *s = slot_of(handle); return s ? pkf_chars(&s->f) : 0; }

int secfield_caps(void) { return caps; }

int secfield_blocks_injected(int value) { return focus && value != 0; }

/* the clipboard's text into a field, whole or not at all: one line (a line end after it is not part of a password),
 * no control characters, and it must fit */
static int paste_into(Slot *s) {
    const char *t = H && H->paste ? H->paste() : NULL;
    if (!t) return 0;
    size_t n = strlen(t);
    while (n && (t[n - 1] == '\n' || t[n - 1] == '\r')) n--;
    if (!n || n >= PKF_MAX || s->f.len + n >= PKF_MAX) return 0;
    char one[PKF_MAX];                      /* the clipboard's own copy is ordinary memory already; this one is wiped */
    memcpy(one, t, n);
    one[n] = 0;
    int ok = pkf_add(&s->f, one);           /* validates it all (UTF-8, no control characters) before adding any */
    explicit_bzero(one, sizeof one);
    return ok;
}

int secfield_paste(int handle) {
    Slot *s = slot_of(handle);
    if (!s || !paste_into(s)) return -1;
    tell(handle, "change", pkf_chars(&s->f));
    return 0;
}

/* Ctrl, the left Alt and the logo key as this computer's keyboards hold them, followed on every key whether or not a
 * field has the keys (a shortcut may begin before the field is given them). AltGr and Shift are not here: they type. */
static unsigned mods_down;
static void follow_mods(int code, int value) {
    unsigned bit = code == KEY_LEFTCTRL ? 1 : code == KEY_RIGHTCTRL ? 2 : code == KEY_LEFTALT ? 4 : code == KEY_LEFTMETA ? 8 : code == KEY_RIGHTMETA ? 16 : 0;
    if (!bit) return;
    if (value) mods_down |= bit; else mods_down &= ~bit;
}
/* In a form's field the keys that can never type are the shell's as ever, so the desktop keeps working while the caret
 * is in a password field (the window switcher, the volume keys): a shortcut's modifiers and its keys, the function keys
 * and the media keys. Nothing of them says what is typed. Shift, AltGr, Caps Lock and every key that types stay here. */
static int passes(int code, int value) {
    if (code == KEY_LEFTCTRL || code == KEY_RIGHTCTRL || code == KEY_LEFTALT || code == KEY_LEFTMETA || code == KEY_RIGHTMETA) return 1;
    if (mods_down) {
        if (value == 1 && code == KEY_V && (mods_down & 3) && !(mods_down & ~3u)) return 0;      /* Ctrl+V: paste, ours */
        return 1;
    }
    if ((code >= KEY_F1 && code <= KEY_F10) || code == KEY_F11 || code == KEY_F12) return 1;
    if (code == KEY_SYSRQ || code == KEY_MUTE || code == KEY_VOLUMEDOWN || code == KEY_VOLUMEUP || code == KEY_POWER || code == KEY_PAUSE) return 1;
    return code >= KEY_STOP && code != KEY_KPLEFTPAREN && code != KEY_KPRIGHTPAREN;
}

void secfield_keys_reset(void) { mods_down = 0; memset(held, 0, sizeof held); }

int secfield_key(int code, int value) {
    follow_mods(code, value);
    if (value == 0) {
        if (!is_held(code)) return 0;       /* went down before the field had the keys: its owner needs the release */
        set_held(code, 0);
        KeyInfo k;
        kb_key(code, 0, &k);                /* keeps the modifiers right */
        return 1;
    }
    Slot *s = slot_any(focus);                /* whoever's it is: the keys are lord-server's to take */
    if (!s) return 0;
    if (s->form && passes(code, value)) return 0;
    if (value == 1) set_held(code, 1);
    KeyInfo k;
    kb_key(code, value, &k);
    int h = s->handle;
    if (!!k.caps != caps) { caps = !!k.caps; tell(h, "change", pkf_chars(&s->f)); }
    int chord = k.ctrl || k.meta || (k.alt && !k.altgr);
    if (code == KEY_ESC) { if (value == 1 && !chord) drop(s, "cancel"); return 1; }
    if (code == KEY_ENTER || code == KEY_KPENTER) { if (value == 1 && !chord) tell(h, "submit", pkf_chars(&s->f)); return 1; }
    if (code == KEY_TAB) { if (value == 1 && !chord) tell(h, k.shift ? "backtab" : "tab", pkf_chars(&s->f)); return 1; }
    if (code == KEY_BACKSPACE) { if (!chord) { pkf_back(&s->f); tell(h, "change", pkf_chars(&s->f)); } return 1; }
    /* paste: Ctrl+V and Shift+Insert, from lord-server's own copy of the clipboard (never through the shell) */
    int ctrl_only = (mods_down & 3) && !(mods_down & ~3u);
    if (value == 1 && ((code == KEY_V && ctrl_only) || (code == KEY_INSERT && k.shift && !chord && !mods_down))) {
        if (paste_into(s)) tell(h, "change", pkf_chars(&s->f));
        return 1;
    }
    if (chord || !k.chr[0]) return 1;
    if (pkf_add(&s->f, k.chr)) tell(h, "change", pkf_chars(&s->f));
    return 1;
}

int secfield_take(int handle, void (*use)(const char *text, size_t bytes, void *ctx), void *ctx) {
    Slot *s = slot_of(handle);
    if (!s) return -1;
    int r = -1;
    if (s->f.len && use) { use(s->f.buf, s->f.len, ctx); r = 0; }
    drop(s, NULL);
    return r;
}

int secfield_take_all(const int *handles, int n, void (*use)(const char *const *text, const size_t *bytes, void *ctx), void *ctx) {
    Slot *s[SECFIELD_MAX];
    const char *text[SECFIELD_MAX] = { 0 };     /* past n: NULL and 0, so a user that reads a fixed number is safe */
    size_t bytes[SECFIELD_MAX] = { 0 };
    int ok = n > 0 && n <= SECFIELD_MAX;
    for (int i = 0; ok && i < n; i++) {
        s[i] = slot_of(handles[i]);
        if (!s[i]) ok = 0;
        for (int j = 0; ok && j < i; j++) if (s[j] == s[i]) ok = 0;     /* each field once */
    }
    if (ok && use) {
        for (int i = 0; i < n; i++) { text[i] = s[i]->f.buf; bytes[i] = s[i]->f.len; }
        use(text, bytes, ctx);
    }
    /* every field named is spent, whether or not the set was right */
    for (int i = 0; i < n && i < 16; i++) { Slot *x = slot_of(handles[i]); if (x) drop(x, NULL); }
    return ok && use ? 0 : -1;
}

int secfield_same(int a, int b) {
    Slot *x = slot_of(a), *y = slot_of(b);
    if (!x || !y || x == y) return 0;
    /* both pages whole, whatever they hold: the time taken says nothing about where they differ */
    unsigned char d = 0;
    for (size_t i = 0; i < PKF_MAX; i++) d |= (unsigned char)(x->f.buf[i] ^ y->f.buf[i]);
    return x->f.len == y->f.len && d == 0;
}

int secfield_set(int handle, const char *text, size_t bytes) {
    Slot *s = slot_of(handle);
    if (!s || !text || !bytes || bytes >= PKF_MAX || memchr(text, 0, bytes)) return -1;
    char one[PKF_MAX];
    memcpy(one, text, bytes);
    one[bytes] = 0;
    PkField was = s->f;                     /* validated whole before anything changes (pkf_add adds all or nothing) */
    size_t len = s->f.len;
    s->f.len = 0;
    int ok = pkf_add(&s->f, one);
    explicit_bzero(one, sizeof one);
    if (!ok) { s->f = was; s->f.len = len; return -1; }
    if (len > s->f.len) explicit_bzero(s->f.buf + s->f.len, len - s->f.len);   /* nothing of the longer text it held is left */
    tell(handle, "change", pkf_chars(&s->f));
    return 0;
}

int secfield_check(int handle, int (*rule)(const char *text, size_t bytes)) {
    Slot *s = slot_of(handle);
    return s && rule ? rule(s->f.buf, s->f.len) : -1;
}

/* ---- the same, for an isolated app's own fields ---- */
#define AS(owner, expr) do { if ((owner) <= 0) return -1; acting = (owner); int r_ = (expr); acting = 0; return r_; } while (0)
int secfield_focus_as(int owner, int handle) { AS(owner, secfield_focus(handle)); }
int secfield_close_as(int owner, int handle) { AS(owner, secfield_close(handle)); }
int secfield_chars_as(int owner, int handle) { AS(owner, (int)secfield_chars(handle)); }
int secfield_paste_as(int owner, int handle) { AS(owner, secfield_paste(handle)); }
int secfield_same_as(int owner, int a, int b) { AS(owner, secfield_same(a, b)); }
int secfield_check_as(int owner, int handle, int (*rule)(const char *text, size_t bytes)) { AS(owner, secfield_check(handle, rule)); }
int secfield_take_all_as(int owner, const int *handles, int n, void (*use)(const char *const *text, const size_t *bytes, void *ctx), void *ctx) {
    AS(owner, secfield_take_all(handles, n, use, ctx));
}
int secfield_active_owner(void) { Slot *f = slot_any(focus); return f ? f->owner : 0; }

void secfield_wipe_all(void) {
    for (int i = 0; i < SECFIELD_MAX; i++) if (slots[i].handle) drop(&slots[i], "closed");
    focus = 0;
}

void secfield_tick(void) {
    for (int i = 0; i < SECFIELD_MAX; i++)
        if (slots[i].handle && now() - slots[i].opened_at >= SECFIELD_MAX_MS) drop(&slots[i], "closed");
}

double secfield_timeout(void) {
    double best = -1;
    for (int i = 0; i < SECFIELD_MAX; i++) {
        if (!slots[i].handle) continue;
        double left = SECFIELD_MAX_MS - (now() - slots[i].opened_at);
        if (left < 0) left = 0;
        if (best < 0 || left < best) best = left;
    }
    return best;
}

size_t secfield_test_bytes(void) {
    size_t n = 0;
    for (int i = 0; i < SECFIELD_MAX; i++) if (slots[i].handle) n += slots[i].f.len;
    return n;
}
int secfield_test_clean(void) {
    for (int s = 0; s < SECFIELD_MAX; s++) {
        if (!slots[s].have_page) continue;
        for (size_t i = 0; i < PKF_MAX; i++) if (slots[s].f.buf[i]) return 0;
    }
    return 1;
}
