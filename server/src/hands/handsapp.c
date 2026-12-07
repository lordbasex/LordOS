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
/* who caused it: the app says person, rule or alma (or nothing when it can't tell); `hands` is lord-server's own word,
 * stamped in handsapp_emit when an AI agent's input is the last input, and refused from an app */
#define BY      "by:person|rule|alma|hands"

/* Mail (apps/mail/handsevents.js, handseventsmodel.js). An account is its place in the list (0 the first), never its
 * address; a folder is its role, never its name; a message has no id here. */
static const Kind MAIL[] = {
    { "service-ready",    "" },
    { "service-crashed",  "" },
    { "connecting",       ACCT },
    { "sync-started",     ACCT },
    { "sync-finished",    ACCT },
    { "sync-failed",      ACCT " " WHY },
    { "sync-requested",   BY },
    { "new-mail",         ACCT " count:#9999 folder:" ROLE },
    { "view-changed",     "view:folder|unified|search|scheduled|tray|other folder:" ROLE },
    { "list-loaded",      "count:#999999 view:folder|unified|scheduled|tray|other" },
    { "list-failed",      WHY },
    { "search-finished",  "count:#999999" },
    { "message-opened",   "attachments:#999 safety:none|caution|danger" },
    { "open-failed",      WHY },
    { "messages-moved",   "count:#9999 to:" ROLE " " BY },
    { "messages-deleted", "count:#9999" " " BY },
    { "messages-marked",  "count:#9999 as:read|unread|flagged|unflagged|labeled|unlabeled|other" " " BY },
    { "change-failed",    "op:move|delete|mark " WHY " " BY },
    { "compose-opened",   "mode:new|reply|forward|draft" " " BY },
    { "compose-closed",   BY },
    { "draft-saved",      BY },
    { "draft-failed",     WHY " " BY },
    { "send-held",        "seconds:#600" " " BY },
    { "send-scheduled",   BY },
    { "send-accepted",    BY },
    { "send-undone",      BY },
    { "message-sent",     ACCT " " BY },
    { "send-failed",      WHY " " BY },
    { "dialog-opened",    "id:palette|attachments|later|labels|link|alma-inbox|alma-panel|alma-label|other" },
    { "dialog-closed",    "" },
    { "settings-page",    "page:general|appearance|notifications|shortcuts|reading|composing|signatures|templates|spelling|sorting|labels|alma" },
};

/* Files (apps/files/index.jsx, ops.js): a folder is told by the kind of place it is and how many entries it shows, never
 * its path; a copy or a move by how many items ended and how many of them failed, never their names. Deleting for good
 * and emptying the Trash are the person's own (their confirmations are handsDeny): they have no word here. */
static const Kind FILES[] = {
    { "folder-loaded",     "count:#999999 place:folder|home|recent|apps|trash|network|tag|search|archive|other" },
    { "folder-failed",     "" },
    { "transfer-finished", "op:copy|move count:#9999 failed:#9999" " " BY },
    { "trash-finished",    "op:trash|restore count:#9999 failed:#9999" " " BY },
};

/* Calendar (apps/calendar/handsevents.js; isolated): what the grid shows by its view and how many events, never a title,
 * a date, a place or a calendar's name; an event or a calendar saved or deleted, never which. */
static const Kind CALENDAR[] = {
    { "view-changed",     "view:day|week|month" },
    { "events-loaded",    "count:#99999 view:day|week|month" },
    { "load-failed",      "" },
    { "editor-opened",    "mode:new|edit|calendar" },
    { "editor-closed",    "" },
    { "event-saved",      "op:create|update" " " BY },
    { "event-deleted",    BY },
    { "calendar-changed", "op:create|update|delete" " " BY },
    { "change-failed",    "op:save|delete|calendar" " " BY },
};

/* Contacts (apps/contacts/handsevents.js; isolated): the list by its source and how many cards, never a name, an
 * address, a number, a group's or a book's name; a card or a group saved or deleted, never which. */
static const Kind CONTACTS[] = {
    { "list-loaded",      "count:#99999 view:all|book|group|search" },
    { "load-failed",      "" },
    { "contact-opened",   "" },
    { "editor-opened",    "mode:new|edit" },
    { "editor-closed",    "" },
    { "contact-saved",    "op:create|update kind:contact|group" " " BY },
    { "contact-deleted",  "kind:contact|group" " " BY },
    { "import-finished",  "count:#99999" " " BY },
    { "change-failed",    "op:save|delete|import" " " BY },
};

/* Notes (apps/notes/handsevents.js, store.js): how many notes, a note shown, made, deleted, written to the disk or
 * imported; never a title, a text, a file's name or a folder. A save that runs by itself says nobody caused it. */
static const Kind NOTES[] = {
    { "list-loaded",      "count:#99999" },
    { "note-opened",      "mode:read|edit" },
    { "note-created",     BY },
    { "note-deleted",     "result:ok|failed" " " BY },
    { "note-saved",       "" },
    { "save-failed",      "" },
    { "import-finished",  "count:#999 failed:#999" " " BY },
};

/* Terminal (apps/terminal/handsevents.js, state.js): a tab opened or closed with how many the window has now, and a
 * command that ended, well or not (the shell's own mark; only that: never the command, its output, its exit number, a
 * folder, a host or a title). The vault bars (handsDeny 'never') have no word. */
static const Kind TERMINAL[] = {
    { "tab-opened",       "tabs:#99" },
    { "tab-closed",       "tabs:#99" },
    { "command-finished", "exit:ok|failed" },
};

