/* handsapp.c — the apps' closed vocabulary for Hands' events bus (handsapp.h). libc only. */
#include "handsapp.h"
#include "handsev.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A kind's spec: its keys, each "key:#max" (a number 0..max) or "key:word|word|…" (one of those words), separated by one
 * space. "" for a kind with no detail. */
typedef struct { const char *kind, *spec; } Kind;
typedef struct { const char *app; int where; const Kind *kinds; int n; double tokens, last; int primed; } App;

#define WHY     "why:offline|auth|cert|not-found|refused|too-large|timeout|error"
#define ROLE    "inbox|sent|drafts|trash|junk|archive|all|flagged|other"
#define ACCT    "acct:#63"

/* Mail (apps/mail/handsevents.js, handseventsmodel.js). An account is its place in the list (0 the first), never its
 * address; a folder is its role, never its name; a message has no id here. */
static const Kind MAIL[] = {
    { "service-ready",    "" },
    { "service-crashed",  "" },
    { "connecting",       ACCT },
    { "sync-started",     ACCT },
    { "sync-finished",    ACCT },
    { "sync-failed",      ACCT " " WHY },
    { "sync-requested",   "" },
    { "new-mail",         ACCT " count:#9999 folder:" ROLE },
    { "view-changed",     "view:folder|unified|search|scheduled|tray|other folder:" ROLE },
    { "list-loaded",      "count:#999999 view:folder|unified|scheduled|tray|other" },
    { "list-failed",      WHY },
    { "search-finished",  "count:#999999" },
    { "message-opened",   "attachments:#999 safety:none|caution|danger" },
    { "open-failed",      WHY },
    { "messages-moved",   "count:#9999 to:" ROLE },
    { "messages-deleted", "count:#9999" },
    { "messages-marked",  "count:#9999 as:read|unread|flagged|unflagged|labeled|unlabeled|other" },
    { "change-failed",    "op:move|delete|mark " WHY },
    { "compose-opened",   "mode:new|reply|forward|draft" },
    { "compose-closed",   "" },
    { "draft-saved",      "" },
    { "draft-failed",     WHY },
    { "send-held",        "seconds:#600" },
    { "send-scheduled",   "" },
    { "send-accepted",    "" },
    { "send-undone",      "" },
    { "message-sent",     ACCT },
    { "send-failed",      WHY },
    { "dialog-opened",    "id:palette|attachments|later|labels|link|lumo-inbox|lumo-panel|lumo-label|other" },
    { "dialog-closed",    "" },
    { "settings-page",    "page:general|appearance|notifications|shortcuts|reading|composing|signatures|templates|spelling|sorting|labels|lumo" },
};

/* Files (apps/files/index.jsx, ops.js): a folder is told by the kind of place it is and how many entries it shows, never
 * its path; a copy or a move by how many items ended and how many of them failed, never their names. */
static const Kind FILES[] = {
    { "folder-loaded",     "count:#999999 place:folder|home|recent|apps|trash|network|tag|search|archive|other" },
    { "folder-failed",     "" },
    { "transfer-finished", "op:copy|move count:#9999 failed:#9999" },
};

static App APPS[] = {
    { "mail",  HANDSAPP_BROKER, MAIL,  (int)(sizeof MAIL / sizeof MAIL[0]),   0, 0, 0 },
    { "files", HANDSAPP_SHELL,  FILES, (int)(sizeof FILES / sizeof FILES[0]), 0, 0, 0 },
};
#define NAPPS ((int)(sizeof APPS / sizeof APPS[0]))

static App *app_of(int where, const char *app) {
    if (!app) return NULL;
    for (int i = 0; i < NAPPS; i++) if (APPS[i].where == where && !strcmp(APPS[i].app, app)) return &APPS[i];
    return NULL;
}
static const Kind *kind_of(const App *a, const char *kind) {
    if (!kind) return NULL;
    for (int i = 0; i < a->n; i++) if (!strcmp(a->kinds[i].kind, kind)) return &a->kinds[i];
    return NULL;
}

