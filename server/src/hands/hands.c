/* hands.c — Hands' state and policy (see hands.h, docs/HANDS.md) */
#include "hands.h"
#include "handsev.h"
#include "handsmotion.h"
#include "../sec/json.h"

#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- closed words ---- */

static const char *const WHY[HANDS_WHY_COUNT] = {
    "none", "system-layer", "protected", "password", "hidden-from-agent", "allowlist", "authentication-prompt", "locked",
    "pointer-lock", "outside", "obscured", "not-editable", "protected-dialog", "sensitive-clipboard", "final-action", "grant-key",
    "not-grantable", "outside-window", "app-settling", "grant-ended", "stale-ref", "policy", "approval", "person-only",
    "android-off", "android-not-allowed", "android-unverified", "android-other-screen", "android-behind", "android-changed",
};
const char *hands_why_word(int why) { return why >= 0 && why < HANDS_WHY_COUNT ? WHY[why] : "none"; }
int hands_why_of(const char *word) {
    for (int i = 1; word && i < HANDS_WHY_COUNT; i++) if (!strcmp(word, WHY[i])) return i;
    return 0;
}

/* Every call: its word and its own risk, side by side (hands.h "risk and levels"). One row per HANDS_C_*, in the enum's
 * order: a call added without its row fails the build (the size check below), and one with no risk or no word fails
 * hands_risk_selfcheck, so hands_init refuses to serve. Never a default. `danger` is never a call's own: it comes from
 * where an input lands (HANDS_TR_*). */
static const struct { int call; const char *word; int risk; } CALLS[] = {
    { HANDS_C_HELLO, "hello", HANDS_R_READ },             /* names the connection; changes nothing */
    { HANDS_C_STATUS, "status", HANDS_R_READ },
    { HANDS_C_WINDOWS, "windows", HANDS_R_READ },
    { HANDS_C_READ, "read", HANDS_R_READ },
    { HANDS_C_FIND, "find", HANDS_R_READ },
    { HANDS_C_POINTER, "pointer", HANDS_R_WRITE },
    { HANDS_C_SCROLL, "scroll", HANDS_R_WRITE },
    { HANDS_C_KEY, "key", HANDS_R_WRITE },
    { HANDS_C_TYPE, "type", HANDS_R_WRITE },
    { HANDS_C_SETVALUE, "set-value", HANDS_R_WRITE },
    { HANDS_C_SHOT, "screenshot", HANDS_R_READ },
    { HANDS_C_OPENAPP, "open-app", HANDS_R_WRITE },
    { HANDS_C_OPENPATH, "open-path", HANDS_R_WRITE },     /* the shell's safe open: a file that would run is only shown */
    { HANDS_C_CLOSE, "close-window", HANDS_R_WRITE },
    { HANDS_C_APPLOG, "app-log", HANDS_R_READ },
    { HANDS_C_MODE, "mode", HANDS_R_WRITE },              /* how its cursor moves on the person's screen */
    { HANDS_C_HANDOFF, "handoff", HANDS_R_WRITE },        /* puts a card on the person's screen and pauses every agent */
    { HANDS_C_HANDOFF2, "handoff", HANDS_R_WRITE },
    { HANDS_C_LEVEL, "level", HANDS_R_READ },             /* only ever lowers the connection's own level */
    { HANDS_C_EVENTS, "events", HANDS_R_READ },           /* closed words about what happened: no content, changes nothing */
};
_Static_assert(sizeof CALLS / sizeof CALLS[0] == HANDS_C_COUNT, "every Hands call declares its word and its risk (hands.c CALLS)");
const char *hands_call_word(int call) { return call >= 0 && call < HANDS_C_COUNT ? CALLS[call].word : "call"; }
int hands_call_risk(int call) { return call >= 0 && call < HANDS_C_COUNT && CALLS[call].call == call ? CALLS[call].risk : HANDS_R_NONE; }
int hands_risk_selfcheck(void) {
    for (int i = 0; i < HANDS_C_COUNT; i++)
        if (CALLS[i].call != i || !CALLS[i].word || !CALLS[i].word[0] || CALLS[i].risk < HANDS_R_READ || CALLS[i].risk > HANDS_R_WRITE) return -1;
    return 0;
}
static const char *const RISK[] = { "none", "read", "write", "danger" };
const char *hands_risk_word(int r) { return r >= HANDS_R_READ && r <= HANDS_R_DANGER ? RISK[r] : "none"; }
static const char *const LEVEL[] = { "none", "readonly", "safe", "approve", "full" };
const char *hands_level_word(int l) { return l >= HANDS_L_READONLY && l <= HANDS_L_FULL ? LEVEL[l] : "none"; }
int hands_level_of(const char *s) {
    for (int i = HANDS_L_READONLY; s && i <= HANDS_L_FULL; i++) if (!strcmp(s, LEVEL[i])) return i;
    return HANDS_L_NONE;
}
int hands_risk_of(int call, unsigned target) {
    int r = hands_call_risk(call);
    if (r == HANDS_R_NONE) return HANDS_R_NONE;
    /* only an input's target raises it: a read of a terminal is a read */
    return r >= HANDS_R_WRITE && (target & (HANDS_TR_TERMINAL | HANDS_TR_FINAL | HANDS_TR_PERSON | HANDS_TR_ADMIN | HANDS_TR_ANDROID)) ? HANDS_R_DANGER : r;
}
int hands_level_decide(int level, int risk) {
    if (level < HANDS_L_READONLY || level > HANDS_L_FULL || risk < HANDS_R_READ || risk > HANDS_R_DANGER) return HANDS_D_POLICY;
    if (risk == HANDS_R_READ) return HANDS_D_ALLOW;
    if (risk == HANDS_R_WRITE) return level >= HANDS_L_SAFE ? HANDS_D_ALLOW : HANDS_D_POLICY;
    return level == HANDS_L_FULL ? HANDS_D_ALLOW : level == HANDS_L_APPROVE ? HANDS_D_ASK : HANDS_D_POLICY;
}
int hands_level_effective(int ceiling, int asked) {
    if (ceiling < HANDS_L_READONLY || ceiling > HANDS_L_FULL) ceiling = HANDS_L_READONLY;      /* an unknown ceiling: the least */
    return asked >= HANDS_L_READONLY && asked < ceiling ? asked : ceiling;
}

static const char *const POINTER[HANDS_P_COUNT] = {
    "", "left_click", "right_click", "middle_click", "double_click", "triple_click", "hover", "left_click_drag",
};
int hands_pointer_action(const char *s) {
    for (int i = 1; s && i < HANDS_P_COUNT; i++) if (!strcmp(s, POINTER[i])) return i;
    return HANDS_P_NONE;
}
const char *hands_pointer_word(int a) { return a > 0 && a < HANDS_P_COUNT ? POINTER[a] : ""; }

int hands_direction(const char *s) {
    static const char *const D[] = { "", "up", "down", "left", "right" };
    for (int i = 1; s && i < 5; i++) if (!strcmp(s, D[i])) return i;
    return HANDS_DIR_NONE;
}

static const char *const MODE[] = { "default", "human", "machine" };
int hands_mode_of(const char *s) {
    if (!s) return -1;
    if (!s[0]) return HANDS_MODE_DEFAULT;
    for (int i = 0; i < 3; i++) if (!strcmp(s, MODE[i])) return i;
    return -1;
}
const char *hands_mode_word(int mode) { return mode >= 0 && mode <= HANDS_MODE_MACHINE ? MODE[mode] : "default"; }

static const char *const HINT[] = { "auto", "closed", "title", "surface", "none" };
int hands_hint_of(const char *s) {
    if (!s) return -1;
    if (!s[0]) return HANDS_HINT_AUTO;
    for (int i = 0; i <= HANDS_HINT_NONE; i++) if (!strcmp(s, HINT[i])) return i;
    return -1;
}
static const char *const TD[HANDS_TD_COUNT] = { "none", "window-closed", "title-changed", "surface-closed", "dialog-closed", "prompt-closed" };
const char *hands_td_word(int td) { return td > 0 && td < HANDS_TD_COUNT ? TD[td] : "none"; }

int hands_turn_change(int hint, const HandsLook *base, const HandsLook *now) {
    if (!base || !now || !base->valid || !now->valid || hint == HANDS_HINT_NONE) return HANDS_TD_NONE;
    if (now->gone && !base->gone) return HANDS_TD_CLOSED;
    if (hint == HANDS_HINT_CLOSED || now->gone) return HANDS_TD_NONE;
    if ((hint == HANDS_HINT_AUTO || hint == HANDS_HINT_TITLE) && strcmp(base->title, now->title)) return HANDS_TD_TITLE;
    if (hint == HANDS_HINT_TITLE) return HANDS_TD_NONE;
    /* auto or surface: what only the person could answer went away */
    if (base->person_only && !now->person_only) return HANDS_TD_SURFACE;
    if (base->dialog && now->dialog != base->dialog) return HANDS_TD_DIALOG;
    if (base->prompt && !now->prompt) return HANDS_TD_PROMPT;
    return HANDS_TD_NONE;
}

static const char *const KIND[] = { "other", "claude", "alma" };
const char *hands_kind_word(int kind) { return kind >= 0 && kind <= HANDS_K_ALMA ? KIND[kind] : "other"; }

/* ---- pure checks ---- */

/* the code point at s (n bytes left), its length in *len; -1 not UTF-8 */
static long utf8_at(const unsigned char *s, size_t n, int *len) {
    unsigned c = s[0];
    int k = c < 0x80 ? 0 : c >= 0xc2 && c <= 0xdf ? 1 : c >= 0xe0 && c <= 0xef ? 2 : c >= 0xf0 && c <= 0xf4 ? 3 : -1;
    if (k < 0 || (size_t)k >= n) return -1;
    long cp = k == 0 ? c : k == 1 ? c & 0x1f : k == 2 ? c & 0x0f : c & 0x07;
    for (int j = 1; j <= k; j++) {
        if ((s[j] & 0xc0) != 0x80) return -1;
        cp = cp << 6 | (s[j] & 0x3f);
    }
    if ((k == 2 && cp < 0x800) || (k == 3 && (cp < 0x10000 || cp > 0x10ffff)) || (cp >= 0xd800 && cp <= 0xdfff)) return -1;
    *len = k + 1;
    return cp;
}

/* controls (C0, DEL, C1), bidi and invisible format characters: never in a name, a value or typed text */
static int format_char(long cp) {
    return cp < 0x20 || (cp >= 0x7f && cp <= 0x9f) || cp == 0xad || (cp >= 0x200b && cp <= 0x200f) ||
           (cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2060 && cp <= 0x206f) || cp == 0xfeff || (cp >= 0xfff9 && cp <= 0xfffb);
}

int hands_text_ok(const char *s, size_t n, size_t max, int allow_lines) {
    if (!s || n > max || strlen(s) != n) return 0;
    for (size_t i = 0; i < n;) {
        int l = 0;
        long cp = utf8_at((const unsigned char *)s + i, n - i, &l);
        if (cp < 0) return 0;
        if (format_char(cp) && !(allow_lines && (cp == '\n' || cp == '\t'))) return 0;
        i += (size_t)l;
    }
    return 1;
}

/* printable UTF-8, control, bidi and format characters as spaces, spaces collapsed, at most max bytes cut on a character */
static int clean_text(const char *in, char *out, size_t n, size_t max) {
    size_t o = 0;
    int space = 1;
    if (!out || n < 2) return -1;
    out[0] = 0;
    if (!in) return -1;
    size_t len = strnlen(in, 4096);
    for (size_t i = 0; i < len;) {
        int l = 1;
        long cp = utf8_at((const unsigned char *)in + i, len - i, &l);
        if (cp < 0) { i++; continue; }
        if (format_char(cp) || cp == ' ' || cp == 0xa0) {
            if (!space && o + 1 < n && o < max) { out[o++] = ' '; space = 1; }
            i += (size_t)l;
            continue;
        }
        if (o + (size_t)l >= n || o + (size_t)l > max) break;
        memcpy(out + o, in + i, (size_t)l);
        o += (size_t)l;
        space = 0;
        i += (size_t)l;
    }
    while (o && out[o - 1] == ' ') o--;
    out[o] = 0;
    return o ? 0 : -1;
}
int hands_clean_name(const char *in, char *out, size_t n) { return clean_text(in, out, n, HANDS_NAME_MAX); }
int hands_clean_message(const char *in, char *out, size_t n) { return clean_text(in, out, n, HANDS_TURN_MSG_MAX); }

/* Handoff2's steps: each line cleaned on its own (no control, bidi or format characters), empty ones dropped */
int hands_clean_steps(const char *in, char *out, size_t n) {
    if (!out || n < 2) return -1;
    out[0] = 0;
    if (!in) return -1;
    size_t len = strnlen(in, HANDS_TURN_TEXT_MAX + 1), o = 0;
    if (len > HANDS_TURN_TEXT_MAX) return -1;
    int lines = 0;
    for (size_t i = 0; i <= len;) {
        size_t e = i;
        while (e < len && in[e] != '\n') e++;
        char raw[HANDS_TURN_TEXT_MAX + 1], line[HANDS_TURN_LINE_MAX + 1];
        memcpy(raw, in + i, e - i);
        raw[e - i] = 0;
        if (!clean_text(raw, line, sizeof line, HANDS_TURN_LINE_MAX)) {
            if (++lines > HANDS_TURN_STEPS) { out[0] = 0; return -1; }
            size_t l = strlen(line);
            if (o + l + 2 > n || o + l + 1 > HANDS_TURN_TEXT_MAX) break;
            if (o) out[o++] = '\n';
            memcpy(out + o, line, l);
            o += l;
            out[o] = 0;
        }
        i = e + 1;
    }
    return o ? 0 : -1;
}

/* the picture's marker: a 4 px amber ring with a 1 px dark edge each side, so it shows on light and dark windows */
void hands_pic_ring(uint8_t *rgb, int w, int h, double cx, double cy, double r) {
    if (!rgb || w < 1 || h < 1 || !(r >= 2) || r > 4096) return;
    int x0 = (int)(cx - r - 4), x1 = (int)(cx + r + 4), y0 = (int)(cy - r - 4), y1 = (int)(cy + r + 4);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w - 1) x1 = w - 1;
    if (y1 > h - 1) y1 = h - 1;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            double dx = x + 0.5 - cx, dy = y + 0.5 - cy, d2 = dx * dx + dy * dy;
            double ri = r - 2, ro = r + 2;
            uint8_t *p = rgb + ((size_t)y * (size_t)w + (size_t)x) * 3;
            if (d2 >= ri * ri && d2 <= ro * ro) { p[0] = 0xff; p[1] = 0xb0; p[2] = 0x20; }
            else if ((d2 >= (ri - 1) * (ri - 1) && d2 < ri * ri) || (d2 > ro * ro && d2 <= (ro + 1) * (ro + 1))) { p[0] = 0x2b; p[1] = 0x21; p[2] = 0x10; }
        }
}

int hands_kind_of(const char *name) {
    if (!name) return HANDS_K_OTHER;
    char low[HANDS_NAME_MAX + 1];
    size_t i = 0;
    for (; name[i] && i < HANDS_NAME_MAX; i++) low[i] = (char)((name[i] >= 'A' && name[i] <= 'Z') ? name[i] + 32 : name[i]);
    low[i] = 0;
    /* the whole name, never a part of it (a name is a label; on a person's desktop it picks no ceiling: hands_hello_token) */
    if (!strcmp(low, "claude code") || !strcmp(low, "claude")) return HANDS_K_CLAUDE;
    if (!strcmp(low, "alma")) return HANDS_K_ALMA;
    return HANDS_K_OTHER;
}

int hands_ref_ok(const char *s) {
    if (!s) return 0;
    if (!s[0]) return 1;
    if (strncmp(s, "ref_", 4)) return 0;
    size_t d = 0;
    for (const char *p = s + 4; *p; p++, d++) if (*p < '0' || *p > '9') return 0;
    return d >= 1 && d <= 9;
}

int hands_id_ok(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > HANDS_ID_MAX) return 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("._:#@+-", c))) return 0;
    }
    return 1;
}

int hands_name_ok(const char *s) { return s && s[0] && hands_text_ok(s, strlen(s), HANDS_ID_MAX, 0); }

int hands_path_ok(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 2 || n >= HANDS_PATH_MAX || s[0] != '/' || !hands_text_ok(s, n, HANDS_PATH_MAX, 0)) return 0;
    for (const char *p = s; (p = strchr(p, '/')); p++) {
        if (!strncmp(p, "/../", 4) || !strcmp(p, "/..") || !strncmp(p, "/./", 3) || !strcmp(p, "/.") || !strncmp(p, "//", 2)) return 0;
    }
    return 1;
}

int hands_filter(const char *s) {
    if (!s || !s[0] || !strcmp(s, "all")) return 0;
    if (!strcmp(s, "interactive")) return 1;
    return -1;
}

int hands_shot_target(const char *s, uint32_t *display, char *win, size_t n) {
    *display = 0;
    if (win && n) win[0] = 0;
    if (!s) return HANDS_SHOT_NONE;
    if (!s[0] || !strcmp(s, "display")) return HANDS_SHOT_DISPLAY;
    if (!strcmp(s, "region")) return HANDS_SHOT_REGION;
    if (!strncmp(s, "display:", 8)) {
        const char *p = s + 8;
        unsigned long v = 0;
        int d = 0;
        for (; *p >= '0' && *p <= '9' && d < 10; p++, d++) v = v * 10 + (unsigned long)(*p - '0');
        if (!d || *p || v > 0xffffffffUL) return HANDS_SHOT_NONE;
        *display = (uint32_t)v;
        return HANDS_SHOT_DISPLAY;
    }
    if (!strncmp(s, "window:", 7) && hands_id_ok(s + 7) && win && strlen(s + 7) < n) {
        snprintf(win, n, "%s", s + 7);
        return HANDS_SHOT_WINDOW;
    }
    return HANDS_SHOT_NONE;
}

/* ---- key chords ---- */

static const struct { const char *name; int code; } KEYS[] = {
    { "enter", KEY_ENTER }, { "return", KEY_ENTER }, { "tab", KEY_TAB }, { "escape", KEY_ESC }, { "esc", KEY_ESC },
    { "backspace", KEY_BACKSPACE }, { "delete", KEY_DELETE }, { "del", KEY_DELETE }, { "insert", KEY_INSERT },
    { "home", KEY_HOME }, { "end", KEY_END }, { "pageup", KEY_PAGEUP }, { "page_up", KEY_PAGEUP }, { "prior", KEY_PAGEUP },
    { "pagedown", KEY_PAGEDOWN }, { "page_down", KEY_PAGEDOWN }, { "next", KEY_PAGEDOWN }, { "up", KEY_UP },
    { "down", KEY_DOWN }, { "left", KEY_LEFT }, { "right", KEY_RIGHT }, { "space", KEY_SPACE }, { "menu", KEY_COMPOSE },
    { "f1", KEY_F1 }, { "f2", KEY_F2 }, { "f3", KEY_F3 }, { "f4", KEY_F4 }, { "f5", KEY_F5 }, { "f6", KEY_F6 },
    { "f7", KEY_F7 }, { "f8", KEY_F8 }, { "f9", KEY_F9 }, { "f10", KEY_F10 }, { "f11", KEY_F11 }, { "f12", KEY_F12 },
    /* the numeric keypad (X keysym names, ws170 QA BUG-19): what a digit key types follows the keyboard's Num Lock */
    { "kp_0", KEY_KP0 }, { "kp_1", KEY_KP1 }, { "kp_2", KEY_KP2 }, { "kp_3", KEY_KP3 }, { "kp_4", KEY_KP4 },
    { "kp_5", KEY_KP5 }, { "kp_6", KEY_KP6 }, { "kp_7", KEY_KP7 }, { "kp_8", KEY_KP8 }, { "kp_9", KEY_KP9 },
    { "kp_add", KEY_KPPLUS }, { "kp_subtract", KEY_KPMINUS }, { "kp_multiply", KEY_KPASTERISK }, { "kp_divide", KEY_KPSLASH },
    { "kp_decimal", KEY_KPDOT }, { "kp_enter", KEY_KPENTER }, { "num_lock", KEY_NUMLOCK },
};
static const struct { const char *name; unsigned mod; } MODS[] = {
    { "ctrl", HANDS_M_CTRL }, { "control", HANDS_M_CTRL }, { "alt", HANDS_M_ALT }, { "option", HANDS_M_ALT },
    { "shift", HANDS_M_SHIFT }, { "super", HANDS_M_SUPER }, { "meta", HANDS_M_SUPER }, { "cmd", HANDS_M_SUPER },
    { "win", HANDS_M_SUPER },
};

int hands_chord(const char *s, HandsChord *c) {
    memset(c, 0, sizeof *c);
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > 64 || !hands_text_ok(s, n, 64, 0)) return -1;
    if (s[0] == '+' || (s[n - 1] == '+' && !(n >= 2 && s[n - 2] == '+'))) return -1;
    char buf[65];
    memcpy(buf, s, n + 1);
    int have_key = 0;
    unsigned lone_mod = 0;
    char *save = NULL;
    /* "+" alone is the plus key: "ctrl++" */
    for (char *part = strtok_r(buf, "+", &save); part; part = strtok_r(NULL, "+", &save)) {
        if (have_key) return -1;                        /* the key comes last */
        int found = 0;
        for (size_t i = 0; i < sizeof MODS / sizeof MODS[0]; i++)
            if (!strcasecmp(part, MODS[i].name)) {
                if (c->mods & MODS[i].mod) return -1;
                c->mods |= MODS[i].mod;
                lone_mod = MODS[i].mod;
                found = 1;
            }
        if (found) continue;
        lone_mod = 0;
        for (size_t i = 0; i < sizeof KEYS / sizeof KEYS[0] && !found; i++)
            if (!strcasecmp(part, KEYS[i].name)) { c->code = KEYS[i].code; found = 1; }
        if (!found) {
            int l = 0;
            long cp = utf8_at((const unsigned char *)part, strlen(part), &l);
            if (cp <= ' ' || (size_t)l != strlen(part) || format_char(cp)) return -1;
            if (cp >= 'A' && cp <= 'Z') { part[0] = (char)(cp + 32); if (!c->mods) c->mods |= HANDS_M_SHIFT; }
            memcpy(c->ch, part, (size_t)l);
            c->ch[l] = 0;
        }
        have_key = 1;
    }
    if (n && s[n - 1] == '+' && n >= 2 && s[n - 2] == '+' && !have_key) { strcpy(c->ch, "+"); have_key = 1; }
    if (!have_key) {
        /* a modifier alone ("super", "shift"): pressed and released as a key of its own */
        if (!lone_mod || (c->mods & (c->mods - 1))) return -1;
        c->code = lone_mod == HANDS_M_CTRL ? KEY_LEFTCTRL : lone_mod == HANDS_M_ALT ? KEY_LEFTALT : lone_mod == HANDS_M_SHIFT ? KEY_LEFTSHIFT : KEY_LEFTMETA;
        c->mods = 0;
    }
    /* the physical keyboard's own chords: ending the session, a text console, the panic key, Lord Flow's rescue */
    unsigned ca = HANDS_M_CTRL | HANDS_M_ALT;
    if ((c->mods & ca) == ca) {
        if (c->code == KEY_BACKSPACE || c->code == KEY_ESC || c->code == KEY_DELETE) return -1;
        if (c->code >= KEY_F1 && c->code <= KEY_F10) return -1;
        if (c->code == KEY_F11 || c->code == KEY_F12) return -1;
    }
    return 0;
}

int hands_chords(const char *s, HandsChord *c, int max, int *n) {
    *n = 0;
    size_t len = s ? strlen(s) : 0;
    if (len < 1 || len > 256) return -1;
    char buf[257];
    memcpy(buf, s, len + 1);
    char *save = NULL;
    for (char *w = strtok_r(buf, " ", &save); w; w = strtok_r(NULL, " ", &save)) {
        if (*n >= max || hands_chord(w, &c[*n])) return -1;
        (*n)++;
    }
    return *n ? 0 : -1;
}

/* ---- the security-state natives an agent's input never sets off (js.c prof_call) ----
 * the vault's requests (vault.request: reveal, copy, edit…), the keyring, filling a password into a terminal, the
 * firewall's changes, permissions, administrator actions (admin.request), Sentinela's
 * blocklist, theme trust and removal, signing keys, screen-sharing answers, Hands' own switch, power, a screen capture or
 * recording (Screenshots: unredacted, unlike Hands' own Screenshot), starting a camera, a photo, a recording of the
 * microphone; lord.clipboard.get
 * answers "" while the clipboard holds a secret. A name ending in "." covers its whole namespace.
 * lord.hands.cursor and lord.hands.motion are not on it: a shell that re-mounts while the agent owns the input (a theme
 * switch the agent clicked) registers its cursor again and re-sends the person's motion. The cursor's nodes are checked
 * natively (handscur.c: a child of the root at HANDSCUR_Z that takes no clicks, ids and serials), and motion refuses
 * only a change under the agent's input (hands_motion_allowed, js_hands.c). */
int hands_native_guard(const char *name) {
    static const char *const refuse[] = {
        "vault.request", "vault.fidoAttach", "vault.promptDone", "keyring.request", "admin.request", "term.fill", "term.saveSecret", "term.dropSecret", "perms.set",
        "fw.setList", "fw.addList", "fw.removeList", "fw.setAppRule", "fw.setTrusted", "fw.setRestricted", "fw.setMode",
        "fw.addRule", "fw.removeRule", "fw.updateRule", "sentinela.block", "sentinela.unblock",
        "themes.trust", "themes.remove",
        /* (0.8.9.6.3) installing a community style from the catalog: the person's own press of Install or Update */
        "themes.installFromCatalog", "sign.share", "sign.restore", "share.answer", "hands.serve", "hands.answer",
        /* Handoff's "Done, continue": the person hands the turn back, never the agent */
        "hands.resume",
        /* lending a window to the agent and giving it more time (docs/HANDS.md "Preparing a window"): the person's only;
         * taking it back (hands.revoke) is never refused */
        "hands.grant", "hands.renew",
        /* (step 3) asking for a change of the persistent grant (on, off, a level): the person's only, and then confirmed
         * with their password on the login screen; forgetting a change that waits (hands.confirmCancel) is never refused */
        "hands.confirm", "hands.confirmPassword",
        /* a secret field (secret/secfield.h) takes the keyboard for itself: opening one is the person's own doing */
        "secret.open", "secret.paste", "secret.fill", "secret.keep", "secret.store", "secret.keepSave", "secret.keepSaved",
        /* the handle variants of requests that were already the person's only (admin.request, vault.request): the
         * password comes from a secret field instead of a string (docs/TEXT-INPUT-SECRET.md) */
        "users.setPassword", "users.create", "vault.unlockLogin",
        /* (stage 1) more of them: the login screen's sign-in, root's password (admin-rescue, ssh-root*), the TURN password,
         * the installer's account, a machine's recovery key, sudo's password in Terminal's Files mode */
        "greeter.login", "users.rescue", "sshroot.", "remote.setIce", "install.start", "vm.keyEnterSecret", "sftp.openRoot",
        /* (stage 3) the network's requests and a share's mount, built in C: admin.request's own, by another name */
        "net.wifiConnect", "net.vpnSave", "net.vpnCredentials", "lan.mount",
        /* (GitHub #528) folder sharing: what this computer offers to the network, and its passwords (fileshare-* requests
         * are admin.request's, refused above and on no allowlist) */
        "fileshare.",
        /* (step 3) taking the hold off after a Stop ("Turn back on"): the person's only, or Stop would be the agent's to undo */
        "hands.unhold",
        /* (S7, 2026-12-07) sharing files with an Android app: the person's own, never an agent's or Alma's ('never') */
        "android.share", "android.shareTargets",
        /* (decision B, 2026-12-08) Android's App info and LordOS's settings into Android change Android's settings: the
         * person's own ('never' for agents and Alma); launching an app stays the launcher's (Hands rules) */
        "android.info", "android.applySettings", "android.gamepads",
        /* (2026-12-25, docs/ANDROID-ADB.md) debugging Android with adb: a way around Hands' question for each app, its
         * Stop and its log, so never an agent's to turn on; the password is the person's too */
        "android.adbOn", "android.adbOff",
        /* (2026-12-08) the Store's Android section: installing, updating or removing an app and turning a repository
         * on or off are the person's own press (install and remove also need a real key or click, js_androidstore.c) */
        "android.store.install", "android.store.remove", "android.store.setRepo", "android.store.microg",
        /* (levels) the answer to an approval and the action log: the person's only. (The ceilings are the grant's since
         * step 3: there is no native that sets them.) */
        "hands.approve", "hands.approveApp", "hands.androidForget", "hands.log",
        /* (2026-12-03, "Alma as a Hands client") Alma's order, its steps and the person's answer to a card: the desktop's
         * own doing for the person, never set off by an agent's input */
        "hands.almaAsk", "hands.almaStep", "hands.almaApprove",
        /* (2026-12-03) the audit trail: reading it, its settings (recording typed text, retention), clearing it and
         * noting an export are the person's only; no agent reads, filters, exports or erases its own trail */
        "hands.auditRead", "hands.auditInfo", "hands.auditSet", "hands.auditClear", "hands.auditExported", "hands.auditSentence",
        /* (0.8.9.6.3) the banner's eye: hiding the agent's idle cursor is the person's choice, never the agent's */
        "hands.hideCursor",
        /* (security review of handoff v2) emptying the Trash and deleting from it for good: the person's own, whatever
         * path the agent's input took (Files' Trash and its skin, the Dock's Trash menu, the Cleaner) */
        "fs.emptyTrash", "fs.removeFromTrash", "fs.emptyTrashAsync", "fs.removeFromTrashAsync", "clean.emptyTrash",
        "session.power",
        /* (security scan 0.8.9.6.2, F1) a capture or a recording of the whole screen: Hands' own Screenshot is the agent's,
         * with the system band, handsDeny nodes and what is outside its allowlist painted black */
        "media.screenshot", "media.screenRecord",
        /* (F3) Mail's accounts file in the shell's own process: trusted certificates, servers, accounts (the isolated
         * Mail's "save" is refused in the broker, brokermail.c brokermail_cfg_guarded) */
        "mail.saveConfig",
        /* (F4) Settings → Cloud: adding an account (and answering its questions) or signing in (beginSignIn,
         * openSignInPage: the browser's sign-in and the token it brings), removing one with its pending uploads, turning one
         * on or off, emptying the provider's trash for good, a public link (it publishes files outside the machine), and
         * deleting in a mount (cloud.delete unlinks on the server: not the Trash, nothing to put back) */
        "cloud.add", "cloud.answer", "cloud.beginSignIn", "cloud.openSignInPage", "cloud.remove", "cloud.setEnabled",
        "cloud.emptyTrash", "cloud.link", "cloud.delete",
        /* (#265) an encrypted folder: its key made or typed, its recovery kit written, the folder made */
        "cloud.cryptDraft", "cloud.exportKit", "cloud.addCrypt",
        /* (#265 phase 2) a recovery kit read back, the folder it opens, the kit file deleted */
        "cloud.kitRead", "cloud.importCrypt", "cloud.deleteKit",
        /* (0.8.9.6.3) the folders a Flatpak app may change (fpfolders.h): the person's own answers, never an agent's */
        "flatpak.allowFolder", "flatpak.revokeFolder", "flatpak.folderFileOnly",
        /* (security scan 0.8.9.6.3, F1) a web app's camera, microphone, screen and location permission and the identity it
         * shows sites: the person's own choice in Settings > Web apps, whatever path the agent's input took */
        "webapps.setPermission", "webapps.setUserAgent",
        /* (0.8.10, #292) whether a machine may write into its transfer folder (vm/xferwrite.h): the person's answer */
        "vm.setTransferWrite",
        /* (maintainer, 2026-12-04) the camera and the microphone are the person's at every level, `full` included: no
         * agent's input starts a camera (the Camera, LordOS Studio's camera and its live preview), takes a photo or
         * starts a recording of the microphone, whatever window or path it took. The Camera, LordOS Studio and the
         * Voice Recorder are also handsDeny 'never' (sdk/handsdeny.js CAPTURE_APPS). Starting a video
         * (media.cameraRecord with a file) is refused in the native itself (ui/js_media.c), since the same call with
         * no file ends one and ending is never refused; so is Dictation (voice.dictateStart, ui/js_voice.c). Closing a
         * source and stopping a recording (media.close, media.stop, studio.endPreview) are never refused */
        "media.camera", "media.photo", "media.audioRecord", "studio.preview",
        /* a web app's question for the camera, the microphone, the screen, the location or notifications: the answer is
         * the person's (the question is drawn in the system band, which no agent reaches; this is the native under it,
         * as perms.set and share.answer are for theirs) */
        "webapps.answer",
        /* (2026-12-23) safes: making one, opening and closing it, how it opens, its recovery key and when it closes by itself are
         * the person's alone, as Passwords is; info reads a safe's header. list and publish say nothing a listing of /media
         * doesn't, and cancel stops what is going on: a rescue keeps what had come out (deleting it is safe.cancelRescue, the person's). The other
         * thing cancel says, that a new recovery key is written down, isn't an agent's to say: ui/js_safe.c leaves the key where it is then, and refuses these again */
        "safe.info", "safe.create", "safe.open", "safe.close", "safe.addWay", "safe.removeWay", "safe.newRecovery", "safe.setClosing", "safe.shrink", "safe.rescue", "safe.cancelRescue", "safe.dropRescued", "safe.keepRescued",
        "safe.ask",
        /* (2026-12-29) encrypted backups: opening them, how they open, their recovery key and joining another computer's are the person's alone (AGENTS.md U4).
         * What only closes or stops, and what tells how a question goes, isn't refused */
        "backup.keysAsk", "backup.keysNoted", "backup.keysLook",
    };
    if (!name) return HANDS_G_NONE;
    if (!strcmp(name, "clipboard.get")) return HANDS_G_CLIP;
    for (size_t i = 0; i < sizeof refuse / sizeof refuse[0]; i++) {
        size_t l = strlen(refuse[i]);
        if (refuse[i][l - 1] == '.' ? !strncmp(name, refuse[i], l) : !strcmp(name, refuse[i])) return HANDS_G_REFUSE;
    }
    return HANDS_G_NONE;
}

/* ---- the administrator actions an agent's input may set off (docs/HANDS.md "Catalog wallpapers") ----
 * Maintainer-approved 2026-11-26 (AGENTS.md): lord.admin.request stays refused to an agent's input except for the closed
 * catalog actions below, with their exact argument shapes. They name an entry of a catalog in the package that root
 * reads (server/src/hw/wallpaper_admin.c, studio_bg_admin.c), never a URL or a path, and root keeps a file only at the
 * catalog's size and SHA-256. A person's own picture (wallpaper-image, wallpaper-login-image), Studio's removal and every
 * other action stay refused. Anything that doesn't parse is refused (fail closed). */
/* (0.8.9.6.2, FIX-1 of the QA, maintainer-approved 2026-11-26, AGENTS.md) the Machines catalog's image downloads too:
 * vm-image-list "<id> <arch>[ <list name>]", vm-image-get "<id> <arch> <file> <hash>" and vm-image-cancel "". Each names
 * an entry of the signed catalog in the package (assets/machines/systems.json) that root reads; root fetches only that
 * entry's maker's list, checks its OpenPGP signature with the keys the entry pins, downloads only a file that list
 * names with exactly that hash and keeps it only with it (server/src/vm/vmimage_admin.c). Never a URL or a path from JS:
 * vm-image-get-user (an address the person typed) and vm-image-remove stay refused. */
static const char *const ADMIN_OK[] = { "wallpaper-get", "wallpaper-remove", "wallpaper-login", "studio-bg-get",
                                        "vm-image-list", "vm-image-get", "vm-image-cancel" };
enum { ADMIN_VM_LIST = 4, ADMIN_VM_GET = 5, ADMIN_VM_CANCEL = 6 };
enum { ADMIN_OK_N = (int)(sizeof ADMIN_OK / sizeof ADMIN_OK[0]) };

static int id_char(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; }
/* a catalog id: [a-z0-9][a-z0-9-]{0,63} */
static int cat_id(const char *s, size_t n) {
    if (n < 1 || n > 64 || s[0] == '-') return 0;
    for (size_t i = 0; i < n; i++) if (!id_char(s[i])) return 0;
    return 1;
}
/* a variant name ("1080.hevc", "2160.jpeg", "full"): [a-z0-9][a-z0-9.]{0,15} */
static int cat_variant(const char *s, size_t n) {
    if (n < 1 || n > 16 || s[0] == '.') return 0;
    for (size_t i = 0; i < n; i++) if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '.')) return 0;
    return 1;
}
/* "<id> <variant>": one space, nothing else */
static int id_variant(const char *s, size_t n) {
    const char *sp = memchr(s, ' ', n);
    if (!sp) return 0;
    size_t a = (size_t)(sp - s);
    return cat_id(s, a) && cat_variant(sp + 1, n - a - 1);
}