/* Settings (apps/settings/handsevents.js): the page shown, only the pages an agent may read; the person-only ones
 * (network, sharing, cloud, privacy, users, webapps, flatpak, updates, session: sdk/handsdeny.js) have no word, so not
 * even "it opened" is told. A search by how many pages it left, never its text. */
static const Kind SETTINGS[] = {
    { "page-changed",     "page:general|appearance|wallpaper|dock|displays|bluetooth|sound|notifications|printers|clipboard|language|datetime|keyboard|trackpad|defaultapps|ai|battery|power|cooling|firmware|gpus" },
    { "search-finished",  "count:#99" },
};

/* Text Editor (apps/editor/handsevents.js): a file opened, saved or closed with how many tabs there are, never its name,
 * its folder, its language or its text. */
static const Kind EDITOR[] = {
    { "file-opened",      "tabs:#999" " " BY },
    { "open-failed",      BY },
    { "file-saved",       BY },
    { "save-failed",      BY },
    { "tab-closed",       "tabs:#999" " " BY },
};

#define APP(id, where, t) { id, where, t, (int)(sizeof t / sizeof t[0]), 0, 0, 0 }
static App APPS[] = {
    APP("mail",     HANDSAPP_BROKER, MAIL),
    APP("calendar", HANDSAPP_BROKER, CALENDAR),
    APP("contacts", HANDSAPP_BROKER, CONTACTS),
    APP("files",    HANDSAPP_SHELL,  FILES),
    APP("notes",    HANDSAPP_SHELL,  NOTES),
    APP("terminal", HANDSAPP_SHELL,  TERMINAL),
    APP("settings", HANDSAPP_SHELL,  SETTINGS),
    APP("editor",   HANDSAPP_SHELL,  EDITOR),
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

/* the value of `key` in a detail an app sent (already checked), its length in *n; NULL: not there */
static const char *pair_of(const char *d, const char *key, size_t *n) {
    size_t kl = strlen(key);
    for (const char *s = d; s && *s;) {
        const char *c = strchr(s, ',');
        size_t len = c ? (size_t)(c - s) : strlen(s);
        if (len > kl && !memcmp(s, key, kl) && s[kl] == '=') { *n = len - kl - 1; return s + kl + 1; }
        s = c ? c + 1 : NULL;
    }
    return NULL;
}

int handsapp_check(int where, const char *app, const char *kind, const char *detail) {
    const App *a = app_of(where, app);
    const Kind *k = a ? kind_of(a, kind) : NULL;
    if (!k) return -1;
    if (!detail_ok(k, detail ? detail : "", detail ? strlen(detail) : 0)) return -1;
    size_t n = 0;
    const char *by = detail ? pair_of(detail, "by", &n) : NULL;
    return by && n == 5 && !memcmp(by, "hands", 5) ? -1 : 0;      /* `hands` is never an app's to say */
}

/* An AI agent's input is the last input: what this kind says was caused is the agent's. "by=person" becomes "by=hands",
 * and a kind that tells who but came without it gets "by=hands"; a rule's or Alma's own work keeps its word. → the detail
 * to record (out, or the one given), NULL when it doesn't fit */
static const char *stamp(const Kind *k, const char *detail, char *out, size_t n) {
    size_t wn = 0, vn = 0;
    if (!spec_key(k->spec, "by", 2, &wn)) return detail;
    const char *d = detail ? detail : "";
    const char *by = pair_of(d, "by", &vn);
    int r;
    if (!by) r = snprintf(out, n, "%s%sby=hands", d, d[0] ? "," : "");
    else if (vn == 6 && !memcmp(by, "person", 6)) r = snprintf(out, n, "%.*shands%s", (int)(by - d), d, by + vn);
    else return detail;
    return r > 0 && (size_t)r < n ? out : NULL;
}

int handsapp_emit(int where, const char *app, const char *kind, const char *detail, int agent, double now_ms) {
    if (!handsev_enabled()) return HANDSAPP_OFF;
    App *a = app_of(where, app);
    if (!a || handsapp_check(where, app, kind, detail)) return HANDSAPP_REFUSED;
    char stamped[HANDSEV_DETAIL];
    if (agent && !(detail = stamp(kind_of(a, kind), detail, stamped, sizeof stamped))) return HANDSAPP_REFUSED;
    if (!a->primed) { a->primed = 1; a->tokens = HANDSAPP_BURST; a->last = now_ms; }
    double dt = now_ms - a->last;
    if (dt > 0) { a->tokens += dt * HANDSAPP_RATE / 1000.0; a->last = now_ms; }
    if (a->tokens > HANDSAPP_BURST) a->tokens = HANDSAPP_BURST;
    if (a->tokens < 1.0) return HANDSAPP_LIMITED;
    a->tokens -= 1.0;
    int r = handsev_emit(a->app, kind, detail && detail[0] ? detail : NULL);
    return r == 0 ? HANDSAPP_OK : r == 1 ? HANDSAPP_OFF : HANDSAPP_REFUSED;
}

int handsapp_message(int where, const char *app, const char *msg, size_t len, int agent, double now_ms) {
    if (!handsev_enabled()) return HANDSAPP_OFF;
    if (!msg || !len || len > HANDSAPP_MSG || memchr(msg, 0, len)) return HANDSAPP_REFUSED;
    char buf[HANDSAPP_MSG + 1];
    memcpy(buf, msg, len);
    buf[len] = 0;
    char *sp = strchr(buf, ' ');
    if (sp && !sp[1]) return HANDSAPP_REFUSED;          /* a space with nothing after it */
    if (sp) *sp = 0;
    return handsapp_emit(where, app, buf, sp ? sp + 1 : NULL, agent, now_ms);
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