/* the value part of `key` in a spec ("#max" or "a|b|c"), its length in *n; NULL: the kind has no such key */
static const char *spec_key(const char *spec, const char *key, size_t klen, size_t *n) {
    for (const char *s = spec; *s;) {
        const char *e = strchr(s, ' ');
        size_t len = e ? (size_t)(e - s) : strlen(s);
        if (len > klen + 1 && !memcmp(s, key, klen) && s[klen] == ':') { *n = len - klen - 1; return s + klen + 1; }
        if (!e) break;
        s = e + 1;
    }
    return NULL;
}
static int value_ok(const char *want, size_t wn, const char *v, size_t vn) {
    if (!vn) return 0;
    if (want[0] == '#') {
        long max = 0, x = 0;
        for (size_t i = 1; i < wn; i++) max = max * 10 + (want[i] - '0');
        if (vn > 6 || (vn > 1 && v[0] == '0')) return 0;
        for (size_t i = 0; i < vn; i++) { if (v[i] < '0' || v[i] > '9') return 0; x = x * 10 + (v[i] - '0'); }
        return x <= max;
    }
    for (const char *s = want, *end = want + wn; s < end;) {
        const char *e = memchr(s, '|', (size_t)(end - s));
        size_t len = e ? (size_t)(e - s) : (size_t)(end - s);
        if (len == vn && !memcmp(s, v, vn)) return 1;
        if (!e) break;
        s = e + 1;
    }
    return 0;
}
static int detail_ok(const Kind *k, const char *d, size_t dn) {
    if (!dn) return 1;
    if (!k->spec[0] || dn >= HANDSEV_DETAIL) return 0;
    const char *seen[HANDSAPP_PAIRS];
    size_t seenl[HANDSAPP_PAIRS];
    int pairs = 0;
    for (const char *s = d, *end = d + dn; s < end;) {
        const char *c = memchr(s, ',', (size_t)(end - s));
        const char *pe = c ? c : end;
        const char *eq = memchr(s, '=', (size_t)(pe - s));
        if (!eq || eq == s || pairs >= HANDSAPP_PAIRS) return 0;
        size_t kl = (size_t)(eq - s), wn = 0;
        for (int i = 0; i < pairs; i++) if (seenl[i] == kl && !memcmp(seen[i], s, kl)) return 0;   /* a key once */
        const char *want = spec_key(k->spec, s, kl, &wn);
        if (!want || !value_ok(want, wn, eq + 1, (size_t)(pe - eq - 1))) return 0;
        seen[pairs] = s; seenl[pairs] = kl; pairs++;
        if (!c) break;
        s = c + 1;
        if (s >= end) return 0;                        /* nothing after a comma */
    }
    return 1;
}

int handsapp_check(int where, const char *app, const char *kind, const char *detail) {
    const App *a = app_of(where, app);
    const Kind *k = a ? kind_of(a, kind) : NULL;
    if (!k) return -1;
    return detail_ok(k, detail ? detail : "", detail ? strlen(detail) : 0) ? 0 : -1;
}

int handsapp_emit(int where, const char *app, const char *kind, const char *detail, double now_ms) {
    if (!handsev_enabled()) return HANDSAPP_OFF;
    App *a = app_of(where, app);
    if (!a || handsapp_check(where, app, kind, detail)) return HANDSAPP_REFUSED;
    if (!a->primed) { a->primed = 1; a->tokens = HANDSAPP_BURST; a->last = now_ms; }
    double dt = now_ms - a->last;
    if (dt > 0) { a->tokens += dt * HANDSAPP_RATE / 1000.0; a->last = now_ms; }
    if (a->tokens > HANDSAPP_BURST) a->tokens = HANDSAPP_BURST;
    if (a->tokens < 1.0) return HANDSAPP_LIMITED;
    a->tokens -= 1.0;
    int r = handsev_emit(a->app, kind, detail && detail[0] ? detail : NULL);
    return r == 0 ? HANDSAPP_OK : r == 1 ? HANDSAPP_OFF : HANDSAPP_REFUSED;
}

int handsapp_message(int where, const char *app, const char *msg, size_t len, double now_ms) {
    if (!handsev_enabled()) return HANDSAPP_OFF;
    if (!msg || !len || len > HANDSAPP_MSG || memchr(msg, 0, len)) return HANDSAPP_REFUSED;
    char buf[HANDSAPP_MSG + 1];
    memcpy(buf, msg, len);
    buf[len] = 0;
    char *sp = strchr(buf, ' ');
    if (sp && !sp[1]) return HANDSAPP_REFUSED;          /* a space with nothing after it */
    if (sp) *sp = 0;
    return handsapp_emit(where, app, buf, sp ? sp + 1 : NULL, now_ms);
}

char *handsapp_table(void) {
    size_t cap = 256;
    for (int i = 0; i < NAPPS; i++) for (int j = 0; j < APPS[i].n; j++) cap += strlen(APPS[i].app) + strlen(APPS[i].kinds[j].kind) + strlen(APPS[i].kinds[j].spec) + 4;
    char *out = malloc(cap);
    if (!out) return NULL;
    size_t o = 0;
    out[0] = 0;
    for (int i = 0; i < NAPPS; i++)
        for (int j = 0; j < APPS[i].n; j++)
            o += (size_t)snprintf(out + o, cap - o, "%s %s%s%s\n", APPS[i].app, APPS[i].kinds[j].kind, APPS[i].kinds[j].spec[0] ? " " : "", APPS[i].kinds[j].spec);
    return out;
}

void handsapp_reset(void) { for (int i = 0; i < NAPPS; i++) { APPS[i].primed = 0; APPS[i].tokens = 0; APPS[i].last = 0; } }