/* a catalog entry's id as root takes it: [a-z0-9-]{1,32}, not starting with '-' */
static int vm_id(const char *s, size_t n) { return n <= 32 && cat_id(s, n); }
static int vm_arch(const char *s, size_t n) { return (n == 5 && !memcmp(s, "amd64", 5)) || (n == 5 && !memcmp(s, "arm64", 5)); }
/* a file name of a maker's list or release listing: [A-Za-z0-9._+~-]{1,128}, not starting with '.' or '-', no ".." */
static int vm_file(const char *s, size_t n) {
    if (n < 1 || n > 128 || s[0] == '.' || s[0] == '-') return 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '+' ||
              c == '~' || c == '-')) return 0;
        if (c == '.' && i + 1 < n && s[i + 1] == '.') return 0;
    }
    return 1;
}
/* a SHA-256 or SHA-512 in hex (Whonix's lists are SHA-512) */
static int vm_hash(const char *s, size_t n) {
    if (n != 64 && n != 128) return 0;
    for (size_t i = 0; i < n; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f') || (s[i] >= 'A' && s[i] <= 'F'))) return 0;
    return 1;
}
/* exactly k words of arg split by single spaces (no leading, trailing or double space): their starts and lengths */
static int vm_words(const char *arg, size_t len, const char **w, size_t *wl, int k) {
    int n = 0;
    size_t i = 0;
    while (i < len) {
        if (n == k) return -1;
        size_t j = i;
        while (j < len && arg[j] != ' ') j++;
        if (j == i) return -1;
        w[n] = arg + i;
        wl[n++] = j - i;
        if (j == len) break;
        i = j + 1;
        if (i == len) return -1;                    /* a trailing space */
    }
    return n;
}
static int vm_admin_allowed(int w, const char *arg, size_t len) {
    const char *f[4];
    size_t fl[4];
    if (w == ADMIN_VM_CANCEL) return len == 0;
    int n = vm_words(arg, len, f, fl, 4);
    if (n < 2 || !vm_id(f[0], fl[0]) || !vm_arch(f[1], fl[1])) return 0;
    if (w == ADMIN_VM_LIST) return n == 2 || (n == 3 && vm_file(f[2], fl[2]));
    return n == 4 && vm_file(f[2], fl[2]) && vm_hash(f[3], fl[3]);    /* ADMIN_VM_GET */
}

int hands_admin_word(const char *action) {
    for (int i = 0; action && i < ADMIN_OK_N; i++) if (!strcmp(action, ADMIN_OK[i])) return i;
    return -1;
}

int hands_admin_allowed(const char *action, const char *arg, size_t len) {
    int w = hands_admin_word(action);
    if (w < 0 || !arg || strlen(arg) != len) return 0;
    if (w >= ADMIN_VM_LIST) return len <= 320 && vm_admin_allowed(w, arg, len);
    if (len > 128) return 0;
    if (w == 2) {                                           /* wallpaper-login */
        if (len == 7 && !memcmp(arg, "default", 7)) return 1;
        if (len > 6 && !memcmp(arg, "still ", 6)) {
            size_t at = len > 10 && !memcmp(arg + 6, "cat:", 4) ? 10 : 6;
            return cat_id(arg + at, len - at);
        }
    }
    return id_variant(arg, len);
}

static int action_shape(const char *a) {
    size_t l = a ? strlen(a) : 0;
    if (l < 1 || l > 40) return 0;
    for (size_t i = 0; i < l; i++) if (!((a[i] >= 'a' && a[i] <= 'z') || (a[i] >= '0' && a[i] <= '9') || a[i] == '-')) return 0;
    return 1;
}
size_t hands_admin_line(char *out, size_t n, int kind, const char *action, int ok, int origin) {
    if (!out || !n) return 0;
    const char *o = origin >= HANDS_ORIGIN_AGENT ? "agent" : origin == HANDS_ORIGIN_SHELL ? "shell" : "callback";
    int k = ok ? snprintf(out, n, "hands: %s admin %s ok", hands_kind_word(kind), action_shape(action) ? action : "other")
               : snprintf(out, n, "hands: %s admin %s refused (%s)", hands_kind_word(kind), action_shape(action) ? action : "other", o);
    return k < 0 ? 0 : (size_t)k < n ? (size_t)k : n - 1;
}

/* ---- rate ---- */

int hands_rate_take(HandsBucket *b, double now, double per_s, double burst) {
    if (!b->init) { b->init = 1; b->tokens = burst; b->last = now; }
    if (now > b->last) { b->tokens += (now - b->last) * per_s / 1000.0; b->last = now; }
    if (b->tokens > burst) b->tokens = burst;
    if (b->tokens < 1) return 0;
    b->tokens -= 1;
    return 1;
}

static const char *result_word(int r) {
    switch (r) {
    case HANDS_OK: return "ok";
    case HANDS_E_OFF: return "off";
    case HANDS_E_ASKING: return "asking";
    case HANDS_E_DENIED: return "denied";
    case HANDS_E_STOPPED: return "stopped";
    case HANDS_E_ACTIVE: return "user-active";
    case HANDS_E_REFUSED: return "refused";
    case HANDS_E_RATE: return "rate-limited";
    case HANDS_E_NOTFOUND: return "not-found";
    case HANDS_E_ARGS: return "bad-arguments";
    case HANDS_E_BUSY: return "busy";
    case HANDS_E_TURN: return "persons-turn";
    default: return "failed";
    }
}

const char *hands_refusal_kind(int rc, int why) {
    if (rc == HANDS_OK) return "";
    if (rc != HANDS_E_REFUSED) return result_word(rc);
    switch (why) {
    case HANDS_WHY_POLICY: case HANDS_WHY_DROID_APP: case HANDS_WHY_DROID_BLIND: return "policy";
    case HANDS_WHY_APPROVAL: return "approval";
    /* the places and things that are the person's own: hand the turn over (some of them only `full` opens, some nothing) */
    case HANDS_WHY_SYSTEM: case HANDS_WHY_PROTECTED: case HANDS_WHY_PASSWORD: case HANDS_WHY_DENIED_NODE: case HANDS_WHY_PROMPT:
    case HANDS_WHY_LOCKED: case HANDS_WHY_DIALOG: case HANDS_WHY_SENSITIVE_CLIP: case HANDS_WHY_FINAL: case HANDS_WHY_GRANT_KEY:
    case HANDS_WHY_NEVER: case HANDS_WHY_DROID_OVER:
    case HANDS_WHY_ANDROID_OFF:             /* starting or waking Android is the person's step: hand off */
        return "person-only";
    default: return why > 0 && why < HANDS_WHY_COUNT ? hands_why_word(why) : "refused";
    }
}

/* never a tab's, a menu item's or a link's: those are often a file's, a folder's or a page's name */
static const char *const LOG_ROLES[] = { "button", "checkbox", "switch", "radio", "textfield", "textarea", "combobox", "slider" };
int hands_log_role_named(const char *role) {
    for (size_t i = 0; role && i < sizeof LOG_ROLES / sizeof LOG_ROLES[0]; i++) if (!strcmp(role, LOG_ROLES[i])) return 1;
    return 0;
}
static int word_ok(const char *s, size_t max) {
    size_t n = s ? strlen(s) : 0;
    if (!n || n > max) return 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == ':' || c == '#' || c == '@' || c == '+' || c == '-')) return 0;
    }
    return 1;
}
size_t hands_act_line(char *out, size_t n, const HandsAct *a) {
    if (!out || !n) return 0;
    out[0] = 0;
    if (!a) return 0;
    size_t k = 0;
#define ADD(...) do { int w_ = snprintf(out + k, n - k, __VA_ARGS__); if (w_ < 0 || (size_t)w_ >= n - k) { k = n - 1; out[k] = 0; return k; } k += (size_t)w_; } while (0)
    ADD("%s %s %s", hands_kind_word(a->kind), hands_level_word(a->level), hands_call_word(a->call));
    if (a->call == HANDS_C_POINTER && a->action > 0 && a->action < HANDS_P_COUNT) ADD(" %s", hands_pointer_word(a->action));
    ADD(" %s", hands_risk_word(a->risk));
    if (word_ok(a->app, HANDS_ID_MAX)) ADD(" app=%s", a->app);
    if (word_ok(a->role, sizeof a->role - 1)) {
        ADD(" %s", a->role);
        if (hands_log_role_named(a->role) && a->name[0]) {
            /* the name: one line, no quotes, backslashes or controls, cut at a character */
            char nm[HANDS_LOG_NAME_MAX + 1];
            if (!clean_text(a->name, nm, sizeof nm, HANDS_LOG_NAME_MAX)) {
                for (char *c = nm; *c; c++) if (*c == '"' || *c == '\\') *c = '\'';
                ADD(" \"%s\"", nm);
            }
        }
    }
    if (a->target & HANDS_TR_TERMINAL) ADD(" terminal");
    if (a->target & HANDS_TR_FINAL) ADD(" final");
    if (a->target & HANDS_TR_PERSON) ADD(" person-only");
    if (a->target & HANDS_TR_ANDROID) ADD(" android");
    if (a->approved) ADD(" approved");
    ADD(" %s", result_word(a->rc));
    if (a->rc == HANDS_E_REFUSED) ADD(" %s %s", hands_why_word(a->why), hands_refusal_kind(a->rc, a->why));
#undef ADD
    return k;
}

size_t hands_log_line(char *out, size_t n, int kind, int call, int action, int result, int why) {
    if (!out || !n) return 0;
    int k = snprintf(out, n, "hands: %s %s%s%s %s%s%s", hands_kind_word(kind), hands_call_word(call),
                     call == HANDS_C_POINTER && action > 0 ? " " : "", call == HANDS_C_POINTER ? hands_pointer_word(action) : "",
                     result_word(result), result == HANDS_E_REFUSED ? " " : "", result == HANDS_E_REFUSED ? hands_why_word(why) : "");
    return k < 0 ? 0 : (size_t)k < n ? (size_t)k : n - 1;
}

const char *hands_result_word(int rc) { return result_word(rc); }

const char *hands_err_name(int rc) {
    switch (rc) {
    case HANDS_E_OFF: return HANDS_ERR_OFF;
    case HANDS_E_ASKING: return HANDS_ERR_ASKING;
    case HANDS_E_DENIED: return HANDS_ERR_DENIED;
    case HANDS_E_STOPPED: return HANDS_ERR_STOPPED;
    case HANDS_E_ACTIVE: return HANDS_ERR_ACTIVE;
    case HANDS_E_REFUSED: return HANDS_ERR_REFUSED;
    case HANDS_E_RATE: return HANDS_ERR_RATE;
    case HANDS_E_NOTFOUND: return HANDS_ERR_NOTFOUND;
    case HANDS_E_ARGS: return HANDS_ERR_ARGS;
    case HANDS_E_BUSY: return HANDS_ERR_BUSY;
    case HANDS_E_TURN: return HANDS_ERR_TURN;
    default: return HANDS_ERR_FAILED;
    }
}

/* what a failed call tells the agent (lordos-mcp says it; the audit trail's reader shows it): LordOS's own words */
const char *hands_error_text(const char *error, const char *word, char *buf, size_t n) {
    const char *e = error ? error : "";
    const char *w = word && hands_id_ok(word) ? word : "";
    if (!strcmp(e, HANDS_ERR_OFF)) snprintf(buf, n, "Hands is off. Ask the person to turn on Settings > AI > Hands for this session, then try again.");
    else if (!strcmp(e, HANDS_ERR_ASKING)) snprintf(buf, n, "Waiting for the person to answer LordOS's prompt (This session / Deny) on their screen. Try again in a moment.");
    else if (!strcmp(e, HANDS_ERR_DENIED)) snprintf(buf, n, "The person denied access to this computer. Do not retry; ask them.");
    else if (!strcmp(e, HANDS_ERR_STOPPED)) snprintf(buf, n, "The person stopped the agent (Stop or Ctrl+Alt+Esc): Hands is paused. Do not retry; ask them what to do. Only they resume it: Resume on the notice at the top of their screen, or Settings > AI > Hands.");
    else if (!strcmp(e, HANDS_ERR_ACTIVE)) snprintf(buf, n, "user is active: the person is using the computer right now. Wait a few seconds and try again.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "protected-dialog"))
        snprintf(buf, n, "Refused (protected-dialog): a protected dialog is open; only the person answers it. Ask them.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "final-action"))
        snprintf(buf, n, "Refused (final-action): this control does the final step (it is marked final); only the person presses it. Prepare everything else, then call handoff with point_ref on it.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "grant-key"))
        snprintf(buf, n, "Refused (grant-key): in a lent window Enter and shortcuts are the person's (they submit or apply). Type, Tab and click fields only; hand off for the final step.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "not-grantable"))
        snprintf(buf, n, "Refused (not-grantable): that window can't be lent to an agent. Hand off without grant and tell the person what to do.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "grant-ended"))
        snprintf(buf, n, "Refused (grant-ended): the lent window changed (another page), closed or its time ran out during your action, so it stopped there and the window is no longer lent. Take a screenshot, then call handoff with grant: true if you still need it.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "policy"))
        snprintf(buf, n, "Refused (policy): the level the person gave you doesn't allow this. Do not retry and do not look for another way to do it; tell the person what you needed (they set each agent's level in Settings > AI > Hands). One exception you may act on: at the level that asks the person, a terminal, a Linux app (except a web browser) or a virtual machine takes only typed text or keys that fit the prompt whole (one line of at most 160 bytes) - never a paste (keys, middle click, menu or a drag dropped there), a click on a terminal's menus, tabs or settings, or set_value there; type the text in short lines instead.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "approval"))
        snprintf(buf, n, "Refused (approval): LordOS asked the person to approve this action and the answer was not yes (they said no, or didn't answer in time). Nothing was done. Do not repeat it unless the person asks you to.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "person-only"))
        snprintf(buf, n, "Refused (person-only): this place is the person's own at every level (Passwords, Settings > AI > Hands, a permission or password prompt; in the Store, installing, updating and removing an app, Android apps included, is only the person's to press). Nothing was done. Call handoff and tell the person which app and which button (Install, Update or Remove) are theirs to press, or what to do there.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "android-off"))
        snprintf(buf, n, "Refused (android-off): Android is stopped or paused, and starting or waking it is the person's (LordOS never runs that for an agent). Nothing was opened. Call handoff and ask the person to open this app once from the launcher or the Dock; when its window is there, go on.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "android-not-allowed"))
        snprintf(buf, n, "Refused (android-not-allowed): the person hasn't let you use this Android app: \"Use Android apps\" is off for your kind of agent (Settings > AI > Hands, only they turn it on, with their password), or they answered \"Not now\" for this app. Nothing was done. Do not retry; tell them what you needed there, or call handoff.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "android-changed"))
        snprintf(buf, n, "Refused (android-changed): the person said yes, but that Android window no longer shows what they were asked about, so nothing was done. Take a screenshot, and if the step is still right do it again: they are asked again.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "android-unverified"))
        snprintf(buf, n, "Refused (android-unverified): LordOS can't tell which app draws what is in that Android window now, so no agent may act there, at any level. If it was moving, take a screenshot and try once more. If it says so again, this Android version doesn't tell LordOS: nobody can turn it on. Nothing was done. Tell the person, or call handoff.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "android-other-screen"))
        snprintf(buf, n, "Refused (android-other-screen): another app's screen is in that Android window now: a permission question, the installer, a share sheet or a keyboard. It is the person's alone, at every level. Nothing was done. Ask them to answer or close it, or call handoff.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "android-behind"))
        snprintf(buf, n, "Refused (android-behind): that Android window isn't the one in front, and Android could give the click to another app. Nothing was pressed. Bring it to the front first (open_app with its name), take a screenshot, then try again.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "outside-window"))
        snprintf(buf, n, "Refused (outside-window): the place isn't in the same window (a handoff's marker outside its window, or a drag that starts or ends outside the Android app: nothing is dropped into Android or out of it by an agent). Nothing was done.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "stale-ref"))
        snprintf(buf, n, "Refused (stale-ref): that control is gone or changed since you read the window. Nothing was pressed. Read the window again for fresh refs.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "obscured"))
        snprintf(buf, n, "Refused (obscured): something covers that control (a sheet, a menu, another window). Nothing was pressed. Read the window again and deal with what is on top first.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "app-settling"))
        snprintf(buf, n, "Refused (app-settling): the app or its window isn't settled yet (it hasn't finished taking your last action, or the window is there but not drawn yet). Nothing was done. Wait a moment and try again.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "not-editable"))
        snprintf(buf, n, "Refused (not-editable): this control has no value an agent can set this way (it isn't a field, a switch, a list or a slider, the value doesn't fit it, or it is busy). Nothing was changed. Click it instead, or read the window again.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "hidden-from-agent"))
        snprintf(buf, n, "Refused (hidden-from-agent): a person-only surface. Call handoff (with grant: true if you need to prepare that window; for a person-only app or Settings page you can't open, with app: and grant: true, so the person's press opens it and lends it to you) instead of giving up.");
    else if (!strcmp(e, HANDS_ERR_REFUSED)) snprintf(buf, n, "Refused (%s): LordOS never lets an agent reach that place or field.", w[0] ? w : "refused");
    else if (!strcmp(e, HANDS_ERR_RATE)) snprintf(buf, n, "Too many actions: slow down and try again in a second.");
    else if (!strcmp(e, HANDS_ERR_NOTFOUND)) snprintf(buf, n, "Not found: the window or ref is gone. Read the window again for fresh refs.");
    else if (!strcmp(e, HANDS_ERR_ACCESS)) snprintf(buf, n, "Access denied: LordOS serves only programs of the person's own account.");
    else if (!strcmp(e, HANDS_ERR_ARGS)) snprintf(buf, n, "Invalid arguments.");
    else if (!strcmp(e, HANDS_ERR_TURN)) snprintf(buf, n, "It is the person's turn (handoff): wait until it ends; nothing can be read or done meanwhile.");
    else if (!strcmp(e, HANDS_ERR_BUSY)) snprintf(buf, n, "Busy: another agent's action is in progress, or too many agents are connected. Try again in a moment.");
    else if (!strcmp(e, "org.freedesktop.DBus.Error.ServiceUnknown") || !strcmp(e, "org.freedesktop.DBus.Error.NameHasNoOwner") ||
             !strcmp(e, "org.freedesktop.DBus.Error.UnknownObject") || !strcmp(e, "org.freedesktop.DBus.Error.UnknownMethod"))
        snprintf(buf, n, "No LordOS session answers on this bus (is this LordOS, and is the desktop running?).");
    else snprintf(buf, n, "The action failed.");
    return buf;
}


/* ---- the audit trail's record (hands.h) ---- */

typedef struct { char *p; size_t n, k; int over; } Rj;
static void rj_raw(Rj *j, const char *s) {
    size_t l = strlen(s);
    if (j->over || j->k + l + 1 > j->n) { j->over = 1; return; }
    memcpy(j->p + j->k, s, l);
    j->k += l;
    j->p[j->k] = 0;
}
/* a JSON string: " and \ escaped, a line break and a tab as \n and \t, any other control byte dropped */
static void rj_str(Rj *j, const char *s) {
    rj_raw(j, "\"");
    for (const unsigned char *c = (const unsigned char *)(s ? s : ""); *c && !j->over; c++) {
        char e[3] = { 0, 0, 0 };
        if (*c == '"' || *c == '\\') { e[0] = '\\'; e[1] = (char)*c; }
        else if (*c == '\n') { e[0] = '\\'; e[1] = 'n'; }
        else if (*c == '\t') { e[0] = '\\'; e[1] = 't'; }
        else if (*c < 0x20 || *c == 0x7f) continue;
        else e[0] = (char)*c;
        rj_raw(j, e);
    }
    rj_raw(j, "\"");
}
static void rj_key(Rj *j, const char *key) {
    if (j->k) rj_raw(j, ",");
    rj_raw(j, "\"");
    rj_raw(j, key);
    rj_raw(j, "\":");
}
static void rj_ks(Rj *j, const char *key, const char *v) { rj_key(j, key); rj_str(j, v); }
static void rj_kn(Rj *j, const char *key, double v) {
    char t[40];
    if (v != v || v > 1e15 || v < -1e15) v = 0;
    snprintf(t, sizeof t, "%.0f", v);
    rj_key(j, key);
    rj_raw(j, t);
}
/* a text of someone else's as one clean line of at most max bytes (clean_text: no control, bidi or format character) */
static void rj_kclean(Rj *j, const char *key, const char *v, size_t max) {
    char b[HANDS_WHY_TEXT_MAX + 1];
    if (!v || !v[0] || clean_text(v, b, sizeof b, max < sizeof b - 1 ? max : sizeof b - 1)) return;
    rj_ks(j, key, b);
}
static const char *const IN_WORD[] = { "", "text", "keys", "value", "path", "query", "pattern", "message" };
static const char *const AP_WORD[] = { "", "yes", "no", "timeout", "stopped", "qa", "app" };

size_t hands_rec_json(char *out, size_t n, const HandsRec *r) {
    if (!out || n < 2) return 0;
    out[0] = 0;
    if (!r || !r->type) return 0;
    Rj j = { out, n, 0, 0 };
    rj_ks(&j, "type", r->type);
    if (r->conn) rj_kn(&j, "conn", r->conn);
    rj_ks(&j, "agent", r->kind < 0 ? "person" : hands_kind_word(r->kind));
    rj_kclean(&j, "agent_name", r->agent_name, HANDS_NAME_MAX);
    if (r->level >= HANDS_L_READONLY && r->level <= HANDS_L_FULL) rj_ks(&j, "level", hands_level_word(r->level));
    if (!strcmp(r->type, "call")) {
        rj_ks(&j, "call", hands_call_word(r->call));
        if (r->call == HANDS_C_POINTER && r->action > 0 && r->action < HANDS_P_COUNT) rj_ks(&j, "action", hands_pointer_word(r->action));
        else if (r->act && word_ok(r->act, 23)) rj_ks(&j, "action", r->act);
        if (r->amount > 0) rj_kn(&j, "amount", r->amount);
        if (r->risk >= HANDS_R_READ && r->risk <= HANDS_R_DANGER) rj_ks(&j, "risk", hands_risk_word(r->risk));
        if (r->mode == HANDS_MODE_HUMAN || r->mode == HANDS_MODE_MACHINE) rj_ks(&j, "mode", hands_mode_word(r->mode));
    } else {
        if (word_ok(r->what, sizeof r->what - 1)) rj_ks(&j, "what", r->what);
        rj_kclean(&j, "detail", r->detail, sizeof r->detail - 1);
        if (r->risk >= HANDS_R_READ && r->risk <= HANDS_R_DANGER) rj_ks(&j, "risk", hands_risk_word(r->risk));
    }
    /* the place: nothing of a person-only surface but that it was one, its app and its window's id */
    int person = !!(r->target & HANDS_TR_PERSON);
    if (word_ok(r->win, HANDS_ID_MAX)) rj_ks(&j, "win", r->win);
    if (r->app[0]) rj_kclean(&j, "app", r->app, HANDS_ID_MAX);
    if (word_ok(r->wkind, sizeof r->wkind - 1)) rj_ks(&j, "win_kind", r->wkind);
    if (!person) rj_kclean(&j, "title", r->title, HANDS_REC_TITLE_MAX);
    if (word_ok(r->role, sizeof r->role - 1)) rj_ks(&j, "role", r->role);
    if (!person) rj_kclean(&j, "name", r->name, HANDS_REC_NAME_MAX);
    if (hands_ref_ok(r->ref) && r->ref[0]) rj_ks(&j, "ref", r->ref);
    if (r->has_box) {
        char t[120];
        snprintf(t, sizeof t, "[%.0f,%.0f,%.0f,%.0f]", r->box[0], r->box[1], r->box[2], r->box[3]);
        rj_key(&j, "box");
        rj_raw(&j, t);
    }
    if (r->has_pt) { rj_kn(&j, "x", r->x); rj_kn(&j, "y", r->y); }
    if (r->has_pt2) { rj_kn(&j, "x2", r->x2); rj_kn(&j, "y2", r->y2); }
    if (r->target || r->lent) {
        rj_key(&j, "flags");
        rj_raw(&j, "[");
        int first = 1;
#define FLAG(on, word) do { if (on) { if (!first) rj_raw(&j, ","); first = 0; rj_str(&j, word); } } while (0)
        FLAG(r->target & HANDS_TR_TERMINAL, "terminal");
        FLAG(r->target & HANDS_TR_FINAL, "final");
        FLAG(r->target & HANDS_TR_PERSON, "person-only");
        FLAG(r->target & HANDS_TR_ADMIN, "admin");
        FLAG(r->target & HANDS_TR_ANDROID, "android");
        FLAG(r->lent, "lent");
#undef FLAG
        rj_raw(&j, "]");
    }
    if (r->approval > HANDS_AP_NONE && r->approval <= HANDS_AP_APP) rj_ks(&j, "approval", AP_WORD[r->approval]);
    if (!strcmp(r->type, "call") || !strcmp(r->type, "admin")) {
        rj_ks(&j, "result", result_word(r->rc));
        if (r->rc == HANDS_E_REFUSED && r->why > 0 && r->why < HANDS_WHY_COUNT) rj_ks(&j, "refusal", hands_why_word(r->why));
        if (r->rc != HANDS_OK) rj_ks(&j, "refusal_kind", hands_refusal_kind(r->rc, r->why));
    }
    if (r->ms >= 0 && !strcmp(r->type, "call")) rj_kn(&j, "ms", r->ms);
    if (r->ev1 > r->ev0) {
        char t[64];
        snprintf(t, sizeof t, "[%llu,%llu]", r->ev0 + 1, r->ev1);
        rj_key(&j, "ev");
        rj_raw(&j, t);
    }
    rj_kclean(&j, "why", r->reason, HANDS_WHY_TEXT_MAX);
    if (r->in_kind > HANDS_IN_NONE && r->in_kind <= HANDS_IN_MESSAGE) {
        char t[64];
        rj_key(&j, "input");
        snprintf(t, sizeof t, "{\"kind\":\"%s\",\"len\":%zu", IN_WORD[r->in_kind], r->in_len);
        rj_raw(&j, t);
        if (r->in_repeat > 1) { snprintf(t, sizeof t, ",\"repeat\":%d", r->in_repeat); rj_raw(&j, t); }
        /* only valid text as it was typed (its line breaks and tabs kept); anything else is not kept at all */
        if (r->in_text && hands_text_ok(r->in_text, strlen(r->in_text), HANDS_PATH_MAX, 1)) { rj_raw(&j, ",\"text\":"); rj_str(&j, r->in_text); }
        rj_raw(&j, "}");
    }
    if (r->suppressed) rj_kn(&j, "suppressed", r->suppressed);
    if (j.over) { out[0] = 0; return 0; }
    return j.k;
}

/* ---- JSON text ---- */

typedef struct { char *p; size_t n, cap; int oom; } Jb;
static void jb_put(Jb *b, const char *s, size_t n) {
    if (b->oom) return;
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        while (cap < b->n + n + 1) cap *= 2;
        char *q = realloc(b->p, cap);
        if (!q) { b->oom = 1; return; }
        b->p = q;
        b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}
static void jb_s(Jb *b, const char *s) { jb_put(b, s, strlen(s)); }
static void jb_q(Jb *b, const char *s) {
    jb_put(b, "\"", 1);
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
        char e[8];
        if (*p == '"' || *p == '\\') { e[0] = '\\'; e[1] = (char)*p; jb_put(b, e, 2); }
        else if (*p < 0x20) { snprintf(e, sizeof e, "\\u%04x", *p); jb_put(b, e, 6); }
        else jb_put(b, (const char *)p, 1);
    }
    jb_put(b, "\"", 1);
}
static void jb_num(Jb *b, double v) { char t[48]; snprintf(t, sizeof t, "%.2f", v); jb_s(b, t); }
/* the text, now the caller's (b is empty again) */
static char *jb_take(Jb *b) {
    char *p = b->p;
    int oom = b->oom;
    memset(b, 0, sizeof *b);
    if (oom) { free(p); return NULL; }
    return p ? p : strdup("");
}

/* ---- state ---- */

enum { CS_FREE = 0, CS_ASKING, CS_GRANTED, CS_DENIED, CS_STOPPED };
static const char *const CSW[] = { "free", "asking", "granted", "denied", "stopped" };

/* A client is one bus connection: its grant is that connection's and dies with it (a new connection, even with the
 * same name, asks again). The name it gives and the program path handsbus.c read are shown in the prompt as reported,
 * never as verified: any program of the same user can claim any name or run inside any program (docs/HANDS.md "Threat
 * model"). The control is the person's answer, the banner, Stop and the panic key. */
typedef struct {
    char bus[64], name[HANDS_NAME_MAX + 1], exe[HANDS_EXE_MAX];
    int kind, st;
    int mode;                           /* SetMode: HANDS_MODE_DEFAULT follows the desktop's */
    int asked;                          /* SetLevel: the lower level the connection asked for (HANDS_L_NONE: its ceiling) */
    int token;                          /* it presented the token the person's grant issued (hands_hello_token) */
    char via[HANDS_VIA_MAX];            /* "program=… parent=… tty=…" as handsbus.c read it, "" unknown (shown, never an identity) */
    char parent[HANDS_EXE_MAX];         /* the whole path of the program that started it, for the person to see, "" unknown */
    unsigned long actions;
    unsigned conn;                      /* its number in this session (the audit trail's "conn") */
    char why[HANDS_WHY_TEXT_MAX + 1];   /* the reason it stated for its next call (hands_why), "" none: only ever written to that call's record */
} Client;

/* A human-mode action in progress (one at a time: there is one agent cursor). Its request is a copy (its text owned);
 * every step goes through the same gate as a machine-mode action, at the moment it happens. */
enum { PH_GLIDE = 1, PH_HOVER, PH_DRAG, PH_SCROLL, PH_TYPE, PH_WAIT };
typedef struct {
    int on;
    char bus[64];
    HandsReq r;
    char *text;                         /* r.text, owned */
    int phase;
    double t0, next;
    HandsGlide g;
    double tx, ty, width;               /* the target */
    int approved;                       /* the person said yes to this action (level approve): its gates don't ask again */
    char a_win[HANDS_ID_MAX + 1];       /* and the window that yes was for (S.a_win) */
    HandsDroid a_dr;                    /* and the Android window (S.a_dr) */
    int steps[HANDS_SCROLL_STEPS], nsteps, step;
    size_t off, chars;                  /* typing */
    int held;                           /* a drag's button is down */
    HandsDroid dr0;                     /* the Android window it began in */
    double until;                       /* PH_WAIT: the last moment it waits */
    int seen;                           /* PH_WAIT (open_app): the window's node count at the last look */
    int asking;                         /* PH_WAIT (close_window): the window shows a dialog or a sheet of its own (the last look) */
    double rt0;                         /* the audit trail: when its call came, and the last event then */
    unsigned long long rev0;
} Plan;

static struct {
    const HandsHost *h;
    int ev_quiet;                       /* the Events call answered now found nothing: not logged */
    int on, qa, injecting;
    int hold;                           /* (step 3) HANDS_HOLD_*: the person stopped the agents; the grant's token asks again */
    int busy;                           /* an agent called within HANDS_IDLE_MS (the banner is whole; idle, it is a small pill) */
    double busy_at;                     /* when the last of those calls came */
    int shell_depth;                    /* inside a shell call made for the agent (ask, shell_pass) */
    char allow[HANDS_ALLOW_MAX][HANDS_ID_MAX + 1];
    int nallow;
    Client c[HANDS_CLIENTS];
    double person;
    int person_seen;
    double last_agent;                  /* when the agent's last input was delivered */
    double person_press;                /* the person's last real click or key (physical, or a remote viewer's) */
    unsigned long seq, agent_seq, press_seq;   /* which came last: the agent's input or the person's click or key */
    unsigned long events;
    int agent_kind;                     /* the kind of the client whose input came last (hands_admin_log) */
    HandsBucket input, shot, read, hello;
    int motion, reduce;                 /* Settings → AI → Hands → Agent motion; reduce motion */
    double cx, cy;                      /* the agent cursor */
    int cur_shown;
    int cur_hush;                       /* the person hid it (the banner's eye) until the agent's next action shows it */
    double fbox[4];                     /* the field the keys go to (the shell's focus), w 0 unknown */
    HandsDone done;
    uint32_t seed;
    Plan P;
    int via_grant;                      /* the call now went through the lent window (its log line names the grant) */
    int ref_final;                      /* resolve: the ref is an isolated app's control its own engine marked final */
    /* resolve: the ref is a control of an isolated app, as its own engine named it (the audit trail's record says the
     * control, not the app's whole surface): role, accessible name, its own box on the desktop, in a person-only surface */
    struct { int have, person; char role[24], name[HANDS_REC_NAME_MAX + 1]; double box[4]; } ra;
    int k_lent, k_dialog;               /* GATE_KEYS: the keys go into the lent window; a dialog of it has the keyboard */
    /* ---- risk and levels (hands.h) ---- */
    int ceil[3];                        /* the person's ceiling by kind (HANDS_K_*); 0 = HANDS_L_APPROVE */
    int qa_level, qa_ask, qa_wait;      /* the QA desktop's ceiling, whether approve asks there, an approval's wait (ms) */
    int level;                          /* the level of the connection whose call or action runs now (0 between calls) */
    int cur_call, cur_action;           /* that call (HANDS_C_*), its pointer action */
    int approved;                       /* the person said yes to the call that runs now */
    unsigned tr;                        /* what its input lands on, as the gates saw it (HANDS_TR_*) */
    int agent_level;                    /* the level of the client whose input came last (lord.admin.request) */
    char t_app[HANDS_ID_MAX + 1], t_role[24], t_name[HANDS_LOG_NAME_MAX + 1];   /* the target, for the action log */
    char t_win[HANDS_ID_MAX + 1];       /* the window that has the keys, as the key gate saw it */
    char t_into[12];                    /* what the approval prompt names it ("terminal", "android", "machine", "linux"; take_into) */
    int gate_end;                       /* the point gated now is where a drag ends (its drop) */
    char a_win[HANDS_ID_MAX + 1];       /* an approved call runs now: the window that had the keys when the person was asked */
    /* ---- Android apps (handsdroid.h) ---- */
    int dr_on[3];                       /* "Use Android apps" by kind (Alma's is never set: her card asks) */
    HandsDroidAlways dr_always[HDR_ALWAYS];
    int dr_nalways;
    HdrTable dr_open;                   /* the windows allowed while they stay open */
    HandsDroid dr;                      /* the Android window the last gate found (is 0 none) */
    HandsDroid a_dr;                    /* an approved call runs now: the Android window it was approved for */
    int ask_what;                       /* what HANDS_E_APPROVE asks: 0 a text, HANDS_ASK_APP that app, HANDS_ASK_ACT that action in it */
    int via_app;                        /* the input goes on by the person's yes to the app, not to the action */
    unsigned ctx_conn;                  /* the connection whose call runs now, and its kind */
    int ctx_kind;
    double dr_x, dr_y;                  /* where the last press, hover or scroll there would land (a drag: where it begins) */
    /* ---- the audit trail (hands.h HandsRec) ---- */
    int rec_inputs;                     /* the person's "Record what agents type" */
    unsigned conn_seq;
    HandsBucket door;                   /* refusals before the policy (off, stopped, the person's turn, the rate limit) */
    unsigned suppressed;                /* of those, how many were not written since the last record */
    struct {                            /* what an input landed on, beyond t_app and t_role: as the gates' shell answers said */
        char win[HANDS_ID_MAX + 1], wkind[16], title[HANDS_REC_TITLE_MAX + 1], name[HANDS_REC_NAME_MAX + 1];
        int has_box;
        double box[4];
    } rw;
    struct { char win[HANDS_ID_MAX + 1], app[HANDS_ID_MAX + 1], wkind[16], title[HANDS_REC_TITLE_MAX + 1]; } lw;  /* a look's window */
    char lw_id[HANDS_ID_MAX + 1];       /* the window lw was asked for, and when: reads come in bursts */
    double lw_at;
} S;
/* the call a record is written for now: its request, its connection, when it came and the last event then */
static struct { int have; const HandsReq *r; const char *bus; double t0; unsigned long long ev0; int approval; } RC;

/* an Android window as the person was shown it: its picture (the same black areas as a screenshot), its scale, and where
 * the action lands (px, py on the desktop; a drag's end x2, y2; keys: nowhere, the whole window) */
typedef struct {
    int on, begun, pointer, drag;
    HandsDroid d;
    uint8_t *snap;
    int w, h;
    double sx, sy;                      /* the picture's pixels for one of the desktop's */
    double px, py, x2, y2;
} DroidSeen;
static void seen_drop(DroidSeen *v) { free(v->snap); memset(v, 0, sizeof *v); }
/* An approval waiting for the person (level approve, a danger call; hands.h): one at a time. The call is kept whole
 * (its text owned) and runs, through every gate again, only on the person's yes (hands_approve_answer, their own
 * input); a no, HANDS_APPROVE_MS without an answer, Stop, the panic key, the lock, the switch or the agent leaving
 * end it as refused ("approval"). What the prompt says is put together here from the call's own words and the target
 * the gates saw; of the call's text only the first HANDS_APPROVE_TEXT bytes, cleaned to one line, shown as what the
 * agent would type: never a sentence of the agent's about itself. */
static struct {
    int on, id;
    char bus[64];
    HandsReq r;
    char *text;
    unsigned tr;
    char app[HANDS_ID_MAX + 1];
    char win[HANDS_ID_MAX + 1];         /* the window that had the keys when it was asked: the yes is for that one */
    char into[12];                      /* what the prompt names it (S.t_into): words only, never the risk */
    double until;
    int go;                             /* the person said yes: it runs at the next tick, once the prompt is off the screen */
    double go_at;
    double rt0;                         /* the audit trail: when its call came, and the last event then */
    unsigned long long rev0;
    int timed_out;
    /* an Android app (hands.h): what is asked (HANDS_ASK_*), the window it is for, its picture as asked (snap) and with a
     * ring where the click lands (pic), the person's answer; unshown: the prompt couldn't show the action whole, so a yes
     * to the app isn't one to it */
    int what, how, keep_ask, unshown;
    int settle;                         /* not asked yet: the window is still being drawn (droid_settle) */
    double quiet_at, look_at, settle_end;
    HandsDroid d;
    DroidSeen seen;
    uint8_t *pic;
    int picw, pich;
    unsigned picseq;
} A;
/* What the person saw when they allowed the action that runs now (S.approved == 1): droid_risk compares it with what is
 * there at every gate until the action's first press, key or wheel step (begun: from then on the window changes because
 * of the action itself, and only its number, its package and its being in front are checked) */
static DroidSeen V;
enum { HANDS_ASK_TEXT = 0, HANDS_ASK_APP, HANDS_ASK_ACT };
/* droid_settle: a look each, still for so long, and at most this */
#define DROID_LOOK_MS 120.0
#define DROID_QUIET_MS 400.0
#define DROID_SETTLE_MS 2500.0
static void approve_free(void) { seen_drop(&A.seen); free(A.pic); A.pic = NULL; }
static int approve_seq;
static unsigned pic_seq;
static void approve_end(int rc, int why, int reply);

/* Handoff (docs/HANDS.md "Passing the turn"): the agent handed the turn to the person. One at a time. While it is on, no
 * agent reads, clicks, types or takes a picture (hands_may: HANDS_E_TURN); the agent only waits, in Handoff calls that
 * answer when the turn ends or after HANDS_TURN_POLL_MS ("waiting": lordos-mcp calls again). It ends on the person's
 * "Done, continue" (hands_resume), on what lord-server sees of the window (hands_turn_change, a look every
 * HANDS_TURN_LOOK_MS through the shell's "turn"), on Stop, the panic key, the lock or the switch (stopped), or at its
 * timeout. The message is the agent's, cleaned here (hands_clean_message) and shown by the banner as its words. */
static struct {
    int on, hint, waiting, cand;
    int call;                           /* HANDS_C_HANDOFF or HANDS_C_HANDOFF2: the call that waits */
    char bus[64], window[HANDS_ID_MAX + 1], msg[HANDS_TURN_TEXT_MAX + 1];
    double t0, until, next, poll_until;
    HandsLook base;
    /* Handoff2: asking the person to lend the window (lend_front: the one in front when they tap, none was named); the
     * marker on the control they must press; the picture of the window with the marker on it */
    int lend, lend_front, mark;
    double mx, my, mw, mh;
    /* the person's own press landed on the marker's box (hands_person_click): the ring goes, the card says so; the turn
     * goes on until their Done or a detection, and its answer says "pressed" (nothing more) */
    int pressed;
    /* (0.8.9.6.3) handoff with app: the person-only app or Settings page LordOS opens and lends at the person's press
     * ("backup", "settings:network"; the shell's own id for it); front: no window was named, the turn looks at the one
     * in front when it began (often the agent's own terminal: its title is never a sign the step ended) */
    char app[HANDS_ID_MAX + 1];
    int front;
    uint8_t *pic;
    int picw, pich;
    unsigned picseq;
    /* an end no Handoff call was waiting for: answered to that client's next Handoff with the same message */
    char left_bus[64], left_msg[HANDS_TURN_TEXT_MAX + 1], left_out[256];
    double left_at;
} T;

/* A lent window (docs/HANDS.md "Preparing a window"): one at a time, the agent's whose turn the person answered with "Let
 * Claude prepare this window". Its roots (the window's frame, sheets, menus and pop-ups) are marked for that agent's
 * calls only (grant_apply), so a handsDeny 'person' surface under them is that agent's to read, see and act on; every
 * other rule stands (passwords, prompts, handsDeny true, final controls, Enter). It ends at its time, when the window
 * closes or shows another person-only surface (its key changes), on Stop, the panic key, the lock, the switch, the agent
 * leaving, or the person's "Take back". */
static struct {
    int on, id, marked;
    char bus[64], window[HANDS_ID_MAX + 1], key[HANDS_GRANT_KEY_MAX + 1];
    double t0, until, next;
    int roots[HANDS_GRANT_ROOTS], nroots;
    int live;                           /* the call now is the lent window's agent's: allow_json names the window */
} G;
/* (security scan 0.8.9.6.3, F4) the client whose call runs now (hands_call), for the lent window's check before each
 * chord (do_key) and each piece of typed text (do_type); NULL between calls */
static const char *call_bus;
static int grant_recheck(const char *bus, int *why);
static int grant_seq;

/* Alma, lord-server's own client (hands.h "Alma"; its functions are at the end of this file). One order at a time; one
 * step queued or running; one card waiting for the person; the last step's result for the shell to take. */
static struct {
    int use;                            /* the grant's "Let Alma use this computer" */
    unsigned gen;                       /* the grant's generation: a card and its mark are that grant's */
    int order;                          /* an order of the person's is being served: the client exists */
    unsigned order_id;
    unsigned long long order_hash;
    size_t order_len;
    int steps, asks;
    int wrote, asked;                   /* clicks, texts and values of this order that ran; its end as a question is recorded */
    double active_at;                   /* the last sign of life (an order's job, a step, the person's answer) */
    unsigned long long ev_after;        /* its own place in the events */
    int seq;                            /* steps' and cards' numbers */
    struct { int on, id, running, preview, bound; double at; unsigned long seq0; HandsAlmaStep s; } q;
    unsigned long own_seq;              /* S.agent_seq as Alma's own last step left it: that input is Alma's, not another agent's */
    struct { int id, rc, why; char *out; } res;
    struct {
        int on, id, approved, danger;
        unsigned gen, order_id, tr;
        double until;
        HandsAlmaStep s;
        char win[HANDS_ID_MAX + 1], app[HANDS_ID_MAX + 1], role[24], title[HANDS_REC_TITLE_MAX + 1], name[HANDS_REC_NAME_MAX + 1];
    } card;
    /* what the person approved, for the step that runs under their mark: the gates compare where it lands with it */
    struct { int on; unsigned tr; char win[HANDS_ID_MAX + 1], role[24], name[HANDS_REC_NAME_MAX + 1]; } bind;
    int ctx;                            /* the call or the action that runs now is Alma's (ctx_set) */
    int previewing;                     /* its gates run only to look (the card): nothing is delivered */
} AL;
static int alma_gate(int *why);
static void alma_tick(void);
static void alma_close(int rc);
static void alma_done(int rc, int why, const char *out);
static void alma_status(Jb *b);
static int alma_is(const char *bus) { return bus && !strcmp(bus, HANDS_ALMA_BUS); }

static void plan_end(int rc, int why, const char *out, int reply);
static void wait_answer(int known);
static void cur(int what, double x, double y, double w, double h);
static void turn_end(const char *result, int td, int reply);
static void turn_end_with(const char *result, int td, const char *extra, int reply);
static void grant_end(const char *why);
static Client *client_of(const char *bus);

void hands_init(const HandsHost *h) {
    /* a call with no declared risk: Hands doesn't serve at all (every hands_* answers failed) */
    if (hands_risk_selfcheck()) { fprintf(stderr, "lord-server: Hands: a call has no declared risk; Hands is off\n"); S.h = NULL; return; }
    S.h = h;
    S.cur_call = -1;
}
void hands_on_done(HandsDone fn) { S.done = fn; }
/* a pending call's answer: to the bus (handsbus.c), or to Alma's own step */
static void done_send(const char *bus, int call, int rc, int why, const char *out) {
    if (alma_is(bus)) alma_done(rc, why, out);
    else if (S.done) S.done(bus, call, rc, why, out);
}
void hands_motion(int mode, int reduce) {
    S.motion = mode == HANDS_MODE_MACHINE ? HANDS_MODE_MACHINE : HANDS_MODE_HUMAN;
    S.reduce = !!reduce;
}
int hands_motion_allowed(int mode, int reduce, int agent) {
    int m = mode == HANDS_MODE_MACHINE ? HANDS_MODE_MACHINE : HANDS_MODE_HUMAN;
    return !agent || (m == (S.motion == HANDS_MODE_MACHINE ? HANDS_MODE_MACHINE : HANDS_MODE_HUMAN) && !!reduce == S.reduce);
}
int hands_motion_default(void) { return S.qa ? HANDS_MODE_MACHINE : S.motion == HANDS_MODE_MACHINE ? HANDS_MODE_MACHINE : HANDS_MODE_HUMAN; }
int hands_acting(void) { return S.P.on; }
const HandsHost *hands_host(void) { return S.h; }
int hands_on(void) { return S.on; }
int hands_qa_mode(void) { return S.qa; }
static double now(void) { return S.h && S.h->now ? S.h->now() : 0; }
int hands_injecting(void) { return S.injecting; }
/* where an agent's keys would go now is refused (HandsHost.keys_place: a system prompt, a protected window, a password
 * field, an isolated app's person-only place): its HANDS_WHY_*, 0 none. For keys the shell sends for a row the agent's
 * input set off (js_sys.c lord.wayland.shortcut) */
int hands_keys_refused(void) { return S.h && S.h->keys_place ? S.h->keys_place() : 0; }

/* A Hands client is granted and connected (the banner shows) */
int hands_active(void) {
    for (int i = 0; i < HANDS_CLIENTS; i++) if (S.c[i].st == CS_GRANTED) return 1;
    return 0;
}

/* Fail closed: the input that set something off is the agent's unless the person's own click or key came after the
 * agent's last input (never mere motion, never a time that passed, never the agent leaving). lord-server's
 * security-state actions refuse then (hands_native_guard in js.c, the broker, term.fill, the clipboard). */
int hands_agent_owns_input(void) {
    if (S.injecting) return 1;
    /* sticky: the agent's last input stays its own until the person's click or key, even after it disconnects (a
     * deferred action of its own never runs as the person's) */
    return S.agent_seq && S.press_seq < S.agent_seq;
}
int hands_agent_recent(void) { return hands_agent_owns_input(); }
int hands_droid_passed(void) {
    HandsDroid d;
    return S.injecting && S.dr.is == 1 && S.h->droid_win && S.h->droid_win(S.dr.win, &d) && d.own == 1 && !strcmp(d.pkg, S.dr.pkg);
}
const char *hands_droid_passed_pkg(void) { return S.dr.pkg; }
double hands_agent_age(void) { return S.last_agent > 0 ? (now() - S.last_agent) / 1000.0 : -1; }
int hands_capture_same(int was_on, const char *was_dev, const char *now_dev) {
    return was_on && !strcmp(was_dev ? was_dev : "", now_dev ? now_dev : "");
}
int hands_capture_on_refused(int was_on, int now_on, int origin) {
    if (!now_on || was_on) return 0;                /* off, or already on: nothing is turned on */
    return S.injecting || S.shell_depth > 0 || origin >= HANDS_ORIGIN_AGENT || hands_agent_owns_input();
}

int hands_delivering(void) { return S.injecting || S.shell_depth > 0; }
/* (QA Round 7 review) the shell refused what the agent's own event set off (a person-only app a launcher's tile, the Dock
 * or an icon would open: sdk/windows.js agentLaunchRefused): the call answers that refusal, with its reason, instead of
 * "done", so the agent doesn't try again blindly. Only while an event of the agent is being delivered (S.injecting), the
 * first reason only; it refuses, it never gives. */
static int deliver_why;
void hands_refuse_delivery(int why) { if (S.injecting && why > HANDS_WHY_NONE && why < HANDS_WHY_COUNT && !deliver_why) deliver_why = why; }
/* after a delivery: the reason the shell gave, once */
static int delivery_refused(int *why) { int w = deliver_why; deliver_why = 0; if (w && why) *why = w; return w ? HANDS_E_REFUSED : 0; }
/* every delivery of the agent's input: its reason, if the shell gave one, never left for another call. Nested (a shell
 * callback run by a delivery ends the plan, and plan_end lets the button go): the inner one leaves the flag and the
 * reason to the outer delivery, which answers for both */
static int inject_depth;
static void inject_begin(void) { if (inject_depth++ == 0) deliver_why = 0; S.injecting = 1; }
static int inject_end(int *why) {
    if (inject_depth > 0 && --inject_depth > 0) return 0;
    inject_depth = 0;
    S.injecting = 0;
    return delivery_refused(why);
}
int hands_origin_refused(int origin) {
    if (hands_delivering() || origin >= HANDS_ORIGIN_AGENT) return 1;
    if (origin == HANDS_ORIGIN_SHELL) return 0;
    return hands_agent_owns_input();
}
/* the shell answers a call made for the agent: what that run sets off is the agent's (hands_delivering) */
static char *shell_call(const char *op, const char *a) {
    if (!a || !S.h || !S.h->shell) return NULL;
    S.shell_depth++;
    char *r = S.h->shell(op, a);
    S.shell_depth--;
    return r;
}

void hands_person_press(void) {
    if (S.injecting) return;
    S.person_press = now();
    S.press_seq = ++S.seq;
}
unsigned long hands_ai_events(void) { return S.events; }

/* The person's own Enter, asked by the host before the key counts as theirs (main.c on_input, remote_key). An agent may
 * type in a search and so light a result, and then wait for the person's Enter to run it: while the last click or key
 * was the agent's and the lit result of a search surface is one the agent's own Enter is refused (final, person-only, a
 * password's; or a surface that does not say what its Enter runs: HandsHost.enter_place), the person's Enter is held
 * back too, and does not count as their input. Any other key or click of theirs does: they move the selection, type or
 * click the row, and Enter is theirs again. Decided when the key goes down; its repeats and its release follow.
 * Why this and not refusing the agent's keys that put the selection there: lord-server only knows the lit row after
 * the theme drew it, so a key could only be refused after it had already landed; here nothing runs in between. */
int hands_person_enter_held(int code, int value) {
    static unsigned char held[2];
    int i = code == KEY_ENTER ? 0 : code == KEY_KPENTER ? 1 : -1;
    if (i < 0) return 0;
    if (value == 1) {
        held[i] = !S.injecting && S.agent_seq && S.press_seq < S.agent_seq && S.h && S.h->enter_place && S.h->enter_place() != 0;
        if (held[i]) fprintf(stderr, "hands: the person's Enter held back: the lit result was put there by an agent's input (press another key or click the row)\n");
    }
    int r = held[i];
    if (value == 0) held[i] = 0;
    return r;
}


/* ---- levels ---- */

static Client *client_of(const char *bus);
static void tell(void);
static void ev(const char *kind, const char *detail);
static void ev_kind(const char *kind, const char *key, const char *word);
static void audit_person(const char *what, const char *a, const char *b);
int hands_level_ceiling(int kind) {
    if (S.qa) return S.qa_level >= HANDS_L_READONLY && S.qa_level <= HANDS_L_FULL ? S.qa_level : HANDS_L_APPROVE;
    int c = kind >= 0 && kind <= HANDS_K_ALMA ? S.ceil[kind] : 0;
    return c >= HANDS_L_READONLY && c <= HANDS_L_FULL ? c : HANDS_L_APPROVE;
}
static int level_of(const Client *k) {
    if (!k) return HANDS_L_NONE;
    int l = hands_level_effective(hands_level_ceiling(k->kind), k->asked);
    /* Alma never goes above `approve`, whatever its ceiling says (hands.h "Alma") */
    return k->kind == HANDS_K_ALMA && l > HANDS_L_APPROVE ? HANDS_L_APPROVE : l;
}
int hands_open_now(void) { return S.level == HANDS_L_FULL; }
int hands_agent_open(void) { return S.agent_level == HANDS_L_FULL; }
int hands_admin_level_ok(void) {
    return S.agent_level == HANDS_L_FULL || (S.agent_level == HANDS_L_APPROVE && S.qa && !S.qa_ask);
}
void hands_qa_level(int level, int ask, int wait_ms) {
    S.qa_level = level >= HANDS_L_READONLY && level <= HANDS_L_FULL ? level : 0;
    S.qa_ask = !!ask;
    S.qa_wait = wait_ms > 0 && wait_ms <= HANDS_APPROVE_MS ? wait_ms : 0;
}
/* the call or the action of this connection runs now: its level for the gates and for main.c's place checks */
static int is_input(int call);
static void ctx_set(const char *bus, int call, int action) {
    const Client *k = client_of(bus);
    S.level = k && k->st == CS_GRANTED ? level_of(k) : HANDS_L_NONE;
    S.cur_call = call;
    S.cur_action = call == HANDS_C_POINTER ? action : 0;
    if (is_input(call)) { S.agent_level = S.level; if (k) S.agent_kind = k->kind; }
    AL.ctx = k && k->kind == HANDS_K_ALMA;
    S.ctx_conn = k ? k->conn : 0;
    S.ctx_kind = k ? k->kind : HANDS_K_OTHER;
}
static void ctx_clear(void) { S.level = HANDS_L_NONE; S.cur_call = -1; S.approved = 0; S.a_win[0] = 0; S.a_dr.is = 0; S.ctx_conn = 0; AL.ctx = 0; }
static void target_clear(void) { S.tr = 0; S.dr.is = 0; S.ask_what = HANDS_ASK_TEXT; S.via_app = 0; S.t_app[0] = S.t_role[0] = S.t_name[0] = S.t_win[0] = S.t_into[0] = 0; memset(&S.rw, 0, sizeof S.rw); memset(&S.ra, 0, sizeof S.ra); }
/* HANDS_E_APPROVE: never sent: the level asks the person before this call goes on (hands_call starts the wait) */
#define HANDS_E_APPROVE (-14)
static int droid_risk(int *why);
static int droid_unchanged(const DroidSeen *v);
static void droid_prune(void);
/* after the gates let an input through: its risk with what it lands on against the connection's level */
static int risk_gate(int *why) {
    if (!is_input(S.cur_call)) return HANDS_OK;         /* a handoff's marker, a look: not an input */
    if (AL.ctx && alma_gate(why)) return HANDS_E_REFUSED;   /* Alma's input: only what the person's card showed */
    int risk = hands_risk_of(S.cur_call, S.tr);
    int d = hands_level_decide(S.level, risk);
    S.ask_what = HANDS_ASK_TEXT;
    if (d != HANDS_D_POLICY && S.dr.is && !AL.ctx) return droid_risk(why);     /* at `full` too: one yes for each app */
    if (d == HANDS_D_ALLOW) return HANDS_OK;
    if (d == HANDS_D_ASK) {
        if (S.approved) return HANDS_OK;
        if (S.qa && !S.qa_ask) { S.approved = 2; return HANDS_OK; }     /* the QA desktop has no person: approved as its grant is */
        return HANDS_E_APPROVE;
    }
    *why = HANDS_WHY_POLICY;
    return HANDS_E_REFUSED;
}
/* ---- the audit trail: one record (hands.h HandsRec, HandsHost.record) ---- */
static double now(void);
static int mode_of(const char *bus);
static void rec_emit(int cls, HandsRec *r) {
    if (!S.h || !S.h->record) return;
    if (cls != HANDS_RC_READ) r->suppressed = S.suppressed;
    char body[HANDS_REC_BODY_MAX];
    if (!hands_rec_json(body, sizeof body, r)) {
        r->in_text = NULL;                      /* too long with what was typed: its kind and length stay */
        if (!hands_rec_json(body, sizeof body, r)) return;
    }
    if (cls != HANDS_RC_READ) S.suppressed = 0;
    S.h->record(cls, body);
}
/* a refusal whose place is one no agent reaches: nothing of what is there or of what was aimed at it is kept */
static int why_secret(int rc, int why) {
    if (rc != HANDS_E_REFUSED) return 0;
    return why == HANDS_WHY_SYSTEM || why == HANDS_WHY_PROTECTED || why == HANDS_WHY_PASSWORD || why == HANDS_WHY_DENIED_NODE ||
           why == HANDS_WHY_PROMPT || why == HANDS_WHY_LOCKED || why == HANDS_WHY_DIALOG || why == HANDS_WHY_SENSITIVE_CLIP ||
           why == HANDS_WHY_NEVER;
}
static const char *dir_word(int d) {
    return d == HANDS_DIR_UP ? "up" : d == HANDS_DIR_DOWN ? "down" : d == HANDS_DIR_LEFT ? "left" : d == HANDS_DIR_RIGHT ? "right" : NULL;
}
static void rec_call(int kind, int level, int call, int action, int rc, int why, int look) {
    if (!S.h || !S.h->record) return;
    HandsRec r;
    memset(&r, 0, sizeof r);
    Client *k = RC.have && RC.bus ? client_of(RC.bus) : NULL;
    const HandsReq *q = RC.have && RC.r && RC.r->call == call ? RC.r : NULL;
    int acts = !look && (call == HANDS_C_POINTER || call == HANDS_C_SCROLL || call == HANDS_C_KEY || call == HANDS_C_TYPE || call == HANDS_C_SETVALUE);
    r.type = "call";
    r.kind = kind; r.level = level; r.call = call; r.action = action;
    r.target = acts ? S.tr : 0;
    r.risk = hands_risk_of(call, r.target);
    r.rc = rc; r.why = why;
    r.ms = RC.have ? now() - RC.t0 : -1;
    if (RC.have) { r.ev0 = RC.ev0; r.ev1 = handsev_last(); }
    r.approval = RC.approval ? RC.approval : S.approved == 1 ? HANDS_AP_YES : S.approved == 2 ? HANDS_AP_QA : acts && S.via_app ? HANDS_AP_APP : HANDS_AP_NONE;
    if (!r.approval && kind == HANDS_K_ALMA && AL.bind.on && acts) r.approval = HANDS_AP_YES;   /* the person's press on Alma's card */
    if (k) {
        r.conn = k->conn;
        snprintf(r.agent_name, sizeof r.agent_name, "%s", k->name);
        snprintf(r.reason, sizeof r.reason, "%s", k->why);
        k->why[0] = 0;                          /* that call's only */
    }
    int secret = why_secret(rc, why);
    if (acts) {
        /* (QA Round 7, A-2) a shell surface that is no window's (Search, the launcher, a shell menu: the shell's wkind
         * "shell", its layer's name as the title): no window and no app of the window behind it */
        int shell = !strcmp(S.rw.wkind, "shell");
        snprintf(r.app, sizeof r.app, "%s", shell ? "" : S.t_app);
        snprintf(r.role, sizeof r.role, "%s", S.t_role);
        snprintf(r.win, sizeof r.win, "%s", shell ? "" : S.rw.win[0] ? S.rw.win : S.t_win);
        snprintf(r.wkind, sizeof r.wkind, "%s", S.rw.wkind);
        if (!secret) {
            snprintf(r.title, sizeof r.title, "%s", S.rw.title);
            snprintf(r.name, sizeof r.name, "%s", S.rw.name[0] ? S.rw.name : S.t_name);
        }
        if (S.rw.has_box) { r.has_box = 1; memcpy(r.box, S.rw.box, sizeof r.box); }
        r.mode = k ? mode_of(k->bus) : 0;       /* keys too (QA Round 7, A-1): human mode pulses its cursor on the field */
    } else if (S.lw.win[0] || S.lw.app[0]) {
        snprintf(r.win, sizeof r.win, "%s", S.lw.win);
        snprintf(r.app, sizeof r.app, "%s", S.lw.app);
        snprintf(r.wkind, sizeof r.wkind, "%s", S.lw.wkind);
        if (!secret) snprintf(r.title, sizeof r.title, "%s", S.lw.title);
    }
    r.lent = G.on && G.live && r.win[0] && !strcmp(r.win, G.window);
    if (q) {
        if (!r.win[0] && hands_id_ok(q->window)) snprintf(r.win, sizeof r.win, "%s", q->window);
        snprintf(r.ref, sizeof r.ref, "%s", q->ref);
        if ((call == HANDS_C_POINTER || call == HANDS_C_SCROLL || call == HANDS_C_HANDOFF2) && q->x >= 0 && q->y >= 0) { r.has_pt = 1; r.x = q->x; r.y = q->y; }
        if (call == HANDS_C_POINTER && action == HANDS_P_DRAG) { r.has_pt2 = 1; r.x2 = q->x2; r.y2 = q->y2; }
        if (call == HANDS_C_SCROLL) { r.act = dir_word(q->dir); r.amount = q->amount; }
        if (call == HANDS_C_SHOT) r.act = q->shot == HANDS_SHOT_DISPLAY ? "display" : q->shot == HANDS_SHOT_WINDOW ? "window" : q->shot == HANDS_SHOT_REGION ? "region" : NULL;
        if (call == HANDS_C_MODE) r.act = hands_mode_word(q->mode);
        if (call == HANDS_C_LEVEL) r.act = hands_level_word(q->mode);
        if (call == HANDS_C_HANDOFF2 && (q->flags & HANDS_TURN_F_LEND)) r.act = "lend";
        if ((call == HANDS_C_OPENAPP || call == HANDS_C_APPLOG || call == HANDS_C_HANDOFF2) && q->app[0] && !r.app[0]) snprintf(r.app, sizeof r.app, "%s", q->app);
        r.in_kind = call == HANDS_C_TYPE ? HANDS_IN_TEXT : call == HANDS_C_KEY ? HANDS_IN_KEYS : call == HANDS_C_SETVALUE ? HANDS_IN_VALUE :
                    call == HANDS_C_OPENPATH ? HANDS_IN_PATH : call == HANDS_C_FIND ? HANDS_IN_QUERY :
                    call == HANDS_C_APPLOG && q->text_len ? HANDS_IN_PATTERN : (call == HANDS_C_HANDOFF || call == HANDS_C_HANDOFF2) ? HANDS_IN_MESSAGE : HANDS_IN_NONE;
        if (r.in_kind && secret) r.in_kind = HANDS_IN_NONE;      /* aimed at a place no agent reaches: not even its length */
        if (r.in_kind) {
            r.in_len = q->text_len;
            if (call == HANDS_C_KEY) r.in_repeat = q->repeat;
            /* what was typed, only while the person's switch is on, and never what went into a person-only surface */
            if (S.rec_inputs && q->text && !(r.target & HANDS_TR_PERSON)) r.in_text = q->text;
        }
    }
    rec_emit(look ? HANDS_RC_READ : HANDS_RC_ACT, &r);
}
void hands_audit_inputs(int on) { S.rec_inputs = !!on; }
void hands_audit_trail(const char *what, const char *detail) {
    HandsRec r;
    memset(&r, 0, sizeof r);
    r.type = "trail";
    r.kind = -1;
    r.ms = -1;
    snprintf(r.what, sizeof r.what, "%s", what ? what : "");
    snprintf(r.detail, sizeof r.detail, "%s", detail ? detail : "");
    rec_emit(HANDS_RC_CONTROL, &r);
}
int hands_why(const char *bus, const char *text) {
    Client *k = client_of(bus);
    if (!k || !text) return HANDS_E_ARGS;
    /* whatever came: one clean line (no control, bidi or format character, broken bytes dropped), cut at
     * HANDS_WHY_TEXT_MAX bytes on a character; nothing left forgets it */
    if (clean_text(text, k->why, sizeof k->why, HANDS_WHY_TEXT_MAX)) k->why[0] = 0;
    return HANDS_OK;
}

/* one line of the action log as it was (HandsHost.audit) and one record of the audit trail (HandsHost.record) */
static void audit(int kind, int level, int call, int action, int rc, int why) {
    if (!S.h || call == HANDS_C_STATUS) return;                     /* Status is lordos-mcp's own poll: not an action */
    if (call == HANDS_C_EVENTS && S.ev_quiet) return;               /* nor a look for events that found none */
    /* a look that was let through: no line of the old log; in the trail a record of its own stream (handsaudit.h), so
     * an agent that reads many times a second pushes out only other reads */
    int look = rc == HANDS_OK && hands_call_risk(call) == HANDS_R_READ && call != HANDS_C_HELLO && call != HANDS_C_LEVEL;
    rec_call(kind, level, call, action, rc, why, look);
    if (!S.h->audit || look) return;
    HandsAct a;
    memset(&a, 0, sizeof a);
    a.kind = kind; a.level = level; a.call = call; a.action = action;
    a.target = S.tr;
    a.risk = hands_risk_of(call, S.tr);
    a.rc = rc; a.why = why;
    a.approved = !!S.approved;
    snprintf(a.app, sizeof a.app, "%s", S.t_app);
    snprintf(a.role, sizeof a.role, "%s", S.t_role);
    /* nothing of a person-only surface but that it was one: a control's name there may be the person's own data */
    snprintf(a.name, sizeof a.name, "%s", S.tr & HANDS_TR_PERSON ? "" : S.t_name);
    char line[512];
    if (hands_act_line(line, sizeof line, &a)) S.h->audit(line);
}

void hands_levels(int other, int claude, int alma) {
    int v[3] = { other, claude, alma };
    for (int i = 0; i < 3; i++) {
        int nv = v[i] >= HANDS_L_READONLY && v[i] <= HANDS_L_FULL ? v[i] : 0, old = S.ceil[i];
        S.ceil[i] = nv;
        /* a change of the person's (not the first value at the session's start): told to agents, kept in the log */
        if (old && nv && old != nv) {
            char d[HANDSEV_DETAIL];
            snprintf(d, sizeof d, "agent=%s,level=%s", hands_kind_word(i), hands_level_word(nv));
            ev("level-changed", d);
            audit_person("level", hands_kind_word(i), hands_level_word(nv));
        }
    }
    tell();
}

char *hands_status_json(void) {
    Jb b = { 0 };
    jb_s(&b, S.hold ? "{\"hold\":true,\"on\":" : "{\"hold\":false,\"on\":");
    jb_s(&b, S.on ? "true" : "false");
    /* no agent has called for HANDS_IDLE_MS: the banner may fold into its small pill (sdk/hands.jsx) */
    jb_s(&b, S.busy ? ",\"idle\":false" : ",\"idle\":true");
    jb_s(&b, ",\"qa\":");
    jb_s(&b, S.qa ? "true" : "false");
    jb_s(&b, ",\"allow\":[");
    for (int i = 0; i < S.nallow; i++) { if (i) jb_s(&b, ","); jb_q(&b, S.allow[i]); }
    jb_s(&b, "],\"clients\":[");
    int first = 1;
    for (int i = 0; i < HANDS_CLIENTS; i++) {
        const Client *k = &S.c[i];
        if (k->st == CS_FREE) continue;
        if (!first) jb_s(&b, ",");
        first = 0;
        char a[32];
        snprintf(a, sizeof a, "%lu", k->actions);
        jb_s(&b, "{\"bus\":");
        jb_q(&b, k->bus);
        jb_s(&b, ",\"name\":");
        jb_q(&b, k->name);
        jb_s(&b, ",\"exe\":");
        jb_q(&b, k->exe);
        jb_s(&b, ",\"kind\":");
        jb_q(&b, hands_kind_word(k->kind));
        jb_s(&b, ",\"state\":");
        jb_q(&b, CSW[k->st]);
        jb_s(&b, ",\"actions\":");
        jb_s(&b, a);
        jb_s(&b, ",\"level\":");
        jb_q(&b, hands_level_word(level_of(k)));
        jb_s(&b, k->token ? ",\"token\":true,\"via\":" : ",\"token\":false,\"via\":");
        jb_q(&b, k->via);
        jb_s(&b, ",\"parent\":");
        jb_q(&b, k->parent);
        jb_s(&b, "}");
    }
    char e[128];
    snprintf(e, sizeof e, "],\"motion\":\"%s\",\"events\":%lu,\"cursor\":\"%s\",\"turn\":", hands_mode_word(hands_motion_default()), S.events,
             S.cur_shown ? "shown" : S.cur_hush ? "hidden" : "none");
    jb_s(&b, e);
    const Client *tc = NULL;
    for (int i = 0; T.on && i < HANDS_CLIENTS; i++) if (S.c[i].st != CS_FREE && !strcmp(S.c[i].bus, T.bus)) tc = &S.c[i];
    if (!tc) jb_s(&b, "null");
    else {
        /* the agent's message, cleaned (lines with no control, bidi or format characters): the banner shows it as plain
         * text, as the agent's words */
        jb_s(&b, "{\"bus\":");
        jb_q(&b, T.bus);
        jb_s(&b, ",\"name\":");
        jb_q(&b, tc->name);
        jb_s(&b, ",\"message\":");
        jb_q(&b, T.msg);
        jb_s(&b, ",\"window\":");
        jb_q(&b, T.window);
        char t[200];
        snprintf(t, sizeof t, ",\"lend\":%s,\"lendFront\":%s,\"picture\":%u,\"mark\":", T.lend ? "true" : "false",
                 T.lend && T.lend_front ? "true" : "false", T.pic ? T.picseq : 0u);
        jb_s(&b, t);
        if (T.mark) {
            snprintf(t, sizeof t, "{\"x\":%.0f,\"y\":%.0f,\"w\":%.0f,\"h\":%.0f}", T.mx, T.my, T.mw, T.mh);
            jb_s(&b, t);
        } else jb_s(&b, "null");
        /* the person's own press landed on the marker: the card drops the ring and says so */
        jb_s(&b, T.mark && T.pressed ? ",\"pressed\":true" : ",\"pressed\":false");
        jb_s(&b, ",\"app\":");
        jb_q(&b, T.app);
        jb_s(&b, "}");
    }
    /* the lent window: whose, which, how long it has left (the banner shows it, with Take back and +15 min) */
    const Client *gc = G.on ? client_of(G.bus) : NULL;
    jb_s(&b, ",\"grant\":");
    if (!gc) jb_s(&b, "null");
    else {
        char t[96];
        double left = (G.until - now()) / 1000.0;
        snprintf(t, sizeof t, "{\"id\":%d,\"left\":%.0f,\"bus\":", G.id, left < 0 ? 0 : left);
        jb_s(&b, t);
        jb_q(&b, G.bus);
        jb_s(&b, ",\"name\":");
        jb_q(&b, gc->name);
        jb_s(&b, ",\"window\":");
        jb_q(&b, G.window);
        /* the person-only surfaces lent with it (their handsSurface keys): the shell's keyboard focus lends only those */
        jb_s(&b, ",\"key\":");
        jb_q(&b, G.key);
        jb_s(&b, "}");
    }
    /* the person's ceilings, and the approval waiting for their answer (the prompt: sdk/hands.jsx HandsApprove) */
    char lv[160];
    snprintf(lv, sizeof lv, ",\"levels\":{\"other\":\"%s\",\"claude\":\"%s\",\"alma\":\"%s\"},\"approve\":",
             hands_level_word(hands_level_ceiling(HANDS_K_OTHER)), hands_level_word(hands_level_ceiling(HANDS_K_CLAUDE)),
             hands_level_word(hands_level_ceiling(HANDS_K_ALMA)));
    jb_s(&b, lv);
    const Client *ac = A.on && !A.go && !A.settle ? client_of(A.bus) : NULL;
    if (!ac) jb_s(&b, "null");
    else {
        char t[160], shown[HANDS_APPROVE_TEXT + 8] = "";
        double left = (A.until - now()) / 1000.0;
        snprintf(t, sizeof t, "{\"id\":%d,\"left\":%.0f,\"terminal\":%s,\"call\":\"%s\",\"action\":\"%s\",\"bus\":", A.id, left < 0 ? 0 : left,
                 A.tr & HANDS_TR_TERMINAL ? "true" : "false", hands_call_word(A.r.call),
                 A.r.call == HANDS_C_POINTER ? hands_pointer_word(A.r.action) : "");
        jb_s(&b, t);
        jb_q(&b, A.bus);
        jb_s(&b, ",\"name\":");
        jb_q(&b, ac->name);
        jb_s(&b, ",\"app\":");
        jb_q(&b, A.app);
        jb_s(&b, ",\"into\":");
        jb_q(&b, A.into);
        /* what would be typed or pressed, as data: one clean line, cut (the whole text is the agent's, never run as words) */
        if ((A.r.call == HANDS_C_TYPE || A.r.call == HANDS_C_KEY) && A.text) clean_text(A.text, shown, sizeof shown, HANDS_APPROVE_TEXT);
        jb_s(&b, ",\"text\":");
        jb_q(&b, shown);
        /* the text ends with a line break: Enter, which runs it (the prompt shows ⏎) */
        size_t tl = A.text ? strlen(A.text) : 0;
        jb_s(&b, A.r.call == HANDS_C_TYPE && tl && A.text[tl - 1] == '\n' ? ",\"enter\":true" : ",\"enter\":false");
        /* an Android app: what is asked, the verified package (its label is the shell's to add, and the app's own words),
         * whether it asks each time anyway, and the picture's number */
        jb_s(&b, A.what == HANDS_ASK_APP ? ",\"what\":\"app\",\"pkg\":" : A.what == HANDS_ASK_ACT ? ",\"what\":\"act\",\"pkg\":" : ",\"what\":\"\",\"pkg\":");
        jb_q(&b, A.what ? A.d.pkg : "");
        int cls = A.what ? hdr_class(A.d.pkg) : HDR_APP;
        /* each: after this yes each action is asked for, unless the person says otherwise (not at `full`) */
        snprintf(t, sizeof t, ",\"each\":%s,\"always\":%s,\"class\":\"%s\",\"whole\":%s,\"picture\":%u", level_of(ac) == HANDS_L_FULL ? "false" : "true", !S.qa && ac->kind != HANDS_K_ALMA ? "true" : "false",
                 cls == HDR_CODE ? "code" : cls == HDR_INSTALL ? "install" : "app", A.unshown ? "false" : "true", A.pic ? A.picseq : 0u);
        jb_s(&b, t);
        /* a key call pressed more than once: said (×N) */
        snprintf(t, sizeof t, ",\"repeat\":%d}", A.r.call == HANDS_C_KEY && A.r.repeat > 1 ? A.r.repeat : 1);
        jb_s(&b, t);
    }
    /* the Android apps an agent may use while their windows stay open ("always" is in the grant: js_hands.c) */
    droid_prune();
    jb_s(&b, ",\"androidOpen\":[");
    int nd = 0;
    for (int i = 0; i < HDR_OPEN; i++) {
        const HdrOpen *o = &S.dr_open.o[i];
        const Client *oc = NULL;
        for (int j = 0; o->on && !o->no && j < HANDS_CLIENTS; j++) if (S.c[j].st == CS_GRANTED && S.c[j].conn == o->conn) oc = &S.c[j];
        if (!oc) continue;
        jb_s(&b, nd++ ? ",{\"name\":" : "{\"name\":");
        jb_q(&b, oc->name);
        jb_s(&b, ",\"kind\":");
        jb_q(&b, hands_kind_word(oc->kind));
        jb_s(&b, ",\"pkg\":");
        jb_q(&b, o->pkg);
        jb_s(&b, o->ask ? ",\"ask\":true}" : ",\"ask\":false}");
    }
    jb_s(&b, "]");
    alma_status(&b);
    jb_s(&b, "}");
    return jb_take(&b);
}

static void tell(void) {
    if (!S.h || !S.h->event) return;
    char *st = hands_status_json();
    if (!st) return;
    Jb b = { 0 };
    jb_s(&b, "{\"t\":\"clients\",\"status\":");
    jb_s(&b, st);
    jb_s(&b, "}");
    free(st);
    char *j = jb_take(&b);
    if (j) S.h->event(j);
    free(j);
}

/* The banner's two sizes (docs/HANDS.md "The banner"). An agent that calls after HANDS_IDLE_MS of silence is told to
 * the shell here, before anything of that call is looked at or delivered: the banner is whole again in the frame that
 * shows what the call did, at the latest. Reads and pictures count; Status (lordos-mcp's own poll) doesn't. */
static void busy_touch(void) {
    S.busy_at = now();
    if (S.busy) return;
    S.busy = 1;
    tell();
}
static void busy_tick(void) {
    if (!S.busy) return;
    /* an action in progress, an approval or the person's turn: not idle, and the time counts from its end */
    if (S.P.on || A.on || T.on) { S.busy_at = now(); return; }
    if (now() - S.busy_at < HANDS_IDLE_MS) return;
    S.busy = 0;
    tell();
}

static void log_call(int kind, int call, int action, int result, int why) {
    int via = S.via_grant;
    S.via_grant = 0;
    if (!S.h || !S.h->event) return;
    char line[160], j[256];
    size_t k = hands_log_line(line, sizeof line, kind, call, action, result, why);
    /* a call that went through the lent window names its grant (docs/HANDS.md "Preparing a window") */
    if (via && G.on && k + 16 < sizeof line) snprintf(line + k, sizeof line - k, " grant %d", G.id);
    snprintf(j, sizeof j, "{\"t\":\"log\",\"line\":\"%s\"}", line);   /* closed words and numbers only: no quoting needed */
    S.h->event(j);
}

void hands_admin_log(const char *action, int ok, int origin) {
    if (S.h && S.h->record) {
        HandsRec r;
        memset(&r, 0, sizeof r);
        r.type = "admin";
        r.kind = S.agent_kind; r.level = S.agent_level; r.risk = HANDS_R_DANGER;
        r.target = HANDS_TR_ADMIN;
        r.rc = ok ? HANDS_OK : HANDS_E_REFUSED;
        r.ms = -1;
        snprintf(r.what, sizeof r.what, "%s", action_shape(action) && strlen(action) < sizeof r.what ? action : "other");
        snprintf(r.detail, sizeof r.detail, "origin=%s", origin == HANDS_ORIGIN_AGENT ? "agent" : origin == HANDS_ORIGIN_SHELL ? "shell" : "callback");
        rec_emit(HANDS_RC_ACT, &r);
    }
    if (S.h && S.h->audit) {
        /* the person's record: a catalog action an agent's input started (danger) */
        char al[160];
        snprintf(al, sizeof al, "%s %s admin %s danger %s", hands_kind_word(S.agent_kind), hands_level_word(S.agent_level),
                 action_shape(action) ? action : "other", ok ? "ok" : "refused");
        S.h->audit(al);
    }
    if (!S.h || !S.h->event) return;
    char line[112], j[176];
    hands_admin_line(line, sizeof line, S.agent_kind, action, ok, origin);
    snprintf(j, sizeof j, "{\"t\":\"log\",\"line\":\"%s\"}", line);   /* closed words only */
    S.h->event(j);
}

static Client *client_of(const char *bus) {
    for (int i = 0; bus && i < HANDS_CLIENTS; i++) if (S.c[i].st != CS_FREE && !strcmp(S.c[i].bus, bus)) return &S.c[i];
    return NULL;
}


/* ---- events (hands.h "events") ---- */
static void ev(const char *kind, const char *detail) { handsev_emit("hands", kind, detail); }
static void ev_kind(const char *kind, const char *key, const char *word) {
    char d[HANDSEV_DETAIL];
    snprintf(d, sizeof d, "%s=%s", key, word);
    ev(kind, d);
}
/* the person's own doing in the action log (turning Hands on and off, Stop, a ceiling): closed words only */
static void audit_person(const char *what, const char *a, const char *b) {
    if (S.h && S.h->record) {
        HandsRec r;
        memset(&r, 0, sizeof r);
        r.type = "person";
        r.kind = -1;
        r.ms = -1;
        snprintf(r.what, sizeof r.what, "%s", what);
        snprintf(r.detail, sizeof r.detail, "%s%s%s", a ? a : "", a && b ? " " : "", b ? b : "");
        rec_emit(HANDS_RC_ACT, &r);
    }
    if (!S.h || !S.h->audit) return;
    char l[96];
    snprintf(l, sizeof l, "person hands %s%s%s%s%s", what, a ? " " : "", a ? a : "", b ? " " : "", b ? b : "");
    S.h->audit(l);
}
static const char *const EV_DESKTOP[] = {
    "window-opened", "window-closed", "window-focused", "window-minimized", "window-restored",
    "dialog-opened", "dialog-closed", "sheet-opened", "sheet-closed", "prompt-shown", "prompt-gone", "notification",
};
int hands_desktop_event_kind(const char *kind) {
    for (size_t i = 0; kind && i < sizeof EV_DESKTOP / sizeof EV_DESKTOP[0]; i++) if (!strcmp(kind, EV_DESKTOP[i])) return 1;
    return 0;
}
int hands_desktop_event(const char *kind, const char *detail, const char *app, const char *win) {
    if (!hands_desktop_event_kind(kind)) return -1;
    if (!S.on) return 1;
    return handsev_emit_win("desktop", kind, detail && detail[0] ? detail : NULL, app, win);
}
/* an event this reader may be told: under an allowlist only Hands' own, the desktop's with no app, and those of an
 * allowed app (an app's own events carry its id as their source) */
static int ev_keep(const char *src, const char *app, void *arg) {
    (void)arg;
    if (!S.nallow) return 1;
    const char *id = app && app[0] ? app : (!strcmp(src, "hands") || !strcmp(src, "desktop")) ? NULL : src;
    if (!id) return 1;
    for (int i = 0; i < S.nallow; i++) if (!strcmp(S.allow[i], id)) return 1;
    return 0;
}

void hands_serve(int on, const char *const *allow, int nallow) {
    int was = S.on;
    S.on = !!on;
    if (!was && S.on) { handsev_enable(1); ev("on", NULL); audit_person("on", NULL, NULL); }
    S.nallow = 0;
    for (int i = 0; allow && i < nallow && S.nallow < HANDS_ALLOW_MAX; i++)
        if (hands_id_ok(allow[i])) snprintf(S.allow[S.nallow++], sizeof S.allow[0], "%s", allow[i]);
    if (was && !S.on) {
        hands_stop("off");
        handsev_enable(0);              /* nothing is recorded while Hands is off, and nothing kept from before */
        audit_person("off", NULL, NULL);
    } else tell();
}

/* (step 3) a connection let in, for the person's record: how (the grant's token, or their answer to the prompt) and who
 * was on the other end as handsbus.c read it. Only connections that were let in: a program nobody allowed can't fill the log */
static void audit_connect(const Client *k) {
    if (S.h && S.h->record) {
        HandsRec r;
        memset(&r, 0, sizeof r);
        r.type = "connect";
        r.kind = k->kind; r.level = level_of(k); r.conn = k->conn;
        r.ms = -1;
        snprintf(r.agent_name, sizeof r.agent_name, "%s", k->name);
        snprintf(r.what, sizeof r.what, "%s", S.qa ? "qa" : k->token ? "token" : "prompt");
        snprintf(r.detail, sizeof r.detail, "%s", k->via[0] ? k->via : "program=- parent=- tty=-");
        rec_emit(HANDS_RC_ACT, &r);
    }
    if (!S.h || !S.h->audit || S.qa) return;
    char line[64 + HANDS_VIA_MAX];
    snprintf(line, sizeof line, "%s connect %s %s ok", hands_kind_word(k->kind), k->token ? "token" : "prompt", k->via[0] ? k->via : "program=- parent=- tty=-");
    S.h->audit(line);
}

void hands_answer(const char *bus, int allow) {
    Client *k = client_of(bus);
    if (!k || k->st != CS_ASKING) return;
    k->st = allow ? CS_GRANTED : CS_DENIED;
    if (allow) { audit_connect(k); ev_kind("agent-connected", "agent", hands_kind_word(k->kind)); }
    if (allow) S.hold = 0;                      /* the person let an agent in again: the stop is over */
    if (allow) { S.busy = 1; S.busy_at = now(); }   /* a new agent: the banner whole */
    tell();
}

/* (step 3) Stop stays a kill switch with a persistent grant: after the banner's Stop, the panic key, a lock or any other
 * stop, the grant's token lets nobody in silently (an agent would just reconnect). New connections ask the person with
 * the normal prompt, as "other", until the person takes the hold off: "Turn back on" in Settings (lord.hands.unhold,
 * person-only), their Allow on a prompt, or, for a stop that was only the screen locking, their password on the login
 * screen (hands_hold_unlocked, from lord-sessiond's verified-password notice). */
enum { HANDS_HOLD_NONE = 0, HANDS_HOLD_LOCKED, HANDS_HOLD_STOP };
int  hands_hold(void) { return S.hold != HANDS_HOLD_NONE; }
/* the person took the hold off: the connections that stop ended are forgotten, so the same lordos-mcp's next Hello is a
 * new connection's (the token and its program are checked again; one without the token asks the person again). Before,
 * they stayed stopped for as long as their process lived, and "Resume" brought nothing back until the agent's program
 * was started again. Nothing is gained by it: with the hold off a new connection with the token is let in anyway. */
static void stopped_forget(void) {
    for (int i = 0; i < HANDS_CLIENTS; i++) if (S.c[i].st == CS_STOPPED) memset(&S.c[i], 0, sizeof S.c[i]);
}
int  hands_unhold(void) {
    if (!S.hold) return -1;
    S.hold = 0;
    stopped_forget();
    audit_person("resumed", NULL, NULL);
    tell();
    return 0;
}
void hands_hold_unlocked(void) { if (S.hold == HANDS_HOLD_LOCKED) { S.hold = 0; stopped_forget(); tell(); } }

void hands_stop(const char *why_word) {
    if (!S.qa) {
        int h = why_word && !strcmp(why_word, "locked") ? HANDS_HOLD_LOCKED : HANDS_HOLD_STOP;
        if (h > S.hold) S.hold = h;
    }
    {
        const char *w = why_word && hands_id_ok(why_word) && strlen(why_word) < 24 ? why_word : "stop";
        int any = 0;
        for (int i = 0; i < HANDS_CLIENTS; i++) if (S.c[i].st == CS_GRANTED || S.c[i].st == CS_ASKING) any = 1;
        ev_kind("stopped", "why", w);
        if (any && strcmp(w, "off")) audit_person("stopped", w, NULL);
    }
    if (S.P.on) plan_end(HANDS_E_STOPPED, 0, NULL, 1);
    if (A.on) approve_end(HANDS_E_STOPPED, 0, 1);
    if (T.on) turn_end("stopped", 0, 1);
    if (G.on) grant_end("stopped");
    hdr_clear(&S.dr_open);              /* "While it's open" ends with any stop: the panic key, the lock, Hands off */
    cur(HANDS_CUR_HIDE, 0, 0, 0, 0);
    for (int i = 0; i < HANDS_CLIENTS; i++) if (S.c[i].st != CS_FREE) S.c[i].st = CS_STOPPED;
    alma_close(HANDS_E_STOPPED);        /* Alma's order ends with it, and its client is gone (held like the token) */
    /* a stopped connection never acts again: the next one asks again */
    if (S.h && S.h->event) {
        char j[96];
        snprintf(j, sizeof j, "{\"t\":\"stopped\",\"why\":\"%s\"}", why_word && hands_id_ok(why_word) ? why_word : "stop");
        S.h->event(j);
    }
    tell();
}

void hands_panic(void) {
    int was = S.on;
    S.on = 0;
    hands_stop("panic");
    handsev_enable(0);                  /* off for the session: nothing recorded, nothing kept */
    if (was) audit_person("off", "panic", NULL);
}

void hands_away(void) { if (!S.qa) hands_stop("locked"); }

void hands_person_input(void) {
    if (S.injecting) return;
    S.person = now();
    S.person_seen = 1;
    /* the person's own input wins at once: an agent's glide, drag, scroll or typing in progress stops where it is */
    if (S.P.on && S.P.phase == PH_WAIT) { wait_answer(-1); return; }   /* only waiting: answered with what is there now */
    if (S.P.on && !S.qa) plan_end(HANDS_E_ACTIVE, 0, NULL, 1);
}

void hands_qa(int on) {
    S.qa = !!on;
    if (on && !S.on) { S.on = 1; handsev_enable(1); ev("on", NULL); audit_person("on", NULL, NULL); }
    tell();
}

int hands_hello(const char *bus, const char *name, const char *exe) { return hands_hello_token(bus, name, exe, 0, HANDS_K_OTHER, NULL, NULL); }

/* (step 3 of the Hands plan) token: the connection presented the token of the person's grant from the installed
 * lordos-mcp (handsbus.c checked both): granted with no prompt, and of the kind its name gives. Without it the kind is
 * "other" whatever the name says (a name is anyone's to claim, and the kind picks the ceiling) and the person is asked. */
int hands_hello_token(const char *bus, const char *name, const char *exe, int token, int kind, const char *via, const char *parent) {
    if (!bus || !bus[0] || strlen(bus) >= sizeof S.c[0].bus) return HANDS_E_ARGS;
    if (alma_is(bus)) return HANDS_E_ARGS;      /* the reserved id of lord-server's own client: never a connection's */
    if (!S.h || !hands_rate_take(&S.hello, now(), 2, 8)) return HANDS_E_RATE;
    if (!S.on) return HANDS_E_OFF;
    char clean[HANDS_NAME_MAX + 1];
    if (hands_clean_name(name, clean, sizeof clean)) return HANDS_E_ARGS;
    Client *k = client_of(bus);
    if (k && k->st == CS_STOPPED) return HANDS_E_STOPPED;
    if (k && strcmp(k->name, clean)) return HANDS_E_ARGS;      /* one name per connection */
    if (!k) {
        for (int i = 0; i < HANDS_CLIENTS && !k; i++) if (S.c[i].st == CS_FREE) k = &S.c[i];
        if (!k) return HANDS_E_BUSY;
        memset(k, 0, sizeof *k);
        k->conn = ++S.conn_seq;
        snprintf(k->bus, sizeof k->bus, "%s", bus);
        snprintf(k->name, sizeof k->name, "%s", clean);
        snprintf(k->exe, sizeof k->exe, "%s", exe && exe[0] == '/' && hands_text_ok(exe, strlen(exe), HANDS_EXE_MAX - 1, 0) ? exe : "");
        k->token = token && !S.qa && !S.hold;   /* after a stop the token asks like anyone (hands_hold) */
        /* the kind is what lord-server verified (handsbus.c: the program that started lordos-mcp), never the name the
         * connection reports: that stays a label for the person. Only the private QA desktop, where every level is the
         * desktop's own, still words its log by the name */
        k->kind = S.qa ? hands_kind_of(clean) : k->token && kind == HANDS_K_CLAUDE ? kind : HANDS_K_OTHER;
        /* no connection is ever Alma, on the QA desktop either: only lord-server's own client is (hands.h "Alma") */
        if (k->kind == HANDS_K_ALMA) k->kind = HANDS_K_OTHER;
        snprintf(k->parent, sizeof k->parent, "%s", parent && parent[0] == '/' && hands_text_ok(parent, strlen(parent), HANDS_EXE_MAX - 1, 0) ? parent : "");
        snprintf(k->via, sizeof k->via, "%s", via && hands_text_ok(via, strlen(via), HANDS_VIA_MAX - 1, 0) ? via : "");
        /* without the token every new connection asks: a grant is never a name's */
        k->st = (S.qa || k->token) ? CS_GRANTED : CS_ASKING;
        if (k->token || S.qa) audit_connect(k); /* one the person answers is logged at their yes (hands_answer) */
        /* the event says the kind the connection really has: "other" without the token, whatever it calls itself */
        if (k->st == CS_GRANTED) ev_kind("agent-connected", "agent", hands_kind_word(k->kind));
        if (k->st == CS_GRANTED) { S.busy = 1; S.busy_at = now(); }     /* a new agent: the banner whole */
        log_call(k->kind, HANDS_C_HELLO, 0, k->st == CS_GRANTED ? HANDS_OK : k->st == CS_DENIED ? HANDS_E_DENIED : HANDS_E_ASKING, 0);
        tell();
    }
    return k->st == CS_GRANTED ? HANDS_OK : k->st == CS_DENIED ? HANDS_E_DENIED : k->st == CS_STOPPED ? HANDS_E_STOPPED : HANDS_E_ASKING;
}

/* SetLevel: a connection asks for a lower level than its ceiling, in any state (before the person's answer too: the
 * prompt then shows the level it will get). Asking for more than the ceiling changes nothing; a later call may only go
 * lower still, never back up (a connection that tied its own hands stays tied: what read a hostile page can't untie it). */
int hands_set_level(const char *bus, int level, char **out) {
    if (out) *out = NULL;
    Client *k = client_of(bus);
    if (!S.h) return HANDS_E_FAILED;
    if (!S.on) return HANDS_E_OFF;
    if (!k) return HANDS_E_ARGS;                /* Hello first */
    if (level < HANDS_L_READONLY || level > HANDS_L_FULL) return HANDS_E_ARGS;
    int before = level_of(k);
    if (!k->asked || level < k->asked) k->asked = level;
    char t[128];
    snprintf(t, sizeof t, "{\"level\":\"%s\",\"ceiling\":\"%s\"}", hands_level_word(level_of(k)), hands_level_word(hands_level_ceiling(k->kind)));
    if (out) *out = strdup(t);
    /* in the person's log only when it changed something for a connection they allowed (a program nobody allowed can't
     * fill the log) */
    if (level_of(k) != before) {
        log_call(k->kind, HANDS_C_LEVEL, 0, HANDS_OK, 0);
        if (k->st == CS_GRANTED) {
            unsigned tr = S.tr;
            char ta = S.t_app[0], tro = S.t_role[0], tn = S.t_name[0];
            S.tr = 0; S.t_app[0] = S.t_role[0] = S.t_name[0] = 0;
            {
                __typeof__(RC) rcw = RC;
                HandsReq lr;
                memset(&lr, 0, sizeof lr);
                lr.call = HANDS_C_LEVEL;
                lr.mode = level_of(k);
                if (!RC.have) { RC.have = 1; RC.r = &lr; RC.bus = bus; RC.t0 = now(); RC.ev0 = handsev_last(); }
                audit(k->kind, level_of(k), HANDS_C_LEVEL, 0, HANDS_OK, 0);
                RC = rcw;
            }
            S.tr = tr; S.t_app[0] = ta; S.t_role[0] = tro; S.t_name[0] = tn;
        }
        tell();
    }
    return HANDS_OK;
}

void hands_gone(const char *bus) {
    Client *k = client_of(bus);
    if (!k) return;
    if (S.P.on && !strcmp(S.P.bus, bus)) plan_end(HANDS_E_STOPPED, 0, NULL, 0);     /* no one to answer */
    if (A.on && !strcmp(A.bus, bus)) approve_end(HANDS_E_STOPPED, 0, 0);
    if (T.on && !strcmp(T.bus, bus)) turn_end("stopped", 0, 0);
    if (G.on && !strcmp(G.bus, bus)) grant_end("gone");
    if (!strcmp(T.left_bus, bus)) T.left_bus[0] = 0;
    hdr_drop_conn(&S.dr_open, k->conn);
    if (k->st == CS_GRANTED) ev_kind("agent-left", "agent", hands_kind_word(k->kind));
    memset(k, 0, sizeof *k);
    if (!hands_active()) cur(HANDS_CUR_HIDE, 0, 0, 0, 0);
    tell();
}

void hands_lost(void) {
    alma_close(HANDS_E_STOPPED);
    if (S.P.on) plan_end(HANDS_E_STOPPED, 0, NULL, 0);
    if (A.on) approve_end(HANDS_E_STOPPED, 0, 0);
    if (T.on) turn_end("stopped", 0, 0);
    if (G.on) grant_end("gone");
    T.left_bus[0] = 0;
    hdr_clear(&S.dr_open);
    memset(S.c, 0, sizeof S.c);
    cur(HANDS_CUR_HIDE, 0, 0, 0, 0);
    tell();
}

static int is_input(int call) {
    return call == HANDS_C_POINTER || call == HANDS_C_SCROLL || call == HANDS_C_KEY || call == HANDS_C_TYPE ||
           call == HANDS_C_SETVALUE || call == HANDS_C_OPENAPP || call == HANDS_C_OPENPATH || call == HANDS_C_CLOSE;
}

int hands_may(const char *bus, int call) {
    if (!S.h) return HANDS_E_FAILED;
    if (!S.on) return HANDS_E_OFF;
    Client *k = client_of(bus);
    if (!k) return HANDS_E_DENIED;                  /* Hello first */
    if (k->st == CS_ASKING) return HANDS_E_ASKING;
    if (k->st == CS_DENIED) return HANDS_E_DENIED;
    if (k->st == CS_STOPPED) return HANDS_E_STOPPED;
    /* the person's turn: every agent only waits (reads, pictures and Status too: what the person does now is theirs) */
    if (T.on && call != HANDS_C_HANDOFF && call != HANDS_C_HANDOFF2) return HANDS_E_TURN;
    /* an approval waits for the person: no agent acts meanwhile (reads go on) */
    if (A.on && (is_input(call) || call == HANDS_C_HANDOFF || call == HANDS_C_HANDOFF2)) return HANDS_E_BUSY;
    double t = now();
    if (is_input(call) && !S.qa && S.person_seen && t - S.person < HANDS_YIELD_MS) return HANDS_E_ACTIVE;
    int ok = 1;
    if (call == HANDS_C_SHOT) ok = hands_rate_take(&S.shot, t, 2, 4);
    else if (is_input(call)) ok = hands_rate_take(&S.input, t, 8, 16);
    else ok = hands_rate_take(&S.read, t, 10, 20);
    return ok ? HANDS_OK : HANDS_E_RATE;
}

/* ---- the calls ---- */

static void allow_json(Jb *b) {
    jb_s(b, "\"allow\":[");
    for (int i = 0; i < S.nallow; i++) { if (i) jb_s(b, ","); jb_q(b, S.allow[i]); }
    jb_s(b, "]");
    /* the lent window, for its agent's calls only (the shell's reader, resolve, focus and set_value lend its person-only
     * surfaces then) */
    if (G.on && G.live) { jb_s(b, ",\"grant\":"); jb_q(b, G.window); jb_s(b, ",\"grantKey\":"); jb_q(b, G.key); }
    /* the call's agent is at level `full`: the shell reads and reaches the person-only surfaces for it (marked), never
     * the 'never' ones */
    if (hands_open_now()) jb_s(b, ",\"open\":true");
}

/* the shell's answer to op: 0 with its JSON in *d, or an error (its word into *why) */
static int ask(const char *op, Jb *args, JDoc *d, int *why) {
    char *a = jb_take(args);
    char *r = shell_call(op, a);
    free(a);
    memset(d, 0, sizeof *d);
    if (!r) return HANDS_E_FAILED;
    int bad = json_parse(r, strlen(r), d, NULL, 0) || !d->root || d->root->type != J_OBJ;
    free(r);
    if (bad) { json_free(d); return HANDS_E_FAILED; }
    const char *e = json_str(d->root, "error");
    if (!e) return HANDS_OK;
    int code = HANDS_E_FAILED;
    if (!strcmp(e, "not-found")) code = HANDS_E_NOTFOUND;
    for (int w = 1; w < HANDS_WHY_COUNT; w++) if (!strcmp(e, WHY[w])) { code = HANDS_E_REFUSED; *why = w; }
    json_free(d);
    return code;
}

/* a call to the shell whose JSON answer goes back to the agent as it is */
static int shell_pass(const char *op, Jb *args, char **out, int *why) {
    char *a = jb_take(args);
    char *r = shell_call(op, a);
    free(a);
    if (!r) return HANDS_E_FAILED;
    JDoc d;
    if (json_parse(r, strlen(r), &d, NULL, 0) || !d.root || d.root->type != J_OBJ) { free(r); return HANDS_E_FAILED; }
    const char *e = json_str(d.root, "error");
    int code = HANDS_OK;
    if (e) {
        code = HANDS_E_FAILED;
        if (!strcmp(e, "not-found")) code = HANDS_E_NOTFOUND;
        for (int w = 1; w < HANDS_WHY_COUNT; w++) if (!strcmp(e, WHY[w])) { code = HANDS_E_REFUSED; *why = w; }
    } else {
        const char *t = json_str(d.root, "text");
        *out = t ? strdup(t) : NULL;
    }
    json_free(&d);
    if (code == HANDS_OK && !*out) *out = r;
    else free(r);
    return code;
}

/* ---- an isolated system app's own nodes (docs/HANDS.md "Isolated apps") ----
 * The shell holds only stand-ins for them; where one is now, whether it is covered, secret or final, and setting a
 * field's value are asked of the app's own engine through the host (the broker, after the app has taken the agent's
 * last input). No answer: the app is not settled (fail closed). An error word the app gives is one of a closed list. */
static int app_error(const char *e, int *why) {
    static const struct { const char *word; int why; } MAP[] = {
        { "stale-ref", HANDS_WHY_STALE }, { "obscured", HANDS_WHY_OBSCURED }, { "hidden-from-agent", HANDS_WHY_DENIED_NODE },
        { "password", HANDS_WHY_PASSWORD }, { "final-action", HANDS_WHY_FINAL }, { "not-editable", HANDS_WHY_NOT_EDITABLE },
        { "no-window", HANDS_WHY_STALE },
        /* the control's own setter made a call that is refused to an agent's input (hands.refused), as its click would */
        { "person-only", HANDS_WHY_NEVER },
    };
    for (size_t i = 0; i < sizeof MAP / sizeof MAP[0]; i++) if (!strcmp(e, MAP[i].word)) { *why = MAP[i].why; return HANDS_E_REFUSED; }
    return HANDS_E_FAILED;
}
/* the app's answer to one question, parsed: HANDS_OK and d (the caller frees it), or the refusal */
static int app_ask_doc(int node, const char *ask, JDoc *d, double *ox, double *oy, int *why) {
    memset(d, 0, sizeof *d);
    if (node <= 0 || !S.h || !S.h->app_ask) { *why = HANDS_WHY_STALE; return HANDS_E_REFUSED; }
    char *r = S.h->app_ask(node, ask, ox, oy);
    if (!r) { *why = HANDS_WHY_SETTLING; return HANDS_E_REFUSED; }
    int bad = json_parse(r, strlen(r), d, NULL, 0) || !d->root || d->root->type != J_OBJ;
    free(r);
    if (bad) { json_free(d); memset(d, 0, sizeof *d); return HANDS_E_FAILED; }
    const char *e = json_str(d->root, "error");
    if (!e) return HANDS_OK;
    int rc = app_error(e, why);
    json_free(d);
    memset(d, 0, sizeof *d);
    return rc;
}
/* a role as an app's engine says it for the record: a lowercase word; a window or a surface is never an app's to name */
static int app_role_ok(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (!n || n > 23) return 0;
    for (size_t i = 0; i < n; i++) if (s[i] < 'a' || s[i] > 'z') return 0;
    return strcmp(s, "window") && strcmp(s, "app");
}
static int app_resolve(int node, double ref, double box[4], int *secure, int *final, int *why) {
    memset(&S.ra, 0, sizeof S.ra);
    if (!(ref >= 1 && ref <= 999999999) || ref != (double)(long)ref) { *why = HANDS_WHY_STALE; return HANDS_E_REFUSED; }
    char q[64];
    snprintf(q, sizeof q, "\"op\":\"resolve\",\"ref\":%ld", (long)ref);
    JDoc d;
    double ox = 0, oy = 0;
    int rc = app_ask_doc(node, q, &d, &ox, &oy, why);
    if (rc) return rc;
    double x = json_num(d.root, "x", -1), y = json_num(d.root, "y", -1), w = json_num(d.root, "w", 0), h = json_num(d.root, "h", 0);
    *secure = json_bool(d.root, "secure", 0);
    *final = json_bool(d.root, "final", 0);
    /* what the control is, for the audit trail's record (never given back to the agent): the role and the accessible
     * name the app's own tree gives it. Checked again here: a closed alphabet for the role, a clean line for the name;
     * no name of a secret field or of a control in a person-only surface (the record would drop it anyway). */
    int person = json_bool(d.root, "person", 0);
    char role[24] = "", name[HANDS_REC_NAME_MAX + 1] = "";
    const char *ro = json_str(d.root, "role"), *nm = json_str(d.root, "name");
    if (app_role_ok(ro)) snprintf(role, sizeof role, "%s", ro);
    if (nm && nm[0] && !*secure && !person && clean_text(nm, name, sizeof name, HANDS_REC_NAME_MAX)) name[0] = 0;
    json_free(&d);
    /* a box inside a window: nothing an app says puts the agent's pointer far from its own surface (the gate then checks
     * that the point hits that very surface: same_target) */
    if (!(x >= 0 && y >= 0 && w >= 1 && h >= 1 && x <= 32767 && y <= 32767 && w <= 32767 && h <= 32767)) { *why = HANDS_WHY_STALE; return HANDS_E_REFUSED; }
    box[0] = ox + x; box[1] = oy + y; box[2] = w; box[3] = h;
    S.ra.have = 1;
    S.ra.person = person;
    memcpy(S.ra.role, role, sizeof S.ra.role);
    memcpy(S.ra.name, name, sizeof S.ra.name);
    memcpy(S.ra.box, box, sizeof S.ra.box);
    return HANDS_OK;
}
/* read and find: the surfaces of the window that may be an isolated app's (the shell's "apps"), each app's own tree
 * asked for, and the answers given to the shell as ,"apps":[{"node","ox","oy","r"}] (r: the app's JSON as a string the
 * shell parses and checks field by field: sdk/handsappmodel.js). A surface with no answer stays one plain `app` line. */
#define HANDS_APPS_MAX 8
static void apps_json(Jb *out, const char *window, int interactive, int depth) {
    if (!S.h || !S.h->app_ask) return;
    Jb a = { 0 };
    jb_s(&a, "{\"window\":");
    jb_q(&a, window);
    jb_s(&a, ",");
    allow_json(&a);
    jb_s(&a, "}");
    JDoc d;
    int w = 0;
    if (ask("apps", &a, &d, &w)) return;
    int nodes[HANDS_APPS_MAX], n = 0;
    const JVal *l = json_get(d.root, "nodes");
    for (const JVal *v = l && l->type == J_ARR ? l->kid : NULL; v && n < HANDS_APPS_MAX; v = v->next)
        if (v->type == J_NUM && v->num > 0 && v->num < 1e9) nodes[n++] = (int)v->num;
    json_free(&d);
    int any = 0;
    for (int i = 0; i < n; i++) {
        char q[96];
        snprintf(q, sizeof q, "\"op\":\"tree\",\"filter\":\"%s\",\"depth\":%d", interactive ? "interactive" : "all",
                 depth >= 1 && depth <= HANDS_DEPTH_MAX ? depth : 30);
        double ox = 0, oy = 0;
        char *r = S.h->app_ask(nodes[i], q, &ox, &oy);
        if (!r) continue;
        char t[64];
        jb_s(out, any ? "," : ",\"apps\":[");
        snprintf(t, sizeof t, "{\"node\":%d,\"ox\":", nodes[i]);
        jb_s(out, t);
        jb_num(out, ox);
        jb_s(out, ",\"oy\":");
        jb_num(out, oy);
        jb_s(out, ",\"r\":");
        jb_q(out, r);
        jb_s(out, "}");
        free(r);
        any = 1;
    }
    if (any) jb_s(out, "]");
}

/* ---- what of an isolated system app an agent's press or key reaches (HI-1, QA Round 13) ----
 * The pointer gate's own checks see only lord-server's surface node for an isolated app's window: no mark of the app's
 * reaches them, so a final control (Mail's Discard of a recovered draft) was pressed by its coordinates while a click by
 * its ref was refused. The app's own `tree` (the closed question read and find already ask) says every control in sight
 * with its box and its final and person-only marks; the gate refuses a press on any of them whose box holds the point,
 * and a key while one with the keyboard is final. No answer in time, a malformed one, a cut tree: refused. An app's
 * answer only ever adds a refusal: what lord-server's own rules refuse stays refused whatever it says. */
int hands_app_hit(const char *json, size_t len, int keys, double px, double py, int *fin, int *person) {
    *fin = *person = 0;
    if (!json || !len) return -1;
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0) || !d.root || d.root->type != J_OBJ) { json_free(&d); return -1; }
    const JVal *e = json_get(d.root, "e"), *cut = json_get(d.root, "cut"), *deep = json_get(d.root, "deep");
    const JVal *kf = json_get(d.root, "kf"), *kp = json_get(d.root, "kp"), *kn = json_get(d.root, "kn");
    int rc = 0;
    /* `cut` (the line or size limit) and `deep` (the depth limit left something unwalked) always said and false: a final
     * control could be among what is missing. For the keys, `kf` and `kp` (the key's own target, or anything in the dialog
     * that owns the keys, is final / in a person-only surface, whether or not it is a line here) always said too. */
    if (json_str(d.root, "error") || !e || e->type != J_ARR || !cut || cut->type != J_BOOL || cut->num != 0 ||
        !deep || deep->type != J_BOOL || deep->num != 0) rc = -1;
    if (!rc && keys) {
        if (!kf || kf->type != J_BOOL || !kp || kp->type != J_BOOL || !kn || kn->type != J_BOOL) rc = -1;
        else {
            if (kf->num != 0) *fin = 1;
            if (kp->num != 0) *person = 1;
            if (kn->num != 0) *fin = *person = 2;   /* out of reach at every level (protected, handsDeny never) */
        }
    }
    for (const JVal *row = rc ? NULL : e->kid; row; row = row->next) {
        if (row->type != J_ARR || row->len < 11) { rc = -1; break; }
        const JVal *v[11];
        int i = 0;
        for (const JVal *k = row->kid; k && i < 11; k = k->next) v[i++] = k;
        int ok = i == 11;
        for (int j = 5; ok && j <= 8; j++) ok = v[j]->type == J_NUM && v[j]->num > -1e6 && v[j]->num < 1e6;
        if (ok) ok = v[10]->type == J_NUM && v[10]->num >= 0 && v[10]->num <= 255 && v[10]->num == (double)(int)v[10]->num;
        if (!ok) { rc = -1; break; }
        int fl = (int)v[10]->num;
        double x = v[5]->num, y = v[6]->num, w = v[7]->num, h = v[8]->num;
        /* a box grown by a point each way: the app rounds its boxes, and an extra point refused is harmless */
        int here = keys ? !!(fl & (HANDS_AF_FOCUSED | HANDS_AF_KEY)) : (px >= x - 1 && py >= y - 1 && px < x + w + 1 && py < y + h + 1);
        if (!here) continue;
        /* never lowered: kn's 2 (out of reach at every level) stays 2 */
        if ((fl & HANDS_AF_FINAL) && *fin < 1) *fin = 1;
        if ((fl & HANDS_AF_PERSON) && *person < 1) *person = 1;
    }
    json_free(&d);
    if (rc) *fin = *person = 0;
    return rc;
}
/* the gate's question to the app (keys 0: what is at the desktop point x, y; 1: what has the keys). 0 free (the final
 * step at `full`: reached, danger, logged), or HANDS_E_REFUSED and *why */
static int app_gate(int keys, double x, double y, int *why) {
    int an = S.h->app_window ? S.h->app_window(x, y, keys) : 0;
    if (!an) return 0;
    if (an < 0 || !S.h->app_ask) { *why = HANDS_WHY_SETTLING; return HANDS_E_REFUSED; }
    double ox = 0, oy = 0;
    char q[96];
    snprintf(q, sizeof q, "\"op\":\"tree\",\"filter\":\"all\",\"depth\":%d", HANDS_DEPTH_MAX);
    char *r = S.h->app_ask(an, q, &ox, &oy);
    if (!r) { *why = HANDS_WHY_SETTLING; return HANDS_E_REFUSED; }
    int fin = 0, person = 0;
    int bad = hands_app_hit(r, strlen(r), keys, x - ox, y - oy, &fin, &person);
    free(r);
    if (bad) { *why = HANDS_WHY_SETTLING; return HANDS_E_REFUSED; }
    if (fin == 2) { *why = HANDS_WHY_NEVER; return HANDS_E_REFUSED; }
    if (fin) {
        if (!hands_open_now()) { *why = HANDS_WHY_FINAL; return HANDS_E_REFUSED; }
        S.tr |= HANDS_TR_FINAL;
    }
    /* a person-only surface of the app: the person's below `full` (its marked boxes refuse it too); at `full` danger */
    if (person) {
        if (!hands_open_now()) { *why = HANDS_WHY_DENIED_NODE; return HANDS_E_REFUSED; }
        S.tr |= HANDS_TR_PERSON;
    }
    return 0;
}

/* where a ref is: its node, the centre of its box, and whether it is a secret field */
static int resolve(const char *ref, int *node, double *x, double *y, double box[4], int *secure, int *why) {
    Jb a = { 0 };
    jb_s(&a, "{\"ref\":");
    jb_q(&a, ref);
    jb_s(&a, ",");
    allow_json(&a);
    jb_s(&a, "}");
    JDoc d;
    S.ref_final = 0;
    memset(&S.ra, 0, sizeof S.ra);
    int r = ask("resolve", &a, &d, why);
    if (r) return r;
    const JVal *app = json_get(d.root, "app");
    if (app && app->type == J_OBJ) {
        /* a node of an isolated system app: its own engine says where it is now (and whether it still is) */
        int an = (int)json_num(app, "node", 0);
        double ar = json_num(app, "ref", 0);
        json_free(&d);
        double ab[4] = { 0 };
        int asec = 0, afin = 0;
        if ((r = app_resolve(an, ar, ab, &asec, &afin, why))) return r;
        *node = an;
        if (secure) *secure = asec;
        S.ref_final = afin;
        if (ab[2] < 1 || ab[3] < 1) return HANDS_E_NOTFOUND;
        if (box) { box[0] = ab[0]; box[1] = ab[1]; box[2] = ab[2]; box[3] = ab[3]; }
        *x = ab[0] + ab[2] / 2;
        *y = ab[1] + ab[3] / 2;
        return HANDS_OK;
    }
    *node = (int)json_num(d.root, "node", 0);
    /* 1: a secret field ("password"); 2: another place that is the person's ("hidden-from-agent": the shell's `field`
     * says which; a shell that doesn't say is taken at the stricter word, as before) */
    if (secure) *secure = json_bool(d.root, "secure", 0) ? (json_bool(d.root, "field", 1) ? 1 : 2) : 0;
    double bx = json_num(d.root, "x", -1), by = json_num(d.root, "y", -1), bw = json_num(d.root, "w", 0), bh = json_num(d.root, "h", 0);
    json_free(&d);
    if (*node <= 0 || bw < 1 || bh < 1) return HANDS_E_NOTFOUND;
    if (box) { box[0] = bx; box[1] = by; box[2] = bw; box[3] = bh; }
    *x = bx + bw / 2;
    *y = by + bh / 2;
    return HANDS_OK;
}

/* the app of what is at node (its window's, or the window in front for the bar and the menus) is in the allowlist */
/* a word of a closed alphabet from the shell's answer into out, or "" */
static void take_word(const JVal *o, const char *key, char *out, size_t n) {
    const char *v = o ? json_str(o, key) : NULL;
    out[0] = 0;
    if (v && word_ok(v, n - 1)) snprintf(out, n, "%s", v);
}
/* (QA Round 15, AW-1) the shell's word for what an input lands on, for the approval prompt's words only (sdk/handsmodel.js
 * typedIntoWord): one of four closed words, else "" (the prompt's generic words). It decides nothing. */
static void take_into(const JVal *o) {
    static const char *const words[] = { "terminal", "android", "machine", "linux" };
    const char *v = o ? json_str(o, "into") : NULL;
    S.t_into[0] = 0;
    for (size_t i = 0; v && i < sizeof words / sizeof words[0]; i++) if (!strcmp(v, words[i])) snprintf(S.t_into, sizeof S.t_into, "%s", words[i]);
}
/* for the audit trail's record: the window an input lands on (its id, kind and title, as the shell's answer says;
 * no title of a person-only window) and the control's name and box (label: any role's, not only the old log's) */
static void rw_take(const JVal *o, const char *label, const char *boxkey) {
    memset(&S.rw, 0, sizeof S.rw);
    if (!o) return;
    take_word(o, "win", S.rw.win, sizeof S.rw.win);
    take_word(o, "wkind", S.rw.wkind, sizeof S.rw.wkind);
    const char *ti = json_str(o, "title"), *nm = label ? json_str(o, label) : NULL;
    if (ti) clean_text(ti, S.rw.title, sizeof S.rw.title, HANDS_REC_TITLE_MAX);
    if (nm) clean_text(nm, S.rw.name, sizeof S.rw.name, HANDS_REC_NAME_MAX);
    const JVal *b = json_get(o, boxkey);
    if (b && b->type == J_ARR && b->len == 4) {
        int i = 0, ok = 1;
        for (const JVal *v = b->kid; v && i < 4; v = v->next, i++) {
            if (v->type != J_NUM || !(v->num > -1e6 && v->num < 1e6)) ok = 0;
            else S.rw.box[i] = v->num;
        }
        S.rw.has_box = ok && S.rw.box[2] > 0 && S.rw.box[3] > 0;
    }
}
static int allowlist_node(int node, int *why) {
    Jb a = { 0 };
    char t[64];
    snprintf(t, sizeof t, "{\"node\":%d,", node);
    jb_s(&a, t);
    allow_json(&a);
    jb_s(&a, "}");
    JDoc d;
    int r = ask("target", &a, &d, why);
    if (r) return r;
    int ok = json_bool(d.root, "allowed", 0);
    /* what the action lands on, for the person's log: the window's app, the control's role and, for a control, its name
     * (hands_act_line keeps a name only for the roles that are controls) */
    /* a click that may run something in a terminal: a middle click on one (it pastes), any click on a terminal's menus
     * (Paste) or on a Linux terminal emulator's window (its menus are its own) */
    if (S.cur_call == HANDS_C_POINTER && S.cur_action != HANDS_P_HOVER &&
        (json_bool(d.root, "termAct", 0) || (S.cur_action == HANDS_P_MIDDLE && (json_bool(d.root, "terminal", 0) || json_bool(d.root, "code", 0)))))
        S.tr |= HANDS_TR_TERMINAL;
    /* a value set from outside in a terminal's window (its preferences' "text sent at start", a profile's command): it
     * would run later without ever being typed */
    if (S.cur_call == HANDS_C_SETVALUE && (json_bool(d.root, "termAct", 0) || json_bool(d.root, "terminal", 0) || json_bool(d.root, "code", 0))) S.tr |= HANDS_TR_TERMINAL;
    /* a drag that ends on a place that runs what it is given (a terminal, a Linux app's window, a machine's console:
     * the shell's "code"): the drop is a paste there */
    if (S.cur_call == HANDS_C_POINTER && S.cur_action == HANDS_P_DRAG && S.gate_end &&
        (json_bool(d.root, "code", 0) || json_bool(d.root, "terminal", 0) || json_bool(d.root, "termAct", 0)))
        S.tr |= HANDS_TR_TERMINAL;
    take_word(d.root, "app", S.t_app, sizeof S.t_app);
    take_into(d.root);
    take_word(d.root, "role", S.t_role, sizeof S.t_role);
    const char *nm = json_str(d.root, "name");
    S.t_name[0] = 0;
    if (nm && hands_log_role_named(S.t_role)) clean_text(nm, S.t_name, sizeof S.t_name, HANDS_LOG_NAME_MAX);
    rw_take(d.root, "label", "tbox");
    json_free(&d);
    if (S.nallow && !ok) { *why = HANDS_WHY_ALLOWLIST; return HANDS_E_REFUSED; }
    return HANDS_OK;
}
/* The ref was a control of an isolated app: the shell saw only the app's surface there (role `app`, the whole surface's
 * box, no name). The record names the control as the app's own engine did when it resolved the ref, exactly as for a
 * native window (QA ws219, AUD-1). The window (its id, kind, title and app) stays the shell's word. */
static void ref_app_target(void) {
    if (!S.ra.have) return;
    if (S.ra.role[0]) memcpy(S.t_role, S.ra.role, sizeof S.t_role);
    snprintf(S.rw.name, sizeof S.rw.name, "%s", S.ra.name);
    S.t_name[0] = 0;
    if (S.ra.name[0] && hands_log_role_named(S.t_role)) clean_text(S.ra.name, S.t_name, sizeof S.t_name, HANDS_LOG_NAME_MAX);
    memcpy(S.rw.box, S.ra.box, sizeof S.rw.box);
    S.rw.has_box = S.ra.box[2] > 0 && S.ra.box[3] > 0;
}

/* ---- the gate: every action passes here (pointer, drag, scroll, set-value, keys, typing) ----
 * GATE_POINT: a place on the screen and, when a ref named it, that ref's own node: inside the desktop; not the system
 * band, a protected or handsDeny node or an authentication prompt (the ref's node and the node hit there both); the ref
 * really under the point (not covered by something else); never a secret field; in the allowlist. GATE_KEYS: where a
 * key would go now: no prompt, protected window, password field or app outside the allowlist. A screenshot has its own
 * checks (do_shot) on top of the same node places. */
enum { GATE_POINT = 1, GATE_KEYS = 2 };
typedef struct {
    double x, y;
    int ref_node;               /* 0: a bare point */
    int secure;                 /* the shell's resolve: 1 the ref is a secret field, 2 it is in another place no agent reaches */
    int pointer;                /* the pointer moves: refused while a pointer lock holds it */
    int node;                   /* out: the node hit */
    double bw, bh;              /* out: the ref's box (a glide's target size), 0 a bare point */
    int act;                    /* a click, a drag's start or set_value: never on a control marked final (handsFinal) */
    int ref_final;              /* the ref is an isolated app's control its own engine marked final */
    int ref_app;                /* the ref is an isolated app's control (S.ra says what it is) */
} Gate;

/* HANDS_NF_* of a node through the host (0 without one) */
static int nflags(int node) { return node > 0 && S.h && S.h->node_flags ? S.h->node_flags(node) : 0; }
/* a final control's refusal: its own reason when it says one (a launcher's row of an app only the person opens) */
static int nf_final_why(int fl) { return fl & HANDS_NF_WHY_NEVER ? HANDS_WHY_NEVER : fl & HANDS_NF_WHY_HIDDEN ? HANDS_WHY_DENIED_NODE : HANDS_WHY_FINAL; }
/* the request activates what is under it (a click, a drag's start, set_value), unlike a hover or a scroll */
static int activates(const HandsReq *r) {
    return r->call == HANDS_C_SETVALUE || (r->call == HANDS_C_POINTER && r->action != HANDS_P_HOVER);
}

/* the agent cursor: where it is, and what the person sees of an action (HANDS_CUR_*). It stays on the screen while the
 * session does (handscur.h): only the session's end hides it (Stop, the panic key, the lock, Hands off, the last agent
 * gone); the person's turn only dims it (REST), and an action or the turn coming back brings it back. */
static void cur(int what, double x, double y, double w, double h) {
    if (!S.h || !S.h->cursor) return;
    int unhush = 0;
    if (what == HANDS_CUR_HIDE) {
        S.cur_hush = 0;                 /* the session's end (or the eye, which sets it again right after) */
        if (!S.cur_shown) return;
        S.cur_shown = 0;
    } else if (what == HANDS_CUR_REST) {
        if (!S.cur_shown) return;
    } else {
        if (what != HANDS_CUR_PULSE) { S.cx = x; S.cy = y; }
        S.cur_shown = 1;
        unhush = S.cur_hush;            /* the agent acts again: the cursor the person hid shows by itself */
        S.cur_hush = 0;
    }
    S.h->cursor(what, x, y, w, h);
    if (unhush) tell();                 /* the banner's eye back to "shown" */
}

/* the banner's eye (person-only: hands_native_guard "hands.hideCursor"): the agent's idle cursor fades out now and shows
 * again at its next action. Never while something is delivered for the agent. 0, or -1 (refused, or no cursor shown) */
int hands_cursor_hide(void) {
    if (hands_delivering() || !S.cur_shown) return -1;
    cur(HANDS_CUR_HIDE, 0, 0, 0, 0);
    S.cur_hush = 1;
    tell();
    return 0;
}
/* where the cursor rests while it types: inside the field's end (its box from the shell's focus), else where it is */
static void type_spot(double *x, double *y) {
    if (S.fbox[2] >= 4 && S.fbox[3] >= 4) {
        double in = S.fbox[2] > 40 ? 14 : S.fbox[2] / 3;
        *x = S.fbox[0] + S.fbox[2] - in;
        *y = S.fbox[1] + S.fbox[3] * 0.7;
    } else { *x = S.cx; *y = S.cy; }
}
static void pulse(void) {
    double x, y;
    type_spot(&x, &y);
    /* never shown yet and no field known: it appears where the person's pointer is, not in a corner */
    if (!S.cur_shown && !(S.fbox[2] >= 4) && !(S.h->pointer_at && S.h->pointer_at(&x, &y))) return;
    if ((!S.P.on || !S.cur_shown) && (x != S.cx || y != S.cy || !S.cur_shown)) cur(HANDS_CUR_MOVE, x, y, 0, 0);
    cur(HANDS_CUR_PULSE, S.fbox[0], S.fbox[1], S.fbox[2], S.fbox[3]);
}

/* ---- Android apps (hands.h, handsdroid.h) ---- */

void hands_droid_set(int other, int claude, const HandsDroidAlways *a, int n) {
    if (!!other != S.dr_on[HANDS_K_OTHER] || !!claude != S.dr_on[HANDS_K_CLAUDE]) hdr_clear(&S.dr_open);
    S.dr_on[HANDS_K_OTHER] = !!other;
    S.dr_on[HANDS_K_CLAUDE] = !!claude;
    S.dr_nalways = 0;
    for (int i = 0; a && i < n && S.dr_nalways < HDR_ALWAYS; i++) S.dr_always[S.dr_nalways++] = a[i];
    tell();
}
/* the person's yes to this app for the agent whose call runs now: 1 (*ask: before each action), 0 not asked yet, -1 no */
static int droid_allowed(int *ask) {
    int r = hdr_find(&S.dr_open, S.ctx_conn, S.dr.pkg, S.dr.win, ask, now());
    if (r) return r;
    for (int i = 0; i < S.dr_nalways; i++)
        if (S.dr_always[i].kind == S.ctx_kind && !strcmp(S.dr_always[i].pkg, S.dr.pkg)) { *ask = S.dr_always[i].ask; return 1; }
    return 0;
}
/* The Android window an input lands on (keys: that has the keyboard), after the other gates: S.dr. Any input there is
 * danger (HANDS_TR_ANDROID) in place of the shell's word for a Linux app's window, except where that word stands: a
 * middle click, a value from outside, an app that runs commands or installs apps. Android's own screens refuse at every
 * level. A client that only calls itself "waydroid.…" is not here: it stays any Linux app's window. */
static int droid_gate(int keys, double x, double y, unsigned tr0, int *why) {
    memset(&S.dr, 0, sizeof S.dr);
    if (!S.h->droid_at || !is_input(S.cur_call) || !S.h->droid_at(x, y, keys, &S.dr)) { S.dr.is = 0; return 0; }
    int cls = S.dr.is == 1 ? hdr_class(S.dr.pkg) : HDR_PERSON;
    int paste = S.cur_call == HANDS_C_SETVALUE || (S.cur_call == HANDS_C_POINTER && S.cur_action == HANDS_P_MIDDLE);
    int look = S.cur_call == HANDS_C_SCROLL || (S.cur_call == HANDS_C_POINTER && S.cur_action == HANDS_P_HOVER);
    if (!keys && !S.gate_end) { S.dr_x = x; S.dr_y = y; }
    unsigned shell_tr = S.tr;
    if (!paste) S.tr = tr0 | (S.tr & ~(unsigned)HANDS_TR_TERMINAL);
    if ((cls == HDR_CODE || cls == HDR_INSTALL) && !look) S.tr |= HANDS_TR_TERMINAL;
    S.tr |= HANDS_TR_ANDROID;
    if (keys && !(S.tr & HANDS_TR_TERMINAL)) S.t_role[0] = 0;
    if (S.dr.is == 1) snprintf(S.t_app, sizeof S.t_app, "%.*s", HANDS_ID_MAX, S.dr.pkg);    /* the log names the app */
    if (cls == HDR_PERSON || (!(S.cur_call == HANDS_C_POINTER && S.cur_action == HANDS_P_HOVER) && S.h->droid_busy && S.h->droid_busy())) { *why = HANDS_WHY_NEVER; return HANDS_E_REFUSED; }
    /* what is drawn in it, not only whose window it is */
    if (S.dr.own != 1) { *why = S.dr.own < 0 ? HANDS_WHY_DROID_OVER : HANDS_WHY_DROID_BLIND; return HANDS_E_REFUSED; }
    /* Alma has no switch and gets nothing new here: the person's card for each step, and the shell's word for the window */
    if (AL.ctx) S.tr = shell_tr;
    return 0;
}
/* levels `approve` and `full` and an Android app: the switch, the app and, at `approve`, the action (hands.h) */
static int droid_risk(int *why) {
    int full = S.level == HANDS_L_FULL;
    if (S.qa && !S.qa_ask) { S.approved = 2; return HANDS_OK; }
    *why = HANDS_WHY_DROID_APP;
    if (S.ctx_kind < 0 || S.ctx_kind > HANDS_K_ALMA || (!S.dr_on[S.ctx_kind] && !S.qa)) return HANDS_E_REFUSED;
    if (S.approved == 1) {
        /* the yes was for that window of that app: another one is there now */
        *why = HANDS_WHY_DROID_CHANGED;
        if (S.a_dr.is != 1 || S.a_dr.win != S.dr.win || strcmp(S.a_dr.pkg, S.dr.pkg)) return HANDS_E_REFUSED;
    }
    int ask = 1, ok = droid_allowed(&ask);
    if (ok < 0) { *why = HANDS_WHY_DROID_APP; return HANDS_E_REFUSED; }
    /* asked about, or compared with what was asked about: only in front. An app allowed at `full` has no such rule */
    if (!S.dr.front && !(full && ok && S.approved != 1)) { *why = HANDS_WHY_DROID_BEHIND; return HANDS_E_REFUSED; }
    /* and for what the picture showed: looked at again at every gate, the last one right before the press or the first key */
    if (S.approved == 1 && !V.begun && !droid_unchanged(&V)) { *why = HANDS_WHY_DROID_CHANGED; return HANDS_E_REFUSED; }
    *why = 0;
    if (S.approved == 1) return HANDS_OK;
    /* a middle click pastes what the person can't be shown, and set_value has no control there: never asked (at `full`
     * a middle click asks for the app, and isn't run by that yes) */
    int middle = S.cur_call == HANDS_C_POINTER && S.cur_action == HANDS_P_MIDDLE;
    if (full ? !ok && S.cur_call == HANDS_C_SETVALUE : S.cur_call == HANDS_C_SETVALUE || middle) { *why = HANDS_WHY_POLICY; return HANDS_E_REFUSED; }
    if (!ok) { S.ask_what = HANDS_ASK_APP; return HANDS_E_APPROVE; }
    if (full) { S.via_app = 1; return HANDS_OK; }       /* after the app's yes this level asks for no action */
    int look = S.cur_call == HANDS_C_SCROLL || (S.cur_call == HANDS_C_POINTER && S.cur_action == HANDS_P_HOVER);
    if (!look && (ask || (S.tr & HANDS_TR_TERMINAL))) { S.ask_what = HANDS_ASK_ACT; return HANDS_E_APPROVE; }
    S.via_app = 1;
    return HANDS_OK;
}
/* a window that closed takes its yes with it (its number is never used again: only the list the person sees needs it) */
static void droid_prune(void) {
    if (!S.h || !S.h->droid_win) return;
    for (int i = 0; i < HDR_OPEN; i++) {
        HdrOpen *o = &S.dr_open.o[i];
        HandsDroid d;
        if (o->on && (!S.h->droid_win(o->win, &d) || strcmp(d.pkg, o->pkg))) memset(o, 0, sizeof *o);
    }
}

static int gate(int kind, Gate *g, int *why) {
    unsigned tr0 = S.tr;
    if (kind == GATE_KEYS) {
        S.k_lent = S.k_dialog = 0;
        int w = S.h->keys_place ? S.h->keys_place() : 0;
        if (w) { *why = w; return HANDS_E_REFUSED; }
        Jb a = { 0 };
        jb_s(&a, "{");
        allow_json(&a);
        jb_s(&a, "}");
        JDoc d;
        int r = ask("focus", &a, &d, why);
        if (r) return r;
        int secure = json_bool(d.root, "secure", 0), denied = json_bool(d.root, "denied", 0), ok = json_bool(d.root, "allowed", 0);    /* an answer that does not say so allows nothing */
        /* `secure` refuses the keys either way; `field` only picks the word: a secret field has them ("password"), or the
         * place is the person's for another reason, a person-only app in front, a protected window ("hidden-from-agent").
         * QA 2026-12-14: keys with the Store in front were answered "password". A shell that doesn't say: "password". */
        int field = json_bool(d.root, "field", 1);
        /* the keys go into a terminal: what is typed there runs (the call's risk becomes danger) */
        if (json_bool(d.root, "terminal", 0)) S.tr |= HANDS_TR_TERMINAL;
        take_word(d.root, "app", S.t_app, sizeof S.t_app);
        take_into(d.root);
        take_word(d.root, "win", S.t_win, sizeof S.t_win);
        snprintf(S.t_role, sizeof S.t_role, "%s", S.tr & HANDS_TR_TERMINAL ? "terminal" : "");
        S.t_name[0] = 0;
        rw_take(d.root, NULL, "box");
        /* the field's box: where the agent cursor rests and pulses while it types (only a box, never what is in it) */
        const JVal *fb = json_get(d.root, "box");
        memset(S.fbox, 0, sizeof S.fbox);
        if (fb && fb->type == J_ARR && fb->len == 4) {
            int i = 0;
            for (const JVal *v = fb->kid; v && i < 4; v = v->next, i++) S.fbox[i] = v->type == J_NUM && v->num > -1e6 && v->num < 1e6 ? v->num : 0;
        }
        /* the field and the node with the keyboard focus, checked here too (the system band, protected, handsDeny and
         * every node they are in): the shell's word is not the only one */
        int nw = 0;
        const JVal *l = json_get(d.root, "nodes");
        for (const JVal *v = l && l->type == J_ARR ? l->kid : NULL; v && !nw; v = v->next)
            if (v->type == J_NUM && v->num > 0 && v->num < 1e9 && S.h->node_place) nw = S.h->node_place((int)v->num);
        /* a dialog that owns the keyboard and is the person's own (handsDeny, protected, the system band): every key refused,
         * whatever the shell said, its root checked here too */
        int dialog = json_bool(d.root, "dialog", 0);
        double dn = json_num(d.root, "dialogNode", 0);
        if (!dialog && dn > 0 && dn < 1e9 && S.h->node_place && S.h->node_place((int)dn)) dialog = 1;
        /* a final control with the keyboard focus (Space or Enter would press it); keys into the lent window (no Enter, no
         * shortcut: hands_lent_chord_ok), a dialog of it with the keyboard (only Escape and Tab) */
        int fl = 0;
        for (const JVal *v = l && l->type == J_ARR ? l->kid : NULL; v; v = v->next)
            if (v->type == J_NUM && v->num > 0 && v->num < 1e9) fl |= nflags((int)v->num);
        int dfl = dn > 0 && dn < 1e9 ? nflags((int)dn) : 0;
        S.k_lent = !!((fl | dfl) & HANDS_NF_LENT);
        S.k_dialog = !!(dfl & HANDS_NF_LENT);
        if (S.k_lent) S.via_grant = 1;
        json_free(&d);
        if (dialog) { *why = HANDS_WHY_DIALOG; return HANDS_E_REFUSED; }
        /* a final control with the keys, a person-only surface: the person's below `full`; at `full` reached, and danger */
        if ((fl | dfl) & HANDS_NF_FINAL) {
            if (!hands_open_now()) { *why = nf_final_why(fl | dfl); return HANDS_E_REFUSED; }
            S.tr |= HANDS_TR_FINAL;
        }
        /* (only where the level opened it: a window the person lent is theirs to have lent, as before levels) */
        if (((fl | dfl) & HANDS_NF_PERSON) && hands_open_now() && !S.k_lent) S.tr |= HANDS_TR_PERSON;
        if (nw) { *why = nw == HANDS_WHY_PROTECTED ? HANDS_WHY_PASSWORD : nw; return HANDS_E_REFUSED; }
        if (secure) { *why = field ? HANDS_WHY_PASSWORD : HANDS_WHY_DENIED_NODE; return HANDS_E_REFUSED; }
        /* (HI-1) the keys go into an isolated system app's window: a final control of its own with the keyboard focus
         * (Space or Enter would press it), or in the dialog that owns its keys, is the person's, as above */
        int ak = app_gate(1, 0, 0, why);
        if (ak) return ak;
        if (denied) { *why = HANDS_WHY_DENIED_NODE; return HANDS_E_REFUSED; }
        if (!ok) { *why = HANDS_WHY_ALLOWLIST; return HANDS_E_REFUSED; }
        /* the person's yes was for the window that had the keys then: another one has them now (it closed, another came
         * to the front while the prompt was up): not what they approved */
        if (S.approved == 1 && S.a_win[0] && strcmp(S.a_win, S.t_win)) { *why = HANDS_WHY_APPROVAL; return HANDS_E_REFUSED; }
        int dk = droid_gate(1, 0, 0, tr0, why);
        return dk ? dk : risk_gate(why);
    }
    if (g->pointer && S.h->pointer_locked && S.h->pointer_locked()) { *why = HANDS_WHY_POINTER_LOCK; return HANDS_E_REFUSED; }
    if (g->secure) { *why = g->secure == 2 ? HANDS_WHY_DENIED_NODE : HANDS_WHY_PASSWORD; return HANDS_E_REFUSED; }
    if (g->ref_node && S.h->node_place) {
        int w = S.h->node_place(g->ref_node);
        if (w) { *why = w; return HANDS_E_REFUSED; }
    }
    int W = 0, H = 0;
    S.h->size(&W, &H);
    if (!(g->x >= 0 && g->y >= 0 && g->x < W && g->y < H)) { *why = HANDS_WHY_OUTSIDE; return HANDS_E_REFUSED; }
    g->node = 0;
    int w = S.h->place(g->x, g->y, &g->node);
    if (w) { *why = w; return HANDS_E_REFUSED; }
    if (g->ref_node && (!S.h->same_target || !S.h->same_target(g->node, g->ref_node))) { *why = HANDS_WHY_OBSCURED; return HANDS_E_REFUSED; }
    /* the final step's control (Restore, Delete, Connect…): the person's own press, in a lent window too */
    int fl = nflags(g->ref_node) | nflags(g->node);
    if (fl & HANDS_NF_LENT) S.via_grant = 1;
    if (g->act && ((fl & HANDS_NF_FINAL) || g->ref_final)) {
        if (!hands_open_now()) { *why = (fl & HANDS_NF_FINAL) ? nf_final_why(fl) : HANDS_WHY_FINAL; return HANDS_E_REFUSED; }
        S.tr |= HANDS_TR_FINAL;             /* at `full` the final step is the agent's too: danger, and in the log */
    }
    if ((fl & HANDS_NF_PERSON) && hands_open_now() && !(fl & HANDS_NF_LENT)) S.tr |= HANDS_TR_PERSON;
    /* an isolated app's control in a person-only surface (its own engine's word; reached only at `full`): the same */
    if (g->ref_app && S.ra.person && hands_open_now()) S.tr |= HANDS_TR_PERSON;
    /* (HI-1) a press on an isolated system app's window, by a ref or by its coordinates: its own engine says what
     * controls are under the point, and a final one is the person's (as above); no answer refuses */
    if (g->act) {
        int ar = app_gate(0, g->x, g->y, why);
        if (ar) return ar;
    }
    int rc = allowlist_node(g->node, why);
    if (g->ref_app) ref_app_target();
    if (!rc) rc = droid_gate(0, g->x, g->y, tr0, why);
    return rc ? rc : risk_gate(why);
}

/* a drag stays in the Android window it began in: nothing is dropped into Android (AGENTS.md S7) or carried out of it */
static int droid_drag(const HandsDroid *from, int *why) {
    if (!from->is && !S.dr.is) return 0;
    if (from->is == S.dr.is && from->win == S.dr.win) return 0;
    *why = HANDS_WHY_MARK_WINDOW;
    return HANDS_E_REFUSED;
}
/* a ref's place, or a bare point's, through the gate */
static int gate_ref(const char *ref, int pointer, int act, Gate *g, int *why) {
    memset(g, 0, sizeof *g);
    g->pointer = pointer;
    g->act = act;
    double box[4] = { 0 };
    int rc = resolve(ref, &g->ref_node, &g->x, &g->y, box, &g->secure, why);
    g->ref_final = S.ref_final;
    g->ref_app = !rc && S.ra.have;
    g->bw = box[2];
    g->bh = box[3];
    return rc ? rc : gate(GATE_POINT, g, why);
}
static int gate_xy(double x, double y, int pointer, int act, Gate *g, int *why) {
    memset(g, 0, sizeof *g);
    g->x = x;
    g->y = y;
    g->pointer = pointer;
    g->act = act;
    return gate(GATE_POINT, g, why);
}
/* where a drag ends: what is dropped there is given to that place as a paste is (allowlist_node "drop") */
static int gate_end(double x, double y, Gate *g, int *why) {
    S.gate_end = 1;
    int rc = gate_xy(x, y, 1, 0, g, why);
    S.gate_end = 0;
    return rc;
}

/* a pointer action's place, and a drag's both ends before the person is asked: one question for the whole drag */
static int gate_press(const HandsReq *r, Gate *g, int *why) {
    int act = activates(r);
    int rc = r->ref[0] ? gate_ref(r->ref, 1, act, g, why) : gate_xy(r->x, r->y, 1, act, g, why);
    if (r->action != HANDS_P_DRAG || (rc && rc != HANDS_E_APPROVE)) return rc;
    HandsDroid d0 = S.dr;
    Gate e;
    int re = gate_end(r->x2, r->y2, &e, why);
    if (!re || re == HANDS_E_APPROVE) { int rd = droid_drag(&d0, why); if (rd) re = rd; }
    return re ? re : rc;
}

static int do_pointer(const HandsReq *r, char **out, int *why) {
    Gate g;
    /* a middle click pastes the primary selection: never while the clipboard holds a secret */
    if (r->action == HANDS_P_MIDDLE && S.h->clip_sensitive && S.h->clip_sensitive()) { *why = HANDS_WHY_SENSITIVE_CLIP; return HANDS_E_REFUSED; }
    int rc = gate_press(r, &g, why);
    if (rc) return rc;
    double x = g.x, y = g.y;
    inject_begin();
    S.h->move(x, y);
    int n = 1;
    switch (r->action) {
    case HANDS_P_HOVER: break;
    case HANDS_P_DRAG:
        S.h->button(0, 1);
        for (int i = 1; i <= 8; i++) S.h->move(x + (r->x2 - x) * i / 8, y + (r->y2 - y) * i / 8);
        S.h->button(0, 0);
        n = 10;
        break;
    default: {
        int b = r->action == HANDS_P_RIGHT ? 2 : r->action == HANDS_P_MIDDLE ? 1 : 0;
        int times = r->action == HANDS_P_DOUBLE ? 2 : r->action == HANDS_P_TRIPLE ? 3 : 1;
        for (int i = 0; i < times; i++) { S.h->button(b, 1); S.h->button(b, 0); }
        n = 1 + 2 * times;
    }
    }
    rc = inject_end(why);
    S.last_agent = now();
    S.agent_seq = ++S.seq;
    S.events += (unsigned long)n;
    if (rc) return rc;
    /* what the person sees: in human mode a ripple where it clicks (the cursor is already there), in machine mode a
     * flash where it landed */
    if (r->action == HANDS_P_DRAG) cur(S.P.on ? HANDS_CUR_MOVE : HANDS_CUR_FLASH, r->x2, r->y2, 0, 0);
    else if (r->action == HANDS_P_HOVER) cur(S.P.on ? HANDS_CUR_MOVE : HANDS_CUR_FLASH, x, y, 0, 0);
    else cur(S.P.on ? HANDS_CUR_CLICK : HANDS_CUR_FLASH, x, y, 0, 0);
    Jb o = { 0 };
    jb_s(&o, "{\"x\":");
    jb_num(&o, x);
    jb_s(&o, ",\"y\":");
    jb_num(&o, y);
    jb_s(&o, "}");
    *out = jb_take(&o);
    return HANDS_OK;
}

static int do_scroll(const HandsReq *r, int *why) {
    Gate g;
    int rc = r->ref[0] ? gate_ref(r->ref, 1, 0, &g, why) : gate_xy(r->x, r->y, 1, 0, &g, why);
    if (rc) return rc;
    double x = g.x, y = g.y;
    int k = r->amount < 1 ? 3 : r->amount;
    inject_begin();
    S.h->move(x, y);
    int dx = r->dir == HANDS_DIR_LEFT ? -k : r->dir == HANDS_DIR_RIGHT ? k : 0;
    int dy = r->dir == HANDS_DIR_UP ? k : r->dir == HANDS_DIR_DOWN ? -k : 0;
    S.h->wheel(dx, dy);
    rc = inject_end(why);
    S.last_agent = now();
    S.agent_seq = ++S.seq;
    S.events += 2;
    if (rc) return rc;
    cur(S.P.on ? HANDS_CUR_MOVE : HANDS_CUR_FLASH, x, y, 0, 0);
    return HANDS_OK;
}

/* a lent window's keys (docs/HANDS.md "Preparing a window"): typing, moving, deleting, Tab, Escape, select all, copy, cut,
 * paste, undo and redo; never Enter (it submits a form: the final step is the person's) nor another shortcut (Ctrl+S,
 * Ctrl+Delete…); a dialog of the lent window that has the keyboard: only Escape and Tab (Space and Enter answer it) */
/* an Enter that would run what the agent never runs (HandsHost.enter_place: the lit result of a search surface) */
static int enter_refused(const HandsChord *c, int *why) {
    if (!c || (c->code != KEY_ENTER && c->code != KEY_KPENTER) || !S.h || !S.h->enter_place) return 0;
    int w = S.h->enter_place();
    if (!w) return 0;
    *why = w;
    return 1;
}
int hands_lent_chord_ok(const HandsChord *c, int dialog) {
    if (!c) return 0;
    if (dialog) return !c->ch[0] && (c->code == KEY_ESC || c->code == KEY_TAB) && !(c->mods & ~(unsigned)HANDS_M_SHIFT);
    if (c->code == KEY_ENTER || c->code == KEY_KPENTER) return 0;
    if (!(c->mods & (HANDS_M_CTRL | HANDS_M_ALT | HANDS_M_SUPER))) return 1;
    if ((c->mods & (HANDS_M_ALT | HANDS_M_SUPER)) || c->code || !c->ch[0] || c->ch[1]) return 0;
    char k = c->ch[0];
    if (c->mods & HANDS_M_SHIFT) return k == 'z';
    return k == 'a' || k == 'c' || k == 'x' || k == 'v' || k == 'z' || k == 'y';
}

/* Ctrl+V, Ctrl+Shift+V, Shift+Insert, Super+V: a paste */
int hands_paste_chord(const HandsChord *c) {
    if (c->code == KEY_INSERT && (c->mods & HANDS_M_SHIFT)) return 1;
    return (c->ch[0] == 'v' || c->ch[0] == 'V') && !c->ch[1] && (c->mods & (HANDS_M_CTRL | HANDS_M_SUPER));
}

static int do_key(const HandsReq *r, int *why) {
    HandsChord c[8];
    int n = 0;
    if (hands_chords(r->text, c, 8, &n)) return HANDS_E_ARGS;
    int rc = 0;
    int rep = r->repeat < 1 ? 1 : r->repeat;
    /* the whole key gate before every chord and every repeat: a Tab may have moved the focus into a denied control */
    for (int k = 0; k < rep && !rc; k++)
        for (int i = 0; i < n && !rc; i++) {
            /* the lent window looked at again before every chord: a key may have switched it to another page */
            if ((rc = grant_recheck(call_bus, why))) break;
            if ((rc = gate(GATE_KEYS, NULL, why))) break;
            /* the lent window: no Enter (a form's submit), no shortcut; a dialog of it: only Escape and Tab */
            if (S.k_lent && !hands_lent_chord_ok(&c[i], S.k_dialog)) { *why = HANDS_WHY_GRANT_KEY; rc = HANDS_E_REFUSED; break; }
            if (enter_refused(&c[i], why)) { rc = HANDS_E_REFUSED; break; }
            if (S.dr.is && S.level == HANDS_L_APPROVE && !S.qa && !hands_droid_chord_ok(&c[i])) { *why = HANDS_WHY_POLICY; rc = HANDS_E_REFUSED; break; }
            pulse();
            if (hands_paste_chord(&c[i]) && S.h->clip_sensitive && S.h->clip_sensitive()) { *why = HANDS_WHY_SENSITIVE_CLIP; rc = HANDS_E_REFUSED; break; }
            inject_begin();
            V.begun = 1;
            int kr = S.h->key(&c[i]);
            int dr = inject_end(why);
            if (kr == -2) { *why = HANDS_WHY_SENSITIVE_CLIP; rc = HANDS_E_REFUSED; }
            else if (dr) rc = dr;                   /* the shell's refusal, with its reason */
            else if (kr) rc = HANDS_E_ARGS;
            S.last_agent = now();
    S.agent_seq = ++S.seq;
            S.events += 2;
        }
    S.last_agent = now();
    S.agent_seq = ++S.seq;
    return rc;
}

/* the text in pieces: a line break or a tab is a key of its own (Enter, Tab), and the field with the keyboard is checked
 * again after each one (a Tab may have moved it to a password field) */
/* typing into the lent window: no line break (Enter submits a form), and with a dialog of it owning the keyboard only into
 * a text field of it (else Space would answer the dialog) */
static int lent_text_ok(const char *t, size_t n) {
    if (!S.k_lent) return 1;
    if (S.k_dialog && !(S.fbox[2] >= 4)) return 0;
    return !memchr(t, '\n', n);
}

static int do_type(const HandsReq *r, int *why) {
    int rc = grant_recheck(call_bus, why);
    if (!rc) rc = gate(GATE_KEYS, NULL, why);
    if (rc) return rc;
    if (!lent_text_ok(r->text, r->text_len)) { *why = HANDS_WHY_GRANT_KEY; return HANDS_E_REFUSED; }
    pulse();
    const char *t = r->text;
    size_t n = r->text_len;
    for (size_t off = 0; off < n && !rc;) {
        size_t end = off;
        while (end < n && t[end] != '\n' && t[end] != '\t') end++;
        inject_begin();
        V.begun = 1;
        int w = end > off ? S.h->type(t + off, end - off) : 0;
        int dw = 0;
        if (inject_end(&dw) && !w) w = dw;
        S.last_agent = now();
    S.agent_seq = ++S.seq;
        S.events += end - off;
        if (w) { *why = w; return HANDS_E_REFUSED; }
        if (end < n) {
            /* the field is checked again before the Enter or Tab, then after it (the Tab may have moved the focus); the
             * lent window too (what was typed may have switched it to another page) */
            if ((rc = grant_recheck(call_bus, why)) || (rc = gate(GATE_KEYS, NULL, why))) break;
            if (!lent_text_ok(t + end, 1)) { *why = HANDS_WHY_GRANT_KEY; rc = HANDS_E_REFUSED; break; }
            HandsChord c = { 0 };
            c.code = t[end] == '\n' ? KEY_ENTER : KEY_TAB;
            if (enter_refused(&c, why)) { rc = HANDS_E_REFUSED; break; }
            inject_begin();
            S.h->key(&c);
            int dr = inject_end(why);
            S.last_agent = now();
            S.agent_seq = ++S.seq;
            S.events++;
            if ((rc = dr)) break;
        }
        off = end + 1;
        if (end < n && off < n) rc = gate(GATE_KEYS, NULL, why);
    }
    return rc;
}

static int do_setvalue(const HandsReq *r, int *why) {
    Gate g;
    int rc = gate_ref(r->ref, 0, 1, &g, why);   /* the ref's own node, the node under it, a secret field, final, the allowlist */
    if (rc) return rc;
    Jb a = { 0 };
    jb_s(&a, "{\"ref\":");
    jb_q(&a, r->ref);
    jb_s(&a, ",\"value\":");
    jb_q(&a, r->text);
    jb_s(&a, ",");
    allow_json(&a);
    jb_s(&a, "}");
    JDoc d;
    inject_begin();
    rc = ask("setvalue", &a, &d, why);
    /* the plan's own request (human mode) ended while it was asked: its text is gone, nothing more is set */
    if (!rc && r == &S.P.r && !S.P.on) { json_free(&d); rc = HANDS_E_STOPPED; }
    if (!rc) {
        const JVal *app = json_get(d.root, "app");
        if (app && app->type == J_OBJ) {
            /* a field of an isolated system app: its own engine sets it, with its own checks (secret, final, editable) */
            int an = (int)json_num(app, "node", 0);
            double ar = json_num(app, "ref", 0);
            json_free(&d);
            if (!(ar >= 1 && ar <= 999999999) || ar != (double)(long)ar) { *why = HANDS_WHY_STALE; rc = HANDS_E_REFUSED; }
            else {
                Jb q = { 0 };
                char t[64];
                snprintf(t, sizeof t, "\"op\":\"setvalue\",\"ref\":%ld,\"value\":", (long)ar);
                jb_s(&q, t);
                jb_q(&q, r->text);
                char *qs = jb_take(&q);
                rc = qs ? app_ask_doc(an, qs, &d, NULL, NULL, why) : HANDS_E_FAILED;
                free(qs);
                if (!rc && !json_bool(d.root, "ok", 0)) { json_free(&d); memset(&d, 0, sizeof d); rc = HANDS_E_FAILED; }
            }
        }
    }
    {
        int dw = 0, dr = inject_end(&dw);
        if (!rc && dr) { json_free(&d); rc = dr; *why = dw; }
    }
    S.last_agent = now();
    S.agent_seq = ++S.seq;
    if (rc) return rc;
    json_free(&d);
    S.events++;
    cur(S.P.on ? HANDS_CUR_CLICK : HANDS_CUR_FLASH, g.x, g.y, 0, 0);
    return HANDS_OK;
}

/* With an allowlist a screenshot shows only allowed apps: a window of one, or a region that shows some of one (a window,
 * or a menu, popover or sheet tied to it by handsWin); everything else in it (other apps' windows, the Dock, the
 * wallpaper) is painted black as the system band is, so the region's rules are the screenshot's: what can't be shown is
 * black, never a refusal of what can. */
static int blackout(int *nodes, int max, int *n, int *why) {
    *n = 0;
    if (!S.nallow) return HANDS_OK;
    Jb a = { 0 };
    jb_s(&a, "{");
    allow_json(&a);
    jb_s(&a, "}");
    JDoc d;
    int rc = ask("blackout", &a, &d, why);
    if (rc) return rc;
    const JVal *l = json_get(d.root, "nodes");
    for (const JVal *v = l && l->type == J_ARR ? l->kid : NULL; v && *n < max; v = v->next)
        if (v->type == J_NUM && v->num > 0 && v->num < 1e9) nodes[(*n)++] = (int)v->num;
    int over = !l || l->type != J_ARR || (int)l->len > max;
    json_free(&d);
    if (over) { *why = HANDS_WHY_ALLOWLIST; return HANDS_E_REFUSED; }     /* can't black out all of them: nothing taken */
    return HANDS_OK;
}

static int do_shot(const HandsReq *r, char **out, uint8_t **png, size_t *len, int *why) {
    int node = 0, rc;
    double x = r->x, y = r->y, w = r->w, h = r->h;
    int also[8], nalso = 0;
    if (r->shot == HANDS_SHOT_WINDOW) {
        Jb a = { 0 };
        jb_s(&a, "{\"window\":");
        jb_q(&a, r->window);
        jb_s(&a, ",");
        allow_json(&a);
        jb_s(&a, "}");
        JDoc d;
        if ((rc = ask("window", &a, &d, why))) return rc;
        node = (int)json_num(d.root, "node", 0);
        x = json_num(d.root, "x", 0);
        y = json_num(d.root, "y", 0);
        w = json_num(d.root, "w", 0);
        h = json_num(d.root, "h", 0);
        /* its sheets (Settings → Wallpaper's sheet, a file dialog: wm.addSheet), painted over it as Screenshots does */
        const JVal *sl = json_get(d.root, "sheets");
        for (const JVal *v = sl && sl->type == J_ARR ? sl->kid : NULL; v && nalso < 8; v = v->next)
            if (v->type == J_NUM && v->num > 0 && v->num < 1e9) also[nalso++] = (int)v->num;
        json_free(&d);
        if (node <= 0 || w < 1 || h < 1) return HANDS_E_NOTFOUND;
        if (S.h->node_place && (rc = S.h->node_place(node))) { *why = rc; return HANDS_E_REFUSED; }
    } else if (r->shot == HANDS_SHOT_REGION) {
        int W = 0, H = 0;
        S.h->size(&W, &H);
        /* the part on the desktop: what lies off it is not there to show (a zoom at the edge of a window that runs off the
         * screen); refused only when nothing of it is on the desktop */
        double x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
        if (!(w >= 1 && h >= 1) || !(x1 - x0 >= 1) || !(y1 - y0 >= 1)) { *why = HANDS_WHY_OUTSIDE; return HANDS_E_REFUSED; }
        x = x0; y = y0; w = x1 - x0; h = y1 - y0;
        if (S.nallow) {
            char t[160];
            Jb a = { 0 };
            snprintf(t, sizeof t, "{\"x\":%.0f,\"y\":%.0f,\"w\":%.0f,\"h\":%.0f,", x, y, w, h);
            jb_s(&a, t);
            allow_json(&a);
            jb_s(&a, "}");
            JDoc d;
            if ((rc = ask("region", &a, &d, why))) return rc;
            int shows = json_bool(d.root, "shows", 0);
            json_free(&d);
            if (!shows) { *why = HANDS_WHY_ALLOWLIST; return HANDS_E_REFUSED; }
        }
    } else if (S.nallow) {
        /* with an allowlist, the whole screen is no window's: only a window or a region of one */
        *why = HANDS_WHY_ALLOWLIST;
        return HANDS_E_REFUSED;
    }
    static int black[HANDS_BLACK_MAX];
    int nblack = 0;
    if ((rc = blackout(black, HANDS_BLACK_MAX, &nblack, why))) return rc;
    char meta[256] = "";
    int iw = 0, ih = 0;
    *png = S.h->shot(r->shot, r->display, node, x, y, w, h, r->maxdim, black, nblack, also, nalso, len, &iw, &ih, meta, sizeof meta);
    if (!*png) return HANDS_E_FAILED;
    *out = strdup(meta[0] ? meta : "{}");
    return HANDS_OK;
}

/* ---- human mode: an action over the next frames (handsmotion.h, docs/HANDS.md "The agent's cursor") ----
 * The cursor glides to the target, hovers, then the action happens through the same do_* path as machine mode, with
 * every gate checked again at that moment (the glide itself injects nothing: only the cursor moves). A drag's moves,
 * a scroll's steps and each typed character are gated as they happen. The person's input, Stop, the panic key, the
 * lock and the switch end it at once (plan_end). */

static int mode_of(const char *bus) {
    Client *k = client_of(bus);
    int m = k ? k->mode : HANDS_MODE_DEFAULT;
    return m ? m : hands_motion_default();
}

/* where a glide starts: the agent cursor, else the person's pointer, else the middle of the desktop */
static void glide_from(double *x, double *y) {
    if (S.cur_shown) { *x = S.cx; *y = S.cy; return; }
    if (S.h->pointer_at && S.h->pointer_at(x, y)) return;
    int W = 0, H = 0;
    S.h->size(&W, &H);
    *x = W / 2.0;
    *y = H / 2.0;
}

static void plan_glide(double tx, double ty, double width) {
    double fx, fy;
    glide_from(&fx, &fy);
    S.P.tx = tx;
    S.P.ty = ty;
    S.P.width = width;
    hands_glide_make(&S.P.g, fx, fy, tx, ty, width, S.reduce, &S.seed);
    S.P.t0 = now();
    S.P.phase = PH_GLIDE;
    cur(HANDS_CUR_MOVE, fx, fy, 0, 0);
}

/* a pending action ends: its answer through the done callback (when reply), its copy freed; a drag's button still down
 * is let go where the cursor is */
static void plan_end(int rc, int why, const char *out, int reply) {
    if (!S.P.on) return;
    if (S.P.held) {
        /* (review) a drag refused on the way (a move, the press, the drop's place): the pointer is over what the shell
         * refused, a place never gated, so it lets go where the drag began, gated again now (time has passed); refused
         * there too, it lets go where it is, and that release is the agent's input the shell refuses as any other */
        int back = 0;
        if (rc == HANDS_E_REFUSED && S.P.r.call == HANDS_C_POINTER && S.P.r.action == HANDS_P_DRAG) {
            Gate bg;
            int bw = 0;
            back = gate_xy(S.P.tx, S.P.ty, 1, 1, &bg, &bw) == HANDS_OK;
        }
        if (!S.P.on) return;                    /* (the gate's look ended it, and let the button go) */
        inject_begin();
        if (back) S.h->move(S.P.tx, S.P.ty);
        S.h->button(0, 0);
        int dw = 0;
        if (inject_end(&dw) && !rc) { rc = HANDS_E_REFUSED; why = dw; out = NULL; }   /* the drop set off what the shell refused */
        S.P.held = 0;
        S.last_agent = now();
        S.agent_seq = ++S.seq;
    }
    char bus[64];
    memcpy(bus, S.P.bus, sizeof bus);
    int call = S.P.r.call, action = S.P.r.action, approved = S.P.approved;
    HandsReq preq = S.P.r;                      /* for its record (its text is freed below, after it) */
    char *ptext = S.P.text;
    double prt0 = S.P.rt0;
    unsigned long long prev0 = S.P.rev0;
    memset(&S.P, 0, sizeof S.P);
    if (approved == 1) seen_drop(&V);
    Client *k = client_of(bus);
    if (!rc && k) { k->actions++; tell(); }
    /* asked for in the middle of an action already begun: there is no going back to ask, it stops here */
    if (rc == HANDS_E_APPROVE) { rc = HANDS_E_REFUSED; why = HANDS_WHY_APPROVAL; }
    log_call(k ? k->kind : HANDS_K_OTHER, call, action, rc, why);
    /* its own line of the action log, whatever call runs now (a plan ended by another connection's call) */
    int was = S.approved;
    S.approved = approved;
    {
        /* its record: the action's own request and times, whatever call runs now */
        __typeof__(RC) rcw = RC;
        RC.have = 1; RC.r = &preq; RC.bus = bus; RC.t0 = prt0 ? prt0 : now(); RC.ev0 = prt0 ? prev0 : handsev_last(); RC.approval = 0;
        audit(k ? k->kind : HANDS_K_OTHER, level_of(k), call, action, rc, why);
        RC = rcw;
    }
    S.approved = was;
    free(ptext);
    if (reply) done_send(bus, call, rc, why, out);
}

static void wheel_of(int dir, int k, int *dx, int *dy) {
    *dx = dir == HANDS_DIR_LEFT ? -k : dir == HANDS_DIR_RIGHT ? k : 0;
    *dy = dir == HANDS_DIR_UP ? k : dir == HANDS_DIR_DOWN ? -k : 0;
}

/* the target again, through the whole gate, now (it may have moved, been covered or become protected meanwhile) */
static int regate(int pointer, Gate *g, int *why) {
    int act = activates(&S.P.r);
    int rc = S.P.r.ref[0] ? gate_ref(S.P.r.ref, pointer, act, g, why) : gate_xy(S.P.tx, S.P.ty, pointer, act, g, why);
    if (!rc && (g->x != S.cx || g->y != S.cy)) cur(HANDS_CUR_MOVE, g->x, g->y, 0, 0);
    return rc;
}

static size_t utf8_chars(const char *t, size_t n) {
    size_t c = 0;
    for (size_t i = 0; i < n; i++) if (((unsigned char)t[i] & 0xc0) != 0x80) c++;
    return c;
}

static int plan_start(const char *bus, const HandsReq *r, int *why) {
    Gate g;
    int rc;
    memset(&g, 0, sizeof g);
    switch (r->call) {
    case HANDS_C_POINTER:
        if (r->action == HANDS_P_MIDDLE && S.h->clip_sensitive && S.h->clip_sensitive()) { *why = HANDS_WHY_SENSITIVE_CLIP; return HANDS_E_REFUSED; }
        rc = gate_press(r, &g, why);
        break;
    case HANDS_C_SCROLL: rc = r->ref[0] ? gate_ref(r->ref, 1, 0, &g, why) : gate_xy(r->x, r->y, 1, 0, &g, why); break;
    case HANDS_C_SETVALUE: rc = gate_ref(r->ref, 0, 1, &g, why); break;
    case HANDS_C_TYPE: rc = gate(GATE_KEYS, NULL, why); type_spot(&g.x, &g.y); break;
    default: return HANDS_E_ARGS;
    }
    if (rc) return rc;
    memset(&S.P, 0, sizeof S.P);
    S.P.r = *r;
    if (r->text) {
        S.P.text = malloc(r->text_len + 1);
        if (!S.P.text) return HANDS_E_FAILED;
        memcpy(S.P.text, r->text, r->text_len);
        S.P.text[r->text_len] = 0;
    }
    S.P.r.text = S.P.text;
    snprintf(S.P.bus, sizeof S.P.bus, "%s", bus);
    S.P.on = 1;
    S.P.approved = S.approved;
    memcpy(S.P.a_win, S.a_win, sizeof S.P.a_win);
    S.P.a_dr = S.a_dr;
    if (!S.seed) S.seed = (uint32_t)now() ^ 0x9e3779b9u;
    S.P.chars = r->call == HANDS_C_TYPE ? utf8_chars(r->text, r->text_len) : 0;
    double width = g.bw >= 1 && g.bh >= 1 ? (g.bw < g.bh ? g.bw : g.bh) : 24;
    if (r->call == HANDS_C_TYPE && !(S.fbox[2] >= 4)) { S.P.phase = PH_TYPE; S.P.next = now(); return HANDS_E_PENDING; }
    plan_glide(g.x, g.y, width);
    return HANDS_E_PENDING;
}

/* the hover is over: the action itself */
static void plan_act(double t) {
    int why = 0, rc;
    char *out = NULL;
    Gate g, e;
    /* the lent window looked at again before the click or the value (the glide and the hover took a moment) */
    if ((rc = grant_recheck(S.P.bus, &why))) { plan_end(rc, why, NULL, 1); return; }
    switch (S.P.r.call) {
    case HANDS_C_POINTER:
        if (S.P.r.action == HANDS_P_DRAG) {
            if ((rc = regate(1, &g, &why))) { plan_end(rc, why, NULL, 1); return; }
            HandsDroid d0 = S.dr;
            if ((rc = gate_end(S.P.r.x2, S.P.r.y2, &e, &why)) || (rc = droid_drag(&d0, &why))) { plan_end(rc, why, NULL, 1); return; }
            S.P.dr0 = d0;
            S.P.tx = g.x;                       /* where it began: a drop refused goes back there */
            S.P.ty = g.y;
            V.begun = 1;
            S.P.held = 1;                       /* first: a plan ended by the press itself still lets the button go */
            inject_begin();
            S.h->move(g.x, g.y);
            S.h->button(0, 1);
            rc = inject_end(&why);
            if (!S.P.on) return;                /* ended (and released) while the press was delivered */
            if (rc) { plan_end(rc, why, NULL, 1); return; }   /* (plan_end lets the button go) */
            S.last_agent = now();
            S.agent_seq = ++S.seq;
            S.events += 2;
            hands_glide_make(&S.P.g, g.x, g.y, S.P.r.x2, S.P.r.y2, 24, S.reduce, &S.seed);
            S.P.t0 = t;
            S.P.phase = PH_DRAG;
            return;
        }
        rc = do_pointer(&S.P.r, &out, &why);
        plan_end(rc, why, out, 1);
        free(out);
        return;
    case HANDS_C_SCROLL:
        S.P.nsteps = hands_scroll_steps(S.P.r.amount < 1 ? 3 : S.P.r.amount, S.P.steps);
        S.P.step = 0;
        S.P.phase = PH_SCROLL;
        S.P.next = t;
        return;
    case HANDS_C_SETVALUE:
        rc = do_setvalue(&S.P.r, &why);
        plan_end(rc, why, NULL, 1);
        return;
    default:
        plan_end(HANDS_E_ARGS, 0, NULL, 1);
    }
}

/* ---- close_window and open_app answer once it happened (FIX-2 and FIX-3 of the 0.8.9.6.2 QA) ----
 * A Linux app's window closes when the app lets go of it, a moment after it was asked (close answered closed:false
 * though it went); a new window draws its first tree a few frames after wm.open (a find right after open_app found
 * nothing). Both wait, over the next frames and never blocking the desktop, for at most HANDS_CLOSE_WAIT_MS or
 * HANDS_OPEN_WAIT_MS: close until the window is gone ({"closed":true}), open until the window's tree has nodes and the
 * same count twice in a row ("ready":true, false at the limit). The person's input answers at once with what is there;
 * Stop ends it as any action. Polled through the shell's "gone" and "ready".
 * A window that is still there is never just "closed":false (QA ws219, H-1: Mail's compose window saves its draft
 * before it goes, up to 6 s, and the answer said false for a window that then closed). The answer says which it is:
 *   {"closed":false,"dialog":true}   the window shows a dialog or a sheet of its own (the app is asking, e.g. about
 *                                    unsaved changes): answered as soon as it is seen, not at the limit;
 *   {"closed":false,"closing":true}  asked to close and not gone yet when the answer was given (the limit, or the
 *                                    person's input): it may still close; windows_context or events will say.
 * The limit is long enough for an app's own close flow (a draft saved first). */
#define HANDS_CLOSE_WAIT_MS 8000
#define HANDS_OPEN_WAIT_MS 3000
#define HANDS_LAUNCH_WAIT_MS 10000     /* an app that brings its own window (a Linux app starting): longer */
#define HANDS_WAIT_STEP_MS 60
static int wait_start(const char *bus, const HandsReq *r, const char *answer) {
    if (!answer) return 0;
    char win[HANDS_ID_MAX + 1] = "";
    if (r->call == HANDS_C_CLOSE) {
        if (strstr(answer, "\"closed\":true")) return 0;
        snprintf(win, sizeof win, "%s", r->window);
    } else {
        JDoc d;
        if (json_parse(answer, strlen(answer), &d, NULL, 0) || !d.root || d.root->type != J_OBJ) return 0;
        const char *w = json_str(d.root, "window");
        if (w && strlen(w) <= HANDS_ID_MAX) snprintf(win, sizeof win, "%s", w);
        json_free(&d);
    }
    if (!win[0]) return 0;
    memset(&S.P, 0, sizeof S.P);
    S.P.r.call = r->call;
    snprintf(S.P.r.window, sizeof S.P.r.window, "%s", win);
    S.P.text = strdup(answer);
    if (!S.P.text) return 0;
    snprintf(S.P.bus, sizeof S.P.bus, "%s", bus);
    S.P.on = 1;
    S.P.approved = S.approved;
    memcpy(S.P.a_win, S.a_win, sizeof S.P.a_win);
    S.P.a_dr = S.a_dr;
    S.P.phase = PH_WAIT;
    S.P.t0 = now();
    S.P.next = S.P.t0 + HANDS_WAIT_STEP_MS;
    S.P.until = S.P.t0 + (r->call == HANDS_C_CLOSE ? HANDS_CLOSE_WAIT_MS : !strncmp(win, "launch-", 7) ? HANDS_LAUNCH_WAIT_MS : HANDS_OPEN_WAIT_MS);
    S.P.seen = -1;
    return 1;
}
/* one look: 1 when what it waits for happened */
static int wait_look(void) {
    Jb a = { 0 };
    jb_s(&a, "{\"window\":");
    jb_q(&a, S.P.r.window);
    jb_s(&a, "}");
    char *q = jb_take(&a);
    char *r = shell_call(S.P.r.call == HANDS_C_CLOSE ? "gone" : "ready", q);
    free(q);
    if (!r) return 0;
    JDoc d;
    int done = 0;
    if (!json_parse(r, strlen(r), &d, NULL, 0) && d.root && d.root->type == J_OBJ) {
        if (S.P.r.call == HANDS_C_CLOSE) { done = json_bool(d.root, "gone", 0); S.P.asking = !done && json_bool(d.root, "asking", 0); }
        else {
            /* an app that brings its own window (open_app's "launch-N"): the shell names the window it brought */
            const char *w = json_str(d.root, "window");
            if (w && hands_id_ok(w) && strcmp(w, S.P.r.window)) { snprintf(S.P.r.window, sizeof S.P.r.window, "%s", w); S.P.seen = -1; }
            int n = (int)json_num(d.root, "n", -1);
            done = n > 0 && n == S.P.seen;
            S.P.seen = n;
        }
        json_free(&d);
    }
    free(r);
    return done;
}
/* known: what the last look said, -1 to look now */
static void wait_answer(int known) {
    int ok = known >= 0 ? known : wait_look();
    char out[512];
    if (S.P.r.call == HANDS_C_CLOSE) snprintf(out, sizeof out, ok ? "{\"closed\":true}" : S.P.asking ? "{\"closed\":false,\"dialog\":true}" : "{\"closed\":false,\"closing\":true}");
    else {
        /* the window that opened (a launched app's real one, "linux#149", once it came; null when none came in time),
         * the app, and whether the window's tree was there */
        JDoc d;
        const char *app = NULL;
        int parsed = S.P.text && !json_parse(S.P.text, strlen(S.P.text), &d, NULL, 0) && d.root && d.root->type == J_OBJ;
        if (parsed) app = json_str(d.root, "app");
        int launched = !strncmp(S.P.r.window, "launch-", 7);
        Jb a = { 0 };
        jb_s(&a, "{\"window\":");
        if (launched) jb_s(&a, "null");
        else jb_q(&a, S.P.r.window);
        if (app && hands_id_ok(app)) { jb_s(&a, ",\"app\":"); jb_q(&a, app); }
        jb_s(&a, ok && !launched ? ",\"ready\":true}" : ",\"ready\":false}");
        if (parsed) json_free(&d);
        char *t = jb_take(&a);
        snprintf(out, sizeof out, "%s", t ? t : "{\"ready\":false}");
        free(t);
    }
    plan_end(HANDS_OK, 0, out, 1);
}

/* ---- Handoff: the person's turn ---- */

int hands_turn_on(void) { return T.on; }

/* "hands: <kind> handoff <result>[ <reason>]": closed words only (never the message) */
static void turn_log(const char *result, int td) {
    if (!S.h || !S.h->event) return;
    const Client *k = client_of(T.bus);
    char j[160];
    snprintf(j, sizeof j, "{\"t\":\"log\",\"line\":\"hands: %s handoff %s%s%s\"}", hands_kind_word(k ? k->kind : HANDS_K_OTHER), result,
             td ? " " : "", td ? hands_td_word(td) : "");
    S.h->event(j);
}

/* one look through the shell (only what it knows of windows: gone, title, person-only, the dialog, a system prompt);
 * front: the window in front when none was named (its id into win). 0, or HANDS_E_* (why: the allowlist) */
static int turn_look(const char *window, int front, HandsLook *l, char *win, size_t wn, int *why) {
    memset(l, 0, sizeof *l);
    Jb a = { 0 };
    jb_s(&a, "{\"window\":");
    jb_q(&a, window);
    jb_s(&a, front ? ",\"front\":true," : ",\"front\":false,");
    allow_json(&a);
    jb_s(&a, "}");
    JDoc d;
    int w = 0;
    int rc = ask("turn", &a, &d, why ? why : &w);
    if (rc) return rc;
    const char *t = json_str(d.root, "title");
    const char *id = json_str(d.root, "window");
    l->gone = json_bool(d.root, "gone", 0);
    l->person_only = json_bool(d.root, "personOnly", 0);
    double dn = json_num(d.root, "dialog", 0);
    l->dialog = dn > 0 && dn < 2147483647.0 ? (int)dn : dn < 0 ? -1 : 0;
    l->prompt = json_bool(d.root, "prompt", 0);
    snprintf(l->title, sizeof l->title, "%s", t ? t : "");
    if (win && wn) snprintf(win, wn, "%s", id && hands_id_ok(id) ? id : "");
    l->valid = 1;
    json_free(&d);
    return HANDS_OK;
}

static void turn_free_extras(void) {
    free(T.pic);
    T.pic = NULL;
    T.picw = T.pich = 0;
    T.mark = T.lend = T.lend_front = T.pressed = 0;
    T.app[0] = 0;
}

/* extra: more members for the answer ("\"grant\":3,…"), or NULL */
static void turn_end_with(const char *result, int td, const char *extra, int reply) {
    if (!T.on) return;
    char out[256];
    double secs = (now() - T.t0) / 1000.0;
    /* "pressed": the person's own press landed on the marker first (only a yes; never where, when or what else) */
    const char *pr = T.mark && T.pressed ? ",\"pressed\":true" : "";
    if (td) snprintf(out, sizeof out, "{\"result\":\"%s\",\"reason\":\"%s\",\"seconds\":%.0f%s}", result, hands_td_word(td), secs < 0 ? 0 : secs, pr);
    else snprintf(out, sizeof out, "{\"result\":\"%s\",\"seconds\":%.0f%s%s%s}", result, secs < 0 ? 0 : secs, pr, extra ? "," : "", extra ? extra : "");
    turn_log(result, td);
    ev_kind("turn-ended", "result", result);
    char bus[64];
    snprintf(bus, sizeof bus, "%s", T.bus);
    int waiting = T.waiting, call = T.call ? T.call : HANDS_C_HANDOFF;
    if (reply && !waiting) {
        /* no call waits now (between two of lordos-mcp's): its next Handoff with the same message gets it */
        snprintf(T.left_bus, sizeof T.left_bus, "%s", T.bus);
        snprintf(T.left_msg, sizeof T.left_msg, "%s", T.msg);
        snprintf(T.left_out, sizeof T.left_out, "%s", out);
        T.left_at = now();
    }
    T.on = T.waiting = 0;
    turn_free_extras();
    /* the turn is the agent's again: its cursor back from rest where it was (a stop hides it right after instead) */
    if (strcmp(result, "stopped") && S.cur_shown) cur(HANDS_CUR_MOVE, S.cx, S.cy, 0, 0);
    tell();
    if (reply && waiting) done_send(bus, call, HANDS_OK, 0, out);
}
static void turn_end(const char *result, int td, int reply) { turn_end_with(result, td, NULL, reply); }

void hands_person_click(double x, double y) {
    /* the person's own press only: main.c passes no press delivered for an agent, and hands_delivering() is checked too */
    if (!T.on || !T.mark || T.pressed || hands_delivering()) return;
    if (!(x >= T.mx && x < T.mx + T.mw && y >= T.my && y < T.my + T.mh)) return;
    T.pressed = 1;
    turn_log("pressed", 0);
    tell();
}

int hands_resume(void) {
    if (!T.on || hands_delivering()) return -1;
    /* the person handed the turn back themselves: their yield doesn't hold the agent back now (their next input does) */
    S.person_seen = 0;
    turn_end("done", 0, 1);
    return 0;
}

const uint8_t *hands_turn_picture(int *w, int *h, unsigned *seq) {
    if (w) *w = T.on && T.pic ? T.picw : 0;
    if (h) *h = T.on && T.pic ? T.pich : 0;
    if (seq) *seq = T.picseq;
    return T.on ? T.pic : NULL;
}

/* ---- a lent window (docs/HANDS.md "Preparing a window") ---- */

int hands_grant_on(void) { return G.on; }

/* "hands: <kind> grant <begun|renewed|ended <why>> <id>": closed words and the grant's number */
static void grant_log(const char *what, const char *why) {
    if (!S.h || !S.h->event) return;
    const Client *k = client_of(G.bus);
    char j[192];
    snprintf(j, sizeof j, "{\"t\":\"log\",\"line\":\"hands: %s grant %s%s%s %d\"}", hands_kind_word(k ? k->kind : HANDS_K_OTHER), what,
             why ? " " : "", why ? why : "", G.id);
    S.h->event(j);
}

static void grant_unmark(void) {
    if (G.marked && S.h && S.h->grant_mark) S.h->grant_mark(NULL, 0);
    G.marked = 0;
    G.live = 0;
}

/* the shell's word on a window: whether it can be lent now, its roots, what person-only surfaces it shows (key), its id
 * (front: the one in front). 0, or HANDS_E_* */
static int grant_look(const char *window, int front, int *roots, int *nroots, char *key, size_t kn, char *win, size_t wn,
                      int *lendable, int *gone, int person, char *app, size_t an) {
    Jb a = { 0 };
    jb_s(&a, "{\"window\":");
    jb_q(&a, window);
    jb_s(&a, front ? ",\"front\":true," : ",\"front\":false,");
    allow_json(&a);
    jb_s(&a, "}");
    char *q = jb_take(&a);
    /* the person's tap asks as the person (not a call made for the agent); a refresh for the agent's call is the agent's */
    char *r = !q ? NULL : person ? (S.h && S.h->shell ? S.h->shell("grant", q) : NULL) : shell_call("grant", q);
    free(q);
    if (!r) return HANDS_E_FAILED;
    JDoc d;
    int bad = json_parse(r, strlen(r), &d, NULL, 0) || !d.root || d.root->type != J_OBJ;
    free(r);
    if (bad) return HANDS_E_FAILED;
    int rc = json_str(d.root, "error") ? HANDS_E_FAILED : HANDS_OK;
    *gone = json_bool(d.root, "gone", 0);
    *lendable = json_bool(d.root, "lendable", 0);
    const char *k = json_str(d.root, "key"), *id = json_str(d.root, "window");
    if (key && kn) snprintf(key, kn, "%s", k && strlen(k) <= HANDS_GRANT_KEY_MAX ? k : "");
    if (win && wn) snprintf(win, wn, "%s", id && hands_id_ok(id) ? id : "");
    const char *ap = json_str(d.root, "app");
    if (app && an) snprintf(app, an, "%s", ap && hands_id_ok(ap) ? ap : "");
    *nroots = 0;
    const JVal *l = json_get(d.root, "nodes");
    for (const JVal *v = l && l->type == J_ARR ? l->kid : NULL; v && *nroots < HANDS_GRANT_ROOTS; v = v->next)
        if (v->type == J_NUM && v->num > 0 && v->num < 1e9) roots[(*nroots)++] = (int)v->num;
    json_free(&d);
    return rc;
}

static void grant_end(const char *why) {
    if (!G.on) return;
    grant_log("ended", why);
    ev_kind("window-returned", "why", why);
    grant_unmark();
    memset(&G, 0, sizeof G);
    tell();
}

/* before the lent window's agent acts (refresh: look at the window again; else the roots known): its roots marked for
 * this call; any other client's call: nothing marked. The window gone, no longer lendable or showing other person-only
 * surfaces (another Settings page): the grant ends. */
static void grant_apply(const char *bus, int refresh) {
    if (!G.on || !bus || strcmp(G.bus, bus)) { grant_unmark(); return; }
    if (now() >= G.until) { grant_end("timeout"); return; }
    if (refresh) {
        int roots[HANDS_GRANT_ROOTS], n = 0, lendable = 0, gone = 0;
        char key[HANDS_GRANT_KEY_MAX + 1];
        G.live = 0;
        if (grant_look(G.window, 0, roots, &n, key, sizeof key, NULL, 0, &lendable, &gone, 0, NULL, 0)) { grant_unmark(); return; }  /* unknown: not lent now */
        if (gone) { grant_end("window-closed"); return; }
        if (!lendable || strcmp(key, G.key) || !n) { grant_end("surface-changed"); return; }
        memcpy(G.roots, roots, sizeof roots);
        G.nroots = n;
        G.next = now() + HANDS_TURN_LOOK_MS;
    }
    if (S.h && S.h->grant_mark) S.h->grant_mark(G.roots, G.nroots);
    G.marked = 1;
    G.live = 1;
}

/* (security scan 0.8.9.6.3, F4) before each character, chord or click of the lent window's agent: the window looked at
 * again (its person-only surfaces' key against the one the person lent, G.key) and its roots marked anew. A key typed a
 * moment ago may have switched the window to another person-only page (Settings > Network's search: "users"): the grant
 * ends there and so does the action, never reaching a page the person didn't lend. Another client's input: nothing. */
static int grant_recheck(const char *bus, int *why) {
    if (!G.on || !bus || strcmp(G.bus, bus)) return 0;
    grant_apply(bus, 1);
    if (G.on) return 0;
    *why = HANDS_WHY_GRANT_ENDED;
    return HANDS_E_REFUSED;
}

/* the grant ended while its agent's action ran through the lent window (a page change grant_tick saw, the time up): the
 * action stops at once instead of going on into what the window shows now */
static void grant_lost_plan(void) {
    if (!G.on && S.P.on && S.via_grant) plan_end(HANDS_E_REFUSED, HANDS_WHY_GRANT_ENDED, NULL, 1);
}

/* the window the shell opened for T.app is that app's (or, for a Settings page, shows exactly that page) */
static int app_matches(const char *want, const char *app, const char *key) {
    const char *colon = strchr(want, ':');
    if (!colon) return !strcmp(app, want);
    size_t al = (size_t)(colon - want), wl = strlen(want);
    if (strlen(app) != al || strncmp(app, want, al)) return 0;
    for (const char *p = key; *p; ) {                   /* key: the surfaces it shows, sorted, one space between */
        const char *e = strchr(p, ' ');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l == wl && !strncmp(p, want, wl)) return 1;
        p = e ? e + 1 : p + l;
    }
    return 0;
}

int hands_grant_accept(void) { return hands_grant_accept_window(NULL); }

int hands_grant_accept_window(const char *opened) {
    if (!T.on || !T.lend || hands_delivering()) return -1;
    /* a turn with app lends only the window LordOS opened for it at the person's press, and only that one */
    if (!!T.app[0] != !!(opened && opened[0])) return -1;
    if (opened && !hands_id_ok(opened)) return -1;
    const Client *k = client_of(T.bus);
    if (!k || k->st != CS_GRANTED) return -1;
    int roots[HANDS_GRANT_ROOTS], n = 0, lendable = 0, gone = 0;
    char key[HANDS_GRANT_KEY_MAX + 1], win[HANDS_ID_MAX + 1], app[HANDS_ID_MAX + 1];
    if (G.on) grant_end("replaced");
    const char *which = opened ? opened : T.lend_front ? "" : T.window;
    if (grant_look(which, !opened && T.lend_front, roots, &n, key, sizeof key, win, sizeof win, &lendable, &gone, 1, app, sizeof app) ||
        gone || !lendable || !n || !key[0] || !win[0]) return -2;
    if (opened && (strcmp(win, opened) || !app_matches(T.app, app, key))) return -2;
    memset(&G, 0, sizeof G);
    G.on = 1;
    G.id = ++grant_seq;
    snprintf(G.bus, sizeof G.bus, "%s", T.bus);
    snprintf(G.window, sizeof G.window, "%s", win);
    snprintf(G.key, sizeof G.key, "%s", key);
    memcpy(G.roots, roots, sizeof roots);
    G.nroots = n;
    G.t0 = now();
    G.until = G.t0 + 1000.0 * HANDS_GRANT_S;
    G.next = G.t0 + HANDS_TURN_LOOK_MS;
    grant_log("begun", NULL);
    handsev_emit_win("hands", "window-lent", NULL, NULL, G.window);
    /* the person answered: their yield doesn't hold the agent back now */
    S.person_seen = 0;
    Jb e = { 0 };
    char t[64];
    snprintf(t, sizeof t, "\"grant\":%d,\"minutes\":%d,\"window\":", G.id, HANDS_GRANT_S / 60);
    jb_s(&e, t);
    jb_q(&e, G.window);
    char *extra = jb_take(&e);
    turn_end_with("granted", 0, extra, 1);
    free(extra);
    return 0;
}

int hands_grant_renew(void) {
    if (!G.on || hands_delivering()) return -1;
    G.until = now() + 1000.0 * HANDS_GRANT_S;
    grant_log("renewed", NULL);
    tell();
    return 0;
}

void hands_grant_revoke(void) { if (G.on) grant_end("revoked"); }

/* the window a node belongs to (its frame's, or the window a menu, sheet or pop-up is tied to): the shell's "owner" */
static int owner_window(int node, char *out, size_t n) {
    out[0] = 0;
    Jb a = { 0 };
    char t[48];
    snprintf(t, sizeof t, "{\"node\":%d,", node);
    jb_s(&a, t);
    allow_json(&a);
    jb_s(&a, "}");
    JDoc d;
    int why = 0;
    if (ask("owner", &a, &d, &why)) return -1;
    const char *w = json_str(d.root, "window");
    if (w && hands_id_ok(w)) snprintf(out, n, "%s", w);
    json_free(&d);
    return out[0] ? 0 : -1;
}

/* The marker (security review of handoff v2, 2026-11-28): the ring looks like LordOS's own, so it may only go where the
 * agent could click: a ref or a point through the same gate as a click (not the system band, a prompt, a protected or
 * password field, a handsDeny place, a covered ref, outside the allowlist; a person-only surface only in the lent
 * window), and only on the turn's own window (its frame, or a menu, sheet or pop-up tied to it). A final control may be
 * marked: that is what the marker is for. window: the turn's window ("" none: no marker then). */
static int turn_marker(const HandsReq *r, const char *window, int *why) {
    T.mark = 0;
    int has_ref = !!r->ref[0], has_pt = r->x >= 0 && r->y >= 0;
    if (!has_ref && !has_pt) return HANDS_OK;
    Gate g;
    int rc = has_ref ? gate_ref(r->ref, 0, 0, &g, why) : gate_xy(r->x, r->y, 0, 0, &g, why);
    if (rc) return rc;
    char own[HANDS_ID_MAX + 1];
    if (!window || !window[0] || owner_window(has_ref ? g.ref_node : g.node, own, sizeof own) || strcmp(own, window)) {
        *why = HANDS_WHY_MARK_WINDOW;
        return HANDS_E_REFUSED;
    }
    if (has_ref) { T.mx = g.x - g.bw / 2; T.my = g.y - g.bh / 2; T.mw = g.bw; T.mh = g.bh; }
    else { T.mx = r->x - HANDS_MARK_R; T.my = r->y - HANDS_MARK_R; T.mw = T.mh = 2 * HANDS_MARK_R; }
    T.mark = 1;
    return HANDS_OK;
}

/* the picture: the window as the agent's own screenshot shows it (do_shot's window path: the same black areas), small, with
 * the marker drawn on it. Nothing comes from the agent but the window's id. None when it can't be taken. */
static void turn_picture(void) {
    if (!S.h->pic || !T.window[0]) return;
    Jb a = { 0 };
    jb_s(&a, "{\"window\":");
    jb_q(&a, T.window);
    jb_s(&a, ",");
    allow_json(&a);
    jb_s(&a, "}");
    JDoc d;
    int why = 0;
    if (ask("window", &a, &d, &why)) return;
    int node = (int)json_num(d.root, "node", 0), also[8], nalso = 0;
    double x = json_num(d.root, "x", 0), y = json_num(d.root, "y", 0), w = json_num(d.root, "w", 0), h = json_num(d.root, "h", 0);
    const JVal *sl = json_get(d.root, "sheets");
    for (const JVal *v = sl && sl->type == J_ARR ? sl->kid : NULL; v && nalso < 8; v = v->next)
        if (v->type == J_NUM && v->num > 0 && v->num < 1e9) also[nalso++] = (int)v->num;
    json_free(&d);
    if (node <= 0 || w < 1 || h < 1 || (S.h->node_place && S.h->node_place(node))) return;
    static int black[HANDS_BLACK_MAX];
    int nblack = 0;
    if (blackout(black, HANDS_BLACK_MAX, &nblack, &why)) return;
    char meta[256] = "";
    int iw = 0, ih = 0;
    uint8_t *rgb = S.h->pic(node, x, y, w, h, HANDS_PIC_MAXDIM, black, nblack, also, nalso, &iw, &ih, meta, sizeof meta);
    if (!rgb || iw < 1 || ih < 1 || iw > 4096 || ih > 4096) { free(rgb); return; }
    JDoc m;
    double lx = x, ly = y, lw = w, lh = h;
    if (!json_parse(meta, strlen(meta), &m, NULL, 0) && m.root && m.root->type == J_OBJ) {
        lx = json_num(m.root, "x", x); ly = json_num(m.root, "y", y); lw = json_num(m.root, "w", w); lh = json_num(m.root, "h", h);
        json_free(&m);
    }
    if (T.mark && lw >= 1 && lh >= 1) {
        double sx = iw / lw, sy = ih / lh;
        double cx = (T.mx + T.mw / 2 - lx) * sx, cy = (T.my + T.mh / 2 - ly) * sy;
        double rr = (T.mw > T.mh ? T.mw : T.mh) / 2 * (sx < sy ? sx : sy) + 6;
        if (rr < 8) rr = 8;
        hands_pic_ring(rgb, iw, ih, cx, cy, rr);
    }
    T.pic = rgb;
    T.picw = iw;
    T.pich = ih;
    T.picseq = ++pic_seq;
}

/* Handoff and Handoff2: begin the person's turn, or wait on the one this client began. HANDS_E_PENDING: answered when it
 * ends or after HANDS_TURN_POLL_MS */
static int turn_call(const char *bus, const HandsReq *r, char **out, int *why) {
    double t = now();
    char msg[HANDS_TURN_TEXT_MAX + 1];
    int two = r->call == HANDS_C_HANDOFF2;
    if (!r->text || (two ? hands_clean_steps(r->text, msg, sizeof msg) : hands_clean_message(r->text, msg, sizeof msg))) return HANDS_E_ARGS;
    if (two && (r->flags & ~HANDS_TURN_F_ALL)) return HANDS_E_ARGS;
    if (T.on) {
        if (strcmp(T.bus, bus) || T.waiting) return HANDS_E_BUSY;          /* one turn, one waiting call */
        T.waiting = 1;
        T.call = r->call;
        T.poll_until = t + HANDS_TURN_POLL_MS;
        return HANDS_E_PENDING;
    }
    if (T.left_bus[0] && !strcmp(T.left_bus, bus) && !strcmp(T.left_msg, msg) && t - T.left_at < 60000) {
        T.left_bus[0] = 0;
        *out = strdup(T.left_out);
        return *out ? HANDS_OK : HANDS_E_FAILED;
    }
    T.left_bus[0] = 0;
    HandsLook l;
    char win[HANDS_ID_MAX + 1] = "";
    int rc = turn_look(r->window, !r->window[0], &l, win, sizeof win, why);
    if (rc) return rc;
    if (r->window[0] && l.gone) return HANDS_E_NOTFOUND;
    /* (0.8.9.6.3) app: a person-only app or Settings page for LordOS to open at the person's press and lend; only with
     * grant, never with a marker (its window doesn't exist yet) nor a window named. The shell says which one it is. */
    char lapp[HANDS_ID_MAX + 1] = "";
    if (two && r->app[0]) {
        if (!(r->flags & HANDS_TURN_F_LEND) || r->ref[0] || r->x >= 0 || r->window[0]) return HANDS_E_ARGS;
        Jb la = { 0 };
        jb_s(&la, "{\"app\":");
        jb_q(&la, r->app);
        jb_s(&la, ",");
        allow_json(&la);
        jb_s(&la, "}");
        JDoc ld;
        if ((rc = ask("lendApp", &la, &ld, why))) return rc;
        const char *id = json_str(ld.root, "app");
        if (id && hands_id_ok(id)) snprintf(lapp, sizeof lapp, "%s", id);
        json_free(&ld);
        if (!lapp[0]) { *why = HANDS_WHY_NOT_GRANTABLE; return HANDS_E_REFUSED; }
    }
    turn_free_extras();
    memset(&T, 0, sizeof T);
    if (two && (rc = turn_marker(r, r->window[0] ? r->window : win, why))) return rc;
    snprintf(T.app, sizeof T.app, "%s", lapp);
    T.front = !r->window[0];
    T.on = 1;
    T.waiting = 1;
    T.call = r->call;
    T.hint = r->hint;
    snprintf(T.bus, sizeof T.bus, "%s", bus);
    snprintf(T.msg, sizeof T.msg, "%s", msg);
    snprintf(T.window, sizeof T.window, "%s", r->window[0] ? r->window : win);
    if (two && (r->flags & HANDS_TURN_F_LEND)) { T.lend = 1; T.lend_front = !r->window[0] && !T.app[0]; }
    if (two && (r->flags & HANDS_TURN_F_PICTURE)) turn_picture();
    T.base = l;
    T.t0 = t;
    T.until = t + 1000.0 * (r->amount > 0 ? r->amount : HANDS_TURN_DEFAULT_S);
    T.next = t + HANDS_TURN_LOOK_MS;
    T.poll_until = t + HANDS_TURN_POLL_MS;
    cur(HANDS_CUR_REST, 0, 0, 0, 0);            /* the agent's cursor rests, dimmed at its spot: the screen is the person's */
    { const Client *tk = client_of(bus); ev_kind("turn-started", "agent", hands_kind_word(tk ? tk->kind : HANDS_K_OTHER)); }
    turn_log("begun", 0);
    tell();
    return HANDS_E_PENDING;
}

static void turn_tick(void) {
    if (!T.on) return;
    Client *k = client_of(T.bus);
    if (!S.on || !k || k->st != CS_GRANTED) { turn_end("stopped", 0, 1); return; }
    double t = now();
    if (t >= T.until) { turn_end("timeout", 0, 1); return; }
    if (T.hint != HANDS_HINT_NONE && t >= T.next) {
        T.next = t + HANDS_TURN_LOOK_MS;
        HandsLook l;
        if (!turn_look(T.window, 0, &l, NULL, 0, NULL)) {
            if (t - T.t0 < HANDS_TURN_SETTLE_MS) { T.base = l; T.cand = 0; }     /* the agent's last action settling */
            else {
                /* the window in front when no window was named is often the agent's own terminal, whose title
                 * changes by itself (a spinner): its title is never the sign (ws185 QA) */
                if (T.front) snprintf(l.title, sizeof l.title, "%s", T.base.title);
                /* the same change on two looks in a row (a title flickering while a page loads is not the end) */
                int td = hands_turn_change(T.hint, &T.base, &l);
                if (td && td == T.cand) { turn_end("detected", td, 1); return; }
                T.cand = td;
            }
        }
    }
    if (T.waiting && t >= T.poll_until) {
        /* still the person's: lordos-mcp asks again */
        T.waiting = 0;
        if (S.done) S.done(T.bus, T.call ? T.call : HANDS_C_HANDOFF, HANDS_OK, 0, "{\"result\":\"waiting\"}");
    }
}

/* the lent window's own life: its time, the window closing or changing, its agent stopped (a look every
 * HANDS_TURN_LOOK_MS while nothing else asks) */
static void grant_tick(void) {
    if (!G.on) return;
    Client *k = client_of(G.bus);
    if (!S.on || !k || k->st != CS_GRANTED) { grant_end("stopped"); return; }
    double t = now();
    if (t >= G.until) { grant_end("timeout"); return; }
    /* (security scan 0.8.9.6.3, F4) a look during the agent's action too: a human-mode plan types for seconds */
    if (t < G.next) return;
    G.next = t + HANDS_TURN_LOOK_MS;
    int roots[HANDS_GRANT_ROOTS], n = 0, lendable = 0, gone = 0;
    char key[HANDS_GRANT_KEY_MAX + 1];
    int live = G.live;
    G.live = 1;                         /* the look names the lent window, as for its agent */
    int rc = grant_look(G.window, 0, roots, &n, key, sizeof key, NULL, 0, &lendable, &gone, 1, NULL, 0);
    G.live = live;
    if (rc) return;
    if (gone) grant_end("window-closed");
    else if (!lendable || strcmp(key, G.key) || !n) grant_end("surface-changed");
}

static void plan_step(void);
static void approve_tick(void);
void hands_tick(void) {
    turn_tick();
    grant_tick();
    approve_tick();
    alma_tick();
    busy_tick();
    grant_lost_plan();
    if (!S.P.on || !S.h) return;
    grant_apply(S.P.bus, 0);            /* the lent window's roots for its agent's action in progress, none for another's */
    grant_lost_plan();
    if (!S.P.on) return;
    Client *k = client_of(S.P.bus);
    if (!S.on || !k || k->st != CS_GRANTED) { plan_end(HANDS_E_STOPPED, 0, NULL, 1); return; }
    /* the action's own connection: its level now (the person may have lowered it meanwhile), its approval */
    ctx_set(S.P.bus, S.P.r.call, S.P.r.action);
    S.approved = S.P.approved;
    memcpy(S.a_win, S.P.a_win, sizeof S.a_win);
    S.a_dr = S.P.a_dr;
    plan_step();
    ctx_clear();
}
static void plan_step(void) {
    double t = now(), x, y;
    int why = 0, rc;
    Gate g;
    switch (S.P.phase) {
    case PH_GLIDE:
        if (!hands_glide_at(&S.P.g, t - S.P.t0, &x, &y)) { cur(HANDS_CUR_MOVE, x, y, 0, 0); return; }
        cur(HANDS_CUR_MOVE, x, y, 0, 0);
        if (S.P.r.call == HANDS_C_TYPE) { S.P.phase = PH_TYPE; S.P.next = t; return; }
        /* the pointer over the target (a person's hover: its highlight shows), gated, then a short pause */
        if (S.P.r.call != HANDS_C_SETVALUE) {
            if ((rc = regate(1, &g, &why))) { plan_end(rc, why, NULL, 1); return; }
            inject_begin();
            S.h->move(g.x, g.y);
            rc = inject_end(&why);
            S.last_agent = now();
            S.agent_seq = ++S.seq;
            S.events++;
            if (!S.P.on) return;                /* ended while the move was delivered */
            if (rc) { plan_end(rc, why, NULL, 1); return; }
        }
        if (S.P.r.call == HANDS_C_POINTER && S.P.r.action == HANDS_P_HOVER) {
            char *out = NULL;
            rc = do_pointer(&S.P.r, &out, &why);
            plan_end(rc, why, out, 1);
            free(out);
            return;
        }
        S.P.phase = PH_HOVER;
        S.P.next = t + hands_hover_ms(S.reduce, &S.seed);
        return;
    case PH_HOVER:
        if (t >= S.P.next) plan_act(t);
        return;
    case PH_DRAG: {
        int arrived = hands_glide_at(&S.P.g, t - S.P.t0, &x, &y);
        if (arrived && ((rc = gate_end(S.P.r.x2, S.P.r.y2, &g, &why)) || (rc = droid_drag(&S.P.dr0, &why)))) {
            /* the drop's place is refused now: let go where the drag began (allowed when it began) */
            x = S.P.tx;
            y = S.P.ty;
        } else rc = 0;
        inject_begin();
        S.h->move(x, y);
        {
            int dw = 0, dr = inject_end(&dw);
            if (!S.P.on) return;                /* ended (and released) while the move was delivered */
            if (dr && !rc) { plan_end(HANDS_E_REFUSED, dw, NULL, 1); return; }
        }
        S.last_agent = now();
        S.agent_seq = ++S.seq;
        S.events++;
        cur(HANDS_CUR_MOVE, x, y, 0, 0);
        if (!arrived) return;
        char out[96];
        snprintf(out, sizeof out, "{\"x\":%.2f,\"y\":%.2f}", x, y);
        plan_end(rc, why, rc ? NULL : out, 1);     /* releases the button */
        return;
    }
    case PH_SCROLL: {
        if (t < S.P.next) return;
        if ((rc = regate(1, &g, &why))) { plan_end(rc, why, NULL, 1); return; }
        int dx, dy;
        wheel_of(S.P.r.dir, S.P.steps[S.P.step], &dx, &dy);
        inject_begin();
        S.h->move(g.x, g.y);
        V.begun = 1;
        S.h->wheel(dx, dy);
        rc = inject_end(&why);
        S.last_agent = now();
        S.agent_seq = ++S.seq;
        S.events += 2;
        if (!S.P.on) return;                    /* ended while the wheel was delivered */
        if (rc) { plan_end(rc, why, NULL, 1); return; }
        if (++S.P.step >= S.P.nsteps) { plan_end(HANDS_OK, 0, NULL, 1); return; }
        S.P.next = t + (S.reduce ? 30 : HANDS_SCROLL_STEP);
        return;
    }
    case PH_WAIT:
        if (t < S.P.next) return;
        if (wait_look()) { wait_answer(1); return; }
        /* close_window: the app asks (a dialog or a sheet of that window): said now, there is nothing to wait for */
        if (S.P.r.call == HANDS_C_CLOSE && S.P.asking) { wait_answer(0); return; }
        if (t >= S.P.until) { wait_answer(0); return; }
        S.P.next = t + HANDS_WAIT_STEP_MS;
        return;
    case PH_TYPE: {
        if (t < S.P.next) return;
        const char *s = S.P.text ? S.P.text : "";
        size_t n = S.P.r.text_len, off = S.P.off;
        if (off >= n) { plan_end(HANDS_OK, 0, NULL, 1); return; }
        /* the whole key gate before every character: a Tab, a dialog or a click may have moved the keys meanwhile; and the
         * lent window looked at again (the last character may have switched it to a page the person didn't lend) */
        if ((rc = grant_recheck(S.P.bus, &why)) || (rc = gate(GATE_KEYS, NULL, &why))) { plan_end(rc, why, NULL, 1); return; }
        if (!lent_text_ok(s + off, 1)) { plan_end(HANDS_E_REFUSED, HANDS_WHY_GRANT_KEY, NULL, 1); return; }
        if (s[off] == '\n') { HandsChord e = { 0 }; e.code = KEY_ENTER; if (enter_refused(&e, &why)) { plan_end(HANDS_E_REFUSED, why, NULL, 1); return; } }
        pulse();
        size_t l = 1;
        while (off + l < n && ((unsigned char)s[off + l] & 0xc0) == 0x80) l++;
        int w = 0, dw = 0;
        unsigned char ch = (unsigned char)s[off];  /* the text is the plan's: freed if the delivery ends it */
        inject_begin();
        V.begun = 1;
        if (s[off] == '\n' || s[off] == '\t') {
            HandsChord c = { 0 };
            c.code = s[off] == '\n' ? KEY_ENTER : KEY_TAB;
            S.h->key(&c);
        } else w = S.h->type(s + off, l);
        if (inject_end(&dw) && !w) w = dw;
        S.last_agent = now();
        S.agent_seq = ++S.seq;
        S.events++;
        if (!S.P.on) return;                    /* ended (its text freed) while the character was delivered */
        if (w) { plan_end(HANDS_E_REFUSED, w, NULL, 1); return; }
        S.P.off = off + l;
        if (S.P.off >= n) { plan_end(HANDS_OK, 0, NULL, 1); return; }
        S.P.next = t + hands_type_ms(ch, S.P.chars, &S.seed);
        return;
    }
    }
}

double hands_timeout(void) {
    double tt = -1;
    if (T.on) {
        double n = T.until;
        if (T.hint != HANDS_HINT_NONE && T.next < n) n = T.next;
        if (T.waiting && T.poll_until < n) n = T.poll_until;
        tt = n - now();
        if (tt < 0) tt = 0;
    }
    if (G.on) {
        double g = (G.next < G.until ? G.next : G.until) - now();
        if (g < 0) g = 0;
        if (tt < 0 || g < tt) tt = g;
    }
    if (A.on) {
        double a = (A.settle ? A.look_at + DROID_LOOK_MS : A.go ? A.go_at : A.until) - now();
        if (a < 0) a = 0;
        if (tt < 0 || a < tt) tt = a;
    }
    if (AL.order) {                     /* Alma's queued step, its card's time, the order's end */
        double a = AL.q.on && !AL.q.running ? 20 : 250;
        if (tt < 0 || a < tt) tt = a;
    }
    if (S.busy && hands_active()) {     /* the banner folds when its agent has been silent long enough */
        double i = S.busy_at + HANDS_IDLE_MS - now();
        if (i < 0) i = 0;
        if (tt < 0 || i < tt) tt = i;
    }
    if (!S.P.on) return tt;
    if (S.P.phase == PH_GLIDE || S.P.phase == PH_DRAG) return 8;     /* a frame (the loop paints at the display's pace) */
    double d = S.P.next - now();
    if (d < 0) d = 0;
    return tt >= 0 && tt < d ? tt : d;
}

static int call_run(const char *bus, const HandsReq *r, char **out, uint8_t **png, size_t *png_len, int *why);
static int approve_start(const char *bus, const HandsReq *r);

/* the window a look, a close or a handoff names, as the shell knows it, for its record: its id, app, kind and title
 * (no title of a person-only window). Asked once per window and half second: reads come in bursts */
static void look_window(const HandsReq *r) {
    memset(&S.lw, 0, sizeof S.lw);
    if (!S.h || !S.h->record || !S.h->shell) return;
    int named = r->call == HANDS_C_READ || r->call == HANDS_C_FIND || r->call == HANDS_C_CLOSE || r->call == HANDS_C_HANDOFF ||
                r->call == HANDS_C_HANDOFF2 || (r->call == HANDS_C_SHOT && r->shot == HANDS_SHOT_WINDOW);
    if (!named) return;
    static struct { char win[HANDS_ID_MAX + 1], app[HANDS_ID_MAX + 1], wkind[16], title[HANDS_REC_TITLE_MAX + 1]; } keep;
    double t = now();
    if (S.lw_at > 0 && t - S.lw_at < 500 && !strcmp(S.lw_id, r->window)) { memcpy(&S.lw, &keep, sizeof S.lw); return; }
    Jb a = { 0 };
    jb_s(&a, "{\"window\":");
    jb_q(&a, r->window);
    jb_s(&a, ",");
    allow_json(&a);
    jb_s(&a, "}");
    JDoc d;
    int w = 0;
    if (ask("winfo", &a, &d, &w)) return;
    take_word(d.root, "win", S.lw.win, sizeof S.lw.win);
    take_word(d.root, "app", S.lw.app, sizeof S.lw.app);
    take_word(d.root, "kind", S.lw.wkind, sizeof S.lw.wkind);
    const char *ti = json_str(d.root, "title");
    if (ti) clean_text(ti, S.lw.title, sizeof S.lw.title, HANDS_REC_TITLE_MAX);
    json_free(&d);
    memcpy(&keep, &S.lw, sizeof keep);
    snprintf(S.lw_id, sizeof S.lw_id, "%s", r->window);
    S.lw_at = t;
}
/* a call refused at the door (Hands off, stopped, the person's turn or input, the rate limit, an approval waiting): a
 * record for a connection the person let in, at most two a second (the rest counted in the next record's
 * "suppressed"): a connection that hammers the door can't fill the trail */
static void door_record(const Client *k, const HandsReq *r, int rc) {
    if (!S.h || !S.h->record || !k || (k->st != CS_GRANTED && k->st != CS_STOPPED) || r->call == HANDS_C_STATUS) return;
    if (!hands_rate_take(&S.door, now(), 2, 10)) { if (S.suppressed < 1000000000u) S.suppressed++; return; }
    unsigned tr = S.tr;
    S.tr = 0;
    memset(&S.lw, 0, sizeof S.lw);
    rec_call(k->kind, level_of(k), r->call, r->action, rc, 0, 0);
    S.tr = tr;
}
static int hands_call_in(const char *bus, const HandsReq *r, char **out, uint8_t **png, size_t *png_len, int *why);
int hands_call(const char *bus, const HandsReq *r, char **out, uint8_t **png, size_t *png_len, int *why) {
    RC.have = 1; RC.r = r; RC.bus = bus; RC.t0 = now(); RC.ev0 = handsev_last(); RC.approval = 0;
    int rc = hands_call_in(bus, r, out, png, png_len, why);
    /* answered later: the action in progress or the approval that waits keeps when it came */
    if (rc == HANDS_E_PENDING) {
        if (S.P.on && !strcmp(S.P.bus, bus) && !S.P.rt0) { S.P.rt0 = RC.t0; S.P.rev0 = RC.ev0; }
        if (A.on && !strcmp(A.bus, bus) && !A.rt0) { A.rt0 = RC.t0; A.rev0 = RC.ev0; }
    }
    memset(&RC, 0, sizeof RC);
    return rc;
}
static int hands_call_in(const char *bus, const HandsReq *r, char **out, uint8_t **png, size_t *png_len, int *why) {
    *out = NULL;
    if (png) *png = NULL;
    if (png_len) *png_len = 0;
    *why = 0;
    Client *k = client_of(bus);
    int kind = k ? k->kind : HANDS_K_OTHER;
    int rc = hands_may(bus, r->call);
    if (!rc && is_input(r->call)) { S.agent_kind = kind; S.agent_level = level_of(k); }
    if (rc) {
        if (rc != HANDS_E_RATE) log_call(kind, r->call, r->action, rc, 0);
        door_record(k, r, rc);
        return rc;
    }
    if (r->call != HANDS_C_STATUS) busy_touch();        /* the banner whole before anything of the call happens */
    look_window(r);
    /* the connection's level against the call's own risk: what it never allows is refused here, before anything is
     * looked at (the target's risk comes at the gate) */
    int level = level_of(k);
    int acts = is_input(r->call) || r->call == HANDS_C_HANDOFF || r->call == HANDS_C_HANDOFF2;
    if (acts) target_clear();
    if (hands_level_decide(level, hands_call_risk(r->call)) != HANDS_D_ALLOW) {
        *why = HANDS_WHY_POLICY;
        log_call(kind, r->call, r->action, HANDS_E_REFUSED, *why);
        unsigned tr = S.tr;
        S.tr = 0;
        audit(kind, level, r->call, r->action, HANDS_E_REFUSED, *why);
        S.tr = tr;
        return HANDS_E_REFUSED;
    }
    ctx_set(bus, r->call, r->action);
    unsigned long ev0 = S.events;
    rc = call_run(bus, r, out, png, png_len, why);
    if (rc == HANDS_E_APPROVE) {
        /* the level asks the person first. Only before anything of the call was delivered: an input that turned danger
         * half-way (a Tab moved the keys into a terminal) stops there, refused */
        if (*out) { free(*out); *out = NULL; }
        int as = S.events != ev0 ? -1 : approve_start(bus, r);
        /* -2: more than the prompt can show whole: never asked (policy: at this level a terminal takes one shown line) */
        if (as) { rc = HANDS_E_REFUSED; *why = as == -2 ? HANDS_WHY_POLICY : HANDS_WHY_APPROVAL; }
        else { ctx_clear(); return HANDS_E_PENDING; }
    }
    /* answered later, and not a human-mode action (plan_end writes that one's line when it ends): an app opening, a
     * window closing, a handoff. Its line in the person's log now: it was let through */
    if (rc == HANDS_E_PENDING && !(S.P.on && !strcmp(S.P.bus, bus))) audit(kind, level, r->call, r->action, HANDS_OK, 0);
    if (rc != HANDS_E_PENDING) {
        if (!(r->call == HANDS_C_EVENTS && S.ev_quiet)) log_call(kind, r->call, r->action, rc, *why);
        if (acts) audit(kind, level, r->call, r->action, rc, *why);
        else {
            /* a read has no target: the last action's (a plan's in progress keeps its own) is not this line's */
            unsigned tr = S.tr;
            char ta = S.t_app[0], tro = S.t_role[0], tn = S.t_name[0];
            S.tr = 0; S.t_app[0] = S.t_role[0] = S.t_name[0] = 0;
            audit(kind, level, r->call, r->action, rc, *why);
            S.tr = tr; S.t_app[0] = ta; S.t_role[0] = tro; S.t_name[0] = tn;
        }
    }
    ctx_clear();
    return rc;
}

/* the call itself, the connection allowed and its level set (hands_call, and again after the person's yes) */
static int call_run(const char *bus, const HandsReq *r, char **out, uint8_t **png, size_t *png_len, int *why) {
    Client *k = client_of(bus);
    int kind = k ? k->kind : HANDS_K_OTHER;
    int rc;
    (void)kind;
    /* one action at a time: there is one agent cursor (another client's input waits for it) */
    if (S.P.on && (is_input(r->call) || r->call == HANDS_C_HANDOFF || r->call == HANDS_C_HANDOFF2)) return HANDS_E_BUSY;
    /* the lent window: its roots for its own agent's call (looked at again now), nothing for anyone else's */
    grant_apply(bus, 1);
    if (G.live && (r->call == HANDS_C_READ || r->call == HANDS_C_FIND || r->call == HANDS_C_SHOT) && !strcmp(r->window, G.window)) S.via_grant = 1;
    if ((r->call == HANDS_C_POINTER || r->call == HANDS_C_SCROLL || r->call == HANDS_C_TYPE || r->call == HANDS_C_SETVALUE) &&
        mode_of(bus) == HANDS_MODE_HUMAN) {
        return plan_start(bus, r, why);
    }
    Jb a = { 0 };
    switch (r->call) {
    case HANDS_C_STATUS: {
        jb_s(&a, "{");
        allow_json(&a);
        jb_s(&a, "}");
        rc = shell_pass("status", &a, out, why);
        break;
    }
    case HANDS_C_WINDOWS:
        jb_s(&a, "{");
        allow_json(&a);
        jb_s(&a, "}");
        rc = shell_pass("windows", &a, out, why);
        break;
    case HANDS_C_READ: {
        char t[96];
        jb_s(&a, "{\"window\":");
        jb_q(&a, r->window);
        snprintf(t, sizeof t, ",\"filter\":\"%s\",\"depth\":%d,", r->filter ? "interactive" : "all", r->depth);
        jb_s(&a, t);
        allow_json(&a);
        apps_json(&a, r->window, r->filter, r->depth);
        jb_s(&a, "}");
        rc = shell_pass("read", &a, out, why);
        break;
    }
    case HANDS_C_FIND:
        jb_s(&a, "{\"window\":");
        jb_q(&a, r->window);
        jb_s(&a, ",\"query\":");
        jb_q(&a, r->text);
        jb_s(&a, ",");
        allow_json(&a);
        apps_json(&a, r->window, 0, HANDS_DEPTH_MAX);
        jb_s(&a, "}");
        rc = shell_pass("find", &a, out, why);
        break;
    case HANDS_C_POINTER: rc = do_pointer(r, out, why); break;
    case HANDS_C_SCROLL: rc = do_scroll(r, why); break;
    case HANDS_C_KEY: call_bus = bus; rc = do_key(r, why); call_bus = NULL; break;
    case HANDS_C_TYPE: call_bus = bus; rc = do_type(r, why); call_bus = NULL; break;
    case HANDS_C_SETVALUE: rc = do_setvalue(r, why); break;
    case HANDS_C_SHOT: rc = do_shot(r, out, png, png_len, why); break;
    case HANDS_C_OPENAPP:
        jb_s(&a, "{\"app\":");
        jb_q(&a, r->app);
        jb_s(&a, ",");
        allow_json(&a);
        jb_s(&a, "}");
        inject_begin();
        rc = shell_pass("open", &a, out, why);
        inject_end(NULL);                       /* its own answer says what happened */
        if (!rc && *out && S.h->record) {
            /* for its record: the app that name was taken for, and the window */
            JDoc od;
            if (!json_parse(*out, strlen(*out), &od, NULL, 0)) {
                if (od.root && od.root->type == J_OBJ) { take_word(od.root, "app", S.lw.app, sizeof S.lw.app); take_word(od.root, "window", S.lw.win, sizeof S.lw.win); }
                json_free(&od);
            }
        }
    S.last_agent = now();
    S.agent_seq = ++S.seq;
        if (!rc && wait_start(bus, r, *out)) { free(*out); *out = NULL; free(a.p); return HANDS_E_PENDING; }
        break;
    case HANDS_C_OPENPATH:
        jb_s(&a, "{\"path\":");
        jb_q(&a, r->text);
        jb_s(&a, ",");
        allow_json(&a);
        jb_s(&a, "}");
        inject_begin();
        rc = shell_pass("openPath", &a, out, why);
        inject_end(NULL);                       /* its own answer says what happened */
    S.last_agent = now();
    S.agent_seq = ++S.seq;
        break;
    case HANDS_C_CLOSE:
        jb_s(&a, "{\"window\":");
        jb_q(&a, r->window);
        jb_s(&a, ",");
        allow_json(&a);
        jb_s(&a, "}");
        inject_begin();
        rc = shell_pass("close", &a, out, why);
        inject_end(NULL);                       /* its own answer says what happened */
    S.last_agent = now();
    S.agent_seq = ++S.seq;
        if (!rc && wait_start(bus, r, *out)) { free(*out); *out = NULL; free(a.p); return HANDS_E_PENDING; }
        break;
    case HANDS_C_APPLOG: {
        char t[64];
        jb_s(&a, "{\"app\":");
        jb_q(&a, r->app);
        jb_s(&a, ",\"pattern\":");
        jb_q(&a, r->text ? r->text : "");
        snprintf(t, sizeof t, ",\"max\":%d,", r->amount);
        jb_s(&a, t);
        allow_json(&a);
        jb_s(&a, "}");
        rc = shell_pass("log", &a, out, why);
        break;
    }
    case HANDS_C_HANDOFF:
    case HANDS_C_HANDOFF2:
        rc = turn_call(bus, r, out, why);
        if (rc == HANDS_E_PENDING) { free(a.p); return rc; }
        break;
    case HANDS_C_LEVEL: rc = hands_set_level(bus, r->mode, out); break;
    case HANDS_C_EVENTS: {
        /* what happened since the reader's last number: closed words only (handsev.h), an allowlist's filter applied */
        unsigned long long l0 = r->after;
        *out = handsev_since_for(r->after, r->amount > 0 && r->amount <= HANDS_EVENTS_MAX ? r->amount : HANDS_EVENTS_MAX, ev_keep, NULL);
        rc = *out ? HANDS_OK : HANDS_E_FAILED;
        /* a poll that found nothing new is not a line of anyone's log (lordos-mcp's wait asks several times a second) */
        S.ev_quiet = *out && strstr(*out, "\"events\":[]") && l0 <= handsev_last();
        break;
    }
    case HANDS_C_MODE: {
        /* the connection's own motion (lordos-mcp's hands_mode, a call's mode): default follows the desktop's */
        if (k) k->mode = r->mode;
        char t[96];
        snprintf(t, sizeof t, "{\"mode\":\"%s\",\"effective\":\"%s\"}", hands_mode_word(r->mode), hands_mode_word(mode_of(bus)));
        *out = strdup(t);
        rc = *out ? HANDS_OK : HANDS_E_FAILED;
        break;
    }
    default: rc = HANDS_E_ARGS;
    }
    free(a.p);
    if (!rc && k) { k->actions++; if (is_input(r->call)) tell(); }
    if (rc && *out) { free(*out); *out = NULL; }
    return rc;
}

/* ---- an approval (level approve): the call waits for the person's yes ---- */

/* What the person approves is what they were shown: a text for a terminal must fit the prompt whole (one line of at
 * most HANDS_APPROVE_TEXT bytes, no control or format character; one line break at its end, shown as ⏎, is the Enter that
 * runs it). Longer or with more lines: not asked at all (the agent sends it in pieces, each one shown). */
int hands_approve_showable(const char *t, size_t n) {
    if (!t) return 1;
    if (n && t[n - 1] == '\n') n--;
    if (n > HANDS_APPROVE_TEXT) return 0;
    char b[HANDS_APPROVE_TEXT + 1];
    memcpy(b, t, n);
    b[n] = 0;
    return hands_text_ok(b, n, HANDS_APPROVE_TEXT, 0);
}
/* a closed list, not a list of what to refuse: Ctrl and Shift only, with a character or one of the keys a line editor and
 * a shell take. So never the menu key, a function key, Insert, Alt or Super (with a key or alone: a lone modifier is a key
 * code of its own), which open menus and shortcuts the prompt can't spell out (and, in Android, its own screens) */
static int chord_listed(const HandsChord *c) {
    static const int ok[] = { KEY_ENTER, KEY_KPENTER, KEY_TAB, KEY_ESC, KEY_BACKSPACE, KEY_DELETE, KEY_HOME, KEY_END,
                              KEY_PAGEUP, KEY_PAGEDOWN, KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_SPACE };
    if (c->mods & ~(unsigned)(HANDS_M_CTRL | HANDS_M_SHIFT)) return 0;
    if (!c->code) return c->ch[0] != 0;
    for (size_t k = 0; k < sizeof ok / sizeof ok[0]; k++) if (c->code == ok[k]) return 1;
    return 0;
}
int hands_droid_chord_ok(const HandsChord *c) { return c && chord_listed(c); }
int hands_approve_askable(const HandsReq *r) {
    if (!r || (r->call != HANDS_C_TYPE && r->call != HANDS_C_KEY)) return 0;
    if (!hands_approve_showable(r->text, r->text_len)) return 0;
    if (r->call == HANDS_C_KEY) {
        HandsChord c[8];
        int n = 0;
        if (!r->text || hands_chords(r->text, c, 8, &n)) return 0;
        for (int i = 0; i < n; i++) if (hands_paste_chord(&c[i]) || !chord_listed(&c[i])) return 0;
    }
    return 1;
}
/* what the person may be asked about in an Android app: a click but the middle one, a drag, the wheel, a hover, text, listed keys */
static int droid_askable(const HandsReq *r) {
    if (r->call == HANDS_C_POINTER) return r->action != HANDS_P_MIDDLE;
    if (r->call == HANDS_C_SCROLL || r->call == HANDS_C_TYPE) return 1;
    if (r->call != HANDS_C_KEY) return 0;
    HandsChord c[8];
    int n = 0;
    if (!r->text || hands_chords(r->text, c, 8, &n)) return 0;
    for (int i = 0; i < n; i++) if (!chord_listed(&c[i])) return 0;
    return 1;
}
/* the Android window as the agent's own screenshot shows it (the same black areas), its longest side at most maxdim; sx, sy its scale. malloc'd */
static uint8_t *droid_shot(const HandsDroid *d, int maxdim, int *iw, int *ih, double *sx, double *sy) {
    static int black[HANDS_BLACK_MAX];
    int nblack = 0, why = 0;
    char meta[256] = "";
    if (!S.h->pic || d->node <= 0 || d->w < 1 || d->h < 1 || blackout(black, HANDS_BLACK_MAX, &nblack, &why)) return NULL;
    uint8_t *rgb = S.h->pic(d->node, d->x, d->y, d->w, d->h, maxdim, black, nblack, NULL, 0, iw, ih, meta, sizeof meta);
    if (!rgb || *iw < 1 || *ih < 1 || *iw > 4096 || *ih > 4096) { free(rgb); return NULL; }
    double w = d->w, h = d->h;
    JDoc m;
    if (!json_parse(meta, strlen(meta), &m, NULL, 0)) {
        /* a window partly off the desktop: only the part that shows is in the picture */
        if (m.root && m.root->type == J_OBJ) { w = json_num(m.root, "w", w); h = json_num(m.root, "h", h); }
        json_free(&m);
    }
    *sx = w >= 1 ? *iw / w : 0;
    *sy = h >= 1 ? *ih / h : 0;
    return rgb;
}
/* a desktop point in that picture (its left and top edge at the desktop's when the window starts outside it) */
static void droid_pt(const DroidSeen *v, double x, double y, double *px, double *py) {
    *px = (x - (v->d.x > 0 ? v->d.x : 0)) * v->sx;
    *py = (y - (v->d.y > 0 ? v->d.y : 0)) * v->sy;
}
#define DROID_CROP_W 420                /* the prompt's picture of one place (sdk/hands.jsx AndroidApprove) */
#define DROID_CROP_H 260
/* what is compared around a click: the window's whole width (a list's row says far from the click whose it is), so many
 * desktop pixels up and down */
#define DROID_LOOK_H 40.0
/* the window is as the person saw it: there, the same app, the same place, and the same picture around where the click
 * lands (both ends of a drag; keys and text: all of it). A permission question that came up meanwhile is drawn in the
 * same window. No picture: no */
static int droid_unchanged(const DroidSeen *v) {
    HandsDroid d;
    memset(&d, 0, sizeof d);
    if (!v->on || !v->snap || !S.h->droid_win || !S.h->droid_win(v->d.win, &d) || strcmp(d.pkg, v->d.pkg)) return 0;
    if (d.x != v->d.x || d.y != v->d.y || d.w != v->d.w || d.h != v->d.h) return 0;
    int w = 0, h = 0;
    double sx, sy, px, py;
    uint8_t *now_ = droid_shot(&d, HANDS_DROID_SEEN, &w, &h, &sx, &sy);
    int same = now_ && w == v->w && h == v->h;
    double k = v->sx < v->sy ? v->sx : v->sy;
    if (same && v->pointer) {
        double rx = w, ry = DROID_LOOK_H * v->sy;
        if (ry < 6) ry = 6;
        droid_pt(v, v->px, v->py, &px, &py);
        same = hdr_same_picture(v->snap, now_, w, h, px, py, rx, ry, k);
        if (same && v->drag) { droid_pt(v, v->x2, v->y2, &px, &py); same = hdr_same_picture(v->snap, now_, w, h, px, py, rx, ry, k); }
    } else if (same) same = hdr_same_picture(v->snap, now_, w, h, 0, 0, 0, 0, k);
    free(now_);
    return same;
}
const uint8_t *hands_approve_picture(int *w, int *h, unsigned *seq) {
    if (w) *w = A.on && A.pic ? A.picw : 0;
    if (h) *h = A.on && A.pic ? A.pich : 0;
    if (seq) *seq = A.picseq;
    return A.on ? A.pic : NULL;
}
static void approve_asked(void) {
    Client *ak = client_of(A.bus);
    ev_kind("approval-asked", "agent", hands_kind_word(ak ? ak->kind : HANDS_K_OTHER));
    tell();
}
/* An app goes on drawing after the agent's last action (a tap's ripple, suggestions that load, a page that slides in):
 * the person is asked once the window has held still, so what they see is what it stays. A window that never does (a
 * video) is asked about as it is then */
/* the prompt's picture, from the snapshot the yes will be compared with */
static int droid_prompt_pic(void) {
    DroidSeen *v = &A.seen;
    size_t pn = (size_t)v->w * (size_t)v->h * 3;
    A.pic = v->snap ? malloc(pn) : NULL;
    if (!A.pic) return -1;
    A.picw = v->w;
    A.pich = v->h;
    memcpy(A.pic, v->snap, pn);
    double k = v->w > v->h ? v->w : v->h, px, py;
    k = k > HANDS_PIC_MAXDIM ? k / HANDS_PIC_MAXDIM : 1;        /* the rings are seen in the prompt's small picture too */
    if (v->pointer) { droid_pt(v, v->px, v->py, &px, &py); hands_pic_ring(A.pic, A.picw, A.pich, px, py, v->drag ? 11 * k : 14); }
    if (v->drag) { droid_pt(v, v->x2, v->y2, &px, &py); hands_pic_ring(A.pic, A.picw, A.pich, px, py, 6 * k); }
    /* one place: what is around it at its own size, so its words can be read (the window itself is behind the prompt) */
    if (v->pointer && !v->drag && (A.picw > DROID_CROP_W || A.pich > DROID_CROP_H)) {
        droid_pt(v, v->px, v->py, &px, &py);
        int cw = A.picw < DROID_CROP_W ? A.picw : DROID_CROP_W, ch = A.pich < DROID_CROP_H ? A.pich : DROID_CROP_H;
        int x0 = (int)px - cw / 2, y0 = (int)py - ch / 2;
        x0 = x0 < 0 ? 0 : x0 > A.picw - cw ? A.picw - cw : x0;
        y0 = y0 < 0 ? 0 : y0 > A.pich - ch ? A.pich - ch : y0;
        for (int y = 0; y < ch; y++) memmove(A.pic + (size_t)y * (size_t)cw * 3, A.pic + ((size_t)(y0 + y) * (size_t)A.picw + (size_t)x0) * 3, (size_t)cw * 3);
        A.picw = cw;
        A.pich = ch;
    }
    A.picseq = ++pic_seq;
    return 0;
}
static void droid_settle(void) {
    DroidSeen *v = &A.seen;
    HandsDroid d;
    memset(&d, 0, sizeof d);
    double t = now();
    if (t < A.look_at + DROID_LOOK_MS) return;
    A.look_at = t;
    int w = 0, h = 0, ok = S.h->droid_win && S.h->droid_win(A.d.win, &d) && !strcmp(d.pkg, A.d.pkg) && d.x == A.d.x && d.y == A.d.y && d.w == A.d.w && d.h == A.d.h;
    double sx, sy;
    uint8_t *p = ok ? droid_shot(&d, HANDS_DROID_SEEN, &w, &h, &sx, &sy) : NULL;
    if (!p) { approve_end(HANDS_E_REFUSED, HANDS_WHY_DROID_CHANGED, 1); return; }
    if (w != v->w || h != v->h || !hdr_same_picture(v->snap, p, w, h, 0, 0, 0, 0, sx < sy ? sx : sy)) A.quiet_at = t;
    free(v->snap);                      /* always the last look: the caret where it is now */
    v->snap = p; v->w = w; v->h = h; v->sx = sx; v->sy = sy;
    if (t < A.quiet_at + DROID_QUIET_MS && t < A.settle_end) return;
    if (droid_prompt_pic()) { approve_end(HANDS_E_REFUSED, HANDS_WHY_DROID_CHANGED, 1); return; }
    A.settle = 0;
    A.until = t + (S.qa && S.qa_wait ? S.qa_wait : HANDS_APPROVE_MS);
    approve_asked();
}
static int approve_start(const char *bus, const HandsReq *r) {
    if (A.on || (!S.done && !alma_is(bus))) return -1;
    /* Only what the prompt can show whole is asked for: text to type and keys to press (a list of chords that does not
     * fit is never asked for cut). Never a paste (the clipboard is not what the person would see), a click on a
     * terminal's menus or controls, or a value set from outside: at this level those are not the agent's */
    int what = S.ask_what, whole = r->call == HANDS_C_POINTER ? r->action != HANDS_P_MIDDLE : r->call == HANDS_C_SCROLL ? 1 : hands_approve_askable(r);
    /* at `full` the app is asked for whatever came first; what the prompt can't show is not run by that yes (unshown) */
    int any = what == HANDS_ASK_APP && S.level == HANDS_L_FULL;
    if (what ? (!any && !droid_askable(r)) || (what == HANDS_ASK_ACT && !whole) : !hands_approve_askable(r)) return -2;
    memset(&A, 0, sizeof A);
    A.r = *r;
    A.what = what;
    if (what) {
        A.unshown = !whole;
        A.d = S.dr;
        DroidSeen *v = &A.seen;
        v->d = S.dr;
        v->pointer = r->call == HANDS_C_POINTER || r->call == HANDS_C_SCROLL;
        v->drag = r->call == HANDS_C_POINTER && r->action == HANDS_P_DRAG;
        v->px = S.dr_x; v->py = S.dr_y; v->x2 = r->x2; v->y2 = r->y2;
        v->snap = droid_shot(&A.d, HANDS_DROID_SEEN, &v->w, &v->h, &v->sx, &v->sy);
        /* what the person can't be shown is not asked about, a click or a key */
        if (!v->snap) { approve_free(); return -1; }
        v->on = 1;
        A.settle = 1;
        A.quiet_at = A.look_at = now();
        A.settle_end = now() + DROID_SETTLE_MS;
    }
    if (r->text) {
        A.text = malloc(r->text_len + 1);
        if (!A.text) { approve_free(); return -1; }
        memcpy(A.text, r->text, r->text_len);
        A.text[r->text_len] = 0;
    }
    A.r.text = A.text;
    snprintf(A.bus, sizeof A.bus, "%s", bus);
    A.tr = S.tr;
    snprintf(A.app, sizeof A.app, "%s", S.t_app);
    snprintf(A.win, sizeof A.win, "%s", S.t_win);
    snprintf(A.into, sizeof A.into, "%s", S.t_into);
    A.id = ++approve_seq;
    A.until = now() + (S.qa && S.qa_wait ? S.qa_wait : HANDS_APPROVE_MS);
    A.on = 1;
    if (!A.settle) approve_asked();
    return 0;
}
/* the wait ends without the call: refused ("approval"), or stopped */
static void approve_end(int rc, int why, int reply) {
    if (!A.on) return;
    char bus[64];
    memcpy(bus, A.bus, sizeof bus);
    int call = A.r.call, action = A.r.action;
    unsigned tr = A.tr;
    HandsReq areq = A.r;                        /* for its record (its text is freed below, after it) */
    char *atext = A.text;
    double art0 = A.rt0;
    unsigned long long arev0 = A.rev0;
    int timed = A.timed_out;
    char aapp[HANDS_ID_MAX + 1], awin[HANDS_ID_MAX + 1];
    memcpy(aapp, A.app, sizeof aapp);
    memcpy(awin, A.win, sizeof awin);
    approve_free();
    memset(&A, 0, sizeof A);
    Client *k = client_of(bus);
    ev_kind("approval-answered", "answer", rc == HANDS_E_STOPPED ? "stopped" : "no");
    log_call(k ? k->kind : HANDS_K_OTHER, call, action, rc, why);
    unsigned was = S.tr;
    S.tr = tr;
    {
        __typeof__(RC) rcw = RC;
        char tapp[HANDS_ID_MAX + 1], twin[HANDS_ID_MAX + 1];
        memcpy(tapp, S.t_app, sizeof tapp);
        memcpy(twin, S.t_win, sizeof twin);
        memcpy(S.t_app, aapp, sizeof S.t_app);
        memcpy(S.t_win, awin, sizeof S.t_win);
        RC.have = 1; RC.r = &areq; RC.bus = bus; RC.t0 = art0 ? art0 : now(); RC.ev0 = art0 ? arev0 : handsev_last();
        RC.approval = rc == HANDS_E_STOPPED ? HANDS_AP_STOPPED : timed ? HANDS_AP_TIMEOUT : HANDS_AP_NO;
        audit(k ? k->kind : HANDS_K_OTHER, level_of(k), call, action, rc, why);
        RC = rcw;
        memcpy(S.t_app, tapp, sizeof S.t_app);
        memcpy(S.t_win, twin, sizeof S.t_win);
    }
    S.tr = was;
    free(atext);
    tell();
    if (reply) done_send(bus, call, rc, why, NULL);
}
#define HANDS_APPROVE_GO_MS 150      /* after the yes: the prompt (in the system band, which holds the keys) goes first */
static void approve_run(void);
static void approve_tick(void) {
    if (A.on && A.settle) { droid_settle(); return; }
    if (A.on && A.go) { if (now() >= A.go_at) approve_run(); return; }
    if (A.on && now() >= A.until) { A.timed_out = 1; approve_end(HANDS_E_REFUSED, HANDS_WHY_APPROVAL, 1); }
}
int hands_approve_answer(int id, int allow) {
    if (!A.on || A.go || A.settle || A.id != id || (allow && A.what == HANDS_ASK_APP)) return -1;
    if (!allow) { approve_end(HANDS_E_REFUSED, HANDS_WHY_APPROVAL, 1); return 0; }
    A.go = 1;
    A.go_at = now() + HANDS_APPROVE_GO_MS;
    ev_kind("approval-answered", "answer", "yes");
    tell();                             /* the status no longer shows it: the shell takes the prompt down */
    return 0;
}
/* the person's own answers about an Android app, in their log: which agent, which app */
static void droid_record(const char *what, const char *bus, const char *pkg) {
    const Client *k = client_of(bus);
    char p[96];
    snprintf(p, sizeof p, "%.95s", pkg);
    audit_person(what, hands_kind_word(k ? k->kind : HANDS_K_OTHER), p);
}
int hands_approve_app(int id, int how, int ask) {
    if (!A.on || A.go || A.settle || A.id != id || A.what != HANDS_ASK_APP || how < HANDS_DA_NO || how > HANDS_DA_ALWAYS) return -1;
    if (how == HANDS_DA_NO) {
        const Client *k = client_of(A.bus);
        if (k) hdr_put(&S.dr_open, k->conn, A.d.pkg, A.d.win, 0, 0, now());
        droid_record("android-no", A.bus, A.d.pkg);
        approve_end(HANDS_E_REFUSED, HANDS_WHY_APPROVAL, 1);
        return 0;
    }
    /* at `full` no action is asked for, so the prompt has no such choice: kept as "ask", for the day the level is lowered */
    const Client *kf = client_of(A.bus);
    A.how = how;
    A.keep_ask = ask || (kf && level_of(kf) == HANDS_L_FULL);
    A.go = 1;
    A.go_at = now() + HANDS_APPROVE_GO_MS;
    ev_kind("approval-answered", "answer", "yes");
    tell();
    return 0;
}
/* the person said yes: the call runs, through every gate again as when it first came (the target may have changed: then
 * it is refused like any call; it never asks twice), approved for this one run */
static void approve_run(void) {
    char bus[64];
    memcpy(bus, A.bus, sizeof bus);
    HandsReq r = A.r;
    char *text = A.text;
    char win[HANDS_ID_MAX + 1];
    memcpy(win, A.win, sizeof win);
    double art0 = A.rt0;
    unsigned long long arev0 = A.rev0;
    int what = A.what, how = A.how, keep_ask = A.keep_ask, unshown = A.unshown;
    HandsDroid ad = A.d;
    unsigned atr = A.tr;
    Client *k = client_of(bus);
    int kind = k ? k->kind : HANDS_K_OTHER, level = level_of(k);
    /* what the person was shown is still what is there (the window, its place, the picture around the click) */
    seen_drop(&V);
    if (what && !unshown) { V = A.seen; memset(&A.seen, 0, sizeof A.seen); }
    int moved = what && !unshown && !droid_unchanged(&V);
    approve_free();
    memset(&A, 0, sizeof A);
    if (what == HANDS_ASK_APP && k && S.on && k->st == CS_GRANTED) {
        /* "Always" that couldn't be kept is "while it's open" */
        if (how != HANDS_DA_ALWAYS || !S.h->droid_always || S.h->droid_always(kind, ad.pkg, keep_ask)) { how = HANDS_DA_OPEN; hdr_put(&S.dr_open, k->conn, ad.pkg, ad.win, 1, keep_ask, now()); }
        droid_record(how == HANDS_DA_ALWAYS ? "android-always" : "android-open", bus, ad.pkg);
    }
    char *out = NULL;
    int why = 0, rc;
    RC.have = 1; RC.r = &r; RC.bus = bus; RC.t0 = art0 ? art0 : now(); RC.ev0 = art0 ? arev0 : handsev_last(); RC.approval = 0;
    /* the person just answered with their own click: their yield doesn't hold back the call they allowed */
    S.person_seen = 0;
    if (!S.on || !k || k->st != CS_GRANTED) rc = HANDS_E_STOPPED;
    else {
        target_clear();
        ctx_set(bus, r.call, r.action);
        S.approved = !unshown;
        memcpy(S.a_win, win, sizeof S.a_win);
        S.a_dr = ad;
        if (moved || unshown) { S.tr = atr; snprintf(S.t_app, sizeof S.t_app, "%.*s", HANDS_ID_MAX, ad.pkg); }     /* for its record */
        grant_apply(bus, 1);
        if (moved) { rc = HANDS_E_REFUSED; why = HANDS_WHY_DROID_CHANGED; }
        /* the prompt couldn't show the action whole: the yes was to the app only, whatever it says of the next ones */
        else if (unshown) { rc = HANDS_E_REFUSED; why = HANDS_WHY_POLICY; }
        else rc = call_run(bus, &r, &out, NULL, NULL, &why);
        if (rc == HANDS_E_APPROVE) { rc = HANDS_E_REFUSED; why = HANDS_WHY_APPROVAL; }      /* never asks twice for one call */
    }
    if (rc != HANDS_E_PENDING) {
        seen_drop(&V);
        log_call(kind, r.call, r.action, rc, why);
        audit(kind, level, r.call, r.action, rc, why);
        done_send(bus, r.call, rc, why, out);
    } else if (S.P.on && !strcmp(S.P.bus, bus)) { S.P.rt0 = RC.t0; S.P.rev0 = RC.ev0; }    /* the approved action goes on over the next frames */
    memset(&RC, 0, sizeof RC);
    ctx_clear();
    free(out);
    free(text);
    tell();
}


/* ---- Alma: lord-server's own client (hands.h "Alma"; approved by the maintainer on 2026-12-03) ----
 * Everything Alma does goes through hands_call as the client HANDS_ALMA_BUS: this block only decides when that client
 * exists, queues its steps one at a time, and keeps the person's card and its mark. */

static const struct { const char *word; int call; } ALMA_TOOLS[HANDS_AT_COUNT] = {
    [HANDS_AT_WINDOWS] = { "windows", HANDS_C_WINDOWS }, [HANDS_AT_READ] = { "read_window", HANDS_C_READ },
    [HANDS_AT_FIND] = { "find", HANDS_C_FIND }, [HANDS_AT_EVENTS] = { "events", HANDS_C_EVENTS },
    [HANDS_AT_CLICK] = { "click", HANDS_C_POINTER }, [HANDS_AT_TYPE] = { "type", HANDS_C_TYPE },
    [HANDS_AT_SETVALUE] = { "set_value", HANDS_C_SETVALUE }, [HANDS_AT_OPENAPP] = { "open_app", HANDS_C_OPENAPP },
};
int hands_alma_tool(const char *word) {
    for (int i = 1; word && i < HANDS_AT_COUNT; i++) if (!strcmp(word, ALMA_TOOLS[i].word)) return i;
    return HANDS_AT_NONE;
}
const char *hands_alma_tool_word(int tool) { return tool > 0 && tool < HANDS_AT_COUNT ? ALMA_TOOLS[tool].word : ""; }
int hands_alma_tool_call(int tool) { return tool > 0 && tool < HANDS_AT_COUNT ? ALMA_TOOLS[tool].call : -1; }

static int alma_line_ok(const char *s, size_t max) {
    size_t n = s ? strlen(s) : 0;
    return n > 0 && n <= max && s[0] != ' ' && s[n - 1] != ' ' && hands_text_ok(s, n, max, 0);
}
static int alma_ref_ok(const char *s) {
    size_t n = s ? strlen(s) : 0;
    return n >= 5 && n <= 10 && hands_ref_ok(s);            /* ref_ and 1 to 6 digits */
}
static int alma_app_ok(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (!n || n > HANDS_ALMA_APP_MAX || s[0] == '-') return 0;
    for (size_t i = 0; i < n; i++) if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '-')) return 0;
    return 1;
}
int hands_alma_parse(const char *tool, const char *const *keys, const char *const *vals, int n, const char *why, HandsAlmaStep *out) {
    if (!out) return -1;
    memset(out, 0, sizeof *out);
    int t = hands_alma_tool(tool);
    if (!t || n < 0 || n > 2 || (n && (!keys || !vals))) return -1;
    static const char *const SHAPE[HANDS_AT_COUNT][2] = {
        [HANDS_AT_READ] = { "window", NULL }, [HANDS_AT_FIND] = { "window", "query" }, [HANDS_AT_CLICK] = { "ref", NULL },
        [HANDS_AT_TYPE] = { "text", NULL }, [HANDS_AT_SETVALUE] = { "ref", "value" }, [HANDS_AT_OPENAPP] = { "app", NULL },
    };
    int want = !!SHAPE[t][0] + !!SHAPE[t][1];
    if (n != want) return -1;
    for (int i = 0; i < want; i++) {
        const char *v = NULL;
        for (int j = 0; j < n; j++) if (keys[j] && !strcmp(keys[j], SHAPE[t][i])) { if (v) return -1; v = vals[j]; }
        if (!v) return -1;
        const char *key = SHAPE[t][i];
        if (!strcmp(key, "window")) {
            if (v[0] && !hands_id_ok(v)) return -1;
            snprintf(out->window, sizeof out->window, "%s", v);
        } else if (!strcmp(key, "ref")) {
            if (!alma_ref_ok(v)) return -1;
            snprintf(out->ref, sizeof out->ref, "%s", v);
        } else if (!strcmp(key, "app")) {
            if (!alma_app_ok(v)) return -1;
            snprintf(out->app, sizeof out->app, "%s", v);
        } else {
            if (!alma_line_ok(v, HANDS_ALMA_LINE)) return -1;
            snprintf(out->text, sizeof out->text, "%s", v);
        }
    }
    int write = hands_call_risk(ALMA_TOOLS[t].call) == HANDS_R_WRITE;
    if (why && why[0]) {
        if (!alma_line_ok(why, HANDS_WHY_TEXT_MAX)) return -1;
        snprintf(out->why, sizeof out->why, "%s", why);
    } else if (write) return -1;                            /* an act always says why */
    out->tool = t;
    return 0;
}

/* the step as the call handsbus.c makes for that method (handsbus_parse's values); its text borrowed from s */
static void alma_req(const HandsAlmaStep *s, HandsReq *r) {
    memset(r, 0, sizeof *r);
    r->call = ALMA_TOOLS[s->tool].call;
    r->x = r->y = r->x2 = r->y2 = -1;
    switch (s->tool) {
    /* (2026-12-04) the whole tree, texts included: the shell's short view for the model (sdk/almahandsmodel.js
     * compactTree) names a switch or a field that has no name of its own by the text on its row */
    case HANDS_AT_READ: snprintf(r->window, sizeof r->window, "%s", s->window); r->filter = 0; r->depth = 30; break;
    case HANDS_AT_FIND: snprintf(r->window, sizeof r->window, "%s", s->window); r->text = (char *)s->text; r->text_len = strlen(s->text); break;
    case HANDS_AT_EVENTS: r->after = AL.ev_after; r->amount = HANDS_EVENTS_MAX; break;
    case HANDS_AT_CLICK: r->action = HANDS_P_LEFT; snprintf(r->ref, sizeof r->ref, "%s", s->ref); break;
    case HANDS_AT_TYPE: r->text = (char *)s->text; r->text_len = strlen(s->text); break;
    case HANDS_AT_SETVALUE: snprintf(r->ref, sizeof r->ref, "%s", s->ref); r->text = (char *)s->text; r->text_len = strlen(s->text); break;
    case HANDS_AT_OPENAPP: snprintf(r->app, sizeof r->app, "%s", s->app); break;
    default: break;
    }
}
static int alma_same(const HandsAlmaStep *a, const HandsAlmaStep *b) {
    return a->tool == b->tool && !strcmp(a->window, b->window) && !strcmp(a->ref, b->ref) && !strcmp(a->app, b->app) &&
           !strcmp(a->text, b->text) && !strcmp(a->why, b->why);
}
static void alma_touch(void) { AL.active_at = now(); }
/* an agent's input is being delivered, or the last input was another agent's (Alma's own stays Alma's) */
static int alma_foreign(void) {
    return hands_delivering() || (S.agent_seq && S.press_seq < S.agent_seq && S.agent_seq != AL.own_seq);
}
/* the person's own click or key came last, and just now */
static int alma_person_fresh(void) {
    return !hands_delivering() && S.press_seq && S.press_seq > S.agent_seq && now() - S.person_press <= HANDS_ALMA_PRESS_MS;
}
static int alma_card_live(void) {
    return AL.card.on && AL.card.gen == AL.gen && AL.card.order_id == AL.order_id && AL.order && now() <= AL.card.until;
}
static int alma_level(void) {
    int l = hands_level_ceiling(HANDS_K_ALMA);
    return l > HANDS_L_APPROVE ? HANDS_L_APPROVE : l;
}

/* the step's answer, kept for the shell (cut on a character); the step is over */
static void alma_result(int id, int rc, int why, const char *out) {
    free(AL.res.out);
    memset(&AL.res, 0, sizeof AL.res);
    AL.res.id = id;
    AL.res.rc = rc;
    AL.res.why = why;
    if (out && !rc) {
        size_t n = strlen(out);
        if (n > HANDS_ALMA_OUT_MAX) { n = HANDS_ALMA_OUT_MAX; while (n > 0 && ((unsigned char)out[n] & 0xc0) == 0x80) n--; }
        AL.res.out = malloc(n + 1);
        if (AL.res.out) { memcpy(AL.res.out, out, n); AL.res.out[n] = 0; }
    }
    /* a click, a typed text or a value that ran (not a look, not the card's look, not an app opened) */
    if (!rc && AL.q.on && AL.q.running && !AL.q.preview && (AL.q.s.tool == HANDS_AT_CLICK || AL.q.s.tool == HANDS_AT_TYPE || AL.q.s.tool == HANDS_AT_SETVALUE)) AL.wrote++;
    /* what its step delivered is Alma's own input (no other agent's input runs while a step of Alma's does) */
    if (AL.q.on && AL.q.running && S.agent_seq != AL.q.seq0) AL.own_seq = S.agent_seq;
    memset(&AL.q, 0, sizeof AL.q);
    memset(&AL.bind, 0, sizeof AL.bind);
    alma_touch();
    tell();
}
static void alma_done(int rc, int why, const char *out) {
    if (!AL.q.on || !AL.q.running) return;
    if (rc == HANDS_E_APPROVE) { rc = HANDS_E_REFUSED; why = HANDS_WHY_APPROVAL; }
    alma_result(AL.q.id, rc, why, out);
}
char *hands_alma_out(int id) { return id > 0 && AL.res.id == id && AL.res.out ? strdup(AL.res.out) : NULL; }

/* the order is over: a step that was queued or running is answered rc, the card and its mark are gone, the client leaves */
static void alma_close(int rc) {
    if (AL.q.on) alma_result(AL.q.id, rc ? rc : HANDS_E_STOPPED, 0, NULL);
    memset(&AL.card, 0, sizeof AL.card);
    memset(&AL.bind, 0, sizeof AL.bind);
    int was = AL.order;
    AL.order = 0;
    AL.steps = AL.asks = 0;
    AL.wrote = AL.asked = 0;
    if (client_of(HANDS_ALMA_BUS)) hands_gone(HANDS_ALMA_BUS);      /* its action, approval and cursor end with it */
    else if (was) tell();
}

void hands_alma_use(int on, unsigned grant_gen) {
    on = !!on;
    if (AL.use == on && AL.gen == grant_gen) return;
    int was = AL.use;
    AL.use = on;
    AL.gen = grant_gen;                 /* a card and its mark were another grant's: alma_card_live */
    if (was && !on) alma_close(HANDS_E_DENIED);
    else tell();
}

static unsigned long long alma_hash(const char *s, size_t n) {
    unsigned long long h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++) { h ^= (unsigned char)s[i]; h *= 1099511628211ULL; }
    return h;
}
/* ask 1: a question to the model for the order (lord.hands.almaAsk); ask 0: the order opened by the loop's own first
 * look (hands_alma_begin): the same checks, no question counted */
static int alma_order(const char *text, size_t len, int *why, int ask) {
    int w = 0;
    if (!why) why = &w;
    *why = 0;
    if (!S.h) return HANDS_E_FAILED;
    if (!text || !len || !hands_text_ok(text, len, HANDS_ALMA_ORDER_BYTES, 1) || utf8_chars(text, len) > HANDS_ALMA_ORDER_CHARS) return HANDS_E_ARGS;
    if (alma_foreign()) { *why = HANDS_WHY_NEVER; return HANDS_E_REFUSED; }
    if (!S.on) return HANDS_E_OFF;
    if (S.hold) return HANDS_E_STOPPED;
    if (!AL.use) return HANDS_E_DENIED;
    unsigned long long h = alma_hash(text, len);
    Client *k = client_of(HANDS_ALMA_BUS);
    if (AL.order && k && k->st == CS_GRANTED && AL.order_hash == h && AL.order_len == len) {
        /* the same order goes on: one more question to the model */
        if (!ask) { alma_touch(); return HANDS_OK; }
        if (++AL.asks > HANDS_ALMA_ASKS) { alma_close(HANDS_E_RATE); return HANDS_E_RATE; }
        memset(&AL.card, 0, sizeof AL.card);        /* a card was for the step before this question */
        alma_touch();
        return HANDS_OK;
    }
    /* a new order: only the person's own, typed and sent just now */
    if (!alma_person_fresh()) { *why = HANDS_WHY_NEVER; return HANDS_E_REFUSED; }
    alma_close(HANDS_E_STOPPED);
    k = NULL;
    for (int i = 0; i < HANDS_CLIENTS && !k; i++) if (S.c[i].st == CS_FREE) k = &S.c[i];
    if (!k) return HANDS_E_BUSY;
    memset(k, 0, sizeof *k);
    k->conn = ++S.conn_seq;
    snprintf(k->bus, sizeof k->bus, "%s", HANDS_ALMA_BUS);
    snprintf(k->name, sizeof k->name, "%s", HANDS_ALMA_NAME);
    k->kind = HANDS_K_ALMA;
    k->st = CS_GRANTED;
    AL.order = 1;
    AL.order_id++;
    AL.order_hash = h;
    AL.order_len = len;
    AL.steps = 0;
    AL.wrote = AL.asked = 0;
    AL.asks = ask ? 1 : 0;
    AL.ev_after = handsev_last();
    free(AL.res.out);
    memset(&AL.res, 0, sizeof AL.res);
    alma_touch();
    /* the trail: Alma let in for an order of this length; its words only while "Record what agents type" is on */
    if (S.h->record) {
        HandsRec r;
        memset(&r, 0, sizeof r);
        r.type = "connect";
        r.kind = HANDS_K_ALMA; r.level = level_of(k); r.conn = k->conn;
        r.ms = -1;
        snprintf(r.agent_name, sizeof r.agent_name, "%s", k->name);
        snprintf(r.what, sizeof r.what, "order");
        snprintf(r.detail, sizeof r.detail, "order=%u chars=%zu", AL.order_id, utf8_chars(text, len));
        r.in_kind = HANDS_IN_MESSAGE;
        r.in_len = len;
        if (S.rec_inputs) r.in_text = text;
        rec_emit(HANDS_RC_ACT, &r);
    }
    if (S.h->audit) S.h->audit("alma connect order ok");
    ev_kind("agent-connected", "agent", hands_kind_word(HANDS_K_ALMA));
    log_call(HANDS_K_ALMA, HANDS_C_HELLO, 0, HANDS_OK, 0);
    S.busy = 1; S.busy_at = now();      /* a new order: the banner whole */
    tell();
    return HANDS_OK;
}
int hands_alma_order(const char *text, size_t len, int *why) { return alma_order(text, len, why, 1); }
void hands_alma_asked(void) {
    Client *k = client_of(HANDS_ALMA_BUS);
    if (!S.h || !AL.order || !k || k->st != CS_GRANTED || AL.wrote || AL.asked) return;
    AL.asked = 1;
    if (S.h->record) {
        HandsRec r;
        memset(&r, 0, sizeof r);
        r.type = "connect";
        r.kind = HANDS_K_ALMA; r.level = level_of(k); r.conn = k->conn;
        r.ms = -1;
        snprintf(r.agent_name, sizeof r.agent_name, "%s", k->name);
        snprintf(r.what, sizeof r.what, "asked");
        snprintf(r.detail, sizeof r.detail, "order=%u", AL.order_id);
        rec_emit(HANDS_RC_ACT, &r);
    }
    if (S.h->audit) S.h->audit("alma order asked");
}
int hands_alma_begin(const char *text, size_t len, int *why) { return alma_order(text, len, why, 0); }

int hands_alma_step(const HandsAlmaStep *s, int *id, int *why) {
    int w = 0, n = 0;
    if (!why) why = &w;
    if (!id) id = &n;
    *why = 0;
    *id = 0;
    if (!S.h) return HANDS_E_FAILED;
    if (!s || s->tool <= HANDS_AT_NONE || s->tool >= HANDS_AT_COUNT) return HANDS_E_ARGS;
    if (alma_foreign()) { *why = HANDS_WHY_NEVER; return HANDS_E_REFUSED; }
    if (!S.on) return HANDS_E_OFF;
    if (S.hold) return HANDS_E_STOPPED;
    if (!AL.use) return HANDS_E_DENIED;
    Client *k = client_of(HANDS_ALMA_BUS);
    if (!AL.order || !k || k->st != CS_GRANTED) return HANDS_E_DENIED;      /* no order of the person's is being served */
    if (AL.q.on) return HANDS_E_BUSY;                                       /* one step at a time */
    int write = hands_call_risk(ALMA_TOOLS[s->tool].call) == HANDS_R_WRITE;
    int asks = write && level_of(k) >= HANDS_L_SAFE;                        /* (at `readonly` hands_call refuses it by itself) */
    int marked = asks && AL.card.approved && alma_card_live() && alma_same(&AL.card.s, s);
    if (!marked) {
        if (AL.steps >= HANDS_ALMA_STEPS) { *why = HANDS_WHY_POLICY; return HANDS_E_REFUSED; }
        AL.steps++;
    }
    memset(&AL.q, 0, sizeof AL.q);
    AL.q.on = 1;
    AL.q.id = ++AL.seq;
    AL.q.s = *s;
    AL.q.at = now();
    AL.q.preview = asks && !marked;
    memset(&AL.bind, 0, sizeof AL.bind);
    if (marked) {
        /* the mark is consumed here, once: this step runs, and only onto what the card showed */
        AL.q.bound = 1;
        AL.bind.on = 1;
        AL.bind.tr = AL.card.tr;
        memcpy(AL.bind.win, AL.card.win, sizeof AL.bind.win);
        memcpy(AL.bind.role, AL.card.role, sizeof AL.bind.role);
        memcpy(AL.bind.name, AL.card.name, sizeof AL.bind.name);
    }
    memset(&AL.card, 0, sizeof AL.card);            /* a card is for the very next step: used now, or gone */
    free(AL.res.out);
    memset(&AL.res, 0, sizeof AL.res);
    alma_touch();
    *id = AL.q.id;
    return HANDS_OK;
}

/* risk_gate, for an input of Alma's: 0 it may go on. Looking for a card delivers nothing; a step that runs must be the
 * one the person's press marked, landing on the window and the control their card showed */
static int alma_gate(int *why) {
    if (AL.previewing) return 0;
    const char *win = S.rw.win[0] ? S.rw.win : S.t_win;
    const char *name = S.rw.name[0] ? S.rw.name : S.t_name;
    if (AL.bind.on && !strcmp(AL.bind.win, win) && !strcmp(AL.bind.role, S.t_role) && !strcmp(AL.bind.name, name) &&
        (AL.bind.tr & HANDS_TR_TERMINAL) == (S.tr & HANDS_TR_TERMINAL)) return 0;
    *why = HANDS_WHY_APPROVAL;
    return -1;
}

/* a record of the trail for a card that ended without its step: the person's no, or its time */
static void alma_card_record(int approval) {
    Client *k = client_of(HANDS_ALMA_BUS);
    if (!k || !AL.card.on) return;
    HandsReq r;
    alma_req(&AL.card.s, &r);
    __typeof__(RC) rcw = RC;
    __typeof__(S.rw) rww = S.rw;
    unsigned tr = S.tr;
    char ta[HANDS_ID_MAX + 1], tw[HANDS_ID_MAX + 1], tro[24], tn[HANDS_LOG_NAME_MAX + 1];
    memcpy(ta, S.t_app, sizeof ta); memcpy(tw, S.t_win, sizeof tw); memcpy(tro, S.t_role, sizeof tro); memcpy(tn, S.t_name, sizeof tn);
    memset(&S.rw, 0, sizeof S.rw);
    S.tr = AL.card.tr;
    snprintf(S.t_app, sizeof S.t_app, "%s", AL.card.app);
    snprintf(S.t_win, sizeof S.t_win, "%s", AL.card.win);
    snprintf(S.t_role, sizeof S.t_role, "%s", AL.card.role);
    S.t_name[0] = 0;
    snprintf(S.rw.win, sizeof S.rw.win, "%s", AL.card.win);
    snprintf(S.rw.title, sizeof S.rw.title, "%s", AL.card.title);
    snprintf(S.rw.name, sizeof S.rw.name, "%s", AL.card.name);
    if (AL.card.s.why[0]) hands_why(HANDS_ALMA_BUS, AL.card.s.why);
    RC.have = 1; RC.r = &r; RC.bus = HANDS_ALMA_BUS; RC.t0 = now(); RC.ev0 = handsev_last(); RC.approval = approval;
    audit(k->kind, level_of(k), r.call, r.action, HANDS_E_REFUSED, HANDS_WHY_APPROVAL);
    RC = rcw;
    S.rw = rww;
    S.tr = tr;
    memcpy(S.t_app, ta, sizeof ta); memcpy(S.t_win, tw, sizeof tw); memcpy(S.t_role, tro, sizeof tro); memcpy(S.t_name, tn, sizeof tn);
}

int hands_alma_approve(int card, int yes) {
    if (!S.h || hands_delivering()) return -2;
    if (!AL.card.on || AL.card.id != card || card <= 0 || AL.card.approved || !alma_card_live()) return -1;
    if (!yes) {
        alma_card_record(HANDS_AP_NO);
        memset(&AL.card, 0, sizeof AL.card);
        alma_touch();
        tell();
        return 0;
    }
    if (!alma_person_fresh()) return -2;
    AL.card.approved = 1;
    AL.card.until = now() + HANDS_ALMA_MARK_MS;
    alma_touch();
    tell();
    return 0;
}

/* a write step's first time: its target through the gates as the call would go, nothing delivered. What lord-server
 * would act on becomes the card, and the step is answered refused (`approval`); what the gates refuse anyway is refused
 * with their word and no card */
static void alma_preview(void) {
    Client *k = client_of(HANDS_ALMA_BUS);
    HandsReq r;
    alma_req(&AL.q.s, &r);
    int why = 0, rc = T.on ? HANDS_E_TURN : HANDS_OK, danger = 0;
    RC.have = 1; RC.r = &r; RC.bus = HANDS_ALMA_BUS; RC.t0 = now(); RC.ev0 = handsev_last(); RC.approval = 0;
    if (AL.q.s.why[0]) hands_why(HANDS_ALMA_BUS, AL.q.s.why);
    target_clear();
    memset(&S.lw, 0, sizeof S.lw);
    ctx_set(HANDS_ALMA_BUS, r.call, r.action);
    if (!rc) {
        Gate g;
        AL.previewing = 1;
        grant_apply(HANDS_ALMA_BUS, 1);
        if (r.call == HANDS_C_POINTER) rc = gate_ref(r.ref, 1, 1, &g, &why);
        else if (r.call == HANDS_C_SETVALUE) rc = gate_ref(r.ref, 0, 1, &g, &why);
        else if (r.call == HANDS_C_TYPE) rc = gate(GATE_KEYS, NULL, &why);
        AL.previewing = 0;
        S.via_grant = 0;
    }
    if (rc == HANDS_E_APPROVE) {
        /* danger at `approve`: LordOS's own prompt will ask after the card, for what it can show whole; the rest is
         * never asked (policy), so there is no card for it either */
        if (hands_approve_askable(&r)) { danger = 1; rc = HANDS_OK; }
        else { rc = HANDS_E_REFUSED; why = HANDS_WHY_POLICY; }
    }
    if (rc == HANDS_OK) {
        memset(&AL.card, 0, sizeof AL.card);
        AL.card.on = 1;
        AL.card.id = ++AL.seq;
        AL.card.danger = danger;
        AL.card.gen = AL.gen;
        AL.card.order_id = AL.order_id;
        AL.card.tr = S.tr;
        AL.card.until = now() + HANDS_ALMA_CARD_MS;
        AL.card.s = AL.q.s;
        snprintf(AL.card.win, sizeof AL.card.win, "%s", S.rw.win[0] ? S.rw.win : S.t_win);
        snprintf(AL.card.app, sizeof AL.card.app, "%s", S.t_app);
        snprintf(AL.card.role, sizeof AL.card.role, "%s", S.t_role);
        snprintf(AL.card.title, sizeof AL.card.title, "%s", S.rw.title);
        snprintf(AL.card.name, sizeof AL.card.name, "%s", S.rw.name[0] ? S.rw.name : S.t_name);
        rc = HANDS_E_REFUSED;
        why = HANDS_WHY_APPROVAL;
    }
    log_call(k ? k->kind : HANDS_K_ALMA, r.call, r.action, rc, why);
    audit(k ? k->kind : HANDS_K_ALMA, level_of(k), r.call, r.action, rc, why);
    memset(&RC, 0, sizeof RC);
    ctx_clear();
    alma_result(AL.q.id, rc, why, NULL);
}

static void alma_run(void) {
    if (AL.q.preview) { alma_preview(); return; }
    HandsReq r;
    alma_req(&AL.q.s, &r);
    AL.q.running = 1;
    AL.q.seq0 = S.agent_seq;
    if (AL.q.s.why[0]) hands_why(HANDS_ALMA_BUS, AL.q.s.why);
    /* the person's own press on the card just allowed this very step: their yield doesn't hold it back */
    if (AL.q.bound) S.person_seen = 0;
    char *out = NULL;
    int why = 0, id = AL.q.id;
    int rc = hands_call(HANDS_ALMA_BUS, &r, &out, NULL, NULL, &why);
    if (rc == HANDS_E_PENDING) { free(out); return; }       /* answered through alma_done */
    if (AL.q.on && AL.q.id == id) {
        if (r.call == HANDS_C_EVENTS && !rc) AL.ev_after = handsev_last();
        alma_result(id, rc, why, out);
    }
    free(out);
}

static void alma_tick(void) {
    if (!AL.order) return;
    Client *k = client_of(HANDS_ALMA_BUS);
    if (!S.on || S.hold || !AL.use || !k || k->st != CS_GRANTED) { alma_close(HANDS_E_STOPPED); return; }
    if (AL.card.on && !alma_card_live()) {
        if (!AL.card.approved) alma_card_record(HANDS_AP_TIMEOUT);
        memset(&AL.card, 0, sizeof AL.card);
        tell();
    }
    if (AL.q.on && !AL.q.running) {
        /* a step the person just approved starts once their hand is off the mouse (their input would stop it at once) */
        double t = now();
        if (AL.q.bound && !S.qa && S.person_seen && t - S.person < 350 && t - AL.q.at < 2500) return;
        alma_run();
        return;
    }
    if (AL.q.on) return;
    if (AL.card.on || (S.h->alma_busy && S.h->alma_busy())) { alma_touch(); return; }
    if (now() - AL.active_at > HANDS_ALMA_LINGER_MS) alma_close(HANDS_OK);
}

/* ,"alma":{"use","level","order","steps","max","step":null|{"id","tool","state"},"result":null|{"id","ok","kind","word"},
 *  "card":null|{"id","tool","win","app","title","role","name","ref","text","danger","approved","left"}}: the card is what
 * lord-server itself would act on, for Alma's panel to show (never the model's words but its stated reason, "why") */
static void alma_status(Jb *b) {
    char t[256];
    snprintf(t, sizeof t, ",\"alma\":{\"use\":%s,\"level\":\"%s\",\"order\":%s,\"steps\":%d,\"max\":%d,\"step\":", AL.use ? "true" : "false",
             hands_level_word(alma_level()), AL.order ? "true" : "false", AL.steps, HANDS_ALMA_STEPS);
    jb_s(b, t);
    if (!AL.q.on) jb_s(b, "null");
    else {
        snprintf(t, sizeof t, "{\"id\":%d,\"tool\":\"%s\",\"state\":\"%s\"}", AL.q.id, hands_alma_tool_word(AL.q.s.tool), AL.q.running ? "running" : "queued");
        jb_s(b, t);
    }
    jb_s(b, ",\"result\":");
    if (!AL.res.id) jb_s(b, "null");
    else {
        snprintf(t, sizeof t, "{\"id\":%d,\"ok\":%s,\"kind\":\"%s\",\"word\":\"%s\"}", AL.res.id, AL.res.rc == HANDS_OK ? "true" : "false",
                 hands_refusal_kind(AL.res.rc, AL.res.why), AL.res.rc == HANDS_E_REFUSED ? hands_why_word(AL.res.why) : result_word(AL.res.rc));
        jb_s(b, t);
    }
    jb_s(b, ",\"card\":");
    if (!alma_card_live()) jb_s(b, "null}");
    else {
        double left = (AL.card.until - now()) / 1000.0;
        snprintf(t, sizeof t, "{\"id\":%d,\"tool\":\"%s\",\"danger\":%s,\"approved\":%s,\"left\":%.0f,\"win\":", AL.card.id, hands_alma_tool_word(AL.card.s.tool),
                 AL.card.danger ? "true" : "false", AL.card.approved ? "true" : "false", left < 0 ? 0 : left);
        jb_s(b, t);
        jb_q(b, AL.card.win);
        jb_s(b, ",\"app\":");
        jb_q(b, AL.card.s.tool == HANDS_AT_OPENAPP ? AL.card.s.app : AL.card.app);
        jb_s(b, ",\"title\":");
        jb_q(b, AL.card.tr & HANDS_TR_PERSON ? "" : AL.card.title);
        jb_s(b, ",\"role\":");
        jb_q(b, AL.card.role);
        jb_s(b, ",\"name\":");
        jb_q(b, AL.card.tr & HANDS_TR_PERSON ? "" : AL.card.name);
        jb_s(b, ",\"ref\":");
        jb_q(b, AL.card.s.ref);
        jb_s(b, ",\"text\":");
        jb_q(b, AL.card.s.text);
        jb_s(b, ",\"why\":");
        jb_q(b, AL.card.s.why);
        jb_s(b, "}}");
    }
}
